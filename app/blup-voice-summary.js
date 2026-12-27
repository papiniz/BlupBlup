// BlupBlup Push-to-Talk Voice HUD (V), Match End Summary Overlay & Turkish Localization Polish
(() => {
  if (window.__blupVoiceSummary) return;
  window.__blupVoiceSummary = true;

  const isTr = () => {
    try { return (window.__aimLang?.code || localStorage.getItem("aim-ui-lang")) === "tr"; }
    catch { return false; }
  };
  const tx = (en, tr) => (isTr() ? tr : en);

  const STYLE = document.createElement("style");
  STYLE.textContent = `
    .blup-ptt-hud { position:fixed; left:24px; bottom:110px; z-index:2147482500; display:none; align-items:center; gap:9px;
      padding:8px 14px; border-radius:999px; background:rgba(7,22,38,0.88); border:1px solid rgba(56,189,248,0.45);
      color:#e0f2fe; font:600 12.5px/1 "Inter","Segoe UI",sans-serif; box-shadow:0 10px 28px rgba(0,0,0,0.45); pointer-events:none; }
    .blup-ptt-hud.is-live { display:inline-flex; }
    .blup-ptt-dot { width:8px; height:8px; border-radius:50%; background:#38bdf8; box-shadow:0 0 10px #38bdf8; animation:blupPulse .9s ease-in-out infinite; }
    @keyframes blupPulse { 0%,100% { opacity:1; transform:scale(1); } 50% { opacity:.45; transform:scale(1.25); } }

    .blup-summary-pop { position:fixed; top:26px; left:50%; transform:translateX(-50%); z-index:2147482600;
      width:min(460px, 92vw); padding:18px 22px; border-radius:14px; background:rgba(8,16,28,0.95);
      border:1px solid rgba(56,189,248,0.34); color:#f1f5f9; box-shadow:0 24px 64px rgba(0,0,0,0.65);
      font-family:"Inter","Segoe UI",sans-serif; animation:blupPop .24s ease-out; }
    @keyframes blupPop { from { opacity:0; transform:translate(-50%, -12px); } to { opacity:1; transform:translate(-50%, 0); } }
    .blup-summary-pop h4 { margin:0 0 6px; font-family:"Space Grotesk","Inter",sans-serif; font-size:19px; font-weight:700; display:flex; justify-content:space-between; align-items:center; }
    .blup-summary-stats { display:grid; grid-template-columns:repeat(3, 1fr); gap:10px; margin-top:12px; }
    .blup-summary-stat { padding:9px 10px; border-radius:9px; background:rgba(15,27,44,0.85); border:1px solid rgba(148,163,184,0.14); text-align:center; }
    .blup-summary-stat small { display:block; font-size:10.5px; color:#94a3b8; text-transform:uppercase; letter-spacing:.06em; }
    .blup-summary-stat b { display:block; margin-top:3px; font-size:16px; color:#f8fafc; font-variant-numeric:tabular-nums; }
  `;
  document.head.appendChild(STYLE);

  // Push-to-Talk [V] in match
  let pttHud = null;
  let micStream = null;
  let pttActive = false;
  let micAllowed = true;

  function ensurePttHud() {
    if (pttHud) return pttHud;
    pttHud = document.createElement("div");
    pttHud.className = "blup-ptt-hud";
    pttHud.innerHTML = `<span class="blup-ptt-dot"></span><span></span>`;
    document.body.appendChild(pttHud);
    return pttHud;
  }

  async function setPtt(on) {
    if (localStorage.getItem("blup-voice-ptt-v1") === "off") on = false;
    if (on === pttActive) return;
    pttActive = on;
    const hud = ensurePttHud();
    if (!on) {
      hud.classList.remove("is-live");
      return;
    }
    hud.querySelector("span:last-child").textContent = tx("Voice Active · Hold [V]", "Sesli Sohbet Aktif · [V]");
    hud.classList.add("is-live");
    if (!micStream && micAllowed && navigator.mediaDevices?.getUserMedia) {
      try {
        micStream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true } });
        micStream.getAudioTracks().forEach((t) => { t.enabled = pttActive; });
      } catch {
        micAllowed = false;
        hud.querySelector("span:last-child").textContent = tx("Mic Unavailable · [V]", "Mikrofon Bulunamadı · [V]");
      }
    } else if (micStream) {
      micStream.getAudioTracks().forEach((t) => { t.enabled = true; });
    }
  }

  window.addEventListener("keydown", (e) => {
    if (e.code !== "KeyV" || e.repeat) return;
    const t = e.target;
    if (t && (t.tagName === "INPUT" || t.tagName === "TEXTAREA" || t.isContentEditable)) return;
    if (!document.pointerLockElement) return;
    setPtt(true);
  }, true);

  window.addEventListener("keyup", (e) => {
    if (e.code === "KeyV") {
      if (micStream) micStream.getAudioTracks().forEach((t) => { t.enabled = false; });
      setPtt(false);
    }
  }, true);
  window.addEventListener("blur", () => setPtt(false));

  // Match End Summary card
  function showMatchSummary(msg) {
    if (!msg) return;
    document.querySelector(".blup-summary-pop")?.remove();
    const won = !!msg.won;
    const kills = Number(msg.kills) || 0;
    const deaths = Number(msg.deaths) || 0;
    const hs = Number(msg.headshots) || 0;
    const delta = Number(msg.delta) || 0;
    const hsPct = kills > 0 ? Math.round((hs / kills) * 100) : 0;

    const card = document.createElement("div");
    card.className = "blup-summary-pop";
    card.innerHTML = `
      <h4>
        <span style="color:${won ? "#34d399" : "#fb7185"}">${won ? tx("VICTORY", "ZAFER") : tx("MATCH ENDED", "MAÇ SONA ERDİ")}</span>
        <span style="font-size:13px;color:#7dd3fc">${String(msg.mode || "5v5").toUpperCase()} · ${String(msg.score || "0:0")}</span>
      </h4>
      <div class="blup-summary-stats">
        <div class="blup-summary-stat"><small>K / D</small><b>${kills} / ${deaths}</b></div>
        <div class="blup-summary-stat"><small>HS%</small><b>${hsPct}%</b></div>
        <div class="blup-summary-stat"><small>RR</small><b style="color:${delta >= 0 ? "#34d399" : "#fb7185"}">${delta >= 0 ? "+" : ""}${delta}</b></div>
      </div>
    `;
    card.onclick = () => card.remove();
    document.body.appendChild(card);
    setTimeout(() => card.remove(), 6500);
  }

  window.__aimDesktop?.native?.onEvent?.((msg) => {
    if (msg?.type === "blup-match-result") showMatchSummary(msg);
  });

  // Full TR UI label polish for pause & scenario loading screens
  const TR_MAP = new Map([
    ["EXIT TRAINING", "ANTRENMANDAN ÇIK"],
    ["CHANGE SKIN", "KAPLAMA DEĞİŞTİR"],
    ["AUTO-RESTART ON ROUND END", "TUR SONU YENİDEN BAŞLAT"],
    ["PAUSE TIMER", "SÜREYİ DURAKLAT"],
    ["PRE-AIM AIDS", "ÖN-NİŞAN YARDIMCISI"],
    ["CROSSHAIR SETTINGS", "NİŞANGAH AYARLARI"],
    ["RESTART", "YENİDEN BAŞLAT"],
    ["BACK", "GERİ"],
    ["RETRY", "TEKRAR DENE"],
    ["Preparation failed. Retry or go back.", "Hazırlık başarısız. Tekrar dene veya geri dön."],
    ["Loading drill", "Senaryo yükleniyor"],
  ]);

  function translateMissingLabels() {
    if (!isTr()) return;
    for (const el of document.querySelectorAll(".al-pause-act, .al-pause-lite-act, .aim-loading-actions button, .aim-loading-stage, .aim-loading-title small")) {
      const first = Array.from(el.childNodes).find((n) => n.nodeType === 3 && n.textContent.trim());
      if (!first) continue;
      const key = first.textContent.trim();
      const mapped = TR_MAP.get(key) || TR_MAP.get(key.toUpperCase());
      if (mapped && first.textContent.trim() !== mapped) first.textContent = mapped;
    }
  }

  const startObs = () => {
    if (!document.body) { setTimeout(startObs, 60); return; }
    const obs = new MutationObserver(translateMissingLabels);
    obs.observe(document.body, { childList: true, subtree: true });
    translateMissingLabels();
  };
  startObs();
})();
