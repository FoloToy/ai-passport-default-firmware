/* Run the actual pinned mini-program PNG encoder on deterministic canvas pixels.
 * The pixels stand in for canvasGetImageData only; this is not WeChat execution. */
const fs=require('fs'),path=require('path'),crypto=require('crypto'),assert=require('assert/strict')
const check=process.argv.includes('--check')
const emit=(file,data)=>check?assert.deepEqual(fs.readFileSync(file),Buffer.from(data),file):fs.writeFileSync(file,data)
const {encodeAvatarPng}=require('./client/avatarPng')
const out=path.join(__dirname,'fixtures')
fs.mkdirSync(out,{recursive:true})
const rgba=new Uint8Array(96*156*4),expected=new Uint8Array(96*156*2)
for(let y=0;y<156;y++)for(let x=0;x<96;x++){
  const i=(y*96+x)*4
  rgba[i]=(x*3+y)&255;rgba[i+1]=(y*5)&255;rgba[i+2]=(x*7)&255
  rgba[i+3]=(x+y)%5===0?128:255
  const alpha=rgba[i+3]/255
  const [r,g,b]=[0,1,2].map(c=>Math.round(rgba[i+c]*alpha+255*(1-alpha)))
  const rgb565=((r>>3)<<11)|((g>>2)<<5)|(b>>3),p=(y*96+x)*2
  expected[p]=rgb565&255;expected[p+1]=rgb565>>8
}
const png=encodeAvatarPng(rgba)
emit(path.join(out,'client-avatar.png'),png)
emit(path.join(out,'client-avatar-rgb565.txt'),Buffer.from(expected).toString('hex')+'\n')
const sha=data=>crypto.createHash('sha256').update(data).digest('hex')
emit(path.join(out,'avatar-source.json'),JSON.stringify({
  input:'Deterministic RGBA canvas pixels; x0..95,y0..155; r=(3x+y)&255,g=5y&255,b=7x&255,a=(x+y)%5?255:128',
  encoder:'Unmodified client/avatarPng.js encodeAvatarPng(rgba), RGB8 white compositing',
  width:96,height:156,png_bytes:png.length,png_sha256:sha(png),
  expected_rgb565_sha256:sha(expected),canvas_and_photo_picker:'Host pixel fixture only, not a real wx canvas or media picker',
},null,2)+'\n')
console.log('Actual client PNG encoder:',png.length,'bytes SHA256',sha(png))

// A visibly different later selection, passed through the same real encoder.
const second=new Uint8Array(rgba.length),secondExpected=new Uint8Array(expected.length)
for(let i=0;i<second.length;i+=4){
 second[i]=32;second[i+1]=184;second[i+2]=112;second[i+3]=255
 const color=((32>>3)<<11)|((184>>2)<<5)|(112>>3),at=i/2
 secondExpected[at]=color&255;secondExpected[at+1]=color>>8
}
emit(path.join(out,'client-avatar-second.png'),encodeAvatarPng(second))
emit(path.join(out,'client-avatar-second-rgb565.txt'),Buffer.from(secondExpected).toString('hex')+'\n')
