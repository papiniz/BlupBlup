// Don't flash a window on a fast startup. Closing this one skips optional skins only.
"use strict";
const fs = require("node:fs");
const path = require("node:path");

function embedAsset(relPath, mime) {
  try { return `data:${mime};base64,${fs.readFileSync(path.join(__dirname, relPath)).toString("base64")}`; }
  catch { return ""; }
}

function create(BrowserWindow) {
  const controller = new AbortController();
  let win, ready = false, finished = false;
  let status = "Kaplamalar kontrol ediliyor", percent = 0;
  function paint() {
    if (!ready || finished || win.isDestroyed()) return;
    win.setProgressBar(percent ? percent / 100 : 2);
    win.webContents.send("skin-update:progress", status, percent);
  }
  const timer = setTimeout(() => {
    const logoSrc = embedAsset("build/sitelogo.png", "image/png");
    const fontSrc = embedAsset("build/valorant.ttf", "font/ttf");
    win = new BrowserWindow({
      width: 440, height: 220, resizable: false, frame: false, transparent: true, show: false,
      autoHideMenuBar: true, backgroundColor: "#00000000", title: "BlupBlup",
      icon: path.join(__dirname, "build", "icon.ico"),
      webPreferences: { preload: path.join(__dirname, "skin-progress-preload.cjs"), nodeIntegration: false, contextIsolation: true, sandbox: true }
    });
    function skip(event) {
      if (finished) return;
      event?.preventDefault();
      controller.abort();
      win.hide();
    }
    win.on("close", skip);
    win.webContents.on("ipc-message", (_, channel) => {
      if (channel === "skin-update:skip") skip();
    });
    win.webContents.once("did-finish-load", () => {
      if (finished || win.isDestroyed()) return;
      ready = true;
      win.show();
      paint();
    });
    win.loadURL("data:text/html;charset=utf-8," + encodeURIComponent(`<!doctype html>
      <html><head><meta charset="utf-8"><title>BlupBlup</title><style>
      ${fontSrc ? `@font-face{font-family:"Valorant";src:url("${fontSrc}") format("truetype")}` : ""}
      *{box-sizing:border-box}
      html,body{margin:0;height:100%;overflow:hidden;background:transparent;color:#f0f9ff;font:13.5px "Segoe UI Variable Text","Segoe UI",sans-serif;user-select:none}
      .card{position:relative;height:100%;border-radius:16px;padding:20px 24px;background:radial-gradient(ellipse at 50% 10%,#0b3b62 0%,#051b30 55%,#020c18 100%);border:1px solid rgba(125,211,252,0.24);box-shadow:0 18px 44px rgba(0,0,0,0.6);display:flex;flex-direction:column;justify-content:space-between;-webkit-app-region:drag}
      .top{display:flex;align-items:center;justify-content:space-between}
      .brand{display:flex;align-items:center;gap:10px}
      .orb{width:34px;height:34px;border-radius:50%;overflow:hidden;-webkit-mask-image:radial-gradient(circle,#000 50%,transparent 72%);mask-image:radial-gradient(circle,#000 50%,transparent 72%)}
      .orb img{width:100%;height:100%;object-fit:cover;transform:scale(1.4)}
      strong{font-family:"Valorant","Segoe UI",sans-serif;font-size:18px;letter-spacing:.08em;color:#fff}
      p{color:#9cc7e2;margin:10px 0 8px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;font-size:12.5px}
      div{height:4.5px;border-radius:999px;background:rgba(125,211,252,0.16);overflow:hidden}
      i{display:block;height:100%;width:0;border-radius:999px;background:linear-gradient(90deg,#0284c7,#38bdf8,#7dd3fc);transition:width .2s ease}
      button{-webkit-app-region:no-drag;border:1px solid rgba(125,211,252,0.24);border-radius:999px;background:rgba(6,22,38,0.72);color:#e0f2fe;padding:6px 14px;font:600 12px/1 inherit;cursor:pointer}
      button:hover{background:rgba(56,189,248,0.2);border-color:#38bdf8}
      </style></head><body><div class="card">
      <div class="top"><div class="brand"><div class="orb">${logoSrc ? `<img src="${logoSrc}">` : ""}</div><strong>BLUPBLUP</strong></div><button>Atla</button></div>
      <div><p>Kaplamalar kontrol ediliyor</p><div><i></i></div></div>
      </div></body></html>`)).catch(() => {});
  }, 1100);
  return {
    signal: controller.signal,
    update(id, pos, total) {
      const n = Math.floor(100 * pos / total);
      const next = (n === 100 ? "Doğrulanıyor: " : "Hazırlanıyor: ") + id + " (" + n + "%)";
      if (status !== next) { status = next; percent = n; paint(); }
    },
    finish() { finished = true; clearTimeout(timer); if (win && !win.isDestroyed()) win.hide(); },
    close() { if (win && !win.isDestroyed()) win.destroy(); }
  };
}
module.exports = { create };
