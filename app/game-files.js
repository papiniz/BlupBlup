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
const { releaseSource } = require("./update-release-source.cjs");
const RELEASE_PREFIX = releaseSource().assets;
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
    const ranges = patch.groupRanges(entries).sort((a, b) => {
      const aMap = a.files.some(f => /\/maps\/.*\.pack$/i.test(f.path));
      const bMap = b.files.some(f => /\/maps\/.*\.pack$/i.test(f.path));
      return aMap === bMap ? 0 : (aMap ? -1 : 1);
    });
    await patch.downloadRanges(ranges, {
      fetchImpl, signal, tries: RETRIES, stallMs: STALL_MS,
      urlFor: (range) => `${range.repo ? releaseSource(range.repo).assets : RELEASE_PREFIX}${range.tag}/openVaim-pack-${range.part}.bin`,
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

const { renderSetupHtml } = require("./setup-ui");

function page({ version }) {
  return renderSetupHtml({ version, mode: "repair" });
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
  const stampFile = path.join(storeRoot, `.blup-verified-${app?.getVersion?.() || "0"}.json`);
  const fastVerified = (() => {
    if (!app?.isPackaged) return false;
    try {
      const s = JSON.parse(fs.readFileSync(stampFile, "utf8"));
      if (s?.count !== list.length) return false;
      for (const spot of [
        "native/assets-local/content/maps/ascent.pack",
        "native/assets-local/content/maps/bonsai.pack",
        "native/assets-local/content/maps/plummet.pack",
        "base/aim-maps/infinity.terrain.bin",
      ]) {
        const entry = list.find((r) => r[0] === spot);
        if (entry) {
          const st = fs.statSync(path.join(storeRoot, ...spot.split("/")));
          if (!st.isFile() || st.size !== entry[1]) return false;
        }
      }
      return true;
    } catch { return false; }
  })();
  if (fastVerified) {
    if (isTempPortable) linkCachedRoots(storeRoot, resources);
    return Promise.resolve({ close() {}, roots: isTempPortable ? { "site/aim-maps": path.join(storeRoot, "site", "aim-maps"), "site/aim-viewmodel": path.join(storeRoot, "site", "aim-viewmodel") } : null });
  }
  for (const root of CONTENT_ROOTS) removeParts(path.join(storeRoot, ...root.split("/")));
  let missing = missingFiles(storeRoot, list);
  if (!missing.length) {
    if (app?.isPackaged) { try { fs.writeFileSync(stampFile, JSON.stringify({ count: list.length })); } catch {} }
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
          setTimeout(() => { if (!win.isDestroyed()) win.close(); }, 540);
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
    win.webContents.once("did-finish-load", () => {
      send({ status: "checking", dir: storeRoot });
      if (!controller) run();
    });
    try {
      const uiFile = require("node:path").join(app.getPath("temp"), "blup-game-files-ui.html");
      require("node:fs").writeFileSync(uiFile, renderSetupHtml({ version, mode: "repair", defaultDir: storeRoot }), "utf8");
      win.loadFile(uiFile);
    } catch {
      win.loadURL("data:text/html;charset=utf-8," + encodeURIComponent(renderSetupHtml({ version, mode: "repair", defaultDir: storeRoot })));
    }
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
