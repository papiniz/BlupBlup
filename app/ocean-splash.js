"use strict";
const fs = require("node:fs");
const path = require("node:path");

function embedAsset(relPath, mime) {
  try { return `data:${mime};base64,${fs.readFileSync(path.join(__dirname, relPath)).toString("base64")}`; }
  catch { return ""; }
}

/** Frameless Ocean Splash window covering cold-start prep until the main game window opens. */
function showOceanSplash(BrowserWindow) {
  if (!BrowserWindow) return { setStage() {}, close() {} };
  const logoSrc = embedAsset("build/sitelogo.png", "image/png");
  const fontSrc = embedAsset("build/valorant.ttf", "font/ttf");
  const win = new BrowserWindow({
    width: 480,
    height: 330,
    resizable: false,
    maximizable: false,
    minimizable: false,
    frame: false,
    transparent: true,
    hasShadow: true,
    show: false,
    alwaysOnTop: false,
    backgroundColor: "#00000000",
    title: "BlupBlup",
    icon: path.join(__dirname, "build", "icon.ico"),
    webPreferences: { nodeIntegration: false, contextIsolation: true, sandbox: true },
  });
  let closed = false;
  win.once("ready-to-show", () => { if (!closed && !win.isDestroyed()) win.show(); });
  const html = `<!doctype html><html><head><meta charset="utf-8"><title>BlupBlup</title><style>
${fontSrc ? `@font-face{font-family:"Valorant";src:url("${fontSrc}") format("truetype")}` : ""}
*{box-sizing:border-box}
html,body{margin:0;width:100%;height:100%;overflow:hidden;background:transparent;color:#f0f9ff;font:13.5px "Segoe UI Variable Text","Segoe UI",sans-serif;user-select:none}
.card{position:relative;width:100%;height:100%;border-radius:18px;overflow:hidden;background:radial-gradient(ellipse at 50% 25%,#0b3b62 0%,#051b30 52%,#020c18 100%);border:1px solid rgba(125,211,252,0.22);box-shadow:0 24px 64px rgba(0,0,0,0.65);display:flex;flex-direction:column;align-items:center;justify-content:center;transition:opacity .42s ease,transform .42s ease,clip-path .45s cubic-bezier(.4,0,.2,1);clip-path:circle(145% at 50% 50%)}
.card.closing{opacity:0;transform:scale(0.96);clip-path:circle(0% at 50% 50%)}
#cv{position:absolute;inset:0;width:100%;height:100%;z-index:0;pointer-events:none}
.orb-wrap{position:relative;z-index:2;width:104px;height:104px;display:flex;align-items:center;justify-content:center;margin-bottom:8px;animation:bob 4.5s ease-in-out infinite}
.orb-glow{position:absolute;inset:10px;border-radius:50%;background:radial-gradient(circle,rgba(56,189,248,0.45) 0%,transparent 72%);filter:blur(8px)}
.orb{position:relative;width:96px;height:96px;border-radius:50%;overflow:hidden;-webkit-mask-image:radial-gradient(circle,#000 47%,transparent 71%);mask-image:radial-gradient(circle,#000 47%,transparent 71%)}
.orb img{width:100%;height:100%;object-fit:cover;transform:scale(1.42)}
@keyframes bob{0%,100%{transform:translateY(0)}50%{transform:translateY(-5px)}}
h1{position:relative;z-index:2;margin:0 0 8px;font-family:"Valorant","Segoe UI",sans-serif;font-size:32px;letter-spacing:.09em;color:#f8fcff;text-shadow:0 6px 26px rgba(56,189,248,0.4)}
.st{position:relative;z-index:2;color:#8cb8d6;font-size:12px;letter-spacing:.12em;text-transform:uppercase;margin-bottom:14px}
.track{position:relative;z-index:2;width:180px;height:3.5px;border-radius:999px;background:rgba(125,211,252,0.16);overflow:hidden}
.track i{position:absolute;top:0;bottom:0;width:36%;border-radius:999px;background:linear-gradient(90deg,#0284c7,#7dd3fc);animation:ind 1.1s ease-in-out infinite}
@keyframes ind{0%{left:-36%}100%{left:100%}}
</style></head><body>
<div class="card" id="card">
  <canvas id="cv"></canvas>
  <div class="orb-wrap"><div class="orb-glow"></div><div class="orb">${logoSrc ? `<img src="${logoSrc}">` : ""}</div></div>
  <h1>BLUPBLUP</h1>
  <div class="st" id="st">Yükleniyor…</div>
  <div class="track"><i></i></div>
</div>
<script>
const cv=document.getElementById("cv"),cx=cv.getContext("2d");
const bs=Array.from({length:18},(_,i)=>({x:Math.random(),y:Math.random(),r:1+(i%4)*.8,s:.0002+(i%5)*.00008,p:Math.random()*6.28}));
function rsz(){const d=Math.min(devicePixelRatio||1,2);cv.width=cv.clientWidth*d;cv.height=cv.clientHeight*d;cx.setTransform(d,0,0,d,0,0);}rsz();
function wave(yb,amp,fr,sp,t,col){const W=cv.clientWidth,H=cv.clientHeight;cx.beginPath();cx.moveTo(0,H);for(let x=0;x<=W+16;x+=16)cx.lineTo(x,yb+Math.sin(x*fr+t*sp)*amp);cx.lineTo(W,H);cx.closePath();cx.fillStyle=col;cx.fill();}
(function draw(now){
  const t=now*.001,W=cv.clientWidth,H=cv.clientHeight;cx.clearRect(0,0,W,H);
  wave(H*0.79,9,0.01,0.8,t,"rgba(14,116,180,0.2)");
  wave(H*0.86,11,0.013,-1.0,t,"rgba(56,189,248,0.14)");
  for(const b of bs){b.y-=b.s*16;if(b.y<-0.05){b.y=1.05;b.x=Math.random();}cx.beginPath();cx.arc(b.x*W+Math.sin(t+b.p)*6,b.y*H,b.r,0,6.28);cx.fillStyle="rgba(186,230,253,0.18)";cx.fill();}
  requestAnimationFrame(draw);
})(0);
</script></body></html>`;
  win.loadURL("data:text/html;charset=utf-8," + encodeURIComponent(html)).catch(() => {});
  return {
    setStage(text) {
      if (closed || win.isDestroyed()) return;
      win.webContents.executeJavaScript(`document.getElementById("st").textContent=${JSON.stringify(String(text || ""))}`).catch(() => {});
    },
    close() {
      if (closed) return;
      closed = true;
      if (win.isDestroyed()) return;
      win.webContents.executeJavaScript(`document.getElementById("card").classList.add("closing")`).catch(() => {});
      setTimeout(() => { if (!win.isDestroyed()) win.destroy(); }, 460);
    },
  };
}

module.exports = { showOceanSplash };
