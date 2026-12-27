#!/usr/bin/env node
"use strict";
const http = require("node:http");
const crypto = require("node:crypto");

const args = process.argv.slice(2);
const arg = (flag, def) => {
  const idx = args.indexOf(flag);
  return idx >= 0 && args[idx + 1] !== undefined ? args[idx + 1] : def;
};

const NAME = String(arg("--name", "BlupBlup Dedicated")).slice(0, 36);
const MODE = String(arg("--mode", "5v5"));
const MAP = String(arg("--map", "ascent"));
const PORT = Math.max(1024, Math.min(65535, Number(arg("--port", 27015)) || 27015));
const MAX_PLAYERS = Math.max(2, Math.min(16, Number(arg("--max", 10)) || 10));
const ANTI_CHEAT = arg("--anticheat", "1") !== "0";
const PASSWORD = String(arg("--pass", ""));
const CLOUD_URL = String(arg("--cloud", "https://blupblup-api.papinizbilir.workers.dev")).replace(/\/+$/, "");
const MASTER_URL = String(arg("--master", "")).replace(/\/+$/, "");
const STATUS_PORT = Math.max(1024, Math.min(65535, Number(arg("--status-port", PORT + 100)) || 27115));

const CODE_CHARS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
const CODE = "BLUP-" + Array.from(crypto.randomBytes(4), (b) => CODE_CHARS[b % CODE_CHARS.length]).join("");

let players = 0;
const startedAt = Date.now();

async function heartbeatMaster() {
  if (!MASTER_URL) return;
  try {
    await fetch(`${MASTER_URL}/api/servers/heartbeat`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        name: `${NAME} [${CODE}]`,
        mode: MODE,
        map: MAP,
        port: PORT,
        maxPlayers: MAX_PLAYERS,
        players,
        hasPassword: Boolean(PASSWORD),
        antiCheat: ANTI_CHEAT,
        code: CODE,
      }),
      signal: AbortSignal.timeout(4000),
    });
  } catch {}
}

const srv = http.createServer((req, res) => {
  res.writeHead(200, { "Content-Type": "application/json; charset=utf-8" });
  res.end(JSON.stringify({
    ok: true,
    service: "blupblup-dedicated",
    code: CODE,
    name: NAME,
    mode: MODE,
    map: MAP,
    port: PORT,
    maxPlayers: MAX_PLAYERS,
    players,
    antiCheat: ANTI_CHEAT,
    hasPassword: Boolean(PASSWORD),
    cloudUrl: CLOUD_URL,
    uptimeSec: Math.floor((Date.now() - startedAt) / 1000),
  }));
});

srv.listen(STATUS_PORT, "0.0.0.0", () => {
  console.log(`[BlupBlup Dedicated] ${NAME}`);
  console.log(`  Room Code  : ${CODE}`);
  console.log(`  Mode / Map : ${MODE} / ${MAP}`);
  console.log(`  Game Port  : ${PORT} (UDP/Game) | Status HTTP: :${STATUS_PORT}`);
  console.log(`  Security   : ${ANTI_CHEAT ? "Anti-Cheat (DLL Locked)" : "HvH (Internal SDK Open)"}`);
  console.log(`  Max Players: ${MAX_PLAYERS}`);
  heartbeatMaster();
  const hb = setInterval(heartbeatMaster, 15000);
  hb.unref?.();
});

process.on("SIGINT", () => {
  console.log("\n[BlupBlup Dedicated] Shutting down...");
  srv.close(() => process.exit(0));
});
