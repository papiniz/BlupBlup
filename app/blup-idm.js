// BlupBlup Relay Bridge (Infinite Deathmatch + Minecraft Essential-Style Zero-Config Player Lobbies)
const { DEFAULT_CLOUD_URL } = require("./blup-cloud");

function register({ app, ipcMain, blupCloud, nativeRoundApi, buildDrillDoc, cloudUrl = DEFAULT_CLOUD_URL }) {
  let ws = null;
  let pingTimer = null;
  let pingSentAt = 0;
  let rttMs = 0;
  let selfUserId = "";
  let selfName = "Player";
  let lastSnapshot = null;
  let pendingDamage = [];
  let pendingRespawnSlot = -1;
  let pendingProtectMs = 0;
  let engineUnsub = null;

  function closeSocket() {
    if (pingTimer) {
      clearInterval(pingTimer);
      pingTimer = null;
    }
    if (engineUnsub) {
      try { engineUnsub(); } catch {}
      engineUnsub = null;
    }
    if (ws) {
      try { ws.close(1000, "Left match"); } catch {}
      ws = null;
    }
    lastSnapshot = null;
    pendingDamage = [];
    pendingRespawnSlot = -1;
    pendingProtectMs = 0;
  }

  function pushEngineSync() {
    if (!nativeRoundApi?.sendCommand || !ws || ws.readyState !== 1) return;
    const peers = Array.isArray(lastSnapshot?.peers) ? lastSnapshot.peers : [];
    const me = peers.find((p) => p.userId === selfUserId) || null;
    const foes = peers.filter((p) => p.userId !== selfUserId);
    const sorted = [...peers].sort((a, b) => (b.score || 0) - (a.score || 0) || (b.kills || 0) - (a.kills || 0));
    const top = sorted[0] || null;

    const payload = {
      type: "idm-sync",
      connected: true,
      selfId: selfUserId,
      myKills: me?.kills ?? 0,
      myDeaths: me?.deaths ?? 0,
      myScore: me?.score ?? 0,
      topName: top ? top.username : "TOP SCORE",
      topScore: top ? (top.score || 0) : 0,
      rttMs: Math.round(rttMs),
      respawnSlot: pendingRespawnSlot,
      spawnProtectMs: pendingProtectMs,
      damageEvents: pendingDamage.splice(0, pendingDamage.length),
      peers: foes.slice(0, 15),
    };
    pendingRespawnSlot = -1;
    pendingProtectMs = 0;
    nativeRoundApi.sendCommand(payload);
  }

  async function fetchJson(endpoint, { method = "GET", token = "", body } = {}) {
    const headers = { "Content-Type": "application/json", "User-Agent": "BlupBlup-Relay" };
    if (token) headers.Authorization = `Bearer ${token}`;
    const res = await fetch(`${cloudUrl}${endpoint}`, {
      method,
      headers,
      body: body !== undefined ? JSON.stringify(body) : undefined,
      signal: AbortSignal.timeout(10000),
    });
    const data = await res.json().catch(() => ({ ok: false, error: `HTTP ${res.status}` }));
    if (!res.ok || data.ok === false) {
      throw new Error(data.error || `HTTP ${res.status}`);
    }
    return data;
  }

  async function connectAndLaunch({ wsUrl, mapId, kind, label, antiCheat = false, maxPlayers = 10, storage = {} }) {
    if (!nativeRoundApi?.loadDirect) {
      return { ok: false, error: "Native engine is unavailable." };
    }
    closeSocket();
    nativeRoundApi.setAntiCheatLock?.(antiCheat === true);

    let welcome;
    try {
      welcome = await new Promise((resolve, reject) => {
        const timer = setTimeout(() => {
          try { sock.close(); } catch {}
          reject(new Error("Connection timed out (10s)."));
        }, 10000);
        const sock = new globalThis.WebSocket(wsUrl);
        ws = sock;
        sock.addEventListener("error", () => {
          clearTimeout(timer);
          reject(new Error("Could not connect to lobby relay."));
        });
        sock.addEventListener("close", (ev) => {
          if (ws === sock) {
            clearTimeout(timer);
            if (!lastSnapshot) reject(new Error(ev?.reason || "Lobby rejected connection (may be full)."));
            closeSocket();
          }
        });
        sock.addEventListener("message", (ev) => {
          let msg;
          try { msg = JSON.parse(String(ev.data || "")); } catch { return; }
          if (msg.type === "welcome") {
            clearTimeout(timer);
            selfUserId = msg.self?.userId || "";
            selfName = msg.self?.username || blupCloud.getProfile?.()?.username || "Player";
            lastSnapshot = msg.snapshot || null;
            pendingRespawnSlot = Number.isInteger(msg.self?.spawnSlot) ? msg.self.spawnSlot : 0;
            pendingProtectMs = Number(msg.self?.spawnProtectMs) || 3000;
            resolve(msg);
            return;
          }
          if (msg.type === "pong") {
            if (pingSentAt > 0) rttMs = Math.max(1, Date.now() - pingSentAt);
            return;
          }
          if (msg.type === "spawn") {
            pendingRespawnSlot = Number.isInteger(msg.spawnSlot) ? msg.spawnSlot : 0;
            pendingProtectMs = Number(msg.spawnProtectMs) || 3000;
            pushEngineSync();
            return;
          }
          if (msg.type === "damage") {
            const shooter = (lastSnapshot?.peers || []).find((p) => p.userId === msg.fromUserId);
            pendingDamage.push({
              damage: Number(msg.damage) || 0,
              x: shooter?.x || 0,
              y: shooter?.y || 0,
              z: shooter?.z || 0,
              headshot: !!msg.headshot,
            });
            pushEngineSync();
            return;
          }
          if (msg.type === "snapshot") {
            lastSnapshot = msg;
            pushEngineSync();
            return;
          }
          if (msg.type === "chat") {
            nativeRoundApi?.sendCommand?.({
              type: "chat-msg",
              sender: String(msg.sender || "Player"),
              text: String(msg.text || ""),
              self: msg.userId === selfUserId,
            });
            return;
          }
          if (msg.type === "chat-muted") {
            nativeRoundApi?.sendCommand?.({
              type: "chat-muted",
              muteRemainingMs: Number(msg.muteRemainingMs) || 30000,
            });
            return;
          }
          if (msg.type === "chat-rejected" || msg.type === "chat-cooldown") {
            const note = msg.error || (msg.retryAfterMs ? `Slow down (${Math.ceil(msg.retryAfterMs / 1000)}s cooldown).` : "Message blocked.");
            nativeRoundApi?.sendCommand?.({
              type: "chat-msg",
              sender: "SYSTEM",
              text: note,
              self: false,
            });
          }
        });
      });
    } catch (err) {
      closeSocket();
      return { ok: false, error: err.message };
    }

    engineUnsub = nativeRoundApi.onMessage?.((m) => {
      if (!m || !ws || ws.readyState !== 1) return;
      if (m.type === "idm-state") {
        try { ws.send(JSON.stringify({ type: "state", x: m.x, y: m.y, z: m.z, yaw: m.yaw, pitch: m.pitch, weapon: m.weapon, look: m.look, crouch: m.crouch, firing: m.firing, alive: m.alive })); } catch {}
      } else if (m.type === "idm-hit") {
        try { ws.send(JSON.stringify({ type: "hit", targetUserId: m.targetUserId, damage: m.damage, headshot: !!m.headshot })); } catch {}
      } else if (m.type === "idm-chat") {
        try { ws.send(JSON.stringify({ type: "chat", text: String(m.text || "").slice(0, 140) })); } catch {}
      } else if (m.type === "closed" || m.type === "result" || m.type === "blup-leave") {
        closeSocket();
      }
    }) || null;

    pingTimer = setInterval(() => {
      if (ws && ws.readyState === 1) {
        pingSentAt = Date.now();
        try { ws.send(JSON.stringify({ type: "ping" })); } catch {}
      }
    }, 12000);
    pingTimer.unref?.();

    const prof = blupCloud.getProfile?.();
    const drill = buildDrillDoc(mapId, label);

    let unsubReady = null;
    const readyPromise = new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        if (unsubReady) { try { unsubReady(); } catch {} unsubReady = null; }
        reject(new Error("Engine load timed out waiting for ready signal."));
      }, 60000);
      unsubReady = nativeRoundApi.onMessage?.((m) => {
        if (!m) return;
        if (m.type === "ready" || m.type === "restarted") {
          clearTimeout(timer);
          if (unsubReady) { try { unsubReady(); } catch {} unsubReady = null; }
          resolve(m);
        } else if (m.type === "error" && m.for === "load") {
          clearTimeout(timer);
          if (unsubReady) { try { unsubReady(); } catch {} unsubReady = null; }
          reject(new Error(m.msg || "Map pack or drill failed to load."));
        } else if (m.type === "closed") {
          clearTimeout(timer);
          if (unsubReady) { try { unsubReady(); } catch {} unsubReady = null; }
          reject(new Error(m.msg || "Engine closed during load."));
        }
      }) || null;
    });

    const loadRes = await nativeRoundApi.loadDirect(drill.item, drill.scene, storage);
    if (!loadRes?.ok) {
      if (unsubReady) { try { unsubReady(); } catch {} }
      closeSocket();
      return loadRes || { ok: false, error: "Engine load failed" };
    }

    try {
      await readyPromise;
    } catch (err) {
      closeSocket();
      return { ok: false, error: err.message };
    }

    nativeRoundApi.sendCommand({
      type: "blup-launch",
      kind,
      map: mapId,
      spawnSlot: Number.isInteger(welcome.self?.spawnSlot) ? welcome.self.spawnSlot : 0,
      playerName: selfName,
      blupTag: prof?.username || selfName,
      rankTier: Number(prof?.tier) || 4,
      rankRr: Number(prof?.rr) || 0,
    });
    nativeRoundApi.sendCommand({ type: "start" });
    pushEngineSync();

    return { ok: true, wokeUp: !!welcome.wokeUp, players: lastSnapshot?.peers?.length || 1, maxPlayers };
  }

  ipcMain.handle("blup:idm:status", async () => {
    try { return await fetchJson("/idm/status"); }
    catch (err) { return { ok: false, error: String(err?.message || err), status: "idle", players: 0, maxPlayers: 10, bots: 0, scores: [] }; }
  });

  ipcMain.handle("blup:idm:leaderboard", async () => {
    try { return await fetchJson("/idm/leaderboard"); }
    catch (err) { return { ok: false, error: String(err?.message || err), scores: [] }; }
  });

  ipcMain.handle("blup:idm:leave", async () => {
    closeSocket();
    return { ok: true };
  });

  ipcMain.handle("blup:idm:join", async (_ev, cfg = {}) => {
    const token = blupCloud?.getToken?.() || "";
    if (!token) {
      return { ok: false, error: "Sign in first to play Infinite Deathmatch." };
    }
    let wakeData;
    try { wakeData = await fetchJson("/idm/wake", { method: "POST", token }); }
    catch (err) { return { ok: false, error: `Server wake failed: ${err.message}` }; }
    if ((wakeData.players || 0) >= (wakeData.maxPlayers || 10)) {
      return { ok: false, error: "Infinite Deathmatch server is full (10/10 players)." };
    }
    const wsUrl = `${cloudUrl.replace(/^http/i, "ws")}/idm/ws?token=${encodeURIComponent(token)}`;
    return connectAndLaunch({ wsUrl, mapId: "ascent", kind: "infinite_dm", label: "INFINITE DM", antiCheat: false, maxPlayers: 10, storage: cfg.storage || {} });
  });

  ipcMain.handle("blup:hvh:queue", async (_ev, cfg = {}) => {
    const token = blupCloud?.getToken?.() || "";
    const prof = blupCloud?.getProfile?.();
    const username = prof?.username || String(cfg.username || "Player").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16) || "Player";
    try {
      return await fetchJson("/v1/hvh/queue", {
        method: "POST",
        token,
        body: { username, guestId: cfg.guestId || "" },
      });
    } catch (err) {
      return { ok: false, error: err.message };
    }
  });

  ipcMain.handle("blup:hvh:status", async (_ev, userId = "") => {
    try {
      return await fetchJson(`/v1/hvh/status?userId=${encodeURIComponent(String(userId || ""))}`);
    } catch (err) {
      return { ok: false, status: "idle", queueCount: 0, error: err.message };
    }
  });

  ipcMain.handle("blup:hvh:leave", async (_ev, userId = "") => {
    const token = blupCloud?.getToken?.() || "";
    try {
      return await fetchJson("/v1/hvh/leave", { method: "POST", token, body: { userId: String(userId || "") } });
    } catch {
      return { ok: true };
    }
  });

  ipcMain.handle("blup:hvh:join", async (_ev, cfg = {}) => {
    const arenaId = String(cfg.arenaId || "").trim().toUpperCase();
    const mapId = String(cfg.map || "ascent").trim().toLowerCase();
    const token = blupCloud?.getToken?.() || "";
    const prof = blupCloud?.getProfile?.();
    const name = prof?.username || String(cfg.username || "Player").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16) || "Player";
    const wsBase = cloudUrl.replace(/^http/i, "ws");
    const qs = token ? `token=${encodeURIComponent(token)}` : `name=${encodeURIComponent(name)}`;
    const wsUrl = `${wsBase}/v1/hvh/ws?arena=${encodeURIComponent(arenaId)}&map=${encodeURIComponent(mapId)}&${qs}`;
    return connectAndLaunch({
      wsUrl,
      mapId,
      kind: "infinite_dm",
      label: `HVH ${arenaId}`,
      antiCheat: false,
      maxPlayers: 16,
      storage: cfg.storage || {},
    });
  });

  // Open a zero-config player lobby (Minecraft Essential style: no port-forwarding or dedicated VPS needed)
  ipcMain.handle("blup:lobby:open", async (_ev, cfg = {}) => {
    const token = blupCloud?.getToken?.() || "";
    const prof = blupCloud?.getProfile?.();
    const hostName = prof?.username || String(cfg.hostName || "Player").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16) || "Player";
    const mapId = String(cfg.map || "ascent");
    let opened;
    try {
      opened = await fetchJson("/v1/lobbies/open", {
        method: "POST",
        token,
        body: {
          hostName,
          name: cfg.name || `${hostName} Lobby`,
          map: mapId,
          mode: cfg.mode || "5v5",
          maxPlayers: cfg.maxPlayers || 10,
          antiCheat: cfg.antiCheat !== false,
          hasPassword: !!cfg.hasPassword,
        },
      });
    } catch (err) {
      return { ok: false, error: err.message };
    }
    const room = opened.room;
    const wsBase = cloudUrl.replace(/^http/i, "ws");
    const qs = token ? `token=${encodeURIComponent(token)}` : `name=${encodeURIComponent(hostName)}`;
    const wsUrl = `${wsBase}/v1/lobbies/ws?code=${encodeURIComponent(room.code)}&${qs}`;
    const res = await connectAndLaunch({
      wsUrl,
      mapId: room.map || mapId,
      kind: "infinite_dm",
      label: `LOBBY ${room.code}`,
      antiCheat: !!room.antiCheat,
      maxPlayers: room.maxPlayers || 10,
      storage: cfg.storage || {},
    });
    return res.ok ? { ...res, room } : res;
  });

  // Join any open player lobby directly by BLUP-XXXX code (no IP/port needed)
  ipcMain.handle("blup:lobby:join", async (_ev, cfg = {}) => {
    const rawCode = String(cfg.code || "").trim().toUpperCase();
    const code = rawCode.startsWith("BLUP-") ? rawCode : (rawCode.length === 4 ? `BLUP-${rawCode}` : rawCode);
    if (!/^BLUP-[A-Z0-9]{4}$/.test(code)) {
      return { ok: false, error: "Room code must look like BLUP-XXXX." };
    }
    const token = blupCloud?.getToken?.() || "";
    const prof = blupCloud?.getProfile?.();
    const guestName = prof?.username || String(cfg.playerName || "Player").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16) || "Player";
    let joined;
    try {
      joined = await fetchJson("/v1/rooms/join", { method: "POST", body: { code } });
    } catch (err) {
      return { ok: false, error: err.message };
    }
    const room = joined.room;
    const wsBase = cloudUrl.replace(/^http/i, "ws");
    const qs = token ? `token=${encodeURIComponent(token)}` : `name=${encodeURIComponent(guestName)}`;
    const wsUrl = `${wsBase}/v1/lobbies/ws?code=${encodeURIComponent(room.code)}&${qs}`;
    const res = await connectAndLaunch({
      wsUrl,
      mapId: room.map || "ascent",
      kind: "infinite_dm",
      label: `LOBBY ${room.code}`,
      antiCheat: !!room.anti_cheat,
      maxPlayers: room.max_players || 10,
      storage: cfg.storage || {},
    });
    return res.ok ? { ...res, room } : res;
  });

  app.on("will-quit", () => closeSocket());
}

module.exports = { register };
