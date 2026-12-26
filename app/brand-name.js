// BlupBlup branding (openVaim fork) using newicon.png and clean header mark.
(() => {
  if (window.__aimBrandName) return;
  window.__aimBrandName = true;
  const NAME = "BlupBlup";
  const ICON_URI = "data:image/png;base64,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";

  const STYLE_ID = "blup-brand-style";
  if (!document.getElementById(STYLE_ID)) {
    const st = document.createElement("style");
    st.id = STYLE_ID;
    st.textContent = `
      .hall-topnav .hall-brand > *:not(.blup-brand-wrap) { display: none !important; }
      .blup-brand-wrap {
        display: inline-flex !important;
        align-items: center;
        gap: 10px;
        text-transform: none !important;
        letter-spacing: 0 !important;
        font-stretch: normal !important;
      }
      .blup-brand-img {
        width: 28px !important;
        height: 28px !important;
        border-radius: 6px;
        flex: none;
        display: block !important;
        object-fit: cover;
        box-shadow: 0 2px 10px rgba(56, 189, 248, 0.25);
      }
      .blup-brand-text {
        display: flex;
        flex-direction: column;
        justify-content: center;
        line-height: 1.05;
      }
      .blup-brand-name {
        font-family: "Segoe UI Variable Display", "Segoe UI", system-ui, sans-serif !important;
        font-size: 18px !important;
        font-weight: 800 !important;
        letter-spacing: 0.01em !important;
        font-stretch: normal !important;
        color: #f4f8ff !important;
      }
      .blup-brand-fork {
        font-family: "Segoe UI", system-ui, sans-serif !important;
        font-size: 10px !important;
        font-weight: 600 !important;
        letter-spacing: 0.05em !important;
        text-transform: uppercase !important;
        color: #7dd3fc !important;
        opacity: 0.85;
        margin-top: 2px;
      }
    `;
    document.head.appendChild(st);
  }

  function fix() {
    if (/open-aim|openVaim/i.test(document.title)) {
      document.title = document.title.replace(/open-aim|openVaim/gi, NAME);
    } else if (!document.title.includes(NAME)) {
      document.title = "BlupBlup · openVaim fork";
    }
    const brand = document.querySelector(".hall-topnav .hall-brand");
    if (!brand) return;
    if (!brand.querySelector(".blup-brand-wrap")) {
      const wrap = document.createElement("span");
      wrap.className = "blup-brand-wrap";
      wrap.innerHTML = `<img class="blup-brand-img" src="${ICON_URI}" alt=""><span class="blup-brand-text"><span class="blup-brand-name">BlupBlup</span><span class="blup-brand-fork">openVaim fork</span></span>`;
      brand.prepend(wrap);
    }
  }

  fix();
  const title = document.querySelector("head > title");
  if (title) new MutationObserver(fix).observe(title, { childList: true, characterData: true, subtree: true });
  setInterval(fix, 800);
})();
