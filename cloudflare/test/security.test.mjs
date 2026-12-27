import test from "node:test";
import assert from "node:assert/strict";
import crypto from "node:crypto";
import { handleRequest, validateUsername, validatePassword, InfiniteDmRoom, IDM_MAX_PLAYERS, IDM_IDLE_MS, IDM_SPAWN_PROTECT_MS } from "../src/index.mjs";

// Polyfill WebCrypto timingSafeEqual for Node test mock if needed
if (typeof crypto.webcrypto?.subtle?.timingSafeEqual !== "function" && typeof crypto.timingSafeEqual === "function") {
  // Worker global uses handleRequest's timingSafeEqualBytes helper directly; no polyfill needed!
}

// Lightweight in-memory SQLite-like mock matching Cloudflare D1 prepared statement API
function createMockD1() {
  const tables = {
    users: new Map(),
    encrypted_profiles: new Map(),
    public_roster: new Map(),
    friendships: new Map(),
    lobby_invites: new Map(),
    servers: new Map(),
    rate_limits: new Map(),
    idm_scores: new Map(),
    leaderboard_stats: new Map(),
    rooms: new Map(),
    bug_reports: new Map(),
    site_chat: new Map(),
  };

  function runStmt(sql, args) {
    const s = sql.replace(/\s+/g, " ").trim();
    if (s.startsWith("SELECT count, window_start FROM rate_limits")) {
      return { first: async () => tables.rate_limits.get(args[0]) || null };
    }
    if (s.startsWith("INSERT INTO rate_limits")) {
      return { run: async () => tables.rate_limits.set(args[0], { key: args[0], count: 1, window_start: args[1] }) };
    }
    if (s.startsWith("UPDATE rate_limits SET count = count + 1")) {
      return { run: async () => { const r = tables.rate_limits.get(args[0]); if (r) r.count++; } };
    }
    if (s.startsWith("SELECT id FROM users WHERE username_lower")) {
      return { first: async () => { for (const u of tables.users.values()) if (u.username_lower === args[0]) return { id: u.id, username: u.username }; return null; } };
    }
    if (s.startsWith("SELECT id, username FROM users WHERE username_lower")) {
      return { first: async () => { for (const u of tables.users.values()) if (u.username_lower === args[0]) return { id: u.id, username: u.username }; return null; } };
    }
    if (s.startsWith("SELECT id, username, password_hash")) {
      return { first: async () => { for (const u of tables.users.values()) if (u.username_lower === args[0]) return u; return null; } };
    }
    if (s.startsWith("INSERT INTO users")) {
      return { run: async () => tables.users.set(args[0], { id: args[0], username: args[1], username_lower: args[2], password_hash: args[3], password_salt: args[4], created_at: args[5], last_login_at: args[6], banned: 0 }) };
    }
    if (s.startsWith("INSERT INTO encrypted_profiles")) {
      return { run: async () => tables.encrypted_profiles.set(args[0], { user_id: args[0], iv: args[1], ciphertext: args[2], updated_at: args[3] }) };
    }
    if (s.startsWith("INSERT INTO public_roster")) {
      return { run: async () => tables.public_roster.set(args[0], { user_id: args[0], username: args[1], username_lower: args[2], tier: args[3], tier_name: args[4], rr: args[5], status: "Online", last_seen: args[6] }) };
    }
    if (s.startsWith("UPDATE users SET last_login_at")) {
      return { run: async () => { const u = tables.users.get(args[1]); if (u) u.last_login_at = args[0]; } };
    }
    if (s.startsWith("UPDATE public_roster SET status")) {
      return { run: async () => { const r = tables.public_roster.get(args[1]); if (r) { r.status = "Online"; r.last_seen = args[0]; } } };
    }
    if (s.startsWith("UPDATE public_roster SET tier")) {
      return { run: async () => { const r = tables.public_roster.get(args[4]); if (r) { r.tier = args[0]; r.tier_name = args[1]; r.rr = args[2]; r.last_seen = args[3]; } } };
    }
    if (s.startsWith("SELECT iv, ciphertext FROM encrypted_profiles")) {
      return { first: async () => tables.encrypted_profiles.get(args[0]) || null };
    }
    if (s.startsWith("UPDATE encrypted_profiles SET iv")) {
      return { run: async () => tables.encrypted_profiles.set(args[3], { user_id: args[3], iv: args[0], ciphertext: args[1], updated_at: args[2] }) };
    }
    if (s.startsWith("SELECT kills, deaths, headshots, score, best_streak FROM idm_scores")) {
      return { first: async () => tables.idm_scores.get(args[0]) || null };
    }
    if (s.startsWith("SELECT user_id, username, kills, deaths, headshots, score, best_streak, updated_at FROM idm_scores")) {
      const sorted = Array.from(tables.idm_scores.values()).sort((a, b) => (b.score - a.score) || (b.kills - a.kills));
      return { all: async () => ({ results: sorted.slice(0, args[0] || 25) }) };
    }
    if (s.startsWith("INSERT INTO idm_scores")) {
      return {
        run: async () => {
          const prev = tables.idm_scores.get(args[0]);
          tables.idm_scores.set(args[0], {
            user_id: args[0],
            username: args[1],
            kills: args[2],
            deaths: args[3],
            headshots: args[4],
            score: args[5],
            best_streak: prev ? Math.max(prev.best_streak, args[6]) : args[6],
            updated_at: args[7],
          });
        },
      };
    }
    if (s.startsWith("INSERT INTO leaderboard_stats")) {
      return {
        run: async () => tables.leaderboard_stats.set(args[0], {
          user_id: args[0], username: args[1], elo: args[2], tier: args[3], tier_name: args[4], rr: args[5],
          wins: args[6] ?? 0, losses: args[7] ?? 0, kills: args[8] ?? 0, deaths: args[9] ?? 0, headshots: args[10] ?? 0, updated_at: args[11] ?? args[6],
        }),
      };
    }
    if (s.startsWith("SELECT user_id, username, elo")) {
      return { all: async () => ({ results: Array.from(tables.leaderboard_stats.values()).sort((a, b) => b.elo - a.elo).slice(0, 100) }) };
    }
    if (s.startsWith("DELETE FROM rooms WHERE code = ?")) {
      return { run: async () => tables.rooms.delete(args[0]) };
    }
    if (s.startsWith("DELETE FROM rooms")) {
      return { run: async () => { for (const [k, v] of tables.rooms.entries()) if (v.updated_at < args[0]) tables.rooms.delete(k); } };
    }
    if (s.startsWith("UPDATE rooms SET players = ?")) {
      return { run: async () => { const r = tables.rooms.get(args[2]); if (r) { r.players = args[0]; r.updated_at = args[1]; } } };
    }
    if (s.startsWith("INSERT INTO rooms")) {
      const isRelay = s.includes("'relay'");
      return {
        run: async () => tables.rooms.set(args[0], {
          code: args[0], host_user_id: args[1], name: args[2], host_name: args[3],
          ip: isRelay ? "relay" : args[4],
          port: isRelay ? 0 : args[5],
          map: args[isRelay ? 4 : 6],
          mode: args[isRelay ? 5 : 7],
          anti_cheat: args[isRelay ? 6 : 8],
          players: isRelay ? 1 : args[9],
          max_players: args[isRelay ? 7 : 10],
          has_password: args[isRelay ? 8 : 11],
          updated_at: args[isRelay ? 9 : 12],
        }),
      };
    }
    if (s.startsWith("SELECT code, name, host_name") && s.includes("WHERE code = ?")) {
      return { first: async () => { const r = tables.rooms.get(args[0]); return r && r.updated_at >= args[1] ? r : null; } };
    }
    if (s.startsWith("SELECT code, name, host_name")) {
      return { all: async () => ({ results: Array.from(tables.rooms.values()) }) };
    }
    if (s.startsWith("INSERT INTO bug_reports")) {
      return { run: async () => tables.bug_reports.set(args[0], { id: args[0], user_id: args[1], username: args[2], category: args[3], message: args[4], meta: args[5], created_at: args[6] }) };
    }
    if (s.startsWith("DELETE FROM site_chat WHERE created_at")) {
      return { run: async () => { for (const [k, v] of tables.site_chat.entries()) if (v.created_at < args[0]) tables.site_chat.delete(k); } };
    }
    if (s.startsWith("DELETE FROM site_chat WHERE id NOT IN")) {
      return {
        run: async () => {
          const sorted = Array.from(tables.site_chat.values()).sort((a, b) => b.created_at - a.created_at).slice(0, 30);
          tables.site_chat.clear();
          for (const m of sorted) tables.site_chat.set(m.id, m);
        },
      };
    }
    if (s.startsWith("INSERT INTO site_chat")) {
      return { run: async () => tables.site_chat.set(args[0], { id: args[0], sender: args[1], text: args[2], created_at: args[3] }) };
    }
    if (s.startsWith("SELECT id, sender, text, created_at FROM site_chat")) {
      const sorted = Array.from(tables.site_chat.values()).sort((a, b) => b.created_at - a.created_at).slice(0, 30);
      return { all: async () => ({ results: sorted }) };
    }
    return { first: async () => null, all: async () => ({ results: [] }), run: async () => {} };
  }

  return {
    tables,
    prepare(sql) {
      return {
        bind(...args) { return runStmt(sql, args); },
        all() { return runStmt(sql, []).all(); },
        first() { return runStmt(sql, []).first(); },
        run() { return runStmt(sql, []).run(); },
      };
    },
    async batch(stmts) { for (const st of stmts) await st.run(); },
  };
}

const ENV = {
  JWT_SECRET: "test-jwt-secret-key-min-32-chars-0123456789",
  DATA_ENCRYPTION_KEY: Buffer.from(crypto.randomBytes(32)).toString("base64url"),
  AUTH_PEPPER: "test-pepper-secret-0123456789abcdef",
  DB: null,
};

test("Username strictness blocks XSS, Turkish chars, symbols, <3 and >16 lengths", () => {
  assert.equal(validateUsername("papiniz").ok, true);
  assert.equal(validateUsername("Blup99").ok, true);
  assert.equal(validateUsername("ab").ok, false);
  assert.equal(validateUsername("a".repeat(17)).ok, false);
  assert.equal(validateUsername("AhmetŞahin").ok, false);
  assert.equal(validateUsername("user_name").ok, false);
  assert.equal(validateUsername("<script>1</script>").ok, false);
  assert.equal(validateUsername("bob' OR '1'='1").ok, false);
  assert.equal(validateUsername("bad user").ok, false);
});

test("Password policy blocks weak passwords and enforces mix", () => {
  assert.equal(validatePassword("12345678", "papiniz").ok, false);
  assert.equal(validatePassword("short1", "papiniz").ok, false);
  assert.equal(validatePassword("papiniz", "papiniz").ok, false);
  assert.equal(validatePassword("onlyletters", "papiniz").ok, false);
  assert.equal(validatePassword("StrongPass99!", "papiniz").ok, true);
});

test("Cloudflare Worker encrypts D1 data, blocks unauthenticated access, and verifies logins", async () => {
  const db = createMockD1();
  const env = { ...ENV, DB: db };

  // Register
  const regReq = new Request("https://api.test/auth/register", {
    method: "POST",
    body: JSON.stringify({ username: "Papiniz01", password: "SuperSecret99!" }),
  });
  const regRes = await handleRequest(regReq, env);
  assert.equal(regRes.status, 201);
  const regJson = await regRes.json();
  assert.equal(regJson.ok, true);
  assert.ok(regJson.token);
  assert.equal(regJson.user.username, "Papiniz01");

  // Confirm stored D1 profile is AES-256-GCM encrypted (no plaintext username/elo leaked in ciphertext)
  const stored = db.tables.encrypted_profiles.get(regJson.user.id);
  assert.ok(stored && stored.iv && stored.ciphertext);
  assert.equal(stored.ciphertext.includes("Papiniz01"), false);
  assert.equal(db.tables.users.get(regJson.user.id).password_hash.includes("SuperSecret"), false);

  // Unauthenticated access rejected
  const unauthRes = await handleRequest(new Request("https://api.test/api/me"), env);
  assert.equal(unauthRes.status, 401);

  // Wrong password rejected
  const badLogin = await handleRequest(new Request("https://api.test/auth/login", {
    method: "POST",
    body: JSON.stringify({ username: "Papiniz01", password: "WrongPassword1!" }),
  }), env);
  assert.equal(badLogin.status, 401);

  // Correct login returns decrypted profile
  const okLogin = await handleRequest(new Request("https://api.test/auth/login", {
    method: "POST",
    body: JSON.stringify({ username: "Papiniz01", password: "SuperSecret99!" }),
  }), env);
  assert.equal(okLogin.status, 200);
  const loginJson = await okLogin.json();
  assert.equal(loginJson.profile.username, "Papiniz01");
  assert.equal(loginJson.profile.elo, 1000);

  // Update match result modifies encrypted ELO
  const matchRes = await handleRequest(new Request("https://api.test/api/match-result", {
    method: "POST",
    headers: { Authorization: `Bearer ${loginJson.token}` },
    body: JSON.stringify({ won: true, mode: "5v5", map: "ascent", kills: 18, deaths: 5, score: "5:2" }),
  }), env);
  assert.equal(matchRes.status, 200);
  const matchJson = await matchRes.json();
  assert.equal(matchJson.profile.wins, 1);
  assert.ok(matchJson.profile.elo > 1000);
});

test("InfiniteDmRoom enforces 10-player cap, 0 bots, 5-min idle/wake lifecycle, 3s spawn protection, and D1 score persistence", async () => {
  const db = createMockD1();
  let fakeNow = 1_000_000;
  const storageMap = new Map();
  let scheduledAlarm = null;
  const sockets = new Set();

  function createMockWsPair() {
    const clientMsgs = [];
    const server = {
      readyState: 1,
      __closed: false,
      __attachment: null,
      serializeAttachment(v) { this.__attachment = structuredClone(v); },
      deserializeAttachment() { return this.__attachment; },
      send(data) { clientMsgs.push(JSON.parse(data)); },
      close() { this.__closed = true; this.readyState = 3; sockets.delete(this); },
    };
    const client = {
      messages: clientMsgs,
      readyState: 1,
      close() { server.__closed = true; server.readyState = 3; sockets.delete(server); },
    };
    return [client, server];
  }

  const origWSP = globalThis.WebSocketPair;
  globalThis.WebSocketPair = class {
    constructor() {
      const [c, s] = createMockWsPair();
      this[0] = c;
      this[1] = s;
    }
  };
  const origResponse = globalThis.Response;
  globalThis.Response = class extends origResponse {
    constructor(body, init) {
      if (init?.status === 101 && init?.webSocket) {
        super(null, { status: 200 });
        this.webSocket = init.webSocket;
        this.statusCode101 = 101;
      } else {
        super(body, init);
      }
    }
  };

  try {
    const ctx = {
      storage: {
        get: async (k) => storageMap.get(k),
        put: async (k, v) => storageMap.set(k, v),
        setAlarm: async (t) => { scheduledAlarm = t; },
      },
      acceptWebSocket: (ws) => { sockets.add(ws); },
      getWebSockets: () => Array.from(sockets),
    };
    const room = new InfiniteDmRoom(ctx, { DB: db, __now: () => fakeNow });

    // Initial state starts idle with 0 players, 0 bots, max 10
    const s0 = await (await room.fetch(new Request("https://idm.internal/status"))).json();
    assert.equal(s0.status, "idle");
    assert.equal(s0.players, 0);
    assert.equal(s0.bots, 0);
    assert.equal(s0.maxPlayers, IDM_MAX_PLAYERS);

    // Wake signal wakes room from idle
    const wakeRes = await (await room.fetch(new Request("https://idm.internal/wake", { method: "POST" }))).json();
    assert.equal(wakeRes.status, "active");
    assert.equal(wakeRes.wokeUp, true);
    assert.equal(wakeRes.wakeCount, 1);

    // Connect 10 real players
    const joined = [];
    for (let i = 1; i <= IDM_MAX_PLAYERS; i++) {
      const req = new Request("https://idm.internal/ws", {
        headers: { Upgrade: "websocket", "X-Blup-User-Id": `u${i}`, "X-Blup-Username": `Player${i}` },
      });
      const res = await room.fetch(req);
      assert.equal(res.statusCode101, 101);
      const serverWs = Array.from(sockets).find((ws) => ws.__attachment?.userId === `u${i}`);
      joined.push({ client: res.webSocket, server: serverWs });
    }

    // 11th player is rejected because maxPlayers == 10
    const eleventh = await room.fetch(new Request("https://idm.internal/ws", {
      headers: { Upgrade: "websocket", "X-Blup-User-Id": "u11", "X-Blup-Username": "Player11" },
    }));
    assert.equal(eleventh.status, 409);

    // Verify 3-second spawn protection blocks damage right after spawn
    await room.webSocketMessage(joined[0].server, JSON.stringify({
      type: "hit",
      targetUserId: "u2",
      damage: 160,
      headshot: true,
    }));
    const blockedMsg = joined[0].client.messages.find((m) => m.type === "hit-blocked");
    assert.ok(blockedMsg);
    assert.equal(blockedMsg.reason, "spawn-protection");
    assert.equal(joined[1].server.__attachment.hp, 100);

    // Check 3-second cooldown + 30s spam mute + 5-min auto reset + content safety
    await room.webSocketMessage(joined[0].server, JSON.stringify({ type: "chat", text: "msg 1" }));
    // Immediate 2nd message triggers 3s cooldown
    await room.webSocketMessage(joined[0].server, JSON.stringify({ type: "chat", text: "too fast" }));
    assert.ok(joined[0].client.messages.find((m) => m.type === "chat-cooldown"));

    for (let m = 2; m <= 3; m++) {
      fakeNow += 3100;
      await room.webSocketMessage(joined[0].server, JSON.stringify({ type: "chat", text: `msg ${m}` }));
    }
    const peerChats = joined[1].client.messages.filter((m) => m.type === "chat");
    assert.equal(peerChats.length, 3);
    // 4th message within 12s (after 3s cooldown) triggers 30s mute
    fakeNow += 3100;
    await room.webSocketMessage(joined[0].server, JSON.stringify({ type: "chat", text: "spam 4" }));
    const muteNotice = joined[0].client.messages.find((m) => m.type === "chat-muted");
    assert.ok(muteNotice && muteNotice.muteRemainingMs >= 29000);
    assert.equal(joined[1].client.messages.filter((m) => m.type === "chat").length, 3);
    // Advance past 30s mute -> chat works again
    fakeNow += 31_000;
    await room.webSocketMessage(joined[0].server, JSON.stringify({ type: "chat", text: "after mute" }));
    assert.equal(joined[1].client.messages.filter((m) => m.type === "chat").length, 4);

    // Advance clock past 3000ms spawn protection -> headshot kill succeeds and persists in D1 idm_scores!
    fakeNow += IDM_SPAWN_PROTECT_MS + 50;
    await room.webSocketMessage(joined[0].server, JSON.stringify({
      type: "hit",
      targetUserId: "u2",
      damage: 160,
      headshot: true,
    }));
    assert.equal(joined[1].server.__attachment.alive, false);
    assert.equal(db.tables.idm_scores.get("u1").kills, 1);
    assert.equal(db.tables.idm_scores.get("u1").headshots, 1);
    assert.equal(db.tables.idm_scores.get("u1").score, 150);
    assert.equal(db.tables.idm_scores.get("u2").deaths, 1);

    // Disconnect all players -> alarm scheduled for +5 minutes (300_000 ms)
    for (const p of joined) {
      await room.webSocketClose(p.server);
    }
    assert.equal(scheduledAlarm, fakeNow + IDM_IDLE_MS);

    // Alarm fires after 5 minutes of 0 players -> room returns to idle while D1 scores stay persisted
    fakeNow += IDM_IDLE_MS;
    await room.alarm();
    const sIdle = await (await room.fetch(new Request("https://idm.internal/status"))).json();
    assert.equal(sIdle.status, "idle");
    assert.equal(sIdle.players, 0);
    assert.equal(db.tables.idm_scores.get("u1").score, 150);
  } finally {
    globalThis.WebSocketPair = origWSP;
    globalThis.Response = origResponse;
  }
});

test("v1 leaderboard, room codes, bug reports, and live site chat sanitize XSS & rate-limit spam", async () => {
  const db = createMockD1();
  const env = { ...ENV, DB: db };

  // Register + create room + join by room code
  const regRes = await handleRequest(new Request("https://api.test/auth/register", {
    method: "POST",
    body: JSON.stringify({ username: "RoomHost1", password: "StrongPass99!" }),
  }), env);
  assert.equal(regRes.status, 201);
  const { token } = await regRes.json();

  const crRes = await handleRequest(new Request("https://api.test/v1/rooms/create", {
    method: "POST",
    headers: { Authorization: `Bearer ${token}` },
    body: JSON.stringify({ name: "TR 5v5 Competitive", map: "ascent", mode: "5v5", antiCheat: true, port: 27015 }),
  }), env);
  assert.equal(crRes.status, 200);
  const crJson = await crRes.json();
  assert.match(crJson.room.code, /^BLUP-[A-Z0-9]{4}$/);

  const jnRes = await handleRequest(new Request("https://api.test/v1/rooms/join", {
    method: "POST",
    body: JSON.stringify({ code: crJson.room.code }),
  }), env);
  assert.equal(jnRes.status, 200);
  const jnJson = await jnRes.json();
  assert.equal(jnJson.room.anti_cheat, 1);

  // Global Top 100 leaderboard
  const lbRes = await handleRequest(new Request("https://api.test/v1/leaderboard"), env);
  assert.equal(lbRes.status, 200);
  const lbJson = await lbRes.json();
  assert.equal(lbJson.players.length, 1);
  assert.equal(lbJson.players[0].username, "RoomHost1");

  // Bug report stored sanitized
  const brRes = await handleRequest(new Request("https://api.test/v1/bug-report", {
    method: "POST",
    body: JSON.stringify({ category: "ui", message: "Test bug <b>tag</b> report!", username: "Tester" }),
  }), env);
  assert.equal(brRes.status, 201);

  // Live site chat: 3s cooldown, XSS strip, safety moderation (doxing/slurs/CSAM), 30s mute, and 5-min auto reset
  let chatNow = 1_800_000_000_000; // exact 5-minute bucket start
  const chatEnv = { ...env, __now: () => chatNow };

  // Pre-send safety checks reject & never insert into D1
  for (const badText of [
    "ev adresi mahalle 05321234567",
    "ip adresi 192.168.1.50",
    "allahini sikeyim",
    "ataturke soveyim amk",
    "child porn link here",
  ]) {
    const blocked = await handleRequest(new Request("https://api.test/v1/chat", {
      method: "POST",
      headers: { "CF-Connecting-IP": "9.9.9.9" },
      body: JSON.stringify({ sender: "BadUser", text: badText }),
    }), chatEnv);
    assert.equal(blocked.status, 400);
    const bJson = await blocked.json();
    assert.equal(bJson.blocked, true);
    chatNow += 5000;
  }
  assert.equal(db.tables.site_chat.size, 0);

  // Cooldown blocks < 3s consecutive message
  const firstOk = await handleRequest(new Request("https://api.test/v1/chat", {
    method: "POST",
    headers: { "CF-Connecting-IP": "1.2.3.4" },
    body: JSON.stringify({ sender: "Test<User>", text: "Merhaba <script>alert(1)</script> #1" }),
  }), chatEnv);
  assert.equal(firstOk.status, 201);
  const firstJson = await firstOk.json();
  assert.ok(!firstJson.message.text.includes("<script>"));
  assert.equal(firstJson.message.sender, "TestUser");

  const cdRes = await handleRequest(new Request("https://api.test/v1/chat", {
    method: "POST",
    headers: { "CF-Connecting-IP": "1.2.3.4" },
    body: JSON.stringify({ sender: "TestUser", text: "too quick" }),
  }), chatEnv);
  assert.equal(cdRes.status, 429);
  assert.equal((await cdRes.json()).cooldown, true);

  for (let i = 2; i <= 3; i++) {
    chatNow += 3100;
    const r = await handleRequest(new Request("https://api.test/v1/chat", {
      method: "POST",
      headers: { "CF-Connecting-IP": "1.2.3.4" },
      body: JSON.stringify({ sender: "TestUser", text: `Clean msg #${i}` }),
    }), chatEnv);
    assert.equal(r.status, 201);
  }
  chatNow += 3100;
  const spamRes = await handleRequest(new Request("https://api.test/v1/chat", {
    method: "POST",
    headers: { "CF-Connecting-IP": "1.2.3.4" },
    body: JSON.stringify({ sender: "TestUser", text: "spam 4" }),
  }), chatEnv);
  assert.equal(spamRes.status, 429);
  const spamJson = await spamRes.json();
  assert.equal(spamJson.muted, true);
  assert.equal(spamJson.remainingSec, 30);

  const histRes = await handleRequest(new Request("https://api.test/v1/chat"), chatEnv);
  assert.equal(histRes.status, 200);
  const histJson = await histRes.json();
  assert.equal(histJson.messages.length, 3);

  // Advance clock across 5-minute reset boundary -> all previous chat messages wipe cleanly!
  chatNow += 300_000;
  const wipedRes = await handleRequest(new Request("https://api.test/v1/chat"), chatEnv);
  assert.equal(wipedRes.status, 200);
  assert.equal((await wipedRes.json()).messages.length, 0);

  // Zero-config Essential-style relay lobby open (works even as guest or signed-in)
  const openRes = await handleRequest(new Request("https://api.test/v1/lobbies/open", {
    method: "POST",
    body: JSON.stringify({ hostName: "KankaHost", name: "Ascent 5v5", map: "ascent", mode: "5v5", antiCheat: true, maxPlayers: 10 }),
  }), env);
  assert.equal(openRes.status, 201);
  const openJson = await openRes.json();
  assert.equal(openJson.room.relay, true);
  assert.match(openJson.room.code, /^BLUP-[A-Z0-9]{4}$/);
  assert.equal(db.tables.rooms.get(openJson.room.code).ip, "relay");
});

test("1v1 HvH Matchmaking: 2 players pair on random map; many concurrent players merge into ONE shared HvH lobby", async () => {
  const db = createMockD1();
  const storageMap = new Map();
  let fakeNow = 2_000_000;
  const doEnv = { ...ENV, DB: db, __now: () => fakeNow };
  const mmRoom = new InfiniteDmRoom({
    storage: {
      get: async (k) => storageMap.get(k),
      put: async (k, v) => { storageMap.set(k, v); },
      setAlarm: async () => {},
    },
    getWebSockets: () => [],
  }, doEnv);
  const env = {
    ...doEnv,
    IDM_ROOM: {
      idFromName: (name) => name,
      get: () => mmRoom,
    },
  };

  // Player 1 queues -> waiting
  const q1 = await handleRequest(new Request("https://api.test/v1/hvh/queue", {
    method: "POST",
    body: JSON.stringify({ username: "DuelA", guestId: "g-a" }),
  }), env);
  const j1 = await q1.json();
  assert.equal(j1.status, "queued");
  assert.equal(j1.queueCount, 1);

  // Player 2 queues -> matched 1v1 HvH on random map with antiCheat=false
  const q2 = await handleRequest(new Request("https://api.test/v1/hvh/queue", {
    method: "POST",
    body: JSON.stringify({ username: "DuelB", guestId: "g-b" }),
  }), env);
  const j2 = await q2.json();
  assert.equal(j2.status, "matched");
  assert.equal(j2.antiCheat, false);
  assert.equal(j2.mode, "1v1_hvh");
  assert.match(j2.arenaId, /^HVH-[A-Z0-9]{4}$/);

  // Player 1 polls status -> receives the exact same arenaId & map
  const p1 = await handleRequest(new Request("https://api.test/v1/hvh/status?userId=g-a"), env);
  const jp1 = await p1.json();
  assert.equal(jp1.status, "matched");
  assert.equal(jp1.arenaId, j2.arenaId);
  assert.equal(jp1.map, j2.map);

  // Players 3, 4, 5 join simultaneously -> ALL merge into the SAME single shared HvH lobby!
  for (const id of ["g-c", "g-d", "g-e"]) {
    const q = await handleRequest(new Request("https://api.test/v1/hvh/queue", {
      method: "POST",
      body: JSON.stringify({ username: "Bulk_" + id, guestId: id }),
    }), env);
    const jq = await q.json();
    assert.equal(jq.status, "matched");
    assert.equal(jq.arenaId, j2.arenaId);
    assert.equal(jq.map, j2.map);
    assert.equal(jq.mode, "hvh_lobby");
    assert.equal(jq.antiCheat, false);
  }
});

test("InfiniteDmRoom lobby relay syncs player look/coords/chat and blocks fly/teleport jumps", async () => {
  const db = createMockD1();
  let fakeNow = 3_000_000;
  const doStorage = new Map();
  const sockets = [];
  const makeMockWs = (userId, username) => ({
    sent: [],
    readyState: 1,
    __closed: false,
    __attachment: {
      userId,
      username,
      peerSlot: sockets.length + 1,
      spawnSlot: sockets.length,
      roomCode: "BLUP-9999",
      x: 0,
      y: 0,
      z: 0,
      yaw: 0,
      pitch: 0,
      weapon: 0,
      look: "jett",
      crouch: false,
      firing: false,
      hp: 100,
      alive: true,
      respawnAt: 0,
      spawnProtectedUntil: 0,
      chatTimestamps: [],
      mutedUntil: 0,
    },
    serializeAttachment(s) { this.__attachment = s; },
    deserializeAttachment() { return this.__attachment; },
    send(wire) { this.sent.push(JSON.parse(wire)); },
    close() { this.__closed = true; this.readyState = 3; },
  });
  const wsA = makeMockWs("u-a", "Alpha");
  const wsB = makeMockWs("u-b", "Beta");
  sockets.push(wsA, wsB);

  const room = new InfiniteDmRoom({
    storage: {
      get: async (k) => doStorage.get(k),
      put: async (k, v) => { doStorage.set(k, v); },
      setAlarm: async () => {},
    },
    getWebSockets: () => sockets,
  }, { ...ENV, DB: db, __now: () => fakeNow });

  // Normal initial position + agent look syncs to both players
  await room.webSocketMessage(wsA, JSON.stringify({
    type: "state", x: 10, y: 1.5, z: -8, yaw: 0.5, pitch: 0.1, weapon: 0, look: "reyna", alive: true,
  }));
  const snapA = wsB.sent.at(-1);
  assert.equal(snapA.type, "snapshot");
  const peerA = snapA.peers.find((p) => p.userId === "u-a");
  assert.equal(peerA.username, "Alpha");
  assert.equal(peerA.look, "reyna");
  assert.equal(peerA.x, 10);
  assert.equal(peerA.y, 1.5);

  // Impossible fly/teleport jump (> 45m outside spawn protection) is ignored cleanly
  await room.webSocketMessage(wsA, JSON.stringify({
    type: "state", x: 200, y: 95, z: 200, yaw: 0, pitch: 0, weapon: 0, alive: true,
  }));
  const snapAfterTp = wsB.sent.at(-1).peers.find((p) => p.userId === "u-a");
  assert.equal(snapAfterTp.x, 10);
  assert.equal(snapAfterTp.y, 1.5);

  // In-lobby chat delivers to both participants
  await room.webSocketMessage(wsA, JSON.stringify({ type: "chat", text: "selam kanka" }));
  const chatB = wsB.sent.find((m) => m.type === "chat");
  assert.equal(chatB.sender, "Alpha");
  assert.equal(chatB.text, "selam kanka");
});
