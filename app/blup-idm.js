// BlupBlup Infinite Deathmatch Relay (Cloudflare Worker + Durable Object WebSocket, Max 10 Players, 0 Bots, 3s Spawn Shield)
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
      peers: foes.slice(0, 9),
    };
    pendingRespawnSlot = -1;
    pendingProtectMs = 0;
    nativeRoundApi.sendCommand(payload);
  }

  async function fetchJson(endpoint, { method = "GET", token = "" } = {}) {
    const headers = { "Content-Type": "application/json", "User-Agent": "BlupBlup-IDM" };
    if (token) headers.Authorization = `Bearer ${token}`;
    const res = await fetch(`${cloudUrl}${endpoint}`, {
      method,
      headers,
      signal: AbortSignal.timeout(10000),
    });
    const data = await res.json().catch(() => ({ ok: false, error: `HTTP ${res.status}` }));
    if (!res.ok || data.ok === false) {
      throw new Error(data.error || `HTTP ${res.status}`);
    }
    return data;
  }

  ipcMain.handle("blup:idm:status", async () => {
    try {
      return await fetchJson("/idm/status");
    } catch (err) {
      return { ok: false, error: String(err?.message || err), status: "idle", players: 0, maxPlayers: 10, bots: 0, scores: [] };
    }
  });

  ipcMain.handle("blup:idm:leaderboard", async () => {
    try {
      return await fetchJson("/idm/leaderboard");
    } catch (err) {
      return { ok: false, error: String(err?.message || err), scores: [] };
    }
  });

  ipcMain.handle("blup:idm:leave", async () => {
    closeSocket();
    return { ok: true };
  });

  ipcMain.handle("blup:idm:join", async (_ev, cfg = {}) => {
    const token = blupCloud?.getToken?.() || "";
    if (!token) {
      return { ok: false, error: "Sign in to your BlupBlup Cloudflare account first to play Infinite Deathmatch." };
    }
    if (!nativeRoundApi?.loadDirect) {
      return { ok: false, error: "Native 3D engine bridge is unavailable." };
    }

    closeSocket();

    // 1. Send wake signal to wake hibernating Durable Object if idle > 5 min
    let wakeData;
    try {
      wakeData = await fetchJson("/idm/wake", { method: "POST", token });
    } catch (err) {
      return { ok: false, error: `Cloudflare server wake failed: ${err.message}` };
    }
    if ((wakeData.players || 0) >= (wakeData.maxPlayers || 10)) {
      return { ok: false, error: "Infinite Deathmatch server is full (10/10 real players)." };
    }

    // 2. Connect WebSocket to wss://.../idm/ws
    const wsBase = cloudUrl.replace(/^http/i, "ws");
    const wsUrl = `${wsBase}/idm/ws?token=${encodeURIComponent(token)}`;
    let welcome;
    try {
      welcome = await new Promise((resolve, reject) => {
        const timer = setTimeout(() => {
          try { sock.close(); } catch {}
          reject(new Error("Timed out waiting for Cloudflare room handshake (10s)."));
        }, 10000);
        const sock = new globalThis.WebSocket(wsUrl);
        ws = sock;
        sock.addEventListener("error", () => {
          clearTimeout(timer);
          reject(new Error("Could not establish Infinite Deathmatch WebSocket connection."));
        });
        sock.addEventListener("close", (ev) => {
          if (ws === sock) {
            clearTimeout(timer);
            if (!lastSnapshot) reject(new Error(ev?.reason || "Room rejected connection (server may be full 10/10)."));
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
          }
        });
      });
    } catch (err) {
      closeSocket();
      return { ok: false, error: err.message };
    }

    // 3. Subscribe to engine state/hits and load Ascent map in native 3D engine (0 bots, 3s spawn protection)
    engineUnsub = nativeRoundApi.onMessage?.((m) => {
      if (!m || !ws || ws.readyState !== 1) return;
      if (m.type === "idm-state") {
        try { ws.send(JSON.stringify({ type: "state", x: m.x, y: m.y, z: m.z, yaw: m.yaw, pitch: m.pitch, weapon: m.weapon, crouch: m.crouch, firing: m.firing, alive: m.alive })); } catch {}
      } else if (m.type === "idm-hit") {
        try { ws.send(JSON.stringify({ type: "hit", targetUserId: m.targetUserId, damage: m.damage, headshot: !!m.headshot })); } catch {}
      } else if (m.type === "idm-chat") {
        try { ws.send(JSON.stringify({ type: "chat", text: String(m.text || "").slice(0, 140) })); } catch {}
      } else if (m.type === "closed" || m.type === "result") {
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
    const drill = buildDrillDoc("ascent", "INFINITE DM");
    const loadRes = await nativeRoundApi.loadDirect(drill.item, drill.scene, cfg.storage || {});
    if (!loadRes?.ok) {
      closeSocket();
      return loadRes || { ok: false, error: "Engine load failed" };
    }

    nativeRoundApi.sendCommand({
      type: "blup-launch",
      kind: "infinite_dm",
      map: "ascent",
      spawnSlot: Number.isInteger(welcome.self?.spawnSlot) ? welcome.self.spawnSlot : 0,
      playerName: selfName,
      blupTag: prof?.username || selfName,
      rankTier: Number(prof?.tier) || 4,
      rankRr: Number(prof?.rr) || 0,
    });
    nativeRoundApi.sendCommand({ type: "start" });
    pushEngineSync();

    return { ok: true, wokeUp: !!welcome.wokeUp, players: lastSnapshot?.peers?.length || 1, maxPlayers: 10 };
  });

  app.on("will-quit", () => closeSocket());
}

module.exports = { register };
