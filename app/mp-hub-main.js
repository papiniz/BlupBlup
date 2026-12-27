// BlupBlup Main-Process Multiplayer Hub, LAN/Hamachi UDP Browser, Global 5v5 Rank & Friends
const dgram = require("node:dgram");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { startMasterServer, rankFromElo } = require("./blupblup-master.cjs");

const LAN_PORT = 27014;
const MAPS = {
  ascent:   { name: "Ascent",   spawn: { x: -31,   y: 4.0,  z: -44.7 }, yaw: 1.57 },
  duality:  { name: "Bind",     spawn: { x: 17.9,  y: 1.0,  z: -63.6 }, yaw: 0.0 },
  triad:    { name: "Haven",    spawn: { x: -45.5, y: 3.0,  z: -30.4 }, yaw: 1.57 },
  bonsai:   { name: "Split",    spawn: { x: -29.7, y: 3.0,  z: -70.2 }, yaw: 0.0 },
  port:     { name: "Icebox",   spawn: { x: -8.6,  y: 1.0,  z: 50.6  }, yaw: 4.66 },
  jam:      { name: "Lotus",    spawn: { x: -37.0, y: 1.0,  z: -52.3 }, yaw: 3.49 },
  pitt:     { name: "Pearl",    spawn: { x: 24.2,  y: 10.0, z: -15.0 }, yaw: 0.0 },
  juliett:  { name: "Sunset",   spawn: { x: 28.4,  y: 0.5,  z: 14.2  }, yaw: 0.0 },
  canyon:   { name: "Fracture", spawn: { x: 8.9,   y: 5.4,  z: -42.2 }, yaw: 0.0 },
  infinity: { name: "Abyss",    spawn: { x: 36.5,  y: 8.0,  z: -22.4 }, yaw: 0.0 },
  rook:     { name: "Corrode",  spawn: { x: 19.1,  y: 4.0,  z: -29.4 }, yaw: 1.57 },
  plummet:  { name: "Summit",   spawn: { x: 76.4,  y: 2.0,  z: -31.6 }, yaw: 0.0 },
  range:    { name: "Arena",    spawn: { x: 0.0,   y: 0.0,  z: 12.0  }, yaw: 0.0 },
};

function detectLocalIps() {
  const out = [];
  const ifaces = os.networkInterfaces();
  for (const [ifname, entries] of Object.entries(ifaces)) {
    for (const e of entries || []) {
      if (e.family !== "IPv4" || e.internal) continue;
      const isHamachi = e.address.startsWith("25.") || /hamachi/i.test(ifname);
      out.push({ ip: e.address, name: ifname, hamachi: isHamachi, broadcast: computeBroadcast(e.address, e.netmask) });
    }
  }
  out.sort((a, b) => Number(b.hamachi) - Number(a.hamachi));
  return out;
}

function computeBroadcast(ip, mask) {
  if (!ip || !mask) return "255.255.255.255";
  const a = ip.split(".").map(Number);
  const m = mask.split(".").map(Number);
  if (a.length !== 4 || m.length !== 4) return "255.255.255.255";
  return a.map((v, i) => (v | (~m[i] & 255)) >>> 0).join(".");
}

function buildDrillDoc(mapId, modeLabel) {
  const id = MAPS[mapId] ? mapId : "ascent";
  const info = MAPS[id];
  const env = {
    skyColor: "#0e1522",
    fogNear: 20,
    fogFar: 90,
    ambientIntensity: 1.55,
    keyLightIntensity: 2.2,
    fogEnabled: false,
  };
  if (id !== "range") env.map = id;
  else env.studioArenaSize = 44;
  const stamp = new Date().toISOString().slice(0, 19).replace("T", " ");
  const blocks = id === "range" ? [
    { id: "floor", shape: "plane", position: { x: 0, y: 0, z: 0 }, rotationY: 0, size: { x: 64, y: 0.4, z: 64 }, color: "#151d28", collidable: true },
    { id: "box1", shape: "box", position: { x: -8, y: 1.2, z: -8 }, rotationY: 0, size: { x: 2.8, y: 2.4, z: 2.8 }, color: "#283548", collidable: true },
    { id: "box2", shape: "box", position: { x: 8, y: 1.2, z: -8 }, rotationY: 0, size: { x: 2.8, y: 2.4, z: 2.8 }, color: "#283548", collidable: true },
  ] : [];
  return {
    item: {
      description: "",
      sort: 0,
      featured: false,
      status: 1,
      playCount: 0,
      name: `BlupBlup · ${info.name} (${modeLabel})`,
      shareCode: `blupblup-${id}`,
      sceneKey: `blupblup-${id}`,
      mapId: id === "range" ? undefined : id,
      type: "aim",
      createTime: stamp,
      updateTime: stamp,
    },
    scene: {
      authorNickname: "BlupBlup",
      authorUid: "blupblup",
      blockCount: blocks.length,
      description: "",
      doc: {
        schemaVersion: 2,
        meta: { id: `blupblup-${id}`, name: `${info.name} · ${modeLabel}`, seed: Date.now() & 0xfffffff, createdAt: Date.now() },
        environment: env,
        blocks,
        playerSpawn: { position: info.spawn, yaw: info.yaw },
        spawners: [],
        actors: [],
        rules: {
          scoring: "clicking",
          fireMode: "hold",
          playerMovable: true,
          weapon: "vandal",
          duration: 3600,
          healOnKill: false,
        },
      },
    },
  };
}

function register({ app, ipcMain, getWindow, nativeRoundApi }) {
  const USER_DIR = app.getPath("userData");
  const PROFILE_FILE = path.join(USER_DIR, "blupblup-profile.json");
  const FRIENDS_FILE = path.join(USER_DIR, "blupblup-friends.json");

  function defaultProfile() {
    const num = String(1000 + Math.floor(Math.random() * 8999));
    const r = rankFromElo(1000);
    return {
      name: "Player",
      tag: `Player#${num}`,
      masterUrl: "",
      elo: r.elo,
      tier: r.tier,
      tierName: r.tierName,
      rr: r.rr,
      wins: 0,
      losses: 0,
      kills: 0,
      deaths: 0,
      headshots: 0,
      history: [],
    };
  }

  function loadJson(file, fallback) {
    try { return { ...fallback(), ...JSON.parse(fs.readFileSync(file, "utf8")) }; }
    catch { return fallback(); }
  }
  function saveJson(file, data) {
    try { fs.writeFileSync(file, JSON.stringify(data, null, 2)); } catch {}
  }

  let profile = loadJson(PROFILE_FILE, defaultProfile);
  saveJson(PROFILE_FILE, profile);
  let localFriends = [];
  try { localFriends = JSON.parse(fs.readFileSync(FRIENDS_FILE, "utf8")); } catch {}
  if (!Array.isArray(localFriends)) localFriends = [];

  let localMasterSrv = null;
  let localMasterPort = 0;
  let hostedServer = null;
  const lanServers = new Map();
  let udpSock = null;

  function activeMasterUrl() {
    if (profile.masterUrl && /^https?:\/\//i.test(profile.masterUrl)) return profile.masterUrl.replace(/\/+$/, "");
    if (localMasterPort) return `http://127.0.0.1:${localMasterPort}`;
    return "";
  }

  async function masterFetch(p, method = "GET", body = null) {
    const base = activeMasterUrl();
    if (!base) return null;
    try {
      const opts = { method, headers: { "Content-Type": "application/json" }, signal: AbortSignal.timeout(2500) };
      if (body) opts.body = JSON.stringify(body);
      const res = await fetch(`${base}${p}`, opts);
      return await res.json();
    } catch {
      return null;
    }
  }

  function setupLanUdp() {
    try {
      udpSock = dgram.createSocket({ type: "udp4", reuseAddr: true });
      udpSock.on("message", (msg, rinfo) => {
        try {
          const d = JSON.parse(msg.toString("utf8"));
          if (d?.magic !== "BLUPBLUP_SRV_V1" || !d.port) return;
          const id = `${rinfo.address}:${d.port}`;
          lanServers.set(id, {
            id,
            name: String(d.name || "LAN Server"),
            hostTag: String(d.hostTag || ""),
            hostName: String(d.hostName || "Host"),
            ip: rinfo.address,
            port: Number(d.port),
            map: String(d.map || "ascent"),
            mode: String(d.mode || "5v5"),
            players: Number(d.players) || 1,
            maxPlayers: Number(d.maxPlayers) || 10,
            botCount: Number(d.botCount) || 0,
            rankLabel: String(d.rankLabel || "Platinum"),
            hasPassword: !!d.hasPassword,
            hamachi: rinfo.address.startsWith("25."),
            lan: true,
            updatedAt: Date.now(),
          });
        } catch {}
      });
      udpSock.on("error", () => {});
      udpSock.bind(LAN_PORT, "0.0.0.0", () => {
        try { udpSock.setBroadcast(true); } catch {}
      });
    } catch {}
  }
  setupLanUdp();

  const beaconTimer = setInterval(() => {
    const cutoff = Date.now() - 12000;
    for (const [k, s] of lanServers.entries()) {
      if (s.updatedAt < cutoff) lanServers.delete(k);
    }
    if (!hostedServer) return;
    const ips = detectLocalIps();
    const payload = Buffer.from(JSON.stringify({
      magic: "BLUPBLUP_SRV_V1",
      name: hostedServer.name,
      hostTag: profile.tag,
      hostName: profile.name,
      port: hostedServer.port,
      map: hostedServer.map,
      mode: hostedServer.mode,
      players: hostedServer.players || 1,
      maxPlayers: hostedServer.maxPlayers || 10,
      botCount: hostedServer.botCount || 0,
      rankLabel: hostedServer.rankLabel || "Platinum",
      hasPassword: !!hostedServer.hasPassword,
    }));
    if (udpSock) {
      const sentTargets = new Set(["255.255.255.255", "25.255.255.255"]);
      for (const info of ips) if (info.broadcast) sentTargets.add(info.broadcast);
      for (const tgt of sentTargets) {
        try { udpSock.send(payload, 0, payload.length, LAN_PORT, tgt); } catch {}
      }
    }
    masterFetch("/api/servers/heartbeat", "POST", {
      ...hostedServer,
      hostTag: profile.tag,
      hostName: profile.name,
      ip: ips.find((x) => x.hamachi)?.ip || ips[0]?.ip || "127.0.0.1",
      hamachi: ips.some((x) => x.hamachi),
    });
  }, 2200);
  beaconTimer.unref();

  ipcMain.handle("blup:profile:get", async () => {
    const synced = await masterFetch("/api/profile/sync", "POST", {
      tag: profile.tag,
      name: profile.name,
      status: hostedServer ? `Hosting ${hostedServer.mode} · ${hostedServer.map}` : "In Lobby",
      serverIp: hostedServer ? (detectLocalIps().find((x) => x.hamachi)?.ip || detectLocalIps()[0]?.ip || "") : "",
      serverPort: hostedServer ? hostedServer.port : 0,
    });
    if (synced?.ok && synced.profile) {
      profile = { ...profile, ...synced.profile };
      saveJson(PROFILE_FILE, profile);
    }
    return { profile, localIps: detectLocalIps(), masterRunning: !!localMasterSrv, masterUrl: activeMasterUrl() };
  });

  ipcMain.handle("blup:profile:set", async (_ev, patch = {}) => {
    if (typeof patch.name === "string" && patch.name.trim()) {
      const clean = patch.name.trim().slice(0, 20);
      const suffix = (profile.tag.split("#")[1] || "1001");
      profile.name = clean;
      profile.tag = `${clean}#${suffix}`;
    }
    if (typeof patch.masterUrl === "string") {
      profile.masterUrl = patch.masterUrl.trim().slice(0, 120);
    }
    saveJson(PROFILE_FILE, profile);
    await masterFetch("/api/profile/sync", "POST", { tag: profile.tag, name: profile.name });
    return { ok: true, profile };
  });

  ipcMain.handle("blup:master:toggle", async (_ev, on) => {
    if (on && !localMasterSrv) {
      try {
        localMasterSrv = await startMasterServer(27080);
        localMasterPort = 27080;
        return { ok: true, running: true, port: 27080 };
      } catch (err) {
        return { ok: false, running: false, error: err.message };
      }
    }
    if (!on && localMasterSrv) {
      localMasterSrv.close();
      localMasterSrv = null;
      localMasterPort = 0;
    }
    return { ok: true, running: !!localMasterSrv, port: localMasterPort };
  });

  ipcMain.handle("blup:servers:list", async () => {
    const remote = await masterFetch("/api/servers");
    const byId = new Map();
    for (const s of remote?.servers || []) byId.set(s.id, s);
    for (const s of lanServers.values()) if (!byId.has(s.id)) byId.set(s.id, s);
    return { ok: true, servers: [...byId.values()], localIps: detectLocalIps() };
  });

  ipcMain.handle("blup:friends:get", async () => {
    const remote = await masterFetch(`/api/friends/${encodeURIComponent(profile.tag)}`);
    if (remote?.ok) {
      const merged = new Map();
      for (const f of remote.friends || []) merged.set(f.tag, f);
      for (const tag of localFriends) {
        if (!merged.has(tag)) merged.set(tag, { tag, name: tag.split("#")[0], tier: 4, tierName: "Gold", rr: 0, online: false, status: "Offline (Local)", serverIp: "", serverPort: 0 });
      }
      return { ok: true, friends: [...merged.values()], invites: remote.invites || [] };
    }
    return {
      ok: true,
      friends: localFriends.map((tag) => ({
        tag,
        name: tag.split("#")[0],
        tier: 4,
        tierName: "Gold",
        rr: 0,
        online: false,
        status: activeMasterUrl() ? "Offline" : "Local Friend (Connect Master for Live Sync)",
        serverIp: "",
        serverPort: 0,
      })),
      invites: [],
    };
  });

  ipcMain.handle("blup:friends:add", async (_ev, targetTag) => {
    const t = String(targetTag || "").trim().slice(0, 32);
    if (!t || t === profile.tag) return { ok: false, error: "Invalid BlupTag" };
    if (!localFriends.includes(t)) localFriends.push(t);
    saveJson(FRIENDS_FILE, localFriends);
    await masterFetch("/api/friends/add", "POST", { owner: profile.tag, target: t });
    return { ok: true };
  });

  ipcMain.handle("blup:friends:remove", async (_ev, targetTag) => {
    localFriends = localFriends.filter((x) => x !== targetTag);
    saveJson(FRIENDS_FILE, localFriends);
    await masterFetch("/api/friends/remove", "POST", { owner: profile.tag, target: targetTag });
    return { ok: true };
  });

  ipcMain.handle("blup:friends:invite", async (_ev, targetTag, srv) => {
    const res = await masterFetch("/api/friends/invite", "POST", {
      from: profile.tag,
      fromName: profile.name,
      to: targetTag,
      ip: srv?.ip || detectLocalIps().find((x) => x.hamachi)?.ip || detectLocalIps()[0]?.ip || "127.0.0.1",
      port: srv?.port || 27015,
      map: srv?.map || "ascent",
      mode: srv?.mode || "5v5",
    });
    return { ok: !!res?.ok };
  });

  ipcMain.handle("blup:match:report", async (_ev, result) => {
    const res = await masterFetch("/api/match-result", "POST", { tag: profile.tag, name: profile.name, ...result });
    if (res?.ok && res.profile) {
      profile = { ...profile, ...res.profile };
      saveJson(PROFILE_FILE, profile);
      return { ok: true, delta: res.delta, profile };
    }
    const won = !!result?.won;
    const delta = won ? 22 : -15;
    profile.elo = Math.max(100, (profile.elo || 1000) + delta);
    const r = rankFromElo(profile.elo);
    profile.tier = r.tier; profile.tierName = r.tierName; profile.rr = r.rr;
    if (won) profile.wins += 1; else profile.losses += 1;
    profile.kills += Number(result?.kills) || 0;
    profile.deaths += Number(result?.deaths) || 0;
    profile.history = [{ at: Date.now(), mode: result?.mode || "5v5", map: result?.map || "ascent", won, score: result?.score || "", kills: result?.kills || 0, deaths: result?.deaths || 0, delta }, ...(profile.history || [])].slice(0, 20);
    saveJson(PROFILE_FILE, profile);
    return { ok: true, delta, profile };
  });

  ipcMain.handle("blup:launch", async (_ev, cfg = {}) => {
    if (!nativeRoundApi?.loadDirect) return { ok: false, error: "Native round API unavailable" };
    nativeRoundApi.setAntiCheatLock?.(cfg.antiCheat === true);
    const mapId = String(cfg.map || "ascent");
    const kind = String(cfg.kind || "5v5"); // "5v5" | "ffa" | "vsbots" | "mp_host" | "mp_join"
    const drill = buildDrillDoc(mapId, kind.toUpperCase());
    const loadRes = await nativeRoundApi.loadDirect(drill.item, drill.scene, cfg.storage || {});
    if (!loadRes?.ok) return loadRes || { ok: false, error: "Load failed" };

    if (kind === "mp_host") {
      const ips = detectLocalIps();
      hostedServer = {
        id: `${ips.find((x) => x.hamachi)?.ip || ips[0]?.ip || "127.0.0.1"}:${Number(cfg.port) || 27015}`,
        name: String(cfg.serverName || `${profile.name}'s BlupBlup Server`),
        port: Number(cfg.port) || 27015,
        map: mapId,
        mode: String(cfg.mpMode || "5v5"),
        players: 1,
        maxPlayers: Number(cfg.maxPlayers) || 10,
        botCount: Number(cfg.botCount) || 0,
        rankLabel: String(cfg.rankLabel || "Platinum"),
        hasPassword: !!(cfg.password && cfg.password.length > 0),
      };
    } else {
      hostedServer = null;
    }

    nativeRoundApi.sendCommand({
      type: "blup-launch",
      kind,
      map: mapId,
      botCount: Number(cfg.botCount) || (kind === "5v5" ? 5 : 6),
      rankIndex: Number.isFinite(Number(cfg.rankIndex)) ? Number(cfg.rankIndex) : 5,
      targetSite: Number(cfg.targetSite) || 0,
      weaponMode: Number(cfg.weaponMode) || 0,
      mpHost: kind === "mp_host",
      mpJoin: kind === "mp_join",
      ip: String(cfg.ip || "127.0.0.1"),
      port: Number(cfg.port) || 27015,
      password: String(cfg.password || ""),
      serverName: String(cfg.serverName || ""),
      mpMode: String(cfg.mpMode || "5v5"),
      playerName: profile.name,
      blupTag: profile.tag,
      rankTier: profile.tier,
      rankRr: profile.rr,
    });
    nativeRoundApi.sendCommand({ type: "start" });
    return { ok: true };
  });

  const clearHostedServer = () => {
    if (hostedServer) {
      const id = hostedServer.id;
      hostedServer = null;
      masterFetch(`/api/servers/${encodeURIComponent(id)}`, "DELETE").catch(() => {});
    }
  };
  nativeRoundApi?.onMessage?.((m) => {
    if (m && (m.type === "blup-leave" || m.type === "quit-round" || m.type === "closed")) {
      clearHostedServer();
    }
  });

  ipcMain.handle("blup:stop-host", async () => {
    clearHostedServer();
    return { ok: true };
  });

  app.on("will-quit", () => {
    clearInterval(beaconTimer);
    try { udpSock?.close(); } catch {}
    try { localMasterSrv?.close(); } catch {}
  });
}

module.exports = { register, buildDrillDoc };
