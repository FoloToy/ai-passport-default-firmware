// Run against a checkout of the official game. Only the browser's Bluetooth
// boundary is simulated. PadLink and the C code under test are real.
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const readline = require("node:readline");
const {spawn} = require("node:child_process");
const assert = require("node:assert/strict");
const {once} = require("node:events");
const [repo, runner] = process.argv.slice(2);
if (!repo || !runner) throw Error("Usage: node check_tideline_playtest.cjs GAME_CHECKOUT BUILT_TEST_PAD");
const js = fs.readFileSync(path.join(repo,"source/game/pad.js"),"utf8");
const uuid = n => "97c1000"+n+"-46f9-4b71-b6df-0c6cde4117a0";

async function play(group, golden, slot) {
    const child=spawn(runner,["--bridge"],{stdio:["pipe","pipe","inherit"]});
    const ended=once(child,"exit");
    const replies=readline.createInterface({input:child.stdout})[Symbol.asyncIterator]();
    async function command(line) {
        child.stdin.write(line+"\n");
        const row=await replies.next();
        assert(!row.done,"firmware harness stopped");
        return row.value;
    }
    let receive, lastHit, gamepad;
    const input={
        startNotifications:async()=>{},
        addEventListener:(name,handler)=>{assert.equal(name,"characteristicvaluechanged");receive=handler;},
        removeEventListener:()=>{}
    };
    const emit=hex=>{
        if (!hex) return;
        const bytes=Uint8Array.from(Buffer.from(hex,"hex"));
        receive({target:{value:new DataView(bytes.buffer)}});
    };
    const output={writeValueWithResponse:async bytes=>emit(await command("W"+Buffer.from(bytes).toString("hex")))};
    const service={getCharacteristic:async id=>{assert([uuid(2),uuid(3)].includes(id));return id===uuid(2)?input:output;}};
    const device={id:"fixture"+slot,name:"Passport-1234",addEventListener:()=>{},removeEventListener:()=>{},
        gatt:{connected:true,disconnect(){this.connected=false;},connect:async()=>({
            getPrimaryService:async id=>{assert.equal(id,uuid(1));return service;}
        })}};
    const context={window:{isSecureContext:true},TextEncoder,performance,setTimeout,clearTimeout,setInterval,clearInterval,
        navigator:{bluetooth:{requestDevice:async opts=>{assert.equal(opts.filters[0].services[0],uuid(1));return device;}}}};
    try {
        vm.runInNewContext(js,context,{filename:"official-pad.js"});
        gamepad=new context.window.PassportPad(slot,()=>{},(side,power,aim,speed,button)=>{
            assert.equal(side,slot);assert(!button);assert(power>=.12 && power<=1 && Math.abs(aim)<=1 && speed>=95);lastHit=speed;
        },()=>false);
        await gamepad.pair();await gamepad.queue;
        assert.equal(gamepad.phase,"paired");assert.equal(gamepad.ready,false);
        const hits=[];
        for(const sample of group.samples){
            const hex=await command("F"+sample.slice(0,8).join(" "));
            if(sample[0]%200<20)await gamepad.ping();
            if(hex){
                lastHit=0;emit(hex);assert(lastHit>0,"receiver rejected a firmware swing");hits.push(sample[0]/1000);
            }
        }
        assert.deepEqual(hits,golden.events);
        assert.equal(gamepad.ready,true);
        const lines=["P"+(slot+1)+" 潮汐羽球","4 : 2","准备接球"];
        gamepad.display(lines);
        while(gamepad.drawing)await new Promise(done=>setImmediate(done));
        assert.equal(await command("S"),lines.join("|"));
        console.log("P"+(slot+1)+" trial "+group.id+": "+hits.length+" swings, exact event times and score readback");
    } finally {
        if(gamepad)gamepad.close();
        child.stdin.end("Q\n");await ended;
    }
}
(async()=>{
    let i=0;
    for(const split of ["reference","validation"]){
        const load=name=>JSON.parse(fs.readFileSync(path.join(repo,"evaluation",name+".json"),"utf8"));
        const groups=load(split),gold=load(split+"-cold");
        for(let j=0;j<groups.length;j++)await play(groups[j],gold[j],i++%2);
    }
})().catch(error=>{console.error(error);process.exitCode=1;});
