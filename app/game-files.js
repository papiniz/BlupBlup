// game-files-v1 (17 Dec 2026): the setup no longer carries the big game files (map models, web skin files and
// the native engine's packs, ~14 GB on disk). On start the installed game checks them against content-list.json
// (made at build time by scripts/content-list.mjs) and downloads what is missing from this version's GitHub
// release, using the same openVaim-manifest.json + openVaim-pack-N.bin files as the in-app patch updater.
// Each file is checked (sha256) and written to "<file>.part" first, so a cut-off download never leaves a broken
// file behind, and files that finished stay finished: the next start only fetches the rest.
const fs = (() => { try { return require("original-fs"); } catch { return require("node:fs"); } })();
const path = require("node:path");
const crypto = require("node:crypto");
const zlib = require("node:zlib");
const asarFs = require("node:fs"); // content-list.json sits inside app.asar
const patch = require("./patch-update");

// Folders under resources/ that the setup leaves out (the build filters and content-list.mjs use the same list).
const CONTENT_ROOTS = ["site/aim-maps", "site/aim-viewmodel", "native/assets-local"];
const RELEASE_PREFIX = require("./update-release-source.cjs").releaseSource().assets;
const RETRIES = 4;
const STALL_MS = 60 * 1000;

function readList(file) {
  try {
    const data = JSON.parse(asarFs.readFileSync(file, "utf8"));
    return Array.isArray(data.files) ? data.files.filter(f => Array.isArray(f) && patch.safeRelative(f[0]) && Number.isSafeInteger(f[1])) : null;
  } catch { return null; }
}

// Files from the list that are missing or have the wrong size.
function missingFiles(resources, list) {
  const missing = [];
  for (const [rel, size] of list) {
    let st = null;
    try { st = fs.statSync(path.join(resources, ...rel.split("/"))); } catch {}
    if (!st || !st.isFile() || st.size !== size) missing.push({ path: rel, size });
  }
  return missing;
}

async function fetchManifest(version, fetchImpl, signal) {
  const response = await fetchImpl(`${RELEASE_PREFIX}v${version}/openVaim-manifest.json`, { signal });
  if (!response.ok) throw Object.assign(new Error(`The game files for ${version} are not on GitHub yet (${response.status}).`), { kind: "not-published", status: response.status });
  return patch.parseManifest(JSON.parse(Buffer.from(await response.arrayBuffer()).toString("utf8")), version);
}

// Download every missing file. onProgress({ done, total, file }) in bytes of the download.
// parallel-download-v1: each range comes in pieces over several connections (patch-update.js downloadRanges).
async function download({ version, resources, missing, fetchImpl = globalThis.fetch, signal, onProgress = () => {} }) {
  const manifest = await fetchManifest(version, fetchImpl, signal);
  const byPath = new Map(manifest.files.map(f => [f.path, f]));
  const entries = [];
  for (const m of missing) {
    const f = byPath.get(m.path);
    if (!f) throw new Error(`GitHub (${RELEASE_PREFIX}) has no matching copy of ${m.path}. Please download the latest BlupBlup release.`);
    entries.push(f);
  }
  const total = entries.reduce((n, f) => n + f.length, 0);
  let done = 0, last = 0;
  const report = (force) => { const t = Date.now(); if (force || t - last > 200) { last = t; onProgress({ done, total }); } };
  report(true);
  try {
    await patch.downloadRanges(patch.groupRanges(entries), {
      fetchImpl, signal, tries: RETRIES, stallMs: STALL_MS,
      urlFor: (range) => `${RELEASE_PREFIX}${range.tag}/openVaim-pack-${range.part}.bin`,
      checkResponse: (response) => {
        if (response.status !== 206) throw Object.assign(new Error(`GitHub answered ${response.status} for a game file.`), { kind: "server", status: response.status });
      },
      errors: { tooLarge: "A game file download was too large.", cutOff: "A game file download was cut off." },
      onBytes: (n) => { done += n; report(n < 0); },
      write: async (range, body) => {
        for (const f of range.files) {
          const raw = body.subarray(f.offset - range.start, f.offset - range.start + f.length);
          // download-no-freeze-v1: unzip, check and write without blocking the window (patch-update.js).
          const data = await patch.unpackChecked(raw, f).catch(() => null);
          if (!data) throw Object.assign(new Error("A downloaded game file did not pass its check."), { kind: "damaged" });
          await patch.writeAtomic(path.join(resources, ...f.path.split("/")), data);
        }
      },
    });
  } finally { report(true); }
}

// game-files-window-v2 (17 Dec 2026, user: "looks like a virus"): logo + version, sizes, speed and time left,
// plain-language notices instead of raw errors, and a line on where the files come from and that they are checked.
function embedAsset(relPath, mime) {
  try {
    const b = asarFs.readFileSync(path.join(__dirname, relPath));
    return `data:${mime};base64,${b.toString("base64")}`;
  } catch { return ""; }
}

function page({ version }) {
  const logoSrc = embedAsset("build/sitelogo.png", "image/png");
  const fontSrc = embedAsset("build/valorant.ttf", "font/truetype");
  return `<!doctype html><html><head><meta charset="utf-8"><title>BlupBlup</title><style>
${fontSrc ? `@font-face{font-family:"Valorant";src:url("${fontSrc}") format("truetype");font-display:swap}` : ""}
*{box-sizing:border-box}
html,body{margin:0;height:100%;overflow:hidden;background:transparent;color:#f0f9ff;font:14px "Segoe UI Variable Text","Segoe UI",sans-serif;user-select:none;cursor:default}
.shell{position:relative;height:100%;border-radius:18px;overflow:hidden;background:linear-gradient(180deg,#072844 0%,#051b2f 48%,#03101d 100%);border:1px solid rgba(125,211,252,0.28);box-shadow:0 24px 64px rgba(0,0,0,0.65);display:flex;flex-direction:column;transition:opacity .45s ease,transform .45s cubic-bezier(.22,1,.36,1),clip-path .48s cubic-bezier(.4,0,.2,1);clip-path:circle(140% at 50% 50%)}
.shell.closing{opacity:0;transform:scale(0.96);clip-path:circle(0% at 50% 50%)}
#ocean{position:absolute;inset:0;width:100%;height:100%;z-index:0;pointer-events:none}
.topbar{position:relative;z-index:3;height:46px;display:flex;align-items:center;justify-content:space-between;padding:0 14px;-webkit-app-region:drag}
.icon-btn{width:30px;height:30px;border:0;border-radius:999px;background:rgba(125,211,252,0.08);color:#bae6fd;display:flex;align-items:center;justify-content:center;cursor:pointer;-webkit-app-region:no-drag;transition:background .15s,color .15s}
.icon-btn:hover{background:rgba(56,189,248,0.22);color:#fff}
.icon-btn.close:hover{background:rgba(255,70,85,0.28);color:#fff}
.win-btns{display:flex;gap:6px;-webkit-app-region:no-drag}
main{position:relative;z-index:2;flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;padding:6px 32px 18px;text-align:center}
.emblem{width:118px;height:118px;border-radius:28px;object-fit:cover;border:2px solid rgba(125,211,252,0.48);box-shadow:0 18px 46px rgba(2,132,199,0.45);animation:bob 5s ease-in-out infinite;margin-bottom:14px}
@keyframes bob{0%,100%{transform:translateY(0)}50%{transform:translateY(-6px)}}
h1{margin:0 0 6px;font-family:"Valorant","Segoe UI",sans-serif;font-size:36px;letter-spacing:.08em;color:#fff;text-shadow:0 6px 24px rgba(14,165,233,0.45)}
.sub{margin:0 0 22px;color:#9cc7e2;font-size:13.5px;max-width:340px;line-height:1.45}
.pill-row{display:flex;gap:10px;align-items:center;justify-content:center}
.pill{border:0;border-radius:999px;padding:12px 28px;font:700 14px/1 inherit;cursor:pointer;transition:transform .14s,filter .14s,background .15s}
.pill.primary{background:#f0f9ff;color:#041525;box-shadow:0 8px 24px rgba(56,189,248,0.25)}
.pill.primary:hover{transform:translateY(-1px);filter:brightness(1.06)}
.pill.primary:disabled{opacity:.55;cursor:default;transform:none}
.pill.sec{background:rgba(125,211,252,0.1);color:#e0f2fe;border:1px solid rgba(125,211,252,0.24);padding:11px 22px}
.pill.sec:hover{background:rgba(56,189,248,0.18);border-color:rgba(125,211,252,0.45)}
.prog{width:100%;max-width:340px;margin-top:18px}
.prog[hidden]{display:none}
.prog-top{display:flex;justify-content:space-between;font-size:12px;color:#bae6fd;margin-bottom:6px;font-variant-numeric:tabular-nums}
.bar{height:5px;background:rgba(125,211,252,0.14);border-radius:999px;overflow:hidden;position:relative}
.bar i{position:absolute;left:0;top:0;bottom:0;width:0;background:linear-gradient(90deg,#0ea5e9,#7dd3fc);border-radius:999px;transition:width .25s ease}
.bar.busy i{width:32%!important;animation:slide 1.2s ease-in-out infinite}
.bar.paused i{background:#64748b}
@keyframes slide{0%{left:-32%}100%{left:100%}}
.prog-sub{display:flex;justify-content:space-between;margin-top:6px;font-size:11.5px;color:#7fb2d1;font-variant-numeric:tabular-nums;min-height:15px}
.opt-panel{width:100%;max-width:370px;margin-top:12px;padding:10px 14px;border-radius:12px;background:rgba(4,17,29,0.75);border:1px solid rgba(125,211,252,0.2);font-size:12px;color:#a5cbe2;text-align:left;line-height:1.45}
.opt-panel[hidden]{display:none}
.note{width:100%;max-width:370px;margin-top:12px;background:rgba(24,14,18,0.78);border:1px solid rgba(255,70,85,0.38);border-radius:12px;padding:10px 13px;text-align:left}
.note[hidden]{display:none}
.note b{display:block;font-size:12.5px;color:#fecdd3;margin-bottom:3px}
.note div{font-size:12px;color:#e2e8f0;line-height:1.4}
.note small{display:block;margin-top:4px;font:10.5px Consolas,monospace;color:#94a3b8;overflow-wrap:anywhere}
.note-acts{display:flex;gap:8px;margin-top:8px}
.mini-btn{border:0;border-radius:999px;padding:6px 14px;font:600 12px/1 inherit;background:#ff4655;color:#fff;cursor:pointer}
.mini-btn[hidden]{display:none}
footer{position:relative;z-index:2;padding:0 24px 20px;display:flex;justify-content:center}
.lang-pill{background:rgba(4,17,29,0.65);border:1px solid rgba(125,211,252,0.22);color:#e0f2fe;border-radius:999px;padding:8px 18px;font:600 12.5px/1 inherit;cursor:pointer;display:inline-flex;align-items:center;gap:8px}
.lang-pill:hover{border-color:#38bdf8}
</style></head><body>
<div class="shell" id="shell">
  <canvas id="ocean" aria-hidden="true"></canvas>
  <div class="topbar">
    <button class="icon-btn" id="snd" title="Sound" aria-label="Sound">
      <svg id="snd-on" width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M11 5L6 9H2v6h4l5 4V5z"/><path d="M15.5 8.5a5 5 0 0 1 0 7"/><path d="M19 5a10 10 0 0 1 0 14"/></svg>
      <svg id="snd-off" hidden width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M11 5L6 9H2v6h4l5 4V5z"/><line x1="22" y1="9" x2="16" y2="15"/><line x1="16" y1="9" x2="22" y2="15"/></svg>
    </button>
    <div class="win-btns">
      <button class="icon-btn" id="min" aria-label="Minimize"><svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><line x1="5" y1="12" x2="19" y2="12"/></svg></button>
      <button class="icon-btn close" id="q" aria-label="Close"><svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><line x1="6" y1="6" x2="18" y2="18"/><line x1="18" y1="6" x2="6" y2="18"/></svg></button>
    </div>
  </div>
  <main>
    ${logoSrc ? `<img class="emblem" src="${logoSrc}" alt="BlupBlup">` : ""}
    <h1>BLUPBLUP</h1>
    <p class="sub" id="sub">Oyun dosyaları hazırlanıyor · v${version}</p>
    <div class="pill-row">
      <button class="pill primary" id="go">Kurulum</button>
      <button class="pill sec" id="optBtn">Seçenekler</button>
    </div>
    <div class="prog" id="prog">
      <div class="prog-top"><span id="n">Kontrol ediliyor…</span><span id="pc"></span></div>
      <div class="bar busy" id="bar"><i id="b"></i></div>
      <div class="prog-sub"><span id="z"></span><span id="s"></span></div>
    </div>
    <div class="opt-panel" id="optPanel" hidden>
      <div><strong id="optVer">Sürüm:</strong> v${version} · papiniz/BlupBlup</div>
      <div id="optNote" style="margin-top:4px;opacity:.85">Haritalar ve kaplamalar kalıcı olarak kaydedilir, sonraki açılışlar anında açılır.</div>
    </div>
    <div class="note" id="e" hidden>
      <b id="et"></b><div id="ed"></div><small id="ex"></small>
      <div class="note-acts"><button class="mini-btn" id="a" hidden>Yönetici olarak başlat</button><button class="mini-btn" id="r" hidden>Tekrar dene</button></div>
    </div>
  </main>
  <footer>
    <button class="lang-pill" id="langBtn"><span id="langLbl">Türkçe</span> <span style="opacity:.7">▾</span></button>
  </footer>
</div>
<script>
const $=id=>document.getElementById(id);
let lang=navigator.language&&navigator.language.toLowerCase().startsWith("tr")?"tr":"en";
const L={
  tr:{sub:"Oyun dosyaları hazırlanıyor · v${version}",go:"Kuruluyor…",retry:"Tekrar Dene",opt:"Seçenekler",chk:"Dosyalar kontrol ediliyor…",conn:"Sunucuya bağlanılıyor…",dl:"Oyun dosyaları indiriliyor",fin:"Tamamlanıyor…",paused:"İndirme duraklatıldı",lang:"Türkçe",optNote:"Haritalar ve kaplamalar kalıcı olarak kaydedilir; sonraki açılışlar anında başlar.",admin:"Yönetici olarak başlat"},
  en:{sub:"Preparing game assets & updates · v${version}",go:"Installing…",retry:"Retry",opt:"Options",chk:"Checking installed files…",conn:"Connecting to server…",dl:"Downloading game files",fin:"Finishing up…",paused:"Download paused",lang:"English",optNote:"Maps and assets are saved permanently so future launches open immediately.",admin:"Restart as admin"}
};
function applyLang(){const t=L[lang];$("sub").textContent=t.sub;$("optBtn").textContent=t.opt;$("langLbl").textContent=t.lang;$("optNote").textContent=t.optNote;$("a").textContent=t.admin;$("r").textContent=t.retry;if($("go").disabled)$("go").textContent=t.go;}
$("langBtn").onclick=()=>{lang=lang==="tr"?"en":"tr";applyLang();};
$("optBtn").onclick=()=>{$("optPanel").hidden=!$("optPanel").hidden;};

const size=n=>n>=1073741824?(n/1073741824).toFixed(2)+" GB":(n/1048576).toFixed(0)+" MB";
const left=s=>s<60?(lang==="tr"?"1 dk altında":"less than 1 min"):(lang==="tr"?"~"+Math.ceil(s/60)+" dk":"~"+Math.ceil(s/60)+" min");
let sT=0,sB=0,speed=0,since=0,lastP=0;
function busy(text){$("bar").classList.remove("paused");$("bar").classList.add("busy");$("n").textContent=text;$("pc").textContent="";$("z").textContent="";$("s").textContent="";$("go").disabled=true;$("go").textContent=L[lang].go;}
function clearNote(){$("e").hidden=true;$("r").hidden=true;$("a").hidden=true;}

let ac=null,masterGain=null,muted=false;
function startOceanAudio(){
  if(ac||muted)return;
  try{
    ac=new (window.AudioContext||window.webkitAudioContext)();
    const buf=ac.createBuffer(2,ac.sampleRate*4,ac.sampleRate);
    for(let ch=0;ch<2;ch++){const d=buf.getChannelData(ch);let last=0;for(let i=0;i<d.length;i++){const w=Math.random()*2-1;last=(last+0.02*w)/1.02;d[i]=last*2.2;}}
    const src=ac.createBufferSource();src.buffer=buf;src.loop=true;
    const filt=ac.createBiquadFilter();filt.type="lowpass";filt.frequency.value=420;
    const lfo=ac.createOscillator();lfo.frequency.value=0.14;
    const lfoGain=ac.createGain();lfoGain.gain.value=210;
    lfo.connect(lfoGain);lfoGain.connect(filt.frequency);
    masterGain=ac.createGain();masterGain.gain.value=0.22;
    src.connect(filt);filt.connect(masterGain);masterGain.connect(ac.destination);
    src.start();lfo.start();
  }catch{}
}
function toggleSound(){
  muted=!muted;
  $("snd-on").hidden=muted;$("snd-off").hidden=!muted;
  if(!ac&&!muted)startOceanAudio();
  if(masterGain&&ac)masterGain.gain.setTargetAtTime(muted?0:0.22,ac.currentTime,0.12);
}
$("snd").onclick=toggleSound;
window.addEventListener("pointerdown",()=>{if(!muted&&!ac)startOceanAudio();},{once:true});
startOceanAudio();

function fadeAndClose(quitNow){
  $("shell").classList.add("closing");
  if(masterGain&&ac)try{masterGain.gain.setTargetAtTime(0,ac.currentTime,0.15);}catch{}
  if(quitNow)setTimeout(()=>window.gameFiles.quit(),460);
}

window.gameFiles.onState(s=>{
  if(s.status==="closing"){fadeAndClose(false);return;}
  if(s.status==="checking"){clearNote();busy(L[lang].chk);}
  else if(s.status==="connecting"){clearNote();busy(L[lang].conn);}
  else if(s.status==="downloading"){
    clearNote();$("go").disabled=true;$("go").textContent=L[lang].go;
    const t=Date.now();if(!since)since=t;
    if(!sT){sT=t;sB=s.done;}else if(t-sT>=1000){const v=(s.done-sB)/((t-sT)/1000);speed=speed?speed*.7+v*.3:v;sT=t;sB=s.done;}
    const p=s.total?Math.min(1,s.done/s.total):0;lastP=p;
    $("bar").classList.remove("busy","paused");$("b").style.width=(p*100).toFixed(1)+"%";$("pc").textContent=Math.floor(p*100)+"%";
    $("n").textContent=p>=1?L[lang].fin:L[lang].dl;
    $("z").textContent=size(s.done)+" / "+size(s.total);
    $("s").textContent=speed>0?(speed/1048576).toFixed(1)+" MB/s"+(t-since>3000&&p<1?" · "+left((s.total-s.done)/speed):""):"";
  }else if(s.status==="error"){
    $("bar").classList.remove("busy");$("bar").classList.add("paused");$("b").style.width=(lastP*100).toFixed(1)+"%";
    $("n").textContent=L[lang].paused;$("s").textContent="";speed=0;sT=0;since=0;
    $("go").disabled=false;$("go").textContent=L[lang].retry;
    $("et").textContent=s.title;$("ed").textContent=s.body;$("ex").textContent=s.detail||"";$("ex").hidden=!s.detail;
    $("e").hidden=false;$("a").hidden=!s.admin;$("a").disabled=false;$("r").hidden=!!s.admin;
  }
});
$("go").onclick=()=>{if(!$("go").disabled)window.gameFiles.retry();};
$("a").onclick=()=>{$("a").disabled=true;window.gameFiles.admin();};
$("r").onclick=()=>window.gameFiles.retry();
$("min").onclick=()=>window.gameFiles.minimize();
$("q").onclick=()=>fadeAndClose(true);
applyLang();

const cv=$("ocean"),ctx=cv.getContext("2d");
let W=0,H=0;const bs=Array.from({length:18},(_,i)=>({x:Math.random(),y:Math.random(),r:1.5+(i%4)*1.6,s:.00025+(i%5)*.00009,p:Math.random()*6.28}));
function rsz(){const d=Math.min(devicePixelRatio||1,2);W=cv.clientWidth;H=cv.clientHeight;cv.width=W*d;cv.height=H*d;ctx.setTransform(d,0,0,d,0,0);}
addEventListener("resize",rsz);rsz();
function wave(yb,amp,fr,sp,t,col){ctx.beginPath();ctx.moveTo(0,H);for(let x=0;x<=W+20;x+=20){ctx.lineTo(x,yb+Math.sin(x*fr+t*sp)*amp);}ctx.lineTo(W,H);ctx.closePath();ctx.fillStyle=col;ctx.fill();}
(function draw(now){
  const t=now*0.001;ctx.clearRect(0,0,W,H);
  wave(H*0.76,13,0.009,0.9,t,"rgba(14,116,180,0.22)");
  wave(H*0.84,15,0.011,-1.1,t,"rgba(56,189,248,0.16)");
  for(const b of bs){b.y-=b.s*16;if(b.y<-0.05){b.y=1.05;b.x=Math.random();}const x=b.x*W+Math.sin(t+b.p)*10,y=b.y*H;ctx.beginPath();ctx.arc(x,y,b.r,0,6.28);ctx.fillStyle="rgba(186,230,253,0.18)";ctx.fill();}
  requestAnimationFrame(draw);
})(0);
</script></body></html>`;
}

// Plain-language notice for a failed download; detail keeps the technical reason for bug reports.
function explain(err, version) {
  const msg = String(err?.message || err);
  const code = err?.cause?.code || err?.code;
  if (err?.kind === "not-published") return { title: "Game files aren't available yet",
    body: `Version ${version} was just released and its files are still being uploaded. Please try again in a few minutes.`, detail: `v${version} manifest: HTTP ${err.status}` };
  // write-retry-v1: disk errors (no write permission, locked file, full disk) used to show as "Can't reach the
  // download server". Local file errors carry a path/syscall; network ones arrive as "fetch failed" + cause.
  if (err?.kind === "no-write" || (!err?.cause && (err?.path || err?.syscall) && ["EPERM", "EACCES"].includes(code))) return {
    title: "BlupBlup can't save files in its folder",
    body: "Windows blocked writing to the install folder. Press Restart as admin to download the files once; after that BlupBlup starts normally.",
    detail: [code, err?.path].filter(Boolean).join(" ") || msg, admin: true };
  if (!err?.cause && (err?.path || err?.syscall) && ["EBUSY", "ENOSPC"].includes(code)) return {
    title: code === "ENOSPC" ? "Your disk is full" : "A file is in use by another program",
    body: code === "ENOSPC" ? "The game files need about 3 GB free. Free some space, then press Try again."
      : "Often an antivirus scan. Wait a moment, then press Try again. Everything downloaded so far is kept.",
    detail: [code, err?.path].filter(Boolean).join(" ") };
  if (msg === "fetch failed" || (code && !err?.syscall)) return { title: "Can't reach the download server",
    body: "Check your internet connection, then press Try again. Everything downloaded so far is kept.", detail: code || msg };
  if (err?.name === "AbortError" || /stalled/.test(msg)) return { title: "The download stopped responding",
    body: "Press Try again to continue. Everything downloaded so far is kept." };
  if (err?.kind === "damaged") return { title: "A file arrived damaged",
    body: "It was not saved. Press Try again to download it again." };
  if (err?.kind === "server") return { title: "The download server had a problem",
    body: "Please try again in a moment. Everything downloaded so far is kept.", detail: `HTTP ${err.status}` };
  if (/no matching copy|reinstall/i.test(msg)) return { title: "This build doesn't match the GitHub release pack",
    body: "Please download the latest BlupBlup.exe release from github.com/papiniz/BlupBlup/releases and run it again.", detail: msg };
  return { title: "The download stopped", body: "Press Try again. Everything downloaded so far is kept.", detail: msg };
}

function findLocalContentRoot(exeDir) {
  if (!exeDir) return null;
  const candidates = [
    exeDir,
    path.resolve(exeDir, ".."),
    path.resolve(exeDir, "..", ".."),
    path.resolve(exeDir, "..", "..", "app"),
  ];
  for (const base of candidates) {
    const mapsDir = path.join(base, "site", "aim-maps");
    const vmDir = path.join(base, "site", "aim-viewmodel");
    const directMaps = path.join(base, "aim-maps");
    const directVm = path.join(base, "aim-viewmodel");
    const assetsDir = [
      path.join(base, "native", "assets-local"),
      path.join(base, "..", "native", "assets-local"),
      path.join(base, "assets-local"),
    ].find((p) => fs.existsSync(p));
    if (fs.existsSync(mapsDir) && fs.existsSync(vmDir)) {
      return {
        "site/aim-maps": mapsDir,
        "site/aim-viewmodel": vmDir,
        ...(assetsDir ? { "native/assets-local": assetsDir } : {}),
      };
    }
    if (fs.existsSync(directMaps) && fs.existsSync(directVm)) {
      return {
        "site/aim-maps": directMaps,
        "site/aim-viewmodel": directVm,
        ...(assetsDir ? { "native/assets-local": assetsDir } : {}),
      };
    }
  }
  return null;
}

function missingFromRoots(resources, localRoots, list) {
  const missing = [];
  for (const [rel, size] of list) {
    let target = null;
    if (localRoots) {
      for (const prefix of CONTENT_ROOTS) {
        if (rel.startsWith(prefix + "/") && localRoots[prefix]) {
          target = path.join(localRoots[prefix], ...rel.slice(prefix.length + 1).split("/"));
          break;
        }
      }
    }
    if (!target) target = path.join(resources, ...rel.split("/"));
    let st = null;
    try { st = fs.statSync(target); } catch {}
    if (!st || !st.isFile() || st.size !== size) missing.push({ path: rel, size });
  }
  return missing;
}

function linkCachedRoots(cacheRoot, resources) {
  for (const relRoot of CONTENT_ROOTS) {
    const src = path.join(cacheRoot, ...relRoot.split("/"));
    const dst = path.join(resources, ...relRoot.split("/"));
    if (!fs.existsSync(src) || fs.existsSync(dst)) continue;
    try {
      fs.mkdirSync(path.dirname(dst), { recursive: true });
      fs.symlinkSync(src, dst, "junction");
    } catch {}
  }
}

function ensure({ app, BrowserWindow, ipcMain, resources = process.resourcesPath, fetchImpl = globalThis.fetch }) {
  const list = readList(path.join(__dirname, "content-list.json"));
  const none = { close() {}, roots: null };
  if (!list) return Promise.resolve(none);
  const exePath = process.env.PORTABLE_EXECUTABLE_FILE || app?.getPath?.("exe") || "";
  const localContent = exePath ? findLocalContentRoot(path.dirname(exePath)) : null;
  const isTempPortable = Boolean(app?.isPackaged && (process.env.PORTABLE_EXECUTABLE_FILE || path.resolve(resources).toLowerCase().includes(`${path.sep}temp${path.sep}`)));
  const storeRoot = isTempPortable ? path.join(app.getPath("userData"), "blup-content") : resources;
  if (localContent && missingFromRoots(resources, localContent, list).length === 0) {
    // Serve directly from local repo/companion content folders without creating Windows junctions inside resources/
    // (electron-builder cleanups follow junctions and can wipe source assets in app/site/).
    return Promise.resolve({ close() {}, roots: localContent });
  }
  if (isTempPortable) linkCachedRoots(storeRoot, resources);
  for (const root of CONTENT_ROOTS) removeParts(path.join(storeRoot, ...root.split("/")));
  let missing = missingFiles(storeRoot, list);
  if (!missing.length) {
    if (isTempPortable) linkCachedRoots(storeRoot, resources);
    return Promise.resolve({ close() {}, roots: isTempPortable ? { "site/aim-maps": path.join(storeRoot, "site", "aim-maps"), "site/aim-viewmodel": path.join(storeRoot, "site", "aim-viewmodel") } : null });
  }
  return new Promise((resolve) => {
    let finished = false, controller = null;
    const version = app.getVersion();
    const win = new BrowserWindow({ width: 520, height: 520, useContentSize: true, resizable: false, maximizable: false,
      fullscreenable: false, minimizable: true, frame: false, transparent: true, hasShadow: true,
      title: "BlupBlup Setup", backgroundColor: "#00000000", autoHideMenuBar: true,
      show: true, icon: path.join(__dirname, "build", "icon.ico"),
      webPreferences: { preload: path.join(__dirname, "game-files-preload.js"), sandbox: true, contextIsolation: true } });
    const send = (state) => { if (!win.isDestroyed()) win.webContents.send("game-files:state", state); };
    const run = async () => {
      controller = new AbortController();
      send({ status: "checking" });
      missing = missingFiles(storeRoot, list);
      try {
        if (missing.length) canWrite(storeRoot);
        if (missing.length) send({ status: "connecting" });
        if (missing.length) await download({ version, resources: storeRoot, missing, fetchImpl, signal: controller.signal,
          onProgress: ({ done, total }) => send({ status: "downloading", done, total }) });
        if (isTempPortable) linkCachedRoots(storeRoot, resources);
        finished = true;
        resolve({ close() {
          if (win.isDestroyed()) return;
          send({ status: "closing" });
          setTimeout(() => { if (!win.isDestroyed()) win.close(); }, 460);
        } });
      } catch (err) {
        if (win.isDestroyed()) return;
        send({ status: "error", ...explain(err, version) });
      } finally { controller = null; }
    };
    const onRetry = (event) => { if (event.sender === win.webContents && !controller) run(); };
    const onQuit = (event) => { if (event.sender === win.webContents) win.close(); };
    const onMinimize = (event) => { if (event.sender === win.webContents && !win.isDestroyed()) win.minimize(); };
    const onAdmin = (event) => {
      if (event.sender !== win.webContents || controller) return;
      const quote = (s) => "'" + String(s).replace(/'/g, "''") + "'";
      const args = process.argv.slice(1).filter(a => a && !a.startsWith("--inspect"));
      const ps = `Start-Process -FilePath ${quote(process.execPath)} -Verb RunAs` +
        (args.length ? ` -ArgumentList @(${args.map(a => quote('"' + a + '"')).join(",")})` : "");
      app.releaseSingleInstanceLock();
      require("node:child_process").execFile("powershell.exe", ["-NoProfile", "-NonInteractive", "-Command", ps],
        { windowsHide: true }, (err) => {
          if (!err) { win.destroy(); app.quit(); return; }
          app.requestSingleInstanceLock();
          send({ status: "error", title: "Admin restart was cancelled", admin: true,
            body: "BlupBlup needs permission once to save its game files in this folder. Press Restart as admin and choose Yes." });
        });
    };
    ipcMain.on("game-files:retry", onRetry);
    ipcMain.on("game-files:quit", onQuit);
    ipcMain.on("game-files:minimize", onMinimize);
    ipcMain.on("game-files:admin", onAdmin);
    win.on("closed", () => {
      ipcMain.off("game-files:retry", onRetry); ipcMain.off("game-files:quit", onQuit);
      ipcMain.off("game-files:minimize", onMinimize); ipcMain.off("game-files:admin", onAdmin);
      if (!finished) { controller?.abort(); app.quit(); }
    });
    win.once("ready-to-show", () => win.show());
    win.webContents.once("did-finish-load", run);
    win.loadURL("data:text/html;charset=utf-8," + encodeURIComponent(page({ version })));
  });
}

// write-retry-v1: fail fast with a clear notice when the install folder is read-only (e.g. installed under
// Program Files), instead of after connecting.
function canWrite(resources) {
  const dir = path.join(resources, "site");
  const probe = path.join(dir, `.write-test-${process.pid}.part`);
  try { fs.mkdirSync(dir, { recursive: true }); fs.writeFileSync(probe, "ok"); fs.unlinkSync(probe); }
  catch (err) {
    if (["EPERM", "EACCES", "EROFS"].includes(err?.code)) throw Object.assign(new Error(err.message), { kind: "no-write", code: err.code, path: resources });
    throw err;
  }
}

function removeParts(dir) {
  let entries;
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return; }
  for (const e of entries) {
    const full = path.join(dir, e.name);
    if (e.isDirectory()) removeParts(full);
    else if (e.name.endsWith(".part")) { try { fs.unlinkSync(full); } catch {} }
  }
}

module.exports = { CONTENT_ROOTS, ensure, download, missingFiles, readList, page, explain };
