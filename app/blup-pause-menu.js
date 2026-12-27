// BlupBlup ESC Pause Menu: CS Bot Match configurator + move Restart off [T] (so [T] = Spray / Spray Wheel).
(() => {
  if (window.__blupPauseMenu) return;
  window.__blupPauseMenu = true;

  const isTr = () => {
    try { return (window.__aimLang?.code || localStorage.getItem("aim-ui-lang")) === "tr"; }
    catch { return false; }
  };
  const tx = (en, tr) => (isTr() ? tr : en);

  const BM_STORAGE_KEY = "blup-bot-match-v1";
  const DEFAULT_BM = {
    enabled: false,
    mode: 0, // 0: CS Spike, 1: Team DM, 2: FFA DM, 3: 5v5 Competitive Spike
    botCount: 5,
    rankIndex: 5,
    targetSite: 0,
    weaponMode: 0,
    moveSpeedScale: 1.0,
    spikeFuseSeconds: 45,
    botsPlantSpike: true,
    teleportOnRoundStart: true,
  };

  function loadBmConfig() {
    try {
      const raw = JSON.parse(localStorage.getItem(BM_STORAGE_KEY) || "null");
      if (raw && typeof raw === "object") return { ...DEFAULT_BM, ...raw };
    } catch {}
    return { ...DEFAULT_BM };
  }

  function saveBmConfig(cfg) {
    try { localStorage.setItem(BM_STORAGE_KEY, JSON.stringify(cfg)); } catch {}
  }

  // Move Restart off KeyT so [T] exclusively triggers Spray / Spray Wheel (restart stays in ESC pause menu).
  function migrateKeybinds() {
    try {
      const raw = JSON.parse(localStorage.getItem("al-keybinds-v1") || "null");
      if (!raw || typeof raw !== "object") return;
      let changed = false;
      if (Array.isArray(raw.restart) && raw.restart.includes("KeyT")) {
        raw.restart = raw.restart.filter((k) => k !== "KeyT");
        changed = true;
      }
      if (!localStorage.getItem("blup-spray-t-v1")) {
        const ws = Array.isArray(raw.wallSpray) ? raw.wallSpray.filter((k) => typeof k === "string") : [];
        if (ws.length === 0 || (ws.length === 1 && ws[0] === "KeyG")) {
          raw.wallSpray = ["KeyT", null];
          changed = true;
        }
        localStorage.setItem("blup-spray-t-v1", "1");
      }
      if (changed) localStorage.setItem("al-keybinds-v1", JSON.stringify(raw));
    } catch {}
  }
  migrateKeybinds();

  // Prevent web runtime fallback from restarting on KeyT when typing is not focused.
  window.addEventListener("keydown", (event) => {
    if (event.code !== "KeyT") return;
    const t = event.target;
    if (t && (t.tagName === "INPUT" || t.tagName === "TEXTAREA" || t.tagName === "SELECT" || t.isContentEditable)) return;
    if (document.pointerLockElement || document.querySelector(".al-pause, .al-pause-lite")) {
      event.stopImmediatePropagation();
      event.preventDefault();
    }
  }, true);

  const STYLE = document.createElement("style");
  STYLE.textContent = `
    .blup-bot-dialog { border:none; padding:0; border-radius:12px; background:#0d1421; color:#e2e8f0;
      width:min(540px, 94vw); max-width:94vw; box-shadow:0 28px 80px rgba(0,0,0,0.75);
      border:1px solid rgba(56,189,248,0.28); font-family:var(--es-body,"Segoe UI",sans-serif); overflow:hidden; }
    .blup-bot-dialog::backdrop { background:rgba(4,7,14,0.76); backdrop-filter:blur(6px); }
    .blup-bot-head { display:flex; align-items:center; justify-content:space-between; padding:16px 20px;
      background:#090e18; border-bottom:1px solid rgba(148,163,184,0.16); }
    .blup-bot-head h3 { margin:0; font-size:15px; font-weight:800; letter-spacing:.05em; text-transform:uppercase; color:#f8fafc; }
    .blup-bot-head span { font-size:11px; font-weight:700; padding:3px 8px; border-radius:999px;
      background:rgba(56,189,248,0.15); color:#7dd3fc; border:1px solid rgba(56,189,248,0.3); }
    .blup-bot-body { padding:18px 20px; display:grid; gap:12px; max-height:72vh; overflow:auto; }
    .blup-bot-row { display:flex; align-items:center; justify-content:space-between; gap:14px; }
    .blup-bot-row label { font-size:13px; font-weight:600; color:#cbd5e1; }
    .blup-bot-sel, .blup-bot-num { min-width:210px; background:#090e18; color:#f8fafc; border:1px solid rgba(148,163,184,0.25);
      border-radius:7px; padding:8px 10px; font:inherit; font-size:13px; }
    .blup-bot-range-wrap { display:flex; align-items:center; gap:10px; min-width:210px; }
    .blup-bot-range-wrap input { flex:1; accent-color:#38bdf8; }
    .blup-bot-range-wrap b { min-width:44px; text-align:right; font-size:12.5px; color:#7dd3fc; }
    .blup-bot-chk { display:flex; align-items:center; justify-content:space-between; padding:9px 12px;
      background:rgba(15,23,42,0.55); border:1px solid rgba(148,163,184,0.14); border-radius:8px; cursor:pointer; }
    .blup-bot-chk span { font-size:13px; font-weight:600; color:#e2e8f0; }
    .blup-bot-chk input { width:17px; height:17px; accent-color:#ff4655; }
    .blup-bot-foot { display:flex; gap:10px; padding:14px 20px; background:#090e18;
      border-top:1px solid rgba(148,163,184,0.16); justify-content:flex-end; flex-wrap:wrap; }
    .blup-bot-btn { border:none; border-radius:8px; padding:10px 16px; font:700 13px/1 inherit; cursor:pointer; transition:.14s; }
    .blup-bot-btn.primary { background:#ff4655; color:#ffffff; }
    .blup-bot-btn.primary:hover { background:#ff5a67; }
    .blup-bot-btn.sec { background:rgba(148,163,184,0.14); color:#e2e8f0; border:1px solid rgba(148,163,184,0.22); }
    .blup-bot-btn.sec:hover { background:rgba(148,163,184,0.24); }
    .blup-bot-btn.danger { background:rgba(244,63,94,0.14); color:#fda4af; border:1px solid rgba(244,63,94,0.3); margin-right:auto; }
    .blup-bot-btn.danger:hover { background:rgba(244,63,94,0.26); color:#fff; }
  `;
  document.head.appendChild(STYLE);

  const MODES_TR = [
    [0, "CS Spike Modu (Botlar Spike Kurar)"],
    [3, "5v5 Rekabetçi (4 Dost + Sen vs 5 Bot)"],
    [1, "Takım Ölüm Maçı (Team DM)"],
    [2, "Herkes Tek (FFA Ölüm Maçı)"],
  ];
  const MODES_EN = [
    [0, "CS Spike Mode (Bots Plant Spike)"],
    [3, "5v5 Competitive (4 Allies + You vs 5)"],
    [1, "Team Deathmatch (TDM)"],
    [2, "Free-For-All Deathmatch (FFA)"],
  ];
  const RANKS_TR = ["Pasif", "Demir", "Bronz", "Gümüş", "Altın", "Platin", "Elmas", "Yücelik", "Ölümsüzlük", "Radyant"];
  const RANKS_EN = ["Off", "Iron", "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Ascendant", "Immortal", "Radiant"];

  let dialog = null;

  function openBotMenu(menuEl) {
    if (dialog) return;
    const cfg = loadBmConfig();
    dialog = document.createElement("dialog");
    dialog.className = "blup-bot-dialog";
    dialog.setAttribute("aria-label", tx("CS Bot Match Mode", "CS Bot Modu"));

    const modes = isTr() ? MODES_TR : MODES_EN;
    const ranks = isTr() ? RANKS_TR : RANKS_EN;

    dialog.innerHTML = `
      <div class="blup-bot-head">
        <h3>${tx("CS Bot Match Menu", "CS Bot Maç Menüsü")}</h3>
        <span id="bm-pill">${cfg.enabled ? tx("ACTIVE", "AKTİF") : tx("OFF", "KAPALI")}</span>
      </div>
      <div class="blup-bot-body">
        <div class="blup-bot-row">
          <label>${tx("Game Mode", "Oyun Modu")}</label>
          <select class="blup-bot-sel" id="bm-mode">
            ${modes.map(([v, l]) => `<option value="${v}" ${cfg.mode === v ? "selected" : ""}>${l}</option>`).join("")}
          </select>
        </div>
        <div class="blup-bot-row">
          <label>${tx("Bot Count", "Bot Sayısı")}</label>
          <div class="blup-bot-range-wrap">
            <input type="range" id="bm-count" min="1" max="10" value="${cfg.botCount}">
            <b id="bm-count-val">${cfg.botCount}</b>
          </div>
        </div>
        <div class="blup-bot-row">
          <label>${tx("Bot Difficulty / Rank", "Bot Seviyesi / Rank")}</label>
          <select class="blup-bot-sel" id="bm-rank">
            ${ranks.map((r, i) => `<option value="${i}" ${cfg.rankIndex === i ? "selected" : ""}>${r}</option>`).join("")}
          </select>
        </div>
        <div class="blup-bot-row">
          <label>${tx("Target Bomb Site", "Hedef Spike Bölgesi")}</label>
          <select class="blup-bot-sel" id="bm-site">
            <option value="0" ${cfg.targetSite === 0 ? "selected" : ""}>${tx("Random (A / B)", "Rastgele (A / B)")}</option>
            <option value="1" ${cfg.targetSite === 1 ? "selected" : ""}>Site A</option>
            <option value="2" ${cfg.targetSite === 2 ? "selected" : ""}>Site B</option>
          </select>
        </div>
        <div class="blup-bot-row">
          <label>${tx("Bot Weapon Loadout", "Bot Silah Seçimi")}</label>
          <select class="blup-bot-sel" id="bm-wep">
            <option value="0" ${cfg.weaponMode === 0 ? "selected" : ""}>${tx("Mixed Rifles", "Karışık Silahlar")}</option>
            <option value="1" ${cfg.weaponMode === 1 ? "selected" : ""}>Vandal</option>
            <option value="2" ${cfg.weaponMode === 2 ? "selected" : ""}>Phantom</option>
            <option value="3" ${cfg.weaponMode === 3 ? "selected" : ""}>Operator</option>
            <option value="4" ${cfg.weaponMode === 4 ? "selected" : ""}>Sheriff</option>
          </select>
        </div>
        <div class="blup-bot-row">
          <label>${tx("Bot Move Speed", "Bot Hareket Hızı")}</label>
          <div class="blup-bot-range-wrap">
            <input type="range" id="bm-spd" min="0.35" max="2.0" step="0.05" value="${cfg.moveSpeedScale}">
            <b id="bm-spd-val">${Number(cfg.moveSpeedScale).toFixed(2)}x</b>
          </div>
        </div>
        <div class="blup-bot-row">
          <label>${tx("Spike Fuse Timer", "Spike Patlama Süresi")}</label>
          <div class="blup-bot-range-wrap">
            <input type="range" id="bm-fuse" min="15" max="90" step="5" value="${cfg.spikeFuseSeconds}">
            <b id="bm-fuse-val">${cfg.spikeFuseSeconds}s</b>
          </div>
        </div>
        <label class="blup-bot-chk">
          <span>${tx("Bots Plant Spike Automatically", "Botlar Spike Kursun (Saldırı)")}</span>
          <input type="checkbox" id="bm-plant" ${cfg.botsPlantSpike ? "checked" : ""}>
        </label>
        <label class="blup-bot-chk">
          <span>${tx("Teleport Players on Round Start", "Tur Başında Spawn'a Işınla")}</span>
          <input type="checkbox" id="bm-tp" ${cfg.teleportOnRoundStart ? "checked" : ""}>
        </label>
      </div>
      <div class="blup-bot-foot">
        <button type="button" class="blup-bot-btn danger" id="bm-disable">${tx("Disable Bot Mode", "Bot Modunu Kapat")}</button>
        <button type="button" class="blup-bot-btn sec" id="bm-close">${tx("Back", "Geri")}</button>
        <button type="button" class="blup-bot-btn primary" id="bm-apply">${tx("Apply & Start Match", "Uygula ve Maçı Başlat")}</button>
      </div>
    `;

    const close = () => {
      if (!dialog) return;
      dialog.close();
      dialog.remove();
      dialog = null;
    };

    const q = (sel) => dialog.querySelector(sel);
    q("#bm-count").oninput = (e) => { q("#bm-count-val").textContent = e.target.value; };
    q("#bm-spd").oninput = (e) => { q("#bm-spd-val").textContent = Number(e.target.value).toFixed(2) + "x"; };
    q("#bm-fuse").oninput = (e) => { q("#bm-fuse-val").textContent = e.target.value + "s"; };
    q("#bm-close").onclick = close;
    dialog.addEventListener("cancel", (e) => { e.preventDefault(); close(); });

    const collect = (enabled) => ({
      enabled,
      mode: Number(q("#bm-mode").value),
      botCount: Number(q("#bm-count").value),
      rankIndex: Number(q("#bm-rank").value),
      targetSite: Number(q("#bm-site").value),
      weaponMode: Number(q("#bm-wep").value),
      moveSpeedScale: Number(q("#bm-spd").value),
      spikeFuseSeconds: Number(q("#bm-fuse").value),
      botsPlantSpike: !!q("#bm-plant").checked,
      teleportOnRoundStart: !!q("#bm-tp").checked,
      restart: enabled,
    });

    q("#bm-apply").onclick = () => {
      const next = collect(true);
      saveBmConfig(next);
      window.__aimDesktop?.native?.botMatch?.(next);
      close();
      // Resume straight into the round after starting bot match
      menuEl?.querySelector(".al-pause-act.is-primary")?.click();
    };
    q("#bm-disable").onclick = () => {
      const next = collect(false);
      saveBmConfig(next);
      window.__aimDesktop?.native?.botMatch?.(next);
      close();
    };

    document.body.appendChild(dialog);
    dialog.showModal();
  }

  function syncPauseMenus() {
    for (const menu of document.querySelectorAll(".al-pause-acts, .al-pause-lite-acts")) {
      // Remove stale [T] shortcut badge from the Restart button so [T] means Spray
      for (const act of menu.querySelectorAll(".al-pause-act")) {
        const kbd = act.querySelector("kbd");
        if (kbd && kbd.textContent.trim().toUpperCase() === "T") {
          kbd.remove();
        }
      }
      if (menu.querySelector(".es-cs-bot-mode")) continue;
      const anchor = menu.querySelector(".es-change-skin") || menu.querySelector(".al-pause-act.is-primary");
      if (!anchor) continue;
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "al-pause-act es-cs-bot-mode";
      btn.textContent = tx("CS BOT MODE", "CS BOT MODU");
      btn.addEventListener("click", () => openBotMenu(menu));
      anchor.insertAdjacentElement("afterend", btn);
    }
  }

  const obs = new MutationObserver(() => syncPauseMenus());
  const attach = () => {
    if (!document.body) { setTimeout(attach, 50); return; }
    obs.observe(document.body, { childList: true, subtree: true });
    syncPauseMenus();
  };
  attach();
})();
