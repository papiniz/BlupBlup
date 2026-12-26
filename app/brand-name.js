// BlupBlup branding (openVaim fork) and window title with 2-water-bubble vector mark.
(() => {
  if (window.__aimBrandName) return;
  window.__aimBrandName = true;
  const NAME = "BlupBlup";

  const STYLE_ID = "blup-brand-style";
  if (!document.getElementById(STYLE_ID)) {
    const st = document.createElement("style");
    st.id = STYLE_ID;
    st.textContent = `
      .blup-brand-wrap {
        display: inline-flex !important;
        align-items: center;
        gap: 9px;
        text-transform: none !important;
        letter-spacing: 0 !important;
      }
      .blup-brand-wrap svg {
        width: 26px;
        height: 26px;
        flex: none;
        filter: drop-shadow(0 0 8px rgba(56, 189, 248, 0.35));
      }
      .blup-brand-name {
        font-family: var(--es-head, "Bahnschrift", "Segoe UI", sans-serif);
        font-size: 17px;
        font-weight: 800;
        letter-spacing: 0.04em;
        color: #f2f8ff;
        line-height: 1;
      }
      .blup-brand-fork {
        font-size: 10px;
        font-weight: 600;
        letter-spacing: 0.06em;
        text-transform: uppercase;
        color: #7dd3fc;
        background: rgba(56, 189, 248, 0.12);
        border: 1px solid rgba(56, 189, 248, 0.28);
        border-radius: 999px;
        padding: 2px 7px;
        line-height: 1.2;
      }
      .hall-brand > .blup-brand-wrap ~ img.hall-brand-logo,
      .hall-brand > .hall-brand-logo { display: none !important; }
    `;
    document.head.appendChild(st);
  }

  const BUBBLES_SVG = `<svg viewBox="0 0 40 40" aria-hidden="true" fill="none">
    <defs>
      <radialGradient id="blup_g1" cx="35%" cy="32%" r="68%">
        <stop offset="0" stop-color="#e0f7ff" stop-opacity="0.95"/>
        <stop offset="0.45" stop-color="#38bdf8" stop-opacity="0.55"/>
        <stop offset="1" stop-color="#0284c7" stop-opacity="0.95"/>
      </radialGradient>
      <radialGradient id="blup_g2" cx="35%" cy="30%" r="68%">
        <stop offset="0" stop-color="#f0fbff" stop-opacity="0.95"/>
        <stop offset="0.45" stop-color="#7dd3fc" stop-opacity="0.6"/>
        <stop offset="1" stop-color="#0369a1" stop-opacity="0.95"/>
      </radialGradient>
    </defs>
    <circle cx="15" cy="24" r="10.5" fill="url(#blup_g1)" stroke="#bae6fd" stroke-width="1.6"/>
    <ellipse cx="11.5" cy="19.5" rx="3" ry="1.8" transform="rotate(-30 11.5 19.5)" fill="#fff" fill-opacity="0.85"/>
    <circle cx="28" cy="13" r="6.8" fill="url(#blup_g2)" stroke="#e0f2fe" stroke-width="1.4"/>
    <ellipse cx="25.6" cy="10.3" rx="1.9" ry="1.1" transform="rotate(-28 25.6 10.3)" fill="#fff" fill-opacity="0.85"/>
  </svg>`;

  function fix() {
    if (/open-aim|openVaim/i.test(document.title)) {
      document.title = document.title.replace(/open-aim|openVaim/gi, NAME);
    } else if (!document.title.includes(NAME)) {
      document.title = "BlupBlup · openVaim fork";
    }
    const brand = document.querySelector(".hall-topnav .hall-brand");
    if (!brand || brand.querySelector(".blup-brand-wrap")) return;

    const wrap = document.createElement("span");
    wrap.className = "blup-brand-wrap";
    wrap.innerHTML = `${BUBBLES_SVG}<span class="blup-brand-name">BlupBlup</span><span class="blup-brand-fork">openVaim fork</span>`;
    brand.prepend(wrap);
  }

  fix();
  const title = document.querySelector("head > title");
  if (title) new MutationObserver(fix).observe(title, { childList: true, characterData: true, subtree: true });
  setInterval(fix, 1000);
})();
