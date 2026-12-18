#ifndef MINIBOT_WEB_PAGE_H_
#define MINIBOT_WEB_PAGE_H_

#include "config.h"

#define MINIBOT_WEB_STR_IMPL_(x) #x
#define MINIBOT_WEB_STR_(x) MINIBOT_WEB_STR_IMPL_(x)

// 手机/电脑浏览器控制面板（完整保留原 MiniBot 功能 + 新增小智 AI 语音对话联动按钮与状态显示）
static const char MINIBOT_INDEX_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="zh"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>MiniBot × 小智AI</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;font-family:system-ui,sans-serif;background:#111;color:#eee}
header{padding:8px 12px;background:#1d1d1d;display:flex;justify-content:space-between;align-items:center;gap:8px}
h1{font-size:17px;margin:0;white-space:nowrap}#st{font-size:12px;color:#9c9;text-align:right}
.wrap{max-width:720px;margin:auto;padding:8px}
#camBox{width:100%;background:#000;border-radius:8px;min-height:180px;display:flex;align-items:center;justify-content:center;overflow:hidden;position:relative}
#cam{width:100%;display:none}
#camTip{color:#777;font-size:14px}
.card{background:#1d1d1d;border-radius:10px;padding:10px;margin:8px 0}
.card h3{margin:0 0 8px;font-size:14px;color:#aaa}
button{background:#2d6cdf;color:#fff;border:0;border-radius:8px;padding:9px 12px;margin:3px;font-size:14px;cursor:pointer}
button.g{background:#3a3a3a}button.r{background:#c33}button.ai{background:#188050}
#pad{width:200px;height:200px;border-radius:50%;background:#222;border:2px solid #444;margin:auto;position:relative;touch-action:none}
#knob{width:70px;height:70px;border-radius:50%;background:#2d6cdf;position:absolute;left:65px;top:65px}
.row{display:flex;flex-wrap:wrap;align-items:center}
#meter{height:10px;background:#333;border-radius:5px;overflow:hidden;flex:1;margin-left:8px}
#mbar{height:100%;width:0;background:#4c4}
#radar{width:120px;height:120px}
</style></head><body>
<header><h1>🤖 MiniBot × 小智AI</h1><span id="st">连接中...</span></header>
<div class="wrap">
<div class="card"><h3>小智 AI 语音助手</h3>
 <div class="row">
  <button class="ai" onclick="cmd('chat')">🎙 唤醒 / 打断小智对话</button>
  <span id="xzSt" style="margin-left:8px;font-size:13px;color:#9cf">状态: --</span>
 </div>
</div>
<div class="card"><h3>视频画面</h3>
 <div id="camBox"><img id="cam" alt="摄像头"><span id="camTip">视频已关闭（未调用摄像头）</span></div>
 <div class="row" style="margin-top:8px">
  <button id="camBtn" onclick="toggleCam()">▶ 开启视频</button>
  <button class="g" onclick="cmd('res&s=qvga')">320x240</button><button class="g" onclick="cmd('res&s=vga')">640x480</button>
  <button class="g" onclick="cmd('res&s=svga')">800x600</button><button class="g" onclick="window.open('/capture')">拍照</button>
 </div>
</div>
<div class="card"><h3>行走（拖动摇杆）</h3>
 <div id="pad"><div id="knob"></div></div>
 <div class="row" style="justify-content:center;margin-top:8px">
  <button class="g" onclick="cmd('turn&deg=90')">↺ 左转90°</button>
  <button class="r" onclick="cmd('stop')">停止</button>
  <button class="g" onclick="cmd('turn&deg=-90')">右转90° ↻</button>
  <button class="g" onclick="cmd('turn&deg=180')">掉头</button>
 </div>
 <div class="row">速度 <input id="spd" type="range" min="30" max="100" value="70" style="flex:1"></div>
</div>
<div class="card"><h3>表情</h3><div id="emos" class="row"></div></div>
<div class="card"><h3>本地音效与短语</h3><div id="clips" class="row"></div>
 <div class="row"><button class="g" onclick="cmd('chirp&mood=hello')">嘀~</button><button class="g" onclick="cmd('chirp&mood=happy')">开心音</button>
 <button class="g" onclick="cmd('chirp&mood=question')">疑问音</button><button class="g" onclick="cmd('chirp&mood=babble')">叽叽喳喳</button>
 <button class="g" onclick="cmd('chirp&mood=sad')">难过音</button></div>
 <div class="row">音量 <input id="vol" type="range" min="0" max="100" style="flex:1" onchange="cmd('vol&v='+this.value)"></div>
</div>
<div class="card"><h3>听觉 / 四麦声源定位</h3>
 <div class="row"><svg id="radar" viewBox="-60 -60 120 120"><circle r="55" fill="#222" stroke="#444"/><text y="-44" text-anchor="middle" fill="#888" font-size="10">前</text>
 <line id="ray" x1="0" y1="0" x2="0" y2="-50" stroke="#4c4" stroke-width="4" stroke-linecap="round"/><circle r="5" fill="#2d6cdf"/></svg>
 <div style="flex:1;padding-left:10px"><div class="row">音量<div id="meter"><div id="mbar"></div></div></div>
 <div id="ang" style="margin:6px 0">方向: --</div>
 <label><input type="checkbox" id="follow" onchange="cmd('follow&on='+(this.checked?1:0))"> 听到声音自动转向</label><br>
 <button id="recBtn" class="g" onclick="rec()">录 3 秒试听</button><audio id="au" controls style="width:100%;margin-top:6px"></audio></div></div>
</div>
</div>
<script>
const $=id=>document.getElementById(id);
function cmd(q){return fetch('/cmd?act='+q).catch(()=>{});}
let camOn=false;
function toggleCam(){
 camOn=!camOn;
 const img=$('cam'),tip=$('camTip'),btn=$('camBtn');
 if(camOn){
  tip.style.display='none';img.style.display='block';
  const host=location.hostname.includes(':')&&!location.hostname.startsWith('[')?'['+location.hostname+']':location.hostname;
  img.src=location.protocol+'//'+host+':)HTML" MINIBOT_WEB_STR_(MINIBOT_STREAM_PORT) R"HTML(/stream?t='+Date.now();
  btn.textContent='⏹ 关闭视频';btn.className='r';
 }else{
  img.removeAttribute('src');img.style.display='none';
  tip.style.display='block';
  btn.textContent='▶ 开启视频';btn.className='';
  cmd('cam&on=0');
 }
}
window.addEventListener('beforeunload',()=>{if(camOn)navigator.sendBeacon('/cmd?act=cam&on=0');});
const EMO={neutral:'😐 平静',happy:'😊 开心',sad:'😢 难过',angry:'😠 生气',surprised:'😮 惊讶',sleepy:'😴 困',love:'😍 喜欢',listen:'👂 倾听',dizzy:'😵 晕'};
for(const k in EMO){const b=document.createElement('button');b.className='g';b.textContent=EMO[k];b.onclick=()=>cmd('emo&name='+k);$('emos').appendChild(b);}
let clipsLoaded=false;
async function poll(){try{const s=await (await fetch('/status')).json();
 const batStr=s.batEn?`🔋${s.bat.toFixed(2)}V ${s.batPct}% | `:'';
 $('st').textContent=batStr+s.emo+(s.es7210?'':' | ⚠麦克风未检测到')+(s.cam?'':' | ⚠摄像头未就绪');
 if(s.xz)$('xzSt').textContent='状态: '+s.xz;
 const p=Math.max(0,Math.min(100,(s.lvl-s.noise)*3));$('mbar').style.width=p+'%';
 $('ang').textContent='方向: '+s.ang.toFixed(0)+'°  (左正右负)';
 const a=s.ang*Math.PI/180;$('ray').setAttribute('x2',-Math.sin(a)*50);$('ray').setAttribute('y2',-Math.cos(a)*50);
 $('follow').checked=s.follow;if(document.activeElement!==$('vol'))$('vol').value=s.vol;
 if(!clipsLoaded){clipsLoaded=true;s.clips.forEach(c=>{const b=document.createElement('button');b.textContent=c.t;b.onclick=()=>cmd('say&clip='+c.n);$('clips').appendChild(b);});}
}catch(e){$('st').textContent='连接断开';}}
setInterval(poll,500);poll();
let lastAudioUrl=null;
async function rec(){const btn=$('recBtn');btn.disabled=true;btn.textContent='录音中...';
 try{const r=await fetch('/audio.wav?sec=3');if(!r.ok)throw new Error('HTTP '+r.status);
  if(lastAudioUrl)URL.revokeObjectURL(lastAudioUrl);
  lastAudioUrl=URL.createObjectURL(await r.blob());$('au').src=lastAudioUrl;$('au').play();
 }catch(e){btn.textContent='录音失败';setTimeout(()=>{btn.textContent='录 3 秒试听';btn.disabled=false;},1500);return;}
 btn.textContent='录 3 秒试听';btn.disabled=false;}
const pad=$('pad'),knob=$('knob');let drag=false,jx=0,jy=0,timer=null;
function setKnob(x,y){knob.style.left=(65+x*65)+'px';knob.style.top=(65+y*65)+'px';}
function move(e){const r=pad.getBoundingClientRect();const t=e.touches?e.touches[0]:e;
 let x=(t.clientX-r.left-100)/65,y=(t.clientY-r.top-100)/65;const m=Math.hypot(x,y);if(m>1){x/=m;y/=m;}jx=x;jy=y;setKnob(x,y);e.preventDefault();}
function send(){const s=+$('spd').value;const f=-jy*s,t=jx*s*0.7;
 cmd('drive&l='+Math.round(f+t)+'&r='+Math.round(f-t));}
function start(e){drag=true;move(e);send();timer=setInterval(send,150);}
function end(){if(!drag)return;drag=false;clearInterval(timer);jx=jy=0;setKnob(0,0);cmd('stop');}
pad.addEventListener('touchstart',start);pad.addEventListener('touchmove',move);pad.addEventListener('touchend',end);
pad.addEventListener('mousedown',start);window.addEventListener('mousemove',e=>{if(drag)move(e)});window.addEventListener('mouseup',end);
</script></body></html>)HTML";

#endif  // MINIBOT_WEB_PAGE_H_
