// BlupBlup Encrypted Cloudflare Worker API (Auth, AES-256-GCM Profiles, Global Ranks, Friends, Servers)
// Security:
// - Strict username allowlist: ^[A-Za-z0-9]{3,16}$ (no Turkish letters, no ASCII symbols, no HTML/XSS)
// - Password hashing: HMAC-SHA256 pepper + PBKDF2-HMAC-SHA256 (100,000 iterations) + 16B random salt
// - Data-at-rest: AES-256-GCM with AAD bound to userId for profile & invite payloads
// - Session Auth: HMAC-SHA256 JWT Bearer tokens (strict verification, constant-time signature check)

const USERNAME_RE = /^[A-Za-z0-9]{3,16}$/;
const PBKDF2_ITERS = 100_000;
const SESSION_TTL_SEC = 60 * 60 * 24 * 14; // 14 days
const CHAT_RESET_MS = 300_000; // 5 minutes
const CHAT_COOLDOWN_MS = 3000; // 3 seconds per message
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

const PROFANE_RE = /\b(sik\w*|amk|aq|oc|o\.c|orospu\w*|pic\w*|yarrak\w*|yarak\w*|kahpe\w*|kaltak\w*|pezevenk\w*|got\w*|fuck\w*|shit\w*|bitch\w*|cunt\w*|whore\w*|dick\w*|suck\w*)\b/;
const RELIGION_RE = /\b(allah\w*|tanri\w*|peygamber\w*|muhammed\w*|kuran\w*|islam\w*|musluman\w*|cami\w*|kilise\w*|incil\w*|tevrat\w*|god|jesus|christ\w*|quran\w*)\b/;
const NATION_RE = /\b(ataturk\w*|turkiye\w*|turkler\w*|turk\b|bayrak\w*|bayrag\w*|vatan\w*|millet\w*|istiklal\w*|cumhuriyet\w*|sehit\w*|asker\w*)\b/;
const CSAM_DIRECT_RE = /\b(csam|loli\w*|shotacon\w*|pedo\w*|cp\s*link|mega\s*cp|kiddie\s*porn\w*|child\s*porn\w*|cocuk\s*porn\w*|cocuk\s*istismar\w*)\b/;
const MINOR_TOKEN_RE = /\b(child\w*|kid\w*|minor\w*|underage|cocuk\w*|kucuk\w*|bebek\w*|18\s*alti|resit\s*olmayan)\b/;
const EXPLICIT_TOKEN_RE = /\b(porn\w*|nude\w*|nsfw|ifsa\w*|seks\w*|sex\w*|sikis\w*|tecavuz\w*)\b/;

function normalizeForSafety(raw) {
  const trMap = { ç: "c", ğ: "g", ı: "i", İ: "i", ö: "o", ş: "s", ü: "u" };
  const folded = String(raw || "")
    .replace(/[çğıİöşüÇĞÖŞÜ]/g, (c) => trMap[c.toLowerCase()] || trMap[c] || c)
    .normalize("NFKD")
    .replace(/[\u0300-\u036f]/g, "")
    .toLowerCase();
  const leet = folded
    .replace(/0/g, "o")
    .replace(/[1!]/g, "i")
    .replace(/3/g, "e")
    .replace(/[@4]/g, "a")
    .replace(/[$5]/g, "s")
    .replace(/7/g, "t");
  return {
    rawLower: folded,
    words: leet.replace(/[^a-z0-9\s]/g, " ").replace(/\s+/g, " ").trim(),
    squashed: leet.replace(/[^a-z0-9]/g, "").replace(/(.)\1{2,}/g, "$1"),
  };
}

function isValidTckn(digits) {
  if (!/^[1-9]\d{10}$/.test(digits)) return false;
  const d = digits.split("").map(Number);
  const odd = d[0] + d[2] + d[4] + d[6] + d[8];
  const even = d[1] + d[3] + d[5] + d[7];
  const d10 = ((odd * 7 - even) % 10 + 10) % 10;
  const d11 = (d.slice(0, 10).reduce((a, b) => a + b, 0)) % 10;
  return d[9] === d10 && d[10] === d11;
}

export function analyzeChatSafety(raw) {
  const text = String(raw || "");
  if (!text.trim()) return { ok: false, category: "empty", error: "Empty message." };
  const { rawLower, words, squashed } = normalizeForSafety(text);

  // 1. Child exploitation / CSAM detector
  if (CSAM_DIRECT_RE.test(words) || (MINOR_TOKEN_RE.test(words) && EXPLICIT_TOKEN_RE.test(words)) || /cocukporn|childporn|cocukistismar/.test(squashed)) {
    return { ok: false, category: "csam", error: "Message blocked by safety filter." };
  }

  // 2. Doxing / PII detector (IPv4, TCKN, IBAN, Card, Email, Phone, Address cues)
  const ipMatch = rawLower.match(/\b(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)\b/);
  const emailMatch = /[a-z0-9._%+-]+@[a-z0-9.-]+\.[a-z]{2,}/.test(rawLower);
  const phoneMatch = /(?:\+?90[\s.-]?)?\b0?5\d{2}[\s.-]?\d{3}[\s.-]?\d{2}[\s.-]?\d{2}\b|\b\d{3}[\s.-]\d{3}[\s.-]\d{4}\b/.test(rawLower);
  const ibanMatch = /\btr\d{2}[\s0-9]{14,26}\b/.test(rawLower.replace(/\s+/g, ""));
  const ssnOrCard = /\b\d{3}-\d{2}-\d{4}\b/.test(rawLower) || /\b(?:\d[\s-]?){13,19}\b/.test(rawLower);
  const elevenDigits = rawLower.match(/\b[1-9]\d{10}\b/g) || [];
  const tcknMatch = elevenDigits.some((d) => isValidTckn(d) || /\b(tc|tckn|kimlik|mernis|sorgu)\b/.test(words));
  const doxCue = /\b(ev adresi|ikametgah|annenin adi|babanin adi|telefon numarasi|mernis|sorgu panel|dox|doxx)\b/.test(words);
  if (ipMatch || emailMatch || phoneMatch || ibanMatch || ssnOrCard || tcknMatch || doxCue) {
    return { ok: false, category: "doxing", error: "Doxing / personal data sharing is prohibited; message blocked." };
  }

  // 3. Religious & National value profanity detector
  if (
    (RELIGION_RE.test(words) && PROFANE_RE.test(words)) ||
    /(allah\w*(sik|amk|aq|oc|orospu|pic|yarrak|fuck)|peygamber\w*(sik|amk|orospu)|kitab\w*(sik|amk)|fuck(god|allah|islam))/.test(squashed)
  ) {
    return { ok: false, category: "religious_slur", error: "Insults toward religious values are blocked and deleted." };
  }
  if (
    (NATION_RE.test(words) && PROFANE_RE.test(words)) ||
    /(ataturk\w*(sik|amk|aq|oc|orospu|pic|yarrak)|turkiye\w*(sik|amk|orospu)|vatan\w*(sik|amk|orospu)|bayrag\w*(sik|amk|orospu))/.test(squashed)
  ) {
    return { ok: false, category: "national_slur", error: "Insults toward national values are blocked and deleted." };
  }

  return { ok: true };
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
      "Access-Control-Allow-Origin": "*",
      "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type, Authorization",
      "X-Content-Type-Options": "nosniff",
      "X-Frame-Options": "DENY",
      "Referrer-Policy": "no-referrer",
      "Content-Security-Policy": "default-src 'none'; frame-ancestors 'none'",
      "Cache-Control": "no-store",
    },
  });
}

async function checkRateLimit(db, key, limit, windowMs, now = Date.now()) {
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
  if (method === "OPTIONS") {
    return new Response(null, {
      status: 204,
      headers: {
        "Access-Control-Allow-Origin": "*",
        "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
        "Access-Control-Allow-Headers": "Content-Type, Authorization",
        "Access-Control-Max-Age": "86400",
      },
    });
  }
  const db = env.DB;
  const ip = request.headers.get("CF-Connecting-IP") || "local";

  if (!env.JWT_SECRET || !env.DATA_ENCRYPTION_KEY || !env.AUTH_PEPPER) {
    return jsonResp({ ok: false, error: "Server secrets not configured." }, 500);
  }

  if (method === "GET" && path === "/health") {
    return jsonResp({ ok: true, service: "blupblup-api", encrypted: true });
  }

  if (method === "GET" && path === "/idm/status") {
    const scores = await fetchIdmLeaderboard(db, 20);
    if (!env.IDM_ROOM) {
      return jsonResp({
        ok: true,
        status: "idle",
        players: 0,
        maxPlayers: IDM_MAX_PLAYERS,
        bots: IDM_BOTS,
        map: IDM_MAP,
        spawnProtectSeconds: IDM_SPAWN_PROTECT_MS / 1000,
        idleAfterMs: IDM_IDLE_MS,
        scores,
      });
    }
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("global-idm-1"));
    const roomRes = await stub.fetch("https://idm.internal/status");
    const roomData = await roomRes.json();
    return jsonResp({ ...roomData, scores });
  }

  if (method === "GET" && path === "/idm/leaderboard") {
    const scores = await fetchIdmLeaderboard(db, 50);
    return jsonResp({ ok: true, scores });
  }

  if (method === "GET" && path === "/idm/ws") {
    if (!env.IDM_ROOM) {
      return jsonResp({ ok: false, error: "Infinite Deathmatch room binding unavailable." }, 503);
    }
    const authHdr = request.headers.get("Authorization") || "";
    const qsToken = url.searchParams.get("token") || "";
    const bearer = authHdr.startsWith("Bearer ") ? authHdr.slice(7).trim() : qsToken.trim();
    const claims = await verifyJwt(bearer, env.JWT_SECRET);
    if (!claims) {
      return jsonResp({ ok: false, error: "Unauthorized. Valid session token required." }, 401);
    }
    const user = await db.prepare("SELECT id, username, banned FROM users WHERE id = ?").bind(claims.sub).first();
    if (!user || user.banned) {
      return jsonResp({ ok: false, error: "Account not active." }, 403);
    }
    const headers = new Headers(request.headers);
    headers.set("X-Blup-User-Id", user.id);
    headers.set("X-Blup-Username", user.username);
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("global-idm-1"));
    return stub.fetch(new Request("https://idm.internal/ws", { method: "GET", headers }));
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
      db.prepare("INSERT INTO leaderboard_stats (user_id, username, elo, tier, tier_name, rr, wins, losses, kills, deaths, headshots, updated_at) VALUES (?, ?, ?, ?, ?, ?, 0, 0, 0, 0, 0, ?) ON CONFLICT(user_id) DO NOTHING")
        .bind(userId, uCheck.username, initialRank.elo, initialRank.tier, initialRank.tierName, initialRank.rr, now),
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

  if (method === "GET" && path === "/v1/leaderboard") {
    let players = [];
    try {
      const { results } = await db
        .prepare("SELECT user_id, username, elo, tier, tier_name, rr, wins, losses, kills, deaths, headshots, updated_at FROM leaderboard_stats ORDER BY elo DESC, wins DESC, kills DESC LIMIT 100")
        .all();
      players = results || [];
    } catch {}
    if (!players.length) {
      try {
        const { results } = await db
          .prepare("SELECT user_id, username, tier, tier_name, rr, last_seen AS updated_at FROM public_roster ORDER BY tier DESC, rr DESC, last_seen DESC LIMIT 100")
          .all();
        players = (results || []).map((r) => ({ ...r, elo: 1000 + Math.max(0, (r.tier || 4) - 4) * 300 + (r.rr || 0), wins: 0, losses: 0, kills: 0, deaths: 0, headshots: 0 }));
      } catch {}
    }
    return jsonResp({ ok: true, players });
  }

  if (method === "GET" && path === "/v1/rooms") {
    const cutoff = Date.now() - 300_000;
    try {
      await db.prepare("DELETE FROM rooms WHERE updated_at < ?").bind(cutoff).run();
      const { results } = await db
        .prepare("SELECT code, name, host_name, ip, port, map, mode, anti_cheat, players, max_players, has_password, updated_at FROM rooms ORDER BY updated_at DESC LIMIT 64")
        .all();
      return jsonResp({ ok: true, rooms: results || [] });
    } catch {
      return jsonResp({ ok: true, rooms: [] });
    }
  }

  if (method === "POST" && path === "/v1/rooms/join") {
    let body;
    try { body = await readJsonBody(request, 2048); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const rawCode = String(body.code || "").trim().toUpperCase().replace(/[^A-Z0-9-]/g, "");
    const cleanCode = rawCode.startsWith("BLUP-") ? rawCode : (rawCode.length === 4 ? `BLUP-${rawCode}` : rawCode);
    if (!/^BLUP-[A-Z0-9]{4}$/.test(cleanCode)) {
      return jsonResp({ ok: false, error: "Room code must look like BLUP-XXXX." }, 400);
    }
    const cutoff = Date.now() - 300_000;
    const room = await db
      .prepare("SELECT code, name, host_name, ip, port, map, mode, anti_cheat, players, max_players, has_password, updated_at FROM rooms WHERE code = ? AND updated_at >= ?")
      .bind(cleanCode, cutoff)
      .first();
    if (!room) return jsonResp({ ok: false, error: "Room not found or expired." }, 404);
    return jsonResp({ ok: true, room });
  }

  if (method === "POST" && path === "/v1/bug-report") {
    if (!(await checkRateLimit(db, `bug:${ip}`, 10, 15 * 60_000))) {
      return jsonResp({ ok: false, error: "Too many bug reports. Wait a few minutes." }, 429);
    }
    let body;
    try { body = await readJsonBody(request, 16 * 1024); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const message = sanitizeCleanText(body.message, 800, "");
    if (message.length < 5) return jsonResp({ ok: false, error: "Describe the issue (min 5 characters)." }, 400);
    const category = sanitizeCleanText(body.category, 32, "general");
    const username = sanitizeCleanText(body.username, 16, "Guest");
    const meta = sanitizeCleanText(typeof body.meta === "string" ? body.meta : JSON.stringify(body.meta || {}), 600, "{}");
    const reportId = crypto.randomUUID();
    await db
      .prepare("INSERT INTO bug_reports (id, user_id, username, category, message, meta, created_at) VALUES (?, ?, ?, ?, ?, ?, ?)")
      .bind(reportId, sanitizeCleanText(body.userId, 64, ""), username, category, message, meta, Date.now())
      .run();
    return jsonResp({ ok: true, id: reportId }, 201);
  }

  if (method === "GET" && path === "/v1/chat") {
    const now = typeof env?.__now === "function" ? env.__now() : Date.now();
    const bucketStart = Math.floor(now / CHAT_RESET_MS) * CHAT_RESET_MS;
    const nextResetAt = bucketStart + CHAT_RESET_MS;
    try {
      await db.prepare("DELETE FROM site_chat WHERE created_at < ?").bind(bucketStart).run();
      const { results } = await db
        .prepare("SELECT id, sender, text, created_at FROM site_chat ORDER BY created_at DESC LIMIT 30")
        .all();
      return jsonResp({ ok: true, messages: (results || []).reverse(), resetAt: bucketStart, nextResetAt });
    } catch {
      return jsonResp({ ok: true, messages: [], resetAt: bucketStart, nextResetAt });
    }
  }

  if (method === "POST" && path === "/v1/chat") {
    const now = typeof env?.__now === "function" ? env.__now() : Date.now();
    const bucketStart = Math.floor(now / CHAT_RESET_MS) * CHAT_RESET_MS;
    const nextResetAt = bucketStart + CHAT_RESET_MS;

    const muteRow = await db.prepare("SELECT count, window_start FROM rate_limits WHERE key = ?").bind(`chatmute:${ip}`).first();
    if (muteRow && now - muteRow.window_start < 30_000) {
      const rem = Math.ceil((30_000 - (now - muteRow.window_start)) / 1000);
      return jsonResp({ ok: false, muted: true, remainingSec: rem, error: `Spam mute active (${rem}s left).` }, 429);
    }
    const cdRow = await db.prepare("SELECT count, window_start FROM rate_limits WHERE key = ?").bind(`chatcd:${ip}`).first();
    if (cdRow && now - cdRow.window_start < CHAT_COOLDOWN_MS) {
      const retryAfterMs = CHAT_COOLDOWN_MS - (now - cdRow.window_start);
      const sec = Math.max(1, Math.ceil(retryAfterMs / 1000));
      return jsonResp({ ok: false, cooldown: true, retryAfterMs, error: `Cooldown active (${sec}s).` }, 429);
    }
    if (!(await checkRateLimit(db, `chat:${ip}`, 3, 12_000, now))) {
      await db
        .prepare("INSERT INTO rate_limits (key, count, window_start) VALUES (?, 1, ?) ON CONFLICT(key) DO UPDATE SET count = 1, window_start = excluded.window_start")
        .bind(`chatmute:${ip}`, now)
        .run();
      return jsonResp({ ok: false, muted: true, remainingSec: 30, error: "Too fast! Muted for 30s." }, 429);
    }
    let body;
    try { body = await readJsonBody(request, 4096); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const senderRaw = String(body.sender || "").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16);
    const sender = senderRaw.length >= 2 ? senderRaw : "Guest";
    const text = sanitizeCleanText(body.text, 220, "");
    if (!text) return jsonResp({ ok: false, error: "Empty message." }, 400);

    // Pre-send content safety check (deleted/blocked before DB storage or broadcast)
    const safety = analyzeChatSafety(text);
    if (!safety.ok) {
      return jsonResp({ ok: false, blocked: true, deleted: true, category: safety.category, error: safety.error }, 400);
    }

    await db
      .prepare("INSERT INTO rate_limits (key, count, window_start) VALUES (?, 1, ?) ON CONFLICT(key) DO UPDATE SET count = 1, window_start = excluded.window_start")
      .bind(`chatcd:${ip}`, now)
      .run();

    await db.prepare("DELETE FROM site_chat WHERE created_at < ?").bind(bucketStart).run();
    const msgObj = { id: crypto.randomUUID(), sender, text, created_at: now };
    await db
      .prepare("INSERT INTO site_chat (id, sender, text, created_at) VALUES (?, ?, ?, ?)")
      .bind(msgObj.id, msgObj.sender, msgObj.text, msgObj.created_at)
      .run();
    try {
      await db
        .prepare("DELETE FROM site_chat WHERE id NOT IN (SELECT id FROM site_chat ORDER BY created_at DESC LIMIT 30)")
        .run();
    } catch {}
    if (env.IDM_ROOM) {
      try {
        const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("site-live-chat"));
        await stub.fetch("https://idm.internal/site-chat/broadcast", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ type: "chat", message: msgObj, resetAt: bucketStart, nextResetAt }),
        });
      } catch {}
    }
    return jsonResp({ ok: true, message: msgObj, resetAt: bucketStart, nextResetAt }, 201);
  }

  if (method === "GET" && path === "/v1/chat/ws") {
    if (!env.IDM_ROOM) return jsonResp({ ok: false, error: "Live chat unavailable." }, 503);
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("site-live-chat"));
    return stub.fetch(new Request("https://idm.internal/site-chat/ws", { method: "GET", headers: request.headers }));
  }

  if (method === "GET" && path === "/v1/hvh/status") {
    if (!env.IDM_ROOM) return jsonResp({ ok: false, error: "Matchmaking unavailable." }, 503);
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("hvh-matchmaker"));
    const userId = url.searchParams.get("userId") || "";
    return stub.fetch(new Request(`https://idm.internal/hvh/status?userId=${encodeURIComponent(userId)}`, { method: "GET" }));
  }

  if (method === "POST" && path === "/v1/hvh/queue") {
    if (!env.IDM_ROOM) return jsonResp({ ok: false, error: "Matchmaking unavailable." }, 503);
    let body = {};
    try { body = await readJsonBody(request, 4096); } catch {}
    const authHdr = request.headers.get("Authorization") || "";
    const bearer = authHdr.startsWith("Bearer ") ? authHdr.slice(7).trim() : "";
    const claims = bearer ? await verifyJwt(bearer, env.JWT_SECRET) : null;
    const username = claims?.usr || sanitizeCleanText(String(body.username || "Player").replace(/[^A-Za-z0-9_-]/g, ""), 16, "Player");
    const userId = claims?.sub || sanitizeCleanText(String(body.guestId || ""), 48, "") || `guest:${username.toLowerCase()}:${crypto.randomUUID().slice(0, 8)}`;
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("hvh-matchmaker"));
    return stub.fetch(new Request("https://idm.internal/hvh/queue", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ userId, username }),
    }));
  }

  if ((method === "DELETE" || method === "POST") && path === "/v1/hvh/leave") {
    if (!env.IDM_ROOM) return jsonResp({ ok: true });
    let body = {};
    try { body = await readJsonBody(request, 2048); } catch {}
    const authHdr = request.headers.get("Authorization") || "";
    const bearer = authHdr.startsWith("Bearer ") ? authHdr.slice(7).trim() : "";
    const claims = bearer ? await verifyJwt(bearer, env.JWT_SECRET) : null;
    const userId = claims?.sub || sanitizeCleanText(String(body.userId || ""), 48, "");
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("hvh-matchmaker"));
    return stub.fetch(new Request("https://idm.internal/hvh/leave", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ userId }),
    }));
  }

  if (method === "GET" && path === "/v1/hvh/ws") {
    if (!env.IDM_ROOM) return jsonResp({ ok: false, error: "HvH relay unavailable." }, 503);
    const arenaId = sanitizeCleanText(String(url.searchParams.get("arena") || ""), 36, "");
    const mapId = sanitizeCleanText(String(url.searchParams.get("map") || "ascent"), 20, "ascent");
    if (!/^HVH-[A-Z0-9]{4,12}$/i.test(arenaId)) {
      return jsonResp({ ok: false, error: "Invalid HvH arena ID." }, 400);
    }
    const qsToken = url.searchParams.get("token") || "";
    const claims = qsToken ? await verifyJwt(qsToken.trim(), env.JWT_SECRET) : null;
    let userId = claims?.sub || "";
    let username = claims?.usr || "";
    if (!userId) {
      const cleanNick = String(url.searchParams.get("name") || "").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16);
      if (cleanNick.length < 2) return jsonResp({ ok: false, error: "Nickname required." }, 400);
      username = cleanNick;
      userId = `guest:${cleanNick.toLowerCase()}:${crypto.randomUUID().slice(0, 8)}`;
    }
    const headers = new Headers(request.headers);
    headers.set("X-Blup-User-Id", userId);
    headers.set("X-Blup-Username", username);
    headers.set("X-Blup-Room-Code", arenaId.toUpperCase());
    headers.set("X-Blup-Room-Map", mapId);
    headers.set("X-Blup-Room-Max", "16");
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName(`hvh:${arenaId.toUpperCase()}`));
    return stub.fetch(new Request("https://idm.internal/ws", { method: "GET", headers }));
  }

  // Zero-config Minecraft-Essential-style Lobby Relay (no dedicated server or port-forwarding required)
  if (method === "POST" && path === "/v1/lobbies/open") {
    if (!(await checkRateLimit(db, `lobbyopen:${ip}`, 15, 10 * 60_000))) {
      return jsonResp({ ok: false, error: "Too many lobbies created. Wait a moment." }, 429);
    }
    let body;
    try { body = await readJsonBody(request, 8192); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const authHdr = request.headers.get("Authorization") || "";
    const bearer = authHdr.startsWith("Bearer ") ? authHdr.slice(7).trim() : "";
    const claims = bearer ? await verifyJwt(bearer, env.JWT_SECRET) : null;
    const hostName = claims?.usr || sanitizeCleanText(String(body.hostName || "Player").replace(/[^A-Za-z0-9_-]/g, ""), 16, "Player");
    const hostUserId = claims?.sub || `guest:${hostName.toLowerCase()}`;
    const alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    let code = String(body.code || "").trim().toUpperCase();
    if (!/^BLUP-[A-Z0-9]{4}$/.test(code)) {
      const rnd = crypto.getRandomValues(new Uint8Array(4));
      code = "BLUP-" + Array.from(rnd, (x) => alphabet[x % alphabet.length]).join("");
    }
    const name = sanitizeCleanText(body.name, 36, `${hostName} Lobby`);
    const map = sanitizeCleanText(body.map, 20, "ascent");
    const mode = sanitizeCleanText(body.mode, 16, "5v5");
    const maxPlayers = Math.max(2, Math.min(10, Math.round(Number(body.maxPlayers) || 10)));
    const antiCheat = body.antiCheat === false ? 0 : 1;
    const now = Date.now();
    await db
      .prepare("INSERT INTO rooms (code, host_user_id, name, host_name, ip, port, map, mode, anti_cheat, players, max_players, has_password, updated_at) VALUES (?, ?, ?, ?, 'relay', 0, ?, ?, ?, 1, ?, ?, ?) ON CONFLICT(code) DO UPDATE SET name=excluded.name, map=excluded.map, mode=excluded.mode, anti_cheat=excluded.anti_cheat, max_players=excluded.max_players, updated_at=excluded.updated_at WHERE rooms.host_user_id=excluded.host_user_id")
      .bind(code, hostUserId, name, hostName, map, mode, antiCheat, maxPlayers, body.hasPassword ? 1 : 0, now)
      .run();
    return jsonResp({ ok: true, room: { code, name, hostName, map, mode, antiCheat: !!antiCheat, maxPlayers, relay: true } }, 201);
  }

  if (method === "GET" && path === "/v1/lobbies/ws") {
    if (!env.IDM_ROOM) return jsonResp({ ok: false, error: "Lobby relay unavailable." }, 503);
    const rawCode = String(url.searchParams.get("code") || "").trim().toUpperCase();
    if (!/^BLUP-[A-Z0-9]{4}$/.test(rawCode)) {
      return jsonResp({ ok: false, error: "Invalid lobby code." }, 400);
    }
    const cutoff = Date.now() - 600_000;
    const room = await db
      .prepare("SELECT code, name, host_name, map, mode, anti_cheat, max_players, updated_at FROM rooms WHERE code = ? AND updated_at >= ?")
      .bind(rawCode, cutoff)
      .first();
    if (!room) return jsonResp({ ok: false, error: "Lobby not found or expired." }, 404);

    const qsToken = url.searchParams.get("token") || "";
    const claims = qsToken ? await verifyJwt(qsToken.trim(), env.JWT_SECRET) : null;
    let userId = claims?.sub || "";
    let username = claims?.usr || "";
    if (!userId) {
      const cleanNick = String(url.searchParams.get("name") || "").replace(/[^A-Za-z0-9_-]/g, "").slice(0, 16);
      if (cleanNick.length < 2) return jsonResp({ ok: false, error: "Nickname required." }, 400);
      username = cleanNick;
      userId = `guest:${cleanNick.toLowerCase()}:${crypto.randomUUID().slice(0, 8)}`;
    }
    const headers = new Headers(request.headers);
    headers.set("X-Blup-User-Id", userId);
    headers.set("X-Blup-Username", username);
    headers.set("X-Blup-Room-Code", room.code);
    headers.set("X-Blup-Room-Map", room.map || "ascent");
    headers.set("X-Blup-Room-Max", String(room.max_players || 10));
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName(`lobby:${room.code}`));
    return stub.fetch(new Request("https://idm.internal/ws", { method: "GET", headers }));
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
      db.prepare("INSERT INTO leaderboard_stats (user_id, username, elo, tier, tier_name, rr, wins, losses, kills, deaths, headshots, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(user_id) DO UPDATE SET username=excluded.username, elo=excluded.elo, tier=excluded.tier, tier_name=excluded.tier_name, rr=excluded.rr, wins=excluded.wins, losses=excluded.losses, kills=excluded.kills, deaths=excluded.deaths, headshots=excluded.headshots, updated_at=excluded.updated_at")
        .bind(uid, profile.username || claims.usr || "Player", profile.elo, r.tier, r.tierName, r.rr, profile.wins || 0, profile.losses || 0, profile.kills || 0, profile.deaths || 0, profile.headshots || 0, now),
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

  if (method === "POST" && path === "/v1/rooms/create") {
    let body;
    try { body = await readJsonBody(request, 8192); } catch { return jsonResp({ ok: false, error: "Invalid JSON." }, 400); }
    const port = Math.max(1024, Math.min(65535, Math.round(Number(body.port) || 27015)));
    const srvIp = sanitizeCleanText(body.ip && body.ip !== "0.0.0.0" ? body.ip : ip, 45, ip);
    let code = String(body.code || "").trim().toUpperCase();
    if (!/^BLUP-[A-Z0-9]{4}$/.test(code)) {
      const alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
      const rnd = crypto.getRandomValues(new Uint8Array(4));
      code = "BLUP-" + Array.from(rnd, (x) => alphabet[x % alphabet.length]).join("");
    }
    const now = Date.now();
    await db
      .prepare("INSERT INTO rooms (code, host_user_id, name, host_name, ip, port, map, mode, anti_cheat, players, max_players, has_password, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(code) DO UPDATE SET name=excluded.name, ip=excluded.ip, port=excluded.port, map=excluded.map, mode=excluded.mode, anti_cheat=excluded.anti_cheat, players=excluded.players, max_players=excluded.max_players, has_password=excluded.has_password, updated_at=excluded.updated_at WHERE rooms.host_user_id=excluded.host_user_id")
      .bind(
        code,
        uid,
        sanitizeCleanText(body.name, 36, `${claims.usr} Arena`),
        claims.usr || "Host",
        srvIp,
        port,
        sanitizeCleanText(body.map, 20, "ascent"),
        sanitizeCleanText(body.mode, 16, "5v5"),
        body.antiCheat ? 1 : 0,
        Math.max(1, Math.min(16, Math.round(Number(body.players) || 1))),
        Math.max(2, Math.min(16, Math.round(Number(body.maxPlayers) || 10))),
        body.hasPassword ? 1 : 0,
        now
      )
      .run();
    return jsonResp({ ok: true, room: { code, ip: srvIp, port, antiCheat: !!body.antiCheat } });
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

  if (method === "POST" && path === "/idm/wake") {
    if (!env.IDM_ROOM) {
      return jsonResp({ ok: false, error: "Infinite Deathmatch room binding unavailable." }, 503);
    }
    const stub = env.IDM_ROOM.get(env.IDM_ROOM.idFromName("global-idm-1"));
    const roomRes = await stub.fetch("https://idm.internal/wake", {
      method: "POST",
      headers: { "X-Blup-User-Id": uid, "X-Blup-Username": claims.usr || "Player" },
    });
    const roomData = await roomRes.json();
    const scores = await fetchIdmLeaderboard(db, 20);
    return jsonResp({ ...roomData, scores }, roomRes.status);
  }

  return jsonResp({ ok: false, error: "Not found." }, 404);
}

export const IDM_MAX_PLAYERS = 10;
export const IDM_BOTS = 0;
export const IDM_IDLE_MS = 300_000; // 5 minutes idle before auto-sleep
export const IDM_SPAWN_PROTECT_MS = 3000; // 3 seconds spawn protection
export const IDM_RESPAWN_MS = 2000;
export const IDM_MAP = "ascent";

async function fetchIdmLeaderboard(db, limit = 25) {
  if (!db) return [];
  const { results } = await db
    .prepare(
      "SELECT user_id, username, kills, deaths, headshots, score, best_streak, updated_at FROM idm_scores ORDER BY score DESC, kills DESC, updated_at DESC LIMIT ?"
    )
    .bind(Math.max(1, Math.min(50, limit)))
    .all();
  return results || [];
}

async function upsertIdmScore(db, player, now = Date.now()) {
  if (!db || !player?.userId) return;
  await db
    .prepare(
      `INSERT INTO idm_scores (user_id, username, kills, deaths, headshots, score, best_streak, updated_at)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?)
       ON CONFLICT(user_id) DO UPDATE SET
         username = excluded.username,
         kills = excluded.kills,
         deaths = excluded.deaths,
         headshots = excluded.headshots,
         score = excluded.score,
         best_streak = MAX(idm_scores.best_streak, excluded.best_streak),
         updated_at = excluded.updated_at`
    )
    .bind(
      player.userId,
      sanitizeCleanText(player.username, 16, "Player"),
      Math.max(0, Math.round(player.kills || 0)),
      Math.max(0, Math.round(player.deaths || 0)),
      Math.max(0, Math.round(player.headshots || 0)),
      Math.max(0, Math.round(player.score || 0)),
      Math.max(0, Math.round(player.bestStreak || 0)),
      now
    )
    .run();
}

export class InfiniteDmRoom {
  constructor(ctx, env) {
    this.ctx = ctx;
    this.env = env;
    this.metaCache = null;
    this.spawnCounter = 0;
  }

  _now() {
    return typeof this.env?.__now === "function" ? this.env.__now() : Date.now();
  }

  async _loadMeta() {
    if (this.metaCache) return this.metaCache;
    const saved = (await this.ctx.storage.get("roomMeta")) || null;
    const now = this._now();
    this.metaCache = saved || {
      status: "idle",
      lastActiveAt: now - IDM_IDLE_MS,
      wakeCount: 0,
      map: IDM_MAP,
    };
    return this.metaCache;
  }

  async _saveMeta(meta) {
    this.metaCache = meta;
    await this.ctx.storage.put("roomMeta", meta);
  }

  _readPlayer(ws) {
    try {
      return typeof ws.deserializeAttachment === "function" ? ws.deserializeAttachment() : ws.__attachment || null;
    } catch {
      return ws.__attachment || null;
    }
  }

  _writePlayer(ws, state) {
    ws.__attachment = state;
    if (typeof ws.serializeAttachment === "function") {
      try {
        ws.serializeAttachment(state);
      } catch {}
    }
  }

  _activePlayers() {
    const sockets = this.ctx.getWebSockets();
    const list = [];
    for (const ws of sockets) {
      if (ws.__closed || ws.readyState === 3 || ws.readyState === 2) continue;
      const p = this._readPlayer(ws);
      if (p && p.userId) list.push({ ws, state: p });
    }
    return list;
  }

  async _wakeRoom(now) {
    const meta = await this._loadMeta();
    const wasIdle = meta.status === "idle" || (this._activePlayers().length === 0 && now - meta.lastActiveAt >= IDM_IDLE_MS);
    meta.status = "active";
    meta.lastActiveAt = now;
    if (wasIdle) meta.wakeCount = (meta.wakeCount || 0) + 1;
    await this._saveMeta(meta);
    if (typeof this.ctx.storage.setAlarm === "function") {
      await this.ctx.storage.setAlarm(now + IDM_IDLE_MS);
    }
    return { meta, wokeUp: wasIdle };
  }

  _buildSnapshot(now, active) {
    return {
      type: "snapshot",
      status: "active",
      map: this.metaCache?.map || IDM_MAP,
      bots: IDM_BOTS,
      maxPlayers: this.metaCache?.maxPlayers || IDM_MAX_PLAYERS,
      spawnProtectMs: IDM_SPAWN_PROTECT_MS,
      serverTime: now,
      peers: active.map(({ state: p }) => ({
        userId: p.userId,
        username: p.username,
        peerSlot: p.peerSlot,
        x: p.x || 0,
        y: p.y || 0,
        z: p.z || 0,
        yaw: p.yaw || 0,
        pitch: p.pitch || 0,
        weapon: p.weapon || 0,
        look: p.look || "jett",
        crouch: !!p.crouch,
        firing: !!p.firing,
        hp: p.hp,
        alive: p.alive,
        spawnProtected: p.alive && now < (p.spawnProtectedUntil || 0),
        spawnProtectMs: p.alive ? Math.max(0, Math.round((p.spawnProtectedUntil || 0) - now)) : 0,
        kills: p.kills || 0,
        deaths: p.deaths || 0,
        headshots: p.headshots || 0,
        score: p.score || 0,
        streak: p.streak || 0,
        bestStreak: p.bestStreak || 0,
      })),
    };
  }

  _broadcast(payload, exceptUserId = null) {
    const wire = JSON.stringify(payload);
    for (const { ws, state } of this._activePlayers()) {
      if (exceptUserId && state.userId === exceptUserId) continue;
      try {
        ws.send(wire);
      } catch {}
    }
  }

  _send(ws, payload) {
    try {
      ws.send(JSON.stringify(payload));
    } catch {}
  }

  async _loadPersistentStats(userId) {
    if (!this.env?.DB) return null;
    try {
      return await this.env.DB
        .prepare("SELECT kills, deaths, headshots, score, best_streak FROM idm_scores WHERE user_id = ?")
        .bind(userId)
        .first();
    } catch {
      return null;
    }
  }

  async fetch(request) {
    const url = new URL(request.url);
    if (url.pathname === "/site-chat/ws") {
      const upgrade = (request.headers.get("Upgrade") || "").toLowerCase();
      if (upgrade !== "websocket") return jsonResp({ ok: false, error: "Expected WebSocket upgrade." }, 426);
      const pair = new WebSocketPair();
      const [client, server] = Object.values(pair);
      if (typeof this.ctx.acceptWebSocket === "function") this.ctx.acceptWebSocket(server);
      else server.accept?.();
      this._writePlayer(server, { siteChat: true });
      this._send(server, { type: "site-chat-ready" });
      return new Response(null, { status: 101, webSocket: client });
    }
    if (url.pathname === "/site-chat/broadcast") {
      let payload = null;
      try { payload = await request.json(); } catch {}
      if (payload) {
        const wire = JSON.stringify(payload);
        for (const ws of this.ctx.getWebSockets()) {
          if (ws.__closed || ws.readyState === 3 || ws.readyState === 2) continue;
          const att = this._readPlayer(ws);
          if (att && att.siteChat) {
            try { ws.send(wire); } catch {}
          }
        }
      }
      return jsonResp({ ok: true });
    }

    const now = this._now();
    if (url.pathname.startsWith("/hvh/")) {
      const MM_MAPS = ["ascent", "duality", "triad", "bonsai", "port", "jam", "pitt", "juliett", "canyon", "infinity", "rook", "plummet"];
      const st = (await this.ctx.storage.get("hvhMm")) || { waiting: [], arena: null };
      const QUEUE_TTL = 25_000;
      const WAVE_TTL = 22_000;
      st.waiting = (st.waiting || []).filter((w) => w && w.userId && now - (w.seenAt || 0) < QUEUE_TTL);
      if (st.arena && now > (st.arena.expiresAt || 0)) {
        st.arena = null;
      }

      if (url.pathname === "/hvh/queue" && request.method === "POST") {
        let body = {};
        try { body = await request.json(); } catch {}
        const uid = String(body.userId || "").trim();
        const uname = sanitizeCleanText(body.username, 16, "Player");
        if (!uid) return jsonResp({ ok: false, error: "Missing userId" }, 400);

        // If a shared wave arena was opened in the last 22s and has room, keep merging concurrent queuers into the same single lobby.
        if (st.arena && st.arena.players.length < 16) {
          if (!st.arena.players.includes(uid)) st.arena.players.push(uid);
          st.waiting = st.waiting.filter((w) => w.userId !== uid);
          await this.ctx.storage.put("hvhMm", st);
          return jsonResp({
            ok: true,
            status: "matched",
            userId: uid,
            arenaId: st.arena.arenaId,
            map: st.arena.map,
            antiCheat: false,
            mode: st.arena.players.length > 2 ? "hvh_lobby" : "1v1_hvh",
            players: st.arena.players.length,
          });
        }

        const idx = st.waiting.findIndex((w) => w.userId === uid);
        if (idx >= 0) st.waiting[idx] = { userId: uid, username: uname, seenAt: now };
        else st.waiting.push({ userId: uid, username: uname, seenAt: now });

        if (st.waiting.length >= 2) {
          const rnd = crypto.getRandomValues(new Uint8Array(5));
          const alpha = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
          const code = "HVH-" + Array.from(rnd.slice(0, 4), (x) => alpha[x % alpha.length]).join("");
          const map = MM_MAPS[rnd[4] % MM_MAPS.length];
          const players = st.waiting.slice(0, 16).map((w) => w.userId);
          st.waiting = st.waiting.slice(16);
          st.arena = { arenaId: code, map, players, openedAt: now, expiresAt: now + WAVE_TTL };
          await this.ctx.storage.put("hvhMm", st);
          return jsonResp({
            ok: true,
            status: "matched",
            userId: uid,
            arenaId: code,
            map,
            antiCheat: false,
            mode: players.length > 2 ? "hvh_lobby" : "1v1_hvh",
            players: players.length,
          });
        }

        await this.ctx.storage.put("hvhMm", st);
        return jsonResp({
          ok: true,
          status: "queued",
          userId: uid,
          queueCount: st.waiting.length,
          activeArenaPlayers: st.arena ? st.arena.players.length : 0,
        });
      }

      if (url.pathname === "/hvh/leave" && request.method === "POST") {
        let body = {};
        try { body = await request.json(); } catch {}
        const uid = String(body.userId || "").trim();
        if (uid) {
          st.waiting = st.waiting.filter((w) => w.userId !== uid);
          await this.ctx.storage.put("hvhMm", st);
        }
        return jsonResp({ ok: true });
      }

      // /hvh/status
      const reqUid = url.searchParams.get("userId") || "";
      if (st.arena && reqUid && st.arena.players.includes(reqUid)) {
        return jsonResp({
          ok: true,
          status: "matched",
          arenaId: st.arena.arenaId,
          map: st.arena.map,
          antiCheat: false,
          mode: st.arena.players.length > 2 ? "hvh_lobby" : "1v1_hvh",
          players: st.arena.players.length,
        });
      }
      return jsonResp({
        ok: true,
        status: st.waiting.some((w) => w.userId === reqUid) ? "queued" : "idle",
        queueCount: st.waiting.length,
        activeArenaPlayers: st.arena ? st.arena.players.length : 0,
      });
    }

    const meta = await this._loadMeta();
    const active = this._activePlayers();

    if (active.length === 0 && meta.status !== "idle" && now - meta.lastActiveAt >= IDM_IDLE_MS) {
      meta.status = "idle";
      await this._saveMeta(meta);
    }

    if (url.pathname === "/status") {
      return jsonResp({
        ok: true,
        status: active.length > 0 ? "active" : meta.status,
        players: active.length,
        maxPlayers: IDM_MAX_PLAYERS,
        bots: IDM_BOTS,
        map: IDM_MAP,
        spawnProtectSeconds: IDM_SPAWN_PROTECT_MS / 1000,
        idleAfterMs: IDM_IDLE_MS,
        lastActiveAt: meta.lastActiveAt,
        wakeCount: meta.wakeCount || 0,
      });
    }

    if (url.pathname === "/wake") {
      const { meta: updated, wokeUp } = await this._wakeRoom(now);
      return jsonResp({
        ok: true,
        status: updated.status,
        wokeUp,
        players: active.length,
        maxPlayers: IDM_MAX_PLAYERS,
        bots: IDM_BOTS,
        map: IDM_MAP,
        spawnProtectSeconds: IDM_SPAWN_PROTECT_MS / 1000,
        idleAfterMs: IDM_IDLE_MS,
        lastActiveAt: updated.lastActiveAt,
        wakeCount: updated.wakeCount,
      });
    }

    if (url.pathname === "/ws") {
      const upgrade = (request.headers.get("Upgrade") || "").toLowerCase();
      if (upgrade !== "websocket") {
        return jsonResp({ ok: false, error: "Expected WebSocket upgrade." }, 426);
      }
      const userId = request.headers.get("X-Blup-User-Id") || "";
      const username = sanitizeCleanText(request.headers.get("X-Blup-Username"), 16, "Player");
      const roomCode = request.headers.get("X-Blup-Room-Code") || "";
      const roomMap = sanitizeCleanText(request.headers.get("X-Blup-Room-Map"), 20, IDM_MAP);
      const maxPlayers = Math.max(2, Math.min(16, Number(request.headers.get("X-Blup-Room-Max")) || IDM_MAX_PLAYERS));
      if (!userId) return jsonResp({ ok: false, error: "Missing player identity." }, 401);

      const meta = await this._loadMeta();
      if (roomCode && (!meta.roomCode || meta.roomCode !== roomCode)) {
        meta.roomCode = roomCode;
        meta.map = roomMap;
        meta.maxPlayers = maxPlayers;
        await this._saveMeta(meta);
      }

      // Reconnecting player replaces prior stale socket; otherwise enforce strict cap & 0 bots.
      const existing = active.filter((p) => p.state.userId !== userId);
      const cap = meta.maxPlayers || maxPlayers;
      if (existing.length >= cap) {
        return jsonResp({
          ok: false,
          error: `Room is full (${cap}/${cap} players).`,
        }, 409);
      }

      for (const old of active.filter((p) => p.state.userId === userId)) {
        try { old.ws.close(1000, "Replaced by new session"); } catch {}
      }

      const { wokeUp } = await this._wakeRoom(now);
      const saved = roomCode ? null : await this._loadPersistentStats(userId);
      const usedSlots = new Set(existing.map((p) => p.state.peerSlot));
      let peerSlot = 1;
      while (usedSlots.has(peerSlot) && peerSlot <= cap) peerSlot += 1;

      const spawnSlot = this.spawnCounter++ % 16;
      const playerState = {
        userId,
        username,
        peerSlot,
        spawnSlot,
        roomCode,
        x: 0,
        y: 0,
        z: 0,
        yaw: 0,
        pitch: 0,
        weapon: 0,
        crouch: false,
        firing: false,
        hp: 100,
        alive: true,
        respawnAt: 0,
        spawnProtectedUntil: now + IDM_SPAWN_PROTECT_MS,
        kills: Number(saved?.kills) || 0,
        deaths: Number(saved?.deaths) || 0,
        headshots: Number(saved?.headshots) || 0,
        score: Number(saved?.score) || 0,
        streak: 0,
        bestStreak: Number(saved?.best_streak) || 0,
        chatTimestamps: [],
        mutedUntil: 0,
      };

      const pair = typeof WebSocketPair !== "undefined" ? new WebSocketPair() : null;
      if (!pair) return jsonResp({ ok: false, error: "WebSocketPair unavailable." }, 500);
      const [client, server] = Object.values(pair);

      this.ctx.acceptWebSocket(server);
      this._writePlayer(server, playerState);
      if (!roomCode) await upsertIdmScore(this.env?.DB, playerState, now);

      const updatedActive = this._activePlayers();
      if (roomCode && this.env?.DB) {
        try {
          await this.env.DB.prepare("UPDATE rooms SET players = ?, updated_at = ? WHERE code = ?")
            .bind(updatedActive.length, now, roomCode)
            .run();
        } catch {}
      }
      this._send(server, {
        type: "welcome",
        wokeUp,
        self: {
          userId,
          username,
          peerSlot,
          spawnSlot,
          spawnProtectMs: IDM_SPAWN_PROTECT_MS,
          kills: playerState.kills,
          deaths: playerState.deaths,
          headshots: playerState.headshots,
          score: playerState.score,
          bestStreak: playerState.bestStreak,
        },
        snapshot: this._buildSnapshot(now, updatedActive),
      });
      this._broadcast(this._buildSnapshot(now, updatedActive), userId);

      return new Response(null, { status: 101, webSocket: client });
    }

    return jsonResp({ ok: false, error: "Not found." }, 404);
  }

  async webSocketMessage(ws, raw) {
    const now = this._now();
    const state = this._readPlayer(ws);
    if (!state) return;

    let msg;
    try {
      const txt = typeof raw === "string" ? raw : td.decode(raw);
      msg = JSON.parse(txt);
    } catch {
      return;
    }

    const meta = await this._loadMeta();
    meta.status = "active";
    meta.lastActiveAt = now;
    await this._saveMeta(meta);

    if (msg.type === "ping") {
      this._send(ws, { type: "pong", serverTime: now, spawnProtectMs: Math.max(0, (state.spawnProtectedUntil || 0) - now) });
      return;
    }

    if (msg.type === "state") {
      let forceRespawned = false;
      if (!state.alive && state.respawnAt > 0 && now >= state.respawnAt) {
        state.alive = true;
        state.hp = 100;
        state.respawnAt = 0;
        state.spawnSlot = this.spawnCounter++ % 16;
        state.spawnProtectedUntil = now + IDM_SPAWN_PROTECT_MS;
        forceRespawned = true;
        this._send(ws, {
          type: "spawn",
          spawnSlot: state.spawnSlot,
          spawnProtectMs: IDM_SPAWN_PROTECT_MS,
        });
      }
      if (state.alive) {
        const nx = Number.isFinite(msg.x) ? Math.max(-250, Math.min(250, Number(msg.x))) : state.x;
        const ny = Number.isFinite(msg.y) ? Math.max(-40, Math.min(120, Number(msg.y))) : state.y;
        const nz = Number.isFinite(msg.z) ? Math.max(-250, Math.min(250, Number(msg.z))) : state.z;
        const hasPrev = state.hasPos === true;
        const stepDist = hasPrev ? Math.hypot(nx - state.x, ny - state.y, nz - state.z) : 0;
        if (!hasPrev || forceRespawned || now < (state.spawnProtectedUntil || 0) || stepDist <= 45) {
          state.x = nx;
          state.y = ny;
          state.z = nz;
          state.hasPos = true;
        }
      }
      state.yaw = Number.isFinite(msg.yaw) ? msg.yaw : state.yaw;
      state.pitch = Number.isFinite(msg.pitch) ? Math.max(-1.58, Math.min(1.58, Number(msg.pitch))) : state.pitch;
      state.weapon = Number.isFinite(msg.weapon) ? msg.weapon : state.weapon;
      if (typeof msg.look === "string" && /^[a-z0-9_-]{2,20}$/i.test(msg.look)) {
        state.look = msg.look.toLowerCase();
      }
      state.crouch = !!msg.crouch;
      state.firing = state.alive && !!msg.firing;
      if (state.roomCode && this.env?.DB && now - (state.lastRoomTouchAt || 0) >= 30_000) {
        state.lastRoomTouchAt = now;
        try {
          await this.env.DB.prepare("UPDATE rooms SET updated_at = ? WHERE code = ?").bind(now, state.roomCode).run();
        } catch {}
      }
      this._writePlayer(ws, state);

      const snap = this._buildSnapshot(now, this._activePlayers());
      this._broadcast(snap);
      return;
    }

    if (msg.type === "respawn") {
      if (!state.alive && now >= (state.respawnAt || 0)) {
        state.alive = true;
        state.hp = 100;
        state.respawnAt = 0;
        state.spawnSlot = this.spawnCounter++ % 16;
        state.spawnProtectedUntil = now + IDM_SPAWN_PROTECT_MS;
        this._writePlayer(ws, state);
        this._send(ws, {
          type: "spawn",
          spawnSlot: state.spawnSlot,
          spawnProtectMs: IDM_SPAWN_PROTECT_MS,
        });
        this._broadcast(this._buildSnapshot(now, this._activePlayers()));
      }
      return;
    }

    if (msg.type === "hit") {
      if (!state.alive) return;
      const targetId = typeof msg.targetUserId === "string" ? msg.targetUserId : "";
      const damage = Math.max(0, Math.min(200, Math.round(Number(msg.damage) || 0)));
      if (!targetId || targetId === state.userId || damage <= 0) return;

      const active = this._activePlayers();
      const targetEntry = active.find((p) => p.state.userId === targetId);
      if (!targetEntry) return;
      const victim = targetEntry.state;
      if (!victim.alive) return;

      // Authoritative 3-second spawn protection: invulnerable for 3000ms after spawn/respawn
      if (now < (victim.spawnProtectedUntil || 0)) {
        this._send(ws, {
          type: "hit-blocked",
          targetUserId: victim.userId,
          reason: "spawn-protection",
          remainingMs: Math.max(1, Math.round(victim.spawnProtectedUntil - now)),
        });
        return;
      }

      const headshot = !!msg.headshot;
      victim.hp = Math.max(0, victim.hp - damage);
      if (victim.hp <= 0) {
        victim.alive = false;
        victim.respawnAt = now + IDM_RESPAWN_MS;
        victim.deaths = (victim.deaths || 0) + 1;
        victim.streak = 0;

        state.kills = (state.kills || 0) + 1;
        if (headshot) state.headshots = (state.headshots || 0) + 1;
        state.streak = (state.streak || 0) + 1;
        state.bestStreak = Math.max(state.bestStreak || 0, state.streak);
        state.score = (state.score || 0) + (headshot ? 150 : 100);

        this._writePlayer(ws, state);
        this._writePlayer(targetEntry.ws, victim);

        if (!state.roomCode) {
          await upsertIdmScore(this.env?.DB, state, now);
          await upsertIdmScore(this.env?.DB, victim, now);
        }

        this._broadcast({
          type: "kill",
          killerId: state.userId,
          killerName: state.username,
          victimId: victim.userId,
          victimName: victim.username,
          headshot,
          killerScore: state.score,
          killerStreak: state.streak,
        });
      } else {
        this._writePlayer(targetEntry.ws, victim);
        this._send(targetEntry.ws, {
          type: "damage",
          fromUserId: state.userId,
          fromName: state.username,
          damage,
          hp: victim.hp,
          headshot,
        });
      }

      this._broadcast(this._buildSnapshot(now, this._activePlayers()));
      return;
    }

    if (msg.type === "chat") {
      if (!Array.isArray(state.chatTimestamps)) state.chatTimestamps = [];
      state.chatTimestamps = state.chatTimestamps.filter((ts) => now - ts <= 12_000);
      if (now < (state.mutedUntil || 0)) {
        this._send(ws, {
          type: "chat-muted",
          muteRemainingMs: Math.max(1000, Math.round(state.mutedUntil - now)),
        });
        return;
      }
      if (state.lastChatAt && now - state.lastChatAt < CHAT_COOLDOWN_MS) {
        this._send(ws, {
          type: "chat-cooldown",
          retryAfterMs: Math.max(250, CHAT_COOLDOWN_MS - (now - state.lastChatAt)),
        });
        return;
      }
      if (state.chatTimestamps.length >= 3) {
        state.mutedUntil = now + 30000;
        state.chatTimestamps = [];
        this._writePlayer(ws, state);
        this._send(ws, { type: "chat-muted", muteRemainingMs: 30000 });
        return;
      }
      const clean = sanitizeCleanText(msg.text, 140, "");
      if (!clean) return;
      const safety = analyzeChatSafety(clean);
      if (!safety.ok) {
        this._send(ws, { type: "chat-rejected", category: safety.category, error: safety.error });
        return;
      }
      state.lastChatAt = now;
      state.chatTimestamps.push(now);
      this._writePlayer(ws, state);
      const bucketStart = Math.floor(now / CHAT_RESET_MS) * CHAT_RESET_MS;
      if (this.chatBucket !== bucketStart) {
        this.chatBucket = bucketStart;
        this.chatLog = [];
        this._broadcast({ type: "chat-reset", resetAt: bucketStart, nextResetAt: bucketStart + CHAT_RESET_MS });
      }
      if (!Array.isArray(this.chatLog)) this.chatLog = [];
      this.chatLog = this.chatLog.filter((entry) => entry.at >= bucketStart);
      this.chatLog.push({ sender: state.username, userId: state.userId, text: clean, at: now });
      if (this.chatLog.length > 24) this.chatLog.splice(0, this.chatLog.length - 24);
      this._broadcast({
        type: "chat",
        sender: state.username,
        userId: state.userId,
        text: clean,
        at: now,
      });
    }
  }

  async webSocketClose(ws) {
    const now = this._now();
    const state = this._readPlayer(ws);
    if (state && !state.roomCode) {
      await upsertIdmScore(this.env?.DB, state, now);
    }
    try { ws.close(); } catch {}
    const remaining = this._activePlayers();
    const meta = await this._loadMeta();
    meta.lastActiveAt = now;
    if (meta.roomCode && this.env?.DB) {
      try {
        if (remaining.length === 0) {
          await this.env.DB.prepare("DELETE FROM rooms WHERE code = ?").bind(meta.roomCode).run();
        } else {
          await this.env.DB.prepare("UPDATE rooms SET players = ?, updated_at = ? WHERE code = ?")
            .bind(remaining.length, now, meta.roomCode)
            .run();
        }
      } catch {}
    }
    if (remaining.length === 0) {
      meta.status = "active";
      if (typeof this.ctx.storage.setAlarm === "function") {
        await this.ctx.storage.setAlarm(now + IDM_IDLE_MS);
      }
    } else {
      this._broadcast(this._buildSnapshot(now, remaining));
    }
    await this._saveMeta(meta);
  }

  async webSocketError(ws) {
    await this.webSocketClose(ws);
  }

  async alarm() {
    const now = this._now();
    const remaining = this._activePlayers();
    const meta = await this._loadMeta();
    if (remaining.length === 0 && now - (meta.lastActiveAt || 0) >= IDM_IDLE_MS - 50) {
      meta.status = "idle";
      await this._saveMeta(meta);
      return;
    }
    if (remaining.length === 0 && typeof this.ctx.storage.setAlarm === "function") {
      await this.ctx.storage.setAlarm((meta.lastActiveAt || now) + IDM_IDLE_MS);
    }
  }
}

export default {
  fetch(request, env) {
    return handleRequest(request, env);
  },
};
