// Drive docs/motion-pad/passport-pad.js against the firmware's compiled claim
// handler, motion frames and widget parser (build-host/test_pad --bridge).
// Only the GATT transport is mocked.
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const readline=require("node:readline"),{spawn}=require("node:child_process");
const {once}=require("node:events"),assert=require("node:assert/strict");
const runner=process.argv[2];
if(!runner)throw Error("Usage: node tools/check_motion_pad_sdk.cjs BUILT_TEST_PAD");
const sdk=fs.readFileSync(path.join(__dirname,"../docs/motion-pad/passport-pad.js"),"utf8");
const near=(a,b,eps=.5)=>assert(Math.abs(a-b)<=eps,`${a} != ${b}`);
async function run(){
    const c=spawn(runner,["--bridge"]),end=once(c,"exit");
    const lines=readline.createInterface({input:c.stdout})[Symbol.asyncIterator]();
    async function call(s){c.stdin.write(s+"\n");const row=await lines.next();assert(!row.done);return row.value;}
    let receive,pad,ms=1000,writes=0;
    const claims=[],events=[];
    function notify(hex){if(hex){const data=Uint8Array.from(Buffer.from(hex,"hex"));receive({target:{value:new DataView(data.buffer)}});}}
    const input={addEventListener:(_,fn)=>{receive=fn;},removeEventListener:()=>{},startNotifications:async()=>{}};
    const out={writeValueWithResponse:async data=>{
        writes++;if(data[0]===1)claims.push([...data]);
        notify(await call("W"+Buffer.from(data).toString("hex")));
    }};
    const device={id:"fixture",name:"Passport-1234",addEventListener:()=>{},removeEventListener:()=>{},
        gatt:{connected:true,disconnect(){this.connected=false;},connect:async()=>({getPrimaryService:async()=>({
            getCharacteristic:async id=>id.startsWith("97c10002")?input:out
        })})}};
    const context={isSecureContext:true,TextEncoder,performance,setTimeout,clearTimeout,setInterval,clearInterval,
        EventTarget,CustomEvent,navigator:{bluetooth:{requestDevice:async()=>device}}};
    context.window=context;
    async function settle(){let q;do{q=pad.queue;await q;}while(q!==pad.queue);}
    try{
        vm.createContext(context);vm.runInContext(sdk,context);
        const P=context.PassportPad;
        pad=new P({slot:1});
        for(const type of ["state","motion","keydown","keyup"])pad.addEventListener(type,e=>events.push([type,e.detail]));
        pad.display(["TILT DEMO","READY","MID: START"]);
        assert(await pad.connect());await settle();
        assert(pad.ready&&pad.canMotion&&pad.canWidgets,"motion claim acknowledged with capabilities");
        assert.deepEqual(claims,[[1,1,1,3],[1,1,1,3]]);
        assert.equal(await call("S"),"TILT DEMO|READY|MID: START","screen queued before pairing is sent once ready");
        /* Sensor frame -> screen frame: lying face up reads +1 g on z. */
        async function sample(sensorA,sensorG=[0,0,0],held=0,valid=1){
            ms+=40;notify(await call("M"+[ms,...sensorA,...sensorG,held,valid].join(" ")));
            return events.filter(e=>e[0]==="motion").at(-1)[1];
        }
        let m=await sample([0,0,-1]);
        assert(m.valid);near(m.accel.z,1,.002);near(m.accel.x,0,.002);near(P.tilt(m.accel).roll,0);
        const s30=Math.sin(Math.PI/6),c30=Math.cos(Math.PI/6);
        m=await sample([0,-s30,-c30],[10,-20,30]);
        near(m.accel.x,-s30,.002);near(P.tilt(m.accel).roll,30);near(P.tilt(m.accel).pitch,0);
        assert.deepEqual([m.gyro.x,m.gyro.y,m.gyro.z],[-20,10,-30]);
        m=await sample([s30,0,-c30]);near(P.tilt(m.accel).pitch,30);
        await sample([0,0,-1],[0,0,0],4);await sample([0,0,-1],[0,0,0],4);await sample([0,0,-1]);
        assert.deepEqual(events.filter(e=>e[0].startsWith("key")).map(e=>[e[0],e[1].key]),[["keydown",2],["keyup",2]]);
        m=await sample([0,0,-1],[0,0,0],0,0);assert(!m.valid&&m.accel.z===0);
        /* Upright racing grip: steer about the screen normal, push forward about the horizontal axis. */
        const zero={x:-1,y:0,z:0},r20=Math.PI/9;
        near(Math.abs(P.tiltFrom(zero,{x:-Math.cos(r20),y:Math.sin(r20),z:0}).roll),20);
        near(P.tiltFrom(zero,{x:-Math.cos(r20),y:Math.sin(r20),z:0}).pitch,0);
        near(Math.abs(P.tiltFrom(zero,{x:-Math.cos(r20),y:0,z:-Math.sin(r20)}).pitch),20);
        near(P.tiltFrom({x:0,y:0,z:1},{x:-s30,y:0,z:c30}).roll,30);
        /* Widgets and live values reach the device parser intact. */
        assert(pad.widgets([{type:P.W.BAR,src:0,range:100,label:"TILT X"},{type:P.W.NUMBER,src:1,label:"SCORE"},
                            {type:P.W.KEYS,label:"A|B|C"},{type:P.W.GUARD,src:P.SRC.ROLL,range:70,label:"HOLD STILL"}],1));
        pad.values([-42,1234]);await settle();
        assert.equal(await call("L"),"4 1;3:0:100:TILT X;2:1:0:SCORE;5:0:0:A|B|C;6:16:70:HOLD STILL#-42,1234,0,0,0,0,0,0");
        const sent=writes;pad.widgets([{type:P.W.BAR,src:0,range:100,label:"TILT X"},{type:P.W.NUMBER,src:1,label:"SCORE"},
                            {type:P.W.KEYS,label:"A|B|C"},{type:P.W.GUARD,src:P.SRC.ROLL,range:70,label:"HOLD STILL"}],1);
        pad.values([-42,1234]);await settle();assert.equal(writes,sent,"unchanged widgets and values are not resent");
        pad.widgets([]);await settle();assert(String(await call("L")).startsWith("0 0#"));
        /* An acknowledgement without the motion capability is old firmware: stop and say so. */
        notify("01010101");
        assert(pad.state==="idle"&&pad.message.includes("固件较旧"));
        /* Inside the zone a game borrows the zone's link: no chooser, and leaving the
         * page releases the claim while the connection stays with the zone page. */
        const zoneDevice={...device,id:"zone",gatt:{connected:true,disconnect(){this.connected=false;},connect:device.gatt.connect}};
        let hide=null;
        const hostedContext={...context,parent:{PassportZone:{device:zoneDevice}},
            addEventListener:(type,fn)=>{if(type==="pagehide")hide=fn;},
            navigator:{bluetooth:{requestDevice:async()=>{throw Error("the zone must not open a chooser");}}}};
        hostedContext.window=hostedContext;
        vm.createContext(hostedContext);vm.runInContext(sdk,hostedContext);
        const H=hostedContext.PassportPad;assert(H.zone&&typeof hide==="function");
        pad=new H({slot:1});claims.length=0;
        assert(await pad.connect());await settle();
        assert(pad.ready&&pad.hosted&&zoneDevice.gatt.connected);
        assert.equal(await call("C"),"1 3");
        hide();await new Promise(r=>setTimeout(r,20));
        assert.deepEqual(claims.at(-1),[1,1,0]);
        assert.equal(await call("C"),"0 0");
        assert(zoneDevice.gatt.connected&&pad.state==="idle"&&pad.message==="已返回专区");
        console.log("Motion SDK: claim, screen-frame axes, tilt helpers, key edges, stale flag, widgets/values, old-firmware notice and zone hand-back passed.");
    }finally{if(pad)pad.disconnect();c.stdin.end("Q\n");await end;}
}
run().catch(e=>{console.error(e);process.exitCode=1;});
