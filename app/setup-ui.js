"use strict";
const fs = (() => { try { return require("node:fs"); } catch { return require("original-fs"); } })();
const path = require("node:path");

function embedAsset(relPath, mime) {
  try {
    const b = fs.readFileSync(path.join(__dirname, relPath));
    return `data:${mime};base64,${b.toString("base64")}`;
  } catch {
    return "";
  }
}

/** Builds the shared frameless ocean Setup HTML used by both the standalone WebView2 installer and Electron's asset verifier. */
function renderSetupHtml({ version, mode = "repair", defaultDir = "" } = {}) {
  const logoSrc = embedAsset("build/sitelogo.png", "image/png");
  const fontSrc = embedAsset("build/valorant.ttf", "font/ttf");
  const interSrc = embedAsset("build/fonts/Inter.woff2", "font/woff2");
  const cfgJson = JSON.stringify({
    version: String(version || "1.0.0"),
    mode,
    defaultDir: String(defaultDir || ""),
  });

  return `<!doctype html><html><head><meta charset="utf-8"><title>BlupBlup Setup</title><style>
${fontSrc ? `@font-face{font-family:"Valorant";src:url("${fontSrc}") format("truetype");font-weight:400;font-style:normal;font-display:block}` : ""}
${interSrc ? `@font-face{font-family:"Inter";src:url("${interSrc}") format("woff2");font-weight:100 900;font-display:swap}` : ""}
*{box-sizing:border-box}
[hidden]{display:none!important}
html,body{margin:0;width:100%;height:100%;overflow:hidden;background:transparent;color:#f0f9ff;font:14px "Inter","Segoe UI Variable Text","Segoe UI",system-ui,sans-serif;user-select:none;cursor:default}
.shell{position:relative;width:100%;height:100%;border-radius:18px;overflow:hidden;background:radial-gradient(ellipse at 50% 24%,#0b3b62 0%,#051b30 50%,#020c18 100%);border:1px solid rgba(125,211,252,0.22);box-shadow:0 24px 64px rgba(0,0,0,0.65);display:flex;flex-direction:column;transition:opacity .5s ease,transform .52s cubic-bezier(.22,1,.36,1),clip-path .56s cubic-bezier(.4,0,.2,1);clip-path:circle(145% at 50% 50%)}
.shell.closing{opacity:0;transform:scale(0.95);clip-path:circle(0% at 50% 50%);pointer-events:none}
#ocean{position:absolute;inset:0;width:100%;height:100%;z-index:0;pointer-events:none}
.wave-fade{position:absolute;inset:0;z-index:20;pointer-events:none;opacity:0;display:flex;align-items:center;justify-content:center;transition:opacity .25s ease}
.shell.closing .wave-fade{opacity:1}
.ripple{position:absolute;border-radius:50%;border:2px solid rgba(125,211,252,0.65);width:90px;height:90px;transform:scale(0.4);opacity:0}
.shell.closing .ripple.r1{animation:rip .54s cubic-bezier(.16,1,.3,1) forwards}
.shell.closing .ripple.r2{animation:rip .54s .09s cubic-bezier(.16,1,.3,1) forwards}
.shell.closing .ripple.r3{animation:rip .54s .18s cubic-bezier(.16,1,.3,1) forwards}
@keyframes rip{0%{transform:scale(0.4);opacity:.95}100%{transform:scale(7.2);opacity:0}}
.topbar{position:relative;z-index:5;height:46px;display:flex;align-items:center;justify-content:space-between;padding:0 16px;-webkit-app-region:drag}
.icon-btn{width:30px;height:30px;border:0;border-radius:999px;background:transparent;color:#93c5e6;display:flex;align-items:center;justify-content:center;cursor:pointer;-webkit-app-region:no-drag;transition:background .15s,color .15s}
.icon-btn:hover{background:rgba(56,189,248,0.18);color:#fff}
.icon-btn.close:hover{background:rgba(244,63,94,0.28);color:#fff}
.win-btns{display:flex;gap:4px;-webkit-app-region:no-drag}
main{position:relative;z-index:4;flex:1;min-height:0;display:flex;flex-direction:column;align-items:center;justify-content:center;padding:0 32px 6px;text-align:center}
.orb-wrap{position:relative;width:118px;height:118px;display:flex;align-items:center;justify-content:center;margin-bottom:8px;animation:bob 5.5s ease-in-out infinite;flex-shrink:0}
.orb-glow{position:absolute;inset:10px;border-radius:50%;background:radial-gradient(circle,rgba(56,189,248,0.42) 0%,rgba(14,165,233,0.14) 52%,transparent 74%);filter:blur(10px);pointer-events:none}
.orb{position:relative;width:112px;height:112px;border-radius:50%;overflow:hidden;-webkit-mask-image:radial-gradient(circle,#000 46%,transparent 71%);mask-image:radial-gradient(circle,#000 46%,transparent 71%)}
.orb img{width:100%;height:100%;object-fit:cover;transform:scale(1.42)}
@keyframes bob{0%,100%{transform:translateY(0)}50%{transform:translateY(-5px)}}
h1{margin:0 0 5px;font-family:"Valorant","Segoe UI",sans-serif;font-size:36px;line-height:1.06;letter-spacing:.08em;color:#f8fcff;text-shadow:0 6px 28px rgba(56,189,248,0.35)}
.sub{margin:0 0 18px;color:#8cb8d6;font-size:13px;max-width:360px;line-height:1.4;font-weight:400}
.pill-row{display:flex;gap:10px;align-items:center;justify-content:center}
.pill{border:0;border-radius:999px;padding:12.5px 32px;font:600 13.5px/1 inherit;cursor:pointer;transition:transform .14s,filter .14s,background .15s,border-color .15s}
.pill.primary{background:#f0f9ff;color:#031322;font-weight:700;box-shadow:0 8px 26px rgba(56,189,248,0.28)}
.pill.primary:hover:not(:disabled){transform:translateY(-1px);filter:brightness(1.06)}
.pill.primary:disabled{opacity:.6;cursor:default;transform:none}
.pill.sec{background:rgba(4,18,32,0.72);color:#d7effe;border:1px solid rgba(125,211,252,0.22);padding:12px 24px}
.pill.sec:hover{background:rgba(14,45,74,0.78);border-color:rgba(125,211,252,0.45)}
.prog{width:100%;max-width:348px;margin-top:18px}
.prog[hidden]{display:none}
.prog-top{display:flex;justify-content:space-between;font-size:12px;color:#bae6fd;margin-bottom:6px;font-variant-numeric:tabular-nums}
.bar{height:4.5px;background:rgba(125,211,252,0.14);border-radius:999px;overflow:hidden;position:relative}
.bar i{position:absolute;left:0;top:0;bottom:0;width:0;background:linear-gradient(90deg,#0284c7,#38bdf8,#7dd3fc);border-radius:999px;transition:width .24s ease}
.bar.busy i{width:34%!important;animation:slide 1.15s ease-in-out infinite}
.bar.paused i{background:#64748b}
@keyframes slide{0%{left:-34%}100%{left:100%}}
.prog-sub{display:flex;justify-content:space-between;margin-top:6px;font-size:11.5px;color:#7fb2d1;font-variant-numeric:tabular-nums;min-height:15px}
.opt-panel{width:100%;max-width:376px;margin-top:14px;padding:12px 14px;border-radius:14px;background:rgba(3,14,26,0.84);border:1px solid rgba(125,211,252,0.2);font-size:12px;color:#b8dcf2;text-align:left;display:flex;flex-direction:column;gap:8px;backdrop-filter:blur(8px)}
.opt-panel[hidden]{display:none}
.dir-row{display:flex;gap:6px;align-items:center}
.dir-box{flex:1;min-width:0;padding:6px 9px;border-radius:8px;background:rgba(8,29,50,0.8);border:1px solid rgba(125,211,252,0.18);color:#e0f2fe;font:11.5px/1.3 "Segoe UI",sans-serif;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.dir-btn{border:1px solid rgba(125,211,252,0.28);background:rgba(14,165,233,0.16);color:#e0f2fe;border-radius:8px;padding:6px 10px;font:600 11.5px/1 inherit;cursor:pointer}
.dir-btn:hover{background:rgba(56,189,248,0.28)}
.chk-row{display:flex;gap:14px;flex-wrap:wrap;align-items:center;font-size:11.5px;color:#9cc7e2}
.chk{display:inline-flex;align-items:center;gap:6px;cursor:pointer}
.chk input{accent-color:#38bdf8;margin:0;cursor:pointer}
.note{width:100%;max-width:376px;margin-top:10px;background:rgba(28,12,18,0.88);border:1px solid rgba(251,113,133,0.42);border-radius:12px;padding:9px 12px;text-align:left;max-height:112px;overflow:auto}
.note[hidden]{display:none}
.note b{display:block;font-size:12px;color:#fecdd3;margin-bottom:2px}
.note div{font-size:11.5px;color:#e2e8f0;line-height:1.35}
.note small{display:block;margin-top:3px;font:10px Consolas,monospace;color:#94a3b8;overflow-wrap:anywhere;max-height:28px;overflow:hidden}
.note-acts{display:flex;gap:8px;margin-top:6px}
.mini-btn{border:0;border-radius:999px;padding:5px 12px;font:600 11px/1 inherit;background:#ff4655;color:#fff;cursor:pointer}
.mini-btn[hidden]{display:none}
footer{position:relative;z-index:5;flex-shrink:0;padding:4px 24px 18px;display:flex;justify-content:center}
.lang-wrap{position:relative;display:inline-flex;justify-content:center}
.lang-pill{min-width:134px;background:rgba(4,16,29,0.72);border:1px solid rgba(125,211,252,0.2);color:#e0f2fe;border-radius:999px;padding:9px 18px;font:600 12.5px/1 inherit;cursor:pointer;display:inline-flex;align-items:center;justify-content:space-between;gap:10px;transition:border-color .15s,background .15s}
.lang-pill:hover{border-color:rgba(56,189,248,0.55);background:rgba(7,28,48,0.86)}
.lang-menu{position:absolute;bottom:calc(100% + 6px);left:50%;transform:translateX(-50%);min-width:138px;background:rgba(4,17,31,0.96);border:1px solid rgba(125,211,252,0.28);border-radius:12px;padding:4px;box-shadow:0 12px 30px rgba(0,0,0,0.55);z-index:12}
.lang-menu[hidden]{display:none}
.lang-opt{width:100%;border:0;background:transparent;color:#cbe7f9;padding:7px 11px;border-radius:8px;font:600 12px/1 inherit;text-align:left;cursor:pointer;display:flex;justify-content:space-between;align-items:center}
.lang-opt:hover{background:rgba(56,189,248,0.18);color:#fff}
.lang-opt.active{color:#38bdf8}
</style></head><body>
<div class="shell" id="shell">
  <canvas id="ocean" aria-hidden="true"></canvas>
  <div class="wave-fade" aria-hidden="true"><div class="ripple r1"></div><div class="ripple r2"></div><div class="ripple r3"></div></div>
  <div class="topbar" id="dragbar">
    <button class="icon-btn" id="snd" title="Ses / Sound" aria-label="Sound">
      <svg id="snd-on" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M11 5L6 9H2v6h4l5 4V5z"/><path d="M15.54 8.46a5 5 0 0 1 0 7.07"/><path d="M19.07 4.93a10 10 0 0 1 0 14.14"/></svg>
      <svg id="snd-off" hidden width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M11 5L6 9H2v6h4l5 4V5z"/><line x1="23" y1="9" x2="17" y2="15"/><line x1="17" y1="9" x2="23" y2="15"/></svg>
    </button>
    <div class="win-btns">
      <button class="icon-btn" id="min" aria-label="Minimize"><svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.1"><line x1="5" y1="12" x2="19" y2="12"/></svg></button>
      <button class="icon-btn close" id="q" aria-label="Close"><svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.1"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg></button>
    </div>
  </div>
  <main>
    <div class="orb-wrap">
      <div class="orb-glow"></div>
      <div class="orb">${logoSrc ? `<img src="${logoSrc}" alt="BlupBlup">` : ""}</div>
    </div>
    <h1>BLUPBLUP</h1>
    <p class="sub" id="sub"></p>
    <div class="pill-row">
      <button class="pill primary" id="go"></button>
      <button class="pill sec" id="optBtn"></button>
    </div>
    <div class="prog" id="prog" hidden>
      <div class="prog-top"><span id="n"></span><span id="pc"></span></div>
      <div class="bar busy" id="bar"><i id="b"></i></div>
      <div class="prog-sub"><span id="z"></span><span id="s"></span></div>
    </div>
    <div class="opt-panel" id="optPanel" hidden>
      <div class="dir-row">
        <div class="dir-box" id="dirVal"></div>
        <button class="dir-btn" id="browseBtn" hidden></button>
      </div>
      <div class="chk-row" id="chkRow">
        <label class="chk"><input type="checkbox" id="chkDesk" checked><span id="lblDesk"></span></label>
        <label class="chk"><input type="checkbox" id="chkLaunch" checked><span id="lblLaunch"></span></label>
      </div>
      <div id="optNote" style="opacity:.78;font-size:11.5px;line-height:1.4"></div>
    </div>
    <div class="note" id="e" hidden>
      <b id="et"></b><div id="ed"></div><small id="ex"></small>
      <div class="note-acts"><button class="mini-btn" id="a" hidden></button><button class="mini-btn" id="r" hidden></button></div>
    </div>
  </main>
  <footer>
    <div class="lang-wrap">
      <div class="lang-menu" id="langMenu" hidden>
        <button class="lang-opt" data-lang="tr"><span>Türkçe</span><span class="ck">✓</span></button>
        <button class="lang-opt" data-lang="en"><span>English</span><span class="ck">✓</span></button>
      </div>
      <button class="lang-pill" id="langBtn"><span id="langLbl">Türkçe</span><svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><polyline points="6 9 12 15 18 9"/></svg></button>
    </div>
  </footer>
</div>
<script>
const CFG=${cfgJson};
const $=id=>document.getElementById(id);
let lang=navigator.language&&navigator.language.toLowerCase().startsWith("tr")?"tr":"en";
const L={
  tr:{
    sub:"Otomatik kurulum ve oyun dosyaları · v"+CFG.version,
    install:"Kur",installing:"Kuruluyor…",retry:"Tekrar Dene",opt:"Seçenekler",
    browse:"Değiştir",desk:"Masaüstü kısayolu",launch:"Bitince başlat",
    optNote:"Oyun istemcisi ve haritalar kalıcı kaydedilir; sonraki açılışlar anında başlar.",
    chk:"Dosyalar kontrol ediliyor…",conn:"Sunucuya bağlanılıyor…",client:"İstemci indiriliyor",extract:"İstemci kuruluyor…",
    dl:"Harita ve kaplamalar indiriliyor",fin:"Tamamlanıyor…",done:"Kurulum tamamlandı!",paused:"İndirme duraklatıldı",
    admin:"Yönetici olarak başlat",lang:"Türkçe",lt:"1 dk altında"
  },
  en:{
    sub:"Automatic setup & game assets · v"+CFG.version,
    install:"Install",installing:"Installing…",retry:"Retry",opt:"Options",
    browse:"Browse",desk:"Desktop shortcut",launch:"Launch after setup",
    optNote:"Client, maps and skins are saved locally so future launches open instantly.",
    chk:"Checking installed files…",conn:"Connecting to server…",client:"Downloading client",extract:"Extracting client…",
    dl:"Downloading maps & assets",fin:"Finishing up…",done:"Installation complete!",paused:"Download paused",
    admin:"Restart as admin",lang:"English",lt:"less than 1 min"
  }
};

function createHost(){
  if(window.gameFiles){
    return {
      start:(opts)=>window.gameFiles.retry(opts),
      quit:()=>window.gameFiles.quit(),
      minimize:()=>window.gameFiles.minimize(),
      admin:()=>window.gameFiles.admin(),
      browse:()=>{},
      drag:()=>{},
      onState:(cb)=>window.gameFiles.onState(cb)
    };
  }
  const cbs=[];
  if(window.chrome&&window.chrome.webview){
    window.chrome.webview.addEventListener("message",(e)=>{for(const cb of cbs)cb(e.data);});
  }
  const post=(type,payload)=>{if(window.chrome&&window.chrome.webview)window.chrome.webview.postMessage({type,...(payload||{})});};
  return {
    start:(opts)=>post("start",opts),
    quit:()=>post("quit"),
    minimize:()=>post("minimize"),
    admin:()=>post("admin"),
    browse:()=>post("browse"),
    drag:()=>post("drag"),
    onState:(cb)=>cbs.push(cb)
  };
}
const HOST=createHost();

let currentState="idle";
let installDir=CFG.defaultDir||"%LOCALAPPDATA%\\\\Programs\\\\BlupBlup";
function applyLang(){
  const t=L[lang];
  $("sub").textContent=t.sub;
  $("optBtn").textContent=t.opt;
  $("browseBtn").textContent=t.browse;
  $("lblDesk").textContent=t.desk;
  $("lblLaunch").textContent=t.launch;
  $("optNote").textContent=t.optNote;
  $("a").textContent=t.admin;
  $("r").textContent=t.retry;
  $("langLbl").textContent=t.lang;
  $("browseBtn").hidden=CFG.mode!=="installer";
  $("chkRow").hidden=CFG.mode!=="installer";
  $("dirVal").textContent=installDir;
  for(const b of document.querySelectorAll(".lang-opt")){
    const active=b.dataset.lang===lang;
    b.classList.toggle("active",active);
    b.querySelector(".ck").style.visibility=active?"visible":"hidden";
  }
  if(currentState==="idle")$("go").textContent=t.install;
  else if(currentState==="error")$("go").textContent=t.retry;
  else $("go").textContent=t.installing;
}
$("langBtn").onclick=(e)=>{e.stopPropagation();$("langMenu").hidden=!$("langMenu").hidden;};
for(const b of document.querySelectorAll(".lang-opt")){
  b.onclick=()=>{lang=b.dataset.lang;$("langMenu").hidden=true;applyLang();};
}
addEventListener("click",()=>{$("langMenu").hidden=true;});
$("optBtn").onclick=()=>{
  $("e").hidden=true;
  $("optPanel").hidden=!$("optPanel").hidden;
};
$("browseBtn").onclick=()=>HOST.browse();

$("dragbar").addEventListener("mousedown",(e)=>{
  if(e.button!==0||e.target.closest("button"))return;
  HOST.drag();
});

const size=n=>n>=1073741824?(n/1073741824).toFixed(2)+" GB":(n/1048576).toFixed(0)+" MB";
const left=s=>s<60?L[lang].lt:"~"+Math.ceil(s/60)+(lang==="tr"?" dk":" min");
let sT=0,sB=0,speed=0,since=0,lastP=0;
function busy(text){
  $("prog").hidden=false;
  $("bar").classList.remove("paused");$("bar").classList.add("busy");
  $("n").textContent=text;$("pc").textContent="";$("z").textContent="";$("s").textContent="";
  $("go").disabled=true;$("go").textContent=L[lang].installing;
}
function clearNote(){$("e").hidden=true;$("r").hidden=true;$("a").hidden=true;}

let ac=null,masterGain=null,muted=false;
function startOceanAudio(){
  if(ac||muted)return;
  try{
    ac=new (window.AudioContext||window.webkitAudioContext)();
    const buf=ac.createBuffer(2,ac.sampleRate*5,ac.sampleRate);
    for(let ch=0;ch<2;ch++){
      const d=buf.getChannelData(ch);
      let last=0,surf=0;
      for(let i=0;i<d.length;i++){
        const w=Math.random()*2-1;
        last=(last+0.018*w)/1.018;
        surf=(surf+0.004*w)/1.004;
        d[i]=(last*1.8+surf*2.6);
      }
    }
    const src=ac.createBufferSource();src.buffer=buf;src.loop=true;
    const filt=ac.createBiquadFilter();filt.type="lowpass";filt.frequency.value=360;filt.Q.value=0.7;
    const lfo=ac.createOscillator();lfo.frequency.value=0.11;
    const lfoGain=ac.createGain();lfoGain.gain.value=190;
    lfo.connect(lfoGain);lfoGain.connect(filt.frequency);
    masterGain=ac.createGain();masterGain.gain.value=0.16;
    src.connect(filt);filt.connect(masterGain);masterGain.connect(ac.destination);
    src.start();lfo.start();
    if(ac.state==="suspended")ac.resume().catch(()=>{});
  }catch{}
}
function toggleSound(){
  muted=!muted;
  $("snd-on").hidden=muted;$("snd-off").hidden=!muted;
  if(!ac&&!muted)startOceanAudio();
  if(masterGain&&ac)masterGain.gain.setTargetAtTime(muted?0:0.16,ac.currentTime,0.12);
}
$("snd").onclick=toggleSound;
window.addEventListener("pointerdown",()=>{if(!muted){if(!ac)startOceanAudio();else if(ac.state==="suspended")ac.resume().catch(()=>{});}});
startOceanAudio();

let closedSent=false;
function fadeAndClose(quitNow){
  if(closedSent)return;
  closedSent=true;
  $("shell").classList.add("closing");
  if(masterGain&&ac)try{masterGain.gain.setTargetAtTime(0,ac.currentTime,0.14);}catch{}
  if(quitNow)setTimeout(()=>HOST.quit(),540);
}

HOST.onState(s=>{
  if(!s)return;
  if(s.dir){installDir=s.dir;$("dirVal").textContent=installDir;}
  if(s.status==="dir"){return;}
  if(s.status==="closing"){fadeAndClose(false);return;}
  if(s.status==="idle"){currentState="idle";$("go").disabled=false;$("prog").hidden=true;clearNote();applyLang();return;}
  currentState=s.status;
  if(s.status==="checking"||s.status==="connecting"||s.status==="extracting"){
    clearNote();$("optPanel").hidden=true;
    if(s.status==="extracting"&&s.total>0){
      const p=Math.min(1,s.done/s.total);lastP=p;
      $("prog").hidden=false;$("go").disabled=true;$("go").textContent=L[lang].installing;
      $("bar").classList.remove("busy","paused");$("b").style.width=(p*100).toFixed(1)+"%";$("pc").textContent=Math.floor(p*100)+"%";
      $("n").textContent=L[lang].extract;$("z").textContent=s.done+" / "+s.total;$("s").textContent="";
    }else{
      const lbl=s.status==="extracting"?L[lang].extract:(s.status==="connecting"?L[lang].conn:L[lang].chk);
      busy(lbl);
    }
  }else if(s.status==="downloading"){
    clearNote();$("optPanel").hidden=true;$("prog").hidden=false;
    $("go").disabled=true;$("go").textContent=L[lang].installing;
    const t=Date.now();if(!since)since=t;
    if(!sT){sT=t;sB=s.done;}else if(t-sT>=900){const v=(s.done-sB)/((t-sT)/1000);speed=speed?speed*.68+v*.32:v;sT=t;sB=s.done;}
    const p=s.total?Math.min(1,s.done/s.total):0;lastP=p;
    $("bar").classList.remove("busy","paused");$("b").style.width=(p*100).toFixed(1)+"%";$("pc").textContent=Math.floor(p*100)+"%";
    $("n").textContent=s.phase==="client"?L[lang].client:(p>=1?L[lang].fin:L[lang].dl);
    $("z").textContent=size(s.done)+" / "+size(s.total);
    $("s").textContent=speed>0?(speed/1048576).toFixed(1)+" MB/s"+(t-since>2500&&p<1?" · "+left((s.total-s.done)/speed):""):"";
  }else if(s.status==="done"){
    $("bar").classList.remove("busy","paused");$("b").style.width="100%";$("pc").textContent="100%";$("n").textContent=L[lang].done;$("s").textContent="";
    fadeAndClose(false);
  }else if(s.status==="error"){
    $("prog").hidden=false;
    $("bar").classList.remove("busy");$("bar").classList.add("paused");$("b").style.width=(lastP*100).toFixed(1)+"%";
    $("n").textContent=L[lang].paused;$("s").textContent="";speed=0;sT=0;since=0;
    $("go").disabled=false;$("go").textContent=L[lang].retry;
    $("et").textContent=s.title||"Error";$("ed").textContent=s.body||"";$("ex").textContent=s.detail||"";$("ex").hidden=!s.detail;
    $("e").hidden=false;$("a").hidden=!s.admin;$("a").disabled=false;$("r").hidden=!!s.admin;
  }
});

function triggerInstall(){
  if($("go").disabled)return;
  $("optPanel").hidden=true;
  clearNote();
  busy(L[lang].conn);
  HOST.start({dir:installDir,desktop:$("chkDesk").checked,launch:$("chkLaunch").checked,lang});
}
$("go").onclick=triggerInstall;
$("a").onclick=()=>{$("a").disabled=true;HOST.admin();};
$("r").onclick=triggerInstall;
$("min").onclick=()=>HOST.minimize();
$("q").onclick=()=>fadeAndClose(true);
applyLang();

const cv=$("ocean"),ctx=cv.getContext("2d");
let W=0,H=0,lastDraw=0;
const bs=Array.from({length:24},(_,i)=>({x:Math.random(),y:Math.random(),r:1.1+(i%5)*0.9,s:.00035+(i%6)*0.00014,p:Math.random()*6.28,a:0.12+(i%4)*0.07}));
function rsz(){const d=Math.min(devicePixelRatio||1,1.5);W=cv.clientWidth;H=cv.clientHeight;cv.width=W*d;cv.height=H*d;ctx.setTransform(d,0,0,d,0,0);}
addEventListener("resize",rsz);rsz();
function wave(yb,amp,fr,sp,t,col){ctx.beginPath();ctx.moveTo(0,H);for(let x=0;x<=W+24;x+=24)ctx.lineTo(x,yb+Math.sin(x*fr+t*sp)*amp);ctx.lineTo(W,H);ctx.closePath();ctx.fillStyle=col;ctx.fill();}
(function draw(now){
  requestAnimationFrame(draw);
  if(now-lastDraw<32)return;
  lastDraw=now;
  const t=now*0.001;ctx.clearRect(0,0,W,H);
  wave(H*0.80,10,0.0085,0.75,t,"rgba(14,116,180,0.18)");
  wave(H*0.87,13,0.011,-0.95,t,"rgba(56,189,248,0.13)");
  for(const b of bs){
    b.y-=b.s*16;if(b.y<-0.05){b.y=1.05;b.x=Math.random();}
    const x=b.x*W+Math.sin(t*0.8+b.p)*8,y=b.y*H;
    ctx.beginPath();ctx.arc(x,y,b.r,0,6.28);
    ctx.fillStyle="rgba(186,230,253,"+b.a+")";ctx.fill();
  }
})(0);
</script></body></html>`;
}

module.exports = { renderSetupHtml };
