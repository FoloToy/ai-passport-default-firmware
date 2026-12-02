// Replay the shipped garage's actual BLE receiver against the default firmware's
// compiled claim handler, sensor filter, packets and LCD. Only GATT I/O is mocked.
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const readline=require("node:readline"),{spawn}=require("node:child_process");
const {once}=require("node:events"),assert=require("node:assert/strict");
const [repo,runner]=process.argv.slice(2);
if(!repo||!runner)throw Error("Usage: node tools/check_bay_run.cjs GAME_CHECKOUT BUILT_TEST_PAD");
const src=file=>fs.readFileSync(path.join(repo,"site/dist",file),"utf8");
async function run(){
    const c=spawn(runner,["--bridge"]),end=once(c,"exit");
    const lines=readline.createInterface({input:c.stdout})[Symbol.asyncIterator]();
    async function call(s){c.stdin.write(s+"\n");const row=await lines.next();assert(!row.done);return row.value;}
    let receive, pad, ms=0;
    const claims=[],buttons=[];
    function notify(hex){if(hex){const data=Uint8Array.from(Buffer.from(hex,"hex"));receive({target:{value:new DataView(data.buffer)}});}}
    const input={addEventListener:(_,fn)=>{receive=fn;},removeEventListener:()=>{},startNotifications:async()=>{}};
    const out={writeValueWithResponse:async data=>{
        if(data[0]===1)claims.push([...data]);
        notify(await call("W"+Buffer.from(data).toString("hex")));
    }};
    const device={id:"fixture",name:"Tideline-1234",addEventListener:()=>{},removeEventListener:()=>{},
        gatt:{connected:true,disconnect(){this.connected=false;},connect:async()=>({getPrimaryService:async()=>({
            getCharacteristic:async id=>id.startsWith("97c10002")?input:out
        })})}};
    const context={isSecureContext:true,TextEncoder,performance,setTimeout,clearTimeout,setInterval,clearInterval,
        document:{hidden:false},navigator:{bluetooth:{requestDevice:async()=>device}},config:{reverse:false},
        sheetKind:"",race:null,padChanged:()=>{},BayDrivers:{current:()=>({settings:{}})},
        garagePad:{turn:n=>buttons.push(n),confirm:()=>buttons.push(0)}};
    context.window=context;
    try{
        vm.createContext(context);
        vm.runInContext(src("badminton/pad.js"),context);
        vm.runInContext(src("drive-tuning.js"),context);
        const race=src("race.js"),start=race.indexOf("  class RacePad extends PassportPad"),
              stop=race.indexOf("  let padAction=",start);
        assert(start>=0&&stop>start,"locate official receiver");
        vm.runInContext(race.slice(start,stop)+"\nwindow.TestPad=RacePad;",context);
        pad=new context.TestPad();await pad.pair();await pad.queue;await pad.queue;
        assert(pad.ready&&pad.dual);assert.deepEqual(claims.slice(0,2),[[1,1,1],[1,1,1,2]]);
        async function frame(turn,press,held=0,valid=1){
            // Rigid rotation of the physical landscape grip, independent of the device filter.
            const rad=Math.PI/180,t=turn*rad,p=press*rad;
            const gravity=[-Math.cos(p)*Math.sin(t),-Math.cos(p)*Math.cos(t),-Math.sin(p)];
            ms+=180;
            notify(await call("D"+[ms,...gravity,0,0,0,held,valid].join(" ")));
        }
        await frame(0,0);assert(pad.valid&&Math.abs(pad.signals().steer)<.01);
        for(const sign of [-1,1]){
            await frame(sign*25,0);assert(pad.signals().steer*sign>.6);
            await frame(0,sign*22);assert(pad.signals().throttle*sign>.6);
        }
        for(const k of [1,2,4]){await frame(0,0,k);await frame(0,0);}
        assert.deepEqual(buttons,[1,0,-1]);
        await frame(0,0,0,0);assert(!pad.valid&&!pad.signals().valid);
        pad.display(["BAY RUN / GARAGE","CAR","MID: ENTER"]);
        while(pad.drawing)await new Promise(r=>setImmediate(r));
        assert.equal(await call("S"),"BAY RUN / GARAGE|CAR|MID: ENTER");
        const single=Buffer.from(await call("W01010101"),"hex");assert.equal(single[3]&16,16);
        assert.equal(Buffer.from(await call("D2000 0 -1 0 0 0 0 5 1"),"hex").length,5);
        const court=Buffer.from(await call("W010101"),"hex");assert.equal(court[3]&16,0);
        console.log("Official garage negotiated dual-axis, accepted left/right, throttle/brake, three keys and LCD; single-axis and badminton renegotiated.");
    }finally{if(pad)pad.close();c.stdin.end("Q\n");await end;}
}
run().catch(e=>{console.error(e);process.exitCode=1;});
