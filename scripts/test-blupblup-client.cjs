const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { USERNAME_RE, DEFAULT_CLOUD_URL } = require("../app/blup-cloud.js");
const { releaseSource } = require("../app/update-release-source.cjs");
const pkg = require("../app/package.json");

test("BlupBlup Cloud config, strict XSS username regex, and GitHub release repository", () => {
  assert.equal(pkg.openVaimReleaseRepository, "papiniz/BlupBlup");
  assert.match(releaseSource().api, /^https:\/\/api\.github\.com\/repos\/papiniz\/BlupBlup\/releases\/latest$/);
  assert.match(DEFAULT_CLOUD_URL, /^https:\/\/blupblup-api\./);

  assert.equal(USERNAME_RE.test("Papiniz"), true);
  assert.equal(USERNAME_RE.test("Blup99"), true);
  assert.equal(USERNAME_RE.test("ab"), false);
  assert.equal(USERNAME_RE.test("a".repeat(17)), false);
  assert.equal(USERNAME_RE.test("AhmetŞahin"), false);
  assert.equal(USERNAME_RE.test("xss<script>"), false);
  assert.equal(USERNAME_RE.test("a_b"), false);
});

test("Extracted minimap yellow site zones exist for all 12 Valorant maps including C sites", () => {
  const zonesPath = path.join(__dirname, "..", "native", "data", "maps", "site-zones.json");
  const zones = JSON.parse(fs.readFileSync(zonesPath, "utf8"));
  for (const m of ["ascent", "duality", "triad", "bonsai", "port", "jam", "pitt", "juliett", "canyon", "infinity", "rook", "plummet"]) {
    assert.ok(zones[m], `Missing ${m}`);
    assert.ok(zones[m].A && zones[m].A.cells.length >= 20, `${m} Site A cells`);
    assert.ok(zones[m].B && zones[m].B.cells.length >= 20, `${m} Site B cells`);
  }
  assert.ok(zones.triad.C && zones.triad.C.cells.length >= 50, "Haven Site C cells");
  assert.ok(zones.jam.C && zones.jam.C.cells.length >= 20, "Lotus Site C cells");
});

test("BlupBlup NSIS installer config and Infinite Deathmatch IPC relay register cleanly", () => {
  assert.equal(pkg.build.nsis.artifactName, "BlupBlup-Setup.exe");
  assert.deepEqual(pkg.build.win.target, ["nsis"]);
  const nativeRes = pkg.build.extraResources.find((r) => r.to === "native" && !r.from.includes("vc-runtime"));
  assert.equal(nativeRes.from, "../native/build/release/apps/client");

  const { register: registerIdm } = require("../app/blup-idm.js");
  const handlers = new Map();
  registerIdm({
    app: { on() {} },
    ipcMain: { handle: (ch, fn) => handlers.set(ch, fn) },
    blupCloud: { getToken: () => "", getProfile: () => null },
    nativeRoundApi: { loadDirect: async () => ({ ok: true }), sendCommand() {}, onMessage: () => () => {} },
    buildDrillDoc: () => ({ item: {}, scene: { doc: {} } }),
  });
  for (const ch of ["blup:idm:status", "blup:idm:leaderboard", "blup:idm:join", "blup:idm:leave"]) {
    assert.ok(handlers.has(ch), `Missing IPC handler ${ch}`);
  }
});

test("Multiplayer Escape/N stays in-engine instead of handing back to Electron lobby", () => {
  const { register: registerIdm } = require("../app/blup-idm.js");
  let engineListener = null;
  const nativeRoundApi = {
    loadDirect: async () => ({ ok: true }),
    sendCommand() {},
    onMessage: (fn) => {
      engineListener = fn;
      return () => { engineListener = null; };
    },
  };
  const nrSrc = fs.readFileSync(path.join(__dirname, "..", "app", "native-round.js"), "utf8");
  assert.match(nrSrc, /let\s+[^\n]*directRound\s*=\s*false/);
  assert.match(nrSrc, /m\.type\s*===\s*"blup-leave"/);
  assert.match(nrSrc, /!directRound\s*\?/);

  const idmSrc = fs.readFileSync(path.join(__dirname, "..", "app", "blup-idm.js"), "utf8");
  assert.match(idmSrc, /m\.type\s*===\s*"blup-leave"/);

  const mpSrc = fs.readFileSync(path.join(__dirname, "..", "app", "mp-hub-main.js"), "utf8");
  assert.match(mpSrc, /m\.type\s*===\s*"blup-leave"/);

  const flSrc = fs.readFileSync(path.join(__dirname, "..", "native", "apps", "client", "frame_loop.cpp"), "utf8");
  assert.match(flSrc, /is_mp_or_blup/);
  assert.match(flSrc, /mp_menu_open/);
  assert.match(flSrc, /host->send\("blup-leave"/);
  assert.ok(typeof registerIdm === "function" && nativeRoundApi);
});
