/* AI Passport 体感手柄 SDK v1 —— 网页通过 Web Bluetooth 连接设备首页的「体感手柄」页。
 * 桌面 Chrome / Edge，页面需为 HTTPS 或 localhost。无依赖，直接 <script src> 引入。
 * 协议说明见同目录 README.md。 */
(() => {
  "use strict";
  const uuid = n => "97c1000" + n + "-46f9-4b71-b6df-0c6cde4117a0";
  const MODE = Object.freeze({ COURT: 0, RACE: 1, RACE_AXES: 2, MOTION: 3 });
  const FLAG = Object.freeze({ IMU: 1, CALIBRATED: 2, CAPTURING: 4, CAP_RACE: 8, IN_RACE: 16,
                               CAP_AXES: 32, CAP_WIDGETS: 64, CAP_MOTION: 128 });
  const KEY = Object.freeze({ TOP: 0, MIDDLE: 1, BOTTOM: 2 });
  const W = Object.freeze({ TEXT: 1, NUMBER: 2, BAR: 3, METER: 4, KEYS: 5, GUARD: 6 });
  const SRC = Object.freeze({ ROLL: 0x10, PITCH: 0x11 });
  const RETRY_MS = [700, 1500, 2500, 4000];
  const encoder = new TextEncoder();
  /* 在体感游戏专区里，专区页持有唯一的蓝牙连接（window.PassportZone.device）。
   * 游戏借用它：connect() 不弹列表；断开只释放认领（[1,1,0]），专区可以继续用手柄选游戏。 */
  const zone = (() => {
    try { return window.parent !== window && window.parent.PassportZone || null; } catch (e) { return null; }
  })();
  const hosted = new Set();
  const zoneDevice = () => {
    const device = zone && zone.device;
    return device && device.gatt.connected && ![...hosted].some(p => p.device === device) ? device : null;
  };
  const utf8 = (text, limit) => {
    const out = [];
    for (const ch of String(text ?? "")) {
      const bytes = encoder.encode(ch);
      if (out.length + bytes.length > limit) break;
      out.push(...bytes);
    }
    return out;
  };

  class PassportPad extends EventTarget {
    /* slot: 1 或 2（同一网页最多两只手柄，P1/P2）。mode: PassportPad.MODE.*，默认 MOTION。 */
    constructor({ slot = 1, mode = MODE.MOTION, autoReconnect = true } = {}) {
      super();
      if (slot !== 1 && slot !== 2) throw new RangeError("slot must be 1 or 2");
      Object.assign(this, { slot, mode, autoReconnect });
      this.state = "idle"; this.message = ""; this.name = ""; this.flags = 0; this.keys = 0;
      this.gen = 0; this.queue = Promise.resolve();
      this.lines = null; this.layout = null; this.latestValues = null;
      this.screenRev = 0; this.layoutRev = 0;
    }
    static get supported() { return !!(navigator.bluetooth && window.isSecureContext); }
    get ready() { return this.state === "ready"; }
    get canMotion() { return !!(this.flags & FLAG.CAP_MOTION); }
    get canWidgets() { return !!(this.flags & FLAG.CAP_WIDGETS); }

    emit(type, detail) { this.dispatchEvent(new CustomEvent(type, { detail })); }
    setState(state, message = "") {
      this.state = state; this.message = message;
      this.emit("state", { state, message });
    }

    /* 必须在点击等用户手势里调用：浏览器会弹出蓝牙设备列表。
     * 在专区里直接借用专区已连好的手柄，不弹列表，也不需要手势。 */
    async connect() {
      if (this.state === "connecting" || this.state === "ready") return true;
      const borrowed = zoneDevice();
      if (borrowed) { this.stopRetry(); return this.attach(borrowed); }
      if (!PassportPad.supported) {
        this.setState("error", "请用电脑 Chrome / Edge 打开本页（HTTPS 或 localhost）。");
        return false;
      }
      this.stopRetry();
      this.setState("choosing", "在蓝牙列表中选择与手柄屏幕同名的 Passport-XXXX");
      let device;
      try {
        device = await navigator.bluetooth.requestDevice({ filters: [{ services: [uuid(1)] }] });
      } catch (e) {
        this.setState("idle", e.name === "NotFoundError" ? "未选择手柄。确认手柄停在「体感手柄」页后再试。" : e.message);
        return false;
      }
      return this.attach(device);
    }

    /* 不弹列表，直接连回浏览器已授权的手柄（Chrome 需开启 Web Bluetooth 持久授权）。 */
    static async knownDevices() {
      try { return navigator.bluetooth?.getDevices ? await navigator.bluetooth.getDevices() : []; }
      catch (e) { return []; }
    }

    async attach(device) {
      const gen = ++this.gen;
      this.device = device; this.name = device.name || "Passport";
      this.hosted = !!zone && device === zone.device;
      if (this.hosted) hosted.add(this);
      this.onLost = () => { if (gen === this.gen) this.lost("手柄已断开"); };
      device.addEventListener("gattserverdisconnected", this.onLost);
      if (this.state !== "reconnecting") this.setState("connecting", "正在连接 " + this.name + "…");
      try {
        for (let attempt = 0; attempt < 2; attempt++) {
          try {
            const server = await device.gatt.connect();
            const service = await server.getPrimaryService(uuid(1));
            const input = await service.getCharacteristic(uuid(2));
            const output = await service.getCharacteristic(uuid(3));
            if (gen !== this.gen) return false;
            if (this.input && this.input !== input && this.onPacket) this.input.removeEventListener("characteristicvaluechanged", this.onPacket);
            this.onPacket = e => { if (gen === this.gen) this.packet(e.target.value); };
            input.addEventListener("characteristicvaluechanged", this.onPacket);
            await input.startNotifications();
            if (gen !== this.gen) return false;
            this.input = input; this.out = output;
            break;
          } catch (e) {
            if (gen !== this.gen) return false;
            const pairing = e?.name === "SecurityError" || /pair|auth|encrypt|access denied|insufficient/i.test(String(e?.message || ""));
            if (attempt === 0 && !pairing) {
              if (typeof console !== "undefined") console.warn("[PassportPad] BLE setup attempt 1 failed, retrying:", e);
              await new Promise(r => setTimeout(r, 250));
              if (gen !== this.gen) return false;
              continue;
            }
            throw e;
          }
        }
      } catch (e) {
        if (typeof console !== "undefined") console.error("[PassportPad] BLE link failed:", e);
        if (gen === this.gen) this.lost("连接失败，请确认手柄停在「体感手柄」页");
        return false;
      }
      this.lastAck = performance.now();
      this.claim();
      this.timer = setInterval(() => {
        const quiet = performance.now() - this.lastAck;
        if (quiet > 8500) { this.lost("手柄无响应"); return; }
        /* 旧固件不认新模式的认领、也就不回应；用 3 字节旧认领探一下，以便提示升级。 */
        if (!this.ready && this.mode !== MODE.COURT && quiet > 4000) this.write([1, 1, this.slot]);
        else this.claim();
      }, 2500);
      return true;
    }

    /* 认领即心跳：设备 15 秒没收到就释放会话。羽球模式沿用 3 字节旧格式。 */
    claim() {
      return this.write(this.mode === MODE.COURT ? [1, 1, this.slot] : [1, 1, this.slot, this.mode]);
    }

    write(bytes) {
      const gen = this.gen, output = this.out;
      if (!output) return Promise.resolve();
      const send = () => output.writeValueWithResponse(Uint8Array.from(bytes));
      this.queue = this.queue.then(async () => {
        if (gen !== this.gen) return;
        try { await send(); }
        catch (e) {
          await new Promise(r => setTimeout(r, 150));
          if (gen !== this.gen || !this.device?.gatt?.connected) return;
          await send();
        }
      }).catch(() => { if (gen === this.gen) this.lost("写入手柄失败"); });
      return this.queue;
    }

    packet(v) {
      const type = v.getUint8(0), n = v.byteLength;
      if (type === 1 && n === 4 && v.getUint8(2) === this.slot) {
        this.lastAck = performance.now();
        const flags = v.getUint8(3), first = this.state !== "ready";
        this.flags = flags;
        if (this.mode === MODE.MOTION && !(flags & FLAG.CAP_MOTION)) {
          this.disconnect("手柄固件较旧，请在设备「更多玩法 → 固件更新」升级后再连。");
          return;
        }
        if (first) {
          this.retryCount = 0;
          this.setState("ready", "已连接 " + this.name);
          if (this.mode !== MODE.COURT) this.claim();
          this.resend();
        }
        this.emit("status", { flags, imu: !!(flags & FLAG.IMU), calibrated: !!(flags & FLAG.CALIBRATED) });
        return;
      }
      if (!this.ready) return;
      const i16 = at => v.getInt16(at, true);
      if (type === 6 && n === 15) {
        const keys = v.getUint8(13);
        this.updateKeys(keys);
        this.emit("motion", {
          t: performance.now(), valid: v.getUint8(14) === 1, keys,
          accel: { x: i16(1) / 1000, y: i16(3) / 1000, z: i16(5) / 1000 },
          gyro: { x: i16(7), y: i16(9), z: i16(11) },
        });
      } else if ((type === 4 && n === 5) || (type === 5 && n === 7)) {
        const keys = v.getUint8(n - 2);
        this.updateKeys(keys);
        this.emit("drive", { roll: i16(1) / 100, pitch: type === 5 ? i16(3) / 100 : 0,
                             keys, valid: v.getUint8(n - 1) === 1 });
      } else if (type === 2 && n === 4) {
        this.emit("swing", { speed: v.getUint16(1, true), aim: Math.max(-1, Math.min(1, (v.getUint8(3) - 127) / 127)) });
      } else if (type === 3 && n === 2 && v.getUint8(1) < 3) {
        this.emit("press", { key: v.getUint8(1) });
      }
    }

    /* 按住状态里的边沿 → keydown / keyup。bit0 上键、bit1 中键、bit2 下键（竖握时）。 */
    updateKeys(keys) {
      const was = this.keys;
      this.keys = keys;
      for (let key = 0; key < 3; key++) {
        const bit = 1 << key;
        if ((was ^ keys) & bit) this.emit(keys & bit ? "keydown" : "keyup", { key });
      }
    }

    /* 三行文字小屏（每行 ≤18 字节 UTF-8）。重复内容不会重发。 */
    display(lines) {
      const next = [0, 1, 2].map(i => String(lines?.[i] ?? ""));
      if (this.lines && next.every((s, i) => s === this.lines[i]) && this.screenSent) return;
      this.lines = next; this.screenSent = false;
      if (!this.ready) return;
      const rev = this.screenRev = (this.screenRev + 1) & 255;
      next.forEach((s, i) => this.write([16 + i, rev, ...utf8(s, 18)]));
      this.screenSent = true;
    }

    /* 控件屏：最多 6 个控件，rotation 0 竖握 / 1 横握（三键朝下）/ 2 / 3。
     * 控件 {type: W.*, src: 0-7 或 SRC.*, range, label(≤14 字节)}。传空数组回到文字屏。 */
    widgets(list, rotation = 0) {
      const next = { list: (list || []).slice(0, 6), rotation: rotation & 3 };
      const key = JSON.stringify(next);
      if (this.layoutKey === key && this.layoutSent) return true;
      this.layout = next; this.layoutKey = key; this.layoutSent = false;
      if (!this.ready) return true;
      if (!this.canWidgets) return false;
      const rev = this.layoutRev = (this.layoutRev + 1) & 255;
      next.list.forEach((w, i) => this.write([0x20, rev, i, w.type, w.src || 0,
        Math.max(0, Math.min(255, Math.round(w.range || 0))), ...utf8(w.label || "", 14)]));
      this.write([0x21, rev, next.list.length, next.rotation]);
      this.layoutSent = true;
      return true;
    }

    /* 控件的实时数值槽 0-7（int16）。只发最新一组，忙时丢弃过期值；建议 ≤10 Hz。 */
    values(list) {
      const v = (list || []).slice(0, 8).map(x => Math.max(-32768, Math.min(32767, Math.round(Number(x) || 0))));
      if (!v.length) return;
      const key = v.join();
      if (this.valuesKey === key) return;
      this.valuesKey = key; this.latestValues = v;
      if (!this.ready || !this.canWidgets || this.valuesBusy) return;
      this.valuesBusy = true;
      const gen = this.gen;
      const pump = () => {
        const next = this.latestValues; this.latestValues = null;
        if (gen !== this.gen || !next) { this.valuesBusy = false; return; }
        const bytes = [0x22];
        for (const x of next) bytes.push(x & 255, (x >> 8) & 255);
        this.write(bytes).then(pump);
      };
      pump();
    }

    /* 重连后把最后的小屏内容补发一遍，玩家不会看到空屏。 */
    resend() {
      this.screenSent = this.layoutSent = false; this.valuesKey = "";
      if (this.layout) this.widgets(this.layout.list, this.layout.rotation);
      if (this.lines) this.display(this.lines);
    }

    teardown() {
      ++this.gen; clearInterval(this.timer);
      if (this.input) this.input.removeEventListener("characteristicvaluechanged", this.onPacket);
      if (this.device) {
        this.device.removeEventListener("gattserverdisconnected", this.onLost);
        if (this.hosted) {
          if (this.out && this.device.gatt.connected) this.out.writeValueWithResponse(Uint8Array.of(1, 1, 0)).catch(() => {});
        } else if (this.device.gatt.connected) this.device.gatt.disconnect();
      }
      hosted.delete(this); this.hosted = false;
      this.input = this.out = null; this.valuesBusy = false;
      if (this.keys) this.updateKeys(0);
      this.flags = 0;
    }

    /* 已连上的手柄掉线时静默重试约 9 秒（不弹列表）；期间游戏应暂停。 */
    lost(message) {
      const device = this.device, wasLive = this.state === "ready" || this.state === "reconnecting";
      this.teardown();
      if (!this.autoReconnect || !device || !wasLive || this.retryCount >= RETRY_MS.length) {
        this.stopRetry(); this.device = null;
        this.setState("idle", message + "。请确认手柄停在「体感手柄」页后重新连接。");
        return;
      }
      const n = this.retryCount = (this.retryCount || 0) + 1;
      this.setState("reconnecting", "手柄连接中断，正在重连（第 " + n + " 次）…");
      this.retryTimer = setTimeout(() => { if (this.state === "reconnecting") this.attach(device); }, RETRY_MS[n - 1]);
    }
    stopRetry() { clearTimeout(this.retryTimer); this.retryTimer = null; this.retryCount = 0; }

    disconnect(message = "已断开") {
      this.stopRetry(); this.teardown(); this.device = null;
      this.setState("idle", message);
    }
  }

  /* 平放（屏幕朝上）时的倾角，单位度：roll 右边缘向下为正，pitch 上边缘抬起为正。 */
  PassportPad.tilt = a => ({
    roll: Math.atan2(-a.x, a.z) * 180 / Math.PI,
    pitch: Math.atan2(a.y, a.z) * 180 / Math.PI,
  });
  /* 任意握姿：先让玩家握好静止约 1 秒，取 accel 平均值作 zero；之后返回相对这个姿势的
   * 两个倾角（度）。参考轴取屏幕 x、y 中较水平的一条，所以竖握、横握、平放都不会奇异。
   * 正负方向随握姿而定，请用 tilt-demo.html 在真机上确认后在游戏里固定下来。 */
  PassportPad.tiltFrom = (zero, a) => {
    const unit = v => { const l = Math.hypot(v.x, v.y, v.z) || 1; return { x: v.x / l, y: v.y / l, z: v.z / l }; };
    const dot = (p, q) => p.x * q.x + p.y * q.y + p.z * q.z;
    const g0 = unit(zero), g = unit(a);
    const axis = Math.abs(g0.x) <= Math.abs(g0.y) ? { x: 1, y: 0, z: 0 } : { x: 0, y: 1, z: 0 };
    const k = dot(axis, g0);
    const u = unit({ x: axis.x - k * g0.x, y: axis.y - k * g0.y, z: axis.z - k * g0.z });
    const v = { x: g0.y * u.z - g0.z * u.y, y: g0.z * u.x - g0.x * u.z, z: g0.x * u.y - g0.y * u.x };
    const up = dot(g, g0), deg = r => r * 180 / Math.PI;
    return { roll: deg(Math.atan2(-dot(g, u), up)), pitch: deg(Math.atan2(dot(g, v), up)) };
  };
  /* 专区换游戏时调用（页面隐藏时也会自动调用）：释放借来的手柄，连接留给专区。 */
  PassportPad.leaveZone = () => { for (const pad of [...hosted]) pad.disconnect("已返回专区"); };
  if (zone) window.addEventListener("pagehide", PassportPad.leaveZone);
  Object.assign(PassportPad, { MODE, FLAG, KEY, W, SRC, zone: !!zone });
  window.PassportPad = PassportPad;
})();
