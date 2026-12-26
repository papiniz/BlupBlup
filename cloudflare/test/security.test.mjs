import test from "node:test";
import assert from "node:assert/strict";
import crypto from "node:crypto";
import { handleRequest, validateUsername, validatePassword } from "../src/index.mjs";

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
