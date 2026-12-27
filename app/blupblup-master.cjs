#!/usr/bin/env node
// BlupBlup Master Server (Server Browser, Global 5v5 Ranks & Friends)
// Usage: node server/blupblup-master.mjs [--port 27080] [--data ./blupblup-master.json]
const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");

const args = process.argv.slice(2);
const arg = (flag, def) => {
  const idx = args.indexOf(flag);
  return idx >= 0 && args[idx + 1] ? args[idx + 1] : def;
};

const PORT = Number(arg("--port", process.env.BLUP_MASTER_PORT || 27080));
const DATA_FILE = path.resolve(arg("--data", path.join(process.cwd(), "blupblup-master-data.json")));

const TIERS = [
  { id: 1, name: "Iron", min: 0 },
  { id: 2, name: "Bronze", min: 400 },
  { id: 3, name: "Silver", min: 700 },
  { id: 4, name: "Gold", min: 1000 },
  { id: 5, name: "Platinum", min: 1300 },
  { id: 6, name: "Diamond", min: 1600 },
  { id: 7, name: "Ascendant", min: 1950 },
  { id: 8, name: "Immortal", min: 2300 },
  { id: 9, name: "Radiant", min: 2700 },
];

function rankFromElo(elo) {
  const safe = Math.max(0, Math.round(Number(elo) || 0));
  let cur = TIERS[0];
  let next = TIERS[1];
  for (let i = 0; i < TIERS.length; i++) {
    if (safe >= TIERS[i].min) {
      cur = TIERS[i];
      next = TIERS[i + 1] || null;
    }
  }
  const rr = next
    ? Math.max(0, Math.min(99, Math.round(((safe - cur.min) / (next.min - cur.min)) * 100)))
    : Math.max(100, safe - cur.min + 100);
  return { tier: cur.id, tierName: cur.name, elo: safe, rr };
}

function loadState() {
  try {
    const parsed = JSON.parse(fs.readFileSync(DATA_FILE, "utf8"));
    return {
      profiles: parsed.profiles && typeof parsed.profiles === "object" ? parsed.profiles : {},
      friends: parsed.friends && typeof parsed.friends === "object" ? parsed.friends : {},
      invites: Array.isArray(parsed.invites) ? parsed.invites : [],
    };
  } catch {
    return { profiles: {}, friends: {}, invites: [] };
  }
}

const state = loadState();
const servers = new Map();

function saveState() {
  try {
    fs.mkdirSync(path.dirname(DATA_FILE), { recursive: true });
    fs.writeFileSync(DATA_FILE, JSON.stringify({
      profiles: state.profiles,
      friends: state.friends,
      invites: state.invites.slice(-100),
    }, null, 2));
  } catch {}
}

function ensureProfile(tag, name) {
  const key = String(tag || "").trim();
  if (!key) return null;
  if (!state.profiles[key]) {
    const r = rankFromElo(1000);
    state.profiles[key] = {
      tag: key,
      name: name || key.split("#")[0] || "Player",
      elo: r.elo,
      tier: r.tier,
      tierName: r.tierName,
      rr: r.rr,
      wins: 0,
      losses: 0,
      kills: 0,
      deaths: 0,
      headshots: 0,
      status: "Online",
      serverIp: "",
      serverPort: 0,
      lastSeen: Date.now(),
      history: [],
    };
  }
  const p = state.profiles[key];
  if (name) p.name = String(name).slice(0, 24);
  p.lastSeen = Date.now();
  return p;
}

function pruneServers() {
  const cutoff = Date.now() - 25000;
  for (const [id, srv] of servers.entries()) {
    if (srv.updatedAt < cutoff) servers.delete(id);
  }
}

function readJson(req) {
  return new Promise((resolve, reject) => {
    let raw = "";
    req.on("data", (chunk) => {
      raw += chunk;
      if (raw.length > 256 * 1024) { req.destroy(); reject(new Error("Too large")); }
    });
    req.on("end", () => {
      if (!raw) return resolve({});
      try { resolve(JSON.parse(raw)); } catch (err) { reject(err); }
    });
    req.on("error", reject);
  });
}

function send(res, status, body) {
  res.writeHead(status, {
    "Content-Type": "application/json; charset=utf-8",
    "Access-Control-Allow-Origin": "*",
    "Access-Control-Allow-Methods": "GET,POST,DELETE,OPTIONS",
    "Access-Control-Allow-Headers": "Content-Type",
  });
  res.end(JSON.stringify(body));
}

function startMasterServer(port = PORT) {
  const srv = http.createServer(async (req, res) => {
    if (req.method === "OPTIONS") return send(res, 200, { ok: true });
    const url = new URL(req.url, `http://127.0.0.1:${port}`);
    pruneServers();

    try {
      if (req.method === "GET" && url.pathname === "/health") {
        return send(res, 200, { ok: true, name: "BlupBlup Master", servers: servers.size });
      }
      if (req.method === "GET" && url.pathname === "/api/servers") {
        return send(res, 200, { ok: true, servers: [...servers.values()] });
      }
      if (req.method === "POST" && url.pathname === "/api/servers/heartbeat") {
        const b = await readJson(req);
        const id = String(b.id || `${b.ip || "127.0.0.1"}:${b.port || 27015}`);
        const remoteIp = req.socket?.remoteAddress?.replace(/^::ffff:/, "") || "";
        const entry = {
          id,
          name: String(b.name || "BlupBlup Server").slice(0, 48),
          hostTag: String(b.hostTag || ""),
          hostName: String(b.hostName || "Host").slice(0, 24),
          ip: String(b.ip && b.ip !== "0.0.0.0" ? b.ip : remoteIp || "127.0.0.1"),
          port: Number(b.port) || 27015,
          map: String(b.map || "ascent"),
          mode: String(b.mode || "5v5"),
          players: Math.max(1, Number(b.players) || 1),
          maxPlayers: Math.max(2, Number(b.maxPlayers) || 10),
          botCount: Math.max(0, Number(b.botCount) || 0),
          rankLabel: String(b.rankLabel || "Any"),
          hasPassword: !!b.hasPassword,
          hamachi: !!b.hamachi,
          updatedAt: Date.now(),
        };
        servers.set(id, entry);
        return send(res, 200, { ok: true, server: entry });
      }
      if (req.method === "DELETE" && url.pathname.startsWith("/api/servers/")) {
        const id = decodeURIComponent(url.pathname.slice("/api/servers/".length));
        servers.delete(id);
        return send(res, 200, { ok: true });
      }
      if (req.method === "GET" && url.pathname.startsWith("/api/profile/")) {
        const tag = decodeURIComponent(url.pathname.slice("/api/profile/".length));
        const p = state.profiles[tag];
        return send(res, 200, { ok: !!p, profile: p || null });
      }
      if (req.method === "POST" && url.pathname === "/api/profile/sync") {
        const b = await readJson(req);
        const p = ensureProfile(b.tag, b.name);
        if (!p) return send(res, 400, { ok: false, error: "Missing tag" });
        if (b.status) p.status = String(b.status).slice(0, 48);
        if (typeof b.serverIp === "string") p.serverIp = b.serverIp.slice(0, 64);
        if (Number.isFinite(Number(b.serverPort))) p.serverPort = Number(b.serverPort);
        saveState();
        return send(res, 200, { ok: true, profile: p });
      }
      if (req.method === "POST" && url.pathname === "/api/match-result") {
        const b = await readJson(req);
        const p = ensureProfile(b.tag, b.name);
        if (!p) return send(res, 400, { ok: false, error: "Missing tag" });
        const won = !!b.won;
        const kills = Math.max(0, Number(b.kills) || 0);
        const deaths = Math.max(0, Number(b.deaths) || 0);
        const hs = Math.max(0, Number(b.headshots) || 0);
        const perfBonus = Math.max(-6, Math.min(8, Math.round((kills - deaths) * 0.8)));
        const delta = won ? (22 + Math.max(0, perfBonus)) : (-16 + Math.min(4, Math.max(-6, perfBonus)));
        p.elo = Math.max(100, p.elo + delta);
        const r = rankFromElo(p.elo);
        p.tier = r.tier;
        p.tierName = r.tierName;
        p.rr = r.rr;
        if (won) p.wins += 1; else p.losses += 1;
        p.kills += kills;
        p.deaths += deaths;
        p.headshots += hs;
        p.history = [{
          at: Date.now(),
          mode: String(b.mode || "5v5"),
          map: String(b.map || "ascent"),
          won,
          score: b.score ? String(b.score) : `${b.myScore ?? (won ? 1 : 0)}-${b.enemyScore ?? (won ? 0 : 1)}`,
          kills,
          deaths,
          delta,
        }, ...(p.history || [])].slice(0, 20);
        saveState();
        return send(res, 200, { ok: true, delta, profile: p });
      }
      if (req.method === "GET" && url.pathname.startsWith("/api/friends/")) {
        const tag = decodeURIComponent(url.pathname.slice("/api/friends/".length));
        const list = Array.isArray(state.friends[tag]) ? state.friends[tag] : [];
        const now = Date.now();
        const enriched = list.map((ftag) => {
          const fp = state.profiles[ftag];
          const online = fp && (now - (fp.lastSeen || 0)) < 35000;
          return {
            tag: ftag,
            name: fp?.name || ftag.split("#")[0],
            tier: fp?.tier || 4,
            tierName: fp?.tierName || "Gold",
            rr: fp?.rr ?? 0,
            online: !!online,
            status: online ? (fp.status || "Online") : "Offline",
            serverIp: online ? (fp.serverIp || "") : "",
            serverPort: online ? (fp.serverPort || 0) : 0,
          };
        });
        const invites = state.invites.filter((inv) => inv.to === tag && (now - inv.at) < 120000);
        return send(res, 200, { ok: true, friends: enriched, invites });
      }
      if (req.method === "POST" && url.pathname === "/api/friends/add") {
        const b = await readJson(req);
        const owner = String(b.owner || "").trim();
        const target = String(b.target || "").trim();
        if (!owner || !target || owner === target) return send(res, 400, { ok: false, error: "Invalid tag" });
        state.friends[owner] = state.friends[owner] || [];
        if (!state.friends[owner].includes(target)) state.friends[owner].push(target);
        saveState();
        return send(res, 200, { ok: true });
      }
      if (req.method === "POST" && url.pathname === "/api/friends/remove") {
        const b = await readJson(req);
        const owner = String(b.owner || "").trim();
        const target = String(b.target || "").trim();
        state.friends[owner] = (state.friends[owner] || []).filter((x) => x !== target);
        saveState();
        return send(res, 200, { ok: true });
      }
      if (req.method === "POST" && url.pathname === "/api/friends/invite") {
        const b = await readJson(req);
        state.invites.push({
          from: String(b.from || ""),
          fromName: String(b.fromName || ""),
          to: String(b.to || ""),
          ip: String(b.ip || ""),
          port: Number(b.port) || 27015,
          map: String(b.map || "ascent"),
          mode: String(b.mode || "5v5"),
          at: Date.now(),
        });
        state.invites = state.invites.slice(-100);
        saveState();
        return send(res, 200, { ok: true });
      }
      return send(res, 404, { ok: false, error: "Not found" });
    } catch (err) {
      return send(res, 500, { ok: false, error: err.message });
    }
  });
  return new Promise((resolve, reject) => {
    srv.once("error", reject);
    srv.listen(port, "0.0.0.0", () => resolve(srv));
  });
}

if (require.main === module) {
  startMasterServer(PORT).then(() => {
    console.log(`BlupBlup Master Server listening on http://0.0.0.0:${PORT}`);
  }).catch((err) => {
    console.error("Failed to start Master Server:", err);
    process.exit(1);
  });
}

module.exports = { startMasterServer, rankFromElo };
