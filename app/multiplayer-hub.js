// BlupBlup Home Page Multiplayer Hub (5v5, Deathmatch FFA, vs Bots, Hamachi/Dedicated Servers, Global Rank & Friends)
(() => {
  if (window.__blupMpHub) return;
  window.__blupMpHub = true;

  const isTr = () => {
    try { return (window.__aimLang?.code || localStorage.getItem("aim-ui-lang")) === "tr"; }
    catch { return false; }
  };
  const tx = (en, tr) => (isTr() ? tr : en);

  const MAPS = [
    ["ascent", "Ascent"], ["duality", "Bind"], ["triad", "Haven"], ["bonsai", "Split"],
    ["port", "Icebox"], ["jam", "Lotus"], ["pitt", "Pearl"], ["juliett", "Sunset"],
    ["canyon", "Fracture"], ["infinity", "Abyss"], ["rook", "Corrode"], ["plummet", "Summit"], ["range", "Arena"],
  ];
  const RANKS = ["Off", "Iron", "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Ascendant", "Immortal", "Radiant"];
  const RANKS_TR = ["Pasif", "Demir", "Bronz", "Gümüş", "Altın", "Platin", "Elmas", "Yücelik", "Ölümsüzlük", "Radyant"];
  const TIER_COLS = ["#64748b", "#71717a", "#b47448", "#cbd5e1", "#eab308", "#38bdf8", "#818cf8", "#34d399", "#fb7185", "#fde047"];

  const STYLE = document.createElement("style");
  STYLE.textContent = `
    .blup-hub-back { position:fixed; inset:0; z-index:2147482000; background:rgba(6,10,18,0.82); backdrop-filter:blur(10px);
      display:none; align-items:center; justify-content:center; padding:24px; color:#e6eef8; font-family:"Inter",var(--es-body,"Segoe UI",sans-serif); }
    .blup-hub-back.is-open { display:flex; }
    .blup-hub { width:min(1080px, 96vw); height:min(700px, 90vh); background:#0c121e; border:1px solid rgba(56,189,248,0.24);
      border-radius:12px; display:grid; grid-template-rows:62px 1fr; overflow:hidden; box-shadow:0 28px 80px rgba(0,0,0,0.65); }
    .blup-hub-top { display:flex; align-items:center; gap:14px; padding:0 20px; background:#090e18; border-bottom:1px solid rgba(148,163,184,0.14); }
    .blup-hub-logo { display:flex; align-items:center; gap:10px; font-weight:800; font-size:16px; letter-spacing:.03em; color:#f1f7ff; margin-right:12px; }
    .blup-hub-tabs { display:flex; gap:6px; }
    .blup-hub-tab { background:transparent; border:1px solid transparent; color:#94a3b8; font:600 13px/1 inherit; padding:9px 14px; border-radius:7px; cursor:pointer; transition:.15s; }
    .blup-hub-tab:hover { color:#f1f7ff; background:rgba(148,163,184,0.08); }
    .blup-hub-tab.on { color:#e0f7ff; background:rgba(56,189,248,0.14); border-color:rgba(56,189,248,0.35); }
    .blup-hub-right { margin-left:auto; display:flex; align-items:center; gap:10px; }
    .blup-pill { font-size:12px; font-weight:700; padding:5px 10px; border-radius:999px; background:rgba(56,189,248,0.12); border:1px solid rgba(56,189,248,0.28); color:#7dd3fc; }
    .blup-close { background:rgba(148,163,184,0.1); border:1px solid rgba(148,163,184,0.2); color:#cbd5e1; padding:7px 13px; border-radius:7px; font-weight:600; cursor:pointer; }
    .blup-close:hover { background:rgba(244,63,94,0.2); border-color:rgba(244,63,94,0.45); color:#fff; }
    .blup-hub-body { padding:20px; overflow:auto; }
    .blup-grid-2 { display:grid; grid-template-columns:1.25fr 1fr; gap:16px; }
    .blup-grid-3 { display:grid; grid-template-columns:repeat(3, minmax(0, 1fr)); gap:14px; margin-bottom:16px; }
    .blup-card { background:#111928; border:1px solid rgba(148,163,184,0.15); border-radius:10px; padding:16px; }
    .blup-card h4 { margin:0 0 12px; font-size:13px; font-weight:700; text-transform:uppercase; letter-spacing:.06em; color:#7dd3fc; }
    .blup-mode-card { background:#111928; border:1px solid rgba(148,163,184,0.18); border-radius:10px; padding:16px; cursor:pointer; transition:.15s; text-align:left; color:inherit; font:inherit; }
    .blup-mode-card:hover { border-color:rgba(56,189,248,0.45); }
    .blup-mode-card.on { background:linear-gradient(180deg, rgba(56,189,248,0.16), rgba(17,25,40,0.9)); border-color:#38bdf8; }
    .blup-mode-card b { display:block; font-size:16px; margin-bottom:5px; color:#f8fafc; }
    .blup-mode-card p { margin:0; font-size:12.5px; color:#94a3b8; line-height:1.45; }
    .blup-row { display:flex; align-items:center; justify-content:space-between; gap:12px; margin-bottom:11px; }
    .blup-row label { font-size:13px; color:#cbd5e1; font-weight:600; min-width:130px; }
    .blup-inp, .blup-sel { flex:1; background:#090e18; border:1px solid rgba(148,163,184,0.22); color:#f1f5f9; border-radius:7px; padding:8px 10px; font:inherit; font-size:13px; }
    .blup-btn { background:#0284c7; color:#fff; border:none; border-radius:8px; padding:10px 16px; font:700 13px/1 inherit; cursor:pointer; transition:.15s; }
    .blup-btn:hover { background:#0ea5e9; }
    .blup-btn.sec { background:rgba(148,163,184,0.14); color:#e2e8f0; border:1px solid rgba(148,163,184,0.24); }
    .blup-btn.sec:hover { background:rgba(148,163,184,0.24); }
    .blup-btn.wide { width:100%; padding:13px 16px; font-size:14px; letter-spacing:.03em; }
    .blup-srv-list, .blup-list { display:grid; gap:8px; max-height:360px; overflow:auto; }
    .blup-srv-item { display:flex; align-items:center; justify-content:space-between; gap:10px; padding:10px 12px; background:#0b111c; border:1px solid rgba(148,163,184,0.14); border-radius:8px; }
    .blup-srv-item b { font-size:13.5px; color:#f8fafc; }
    .blup-srv-item small { display:block; font-size:11.5px; color:#94a3b8; margin-top:2px; }
    .blup-note { font-size:12px; color:#94a3b8; line-height:1.5; margin:6px 0 0; }
    .blup-status-msg { margin-top:10px; font-size:12.5px; color:#7dd3fc; min-height:18px; }
    @media (max-width: 820px) { .blup-grid-2, .blup-grid-3 { grid-template-columns:1fr; } }
  `;
  document.head.appendChild(STYLE);

  const api = () => window.__aimDesktop?.blupMp;
  const idmApi = () => window.__aimDesktop?.blupIdm;
  let root = null;
  let tab = "modes";
  let state = {
    modeKind: "5v5",
    map: "ascent",
    rankIndex: 5,
    botCount: 5,
    weaponMode: 0,
    targetSite: 0,
    serverName: "BlupBlup Arena",
    hostMode: "5v5",
    hostPort: 27015,
    hostPass: "",
    joinIp: "",
    joinPort: 27015,
    joinPass: "",
    joinCode: "",
    hostAntiCheat: true,
    pttOn: localStorage.getItem("blup-voice-ptt-v1") !== "off",
    cloudRooms: [],
    profile: null,
    localIps: [],
    masterRunning: false,
    masterUrl: "",
    servers: [],
    friends: [],
    invites: [],
    idm: { status: "idle", players: 0, maxPlayers: 10, bots: 0, spawnProtectSeconds: 3, scores: [] },
    statusMsg: "",
  };

  function gatherStorage() {
    const out = {};
    try {
      for (let i = 0; i < localStorage.length; i++) {
        const k = localStorage.key(i);
        const v = localStorage.getItem(k);
        if (k && typeof v === "string" && v.length < 18000) out[k] = v;
      }
    } catch {}
    return out;
  }

  async function refreshAll() {
    const mp = api();
    if (!mp) return;
    try {
      const p = await mp.profile();
      if (p?.profile) state.profile = p.profile;
      state.localIps = p?.localIps || [];
      state.masterRunning = !!p?.masterRunning;
      state.masterUrl = p?.masterUrl || "";
    } catch {}
    try {
      const s = await mp.servers();
      state.servers = s?.servers || [];
    } catch {}
    try {
      const f = await mp.friends();
      state.friends = f?.friends || [];
      state.invites = f?.invites || [];
    } catch {}
    try {
      const idmRes = await idmApi()?.status?.();
      if (idmRes) state.idm = idmRes;
    } catch {}
    try {
      const rmRes = await window.__aimDesktop?.blupCloud?.rooms?.();
      if (rmRes?.ok) state.cloudRooms = rmRes.rooms || [];
    } catch {}
    if (root?.classList.contains("is-open")) renderBody();
  }

  async function launch(patchExtra) {
    const mp = api();
    if (!mp) { state.statusMsg = tx("Desktop engine bridge unavailable.", "Masaüstü motor bağlantısı yok."); renderBody(); return; }
    state.statusMsg = tx("Launching match...", "Maç başlatılıyor...");
    renderBody();
    const res = await mp.launch({ ...patchExtra, storage: gatherStorage() });
    if (res?.ok) {
      root.classList.remove("is-open");
    } else {
      state.statusMsg = res?.error || res?.msg || tx("Failed to launch.", "Başlatılamadı.");
      renderBody();
    }
  }

  function rankName(tier) {
    const list = isTr() ? RANKS_TR : RANKS;
    return list[Math.max(0, Math.min(9, Number(tier) || 0))];
  }

  function renderBody() {
    if (!root) return;
    const p = state.profile;
    const pill = root.querySelector(".blup-pill");
    if (pill && p) {
      pill.textContent = `${p.tag} · ${rankName(p.tier)} (${p.rr} RR)`;
      pill.style.borderColor = TIER_COLS[p.tier] || "#38bdf8";
    }
    const tabsEl = root.querySelectorAll(".blup-hub-tab");
    tabsEl.forEach((b) => b.classList.toggle("on", b.dataset.tab === tab));

    const body = root.querySelector(".blup-hub-body");
    const rankOpts = RANKS.map((r, i) => `<option value="${i}" ${state.rankIndex === i ? "selected" : ""}>${isTr() ? RANKS_TR[i] : r}</option>`).join("");
    const mapOpts = MAPS.map(([id, nm]) => `<option value="${id}" ${state.map === id ? "selected" : ""}>${nm}</option>`).join("");

    if (tab === "modes") {
      const idm = state.idm || {};
      const idmOn = idm.status === "active" || (idm.players || 0) > 0;
      const topRows = (idm.scores || []).slice(0, 6).map((r, i) => `
        <div class="blup-srv-item" style="padding:6px 10px">
          <b>#${i + 1} ${r.username}</b>
          <span style="font-size:12px;color:#7dd3fc">${r.score} PTS · ${r.kills}K/${r.deaths}D (${r.headshots} HS)</span>
        </div>`).join("") || `<p class="blup-note">${tx("No recorded Infinite DM scores yet. Join to set the first high score!", "Henüz kayıtlı Infinite DM skoru yok. İlk skoru sen yaz!")}</p>`;

      body.innerHTML = `
        <div class="blup-card" style="margin-bottom:14px;border-color:${idmOn ? "rgba(52,211,153,0.45)" : "rgba(56,189,248,0.38)"};background:linear-gradient(135deg, rgba(14,32,48,0.92), rgba(14,20,34,0.96))">
          <div style="display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap">
            <div>
              <h4 style="margin:0 0 4px;color:#38bdf8">${tx("INFINITE DEATHMATCH · CLOUDFLARE GLOBAL SERVER", "INFINITE DEATHMATCH · CLOUDFLARE GLOBAL SUNUCU")}</h4>
              <div style="font-size:13px;color:#cbd5e1">
                ${tx("Max 10 Real Players · 0 Bots · 3s Spawn Shield · 5-Min Auto-Sleep · Persistent D1 Scores", "Maks. 10 Gerçek Oyuncu · 0 Bot · 3 Sn Doğma Koruması · 5 Dk Boşta Uyku · Kalıcı Skorlar")}
              </div>
            </div>
            <div style="display:flex;align-items:center;gap:10px">
              <span class="blup-pill" style="background:${idmOn ? "rgba(52,211,153,0.16)" : "rgba(148,163,184,0.14)"};border-color:${idmOn ? "#34d399" : "#64748b"};color:${idmOn ? "#6ee7b7" : "#cbd5e1"}">
                ${idmOn ? tx(`ACTIVE · ${idm.players || 0}/10`, `AKTİF · ${idm.players || 0}/10`) : tx("IDLE (AUTO-WAKE)", "BOŞTA (OTOMATİK UYANIR)")}
              </span>
              <button type="button" class="blup-btn" id="idm-join-btn">${idmOn ? tx("JOIN INFINITE DM", "INFINITE DM'YE GİR") : tx("WAKE & JOIN (0/10)", "UYANDIR VE GİR (0/10)")}</button>
            </div>
          </div>
          <div style="margin-top:10px;display:grid;gap:5px">${topRows}</div>
        </div>
        <div class="blup-grid-3">
          <button type="button" class="blup-mode-card ${state.modeKind === "5v5" ? "on" : ""}" data-m="5v5">
            <b>5v5 ${tx("Competitive (Spike)", "Rekabetçi (Spike)")}</b>
            <p>${tx("4 AI allies + You vs 5 attackers across all 12 maps. Impacts Global 5v5 Rank.", "Tüm 12 haritada 4 dost bot + Sen vs 5 saldırgan bot. Küresel 5v5 rütbesini etkiler.")}</p>
          </button>
          <button type="button" class="blup-mode-card ${state.modeKind === "ffa" ? "on" : ""}" data-m="ffa">
            <b>${tx("Deathmatch (FFA)", "Ölüm Maçı (Herkes Tek)")}</b>
            <p>${tx("Everyone for themselves! Bots fight each other and you with instant respawn.", "Herkes tek! Botlar hem birbirleriyle hem seninle savaşır, anında doğma.")}</p>
          </button>
          <button type="button" class="blup-mode-card ${state.modeKind === "vsbots" ? "on" : ""}" data-m="vsbots">
            <b>${tx("vs Bots (1vN Spike)", "Botlara Karşı (1vN Spike)")}</b>
            <p>${tx("Pick 1–10 enemy bots and rank. Practice clutching, retakes & Spike defuse.", "1–10 arası bot sayısı ve rank seç. Clutch, retake ve Spike çözme çalış.")}</p>
          </button>
        </div>
        <div class="blup-grid-2">
          <div class="blup-card">
            <h4>${tx("Match Configuration", "Maç Ayarları")}</h4>
            <div class="blup-row"><label>${tx("Map", "Harita")}</label><select class="blup-sel" id="bm-map">${mapOpts}</select></div>
            <div class="blup-row"><label>${tx("Bot Rank", "Bot Seviyesi")}</label><select class="blup-sel" id="bm-rank">${rankOpts}</select></div>
            ${state.modeKind !== "5v5" ? `<div class="blup-row"><label>${tx("Bot Count", "Bot Sayısı")} (${state.botCount})</label><input id="bm-cnt" type="range" min="1" max="10" value="${state.botCount}" style="flex:1"></div>` : ""}
            <div class="blup-row"><label>${tx("Weapons", "Silahlar")}</label>
              <select class="blup-sel" id="bm-wep">
                <option value="0" ${state.weaponMode === 0 ? "selected" : ""}>${tx("Mixed Rifles", "Karışık Silahlar")}</option>
                <option value="1" ${state.weaponMode === 1 ? "selected" : ""}>Vandal</option>
                <option value="2" ${state.weaponMode === 2 ? "selected" : ""}>Phantom</option>
                <option value="3" ${state.weaponMode === 3 ? "selected" : ""}>Operator</option>
                <option value="4" ${state.weaponMode === 4 ? "selected" : ""}>Sheriff</option>
              </select>
            </div>
            <button type="button" class="blup-btn wide" id="bm-play">${tx("LAUNCH MATCH", "MAÇI BAŞLAT")}</button>
            <div class="blup-status-msg">${state.statusMsg}</div>
          </div>
          <div class="blup-card">
            <h4>${tx("Player Summary & Hamachi IPs", "Oyuncu Özeti & Hamachi IP")}</h4>
            ${p ? `<p style="margin:0 0 8px"><b>${p.tag}</b> · <span style="color:${TIER_COLS[p.tier]}">${rankName(p.tier)} (${p.elo} ELO · ${p.rr} RR)</span></p>
                   <p class="blup-note">${tx("Wins", "Galibiyet")}: ${p.wins} · ${tx("Losses", "Mağlubiyet")}: ${p.losses} · K/D: ${p.deaths ? (p.kills / p.deaths).toFixed(2) : p.kills}</p>` : ""}
            <hr style="border-color:rgba(148,163,184,0.14);margin:12px 0">
            <p class="blup-note"><b>${tx("Detected Network Adapters:", "Algılanan Ağ Bağdaştırıcıları:")}</b></p>
            ${state.localIps.length ? state.localIps.map((x) => `<div style="font-size:12.5px;margin-top:4px;color:${x.hamachi ? "#34d399" : "#cbd5e1"}">${x.hamachi ? "[Hamachi] " : "[LAN] "}${x.ip} (${x.name})</div>`).join("") : `<p class="blup-note">${tx("Scanning...", "Taranıyor...")}</p>`}
          </div>
        </div>
      `;
      body.querySelector("#idm-join-btn").onclick = async () => {
        const iApi = idmApi();
        if (!iApi) { state.statusMsg = tx("Infinite DM relay unavailable.", "Infinite DM bağlantısı hazır değil."); renderBody(); return; }
        state.statusMsg = tx("Waking Cloudflare server & joining Infinite Deathmatch...", "Cloudflare sunucusuna uyanma sinyali gönderiliyor...");
        renderBody();
        const res = await iApi.join({ storage: gatherStorage() });
        if (res?.ok) {
          root.classList.remove("is-open");
        } else {
          state.statusMsg = res?.error || tx("Could not join Infinite DM.", "Infinite DM sunucusuna girilemedi.");
          renderBody();
        }
      };
      body.querySelectorAll(".blup-mode-card").forEach((el) => el.onclick = () => { state.modeKind = el.dataset.m; renderBody(); });
      body.querySelector("#bm-map").onchange = (e) => { state.map = e.target.value; };
      body.querySelector("#bm-rank").onchange = (e) => { state.rankIndex = Number(e.target.value); };
      const cntEl = body.querySelector("#bm-cnt");
      if (cntEl) cntEl.oninput = (e) => { state.botCount = Number(e.target.value); renderBody(); };
      body.querySelector("#bm-wep").onchange = (e) => { state.weaponMode = Number(e.target.value); };
      body.querySelector("#bm-play").onclick = () => launch({
        kind: state.modeKind, map: state.map, rankIndex: state.rankIndex,
        botCount: state.modeKind === "5v5" ? 5 : state.botCount, weaponMode: state.weaponMode,
      });
    } else if (tab === "servers") {
      const allSrv = [
        ...(state.servers || []),
        ...(state.cloudRooms || []).map((r) => ({
          name: r.name, ip: r.ip, port: r.port, mode: r.mode, map: r.map,
          players: r.players, maxPlayers: r.max_players, hasPassword: !!r.has_password,
          code: r.code, antiCheat: !!r.anti_cheat, cloud: true,
        })),
      ];
      const srvRows = allSrv.length
        ? allSrv.map((s) => `
          <div class="blup-srv-item">
            <div>
              <b>${s.name} ${s.hasPassword ? "🔒" : ""} ${s.code ? `<span style="color:#38bdf8">[${s.code}]</span>` : ""}</b>
              <small>${s.ip}:${s.port} · ${s.mode} · ${s.map} · ${s.players}/${s.maxPlayers} · ${s.antiCheat ? tx("Anti-Cheat", "Anti-Cheat") : "HvH"} ${s.hamachi ? "· Hamachi" : s.lan ? "· LAN" : "· Global"}</small>
            </div>
            <button type="button" class="blup-btn" data-join="${s.ip}|${s.port}|${s.antiCheat ? 1 : 0}|${s.code || ""}">${tx("JOIN", "KATIL")}</button>
          </div>`).join("")
        : `<p class="blup-note">${tx("No servers found yet. Host one on the right or join by Room Code / IP.", "Henüz sunucu bulunamadı. Sağdan kur veya Oda Kodu / IP ile katıl.")}</p>`;

      body.innerHTML = `
        <div class="blup-grid-2">
          <div class="blup-card">
            <h4>${tx("Room Code & Server Browser", "Oda Kodu & Sunucu Listesi")}</h4>
            <div class="blup-row" style="margin-bottom:10px">
              <input class="blup-inp" id="j-code" placeholder="BLUP-XXXX" value="${state.joinCode}" style="text-transform:uppercase">
              <button type="button" class="blup-btn" id="j-code-go">${tx("JOIN CODE", "KODLA GİR")}</button>
              <button type="button" class="blup-btn sec" id="srv-refresh">${tx("Refresh", "Yenile")}</button>
            </div>
            <div class="blup-row" style="margin-bottom:10px">
              <button type="button" class="blup-btn sec" id="srv-master">${state.masterRunning ? tx("Stop Local Master (:27080)", "Local Master Durdur") : tx("Start Local Master (:27080)", "Local Master Başlat (:27080)")}</button>
              <button type="button" class="blup-btn sec" id="ptt-tgl">${state.pttOn ? tx("Voice [V]: ON", "Ses [V]: AÇIK") : tx("Voice [V]: OFF", "Ses [V]: KAPALI")}</button>
            </div>
            <div class="blup-srv-list">${srvRows}</div>
            <hr style="border-color:rgba(148,163,184,0.14);margin:14px 0">
            <h4>${tx("Direct IP / Hamachi Connect", "Doğrudan IP / Hamachi Bağlan")}</h4>
            <div class="blup-row">
              <input class="blup-inp" id="j-ip" placeholder="25.x.x.x / 127.0.0.1" value="${state.joinIp}">
              <input class="blup-inp" id="j-port" style="max-width:85px" value="${state.joinPort}">
              <input class="blup-inp" id="j-pass" style="max-width:110px" type="password" placeholder="${tx("Pass", "Şifre")}" value="${state.joinPass}">
              <button type="button" class="blup-btn" id="j-go">${tx("JOIN", "BAĞLAN")}</button>
            </div>
          </div>
          <div class="blup-card">
            <h4>${tx("Host Custom / Dedicated Server", "Özel / Dedicated Sunucu Kur")}</h4>
            <div class="blup-row"><label>${tx("Server Name", "Sunucu Adı")}</label><input class="blup-inp" id="h-name" value="${state.serverName}"></div>
            <div class="blup-row"><label>${tx("Mode", "Mod")}</label>
              <select class="blup-sel" id="h-mode">
                <option value="5v5" ${state.hostMode === "5v5" ? "selected" : ""}>5v5 Spike</option>
                <option value="ffa" ${state.hostMode === "ffa" ? "selected" : ""}>Deathmatch (FFA)</option>
                <option value="1v1" ${state.hostMode === "1v1" ? "selected" : ""}>1v1 / PvP</option>
              </select>
            </div>
            <div class="blup-row"><label>${tx("Room Rule", "Oda Kuralı")}</label>
              <select class="blup-sel" id="h-ac">
                <option value="1" ${state.hostAntiCheat ? "selected" : ""}>${tx("Anti-Cheat (DLL Locked)", "Anti-Cheat (DLL Kapalı)")}</option>
                <option value="0" ${!state.hostAntiCheat ? "selected" : ""}>${tx("HvH Arena (SDK DLL Open)", "HvH Arena (SDK DLL Serbest)")}</option>
              </select>
            </div>
            <div class="blup-row"><label>${tx("Map", "Harita")}</label><select class="blup-sel" id="h-map">${mapOpts}</select></div>
            <div class="blup-row"><label>${tx("UDP Port", "UDP Port")}</label><input class="blup-inp" id="h-port" value="${state.hostPort}"></div>
            <div class="blup-row"><label>${tx("Password (opt.)", "Şifre (isteğe bağlı)")}</label><input class="blup-inp" id="h-pass" type="password" value="${state.hostPass}"></div>
            <div class="blup-row"><label>${tx("Master URL (opt.)", "Master URL (isteğe bağlı)")}</label><input class="blup-inp" id="h-murl" placeholder="http://ip:27080" value="${state.masterUrl}"></div>
            <button type="button" class="blup-btn wide" id="h-launch">${tx("HOST & GENERATE ROOM CODE", "SUNUCUYU KUR & ODA KODU ÜRET")}</button>
            <p class="blup-note">${tx("Headless Dedicated CLI:", "Headless Dedicated CLI:")} <code>node server/blupblup-dedicated.cjs --name "${state.serverName}" --anticheat ${state.hostAntiCheat ? 1 : 0}</code></p>
            <div class="blup-status-msg">${state.statusMsg}</div>
          </div>
        </div>
      `;
      body.querySelector("#srv-refresh").onclick = () => refreshAll();
      body.querySelector("#srv-master").onclick = async () => { await api()?.toggleMaster(!state.masterRunning); refreshAll(); };
      body.querySelector("#ptt-tgl").onclick = () => {
        state.pttOn = !state.pttOn;
        localStorage.setItem("blup-voice-ptt-v1", state.pttOn ? "on" : "off");
        renderBody();
      };
      body.querySelector("#j-code-go").onclick = async () => {
        state.joinCode = body.querySelector("#j-code").value.trim().toUpperCase();
        const res = await idmApi()?.joinLobby?.({ code: state.joinCode, playerName: state.profile?.name || "Player", storage: gatherStorage() });
        if (res?.ok) {
          root.classList.remove("is-open");
          return;
        }
        state.statusMsg = res?.error || tx("Room code not found.", "Oda kodu bulunamadı.");
        renderBody();
      };
      body.querySelectorAll("[data-join]").forEach((btn) => {
        btn.onclick = async () => {
          const [ip, port, ac, code] = btn.dataset.join.split("|");
          if (ip === "relay" && code) {
            const res = await idmApi()?.joinLobby?.({ code, playerName: state.profile?.name || "Player", storage: gatherStorage() });
            if (res?.ok) { root.classList.remove("is-open"); return; }
            state.statusMsg = res?.error || tx("Could not join lobby.", "Lobiye girilemedi.");
            renderBody();
            return;
          }
          launch({ kind: "mp_join", map: state.map, ip, port: Number(port), password: state.joinPass, antiCheat: ac === "1" });
        };
      });
      body.querySelector("#j-go").onclick = () => {
        state.joinIp = body.querySelector("#j-ip").value.trim() || "127.0.0.1";
        state.joinPort = Number(body.querySelector("#j-port").value) || 27015;
        state.joinPass = body.querySelector("#j-pass").value;
        launch({ kind: "mp_join", map: state.map, ip: state.joinIp, port: state.joinPort, password: state.joinPass });
      };
      body.querySelector("#h-launch").onclick = async () => {
        state.serverName = body.querySelector("#h-name").value.trim() || "BlupBlup Server";
        state.hostMode = body.querySelector("#h-mode").value;
        state.hostAntiCheat = body.querySelector("#h-ac").value === "1";
        state.map = body.querySelector("#h-map").value;
        state.hostPort = Number(body.querySelector("#h-port").value) || 27015;
        state.hostPass = body.querySelector("#h-pass").value;
        const murl = body.querySelector("#h-murl").value.trim();
        await api()?.setProfile({ masterUrl: murl });
        // Default to zero-config relay lobby when no manual LAN/Master URL override is supplied
        if (!murl) {
          state.statusMsg = tx("Creating zero-config lobby...", "Portsuz lobi oluşturuluyor...");
          renderBody();
          const res = await idmApi()?.openLobby?.({
            hostName: state.profile?.name || "Player",
            name: state.serverName,
            map: state.map,
            mode: state.hostMode,
            antiCheat: state.hostAntiCheat,
            hasPassword: !!state.hostPass,
            storage: gatherStorage(),
          });
          if (res?.ok) {
            state.statusMsg = tx(`Lobby Live: ${res.room?.code || ""}`, `Lobi Açık: ${res.room?.code || ""}`);
            root.classList.remove("is-open");
            return;
          }
          state.statusMsg = res?.error || tx("Could not create lobby.", "Lobi açılamadı.");
          renderBody();
          return;
        }
        launch({
          kind: "mp_host", map: state.map, mpMode: state.hostMode,
          serverName: state.serverName, port: state.hostPort, password: state.hostPass,
          botCount: state.hostMode === "1v1" ? 0 : state.botCount, rankIndex: state.rankIndex,
          antiCheat: state.hostAntiCheat,
        });
      };
    } else if (tab === "rank") {
      const hist = (p?.history || []).map((h) => `
        <div class="blup-srv-item">
          <div><b>${h.mode.toUpperCase()} · ${h.map}</b><small>${h.score} · ${h.kills}K / ${h.deaths}D</small></div>
          <span style="font-weight:700;color:${h.won ? "#34d399" : "#fb7185"}">${h.won ? tx("WIN", "GALİBİYET") : tx("LOSS", "MAĞLUBİYET")} (${h.delta >= 0 ? "+" : ""}${h.delta} RR)</span>
        </div>`).join("") || `<p class="blup-note">${tx("No 5v5 matches played yet. Finish a 5v5 match to calibrate your Global Rank.", "Henüz 5v5 maç oynanmadı. Küresel rütbe için bir 5v5 maç tamamla.")}</p>`;
      body.innerHTML = `
        <div class="blup-grid-2">
          <div class="blup-card">
            <h4>${tx("Global 5v5 Rank Profile", "Küresel 5v5 Rütbe Profili")}</h4>
            <div class="blup-row"><label>BlupTag</label><input class="blup-inp" id="rk-name" value="${p?.name || "Player"}"><button type="button" class="blup-btn" id="rk-save">${tx("Update", "Güncelle")}</button></div>
            ${p ? `<p style="font-size:22px;font-weight:800;margin:12px 0 4px;color:${TIER_COLS[p.tier]}">${rankName(p.tier)} · ${p.rr} RR</p>
                   <p class="blup-note">ELO: ${p.elo} · ${tx("Wins", "Galibiyet")}: ${p.wins} · ${tx("Losses", "Mağlubiyet")}: ${p.losses} · Kills: ${p.kills} · Deaths: ${p.deaths}</p>` : ""}
            <p class="blup-note" style="margin-top:12px">${tx("Your Global Rank syncs across every server connected to the BlupBlup Master Server and travels in every PvP scoreboard.", "Küresel Rütben BlupBlup Master sunucusuna bağlı tüm sunucularda görünür ve skor tablosuna işlenir.")}</p>
          </div>
          <div class="blup-card">
            <h4>${tx("Recent 5v5 Matches", "Son 5v5 Maçlar")}</h4>
            <div class="blup-list">${hist}</div>
          </div>
        </div>
      `;
      body.querySelector("#rk-save").onclick = async () => {
        await api()?.setProfile({ name: body.querySelector("#rk-name").value });
        refreshAll();
      };
    } else {
      const frRows = state.friends.map((f) => `
        <div class="blup-srv-item">
          <div>
            <b>${f.tag} · <span style="color:${TIER_COLS[f.tier] || "#38bdf8"}">${rankName(f.tier)}</span></b>
            <small>${f.status}</small>
          </div>
          <div style="display:flex;gap:6px">
            ${f.serverIp ? `<button type="button" class="blup-btn" data-fjoin="${f.serverIp}|${f.serverPort}">${tx("JOIN", "KATIL")}</button>` : ""}
            <button type="button" class="blup-btn sec" data-frem="${f.tag}">${tx("Remove", "Sil")}</button>
          </div>
        </div>`).join("") || `<p class="blup-note">${tx("No friends added yet. Add a friend using their BlupTag (e.g. Player#1234).", "Henüz arkadaş eklenmedi. BlupTag ile arkadaş ekleyebilirsin (ör. Oyuncu#1234).")}</p>`;
      const invRows = state.invites.map((inv) => `
        <div class="blup-srv-item">
          <div><b>${inv.fromName}</b><small>${inv.mode} · ${inv.map} (${inv.ip}:${inv.port})</small></div>
          <button type="button" class="blup-btn" data-fjoin="${inv.ip}|${inv.port}">${tx("ACCEPT", "KABUL ET")}</button>
        </div>`).join("") || `<p class="blup-note">${tx("No pending invites.", "Bekleyen davet yok.")}</p>`;
      body.innerHTML = `
        <div class="blup-grid-2">
          <div class="blup-card">
            <h4>${tx("Friends List", "Arkadaş Listesi")}</h4>
            <div class="blup-row">
              <input class="blup-inp" id="fr-tag" placeholder="Name#1234">
              <button type="button" class="blup-btn" id="fr-add">${tx("Add Friend", "Arkadaş Ekle")}</button>
            </div>
            <div class="blup-list">${frRows}</div>
          </div>
          <div class="blup-card">
            <h4>${tx("Match Invites", "Maç Davetleri")}</h4>
            <div class="blup-list">${invRows}</div>
            <p class="blup-note" style="margin-top:12px">${tx("Your BlupTag:", "Senin BlupTag'in:")} <b>${p?.tag || "..."}</b></p>
          </div>
        </div>
      `;
      body.querySelector("#fr-add").onclick = async () => {
        const tag = body.querySelector("#fr-tag").value.trim();
        if (tag) { await api()?.addFriend(tag); refreshAll(); }
      };
      body.querySelectorAll("[data-frem]").forEach((b) => b.onclick = async () => { await api()?.removeFriend(b.dataset.frem); refreshAll(); });
      body.querySelectorAll("[data-fjoin]").forEach((b) => b.onclick = () => {
        const [ip, port] = b.dataset.fjoin.split("|");
        launch({ kind: "mp_join", map: state.map, ip, port: Number(port) });
      });
    }
  }

  function ensureModal() {
    if (root) return;
    root = document.createElement("div");
    root.className = "blup-hub-back";
    root.innerHTML = `
      <div class="blup-hub" role="dialog" aria-label="BlupBlup Multiplayer">
        <div class="blup-hub-top">
          <div class="blup-hub-logo"><svg viewBox="0 0 256 256" width="24" height="24" style="border-radius:5px"><rect width="256" height="256" rx="44" fill="#0d1824"/><path fill="#4c96cb" d="M56 38h140v28L142 128l48 34-26 30-40-26v52H56V38Zm34 32v116h34v-46l24 16 10-12-46-32 42-42H90Z"/></svg>BlupBlup // ${tx("MULTIPLAYER", "ÇOK OYUNCULU")}</div>
          <div class="blup-hub-tabs">
            <button type="button" class="blup-hub-tab" data-tab="modes">${tx("Play Modes", "Oyun Modları")}</button>
            <button type="button" class="blup-hub-tab" data-tab="servers">${tx("Servers & Host", "Sunucular & Kur")}</button>
            <button type="button" class="blup-hub-tab" data-tab="rank">${tx("Global Rank", "Küresel Rütbe")}</button>
            <button type="button" class="blup-hub-tab" data-tab="friends">${tx("Friends", "Arkadaşlar")}</button>
          </div>
          <div class="blup-hub-right">
            <span class="blup-pill">...</span>
            <button type="button" class="blup-close">${tx("Close", "Kapat")}</button>
          </div>
        </div>
        <div class="blup-hub-body"></div>
      </div>
    `;
    root.querySelector(".blup-close").onclick = () => root.classList.remove("is-open");
    root.addEventListener("click", (e) => { if (e.target === root) root.classList.remove("is-open"); });
    root.querySelectorAll(".blup-hub-tab").forEach((b) => b.onclick = () => { tab = b.dataset.tab; renderBody(); });
    document.body.appendChild(root);
  }

  function openHub(initialTab = "modes") {
    ensureModal();
    tab = initialTab;
    root.classList.add("is-open");
    refreshAll();
    renderBody();
  }

  window.addEventListener("blup-open-mp", (ev) => openHub(ev.detail?.tab || "modes"));
  window.__aimDesktop?.native?.onEvent?.((msg) => {
    if (msg?.type === "blup-match-result") {
      api()?.reportMatch(msg)?.then(() => refreshAll());
    }
  });
})();
