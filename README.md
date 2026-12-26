<p align="center">
  <img src="app/build/blupblup-logo.svg" alt="BlupBlup logo" width="128">
</p>

<h1 align="center">BlupBlup</h1>

<p align="center">
  <strong>Tactical Aim Trainer, Custom Server Arena &amp; CS/Valorant Bot Modes</strong><br>
  An extended fork of <a href="https://github.com/unkwsr/open-aim">openVaim</a> (MIT License).
</p>

---

## Key Features (Fork Additions)

- **BlupBlup Identity &amp; Full Turkish (`Türkçe`) Localization:** Redesigned two-water-bubble branding (`app/build/blupblup-logo.svg`, `icon.png`, `icon.ico`) plus full Turkish UI translation (`app/i18n/tr.json`).
- **Home Page Multiplayer &amp; Game Modes Hub:**
  - **5v5 Spike Mode:** Play `5v5` (you + 4 allied bots or joined teammates vs 5 attackers) on all 12 tactical maps with real minimap-extracted bombsite plant zones, multi-lane pushes, Spike planting, and Defuse.
  - **Deathmatch (FFA):** Free-for-all chaos where bots and players fight everyone with instant respawns and live leaderboard.
  - **vs Bots (1vN Custom):** Configure 1–10 bots, Rank difficulty (`Off` to `Radiant`), weapons, and Spike timers.
  - **Servers &amp; Hamachi / Dedicated Hosting:** Automatic LAN / Hamachi (`25.x.x.x`) UDP discovery (`27014`), hostable passworded servers (`27015`), plus bundled **BlupBlup Master Server** (`node server/blupblup-master.mjs`) for server browser, Global 5v5 Ranks, and Friends.
  - **Global 5v5 Rank &amp; Friends System:** Persistent `BlupTag` (`Name#1234`), ELO/RR tier progression (`Iron` to `Radiant`) synced across servers, and Friends list with live status + 1-click Join.
- **Crosshair Studio &amp; Refactored In-Game Overlay:**
  - Clean minimal overlay (`Insert`), 7 pro crosshair presets, T-style toggle, dynamic spread bloom, recoil tracking, outline control, sniper scope customization, and live preview.

## Quick Start

```bat
Start BlupBlup.bat
```

To run the optional **Global Master Server** (Server Browser, Global 5v5 Ranks &amp; Friends sync across Hamachi/VPS):

```bash
node server/blupblup-master.mjs --port 27080
```

## Upstream Attribution

BlupBlup is a community fork built on top of **openVaim / open-aim** (`unkwsr/open-aim`), preserving its native D3D11 physics/ballistics engine, Workshop drills, and MIT license ([LICENSE](LICENSE)).
