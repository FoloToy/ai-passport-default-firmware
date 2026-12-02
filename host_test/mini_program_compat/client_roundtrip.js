/* Actual pinned client functions -> mocked wx ATT transport -> production C.
 * No real WeChat, BLE radio, canvas, photo picker, ESP binary or hardware flash. */
'use strict'
const assert=require('assert/strict'),fs=require('fs'),path=require('path'),crypto=require('crypto')
const {spawn,execFileSync}=require('child_process'),readline=require('readline')
const base=__dirname,fixtures=path.join(base,'fixtures')
const source=JSON.parse(fs.readFileSync(path.join(base,'client/SOURCE.json')))
for(const name of source.copied_files){
 const data=fs.readFileSync(path.join(base,'client',path.basename(name)))
 assert.equal(crypto.createHash('sha256').update(data).digest('hex'),source.sources[name],`Unmodified real client: ${name}`)
}
execFileSync(process.execPath,[path.join(base,'prepare_fixtures.js'),'--check'],{stdio:'pipe'})
const receiver=process.argv[2]
if(!receiver||!fs.existsSync(receiver))throw new Error('Build the production C receiver bridge and pass its executable path')
const outDir=process.argv[3]||path.join(base,'results')
fs.mkdirSync(outDir,{recursive:true})
const child=spawn(receiver,[],{stdio:['pipe','pipe','inherit']})
let pending=[],closed=false,notifyHandler=null,connectionHandler=null,transportEnabled=true,failAfter=Infinity,writesThisCase=0
let trace=[],caseName='',notifyTrace=[],latest=null
const originalLog=console.log,diagnostics=[]
console.log=(...args)=>diagnostics.push(args.map(String).join(' '))
console.info=console.log
const lines=readline.createInterface({input:child.stdout})
lines.on('line',line=>{
 const task=pending.shift()
 if(!task)throw new Error(`Unexpected C output: ${line}`)
 try{const value=JSON.parse(line);latest=value;task.resolve(value)}catch(error){task.reject(error)}
})
child.on('exit',(code)=>{closed=true;while(pending.length)pending.shift().reject(new Error(`C receiver exited ${code}`))})
function rpc(command){return new Promise((resolve,reject)=>{if(closed)return reject(new Error('Receiver closed'));pending.push({resolve,reject});child.stdin.write(command+'\n')})}
const deviceId='host-only-device',serviceId='54524145-4341-5244-0000-000000000000'
const commandId='54524145-4341-5244-0000-000000000010',notifyId='54524145-4341-5244-0000-000000000011'
function emitNotifications(result){for(const [type,status] of result.notifications||[]){
 notifyTrace.push({case:caseName,type,status})
 if(notifyHandler)notifyHandler({deviceId,serviceId,characteristicId:notifyId,value:Uint8Array.from([type,status]).buffer})
}}
function success(options,result={}){queueMicrotask(()=>options.success&&options.success(result))}
global.wx={
 getDeviceInfo:()=>({platform:'android',system:'host mock Android'}),
 getSetting:options=>success(options,{authSetting:{'scope.bluetooth':true}}),
 openBluetoothAdapter:options=>success(options),getBluetoothAdapterState:options=>success(options,{available:true}),
 stopBluetoothDevicesDiscovery:options=>success(options),
 createBLEConnection:options=>success(options),closeBLEConnection:options=>success(options),
 setBLEMTU:options=>success(options,{mtu:23}),getBLEMTU:options=>success(options,{mtu:23}),
 getBLEDeviceServices:options=>success(options,{services:[{uuid:serviceId,isPrimary:true}]}),
 getBLEDeviceCharacteristics:options=>success(options,{characteristics:[
  {uuid:commandId,properties:{write:true}},{uuid:notifyId,properties:{notify:true}},
 ]}),
 notifyBLECharacteristicValueChange:options=>success(options),
 onBLECharacteristicValueChange:handler=>{notifyHandler=handler},
 offBLECharacteristicValueChange:handler=>{if(notifyHandler===handler)notifyHandler=null},
 onBLEConnectionStateChange:handler=>{connectionHandler=handler},
 offBLEConnectionStateChange:handler=>{if(connectionHandler===handler)connectionHandler=null},
 writeBLECharacteristicValue:async options=>{
  try{
   assert.equal(options.characteristicId,commandId)
   const hex=Buffer.from(options.value).toString('hex')
   if(!transportEnabled||++writesThisCase>failAfter){
    transportEnabled=false;const state=await rpc('DISCONNECT');emitNotifications(state)
    if(connectionHandler)connectionHandler({deviceId,connected:false})
    options.fail({errCode:10006,errMsg:'Host test injected ATT disconnect'});return
   }
   trace.push({case:caseName,hex})
   const result=await rpc('W '+hex)
   if(result.power_cut){
    transportEnabled=false
    if(connectionHandler)connectionHandler({deviceId,connected:false})
    options.fail({errCode:10006,errMsg:'Host NOR restore power-cut injection'});return
   }
   options.success({})
   emitNotifications(result)
  }catch(error){options.fail({errCode:10006,errMsg:error.message})}
 },
}
const ble=require('./client/traeCardBle')
const sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms))
async function waitFor(predicate){for(let n=0;n<5000;n++){const value=await rpc('STATE');if(predicate(value))return value;await sleep(1)}throw new Error('Host receiver condition timed out')}
function newCase(name){caseName=name;writesThisCase=0;failAfter=Infinity}
async function presentPending(promise,kind){
 let resolved=false;promise.then(()=>{resolved=true},()=>{})
 const value=await waitFor(state=>state.pending_generation>0)
 await sleep(5);assert.equal(resolved,false,'Sender must wait for actual device DONE, not just ACK')
 const before=notifyTrace.filter(n=>n.case===caseName&&n.type===2&&n.status===1).length
 assert.equal(before,0,'No image DONE before host presentation acknowledgement')
 const presented=await rpc('PRESENT '+value.pending_generation);emitNotifications(presented)
 const result=await promise;assert.equal(result.type,2);assert.equal(result.status,1)
 assert.equal(presented.pending_generation,0)
 assert(presented[kind].present,`${kind} decoded and committed`)
 return presented
}
async function main(){
 await rpc('CONNECT')
 let context=await ble.connectDevice({deviceId,name:'MOTE-AABBCCDDEEFF',productType:'standard'},{skipTimeSync:true})
 assert.equal(context.mtu,23)
 newCase('standard-profile')
 let result=await ble.sendConfig(context,{nickname:'林小葵',title:'产品设计师',intro:'把好奇带到身边'})
 assert.deepEqual(result,{type:1,status:1})
 let state=await rpc('STATE')
 assert.equal(state.name,'林小葵');assert.equal(state.title,'产品设计师');assert.equal(state.intro,'把好奇带到身边')
 assert(trace.filter(x=>x.case===caseName).length>1,'Real client fragmented text by negotiated ATT MTU23')
 newCase('standard-custom-png-avatar')
 const png=fs.readFileSync(path.join(fixtures,'client-avatar.png'))
 const avatar=await ble.sendAvatar(context,png)
 assert.equal(avatar.type,2);assert.equal(avatar.status,1)
 state=await rpc('STATE')
 assert(state.avatar.present)
 assert.equal(state.avatar.width,96);assert.equal(state.avatar.height,156)
 const expected=Buffer.from(fs.readFileSync(path.join(fixtures,'client-avatar-rgb565.txt'),'utf8').trim(),'hex')
 const dump=await rpc('AVATAR_HEX')
 assert.equal(dump.hex,expected.toString('hex'),'Every decoded production PNG RGB565 pixel equals actual JS encoder input expectation')
 let avatarCrc=state.avatar.crc32
 newCase('trae-name-and-eight-builtin-avatars')
 context.mtu=247
 await ble.sendConfig(context,{name:'周博博'})
 const builtinCrcs=new Set()
 for(let i=1;i<=8;i++){
  const name='avatar-'+String(i).padStart(2,'0')
  await ble.sendTraeAvatar(context,name)
  state=await rpc('STATE');assert.equal(state.avatar_name,name);assert.equal(state.name,'周博博')
  assert(state.builtin_avatar&&state.builtin_avatar.present,'Selected real built-in resource must exist')
  assert.equal(state.builtin_avatar.width,96);assert.equal(state.builtin_avatar.height,156)
  builtinCrcs.add(state.builtin_avatar.crc32)
 }
 assert.equal(builtinCrcs.size,8,'All eight real built-in avatar resources differ')
 newCase('trae-legacy-fullscreen-jpeg-without-mode-config')
 let legacy=ble.sendFullscreenImage(context,fs.readFileSync(path.join(fixtures,'photo-red.jpg')),{legacyTrae:true})
 state=await presentPending(legacy,'photo')
 assert.equal(state.photo.width,240);assert.equal(state.photo.height,320)
 const legacyWrites=trace.filter(item=>item.case===caseName)
 assert.equal(Buffer.from(legacyWrites[0].hex,'hex')[1],2,'TRAE legacy path starts directly with image, not synthetic config')
 newCase('fullscreen-jpeg-red')
 let transfer=ble.sendFullscreenImage(context,fs.readFileSync(path.join(fixtures,'photo-red.jpg')))
 state=await presentPending(transfer,'photo')
 assert.equal(state.photo.width,240);assert.equal(state.photo.height,320)
 assert(state.photo.pixel0_red>state.photo.pixel0_blue)
 assert.equal(state.avatar.crc32,avatarCrc,'Full-screen photo preserves stored custom avatar')
 const red={...state.photo}
 const pinned=await rpc('PIN');assert.equal(pinned.pinned_generation,red.generation)
 newCase('fullscreen-jpeg-blue-replaces-single-photo')
 transfer=ble.sendFullscreenImage(context,fs.readFileSync(path.join(fixtures,'photo-blue.jpg')))
 state=await presentPending(transfer,'photo')
 assert.notEqual(state.photo.generation,red.generation);assert.notEqual(state.photo.crc32,red.crc32)
 assert(state.photo.pixel0_blue>state.photo.pixel0_red)
 let blue={...state.photo}
 const lease=await rpc('PIN_STATE');assert.equal(lease.pinned_crc32,red.crc32,'Old displayed generation survives until UI releases it')
 await rpc('RELEASE '+red.generation)
 newCase('new-standard-png-preserves-existing-jpeg')
 await ble.sendAvatar(context,fs.readFileSync(path.join(fixtures,'client-avatar-second.png')))
 state=await rpc('STATE')
 assert.equal(state.photo.crc32,blue.crc32,'Uploading new standard PNG retains previous JPEG/photo pixels')
 const secondExpected=fs.readFileSync(path.join(fixtures,'client-avatar-second-rgb565.txt'),'utf8').trim()
 assert.equal((await rpc('AVATAR_HEX')).hex,secondExpected)
 assert.notEqual(state.avatar.crc32,avatarCrc);avatarCrc=state.avatar.crc32;blue={...state.photo}
 newCase('committed-photo-survives-disconnect')
 await rpc('DISCONNECT');connectionHandler({deviceId,connected:false});await rpc('CONNECT')
 context=await ble.connectDevice({deviceId,name:'MOTE-AABBCCDDEEFF',productType:'standard'},{skipTimeSync:true})
 context.mtu=247;state=await rpc('STATE');assert.equal(state.photo.generation,blue.generation);assert.equal(state.photo.crc32,blue.crc32)
 for(const kind of ['avatar','photo']){
  newCase('deferred-'+kind+'-decode-cannot-commit-or-notify-new-session')
  await rpc('DEFER_DECODE')
  const stale=kind==='avatar'?ble.sendAvatar(context,png):ble.sendFullscreenImage(context,fs.readFileSync(path.join(fixtures,'photo-red.jpg')))
  stale.catch(()=>{})
  await waitFor(value=>value.deferred_decode)
  const disconnected=await rpc('DISCONNECT');emitNotifications(disconnected);connectionHandler({deviceId,connected:false})
  await assert.rejects(stale)
  await rpc('CONNECT');context=await ble.connectDevice({deviceId,name:'MOTE-AABBCCDDEEFF',productType:'standard'},{skipTimeSync:true});context.mtu=247
  const finished=await rpc('RUN_DECODE')
  assert.equal(finished.notifications.length,0,'Old decoder cannot deliver DONE into the new BLE session')
  assert.equal(finished.photo.generation,blue.generation);assert.equal(finished.photo.crc32,blue.crc32);assert.equal(finished.avatar.crc32,avatarCrc)
 }
 newCase('profile-works-when-photo-flash-unavailable')
 await rpc('STORE_OFFLINE')
 await ble.sendConfig(context,{nickname:'林小葵',title:'内容创作',intro:'保持好奇'})
 await assert.rejects(ble.sendFullscreenImage(context,fs.readFileSync(path.join(fixtures,'photo-red.jpg'))),error=>error.notify&&error.notify.status===0x16)
 state=await rpc('STATE');assert.equal(state.name,'林小葵');assert.equal(state.title,'内容创作');assert.equal(state.intro,'保持好奇')
 await rpc('STORE_ONLINE')
 state=await rpc('STATE');assert.equal(state.photo.generation,blue.generation);assert.equal(state.photo.crc32,blue.crc32)
 newCase('jpeg-restore-write-failure-preserves-active-bank')
 await rpc('FAIL_RESTORE')
 await assert.rejects(ble.sendAvatar(context,png),error=>error.notify&&error.notify.type===2&&error.notify.status===0x16)
 state=await rpc('STATE')
 assert.equal(state.photo.generation,blue.generation);assert.equal(state.photo.crc32,blue.crc32);assert.equal(state.avatar.crc32,avatarCrc)
 newCase('jpeg-restore-power-cut-preserves-active-bank')
 await rpc('CRASH_RESTORE')
 await assert.rejects(ble.sendAvatar(context,png))
 state=await rpc('STATE')
 assert.equal(state.photo.generation,blue.generation);assert.equal(state.photo.crc32,blue.crc32);assert.equal(state.avatar.crc32,avatarCrc)
 transportEnabled=true;await rpc('CONNECT')
 context=await ble.connectDevice({deviceId,name:'MOTE-AABBCCDDEEFF',productType:'standard'},{skipTimeSync:true})
 newCase('incomplete-att-transfer-preserves-previous-photo')
 context.mtu=23;failAfter=10
 let rejected=false
 try{await ble.sendFullscreenImage(context,fs.readFileSync(path.join(fixtures,'photo-red.jpg')),{retryChunks:false})}catch(error){rejected=true}
 assert(rejected,'Actual client promise rejects injected BLE disconnection')
 state=await rpc('REBOOT')
 assert.equal(state.photo.generation,blue.generation);assert.equal(state.photo.crc32,blue.crc32)
 assert.equal(state.avatar.crc32,avatarCrc)
 const report={test:'Pinned real mini-program JS -> host wx ATT/notify mock -> production C protocol/store/image wrapper',
  client_revision:source.revision,client_source_sha256:source.sources,
  production_receiver_sha256:Object.fromEntries(['protocol','receiver','store','images','avatars'].map(kind=>{const name=`passport_card_${kind}.c`;return [name,crypto.createHash('sha256').update(fs.readFileSync(path.join(base,'../../main',name))).digest('hex')]})),
  fixture_sha256:Object.fromEntries(fs.readdirSync(fixtures).map(name=>[name,crypto.createHash('sha256').update(fs.readFileSync(path.join(fixtures,name))).digest('hex')])),
  not_real_wechat:true,not_real_ble_or_esp_chip:true,no_device_flash:true,
  jpeg_adapter:'Host libjpeg-turbo boundary; production JPEG wrapper executed, not ESP precompiled codec binary',
  standard_profile:true,actual_client_rgb_png_encoder:true,custom_png_exact_rgb565_pixels:true,
  trae_name_and_all_eight_avatars:true,trae_legacy_jpeg_without_mode_config:true,jpeg_single_photo_replacement:true,
  image_done_requires_presentation:true,old_generation_pinned_until_release:true,
  new_png_preserves_existing_jpeg:true,deferred_avatar_and_photo_cannot_commit_to_new_session:true,photo_flash_unavailable_profile_still_works:true,jpeg_restore_write_failure_preserves_active:true,jpeg_restore_power_cut_preserves_active:true,
  interrupted_transfer_and_reboot_preserve_previous:true,att_writes:trace.length,
  production_png_decodes:state.png_decodes,production_jpeg_decodes:state.jpeg_decodes,
  notifications:notifyTrace,diagnostics,
 }
 fs.writeFileSync(path.join(outDir,'report.json'),JSON.stringify(report,null,2)+'\n')
 fs.writeFileSync(path.join(outDir,'actual-client-att.json'),JSON.stringify({client_revision:source.revision,writes:trace},null,2)+'\n')
 process.stdout.write(`mini-program production bridge PASS: ${trace.length} real JS ATT writes; PNG/JPEG/avatar/profile/replacement/interruption verified\n`)
 await rpc('EXIT');child.stdin.end()
}
main().catch(async error=>{process.stderr.write(error.stack+'\n');if(!closed)child.kill();process.exitCode=1}).finally(()=>{console.log=originalLog})
