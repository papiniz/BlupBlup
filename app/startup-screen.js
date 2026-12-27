// Startup screen: covers the lobby while it is still half loaded ("Loading…", 0 tasks)
// and lifts once the page has really finished. Steps follow real page state:
// page started, interface in place, training list filled. Never stays longer than
// MAX_MS, and never shows on later in-page navigation (only on a page load).
//
// Look: a small target in the middle closes in around a red V (lock-on), with the
// current step underneath. Behind it:
//  - normal start: one of three backgrounds, picked at random (never the same twice in a row):
//    H map cycle (map covers fade one into the next, an agent on each side),
//    I strips (every map as a slanted strip with an agent, one lit at a time),
//    J agent wall (every agent's face as a tilted wall, a map band across the middle);
//  - coming back with the Studio's Lobby button: the Studio home's wall art, with STUDIO above the step.
// Pictures are the game's own: /aim-maps/<map>.cover.webp, /images/agent-art/, /studio/icons/agents/.
(() => {
  if (window.__aimStartupScreen) return;
  window.__aimStartupScreen = true;
  // creator-loading-v1: the lobby (the app's start page, also reloaded when leaving the Creator) and the Creator
  // page (/studio/) each get this screen while they load. Every other page only gets the cover shown when you
  // open the Creator (window.__aimLoadingCover, below).
  const onLobby = /^\/aim\/?$/.test(location.pathname);
  const onCreator = location.pathname.startsWith("/studio/");
  const MAX_MS = 7000;
  const STABLE_MS = 90;
  const started = performance.now();

  const style = document.createElement("style");
  style.textContent = `
@font-face{font-family:"Valorant";src:url("/__blup/valorant.ttf") format("truetype");font-display:block}
.es-startup{position:fixed;inset:0;z-index:2147483000;overflow:hidden;isolation:isolate;background:radial-gradient(ellipse at 50% 28%,#0b3b62 0%,#051b30 52%,#020c18 100%);color:var(--es-text,#f0f9ff);font-family:var(--es-head,"Segoe UI Variable Display","Segoe UI",sans-serif);transition:opacity .48s ease,clip-path .54s cubic-bezier(.4,0,.2,1);clip-path:circle(145% at 50% 50%);cursor:progress}
.es-startup *{box-sizing:border-box}
.es-startup.is-done{opacity:0;clip-path:circle(0% at 50% 50%);pointer-events:none}
.su-orb-wrap{position:relative;width:132px;height:132px;display:flex;align-items:center;justify-content:center;margin-bottom:4px;animation:su-bob 5s ease-in-out infinite}
.su-orb-glow{position:absolute;inset:12px;border-radius:50%;background:radial-gradient(circle,rgba(56,189,248,0.45) 0%,transparent 72%);filter:blur(10px)}
.su-orb{position:relative;width:124px;height:124px;border-radius:50%;overflow:hidden;-webkit-mask-image:radial-gradient(circle,#000 47%,transparent 71%);mask-image:radial-gradient(circle,#000 47%,transparent 71%)}
.su-orb img{width:100%;height:100%;object-fit:cover;transform:scale(1.42)}
@keyframes su-bob{0%,100%{transform:translateY(0)}50%{transform:translateY(-6px)}}
.su-brand{font-family:"Valorant","Segoe UI",sans-serif;font-size:48px;letter-spacing:.09em;color:#f8fcff;text-shadow:0 8px 32px rgba(56,189,248,0.42)}
.su-track{width:240px;height:4px;border-radius:999px;background:rgba(125,211,252,0.16);overflow:hidden;position:relative;margin-top:4px}
.su-track i{position:absolute;top:0;bottom:0;left:0;width:25%;border-radius:999px;background:linear-gradient(90deg,#0284c7,#38bdf8,#7dd3fc);transition:width .25s ease}
/* drill-launch-screen-v1: hand over to the drill's loading screen in the very frame it first draws */
body:has(.al-wkload,.tl-wait) .es-startup.su-launch{display:none}
.es-startup .su-corner{position:absolute;left:56px;top:40px;z-index:6;display:flex;align-items:center;gap:10px;font-size:12px;font-weight:700;letter-spacing:.15em}
.es-startup .su-corner i{width:5px;height:17px;background:var(--es-red,#ff4655);transform:skew(-16deg)}
/* lock-on centre */
.es-startup .su-lock{position:absolute;left:50%;top:50%;z-index:5;width:220px;height:220px;transform:translate(-50%,-50%)}
.es-startup .su-lock svg{width:100%;height:100%;overflow:visible}
.es-startup .su-ring{transform-origin:110px 110px;animation:su-close 2.2s cubic-bezier(.6,0,.3,1) infinite}
.es-startup .su-ring.b{animation-delay:.18s}.es-startup .su-ring.c{animation-delay:.36s}
.es-startup .su-brk{transform-origin:110px 110px;animation:su-snap 2.2s cubic-bezier(.6,0,.3,1) infinite}
.es-startup .su-v{position:absolute;left:50%;top:50%;width:62px;transform:translate(-50%,-52%);animation:su-pop 2.2s cubic-bezier(.6,0,.3,1) infinite}
.es-startup .su-v svg{display:block;width:100%;height:auto}
@keyframes su-close{0%{transform:scale(2.4);opacity:0}35%{opacity:1}70%,100%{transform:scale(1);opacity:.9}}
@keyframes su-snap{0%,45%{transform:scale(1.5);opacity:.2}70%,100%{transform:scale(1);opacity:1}}
@keyframes su-pop{0%,55%{transform:translate(-50%,-52%) scale(.6);opacity:.35}72%{transform:translate(-50%,-52%) scale(1.08);opacity:1}100%{transform:translate(-50%,-52%) scale(1);opacity:1}}
.es-startup .su-lock-txt{position:absolute;left:50%;top:calc(50% + 150px);z-index:5;transform:translateX(-50%);text-align:center;white-space:nowrap}
.es-startup .su-lock-tag{display:flex;align-items:center;justify-content:center;gap:10px;margin-bottom:10px;color:#c9ced6;font-size:12px;font-weight:700;letter-spacing:.18em}
.es-startup .su-lock-tag i{width:4px;height:15px;background:var(--es-red,#ff4655);transform:skew(-16deg)}
.es-startup .su-lock-step{color:var(--es-muted,#9aa1ae);font-size:12px;letter-spacing:.12em;text-transform:uppercase}
.es-startup .su-grid{position:absolute;inset:0;z-index:2;pointer-events:none;background-image:linear-gradient(#7ba8b70f 1px,transparent 1px),linear-gradient(90deg,#7ba8b70f 1px,transparent 1px);background-size:48px 48px}
.es-startup .su-vig{position:absolute;inset:0;z-index:3;pointer-events:none;background:radial-gradient(ellipse at center,#07090d55 0%,#07090dcc 62%,#07090d 100%)}
/* Studio: the Studio home's wall art */
.es-startup.su-studio{background:#08111b}
.es-startup .sw-wall{position:absolute;inset:0;width:100%;height:100%;z-index:0}
/* H: map cycle */
.es-startup .h-map{position:absolute;inset:-2%;background:center/cover no-repeat;opacity:0;transition:opacity 1.2s ease;filter:saturate(.55) brightness(.42);animation:su-drift 14s linear infinite alternate}
.es-startup .h-map.on{opacity:1}
@keyframes su-drift{from{transform:scale(1.04)}to{transform:scale(1.1) translateX(-1.5%)}}
.es-startup .h-agent{position:absolute;right:-4%;bottom:-6%;z-index:4;height:104%;aspect-ratio:760/690;background:right bottom/contain no-repeat;opacity:0;transition:opacity 1.2s ease;-webkit-mask-image:linear-gradient(90deg,transparent 0%,#000 35%)}
.es-startup .h-agent.on{opacity:.9}
.es-startup .h-agent.left{left:-4%;right:auto;background-position:left bottom;-webkit-mask-image:linear-gradient(270deg,transparent 0%,#000 35%)}
.es-startup .h-name{position:absolute;left:56px;bottom:46px;z-index:5;font:800 clamp(40px,5vw,84px)/1 var(--es-head,"Segoe UI Variable Display","Segoe UI",sans-serif);letter-spacing:-.02em;color:#ffffff1c;text-transform:uppercase}
/* I: strips */
.es-startup .i-strips{position:absolute;inset:0 -6%;display:flex;gap:6px;transform:skewX(-12deg)}
.es-startup .i-strip{position:relative;flex:1;overflow:hidden;background:#0c0f14}
.es-startup .i-strip .m{position:absolute;inset:0 -40%;transform:skewX(12deg);background:center/cover no-repeat;filter:saturate(.5) brightness(.38);transition:filter .4s}
.es-startup .i-strip .a{position:absolute;left:-40%;right:-40%;bottom:-4%;height:86%;transform:skewX(12deg);background:center bottom/auto 100% no-repeat;filter:brightness(.55) saturate(.7);transition:filter .4s}
.es-startup .i-strip.hi .m{filter:saturate(.9) brightness(.6)}
.es-startup .i-strip.hi .a{filter:none}
.es-startup .i-strip.hi:after{content:"";position:absolute;inset:0;border:2px solid var(--es-red,#ff4655)}
.es-startup .i-strip b{position:absolute;left:0;right:0;top:9%;transform:skewX(12deg);text-align:center;font:800 clamp(13px,1.3vw,22px)/1 var(--es-head,"Segoe UI Variable Display","Segoe UI",sans-serif);color:#ffffff66;letter-spacing:.03em}
.es-startup .i-strip.hi b{color:#fff}
.es-startup.su-i .su-vig{background:radial-gradient(ellipse at center,#07090d30 0%,#07090d99 55%,#07090df0 100%)}
/* J: agent wall */
.es-startup .j-faces{position:absolute;inset:-40px;display:grid;grid-template-columns:repeat(auto-fill,minmax(96px,1fr));gap:6px;transform:rotate(-8deg) scale(1.15);opacity:.32;filter:grayscale(.75)}
.es-startup .j-faces img{width:100%;aspect-ratio:1;object-fit:cover;background:#10131a}
.es-startup .j-band{position:absolute;left:0;right:0;top:50%;z-index:2;height:260px;overflow:hidden;transform:translateY(-50%) skewY(-4deg);border-top:2px solid var(--es-red,#ff4655);border-bottom:1px solid #ffffff1a}
.es-startup .j-band div{position:absolute;inset:-30px 0;transform:skewY(4deg);background:center/cover no-repeat;filter:saturate(.6) brightness(.45)}
.es-startup.su-j .su-vig{background:radial-gradient(ellipse at center,#07090d40 0%,#07090db0 60%,#07090d 100%)}
@media(prefers-reduced-motion:reduce){.es-startup .su-ring,.es-startup .su-brk,.es-startup .su-v,.es-startup .h-map{animation:none}}`;
  document.head.append(style);
  const pageStyle = style;

  // Came back with the Studio's Lobby button (studio.js sets this just before leaving).
  let fromStudio = false;
  try { fromStudio = sessionStorage.getItem("aim-from-studio") === "1"; sessionStorage.removeItem("aim-from-studio"); } catch {}
  // drill-launch-screen-v1: the lobby page loaded only to start a drill (Play / Record in the Creator, a review play,
  // a ?pw= drill link). The drill's own loading screen (.al-wkload) follows, so this screen hands over to it as soon
  // as it is up, instead of waiting for the lobby and then showing a second loading screen.
  const fromCreatorPlay = onLobby && /(^|[#&])studio-(play|record)=/.test(location.hash);
  let launching = fromCreatorPlay || (onLobby && /[?&]pw=/.test(location.search));
  try { if (onLobby && sessionStorage.getItem("review-play")) launching = true; } catch {}

  const MAPS = [["ascent", "Ascent"], ["bonsai", "Split"], ["canyon", "Fracture"], ["duality", "Bind"], ["jam", "Lotus"], ["juliett", "Sunset"], ["pitt", "Pearl"], ["plummet", "Abyss"], ["port", "Icebox"], ["rook", "Corrode"], ["triad", "Haven"]];
  const AGENTS = ["astra", "breach", "brimstone", "chamber", "clove", "cypher", "deadlock", "fade", "gekko", "harbor", "iso", "jett", "kayo", "killjoy", "miks", "neon", "omen", "phoenix", "raze", "reyna", "sage", "skye", "sova", "tejo", "veto", "viper", "vyse", "waylay", "yoru"];
  const cover = (m) => `/local/loading/maps/${m}.cover.webp`;
  const art = (a) => `/local/loading/agents/${a === "kayo" ? "kay-o" : a}.webp`;
  const face = (a) => `/local/loading/faces/${a}.png`;
  const shuffled = (list) => list.map((x) => [Math.random(), x]).sort((p, q) => p[0] - q[0]).map((p) => p[1]);

  const isTr = (() => {
    try { return (window.__aimLang?.code || localStorage.getItem("aim-ui-lang") || "").startsWith("tr"); }
    catch { return false; }
  })();
  const LOCK = (tag) =>
    '<div class="su-lock" aria-hidden="true"><svg viewBox="0 0 220 220">' +
    '<g fill="none" stroke="#8bcbd7" stroke-opacity=".45" stroke-width="2"><circle class="su-ring" cx="110" cy="110" r="96"/><circle class="su-ring b" cx="110" cy="110" r="64"/><circle class="su-ring c" cx="110" cy="110" r="34"/></g>' +
    '<g class="su-brk" fill="none" stroke="#38bdf8" stroke-width="3"><path d="M62 40H40v22M158 40h22v22M62 180H40v-22M158 180h22v-22"/></g></svg>' +
    '<div class="su-v"><svg viewBox="0 0 64 64"><circle cx="25" cy="36" r="15" fill="#38bdf8" fill-opacity=".22" stroke="#38bdf8" stroke-width="3"/><circle cx="43" cy="21" r="9.5" fill="#7dd3fc" fill-opacity=".28" stroke="#7dd3fc" stroke-width="2.5"/></svg></div></div>' +
    '<div class="su-lock-txt">' + (tag ? `<div class="su-lock-tag"><i></i>${tag}</div>` : "") + '<div class="su-lock-step"></div></div>';
  const CORNER = '<div class="su-corner"><i></i>BLUPBLUP</div>';

  // The Studio home's wall art (site/local/workshop-wall.svg), without its big target.
  const STUDIO_WALL = '<svg class="sw-wall" viewBox="0 0 1600 900" preserveAspectRatio="xMidYMid slice" aria-hidden="true"><defs>' +
    '<linearGradient id="sw-base" x2="1" y2="1"><stop stop-color="#08131d"/><stop offset=".55" stop-color="#0b1520"/><stop offset="1" stop-color="#060b11"/></linearGradient>' +
    '<radialGradient id="sw-glow"><stop stop-color="#b62f47" stop-opacity=".16"/><stop offset="1" stop-color="#b62f47" stop-opacity="0"/></radialGradient>' +
    '<pattern id="sw-grid" width="48" height="48" patternUnits="userSpaceOnUse"><path d="M48 0H0V48" fill="none" stroke="#7ba8b7" stroke-opacity=".08" stroke-width="1"/></pattern>' +
    '<linearGradient id="sw-rail"><stop stop-color="#ff6170" stop-opacity="0"/><stop offset=".52" stop-color="#ff6170" stop-opacity=".26"/><stop offset="1" stop-color="#ff6170" stop-opacity="0"/></linearGradient>' +
    '<radialGradient id="sw-vig"><stop offset=".45" stop-color="#05080c" stop-opacity="0"/><stop offset="1" stop-color="#05080c" stop-opacity=".75"/></radialGradient></defs>' +
    '<rect width="1600" height="900" fill="url(#sw-base)"/><rect width="1600" height="900" fill="url(#sw-grid)"/>' +
    '<ellipse cx="800" cy="450" rx="520" ry="380" fill="url(#sw-glow)"/>' +
    '<g fill="none" stroke="url(#sw-rail)" stroke-width="3"><path d="M-80 690 660 270 1215 475 1720 180"/><path d="M-60 785 730 345 1215 565 1710 290"/></g>' +
    '<g fill="#92d1dd" fill-opacity=".45"><circle cx="646" cy="287" r="4"/><circle cx="774" cy="369" r="3"/><circle cx="917" cy="598" r="4"/><circle cx="1432" cy="326" r="3"/></g>' +
    '<path d="M0 854h420M0 865h260M1350 62h250M1460 75h140" stroke="#ff6b78" stroke-opacity=".2" stroke-width="2"/>' +
    '<rect width="1600" height="900" fill="url(#sw-vig)"/></svg>';

  // Shown the moment you open the Creator from the lobby (or anywhere else in the game), so the jump isn't flat:
  // the Creator page then starts on the same screen and lifts it once your drills are on screen.
  // Returns a promise that settles once the cover has been drawn (two frames plus a short gap: its first paint over
  // the busy lobby took 220-300 ms in tests), so the page can be left only after that.
  const drawn = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() => setTimeout(r, 120))));
  window.__aimLoadingCover = () => {
    if (document.querySelector(".es-startup.su-cover")) return drawn();
    const cover = document.createElement("div");
    cover.className = "es-startup su-studio su-cover";
    cover.setAttribute("role", "status");
    cover.innerHTML = STUDIO_WALL + LOCK("CREATOR");
    cover.querySelector(".su-lock-step").textContent = "Opening the Creator · 1/4";
    document.body.append(cover);
    // If the page is still here after a while (the jump didn't happen), take it away again.
    setTimeout(() => { cover.classList.add("is-done"); setTimeout(() => cover.remove(), 320); }, 9000);
    return drawn();
  };
  const toCreator = (url) => { try { const u = new URL(url, location.href); return u.origin === location.origin && /^\/(studio(\/|$)|aim\/studio(\/|$))/.test(u.pathname); } catch { return false; } };
  if (!onCreator && window.navigation && !window.__aimCreatorNavHook) {
    window.__aimCreatorNavHook = true;
    let letGo = false;
    window.navigation.addEventListener("navigate", (e) => {
      if (letGo || !toCreator(e.destination.url) || e.hashChange || e.downloadRequest) return;
      const ready = window.__aimLoadingCover();
      if (!e.cancelable) return;
      // Hold the jump until the cover is on screen.
      e.preventDefault();
      const url = e.destination.url;
      ready.then(() => { letGo = true; location.assign(url); });
    });
  }
  if (!onLobby && !onCreator) return;

  const root = document.createElement("div");
  root.className = launching ? "es-startup su-launch" : "es-startup";
  root.setAttribute("role", "status");
  root.setAttribute("aria-live", "polite");
  root.setAttribute("aria-label", "Loading");
  const timers = [];
  const every = (ms, fn) => { fn(); timers.push(setInterval(fn, ms)); };

  if (fromStudio || onCreator || fromCreatorPlay) {
    root.classList.add("su-studio");
    root.innerHTML = STUDIO_WALL + LOCK("CREATOR");
  } else {
    root.innerHTML =
      '<canvas id="su-ocean" style="position:absolute;inset:0;width:100%;height:100%;z-index:0"></canvas>' +
      '<div style="position:relative;z-index:2;height:100%;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;text-align:center">' +
      '<div class="su-orb-wrap"><div class="su-orb-glow"></div><div class="su-orb"><img src="/__blup/sitelogo.png" alt="BlupBlup"></div></div>' +
      '<div class="su-brand">BLUPBLUP</div>' +
      '<div class="su-lock-step" style="color:#9cc7e2;font-size:12.5px;letter-spacing:.12em;text-transform:uppercase"></div>' +
      '<div class="su-track"><i id="su-bar"></i></div>' +
      '</div>';
    const cv = root.querySelector("#su-ocean");
    const cx = cv.getContext("2d");
    const bs = Array.from({ length: 34 }, (_, i) => ({ x: Math.random(), y: Math.random(), r: 1.2 + (i % 5) * 0.9, s: 0.00018 + (i % 6) * 0.00006, p: Math.random() * 6.28, a: 0.14 + (i % 4) * 0.07 }));
    const d = Math.min(devicePixelRatio || 1, 2);
    const W = innerWidth, H = innerHeight;
    cv.width = W * d; cv.height = H * d; cx.setTransform(d, 0, 0, d, 0, 0);
    let ang = 0;
    every(20, () => {
      ang += 0.028;
      cx.clearRect(0, 0, W, H);
      for (const [yb, amp, fr, sp, col] of [[H*0.76, 16, 0.0055, 0.85, "rgba(14,116,180,0.22)"], [H*0.84, 20, 0.0075, -1.05, "rgba(56,189,248,0.16)"]]) {
        cx.beginPath(); cx.moveTo(0, H);
        for (let x = 0; x <= W + 24; x += 24) cx.lineTo(x, yb + Math.sin(x * fr + ang * sp) * amp);
        cx.lineTo(W, H); cx.closePath(); cx.fillStyle = col; cx.fill();
      }
      for (const b of bs) {
        b.y -= b.s * 16;
        if (b.y < -0.05) { b.y = 1.05; b.x = Math.random(); }
        cx.beginPath();
        cx.arc(b.x * W + Math.sin(ang * 0.7 + b.p) * 9, b.y * H, b.r, 0, 6.28);
        cx.fillStyle = "rgba(186,230,253," + b.a + ")";
        cx.fill();
      }
    });
  }
  document.body.append(root);
  performance.mark("aim-startup-screen");

  const TITLES = onCreator
    ? (isTr ? ["Editör açılıyor", "Editör yükleniyor", "Senaryolar yükleniyor", "Hazır"] : ["Opening the Creator", "Loading the Creator", "Loading your drills", "Ready"])
    : launching
    ? (isTr ? ["Senaryo açılıyor", "Oyun yükleniyor", "Antrenman yükleniyor", "Hazır"] : ["Opening your drill", "Loading the game", "Loading your drill", "Ready"])
    : (isTr ? ["Başlatılıyor", "Arayüz yükleniyor", "Antrenman listesi hazırlanıyor", "Hazır"] : ["Starting up", "Loading the interface", "Loading your training list", "Ready"]);
  let step = -1;
  function show(n) {
    if (n <= step) return;
    step = n;
    const pct = [25, 55, 82, 100][Math.min(n, 3)];
    const bar = root.querySelector("#su-bar");
    if (bar) bar.style.width = pct + "%";
    root.querySelector(".su-lock-step").textContent = `${TITLES[Math.min(n, 3)]} · ${Math.min(n + 1, 4)}/4`;
  }
  show(0);

  // Still loading while any visible text outside this screen reads "Loading…".
  function stillLoading() {
    for (const el of document.querySelectorAll("body *")) {
      if (el.children.length || root.contains(el)) continue;
      const t = el.textContent.trim();
      if (/^(Loading|加载中|正在加载|로딩|불러오는 중|読み込み中|ロード中|Загрузка)/.test(t) && el.offsetParent) return true;
    }
    return false;
  }

  let quietSince = 0;
  let rootSince = 0;
  let finished = false;
  function finish() {
    if (finished) return;
    finished = true;
    clearInterval(timer);
    timers.forEach(clearInterval);
    show(3);
    // Handing over to a drill's loading screen: gone at once (the page is busy loading the drill then, and the fade's
    // timers ran up to 4 s late in tests).
    if (launching && document.querySelector(".al-wkload, .tl-wait")) { root.remove(); return; }
    root.classList.add("is-done");
    // The lobby keeps the style: the Creator cover above uses it later.
    setTimeout(() => { root.remove(); if (onCreator) pageStyle.remove(); }, 480);
  }

  const timer = setInterval(() => {
    const now = performance.now();
    if (now - started > MAX_MS) return finish();
    if (launching) {
      // Hand over once the drill's loading screen (or the round) is up; if no drill comes (bad code), the lobby
      // shows after it has been ready for 2.5 s.
      if (document.querySelector(".al-wkload, .tl-wait") || document.body.classList.contains("al-training-active")) return finish();
      if (!document.querySelector(".hall-topnav")) return show(1);
      show(2);
      if (!document.querySelector(".hall-root")) { quietSince = 0; return; }
      if (!quietSince) quietSince = now;
      else if (now - quietSince >= 2500) finish();
      return;
    }
    // Creator: its home (.library) or a drill opened straight away (.editor) is on screen and nothing reads "Loading…".
    if (!document.querySelector(onCreator ? "#app > *" : ".hall-topnav")) return show(1);
    show(2);
    if (!document.querySelector(onCreator ? ".library, .editor" : ".hall-root")) {
      quietSince = 0;
      return;
    }
    if (!rootSince) rootSince = now;
    if (stillLoading() && now - rootSince < 1200) {
      quietSince = 0;
      return;
    }
    if (!quietSince) quietSince = now;
    else if (now - quietSince >= STABLE_MS) finish();
  }, 50);
})();
