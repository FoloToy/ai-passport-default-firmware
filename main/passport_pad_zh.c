#include "passport_pad_zh.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  const char *en, *zh;
} zh_map_t;

static const zh_map_t exact_map[] = {
    /* Badminton court-lcd.js & drill.js */
    {"L/R PICK  MID OK", "左右选 确认"},
    {"L/R PICK  MID SAVE", "左右选 保存"},
    {"LEFT | OK | RIGHT", "左右选 确认"},
    {"SWING DRILL", "挥拍练习"},
    {"SKIP STEP", "跳过练习"},
    {"DONE DRILL", "完成练习"},
    {"DRILL DONE", "练习完成"},
    {"TEST SWING", "测试挥拍"},
    {"DONE TEST", "完成测试"},
    {"START MATCH", "开始比赛"},
    {"NEXT PAD", "下一手柄"},
    {"HOME", "返回主页"},
    {"PAIR PAD", "配对手柄"},
    {"RESUME", "继续比赛"},
    {"RESTART", "重新开始"},
    {"PLAY AGAIN", "再来一局"},
    {"SELECT ON WEB", "请在网页选择"},
    {"SWING NOW", "现在挥拍"},
    {"STANDBY", "等待上场"},
    {"NET FAULT", "触网失误"},
    {"SHUTTLE OUT", "球出界"},
    {"LANDED IN", "界内得分"},
    {"HIT NET", "击球下网"},
    {"TEAMMATE SERVES", "队友发球"},
    {"TEAMMATE RECEIVES", "队友接球"},
    {"FOREHAND", "正手挥拍"},
    {"BACKHAND", "反手挥拍"},
    {"LIGHT DROP", "轻挥吊球"},
    {"FAST SWING", "加速快挥"},
    /* Bay Run race.js, garage-pad.js, race-grid.js */
    {"BAY RUN / GARAGE", "海湾车库"},
    {"GARAGE", "车库"},
    {"CAR", "车型"},
    {"PAINT", "车漆"},
    {"KIT", "配件"},
    {"PART", "配件"},
    {"START", "发车"},
    {"READY", "准备"},
    {"CANCEL READY", "取消准备"},
    {"PRACTICE", "练习"},
    {"START RACE", "开始比赛"},
    {"RACE AGAIN", "再跑一场"},
    {"SELECT", "选择"},
    {"BACK", "返回"},
    {"LAST PAD", "上次手柄"},
    {"PAIR ON COMPUTER", "电脑配对"},
    {"CONNECTED", "已连接"},
    {"PAUSED", "已暂停"},
    {"COMPLETE", "已完成"},
    {"DONE", "已完成"},
    {"HOLD CENTER", "保持居中"},
    {"HOLD STILL", "请保持静止"},
    {"TRY ALL 3 KEYS", "请逐个按三键"},
    {"PLEASE WAIT", "请稍候"},
    {"TEST INPUT", "测试输入"},
    {"MATCH ON WEB", "核对网页显示"},
    {"TILT / PRESS KEYS", "倾斜或按键"},
    {"TILT TO DRIVE", "倾斜控制方向"},
    {"FIND ITEM BOX", "拾取道具箱"},
    {"KEYS DOWN USB-C UP", "三键朝下横握"},
    {"CHECK ON WEB", "查看网页"},
    {"NICE!", "做得好"},
    {"TUTORIAL", "新手教学"},
    {"SOUND", "声音"},
    {"TUNING", "调校"},
    {"CONTROLLER", "手柄"},
    {"END PRACTICE", "结束练习"},
    {"REPORT", "报告"},
    /* Seat practice & tutorial */
    {"PRACTICE DONE", "练习完成"},
    {"BACK TO READY", "返回准备"},
    {"HOLD PAD", "握好手柄"},
    {"SCREEN TO YOU", "屏幕朝自己"},
    {"SCREEN FACE UP", "屏幕朝上"},
    {"LEFT HAND DOWN", "左手压低左转"},
    {"LEFT EDGE DOWN", "左侧压低左转"},
    {"STEER LEFT", "向左转向"},
    {"RIGHT HAND DOWN", "右手压低右转"},
    {"RIGHT EDGE DOWN", "右侧压低右转"},
    {"STEER RIGHT", "向右转向"},
    {"PUSH TOP FORWARD", "上边前压加速"},
    {"ACCELERATE", "前压加速"},
    {"PULL TOP BACK", "上边回拉刹车"},
    {"PULL TO BRAKE", "上边回拉刹车"},
    {"USB EDGE TO YOU", "上边回拉"},
    {"BRAKE", "刹车"},
    {"USE ITEM", "使用道具"},
    {"PRESS LEFT KEY", "按最左键"},
    {"PRESS BOTTOM KEY", "按下键用道具"},
    {"LEFT KEY = ITEM", "最左键用道具"},
    {"LOWER KEY = ITEM", "按下键用道具"},
    {"DRIVE THRU ? BOX", "撞问号补给箱"},
    {"3 LAPS, BE FIRST", "跑完3圈获胜"},
    /* Widget labels */
    {"STEER", "转向"},
    {"GAS", "油门"},
    {"KM/H", "时速"},
    {"SPEED", "时速"},
    {"TILT", "倾斜"},
    {"SCORE", "比分"},
    {"LAP", "圈数"},
    {"POS", "名次"},
    {"ITEM|R >|< L", "道具|右|左"},
    {"I|R|L", "道具|右|左"},
    {"PREV|OK|NEXT", "上|确认|下"},
    {"KEYS DOWN!", "三键朝下"},
};

static const char *lookup_exact(const char *s) {
  for (size_t i = 0; i < sizeof exact_map / sizeof *exact_map; i++) {
    if (!strcmp(s, exact_map[i].en))
      return exact_map[i].zh;
  }
  return NULL;
}

static bool has_non_ascii(const char *s) {
  for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    if (*p >= 0x80)
      return true;
  return false;
}

static const char *item_zh(const char *s) {
  if (!strcmp(s, "BOOST"))
    return "加速";
  if (!strcmp(s, "SHIELD"))
    return "护盾";
  if (!strcmp(s, "SHELL"))
    return "龟壳";
  if (!strcmp(s, "OIL"))
    return "油渍";
  if (!strcmp(s, "STAR"))
    return "无敌";
  return s;
}

static const char *copy_out(const char *src, char *out, size_t cap) {
  snprintf(out, cap, "%s", src);
  return out;
}

const char *p_pad_zh_text(const char *in, char *out, size_t cap) {
  if (!out || !cap)
    return "";
  if (!in || !*in) {
    out[0] = '\0';
    return out;
  }
  if (has_non_ascii(in))
    return copy_out(in, out, cap);

  const char *hit = lookup_exact(in);
  if (hit)
    return copy_out(hit, out, cap);

  /* Prefix "MID: <action>" */
  if (!strncmp(in, "MID: ", 5)) {
    const char *sub = in + 5;
    if (!strcmp(sub, "SETUP"))
      return copy_out("中键设置", out, cap);
    if (!strcmp(sub, "DONE"))
      return copy_out("中键完成", out, cap);
    if (!strcmp(sub, "ENTER"))
      return copy_out("中键进入", out, cap);
    if (!strcmp(sub, "START"))
      return copy_out("中键发车", out, cap);
    if (!strcmp(sub, "CONFIRM"))
      return copy_out("中键确认", out, cap);
    if (!strcmp(sub, "SELECT CAR"))
      return copy_out("中键选车", out, cap);
    if (!strcmp(sub, "SELECT"))
      return copy_out("中键确认", out, cap);
    if (!strcmp(sub, "RESUME"))
      return copy_out("中键继续", out, cap);
    const char *zh = lookup_exact(sub);
    if (zh) {
      snprintf(out, cap, "中:%s", zh);
      return out;
    }
  }

  /* Prefix "ITEM: <name>" */
  if (!strncmp(in, "ITEM: ", 6)) {
    snprintf(out, cap, "道具：%s", item_zh(in + 6));
    return out;
  }

  /* Prefix "GARAGE / <section>" */
  if (!strncmp(in, "GARAGE / ", 9)) {
    const char *zh = lookup_exact(in + 9);
    snprintf(out, cap, "车库 · %s", zh ? zh : in + 9);
    return out;
  }

  /* Prefix "P<d> ..." */
  if (in[0] == 'P' && in[1] >= '1' && in[1] <= '9' && in[2] == ' ') {
    char p = in[1];
    const char *rest = in + 3;
    unsigned a = 0, b = 0, c = 0, d = 0;
    int end = 0;
    if (sscanf(rest, "LAP %u/%u POS %u/%u%n", &a, &b, &c, &d, &end) == 4 &&
        rest[end] == '\0') {
      snprintf(out, cap, "P%c %u/%u圈 第%u名", p, a, b, c);
      return out;
    }
    if (!strcmp(rest, "READY")) {
      snprintf(out, cap, "P%c 已就绪", p);
      return out;
    }
    if (!strcmp(rest, "SWING TEST")) {
      snprintf(out, cap, "P%c 挥拍测试", p);
      return out;
    }
    if (!strcmp(rest, "SWING DRILL")) {
      snprintf(out, cap, "P%c 挥拍练习", p);
      return out;
    }
    if (!strcmp(rest, "/ BAY RUN") || !strcmp(rest, "/ GARAGE")) {
      snprintf(out, cap, "P%c 海湾车库", p);
      return out;
    }
    if (!strcmp(rest, "/ READY")) {
      snprintf(out, cap, "P%c 已就绪", p);
      return out;
    }
    if (!strcmp(rest, "/ CONTROLLER")) {
      snprintf(out, cap, "P%c 体感手柄", p);
      return out;
    }
    if (!strcmp(rest, "/ FINISH")) {
      snprintf(out, cap, "P%c 冲线", p);
      return out;
    }
    if (!strcmp(rest, "/ PAUSE")) {
      snprintf(out, cap, "P%c 暂停", p);
      return out;
    }
    if (!strcmp(rest, "/ START GRID")) {
      snprintf(out, cap, "P%c 准备发车", p);
      return out;
    }
    if (!strcmp(rest, "/ PRACTICE")) {
      snprintf(out, cap, "P%c 自由练习", p);
      return out;
    }
    if (!strcmp(rest, "/ CALIBRATION")) {
      snprintf(out, cap, "P%c 手柄校准", p);
      return out;
    }
    if (!strcmp(rest, "/ KEY TEST")) {
      snprintf(out, cap, "P%c 按键检测", p);
      return out;
    }
    if (!strcmp(rest, "/ WAIT")) {
      snprintf(out, cap, "P%c 等待中", p);
      return out;
    }
    if (!strcmp(rest, "/ PAD TEST")) {
      snprintf(out, cap, "P%c 手柄测试", p);
      return out;
    }
    if (sscanf(rest, "/ ADD %uP%n", &a, &end) == 1 && rest[end] == '\0') {
      snprintf(out, cap, "P%c 添加%uP", p, a);
      return out;
    }
    if (sscanf(rest, "PRACTICE %u/%u%n", &a, &b, &end) == 2 &&
        rest[end] == '\0') {
      snprintf(out, cap, "P%c 练习 %u/%u", p, a, b);
      return out;
    }
    if (!strcmp(rest, "PRACTICE DONE")) {
      snprintf(out, cap, "P%c 练习完成", p);
      return out;
    }
  }

  /* Numeric / formatted lines */
  unsigned a = 0, b = 0;
  int end = 0;
  if (sscanf(in, "%u KM/H%n", &a, &end) == 1 && end > 0 && in[end] == '\0') {
    snprintf(out, cap, "%u 公里/时", a);
    return out;
  }
  end = 0;
  if (sscanf(in, "%u SEC%n", &a, &end) == 1 && end > 0 && in[end] == '\0') {
    snprintf(out, cap, "%u 秒", a);
    return out;
  }
  end = 0;
  if (sscanf(in, "POS %u / %u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "第 %u / %u 名", a, b);
    return out;
  }
  end = 0;
  if (sscanf(in, "HITS %u%n", &a, &end) == 1 && end > 0 && in[end] == '\0') {
    snprintf(out, cap, "挥拍 %u", a);
    return out;
  }
  end = 0;
  if (sscanf(in, "PAIR P%u%n", &a, &end) == 1 && end > 0 && in[end] == '\0') {
    snprintf(out, cap, "配对 P%u", a);
    return out;
  }
  end = 0;
  if (sscanf(in, "ADD %uP%n", &a, &end) == 1 && end > 0 && in[end] == '\0') {
    snprintf(out, cap, "添加%uP", a);
    return out;
  }
  end = 0;
  if (sscanf(in, "PRACTICE %u/%u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "练习 %u/%u", a, b);
    return out;
  }
  end = 0;
  if (sscanf(in, "TUTORIAL %u/%u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "教学 %u/%u", a, b);
    return out;
  }
  end = 0;
  if (sscanf(in, "KEY TEST P%u%n", &a, &end) == 1 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "检测 P%u", a);
    return out;
  }
  end = 0;
  if (sscanf(in, "FOREHAND %u/%u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "正手挥拍 %u/%u", a, b);
    return out;
  }
  end = 0;
  if (sscanf(in, "BACKHAND %u/%u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "反手挥拍 %u/%u", a, b);
    return out;
  }
  end = 0;
  if (sscanf(in, "LIGHT DROP %u/%u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "轻挥吊球 %u/%u", a, b);
    return out;
  }
  end = 0;
  if (sscanf(in, "FAST SWING %u/%u%n", &a, &b, &end) == 2 && end > 0 &&
      in[end] == '\0') {
    snprintf(out, cap, "加速快挥 %u/%u", a, b);
    return out;
  }

  return copy_out(in, out, cap);
}
