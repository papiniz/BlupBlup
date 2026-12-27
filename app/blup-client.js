// BlupBlup Launcher & Client Shell (Screenshot 5 & 6 Architecture: Auth Screen + Valorant Client Hub)
// Security: ZERO innerHTML on user inputs, DOM nodes created via createElement + textContent only.
(() => {
  if (window.__blupClientInit) return;
  window.__blupClientInit = true;

  const isTr = () => {
    try { return (window.__aimLang?.code || localStorage.getItem("aim-ui-lang")) === "tr"; }
    catch { return false; }
  };
  const tx = (en, tr) => (isTr() ? tr : en);
  const USERNAME_RE = /^[A-Za-z0-9]{3,16}$/;

  const STYLE = document.createElement("style");
  STYLE.textContent = `
    @font-face { font-family:"Inter"; src:url("/__blup/fonts/Inter.woff2") format("woff2"); font-weight:100 900; font-display:swap; }
    @font-face { font-family:"Space Grotesk"; src:url("/__blup/fonts/SpaceGrotesk-Medium.woff2") format("woff2"); font-weight:500; font-display:swap; }
    @font-face { font-family:"Space Grotesk"; src:url("/__blup/fonts/SpaceGrotesk-Bold.woff2") format("woff2"); font-weight:700; font-display:swap; }
    @font-face { font-family:"Valorant"; src:url("/__blup/valorant.ttf") format("truetype"); font-display:swap; }
    .blup-cli { position:fixed; inset:0; z-index:2147482400; display:none; font-family:"Inter","Segoe UI",sans-serif;
      color:#f1f5f9; background:#0b1019; user-select:none; }
    .blup-cli.is-open { display:flex; }

    /* Auth Screen (Screenshot 6 split Riot-inspired card) */
    .blup-auth { display:flex; width:100%; height:100%; }
    .blup-auth-left { width:390px; min-width:340px; height:100%; background:#f8fafc; color:#0f172a;
      display:flex; flex-direction:column; padding:34px 36px 26px; box-sizing:border-box; z-index:2;
      box-shadow:16px 0 48px rgba(0,0,0,0.45); }
    .blup-auth-brand { display:flex; align-items:center; gap:10px; margin-bottom:26px; }
    .blup-auth-brand span { font-size:18px; font-weight:800; letter-spacing:.03em; color:#0f172a; }
    .blup-auth-tabs { display:flex; gap:6px; background:#e2e8f0; padding:4px; border-radius:10px; margin-bottom:22px; }
    .blup-auth-tab { flex:1; border:none; background:transparent; color:#475569; font:700 13px/1 inherit;
      padding:10px 0; border-radius:7px; cursor:pointer; transition:.15s; }
    .blup-auth-tab.on { background:#ffffff; color:#0f172a; box-shadow:0 2px 6px rgba(15,23,42,0.08); }
    .blup-lbl { font-size:10.5px; font-weight:800; letter-spacing:.08em; color:#475569; margin:12px 0 6px; text-transform:uppercase; }
    .blup-field { position:relative; }
    .blup-input { width:100%; box-sizing:border-box; background:#eef2f7; border:2px solid transparent; border-radius:8px;
      padding:12px 13px; font:600 14px/1.2 inherit; color:#0f172a; outline:none; transition:.15s; }
    .blup-input:focus { background:#ffffff; border-color:#0f172a; }
    .blup-input.invalid { border-color:#ef4444; background:#fef2f2; }
    .blup-rule-hint { font-size:11.5px; color:#64748b; margin-top:5px; line-height:1.35; }
    .blup-rule-hint.err { color:#dc2626; font-weight:600; }
    .blup-check { display:flex; align-items:center; gap:9px; margin-top:16px; font-size:13px; font-weight:600; color:#334155; cursor:pointer; }
    .blup-check input { width:16px; height:16px; accent-color:#ff4655; }
    .blup-auth-err { margin-top:14px; padding:10px 12px; border-radius:8px; background:#fee2e2; color:#b91c1c;
      font-size:12.5px; font-weight:600; display:none; line-height:1.4; }
    .blup-auth-err.show { display:block; }
    .blup-auth-go { margin:24px auto 12px; width:64px; height:64px; border-radius:18px; border:2px solid #cbd5e1;
      background:#ffffff; color:#0f172a; font-size:24px; font-weight:800; cursor:pointer; display:flex;
      align-items:center; justify-content:center; transition:.18s; }
    .blup-auth-go.ready { background:#ff4655; border-color:#ff4655; color:#ffffff; box-shadow:0 10px 26px rgba(255,70,85,0.34); }
    .blup-auth-go:hover.ready { transform:translateY(-1px); background:#ff5a68; }
    .blup-auth-foot { margin-top:auto; display:flex; align-items:center; justify-content:space-between; font-size:11.5px; color:#64748b; font-weight:700; }
    .blup-link-btn { background:none; border:none; color:#475569; font:700 11.5px/1 inherit; cursor:pointer; text-decoration:underline; padding:0; }
    .blup-auth-art { flex:1; position:relative; overflow:hidden; background:#09111d; }
    .blup-auth-art-map { position:absolute; inset:0; width:100%; height:100%; object-fit:cover; opacity:.45; filter:saturate(1.2) blur(1px); transform:scale(1.03); }
    .blup-auth-art-grad { position:absolute; inset:0; background:radial-gradient(circle at 65% 42%, rgba(56,189,248,0.28), rgba(11,16,25,0.88) 72%); }
    .blup-auth-art-agent { position:absolute; right:5%; bottom:0; height:94%; object-fit:contain; filter:drop-shadow(0 20px 55px rgba(0,0,0,0.75)); }
    .blup-auth-badge { position:absolute; left:38px; bottom:34px; max-width:440px; z-index:2; }
    .blup-auth-badge h2 { margin:0 0 8px; font-size:34px; font-weight:800; letter-spacing:.02em; color:#f8fafc; }
    .blup-auth-badge p { margin:0; font-size:14px; color:#cbd5e1; line-height:1.5; }

    /* Main Hub (Screenshot 5 Riot/Valorant Client Style) */
    .blup-hub-wrap { display:flex; width:100%; height:100%; position:relative; overflow:hidden; background:#0b0f17; }
    .blup-rail { width:62px; background:rgba(11,14,22,0.96); border-right:1px solid rgba(148,163,184,0.12);
      display:flex; flex-direction:column; align-items:center; padding:16px 0; gap:10px; z-index:4; }
    .blup-rail-btn { width:42px; height:42px; border-radius:10px; border:1px solid transparent; background:transparent;
      color:#94a3b8; display:flex; align-items:center; justify-content:center; cursor:pointer; transition:.15s; font-size:16px; }
    .blup-rail-btn:hover { background:rgba(148,163,184,0.12); color:#f8fafc; }
    .blup-rail-btn.on { background:rgba(255,70,85,0.16); border-color:rgba(255,70,85,0.45); color:#ff5866; }
    .blup-rail-foot { margin-top:auto; display:flex; flex-direction:column; gap:8px; align-items:center; }

    .blup-stage { flex:1; position:relative; display:flex; flex-direction:column; overflow:hidden; }
    .blup-hero-bg { position:absolute; inset:0; width:100%; height:100%; object-fit:cover; opacity:.34; filter:contrast(1.1); }
    .blup-hero-grad { position:absolute; inset:0; background:linear-gradient(90deg, rgba(11,15,23,0.96) 0%, rgba(11,15,23,0.78) 48%, rgba(11,15,23,0.92) 100%); }
    .blup-hero-agent { position:absolute; right:10%; bottom:0; height:96%; object-fit:contain; opacity:.92; pointer-events:none; filter:drop-shadow(-12px 10px 40px rgba(0,0,0,0.7)); }

    .blup-topbar { position:relative; z-index:3; display:flex; align-items:center; gap:20px; padding:22px 34px; }
    .blup-wordmark { font-family:"Space Grotesk","Inter",sans-serif; font-size:21px; font-weight:700; letter-spacing:.06em; color:#f8fafc; display:flex; align-items:center; gap:10px; }
    .blup-wordmark small { font-family:"Inter",sans-serif; font-size:10px; font-weight:700; letter-spacing:.1em; padding:3px 7px; border-radius:5px; background:rgba(56,189,248,0.16); color:#7dd3fc; }
    .blup-nav { display:flex; gap:4px; background:rgba(15,20,30,0.78); border:1px solid rgba(148,163,184,0.16); border-radius:999px; padding:4px; }
    .blup-nav-btn { background:transparent; border:none; color:#94a3b8; font:600 12.5px/1 "Inter",sans-serif; padding:8px 15px; border-radius:999px; cursor:pointer; transition:.15s; }
    .blup-nav-btn:hover { color:#f8fafc; }
    .blup-nav-btn.on { background:rgba(255,255,255,0.12); color:#ffffff; border-bottom:2px solid #ff4655; }

    .blup-center { position:relative; z-index:3; flex:1; padding:18px 34px 28px; display:flex; flex-direction:column; justify-content:space-between; overflow:auto; }
    .blup-overview-copy { max-width:540px; margin-top:30px; }
    .blup-overview-copy h1 { margin:0 0 12px; font-family:"Space Grotesk","Inter",sans-serif; font-size:44px; font-weight:700; letter-spacing:-.01em; color:#ffffff; line-height:1.05; }
    .blup-overview-copy p { margin:0 0 18px; font-size:14.5px; color:#cbd5e1; line-height:1.62; }
    .blup-plat { font-size:12px; font-weight:600; color:#94a3b8; display:flex; gap:14px; align-items:center; }

    .blup-cta-row { display:flex; align-items:flex-end; gap:16px; margin-top:auto; padding-top:20px; flex-wrap:wrap; }
    .blup-play-cta { min-width:225px; height:58px; border:none; border-radius:14px; padding:0 24px; cursor:pointer;
      background:linear-gradient(135deg, #ff4655 0%, #fb6270 100%); color:#ffffff; display:flex; align-items:center; gap:14px;
      box-shadow:0 12px 32px rgba(255,70,85,0.38); transition:.16s; text-align:left; font-family:"Space Grotesk","Inter",sans-serif; }
    .blup-play-cta.is-install { background:linear-gradient(135deg, #0284c7 0%, #38bdf8 100%); box-shadow:0 12px 32px rgba(56,189,248,0.35); }
    .blup-play-cta:hover { transform:translateY(-2px); filter:brightness(1.06); }
    .blup-play-cta b { display:block; font-size:18px; font-weight:700; letter-spacing:.01em; }
    .blup-play-cta small { display:block; font-family:"Inter",sans-serif; font-size:10.5px; font-weight:600; opacity:.88; letter-spacing:.06em; text-transform:uppercase; }

    /* Dark oceanic glass callout card */
    .blup-callout { width:292px; background:rgba(10,18,32,0.92); color:#f1f5f9; border:1px solid rgba(56,189,248,0.32); border-radius:12px; padding:16px 18px;
      box-shadow:0 20px 50px rgba(0,0,0,0.55); backdrop-filter:blur(10px); position:relative; }
    .blup-callout h4 { margin:6px 0 5px; font-family:"Space Grotesk","Inter",sans-serif; font-size:15px; font-weight:700; color:#f8fafc; }
    .blup-callout p { margin:0 0 12px; font-size:12px; color:#94a3b8; line-height:1.45; }
    .blup-callout-btn { width:100%; border:1px solid rgba(56,189,248,0.3); background:rgba(56,189,248,0.14); color:#e0f2fe; font:700 11.5px/1 "Inter",sans-serif; padding:10px;
      border-radius:8px; cursor:pointer; letter-spacing:.06em; text-transform:uppercase; transition:.15s; }
    .blup-callout-btn:hover { background:#0284c7; border-color:#38bdf8; color:#ffffff; }
    .blup-lb-row { display:grid; grid-template-columns:44px 1fr 96px 76px 78px; align-items:center; gap:10px; padding:9px 12px; border-radius:8px; background:rgba(9,13,22,0.78); border:1px solid rgba(148,163,184,0.12); margin-bottom:7px; font-size:12.5px; font-variant-numeric:tabular-nums; }
    .blup-bug-ta { width:100%; min-height:92px; box-sizing:border-box; border-radius:8px; border:1px solid rgba(148,163,184,0.22); background:#090e18; color:#f1f5f9; padding:10px 12px; font:inherit; font-size:13px; resize:vertical; margin:8px 0 10px; }

    /* Sub-tab cards (Patch Notes, Servers, Setup) */
    .blup-panel-card { max-width:680px; background:rgba(14,19,29,0.88); border:1px solid rgba(148,163,184,0.18);
      border-radius:12px; padding:20px; backdrop-filter:blur(8px); margin-top:10px; }
    .blup-panel-card h3 { margin:0 0 10px; font-size:18px; color:#f8fafc; }
    .blup-rel-item { padding:12px 14px; border-radius:8px; background:rgba(9,13,22,0.8); border:1px solid rgba(148,163,184,0.14); margin-bottom:10px; }
    .blup-rel-item pre { margin:6px 0 0; white-space:pre-wrap; font-family:inherit; font-size:12.5px; color:#cbd5e1; line-height:1.45; max-height:140px; overflow:auto; }

    /* Right Social & Global Rank Panel (Screenshot 5 right sidebar) */
    .blup-social { width:278px; background:rgba(13,17,26,0.94); border-left:1px solid rgba(148,163,184,0.12);
      display:flex; flex-direction:column; padding:18px 16px; box-sizing:border-box; z-index:4; }
    .blup-me { display:flex; align-items:center; justify-content:space-between; padding-bottom:14px; border-bottom:1px solid rgba(148,163,184,0.12); }
    .blup-me-left { display:flex; align-items:center; gap:10px; }
    .blup-avatar { width:34px; height:34px; border-radius:999px; background:linear-gradient(135deg,#0284c7,#38bdf8);
      display:flex; align-items:center; justify-content:center; font-weight:900; font-size:14px; color:#fff; position:relative; }
    .blup-dot { width:9px; height:9px; border-radius:999px; background:#22c55e; border:2px solid #0d111a; position:absolute; right:-1px; bottom:-1px; }
    .blup-rank-chip { font-size:11px; font-weight:800; padding:4px 8px; border-radius:6px; background:rgba(250,204,21,0.14); color:#fde047; border:1px solid rgba(250,204,21,0.3); }
    .blup-fr-add { display:flex; gap:6px; margin:14px 0 12px; }
    .blup-fr-add input { flex:1; background:#090d16; border:1px solid rgba(148,163,184,0.2); border-radius:7px; padding:7px 10px; color:#f1f5f9; font:inherit; font-size:12.5px; }
    .blup-fr-add button { border:none; border-radius:7px; background:#0284c7; color:#fff; font:700 12px/1 inherit; padding:0 12px; cursor:pointer; }
    .blup-fr-list { flex:1; overflow:auto; display:flex; flex-direction:column; gap:8px; }
    .blup-fr-empty { margin:auto 0; text-align:center; padding:24px 10px; color:#94a3b8; }
    .blup-fr-empty b { display:block; color:#e2e8f0; margin-bottom:6px; font-size:14px; }
    .blup-fr-row { display:flex; align-items:center; justify-content:space-between; padding:9px 10px; border-radius:8px; background:rgba(255,255,255,0.03); border:1px solid rgba(148,163,184,0.1); }
    .blup-open-client-pill { display:inline-flex; align-items:center; gap:6px; height:30px; padding:0 11px; border-radius:4px;
      background:rgba(14,22,36,0.9); border:1px solid rgba(56,189,248,0.42); color:#7dd3fc; font:700 11.5px/1 var(--es-head, inherit);
      letter-spacing:.06em; text-transform:uppercase; cursor:pointer; transition:background .15s, color .15s, border-color .15s; white-space:nowrap; }
    .blup-open-client-pill:hover { background:#0284c7; border-color:#38bdf8; color:#fff; }
    .blup-open-client-pill.is-floating { position:fixed; top:12px; right:16px; z-index:2147481000; border-radius:999px; box-shadow:0 8px 24px rgba(0,0,0,0.45); }
    .blup-dll-box { display:flex; align-items:center; gap:8px; padding:6px; border-radius:12px;
      background:rgba(15,23,42,0.88); border:1px solid rgba(148,163,184,0.24); box-shadow:0 10px 28px rgba(0,0,0,0.35); }
    .blup-dll-toggle { height:44px; padding:0 15px; border-radius:9px; border:1px solid rgba(148,163,184,0.22);
      background:rgba(30,41,59,0.75); color:#cbd5e1; font:700 12.5px/1.2 inherit; cursor:pointer;
      display:flex; flex-direction:column; align-items:flex-start; justify-content:center; gap:2px; transition:.15s; text-align:left; }
    .blup-dll-toggle:hover { border-color:rgba(56,189,248,0.55); color:#f8fafc; }
    .blup-dll-toggle.is-on { background:rgba(16,185,129,0.18); border-color:rgba(52,211,153,0.55); color:#a7f3d0; }
    .blup-dll-toggle small { font-size:10px; opacity:.82; max-width:190px; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
    .blup-dll-pick { height:44px; padding:0 13px; border-radius:9px; border:1px solid rgba(56,189,248,0.35);
      background:rgba(56,189,248,0.14); color:#7dd3fc; font:700 12px/1 inherit; cursor:pointer; transition:.15s; }
    .blup-dll-pick:hover { background:#0284c7; color:#ffffff; border-color:#38bdf8; }
  `;
  document.head.appendChild(STYLE);

  const cloud = () => window.__aimDesktop?.blupCloud;
  const collectStorage = () => {
    const out = {};
    try {
      for (let i = 0; i < localStorage.length; i++) {
        const k = localStorage.key(i);
        const v = k ? localStorage.getItem(k) : null;
        if (typeof v === "string" && v.length <= 20000) out[k] = v;
      }
    } catch {}
    return out;
  };
  const updApi = () => window.__aimDesktop?.updates;
  const pluginApi = () => window.__aimDesktop?.blupPlugin;
  let root = null;
  let pill = null;
  let state = {
    open: true,
    authMode: "login", // "login" | "register"
    hubTab: "overview", // "overview" | "notes" | "servers" | "setup"
    signedIn: false,
    guest: false,
    user: null,
    profile: null,
    install: null,
    update: null,
    releases: [],
    latestRelease: null,
    updateAvailable: false,
    friends: [],
    invites: [],
    servers: [],
    leaderboard: [],
    rooms: [],
    lobbyName: "BlupBlup Lobi",
    lobbyMap: "ascent",
    lobbyMode: "5v5",
    lobbyAc: true,
    lobbyCodeInp: "",
    bugMsg: "",
    bugCat: "crash",
    bugStatus: "",
    hvhState: "idle", // "idle" | "queued" | "matched" | "launching"
    hvhQueueCount: 0,
    hvhGuestId: "guest-" + Math.random().toString(36).slice(2, 10),
    hvhTimer: null,
    hvhMatch: null,
    idm: { status: "idle", players: 0, maxPlayers: 10, bots: 0, spawnProtectSeconds: 3, scores: [] },
    plugin: { enabled: false, dllPath: "", exists: false },
    authErr: "",
    hubStatus: "",
    friendStatus: "",
    busy: false,
    showSetupCallout: true,
  };

  function el(tag, attrs = {}, ...children) {
    const n = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs)) {
      if (k === "class") n.className = v;
      else if (k === "onClick") n.addEventListener("click", v);
      else if (k === "onInput") n.addEventListener("input", v);
      else if (k === "type" || k === "placeholder" || k === "value" || k === "src" || k === "checked" || k === "maxLength") {
        n[k] = v;
      } else {
        n.setAttribute(k, v);
      }
    }
    for (const c of children) {
      if (c === null || c === undefined) continue;
      n.append(typeof c === "string" ? document.createTextNode(c) : c);
    }
    return n;
  }

  function makeBubbleLogo(size = 28) {
    const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    svg.setAttribute("width", String(size));
    svg.setAttribute("height", String(size));
    svg.setAttribute("viewBox", "0 0 36 36");
    const c1 = document.createElementNS("http://www.w3.org/2000/svg", "circle");
    c1.setAttribute("cx", "14"); c1.setAttribute("cy", "22"); c1.setAttribute("r", "9.5");
    c1.setAttribute("fill", "#38bdf8");
    const c2 = document.createElementNS("http://www.w3.org/2000/svg", "circle");
    c2.setAttribute("cx", "25"); c2.setAttribute("cy", "11.5"); c2.setAttribute("r", "6");
    c2.setAttribute("fill", "#7dd3fc");
    svg.append(c1, c2);
    return svg;
  }

  function stopHvhPoll() {
    if (state.hvhTimer) { clearInterval(state.hvhTimer); state.hvhTimer = null; }
  }

  async function launchHvhMatch(res) {
    stopHvhPoll();
    state.hvhState = "launching";
    state.hvhMatch = res;
    state.hubStatus = tx(
      `Match found on ${String(res.map || "ascent").toUpperCase()} (${res.players || 2}p HvH)! Launching...`,
      `Eşleşme bulundu: ${String(res.map || "ascent").toUpperCase()} (${res.players || 2} kişi HvH)! Başlatılıyor...`
    );
    render();
    const joined = await window.__aimDesktop?.blupIdm?.hvhJoin?.({
      arenaId: res.arenaId,
      map: res.map,
      username: state.profile?.username || state.user?.username || "Player",
      storage: collectStorage(),
    });
    if (joined?.ok) {
      state.hvhState = "idle";
      state.open = false;
      state.hubStatus = "";
      render();
    } else {
      state.hvhState = "idle";
      state.hubStatus = joined?.error || tx("Could not enter HvH match.", "HvH maçına girilemedi.");
      render();
    }
  }

  async function toggleHvhQueue() {
    const idm = window.__aimDesktop?.blupIdm;
    if (!idm?.hvhQueue) return;
    if (state.hvhState === "queued") {
      stopHvhPoll();
      await idm.hvhLeave?.(state.hvhMatch?.userId || state.user?.id || state.hvhGuestId);
      state.hvhState = "idle";
      state.hvhQueueCount = 0;
      state.hubStatus = tx("Left 1v1 HvH queue.", "1v1 HvH sırasından çıkıldı.");
      render();
      return;
    }
    state.hvhState = "queued";
    state.hubStatus = tx("Searching for HvH opponent (random map)...", "HvH rakibi aranıyor (rastgele harita)...");
    render();
    const username = state.profile?.username || state.user?.username || "Player";
    const res = await idm.hvhQueue({ username, guestId: state.hvhGuestId });
    if (!res?.ok) {
      state.hvhState = "idle";
      state.hubStatus = res?.error || tx("Matchmaking unavailable.", "Eşleştirme servisine bağlanılamadı.");
      render();
      return;
    }
    state.hvhMatch = res;
    if (res.status === "matched" && res.arenaId) {
      await launchHvhMatch(res);
      return;
    }
    state.hvhQueueCount = res.queueCount || 1;
    render();
    stopHvhPoll();
    state.hvhTimer = setInterval(async () => {
      if (state.hvhState !== "queued") { stopHvhPoll(); return; }
      const q = await idm.hvhQueue({ username, guestId: state.hvhGuestId });
      if (q?.ok && q.status === "matched" && q.arenaId) {
        await launchHvhMatch(q);
      } else if (q?.ok) {
        state.hvhQueueCount = q.queueCount || 1;
        render();
      }
    }, 1400);
  }

  async function refreshCloudAndReleases() {
    const c = cloud();
    if (!c) return;
    try {
      const st = await c.status();
      if (st?.ok) {
        state.signedIn = !!st.signedIn;
        state.user = st.user;
        state.profile = st.profile;
        state.install = st.install;
        state.update = st.update;
        if (state.signedIn && st.profile?.username) {
          localStorage.setItem("blup-cloud-user", st.profile.username);
        }
      }
    } catch {}
    try {
      const rel = await c.releases();
      if (rel?.ok) {
        state.releases = rel.releases || [];
        state.latestRelease = rel.latest || null;
        state.updateAvailable = !!rel.updateAvailable;
      }
    } catch {}
    if (state.signedIn) {
      try {
        const fr = await c.friends();
        state.friends = fr?.friends || [];
        state.invites = fr?.invites || [];
      } catch {}
      try {
        const sv = await c.servers();
        state.servers = sv?.servers || [];
      } catch {}
    }
    try {
      const idm = await window.__aimDesktop?.blupIdm?.status?.();
      if (idm) state.idm = idm;
    } catch {}
    try {
      const lb = await c.leaderboard?.();
      if (lb?.ok) state.leaderboard = lb.players || [];
    } catch {}
    try {
      const rms = await c.rooms?.();
      if (rms?.ok) state.rooms = rms.rooms || [];
    } catch {}
    try {
      const plg = await pluginApi()?.get?.();
      if (plg) state.plugin = plg;
    } catch {}
    render();
  }

  function buildAuthView() {
    const wrap = el("div", { class: "blup-auth" });
    const left = el("div", { class: "blup-auth-left" });

    left.append(el("div", { class: "blup-auth-brand" }, makeBubbleLogo(30), el("span", {}, "BLUPBLUP")));

    const tabRow = el("div", { class: "blup-auth-tabs" },
      el("button", {
        class: `blup-auth-tab ${state.authMode === "login" ? "on" : ""}`,
        onClick: () => { state.authMode = "login"; state.authErr = ""; render(); },
      }, tx("Sign In", "Giriş Yap")),
      el("button", {
        class: `blup-auth-tab ${state.authMode === "register" ? "on" : ""}`,
        onClick: () => { state.authMode = "register"; state.authErr = ""; render(); },
      }, tx("Create Account", "Hesap Aç"))
    );
    left.append(tabRow);

    let usrVal = "", pwVal = "", stayChecked = true;
    const ruleHint = el("div", { class: "blup-rule-hint" },
      tx("3–16 English letters/digits (A-Z, 0-9). No Turkish chars or symbols.", "3–16 İngilizce harf/rakam (A-Z, 0-9). Türkçe harf veya sembol yasak."));
    const userInp = el("input", {
      class: "blup-input", type: "text", maxLength: 16,
      placeholder: tx("USERNAME", "KULLANICI ADI"),
      onInput: (e) => {
        usrVal = e.target.value;
        const bad = usrVal.length > 0 && !USERNAME_RE.test(usrVal);
        userInp.classList.toggle("invalid", bad);
        ruleHint.classList.toggle("err", bad);
        goBtn.classList.toggle("ready", USERNAME_RE.test(usrVal) && pwVal.length >= 8);
      },
    });
    const pwInp = el("input", {
      class: "blup-input", type: "password", maxLength: 128,
      placeholder: tx("PASSWORD", "ŞİFRE"),
      onInput: (e) => {
        pwVal = e.target.value;
        goBtn.classList.toggle("ready", USERNAME_RE.test(usrVal) && pwVal.length >= 8);
      },
    });
    const stayBox = el("input", { type: "checkbox", checked: true });
    stayBox.addEventListener("change", () => { stayChecked = stayBox.checked; });
    const errBox = el("div", { class: `blup-auth-err ${state.authErr ? "show" : ""}` }, state.authErr);

    const submit = async () => {
      if (state.busy) return;
      if (!USERNAME_RE.test(usrVal.trim())) {
        state.authErr = tx("Username must be 3–16 English letters/digits only (A-Z, a-z, 0-9).", "Kullanıcı adı 3–16 arası yalnızca İngilizce harf ve rakam olmalı (A-Z, a-z, 0-9).");
        render(); return;
      }
      if (pwVal.length < 8) {
        state.authErr = tx("Password must be at least 8 characters with letters and digits/symbols.", "Şifre en az 8 karakter olmalı ve harf + rakam/sembol içermelidir.");
        render(); return;
      }
      state.busy = true;
      state.authErr = "";
      goBtn.textContent = "…";
      try {
        const res = state.authMode === "register"
          ? await cloud().register({ username: usrVal.trim(), password: pwVal, staySignedIn: stayChecked })
          : await cloud().login({ username: usrVal.trim(), password: pwVal, staySignedIn: stayChecked });
        if (!res?.ok) {
          state.authErr = res?.error || tx("Authentication failed.", "Giriş başarısız.");
        } else {
          state.signedIn = true;
          state.user = res.user;
          state.profile = res.profile;
          state.authErr = "";
          refreshCloudAndReleases();
        }
      } catch (err) {
        state.authErr = err?.message || "Connection error.";
      } finally {
        state.busy = false;
        render();
      }
    };

    const goBtn = el("button", { class: "blup-auth-go", onClick: submit }, "→");
    pwInp.addEventListener("keydown", (e) => { if (e.key === "Enter") submit(); });
    userInp.addEventListener("keydown", (e) => { if (e.key === "Enter") submit(); });

    left.append(
      el("div", { class: "blup-lbl" }, tx("USERNAME", "KULLANICI ADI")),
      userInp,
      ruleHint,
      el("div", { class: "blup-lbl" }, tx("PASSWORD", "ŞİFRE")),
      pwInp,
      el("label", { class: "blup-check" }, stayBox, el("span", {}, tx("Stay signed in", "Oturumu açık tut"))),
      errBox,
      goBtn,
      el("div", { class: "blup-auth-foot" },
        el("button", {
          class: "blup-link-btn",
          onClick: () => { state.guest = true; render(); },
        }, tx("CONTINUE OFFLINE", "ÇEVRİMDIŞI DEVAM ET")),
        el("span", {}, `v${state.install?.version || "1.6.2"}`)
      )
    );

    const art = el("div", { class: "blup-auth-art" },
      el("img", { class: "blup-auth-art-map", src: "/local/loading/maps/ascent.cover.webp" }),
      el("div", { class: "blup-auth-art-grad" }),
      el("img", { class: "blup-auth-art-agent", src: "/local/loading/agents/reyna.webp" }),
      el("div", { class: "blup-auth-badge" },
        el("h2", {}, "BLUPBLUP"),
        el("p", {}, tx(
          "Encrypted Cloudflare accounts, global 5v5 rank telemetry, Bot Match & custom tactical training.",
          "Şifreli Cloudflare hesap sistemi, global 5v5 rank, Bot Maçları ve taktiksel antrenman merkezi."
        ))
      )
    );

    wrap.append(left, art);
    return wrap;
  }

  async function onPrimaryAction() {
    const up = updApi();
    if (state.install?.needsFirstSetup && state.latestRelease) {
      // Missing local native engine on first-run: run installer or open latest release
      if (up && state.update?.supported) {
        state.hubStatus = tx("Installing latest BlupBlup build...", "BlupBlup ilk kurulum başlatılıyor...");
        render();
        await up.check();
        await up.install();
        return;
      }
    }
    if (state.updateAvailable) {
      if (up && state.update?.supported && state.update?.status === "available") {
        state.hubStatus = tx("Downloading verified GitHub release...", "GitHub sürümü indiriliyor...");
        render();
        await up.install();
        return;
      } else if (up?.releases) {
        up.releases();
        return;
      }
    }
    // Ready -> enter active BlupBlup game lobby
    state.open = false;
    render();
  }

  function buildMainHub() {
    const wrap = el("div", { class: "blup-hub-wrap" });

    // Left narrow icon rail (Screenshot 5)
    const rail = el("div", { class: "blup-rail" },
      el("div", { style: "margin-bottom:10px" }, makeBubbleLogo(28)),
      el("button", {
        class: `blup-rail-btn ${state.hubTab === "overview" ? "on" : ""}`, title: "Overview",
        onClick: () => { state.hubTab = "overview"; render(); },
      }, "◈"),
      el("button", {
        class: `blup-rail-btn ${state.hubTab === "lobbies" ? "on" : ""}`, title: "Lobbies",
        onClick: () => { state.hubTab = "lobbies"; refreshCloudAndReleases(); render(); },
      }, "⚔"),
      el("button", {
        class: `blup-rail-btn ${state.hubTab === "leaderboard" ? "on" : ""}`, title: "Leaderboard",
        onClick: () => { state.hubTab = "leaderboard"; render(); },
      }, "🏆"),
      el("button", {
        class: `blup-rail-btn ${state.hubTab === "bug" ? "on" : ""}`, title: "Report Bug",
        onClick: () => { state.hubTab = "bug"; render(); },
      }, "!"),
      el("button", {
        class: `blup-rail-btn ${state.hubTab === "setup" ? "on" : ""}`, title: "Setup & Files",
        onClick: () => { state.hubTab = "setup"; render(); },
      }, "⚙"),
      el("div", { class: "blup-rail-foot" },
        el("button", {
          class: "blup-rail-btn", title: tx("Sign Out", "Çıkış Yap"),
          onClick: async () => {
            await cloud()?.logout();
            state.signedIn = false; state.guest = false; state.user = null; state.profile = null;
            render();
          },
        }, "↪")
      )
    );

    const stage = el("div", { class: "blup-stage" },
      el("img", { class: "blup-hero-bg", src: "/local/loading/maps/ascent.cover.webp" }),
      el("div", { class: "blup-hero-grad" }),
      el("img", { class: "blup-hero-agent", src: "/local/loading/agents/phoenix.webp" })
    );

    // Top Navigation (Overview / Patch Notes / Servers / Setup)
    const navTab = (id, label) => el("button", {
      class: `blup-nav-btn ${state.hubTab === id ? "on" : ""}`,
      onClick: () => { state.hubTab = id; render(); },
    }, label);

    stage.append(el("div", { class: "blup-topbar" },
      el("div", { class: "blup-wordmark" }, "BLUPBLUP", el("small", {}, "OPENVAIM FORK")),
      el("div", { class: "blup-nav" },
        navTab("overview", tx("Overview", "Genel Bakış")),
        navTab("lobbies", tx("1v1 HvH & Lobbies", "1v1 HvH & Lobiler")),
        navTab("servers", tx("Infinite DM", "Infinite DM")),
        navTab("leaderboard", tx("Top 100", "Sıralama")),
        navTab("setup", tx("Updates", "Sürüm & Destek"))
      )
    ));

    const center = el("div", { class: "blup-center" });

    if (state.hubTab === "overview") {
      center.append(el("div", { class: "blup-overview-copy" },
        el("h1", {}, "BLUPBLUP"),
        el("p", {}, tx(
          "Free-to-play tactical aim trainer & 5v5 custom arena. Battle smart Radiant CS bots, plant the Spike across real minimap zones, host Hamachi matches and climb the encrypted global rank.",
          "Taktiksel nişan ve 5v5 arena. Gerçek minimap sarı bölgelerine Spike kuran akıllı botlarla kapış, Hamachi üzerinden arkadaşlarınla oda kur ve şifreli global rankta yüksel."
        )),
        el("div", { class: "blup-plat" },
          el("span", {}, `• v${state.install?.version || "1.0.0"}`),
          el("span", {}, state.install?.engineReady ? tx("• Engine Ready", "• Oyun Motoru Hazır") : tx("• Setup Needed", "• Kurulum Gerekli")),
          el("span", {}, state.signedIn ? tx("• Account Online", "• Hesap Bağlı") : tx("• Offline Guest", "• Çevrimdışı Misafir"))
        )
      ));
    } else if (state.hubTab === "lobbies") {
      const nameInp = el("input", {
        class: "blup-input", style: "background:#090e18;color:#f1f5f9;border:1px solid rgba(148,163,184,0.24);margin-bottom:8px;",
        placeholder: tx("Lobby Name", "Lobi Adı"), value: state.lobbyName,
        onInput: (e) => { state.lobbyName = e.target.value; },
      });
      const mapSel = el("select", { class: "blup-input", style: "background:#090e18;color:#f1f5f9;border:1px solid rgba(148,163,184,0.24);margin-bottom:8px;" },
        ...[["ascent", "Ascent"], ["duality", "Bind"], ["triad", "Haven"], ["bonsai", "Split"], ["port", "Icebox"], ["jam", "Lotus"], ["pitt", "Pearl"], ["juliett", "Sunset"]].map(([id, lbl]) => el("option", { value: id }, lbl))
      );
      mapSel.value = state.lobbyMap;
      mapSel.addEventListener("change", () => { state.lobbyMap = mapSel.value; });
      const ruleSel = el("select", { class: "blup-input", style: "background:#090e18;color:#f1f5f9;border:1px solid rgba(148,163,184,0.24);margin-bottom:10px;" },
        el("option", { value: "1" }, tx("Anti-Cheat Clean (DLL Locked)", "Anti-Cheat Temiz (DLL Kapalı)")),
        el("option", { value: "0" }, tx("HvH Arena (DLL Open)", "HvH Serbest (DLL Açık)"))
      );
      ruleSel.value = state.lobbyAc ? "1" : "0";
      ruleSel.addEventListener("change", () => { state.lobbyAc = ruleSel.value === "1"; });
      const codeInp = el("input", {
        class: "blup-input", style: "background:#090e18;color:#f1f5f9;border:1px solid rgba(148,163,184,0.24);text-transform:uppercase;",
        placeholder: "BLUP-XXXX", value: state.lobbyCodeInp,
        onInput: (e) => { state.lobbyCodeInp = e.target.value; },
      });

      const hvhCard = el("div", { class: "blup-rel-item", style: "border:1px solid rgba(255,70,85,0.42);background:linear-gradient(135deg, rgba(28,16,28,0.92), rgba(12,18,30,0.92));margin-bottom:14px;display:flex;align-items:center;justify-content:space-between;gap:14px;" },
        el("div", {},
          el("b", { style: "color:#ff7b89;font-size:14px;display:block;" },
            tx("1v1 HvH Matchmaking · Random Map · DLL Unlocked", "1v1 HvH Eşleştirme · Rastgele Harita · DLL Açık")),
          el("div", { style: "font-size:12px;color:#cbd5e1;margin-top:4px;" },
            state.hvhState === "queued"
              ? tx(`Searching... (${state.hvhQueueCount} in queue · 2+ merges into 1 HvH arena)`, `Sırada bekleniyor... (${state.hvhQueueCount} kişi · 2 kişi 1v1, çok kişi tek ortak HvH lobisi)`)
              : tx("2 players match into a random-map 1v1 HvH duel. If multiple players queue together, everyone joins 1 shared HvH arena!", "2 kişi sıraya girerse rastgele haritada 1v1 HvH atar. Aynı anda çok kişi girerse herkes tek bir ortak HvH lobisinde oynar!"))
        ),
        el("button", {
          class: `blup-play-cta ${state.hvhState === "queued" ? "is-install" : ""}`,
          style: "height:42px;min-width:190px;justify-content:center;flex:none;",
          onClick: toggleHvhQueue,
        }, el("b", { style: "font-size:13px;" },
          state.hvhState === "queued" ? tx("CANCEL QUEUE", "SIRADAN ÇIK") : tx("FIND 1v1 HvH MATCH", "1v1 HvH BUL")))
      );
      const card = el("div", { class: "blup-panel-card", style: "max-width:760px;" },
        hvhCard,
        el("h3", {}, tx("Zero-Config Player Lobbies", "Portsuz & Sunucusuz Oyun Lobileri")),
        el("p", { style: "color:#94a3b8;font-size:12.5px;margin:0 0 12px;" },
          tx("Create a lobby in 1 click without port forwarding or join any active room below.", "Port açmadan veya sunucu kiralamadan tek tıkla lobi kur ya da aşağıdaki açık lobilerden birine gir.")),
        el("div", { style: "display:grid;grid-template-columns:1fr 1fr;gap:14px;margin-bottom:14px;" },
          el("div", { class: "blup-rel-item", style: "margin:0;" },
            el("b", { style: "color:#7dd3fc;display:block;margin-bottom:8px;" }, tx("Create Lobby", "Yeni Lobi Kur")),
            nameInp, mapSel, ruleSel,
            el("button", {
              class: "blup-play-cta", style: "height:40px;width:100%;justify-content:center;",
              onClick: async () => {
                state.hubStatus = tx("Opening lobby...", "Lobi açılıyor...");
                render();
                const res = await window.__aimDesktop?.blupIdm?.openLobby?.({
                  name: state.lobbyName, map: state.lobbyMap, mode: state.lobbyMode, antiCheat: state.lobbyAc, storage: collectStorage(),
                });
                if (res?.ok) {
                  state.hubStatus = tx(`Lobby Live: ${res.room?.code || ""}`, `Lobi Açıldı: ${res.room?.code || ""}`);
                  state.open = false;
                  render();
                } else {
                  state.hubStatus = res?.error || tx("Could not create lobby.", "Lobi açılamadı.");
                  render();
                }
              },
            }, el("b", { style: "font-size:13px;" }, tx("CREATE & START LOBBY", "LOBİ KUR & BAŞLAT")))
          ),
          el("div", { class: "blup-rel-item", style: "margin:0;display:flex;flex-direction:column;justify-content:space-between;" },
            el("div", {},
              el("b", { style: "color:#7dd3fc;display:block;margin-bottom:8px;" }, tx("Join by Room Code", "Oda Koduyla Katıl")),
              codeInp
            ),
            el("div", { style: "display:flex;gap:8px;margin-top:10px;" },
              el("button", {
                class: "blup-play-cta is-install", style: "height:40px;flex:1;min-width:0;justify-content:center;",
                onClick: async () => {
                  const res = await window.__aimDesktop?.blupIdm?.joinLobby?.({ code: state.lobbyCodeInp, playerName: state.user?.username || "Player", storage: collectStorage() });
                  if (res?.ok) { state.open = false; render(); }
                  else { state.hubStatus = res?.error || tx("Lobby not found.", "Lobi bulunamadı."); render(); }
                },
              }, el("b", { style: "font-size:13px;" }, tx("JOIN CODE", "KODLA GİR"))),
              el("button", {
                class: "blup-callout-btn", style: "width:auto;padding:0 14px;",
                onClick: () => refreshCloudAndReleases(),
              }, tx("REFRESH", "YENİLE"))
            )
          )
        ),
        el("b", { style: "font-size:12px;color:#7dd3fc;text-transform:uppercase;letter-spacing:.06em;" }, tx(`Active Lobbies (${state.rooms.length})`, `Aktif Lobiler (${state.rooms.length})`))
      );
      const listWrap = el("div", { style: "margin-top:8px;max-height:190px;overflow:auto;" });
      if (!state.rooms.length) {
        listWrap.append(el("div", { style: "font-size:12.5px;color:#94a3b8;padding:8px 0;" }, tx("No open lobbies right now. Create one to invite friends!", "Şu an açık lobi yok. İlk lobiyi sen kurup kodunu paylaşabilirsin!")));
      } else {
        for (const r of state.rooms) {
          listWrap.append(el("div", { class: "blup-lb-row", style: "grid-template-columns:1fr 90px 80px 92px;" },
            el("div", {},
              el("b", { style: "color:#f8fafc" }, `${r.name} `),
              el("span", { style: "color:#38bdf8;font-weight:700" }, `[${r.code}]`),
              el("div", { style: "font-size:11px;color:#94a3b8" }, `${r.host_name} · ${r.map} · ${r.anti_cheat ? "Anti-Cheat" : "HvH"}`)
            ),
            el("span", { style: "color:#7dd3fc" }, r.mode || "5v5"),
            el("span", {}, `${r.players || 1}/${r.max_players || 10}`),
            el("button", {
              class: "blup-callout-btn", style: "padding:7px 10px;",
              onClick: async () => {
                const res = await window.__aimDesktop?.blupIdm?.joinLobby?.({ code: r.code, playerName: state.user?.username || "Player", storage: collectStorage() });
                if (res?.ok) { state.open = false; render(); }
                else { state.hubStatus = res?.error || tx("Join failed.", "Katılınamadı."); render(); }
              },
            }, tx("JOIN", "KATIL"))
          ));
        }
      }
      card.append(listWrap);
      center.append(card);
    } else if (state.hubTab === "leaderboard") {
      const card = el("div", { class: "blup-panel-card" },
        el("h3", {}, tx("Global Top 100 Leaderboard", "Küresel İlk 100 Sıralaması")),
        el("div", { class: "blup-lb-row", style: "background:transparent;border:0;color:#7dd3fc;font-weight:700;font-size:11px;text-transform:uppercase" },
          el("span", {}, "#"),
          el("span", {}, tx("Player", "Oyuncu")),
          el("span", {}, tx("Rank", "Rütbe")),
          el("span", {}, "ELO"),
          el("span", {}, "K/D")
        )
      );
      if (!state.leaderboard.length) {
        card.append(el("p", { style: "color:#94a3b8;font-size:13px;" }, tx("No ranked players recorded yet. Play 5v5 matches while signed in!", "Henüz sıralamaya giren oyuncu yok. Giriş yaparak 5v5 oyna!")));
      } else {
        state.leaderboard.slice(0, 100).forEach((pl, idx) => {
          const kd = pl.deaths ? (Number(pl.kills || 0) / Number(pl.deaths)).toFixed(2) : String(pl.kills || 0);
          card.append(el("div", { class: "blup-lb-row" },
            el("b", { style: idx < 3 ? "color:#fde047" : "color:#94a3b8" }, `#${idx + 1}`),
            el("b", { style: "color:#f8fafc" }, pl.username || "Player"),
            el("span", { style: "color:#7dd3fc" }, `${pl.tier_name || "Gold"}`),
            el("span", {}, String(pl.elo || 1000)),
            el("span", {}, kd)
          ));
        });
      }
      center.append(card);
    } else if (state.hubTab === "bug") {
      const catSel = el("select", { class: "blup-input", style: "background:#090e18;color:#f1f5f9;border:1px solid rgba(148,163,184,0.24);margin-bottom:8px;" },
        el("option", { value: "crash" }, tx("Crash / Setup / Engine", "Çökme / Kurulum / Motor")),
        el("option", { value: "multiplayer" }, tx("Multiplayer / Server", "Çok Oyunculu / Sunucu")),
        el("option", { value: "gameplay" }, tx("Gameplay / Bots / Skins", "Oynanış / Botlar / Kaplama")),
        el("option", { value: "ui" }, tx("UI / Language / Font", "Arayüz / Dil / Yazı Tipi"))
      );
      catSel.value = state.bugCat;
      catSel.addEventListener("change", () => { state.bugCat = catSel.value; });
      const msgBox = el("textarea", {
        class: "blup-bug-ta",
        placeholder: tx("Describe what happened. Client version and engine state will attach automatically.", "Karşılaştığın sorunu kısaca anlat. İstemci sürümü ve motor durumu otomatik eklenir."),
        value: state.bugMsg,
        onInput: (e) => { state.bugMsg = e.target.value; },
      });
      const card = el("div", { class: "blup-panel-card" },
        el("h3", {}, tx("One-Click Bug & Crash Report", "Tek Tuş Hata / Çökme Bildirimi")),
        el("p", { style: "color:#94a3b8;font-size:12.5px;margin:0 0 10px;" }, tx(`Auto-attached telemetry: v${state.install?.version || "1.0.0"} · Engine: ${state.install?.engineReady ? "OK" : "Missing"} · Maps: ${state.install?.mapCount || 0}`, `Otomatik bilgi: v${state.install?.version || "1.0.0"} · Motor: ${state.install?.engineReady ? "Hazır" : "Eksik"} · Harita: ${state.install?.mapCount || 0}`)),
        catSel,
        msgBox,
        el("div", { style: "display:flex;align-items:center;gap:12px;" },
          el("button", {
            class: "blup-play-cta is-install", style: "height:42px;min-width:190px;",
            onClick: async () => {
              state.bugStatus = tx("Sending report...", "Rapor gönderiliyor...");
              render();
              const res = await cloud().bugReport({ category: state.bugCat, message: state.bugMsg });
              state.bugStatus = res?.ok ? tx("Report submitted! Thank you.", "Bildirim gönderildi! Teşekkürler.") : (res?.error || "Failed.");
              if (res?.ok) state.bugMsg = "";
              render();
            },
          }, el("b", { style: "font-size:13px;" }, tx("SEND REPORT", "RAPORU GÖNDER"))),
          el("span", { style: "font-size:12.5px;color:#7dd3fc;" }, state.bugStatus || "")
        )
      );
      center.append(card);
    } else if (state.hubTab === "notes") {
      const card = el("div", { class: "blup-panel-card" },
        el("h3", {}, tx("GitHub Releases (papiniz/BlupBlup)", "GitHub Sürümleri (papiniz/BlupBlup)"))
      );
      if (!state.releases.length) {
        card.append(el("p", { style: "color:#94a3b8;font-size:13px;" }, tx("No published releases found yet or offline.", "Henüz yayınlanmış release bulunamadı veya bağlantı yok.")));
      } else {
        for (const r of state.releases.slice(0, 4)) {
          card.append(el("div", { class: "blup-rel-item" },
            el("b", { style: "color:#7dd3fc;" }, `${r.tag} — ${r.name}`),
            el("pre", {}, r.notes || tx("No release notes.", "Sürüm notu yok."))
          ));
        }
      }
      center.append(card);
    } else if (state.hubTab === "servers") {
      const idm = state.idm || {};
      const idmOn = idm.status === "active" || (idm.players || 0) > 0;
      const card = el("div", { class: "blup-panel-card" },
        el("h3", {}, tx("Infinite Deathmatch (Cloudflare) & Custom Servers", "Infinite Deathmatch (Cloudflare) & Özel Sunucular")),
        el("div", { class: "blup-rel-item", style: "border:1px solid rgba(56,189,248,0.35);margin-bottom:14px;" },
          el("b", { style: "color:#38bdf8;" }, tx(`Infinite Deathmatch · ${idmOn ? `ACTIVE (${idm.players || 0}/10)` : "IDLE · Wakes on Join"}`, `Infinite Deathmatch · ${idmOn ? `AKTİF (${idm.players || 0}/10)` : "BOŞTA · Girişte Uyanır"}`)),
          el("div", { style: "font-size:12px;color:#cbd5e1;margin:6px 0 10px;" },
            tx("Max 10 real players · 0 bots · 3s spawn protection · Auto-sleeps after 5m empty · Scores saved on Cloudflare.", "Maks 10 gerçek oyuncu · 0 bot · 3 sn doğma koruması · 5 dk boşta uyku · Skorlar kalıcı olarak Cloudflare'da kaydedilir.")),
          el("button", {
            class: "blup-play-cta", style: "height:40px;min-width:210px;",
            onClick: async () => {
              state.hubStatus = tx("Connecting & launching Infinite DM...", "Infinite DM sunucusuna bağlanılıyor ve maç başlatılıyor...");
              render();
              const res = await window.__aimDesktop?.blupIdm?.join?.({ storage: collectStorage() });
              if (res?.ok) { state.open = false; state.hubStatus = ""; render(); }
              else { state.hubStatus = res?.error || tx("Sign in to join Infinite DM.", "Giriş gerekli."); render(); }
            },
          }, el("b", { style: "font-size:13px;" }, tx("WAKE & JOIN INFINITE DM", "UYANDIR VE INFINITE DM'YE GİR")))
        ),
        el("p", { style: "color:#cbd5e1;font-size:13px;margin:0 0 12px;" },
          tx("Open the full Multiplayer Hub inside the game to host Hamachi servers, launch 5v5 Spike or Deathmatch FFA.", "Hamachi sunucu kurmak, 5v5 Spike veya Deathmatch FFA başlatmak için oyun içi Çok Oyunculu Merkezini aç.")),
        el("button", {
          class: "blup-play-cta", style: "height:44px;",
          onClick: () => {
            state.open = false;
            render();
            setTimeout(() => document.getElementById("blup-mp-open-btn")?.click(), 120);
          },
        }, el("b", { style: "font-size:14px;" }, tx("OPEN MULTIPLAYER & BOT MATCH HUB", "ÇOK OYUNCULU & BOT MAÇI MERKEZİNİ AÇ")))
      );
      if (state.servers.length) {
        for (const s of state.servers.slice(0, 5)) {
          card.append(el("div", { class: "blup-rel-item" },
            el("b", {}, `${s.name} (${s.mode} · ${s.map})`),
            el("div", { style: "font-size:12px;color:#94a3b8;" }, `${s.ip}:${s.port} · ${s.players}/${s.max_players}`)
          ));
        }
      }
      center.append(card);
    } else {
      const card = el("div", { class: "blup-panel-card" },
        el("h3", {}, tx("First-Time Setup & GitHub Auto-Updater", "İlk Kurulum & GitHub Güncelleyici")),
        el("p", { style: "color:#cbd5e1;font-size:13px;" },
          tx(`Install path: ${state.install?.installDir || "Source"}`, `Kurulum klasörü: ${state.install?.installDir || "Kaynak"}`)),
        el("p", { style: "color:#94a3b8;font-size:12.5px;" },
          tx(`Native engine: ${state.install?.engineReady ? "Verified OK" : "Missing"} | Maps: ${state.install?.mapCount || 0}`,
            `Native Motor: ${state.install?.engineReady ? "Doğrulandı" : "Eksik"} | Harita Sayısı: ${state.install?.mapCount || 0}`)),
        el("div", { style: "display:flex;gap:10px;margin-top:12px;flex-wrap:wrap;" },
          el("button", {
            class: "blup-play-cta", style: "height:42px;min-width:170px;",
            onClick: async () => {
              state.hubStatus = tx("Checking GitHub...", "GitHub denetleniyor...");
              render();
              await updApi()?.check();
              await refreshCloudAndReleases();
            },
          }, el("b", { style: "font-size:13px;" }, tx("CHECK UPDATES", "GÜNCELLEME DENETLE"))),
          el("button", {
            class: "blup-play-cta is-install", style: "height:42px;min-width:170px;",
            onClick: () => updApi()?.releases(),
          }, el("b", { style: "font-size:13px;" }, tx("OPEN GITHUB RELEASES", "GITHUB RELEASES AÇ")))
        )
      );
      center.append(card);
    }

    // Bottom-Left Primary CTA + Screenshot 5 Setup Callout Card
    const ctaRow = el("div", { class: "blup-cta-row" });
    const needsSetup = !!state.install?.needsFirstSetup;
    const upd = state.update;
    const isDownloading = upd?.status === "downloading" || upd?.status === "checking-files" || upd?.status === "installing";
    let btnTitle = tx("PLAY", "OYNA");
    let btnSub = tx("LAUNCH BLUPBLUP", "BLUPBLUP'U BAŞLAT");
    if (isDownloading) {
      btnTitle = `${tx("Updating", "Güncelleniyor")} ${upd.progress || 0}%`;
      btnSub = tx("VERIFYING SHA-256...", "SHA-256 DOĞRULANIYOR...");
    } else if (needsSetup) {
      btnTitle = tx("Install", "Kur");
      btnSub = tx("FIRST-TIME SETUP", "İLK KURULUM");
    } else if (state.updateAvailable && state.latestRelease) {
      btnTitle = tx("Update", "Güncelle");
      btnSub = state.latestRelease.tag;
    }

    ctaRow.append(el("button", {
      class: `blup-play-cta ${needsSetup || state.updateAvailable ? "is-install" : ""}`,
      onClick: onPrimaryAction,
    }, el("div", {}, el("b", {}, btnTitle), el("small", {}, btnSub))));

    ctaRow.append(el("button", {
      class: `blup-play-cta ${state.hvhState === "queued" ? "is-install" : ""}`,
      style: "min-width:205px;background:linear-gradient(135deg,#0f172a 0%,#1e293b 100%);border:1px solid rgba(56,189,248,0.45);box-shadow:0 10px 26px rgba(2,132,199,0.22);",
      onClick: toggleHvhQueue,
    }, el("div", {},
      el("b", { style: "font-size:16px;" }, state.hvhState === "queued" ? tx("Searching HvH...", "HvH Aranıyor...") : tx("1v1 HvH Queue", "1v1 HvH Eşleşme")),
      el("small", {}, state.hvhState === "queued" ? tx(`${state.hvhQueueCount} IN QUEUE · CANCEL`, `${state.hvhQueueCount} KİŞİ · İPTAL`) : tx("RANDOM MAP · DLL OPEN", "RASTGELE HARİTA · DLL AÇIK"))
    )));

    // Automatic Internal DLL loader button + DLL file picker
    if (pluginApi()) {
      const plg = state.plugin || { enabled: false, dllPath: "", exists: false };
      const fileName = plg.dllPath ? plg.dllPath.split(/[\\/]/).pop() : "";
      const active = !!(plg.enabled && fileName);
      const toggleLabel = active
        ? tx("Auto-Load DLL: ON", "Otomatik DLL Yükle: AÇIK")
        : tx("Auto-Load DLL: OFF", "Otomatik DLL Yükle: KAPALI");
      const subLabel = fileName
        ? (plg.exists ? fileName : tx(`${fileName} (missing)`, `${fileName} (bulunamadı)`))
        : tx("Click to pick .dll file", "Açmak için .dll dosyası seç");

      const dllBox = el("div", { class: "blup-dll-box" },
        el("button", {
          type: "button",
          class: `blup-dll-toggle ${active ? "is-on" : ""}`,
          title: plg.dllPath || tx("Select an Internal SDK DLL to auto-load", "Otomatik yüklenecek Internal SDK DLL seç"),
          onClick: async () => {
            if (!plg.dllPath) {
              const res = await pluginApi().choose();
              if (res) state.plugin = res;
              if (res?.ok) state.hubStatus = tx(`Auto-load enabled: ${res.dllPath.split(/[\\/]/).pop()}`, `Otomatik yükleme açıldı: ${res.dllPath.split(/[\\/]/).pop()}`);
              render();
              return;
            }
            const res = await pluginApi().setEnabled(!plg.enabled);
            if (res) state.plugin = res;
            state.hubStatus = res?.enabled
              ? tx("Internal DLL auto-load enabled.", "Otomatik DLL yükleme açıldı.")
              : tx("Internal DLL auto-load disabled.", "Otomatik DLL yükleme kapatıldı.");
            render();
          },
        }, el("span", {}, toggleLabel), el("small", {}, subLabel)),
        el("button", {
          type: "button",
          class: "blup-dll-pick",
          onClick: async () => {
            const res = await pluginApi().choose();
            if (res) state.plugin = res;
            if (res?.ok) state.hubStatus = tx(`Selected DLL: ${res.dllPath.split(/[\\/]/).pop()}`, `Seçilen DLL: ${res.dllPath.split(/[\\/]/).pop()}`);
            render();
          },
        }, plg.dllPath ? tx("Change DLL", "DLL Değiştir") : tx("Pick DLL", "DLL Seç"))
      );
      ctaRow.append(dllBox);
    }

    if (state.showSetupCallout) {
      const calloutTitle = needsSetup ? tx("Install Native Engine", "İlk Kurulum Gerekli")
        : state.updateAvailable ? tx(`Update ${state.latestRelease?.tag || ""} Ready`, `Yeni Sürüm Hazır`)
        : tx("System Integrity Verified", "Sistem & Motor Hazır");
      const calloutBody = needsSetup
        ? tx("BlupBlup will download and verify missing game files automatically.", "BlupBlup eksik oyun dosyalarını otomatik indirip doğrulayacak.")
        : state.updateAvailable
          ? tx("A newer BlupBlup version is available. Click Update to upgrade cleanly.", "Yeni BlupBlup sürümü hazır. Güncelle butonuna basarak yükseltebilirsin.")
          : tx("Game files and account sync are ready. Pick Play or open Lobbies to jump in.", "Oyun dosyaları ve hesabın hazır. Oyna veya Lobiler sekmesinden hemen maça girebilirsin.");
      ctaRow.append(el("div", { class: "blup-callout" },
        makeBubbleLogo(22),
        el("h4", {}, calloutTitle),
        el("p", {}, state.hubStatus || calloutBody),
        el("button", {
          class: "blup-callout-btn",
          onClick: () => {
            if (needsSetup || state.updateAvailable) onPrimaryAction();
            else { state.showSetupCallout = false; render(); }
          },
        }, (needsSetup || state.updateAvailable) ? tx("INSTALL / UPDATE", "KUR / GÜNCELLE") : tx("GOT IT", "TAMAM"))
      ));
    }

    center.append(ctaRow);
    stage.append(center);

    // Right Docked Social & Rank Sidebar (Screenshot 5)
    const social = el("div", { class: "blup-social" });
    const uname = state.profile?.username || state.user?.username || (state.guest ? "Guest" : "Player");
    const rankStr = state.profile ? `${state.profile.tierName || "Gold"} · ${state.profile.rr ?? 0} RR` : "Unranked";
    social.append(el("div", { class: "blup-me" },
      el("div", { class: "blup-me-left" },
        el("div", { class: "blup-avatar" }, uname.slice(0, 1).toUpperCase(), el("div", { class: "blup-dot" })),
        el("div", {},
          el("div", { style: "font-weight:800;font-size:14px;color:#f8fafc;" }, uname),
          el("div", { style: "font-size:11.5px;color:#4ade80;font-weight:600;" }, state.signedIn ? tx("Online · Encrypted", "Çevrimiçi · Şifreli") : tx("Offline Guest", "Çevrimdışı"))
        )
      ),
      el("span", { class: "blup-rank-chip" }, rankStr)
    ));

    let frName = "";
    const frInp = el("input", {
      type: "text", maxLength: 16, placeholder: tx("Add friend (A-Z/0-9)", "Arkadaş ekle (A-Z/0-9)"),
      onInput: (e) => { frName = e.target.value; },
    });
    const frAddBtn = el("button", {
      onClick: async () => {
        if (!state.signedIn) { state.friendStatus = tx("Sign in to add friends.", "Arkadaş eklemek için giriş yap."); render(); return; }
        const res = await cloud().addFriend(frName.trim());
        state.friendStatus = res?.ok ? tx(`Added ${res.friend}!`, `${res.friend} eklendi!`) : (res?.error || "Failed.");
        refreshCloudAndReleases();
      },
    }, "+");
    social.append(el("div", { class: "blup-fr-add" }, frInp, frAddBtn));
    if (state.friendStatus) {
      social.append(el("div", { style: "font-size:11.5px;color:#7dd3fc;margin-bottom:8px;" }, state.friendStatus));
    }

    const frList = el("div", { class: "blup-fr-list" });
    if (!state.friends.length) {
      frList.append(el("div", { class: "blup-fr-empty" },
        el("b", {}, tx("The party starts here", "Parti burada başlar")),
        el("span", { style: "font-size:12px;" }, tx("No friends yet, but you're not alone. Add players to team up.", "Henüz arkadaşın yok. Birlikte oynamak için yukarıdan ekle."))
      ));
    } else {
      for (const f of state.friends) {
        frList.append(el("div", { class: "blup-fr-row" },
          el("div", {},
            el("div", { style: "font-weight:700;font-size:13px;color:#f1f5f9;" }, f.username),
            el("div", { style: "font-size:11px;color:#94a3b8;" }, `${f.tierName} · ${f.status}`)
          ),
          el("button", {
            style: "border:1px solid rgba(56,189,248,0.35);background:rgba(56,189,248,0.12);color:#7dd3fc;border-radius:6px;padding:4px 8px;font:700 11px/1 inherit;cursor:pointer;",
            onClick: async () => {
              await cloud().inviteFriend({ toUsername: f.username, mode: "5v5", map: "ascent", port: 27015 });
              state.friendStatus = tx(`Invited ${f.username}!`, `${f.username} davet edildi!`);
              render();
            },
          }, tx("Invite", "Davet"))
        ));
      }
    }
    social.append(frList);

    wrap.append(rail, stage, social);
    return wrap;
  }

  function mountPill() {
    if (!pill) return;
    if (pill.parentNode && pill.parentNode.classList && pill.parentNode.classList.contains("es-bar") && pill.isConnected) return;
    const bar = document.querySelector(".hall-topnav .es-bar") || document.querySelector(".es-bar");
    if (bar) {
      pill.classList.remove("is-floating");
      if (pill.parentNode !== bar) bar.append(pill);
    } else {
      pill.classList.add("is-floating");
      if (pill.parentNode !== document.body) document.body.appendChild(pill);
    }
  }

  function render() {
    if (!root) {
      root = el("div", { class: "blup-cli" });
      document.body.appendChild(root);
    }
    if (!pill) {
      pill = el("button", {
        class: "blup-open-client-pill",
        onClick: () => { state.open = true; refreshCloudAndReleases(); render(); },
      }, "◉ BlupBlup Client");
    }
    mountPill();
    root.classList.toggle("is-open", state.open);
    pill.style.display = state.open ? "none" : "inline-flex";
    root.replaceChildren();
    if (!state.open) return;
    if (!state.signedIn && !state.guest) root.append(buildAuthView());
    else root.append(buildMainHub());
  }
  window.__blupMountClientPill = mountPill;

  updApi()?.onState?.((u) => {
    state.update = u;
    if (state.open) render();
  });

  window.__aimDesktop?.blupIdm?.onDeepJoin?.(async (code) => {
    if (!code) return;
    state.open = true;
    state.hubTab = "lobbies";
    state.lobbyCodeInp = code;
    state.hubStatus = tx(`Joining lobby ${code}...`, `${code} lobisine bağlanılıyor...`);
    render();
    const res = await window.__aimDesktop?.blupIdm?.joinLobby?.({ code, playerName: state.user?.username || "Player", storage: collectStorage() });
    if (res?.ok) { state.open = false; render(); }
    else { state.hubStatus = res?.error || tx("Could not join lobby.", "Lobiye katılınamadı."); render(); }
  });

  // Auto-open BlupBlup Client when lobby loads and snap pill into .es-bar as soon as topnav mounts
  const boot = () => {
    if (!document.body) { setTimeout(boot, 50); return; }
    render();
    refreshCloudAndReleases();
    const obs = new MutationObserver(() => mountPill());
    obs.observe(document.body, { childList: true, subtree: true });
  };
  boot();
})();
