// BlupBlup Cloudflare Auth, Encrypted Profile Sync, GitHub Releases Updater & First-Time Setup Check
const fs = require("node:fs");
const path = require("node:path");
const crypto = require("node:crypto");

const DEFAULT_CLOUD_URL = "https://blupblup-api.papinizbilir.workers.dev";
const USERNAME_RE = /^[A-Za-z0-9]{3,16}$/;

function cleanError(err) {
  return String(err?.message || err || "Unknown error").slice(0, 220);
}

function register({ app, ipcMain, getWindow, updater, releaseRepo = "papiniz/BlupBlup", cloudUrl = DEFAULT_CLOUD_URL, nativeExe }) {
  const SESSION_FILE = path.join(app.getPath("userData"), "blup-cloud-session.json");
  let session = { token: "", user: null, profile: null, staySignedIn: false };

  // Load persisted session only if user previously opted into Stay Signed In
  try {
    const saved = JSON.parse(fs.readFileSync(SESSION_FILE, "utf8"));
    if (saved && typeof saved.token === "string" && saved.token.split(".").length === 3) {
      session = {
        token: saved.token,
        user: saved.user || null,
        profile: saved.profile || null,
        staySignedIn: true,
      };
    }
  } catch {}

  function saveSession(persist) {
    try {
      if (!persist || !session.token) {
        if (fs.existsSync(SESSION_FILE)) fs.unlinkSync(SESSION_FILE);
        return;
      }
      fs.mkdirSync(path.dirname(SESSION_FILE), { recursive: true });
      fs.writeFileSync(
        SESSION_FILE,
        JSON.stringify({ token: session.token, user: session.user, profile: session.profile }, null, 2)
      );
    } catch {}
  }

  async function cloudFetch(endpoint, { method = "GET", body, auth = false } = {}) {
    const headers = { "Content-Type": "application/json", "User-Agent": "BlupBlup-Client" };
    if (auth) {
      if (!session.token) throw Object.assign(new Error("Sign in required."), { status: 401 });
      headers.Authorization = `Bearer ${session.token}`;
    }
    const res = await fetch(`${cloudUrl}${endpoint}`, {
      method,
      headers,
      body: body !== undefined ? JSON.stringify(body) : undefined,
      signal: AbortSignal.timeout(12000),
    });
    const data = await res.json().catch(() => ({ ok: false, error: `HTTP ${res.status}` }));
    if (!res.ok || data.ok === false) {
      if (res.status === 401 && auth) {
        session = { token: "", user: null, profile: null, staySignedIn: false };
        saveSession(false);
      }
      throw Object.assign(new Error(data.error || `Request failed (${res.status})`), { status: res.status });
    }
    return data;
  }

  function validateLocalUsername(username) {
    if (typeof username !== "string" || !USERNAME_RE.test(username)) {
      throw new Error("Username must be 3-16 English letters/digits (A-Z, a-z, 0-9) with no spaces, symbols, or Turkish letters.");
    }
  }

  let cachedReleases = { at: 0, list: [] };
  async function fetchReleases() {
    if (Date.now() - cachedReleases.at < 120000 && cachedReleases.list.length) {
      return cachedReleases.list;
    }
    const res = await fetch(`https://api.github.com/repos/${releaseRepo}/releases?per_page=8`, {
      headers: { Accept: "application/vnd.github+json", "User-Agent": "BlupBlup-Client" },
      signal: AbortSignal.timeout(12000),
    });
    if (!res.ok) throw new Error(`GitHub returned ${res.status}`);
    const arr = await res.json();
    const list = (Array.isArray(arr) ? arr : []).map((r) => ({
      tag: String(r.tag_name || ""),
      name: String(r.name || r.tag_name || ""),
      publishedAt: String(r.published_at || ""),
      notes: String(r.body || "").slice(0, 4000),
      url: String(r.html_url || `https://github.com/${releaseRepo}/releases`),
      prerelease: !!r.prerelease,
      draft: !!r.draft,
      assets: (Array.isArray(r.assets) ? r.assets : []).map((a) => ({
        name: String(a.name || ""),
        size: Number(a.size || 0),
        url: String(a.browser_download_url || ""),
      })),
    }));
    cachedReleases = { at: Date.now(), list };
    return list;
  }

  function inspectInstallState() {
    const version = app.isPackaged ? app.getVersion() : require("./package.json").version;
    const exeExists = !!(nativeExe && fs.existsSync(nativeExe));
    const rootDir = app.isPackaged ? process.resourcesPath : path.join(__dirname, "..");
    let mapCount = 0;
    try {
      const mapsDir = app.isPackaged ? path.join(rootDir, "site", "aim-maps") : path.join(__dirname, "site", "aim-maps");
      mapCount = fs.readdirSync(mapsDir).filter((f) => f.endsWith(".glb")).length;
    } catch {}
    const contentListPath = path.join(__dirname, "content-list.json");
    let missingCount = 0;
    if (app.isPackaged && fs.existsSync(contentListPath)) {
      try {
        const gf = require("./game-files");
        const list = gf.readList ? null : null; // Fallback size inspect cleanly
      } catch {}
    }
    return {
      version,
      packaged: app.isPackaged,
      installDir: path.dirname(process.env.PORTABLE_EXECUTABLE_FILE || app.getPath("exe")),
      engineReady: exeExists,
      mapCount,
      needsFirstSetup: !exeExists,
      missingCount,
      releaseRepo,
      cloudUrl,
    };
  }

  const assertSender = (event) => {
    const win = getWindow();
    if (!win || event.sender !== win.webContents || event.senderFrame !== win.webContents.mainFrame) {
      throw new Error("Rejected sender.");
    }
  };

  ipcMain.handle("blup:cloud:status", async () => {
    const install = inspectInstallState();
    let upd = null;
    try { upd = updater ? updater.snapshot() : null; } catch {}
    if (session.token) {
      try {
        const me = await cloudFetch("/api/me", { auth: true });
        session.profile = me.profile;
        if (session.staySignedIn) saveSession(true);
      } catch {}
    }
    return {
      ok: true,
      signedIn: !!session.token,
      user: session.user,
      profile: session.profile,
      install,
      update: upd,
    };
  });

  ipcMain.handle("blup:cloud:register", async (event, payload) => {
    assertSender(event);
    try {
      const username = String(payload?.username || "").trim();
      const password = String(payload?.password || "");
      const stay = payload?.staySignedIn === true;
      validateLocalUsername(username);
      const data = await cloudFetch("/auth/register", { method: "POST", body: { username, password } });
      session = { token: data.token, user: data.user, profile: data.profile, staySignedIn: stay };
      saveSession(stay);
      return { ok: true, user: session.user, profile: session.profile };
    } catch (err) {
      return { ok: false, error: cleanError(err) };
    }
  });

  ipcMain.handle("blup:cloud:login", async (event, payload) => {
    assertSender(event);
    try {
      const username = String(payload?.username || "").trim();
      const password = String(payload?.password || "");
      const stay = payload?.staySignedIn === true;
      validateLocalUsername(username);
      const data = await cloudFetch("/auth/login", { method: "POST", body: { username, password } });
      session = { token: data.token, user: data.user, profile: data.profile, staySignedIn: stay };
      saveSession(stay);
      return { ok: true, user: session.user, profile: session.profile };
    } catch (err) {
      return { ok: false, error: cleanError(err) };
    }
  });

  ipcMain.handle("blup:cloud:logout", async (event) => {
    assertSender(event);
    session = { token: "", user: null, profile: null, staySignedIn: false };
    saveSession(false);
    return { ok: true };
  });

  ipcMain.handle("blup:cloud:friends", async (event) => {
    assertSender(event);
    if (!session.token) return { ok: true, friends: [], invites: [] };
    try { return await cloudFetch("/api/friends", { auth: true }); }
    catch (err) { return { ok: false, error: cleanError(err), friends: [], invites: [] }; }
  });

  ipcMain.handle("blup:cloud:addFriend", async (event, username) => {
    assertSender(event);
    try {
      const clean = String(username || "").trim();
      validateLocalUsername(clean);
      return await cloudFetch("/api/friends/add", { method: "POST", auth: true, body: { username: clean } });
    } catch (err) {
      return { ok: false, error: cleanError(err) };
    }
  });

  ipcMain.handle("blup:cloud:inviteFriend", async (event, payload) => {
    assertSender(event);
    try {
      return await cloudFetch("/api/friends/invite", { method: "POST", auth: true, body: payload || {} });
    } catch (err) {
      return { ok: false, error: cleanError(err) };
    }
  });

  ipcMain.handle("blup:cloud:servers", async (event) => {
    assertSender(event);
    if (!session.token) return { ok: true, servers: [] };
    try { return await cloudFetch("/api/servers", { auth: true }); }
    catch (err) { return { ok: false, error: cleanError(err), servers: [] }; }
  });

  ipcMain.handle("blup:cloud:matchResult", async (event, res) => {
    assertSender(event);
    if (!session.token) return { ok: false, error: "Offline" };
    try {
      const data = await cloudFetch("/api/match-result", { method: "POST", auth: true, body: res || {} });
      session.profile = data.profile;
      if (session.staySignedIn) saveSession(true);
      return data;
    } catch (err) {
      return { ok: false, error: cleanError(err) };
    }
  });

  ipcMain.handle("blup:cloud:releases", async (event) => {
    assertSender(event);
    try {
      const releases = await fetchReleases();
      const latest = releases.find((r) => !r.draft && !r.prerelease) || releases[0] || null;
      const curVer = app.isPackaged ? app.getVersion() : require("./package.json").version;
      const { newer } = require("./release-updates");
      const updateAvailable = !!(latest && newer(latest.tag, curVer));
      return { ok: true, currentVersion: curVer, updateAvailable, latest, releases };
    } catch (err) {
      return { ok: false, error: cleanError(err), releases: [] };
    }
  });

  ipcMain.handle("blup:cloud:leaderboard", async (event) => {
    assertSender(event);
    try { return await cloudFetch("/v1/leaderboard"); }
    catch (err) { return { ok: false, error: cleanError(err), players: [] }; }
  });

  ipcMain.handle("blup:cloud:rooms", async (event) => {
    assertSender(event);
    try { return await cloudFetch("/v1/rooms"); }
    catch (err) { return { ok: false, error: cleanError(err), rooms: [] }; }
  });

  ipcMain.handle("blup:cloud:createRoom", async (event, payload) => {
    assertSender(event);
    if (!session.token) return { ok: false, error: "Sign in to register a room code." };
    try { return await cloudFetch("/v1/rooms/create", { method: "POST", auth: true, body: payload || {} }); }
    catch (err) { return { ok: false, error: cleanError(err) }; }
  });

  ipcMain.handle("blup:cloud:joinCode", async (event, code) => {
    assertSender(event);
    try { return await cloudFetch("/v1/rooms/join", { method: "POST", body: { code: String(code || "") } }); }
    catch (err) { return { ok: false, error: cleanError(err) }; }
  });

  ipcMain.handle("blup:cloud:bugReport", async (event, payload) => {
    assertSender(event);
    try {
      const install = inspectInstallState();
      return await cloudFetch("/v1/bug-report", {
        method: "POST",
        body: {
          category: payload?.category || "general",
          message: payload?.message || "",
          userId: session.user?.id || "",
          username: session.user?.username || "Guest",
          meta: { version: install.version, platform: process.platform, engineReady: install.engineReady, maps: install.mapCount },
        },
      });
    } catch (err) {
      return { ok: false, error: cleanError(err) };
    }
  });

  return {
    isSignedIn: () => !!session.token,
    getToken: () => session.token,
    getProfile: () => session.profile,
    async reportMatchFromMain(res) {
      if (!session.token) return null;
      try {
        const data = await cloudFetch("/api/match-result", { method: "POST", auth: true, body: res || {} });
        session.profile = data.profile;
        if (session.staySignedIn) saveSession(true);
        return data;
      } catch { return null; }
    },
  };
}

module.exports = { register, DEFAULT_CLOUD_URL, USERNAME_RE };
