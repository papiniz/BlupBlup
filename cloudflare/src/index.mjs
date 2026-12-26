// BlupBlup Encrypted Cloudflare Worker API (Auth, AES-256-GCM Profiles, Global Ranks, Friends, Servers)
// Security:
// - Strict username allowlist: ^[A-Za-z0-9]{3,16}$ (no Turkish letters, no ASCII symbols, no HTML/XSS)
// - Password hashing: HMAC-SHA256 pepper + PBKDF2-HMAC-SHA256 (100,000 iterations) + 16B random salt
// - Data-at-rest: AES-256-GCM with AAD bound to userId for profile & invite payloads
// - Session Auth: HMAC-SHA256 JWT Bearer tokens (strict verification, constant-time signature check)

const USERNAME_RE = /^[A-Za-z0-9]{3,16}$/;
const PBKDF2_ITERS = 100_000;
const SESSION_TTL_SEC = 60 * 60 * 24 * 14; // 14 days
const WEAK_PASSWORDS = new Set([
  "12345678", "123456789", "1234567890", "password", "password123",
  "qwerty123", "qwertyuiop", "blupblup", "admin123", "letmein123",
]);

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

export function rankFromElo(elo) {
  const safe = Math.max(0, Math.round(Number(elo) || 0));
  let cur = TIERS[0], next = TIERS[1];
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

export function validateUsername(raw) {
  if (typeof raw !== "string") return { ok: false, error: "Username must be a string." };
  if (!USERNAME_RE.test(raw)) {
    return {
      ok: false,
      error: "Username must be 3-16 English alphanumeric characters (A-Z, a-z, 0-9) only.",
    };
  }
  return { ok: true, username: raw, lower: raw.toLowerCase() };
}

export function validatePassword(raw, username = "") {
  if (typeof raw !== "string") return { ok: false, error: "Password must be a string." };
  if (raw.length < 8 || raw.length > 128) {
    return { ok: false, error: "Password must be 8 to 128 characters." };
  }
  const lower = raw.toLowerCase();
  if (WEAK_PASSWORDS.has(lower) || (username && lower === username.toLowerCase())) {
    return { ok: false, error: "Password is too common or matches username." };
  }
  const classes =
    (/[a-z]/.test(raw) ? 1 : 0) +
    (/[A-Z]/.test(raw) ? 1 : 0) +
    (/[0-9]/.test(raw) ? 1 : 0) +
    (/[^A-Za-z0-9]/.test(raw) ? 1 : 0);
  if (classes < 2) {
    return { ok: false, error: "Password must mix at least 2 character types (letters + numbers/symbols)." };
  }
  return { ok: true };
}

export function sanitizeCleanText(raw, maxLen = 40, fallback = "") {
  const cleaned = String(raw || "")
    .replace(/[<>"'&`\\/\x00-\x1F\x7F]/g, "")
    .replace(/\s+/g, " ")
    .trim()
    .slice(0, maxLen);
  return cleaned || fallback;
}

const te = new TextEncoder();
const td = new TextDecoder();

function b64uEncode(bytes) {
  let bin = "";
  const arr = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
  for (let i = 0; i < arr.length; i++) bin += String.fromCharCode(arr[i]);
  return btoa(bin).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
}

function b64uDecode(str) {
  const norm = String(str).replace(/-/g, "+").replace(/_/g, "/");
  const pad = norm.length % 4 === 0 ? "" : "=".repeat(4 - (norm.length % 4));
  const bin = atob(norm + pad);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

function timingSafeEqualBytes(a, b) {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a[i] ^ b[i];
  return diff === 0;
}

async function importHmacKey(secret) {
  return crypto.subtle.importKey(
    "raw",
    te.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign", "verify"]
  );
}

async function importAesKey(secretB64) {
  const raw = b64uDecode(secretB64);
  if (raw.length !== 32) {
    // Derive a deterministic 256-bit key if secret wasn't base64-32
    const hash = await crypto.subtle.digest("SHA-256", te.encode(secretB64));
    return crypto.subtle.importKey("raw", hash, { name: "AES-GCM" }, false, ["encrypt", "decrypt"]);
  }
  return crypto.subtle.importKey("raw", raw, { name: "AES-GCM" }, false, ["encrypt", "decrypt"]);
}

async function hashPassword(password, saltBytes, pepper) {
  const pepKey = await importHmacKey(pepper);
  const pepSig = await crypto.subtle.sign("HMAC", pepKey, te.encode(password));
  const baseKey = await crypto.subtle.importKey("raw", pepSig, { name: "PBKDF2" }, false, ["deriveBits"]);
  const bits = await crypto.subtle.deriveBits(
    { name: "PBKDF2", salt: saltBytes, iterations: PBKDF2_ITERS, hash: "SHA-256" },
    baseKey,
    256
  );
  return new Uint8Array(bits);
}

async function encryptJson(obj, encSecret, aadText) {
  const key = await importAesKey(encSecret);
  const iv = crypto.getRandomValues(new Uint8Array(12));
  const pt = te.encode(JSON.stringify(obj));
  const ct = await crypto.subtle.encrypt(
    { name: "AES-GCM", iv, additionalData: te.encode(aadText) },
    key,
    pt
  );
  return { iv: b64uEncode(iv), ciphertext: b64uEncode(new Uint8Array(ct)) };
}

async function decryptJson(ivB64, ctB64, encSecret, aadText) {
  const key = await importAesKey(encSecret);
  const pt = await crypto.subtle.decrypt(
    { name: "AES-GCM", iv: b64uDecode(ivB64), additionalData: te.encode(aadText) },
    key,
    b64uDecode(ctB64)
  );
  return JSON.parse(td.decode(pt));
}

async function signJwt(payload, jwtSecret) {
  const hdr = b64uEncode(te.encode(JSON.stringify({ alg: "HS256", typ: "JWT" })));
  const bdy = b64uEncode(te.encode(JSON.stringify(payload)));
  const data = `${hdr}.${bdy}`;
  const key = await importHmacKey(jwtSecret);
  const sig = new Uint8Array(await crypto.subtle.sign("HMAC", key, te.encode(data)));
  return `${data}.${b64uEncode(sig)}`;
}

async function verifyJwt(token, jwtSecret) {
  if (typeof token !== "string") return null;
  const parts = token.split(".");
  if (parts.length !== 3) return null;
  const [hdr, bdy, sig] = parts;
  const key = await importHmacKey(jwtSecret);
  const expected = new Uint8Array(await crypto.subtle.sign("HMAC", key, te.encode(`${hdr}.${bdy}`)));
  const got = b64uDecode(sig);
  if (!timingSafeEqualBytes(expected, got)) return null;
  try {
    const payload = JSON.parse(td.decode(b64uDecode(bdy)));
    if (!payload || typeof payload.sub !== "string" || typeof payload.exp !== "number") return null;
    if (Math.floor(Date.now() / 1000) > payload.exp) return null;
    return payload;
  } catch {
    return null;
  }
}

function jsonResp(body, status = 200) {
  return new Response(JSON.stringify(body), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "X-Content-Type-Options": "nosniff",
      "X-Frame-Options": "DENY",
      "Referrer-Policy": "no-referrer",
      "Content-Security-Policy": "default-src 'none'; frame-ancestors 'none'",
      "Cache-Control": "no-store",
    },
  });
}

async function checkRateLimit(db, key, limit, windowMs) {
  const now = Date.now();
  const row = await db.prepare("SELECT count, window_start FROM rate_limits WHERE key = ?").bind(key).first();
  if (!row || now - row.window_start > windowMs) {
    await db
      .prepare("INSERT INTO rate_limits (key, count, window_start) VALUES (?, 1, ?) ON CONFLICT(key) DO UPDATE SET count = 1, window_start = excluded.window_start")
      .bind(key, now)
      .run();
    return true;
  }
  if (row.count >= limit) return false;
  await db.prepare("UPDATE rate_limits SET count = count + 1 WHERE key = ?").bind(key).run();
  return true;
}

async function readJsonBody(request, maxBytes = 64 * 1024) {
  const buf = await request.arrayBuffer();
  if (buf.byteLength > maxBytes) throw new Error("Payload too large");
  if (!buf.byteLength) return {};
  return JSON.parse(td.decode(buf));
}

export async function handleRequest(request, env) {
  const url = new URL(request.url);
  const path = url.pathname;
  const method = request.method.toUpperCase();
  const db = env.DB;
  const ip = request.headers.get("CF-Connecting-IP") || "local";

  if (!env.JWT_SECRET || !env.DATA_ENCRYPTION_KEY || !env.AUTH_PEPPER) {
    return jsonResp({ ok: false, error: "Server secrets not configured." }, 500);
  }

  if (method === "GET" && path === "/health") {
    return jsonResp({ ok: true, service: "blupblup-api", encrypted: true });
  }

  // Register account (strict A-Za-z0-9 3-16 chars, XSS closed, PBKDF2-HMAC-SHA256 + AES-256-GCM profile)
  if (method === "POST" && path === "/auth/register") {
    if (!(await checkRateLimit(db, `reg:${ip}`, 10, 15 * 60_000))) {
      return jsonResp({ ok: false, error: "Too many registration attempts. Try later." }, 429);
    }
    let body;
    try { body = await readJsonBody(request, 8192); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const uCheck = validateUsername(body.username);
    if (!uCheck.ok) return jsonResp({ ok: false, error: uCheck.error }, 400);
    const pCheck = validatePassword(body.password, uCheck.username);
    if (!pCheck.ok) return jsonResp({ ok: false, error: pCheck.error }, 400);

    const exists = await db.prepare("SELECT id FROM users WHERE username_lower = ?").bind(uCheck.lower).first();
    if (exists) return jsonResp({ ok: false, error: "Username is already taken." }, 409);

    const userId = crypto.randomUUID();
    const now = Date.now();
    const salt = crypto.getRandomValues(new Uint8Array(16));
    const pwHash = await hashPassword(body.password, salt, env.AUTH_PEPPER);

    const initialRank = rankFromElo(1000);
    const initialProfile = {
      id: userId,
      username: uCheck.username,
      elo: initialRank.elo,
      tier: initialRank.tier,
      tierName: initialRank.tierName,
      rr: initialRank.rr,
      wins: 0,
      losses: 0,
      kills: 0,
      deaths: 0,
      headshots: 0,
      settingsBackup: null,
      history: [],
    };
    const enc = await encryptJson(initialProfile, env.DATA_ENCRYPTION_KEY, `user:${userId}`);

    await db.batch([
      db.prepare("INSERT INTO users (id, username, username_lower, password_hash, password_salt, created_at, last_login_at, banned) VALUES (?, ?, ?, ?, ?, ?, ?, 0)")
        .bind(userId, uCheck.username, uCheck.lower, b64uEncode(pwHash), b64uEncode(salt), now, now),
      db.prepare("INSERT INTO encrypted_profiles (user_id, iv, ciphertext, updated_at) VALUES (?, ?, ?, ?)")
        .bind(userId, enc.iv, enc.ciphertext, now),
      db.prepare("INSERT INTO public_roster (user_id, username, username_lower, tier, tier_name, rr, status, last_seen) VALUES (?, ?, ?, ?, ?, ?, 'Online', ?)")
        .bind(userId, uCheck.username, uCheck.lower, initialRank.tier, initialRank.tierName, initialRank.rr, now),
    ]);

    const exp = Math.floor(now / 1000) + SESSION_TTL_SEC;
    const token = await signJwt({ sub: userId, usr: uCheck.username, exp }, env.JWT_SECRET);
    return jsonResp({ ok: true, token, user: { id: userId, username: uCheck.username }, profile: initialProfile }, 201);
  }

  // Sign in
  if (method === "POST" && path === "/auth/login") {
    let body;
    try { body = await readJsonBody(request, 8192); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const uCheck = validateUsername(body.username);
    if (!uCheck.ok) return jsonResp({ ok: false, error: "Invalid username or password." }, 401);
    if (!(await checkRateLimit(db, `login:${ip}:${uCheck.lower}`, 12, 15 * 60_000))) {
      return jsonResp({ ok: false, error: "Too many login attempts. Wait 15 minutes." }, 429);
    }
    if (typeof body.password !== "string" || !body.password) {
      return jsonResp({ ok: false, error: "Invalid username or password." }, 401);
    }

    const user = await db
      .prepare("SELECT id, username, password_hash, password_salt, banned FROM users WHERE username_lower = ?")
      .bind(uCheck.lower)
      .first();
    if (!user) return jsonResp({ ok: false, error: "Invalid username or password." }, 401);
    if (user.banned) return jsonResp({ ok: false, error: "Account is suspended." }, 403);

    const candHash = await hashPassword(body.password, b64uDecode(user.password_salt), env.AUTH_PEPPER);
    const storedHash = b64uDecode(user.password_hash);
    if (!timingSafeEqualBytes(candHash, storedHash)) {
      return jsonResp({ ok: false, error: "Invalid username or password." }, 401);
    }

    const now = Date.now();
    await db.prepare("UPDATE users SET last_login_at = ? WHERE id = ?").bind(now, user.id).run();
    await db.prepare("UPDATE public_roster SET status = 'Online', last_seen = ? WHERE user_id = ?").bind(now, user.id).run();

    const row = await db.prepare("SELECT iv, ciphertext FROM encrypted_profiles WHERE user_id = ?").bind(user.id).first();
    const profile = row
      ? await decryptJson(row.iv, row.ciphertext, env.DATA_ENCRYPTION_KEY, `user:${user.id}`)
      : { id: user.id, username: user.username, ...rankFromElo(1000) };

    const exp = Math.floor(now / 1000) + SESSION_TTL_SEC;
    const token = await signJwt({ sub: user.id, usr: user.username, exp }, env.JWT_SECRET);
    return jsonResp({ ok: true, token, user: { id: user.id, username: user.username }, profile });
  }

  // Protected routes below require valid Bearer JWT!
  const authHdr = request.headers.get("Authorization") || "";
  const bearer = authHdr.startsWith("Bearer ") ? authHdr.slice(7).trim() : "";
  const claims = await verifyJwt(bearer, env.JWT_SECRET);
  if (!claims) {
    return jsonResp({ ok: false, error: "Unauthorized. Valid session token required." }, 401);
  }
  const uid = claims.sub;

  if (method === "GET" && path === "/api/me") {
    const row = await db.prepare("SELECT iv, ciphertext FROM encrypted_profiles WHERE user_id = ?").bind(uid).first();
    if (!row) return jsonResp({ ok: false, error: "Profile not found." }, 404);
    const profile = await decryptJson(row.iv, row.ciphertext, env.DATA_ENCRYPTION_KEY, `user:${uid}`);
    await db.prepare("UPDATE public_roster SET status = 'Online', last_seen = ? WHERE user_id = ?").bind(Date.now(), uid).run();
    return jsonResp({ ok: true, profile });
  }

  if (method === "POST" && path === "/api/match-result") {
    let body;
    try { body = await readJsonBody(request, 16 * 1024); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const row = await db.prepare("SELECT iv, ciphertext FROM encrypted_profiles WHERE user_id = ?").bind(uid).first();
    if (!row) return jsonResp({ ok: false, error: "Profile not found." }, 404);
    const profile = await decryptJson(row.iv, row.ciphertext, env.DATA_ENCRYPTION_KEY, `user:${uid}`);
    const won = body.won === true;
    const mode = sanitizeCleanText(body.mode, 20, "5v5");
    const isRanked = mode === "5v5" || mode === "spike" || body.ranked === true;
    const kills = Math.max(0, Math.min(200, Math.round(Number(body.kills) || 0)));
    const deaths = Math.max(0, Math.min(200, Math.round(Number(body.deaths) || 0)));
    const headshots = Math.max(0, Math.min(kills, Math.round(Number(body.headshots) || 0)));
    const delta = isRanked ? (won ? 24 : -17) + Math.min(6, Math.floor(kills / 5)) : 0;

    profile.elo = Math.max(0, Math.min(4000, (profile.elo || 1000) + delta));
    const r = rankFromElo(profile.elo);
    profile.tier = r.tier;
    profile.tierName = r.tierName;
    profile.rr = r.rr;
    if (won) profile.wins = (profile.wins || 0) + 1; else profile.losses = (profile.losses || 0) + 1;
    profile.kills = (profile.kills || 0) + kills;
    profile.deaths = (profile.deaths || 0) + deaths;
    profile.headshots = (profile.headshots || 0) + headshots;
    profile.history = Array.isArray(profile.history) ? profile.history : [];
    profile.history.unshift({
      at: Date.now(),
      mode,
      map: sanitizeCleanText(body.map, 24, "ascent"),
      won,
      score: sanitizeCleanText(body.score, 16, "0:0"),
      kills,
      deaths,
      delta,
    });
    profile.history = profile.history.slice(0, 30);

    const enc = await encryptJson(profile, env.DATA_ENCRYPTION_KEY, `user:${uid}`);
    const now = Date.now();
    await db.batch([
      db.prepare("UPDATE encrypted_profiles SET iv = ?, ciphertext = ?, updated_at = ? WHERE user_id = ?")
        .bind(enc.iv, enc.ciphertext, now, uid),
      db.prepare("UPDATE public_roster SET tier = ?, tier_name = ?, rr = ?, last_seen = ? WHERE user_id = ?")
        .bind(r.tier, r.tierName, r.rr, now, uid),
    ]);
    return jsonResp({ ok: true, profile, delta });
  }

  if (method === "POST" && path === "/api/backup") {
    let body;
    try { body = await readJsonBody(request, 48 * 1024); } catch { return jsonResp({ ok: false, error: "Backup too large." }, 400); }
    const row = await db.prepare("SELECT iv, ciphertext FROM encrypted_profiles WHERE user_id = ?").bind(uid).first();
    if (!row) return jsonResp({ ok: false, error: "Profile not found." }, 404);
    const profile = await decryptJson(row.iv, row.ciphertext, env.DATA_ENCRYPTION_KEY, `user:${uid}`);
    profile.settingsBackup = body.settings && typeof body.settings === "object" ? body.settings : null;
    const enc = await encryptJson(profile, env.DATA_ENCRYPTION_KEY, `user:${uid}`);
    await db.prepare("UPDATE encrypted_profiles SET iv = ?, ciphertext = ?, updated_at = ? WHERE user_id = ?")
      .bind(enc.iv, enc.ciphertext, Date.now(), uid)
      .run();
    return jsonResp({ ok: true });
  }

  if (method === "GET" && path === "/api/friends") {
    const { results: fRows } = await db
      .prepare(`
        SELECT f.status AS fstatus, f.requester_id, r.user_id, r.username, r.tier, r.tier_name, r.rr, r.status, r.last_seen
        FROM friendships f
        JOIN public_roster r ON r.user_id = CASE WHEN f.user_a = ? THEN f.user_b ELSE f.user_a END
        WHERE f.user_a = ? OR f.user_b = ?
      `)
      .bind(uid, uid, uid)
      .all();

    const { results: invRows } = await db
      .prepare("SELECT id, from_user_id, iv, ciphertext, created_at FROM lobby_invites WHERE to_user_id = ? ORDER BY created_at DESC LIMIT 15")
      .bind(uid)
      .all();
    const invites = [];
    for (const inv of invRows || []) {
      try {
        const data = await decryptJson(inv.iv, inv.ciphertext, env.DATA_ENCRYPTION_KEY, `invite:${inv.id}`);
        invites.push({ id: inv.id, ...data, createdAt: inv.created_at });
      } catch {}
    }

    const now = Date.now();
    const friends = (fRows || []).map((r) => ({
      id: r.user_id,
      username: r.username,
      relation: r.fstatus,
      incoming: r.fstatus === "pending" && r.requester_id !== uid,
      tier: r.tier,
      tierName: r.tier_name,
      rr: r.rr,
      status: now - r.last_seen < 90_000 ? r.status : "Offline",
    }));
    return jsonResp({ ok: true, friends, invites });
  }

  if (method === "POST" && path === "/api/friends/add") {
    let body;
    try { body = await readJsonBody(request, 4096); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const targetCheck = validateUsername(body.username);
    if (!targetCheck.ok) return jsonResp({ ok: false, error: targetCheck.error }, 400);
    const target = await db.prepare("SELECT id, username FROM users WHERE username_lower = ?").bind(targetCheck.lower).first();
    if (!target) return jsonResp({ ok: false, error: "Player not found." }, 404);
    if (target.id === uid) return jsonResp({ ok: false, error: "Cannot add yourself." }, 400);

    const [a, b] = uid < target.id ? [uid, target.id] : [target.id, uid];
    await db
      .prepare("INSERT INTO friendships (user_a, user_b, status, requester_id, created_at) VALUES (?, ?, 'accepted', ?, ?) ON CONFLICT(user_a, user_b) DO UPDATE SET status = 'accepted'")
      .bind(a, b, uid, Date.now())
      .run();
    return jsonResp({ ok: true, friend: target.username });
  }

  if (method === "POST" && path === "/api/friends/invite") {
    let body;
    try { body = await readJsonBody(request, 4096); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const targetCheck = validateUsername(body.toUsername);
    if (!targetCheck.ok) return jsonResp({ ok: false, error: targetCheck.error }, 400);
    const target = await db.prepare("SELECT id FROM users WHERE username_lower = ?").bind(targetCheck.lower).first();
    if (!target) return jsonResp({ ok: false, error: "Player not found." }, 404);
    const invId = crypto.randomUUID();
    const payload = {
      from: claims.usr,
      ip: sanitizeCleanText(body.ip, 45, ""),
      port: Math.max(1024, Math.min(65535, Math.round(Number(body.port) || 27015))),
      mode: sanitizeCleanText(body.mode, 16, "5v5"),
      map: sanitizeCleanText(body.map, 20, "ascent"),
    };
    const enc = await encryptJson(payload, env.DATA_ENCRYPTION_KEY, `invite:${invId}`);
    await db
      .prepare("INSERT INTO lobby_invites (id, from_user_id, to_user_id, iv, ciphertext, created_at) VALUES (?, ?, ?, ?, ?, ?)")
      .bind(invId, uid, target.id, enc.iv, enc.ciphertext, Date.now())
      .run();
    return jsonResp({ ok: true, id: invId });
  }

  if (method === "GET" && path === "/api/servers") {
    const cutoff = Date.now() - 35_000;
    await db.prepare("DELETE FROM servers WHERE updated_at < ?").bind(cutoff).run();
    const { results } = await db
      .prepare("SELECT id, name, host_name, ip, port, map, mode, players, max_players, has_password, rank_avg, updated_at FROM servers ORDER BY updated_at DESC LIMIT 64")
      .all();
    return jsonResp({ ok: true, servers: results || [] });
  }

  if (method === "POST" && path === "/api/servers/heartbeat") {
    let body;
    try { body = await readJsonBody(request, 8192); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const port = Math.max(1024, Math.min(65535, Math.round(Number(body.port) || 27015)));
    const srvIp = sanitizeCleanText(body.ip && body.ip !== "0.0.0.0" ? body.ip : ip, 45, ip);
    const id = `${uid}:${port}`;
    await db
      .prepare("INSERT INTO servers (id, host_user_id, name, host_name, ip, port, map, mode, players, max_players, has_password, rank_avg, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(id) DO UPDATE SET name=excluded.name, ip=excluded.ip, map=excluded.map, mode=excluded.mode, players=excluded.players, max_players=excluded.max_players, has_password=excluded.has_password, rank_avg=excluded.rank_avg, updated_at=excluded.updated_at")
      .bind(
        id,
        uid,
        sanitizeCleanText(body.name, 36, `${claims.usr} Server`),
        claims.usr,
        srvIp,
        port,
        sanitizeCleanText(body.map, 20, "ascent"),
        sanitizeCleanText(body.mode, 16, "5v5"),
        Math.max(1, Math.min(16, Math.round(Number(body.players) || 1))),
        Math.max(2, Math.min(16, Math.round(Number(body.maxPlayers) || 10))),
        body.hasPassword ? 1 : 0,
        sanitizeCleanText(body.rankAvg, 16, "Gold"),
        Date.now()
      )
      .run();
    return jsonResp({ ok: true, id });
  }

  return jsonResp({ ok: false, error: "Not found." }, 404);
}

export default {
  fetch(request, env) {
    return handleRequest(request, env);
  },
};
