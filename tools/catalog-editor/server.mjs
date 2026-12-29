import http from "node:http";
import fs from "node:fs";
import path from "node:path";
import { spawn } from "node:child_process";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(__dirname, "..", "..");
const DOCS_DIR = path.join(REPO_ROOT, "docs");
const CATALOG_PATH = path.join(DOCS_DIR, "products.json");
const MEDIA_DIR = path.join(DOCS_DIR, "media", "products");
const EDITOR_HTML_PATH = path.join(__dirname, "index.html");

const ALLOWED_EXTS = new Set([".mp4", ".webm", ".mov", ".m4v", ".png", ".jpg", ".jpeg", ".webp", ".gif"]);
const MIME_TYPES = {
  ".html": "text/html; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".mp4": "video/mp4",
  ".webm": "video/webm",
  ".mov": "video/quicktime",
  ".m4v": "video/mp4",
  ".png": "image/png",
  ".jpg": "image/jpeg",
  ".jpeg": "image/jpeg",
  ".webp": "image/webp",
  ".gif": "image/gif",
  ".woff2": "font/woff2",
  ".ttf": "font/ttf"
};

function ensureDirs() {
  fs.mkdirSync(MEDIA_DIR, { recursive: true });
  if (!fs.existsSync(CATALOG_PATH)) {
    const initial = {
      currency: "USD",
      paymentMethods: ["LTC", "Card to LTC (On-Ramp)", "Gift Card (Discord)"],
      payment: { ltcAddress: "", onrampMode: "both", customCheckoutUrl: "" },
      updatedAt: new Date().toISOString(),
      products: []
    };
    fs.writeFileSync(CATALOG_PATH, JSON.stringify(initial, null, 2) + "\n", "utf8");
  }
}

function sendJson(res, status, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(status, {
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store"
  });
  res.end(body);
}

function readRequestBuffer(req, maxBytes = 80 * 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let total = 0;
    req.on("data", (chunk) => {
      total += chunk.length;
      if (total > maxBytes) {
        reject(new Error("Payload too large"));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on("end", () => resolve(Buffer.concat(chunks)));
    req.on("error", reject);
  });
}

function sanitizeNumber(val) {
  if (val === null || val === undefined || val === "") return null;
  const num = Number(val);
  return Number.isFinite(num) && num > 0 ? Math.round(num * 100) / 100 : null;
}

function sanitizePercent(val) {
  if (val === null || val === undefined || val === "") return 0;
  const num = Math.round(Number(val));
  return Number.isFinite(num) && num > 0 ? Math.min(num, 95) : 0;
}

function normalizeProduct(raw, index) {
  const allowedStatuses = new Set(["active", "updating", "offline", "coming_soon"]);
  const name = String(raw?.name || "").trim() || `Product ${index + 1}`;
  const rawId = String(raw?.id || "").trim() || name.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "") || `product-${index + 1}`;
  const prices = raw?.prices || {};
  const disc = raw?.discount || {};
  return {
    id: rawId.slice(0, 64),
    name: name.slice(0, 96),
    game: String(raw?.game || "").trim().slice(0, 48),
    status: allowedStatuses.has(raw?.status) ? raw.status : "active",
    statusLabel: String(raw?.statusLabel || "").trim().slice(0, 40),
    currency: ["USD", "EUR", "TRY"].includes(raw?.currency) ? raw.currency : "",
    summary: String(raw?.summary || "").trim().slice(0, 400),
    videoUrl: String(raw?.videoUrl || "").trim().slice(0, 512),
    imageUrl: String(raw?.imageUrl || "").trim().slice(0, 512),
    prices: {
      daily: sanitizeNumber(prices.daily),
      weekly: sanitizeNumber(prices.weekly),
      monthly: sanitizeNumber(prices.monthly),
      season: sanitizeNumber(prices.season),
      lifetime: sanitizeNumber(prices.lifetime)
    },
    discount: {
      percent: sanitizePercent(disc.percent),
      label: String(disc.label || "").trim().slice(0, 48),
      endsAt: String(disc.endsAt || "").trim().slice(0, 40)
    },
    features: (Array.isArray(raw?.features) ? raw.features : [])
      .map((f) => String(f || "").trim())
      .filter(Boolean)
      .slice(0, 24)
  };
}

function sanitizeHttpsUrl(raw) {
  const s = String(raw || "").trim().slice(0, 512);
  if (!s) return "";
  try {
    const u = new URL(s);
    return u.protocol === "https:" ? u.toString() : "";
  } catch {
    return "";
  }
}

function normalizeCatalog(raw) {
  const currency = ["USD", "EUR", "TRY"].includes(raw?.currency) ? raw.currency : "USD";
  const camp = raw?.campaign || {};
  const pay = raw?.payment || {};
  const onrampMode = ["both", "guardarian", "changenow", "off"].includes(pay.onrampMode) ? pay.onrampMode : "both";
  const products = (Array.isArray(raw?.products) ? raw.products : []).map(normalizeProduct);
  return {
    currency,
    paymentMethods: ["LTC", "Card to LTC (On-Ramp)", "Gift Card (Discord)"],
    payment: {
      ltcAddress: String(pay.ltcAddress || "").trim().replace(/\s+/g, "").slice(0, 120),
      onrampMode,
      customCheckoutUrl: sanitizeHttpsUrl(pay.customCheckoutUrl)
    },
    campaign: {
      active: Boolean(camp.active),
      title: String(camp.title || "").trim().slice(0, 80),
      code: String(camp.code || "").trim().slice(0, 24).toUpperCase(),
      percent: sanitizePercent(camp.percent),
      endsAt: String(camp.endsAt || "").trim().slice(0, 40)
    },
    updatedAt: new Date().toISOString(),
    products
  };
}

function serveStaticFile(req, res, absPath) {
  if (!fs.existsSync(absPath) || !fs.statSync(absPath).isFile()) {
    res.writeHead(404);
    res.end("Not found");
    return;
  }
  const ext = path.extname(absPath).toLowerCase();
  const mime = MIME_TYPES[ext] || "application/octet-stream";
  const stat = fs.statSync(absPath);
  const range = req.headers.range;

  if (range && stat.size > 0) {
    const match = /^bytes=(\d*)-(\d*)$/.exec(range);
    if (match) {
      const start = match[1] ? parseInt(match[1], 10) : 0;
      const end = match[2] ? Math.min(parseInt(match[2], 10), stat.size - 1) : stat.size - 1;
      if (start <= end && start < stat.size) {
        res.writeHead(206, {
          "Content-Range": `bytes ${start}-${end}/${stat.size}`,
          "Accept-Ranges": "bytes",
          "Content-Length": end - start + 1,
          "Content-Type": mime,
          "Cache-Control": "no-store"
        });
        fs.createReadStream(absPath, { start, end }).pipe(res);
        return;
      }
    }
  }

  res.writeHead(200, {
    "Content-Type": mime,
    "Content-Length": stat.size,
    "Accept-Ranges": "bytes",
    "Cache-Control": "no-store"
  });
  fs.createReadStream(absPath).pipe(res);
}

function safeDocsResolve(urlPath) {
  const rel = decodeURIComponent(urlPath).replace(/^\/+/, "");
  const full = path.resolve(DOCS_DIR, rel);
  if (full !== DOCS_DIR && !full.startsWith(DOCS_DIR + path.sep)) return null;
  return full;
}

function runCmd(cmd, args, cwd = REPO_ROOT) {
  return new Promise((resolve) => {
    const child = spawn(cmd, args, {
      cwd,
      shell: process.platform === "win32",
      windowsHide: true
    });
    let out = "";
    let err = "";
    child.stdout?.on("data", (d) => { out += d.toString(); });
    child.stderr?.on("data", (d) => { err += d.toString(); });
    child.on("close", (code) => resolve({ code: code ?? 1, out, err }));
    child.on("error", (e) => resolve({ code: 1, out, err: e.message }));
  });
}

let publishPromise = null;

async function publishLive(catalogPayload) {
  ensureDirs();
  if (catalogPayload) {
    const normalized = normalizeCatalog(catalogPayload);
    fs.writeFileSync(CATALOG_PATH, JSON.stringify(normalized, null, 2) + "\n", "utf8");
  }

  const start = Date.now();
  const stageTargets = ["docs/products.json"];
  if (fs.existsSync(MEDIA_DIR) && fs.readdirSync(MEDIA_DIR).length > 0) {
    stageTargets.push("docs/media/products");
  }

  const addRes = await runCmd("git", ["add", ...stageTargets]);
  if (addRes.code !== 0) {
    throw new Error(addRes.err || addRes.out || "git add failed");
  }

  const diffRes = await runCmd("git", ["diff", "--cached", "--quiet"]);
  if (diffRes.code !== 0) {
    const commitRes = await runCmd("git", ["commit", "-m", "catalog: update products via local editor"]);
    if (commitRes.code !== 0) {
      throw new Error(commitRes.err || commitRes.out || "git commit failed");
    }
    const pushRes = await runCmd("git", ["push", "origin", "main"]);
    if (pushRes.code !== 0) {
      throw new Error(pushRes.err || pushRes.out || "git push failed");
    }
  }

  const deployRes = await runCmd("npx", [
    "--prefix",
    "cloudflare",
    "wrangler",
    "pages",
    "deploy",
    "docs",
    "--project-name",
    "blupblup-site",
    "--branch",
    "main",
    "--commit-dirty=true"
  ]);

  for (const stray of [".gitignore", "wrangler.jsonc"]) {
    const p = path.join(DOCS_DIR, stray);
    if (fs.existsSync(p)) {
      try { fs.unlinkSync(p); } catch { }
    }
  }

  if (deployRes.code !== 0) {
    throw new Error(deployRes.err || deployRes.out || "Cloudflare Pages deploy failed");
  }

  const combined = `${deployRes.out}\n${deployRes.err}`;
  const previewMatch = /https:\/\/[a-z0-9-]+\.blupblup-site\.pages\.dev/i.exec(combined);
  return {
    ok: true,
    previewUrl: previewMatch ? previewMatch[0] : "https://blupblup.wtf/",
    elapsedMs: Date.now() - start,
    catalog: JSON.parse(fs.readFileSync(CATALOG_PATH, "utf8"))
  };
}

const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || "/", "http://127.0.0.1");
    const pathname = reqUrl.pathname;

    if (req.method === "GET" && (pathname === "/" || pathname === "/index.html")) {
      serveStaticFile(req, res, EDITOR_HTML_PATH);
      return;
    }

    if (req.method === "GET" && pathname === "/api/catalog") {
      ensureDirs();
      const raw = JSON.parse(fs.readFileSync(CATALOG_PATH, "utf8"));
      sendJson(res, 200, { ok: true, catalog: raw, filePath: CATALOG_PATH });
      return;
    }

    if (req.method === "POST" && pathname === "/api/catalog") {
      ensureDirs();
      const buf = await readRequestBuffer(req, 5 * 1024 * 1024);
      const parsed = JSON.parse(buf.toString("utf8"));
      const normalized = normalizeCatalog(parsed);
      fs.writeFileSync(CATALOG_PATH, JSON.stringify(normalized, null, 2) + "\n", "utf8");
      sendJson(res, 200, { ok: true, catalog: normalized });
      return;
    }

    if (req.method === "POST" && pathname === "/api/publish") {
      if (publishPromise) {
        sendJson(res, 409, { ok: false, error: "Yayınlama zaten devam ediyor..." });
        return;
      }
      const buf = await readRequestBuffer(req, 5 * 1024 * 1024);
      const parsed = buf.length ? JSON.parse(buf.toString("utf8")) : null;
      publishPromise = publishLive(parsed);
      try {
        const result = await publishPromise;
        sendJson(res, 200, result);
      } finally {
        publishPromise = null;
      }
      return;
    }

    if (req.method === "GET" && pathname === "/api/media") {
      ensureDirs();
      const files = fs.readdirSync(MEDIA_DIR)
        .filter((f) => ALLOWED_EXTS.has(path.extname(f).toLowerCase()))
        .map((f) => ({
          name: f,
          path: `media/products/${f}`,
          size: fs.statSync(path.join(MEDIA_DIR, f)).size
        }));
      sendJson(res, 200, { ok: true, files });
      return;
    }

    if (req.method === "POST" && pathname === "/api/upload") {
      ensureDirs();
      const rawName = String(req.headers["x-file-name"] || "asset.mp4");
      const baseRaw = path.basename(decodeURIComponent(rawName));
      const ext = path.extname(baseRaw).toLowerCase();
      if (!ALLOWED_EXTS.has(ext)) {
        sendJson(res, 400, { ok: false, error: `Unsupported extension: ${ext}` });
        return;
      }
      const stem = path.basename(baseRaw, ext).toLowerCase().replace(/[^a-z0-9_-]+/g, "-").replace(/^-|-$/g, "") || "asset";
      const fileName = `${stem}-${Date.now().toString(36)}${ext}`;
      const targetPath = path.join(MEDIA_DIR, fileName);
      const buf = await readRequestBuffer(req, 80 * 1024 * 1024);
      fs.writeFileSync(targetPath, buf);
      sendJson(res, 200, { ok: true, path: `media/products/${fileName}`, size: buf.length });
      return;
    }

    if (req.method === "POST" && pathname === "/api/delete-media") {
      const buf = await readRequestBuffer(req, 64 * 1024);
      const { path: relPath } = JSON.parse(buf.toString("utf8"));
      const full = safeDocsResolve(String(relPath || ""));
      if (!full || !full.startsWith(MEDIA_DIR + path.sep)) {
        sendJson(res, 400, { ok: false, error: "Invalid media path" });
        return;
      }
      if (fs.existsSync(full)) fs.unlinkSync(full);
      sendJson(res, 200, { ok: true });
      return;
    }

    if (req.method === "GET" && (pathname === "/site" || pathname.startsWith("/site/"))) {
      const sub = pathname === "/site" || pathname === "/site/" ? "index.html" : pathname.slice(6);
      const full = safeDocsResolve(sub);
      if (!full) {
        res.writeHead(403);
        res.end("Forbidden");
        return;
      }
      serveStaticFile(req, res, full);
      return;
    }

    if (req.method === "GET" && (pathname.startsWith("/media/") || pathname.startsWith("/images/") || pathname.startsWith("/fonts/"))) {
      const full = safeDocsResolve(pathname);
      if (!full) {
        res.writeHead(403);
        res.end("Forbidden");
        return;
      }
      serveStaticFile(req, res, full);
      return;
    }

    res.writeHead(404);
    res.end("Not found");
  } catch (err) {
    sendJson(res, 500, { ok: false, error: err?.message || "Server error" });
  }
});

function listenOnAvailablePort(startPort = 4789) {
  let port = startPort;
  server.on("error", (err) => {
    if (err?.code === "EADDRINUSE" && port < startPort + 10) {
      port++;
      server.listen(port, "127.0.0.1");
    } else {
      console.error(err);
      process.exit(1);
    }
  });
  server.on("listening", () => {
    const url = `http://127.0.0.1:${port}/`;
    console.log(`BlupBlup Katalog Editoru calisiyor: ${url}`);
    console.log(`Katalog dosyasi: ${CATALOG_PATH}`);
    if (process.argv.includes("--open")) {
      if (process.platform === "win32") {
        spawn("cmd", ["/c", "start", "", url], { detached: true, stdio: "ignore" }).unref();
      }
    }
  });
  ensureDirs();
  server.listen(port, "127.0.0.1");
}

listenOnAvailablePort(4789);
