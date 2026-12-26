#!/usr/bin/env node
// Extracts exact yellow bombsite plant zones from every Valorant map's .minimap.png + .minimap.json
// Outputs: native/data/maps/site-zones.json & native/engine/sim/src/site_zones_data.hpp
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";

const ROOT = path.resolve(path.dirname(new URL(import.meta.url).pathname.replace(/^\/([A-Z]:)/, "$1")), "..");
const MAPS = ["ascent", "duality", "triad", "bonsai", "port", "jam", "pitt", "juliett", "canyon", "infinity", "rook", "plummet"];

const ANCHORS = {
  port: { A: [37.05, 69.83], B: [21.34, -12.45] },
};

const SITE_Y_HINT = {
  ascent:   { A: 4.5, B: -0.5, C: 0.0 },
  duality:  { A: 1.5, B: 2.0,  C: 0.0 },
  triad:    { A: 1.5, B: 2.5,  C: 2.0 },
  bonsai:   { A: 1.0, B: 4.0,  C: 0.0 },
  port:     { A: 1.5, B: 1.5,  C: 0.0 },
  jam:      { A: 3.5, B: 2.0,  C: 2.0 },
  pitt:     { A: 5.0, B: 3.0,  C: 0.0 },
  juliett:  { A: 1.5, B: 2.5,  C: 0.0 },
  canyon:   { A: 6.3, B: 5.8,  C: 0.0 },
  infinity: { A: 8.0, B: 4.5,  C: 0.0 },
  rook:     { A: 4.5, B: 6.0,  C: 0.0 },
  plummet:  { A: 1.5, B: 1.5,  C: 0.0 },
};

function findAsset(rel) {
  for (const base of [
    path.join(ROOT, "native", "data", "overrides", "aim-maps"),
    path.join(ROOT, "app", "site", "aim-maps"),
    path.join(ROOT, "base", "aim-maps"),
  ]) {
    const p = path.join(base, rel);
    if (fs.existsSync(p)) return p;
  }
  return null;
}

function decodePng(file) {
  const buf = fs.readFileSync(file);
  let off = 8, w = 0, h = 0, color = 6;
  const idat = [];
  while (off < buf.length) {
    const len = buf.readUInt32BE(off), type = buf.toString("ascii", off + 4, off + 8);
    const data = buf.subarray(off + 8, off + 8 + len);
    if (type === "IHDR") { w = data.readUInt32BE(0); h = data.readUInt32BE(4); color = data[9]; }
    else if (type === "IDAT") idat.push(data);
    else if (type === "IEND") break;
    off += 12 + len;
  }
  const raw = zlib.inflateSync(Buffer.concat(idat));
  const bpp = color === 6 ? 4 : color === 2 ? 3 : color === 4 ? 2 : 1;
  const stride = w * bpp, out = Buffer.alloc(h * stride);
  const paeth = (a, b, c) => {
    const p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
  };
  for (let y = 0; y < h; y++) {
    const f = raw[y * (stride + 1)], src = y * (stride + 1) + 1, dst = y * stride;
    for (let i = 0; i < stride; i++) {
      const a = i >= bpp ? out[dst + i - bpp] : 0;
      const b = y > 0 ? out[dst - stride + i] : 0;
      const c = (y > 0 && i >= bpp) ? out[dst - stride + i - bpp] : 0;
      const x = raw[src + i];
      out[dst + i] = (f === 0 ? x : f === 1 ? x + a : f === 2 ? x + b : f === 3 ? x + ((a + b) >> 1) : x + paeth(a, b, c)) & 0xff;
    }
  }
  return { w, h, bpp, out };
}

function convexHull(pts) {
  if (pts.length <= 3) return pts;
  const sorted = [...pts].sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  const cross = (o, a, b) => (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
  const lo = [];
  for (const p of sorted) {
    while (lo.length >= 2 && cross(lo[lo.length - 2], lo[lo.length - 1], p) <= 0) lo.pop();
    lo.push(p);
  }
  const hi = [];
  for (let i = sorted.length - 1; i >= 0; i--) {
    const p = sorted[i];
    while (hi.length >= 2 && cross(hi[hi.length - 2], hi[hi.length - 1], p) <= 0) hi.pop();
    hi.push(p);
  }
  lo.pop();
  hi.pop();
  return [...lo, ...hi];
}

function simplifyPoly(pts, maxPts = 14) {
  if (pts.length <= maxPts) return pts.map(([x, z]) => [Number(x.toFixed(2)), Number(z.toFixed(2))]);
  const out = [];
  for (let i = 0; i < maxPts; i++) {
    const idx = Math.floor((i * pts.length) / maxPts);
    out.push([Number(pts[idx][0].toFixed(2)), Number(pts[idx][1].toFixed(2))]);
  }
  return out;
}

const result = {};

for (const mapId of MAPS) {
  const jsonPath = findAsset(`${mapId}.minimap.json`);
  const pngPath = findAsset(`${mapId}.minimap.png`);
  if (!jsonPath || !pngPath) continue;
  const meta = JSON.parse(fs.readFileSync(jsonPath, "utf8"));
  const { w, h, bpp, out } = decodePng(pngPath);
  const { scaleU, scaleV, offsetU, offsetV } = meta.transform;

  const findSiteCallout = (letter) => {
    const reId = new RegExp(`:${letter}[-_]?site$`, "i");
    const reName = new RegExp(`^${letter}(?:\\s*[\\u2013\\-\\s]\\s*|[-_])site$`, "i");
    return meta.callouts.find((c) => reId.test(c.id || "")) || meta.callouts.find((c) => reName.test((c.name || "").trim()));
  };
  let ancA = findSiteCallout("a");
  let ancB = findSiteCallout("b");
  const ancC = findSiteCallout("c");
  if (ANCHORS[mapId]) {
    ancA = { x: ANCHORS[mapId].A[0], z: ANCHORS[mapId].A[1] };
    ancB = { x: ANCHORS[mapId].B[0], z: ANCHORS[mapId].B[1] };
  }

  const mask = new Uint8Array(w * h);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const i = (y * w + x) * bpp;
      const r = out[i], g = out[i + 1], b = out[i + 2], a = bpp === 4 ? out[i + 3] : 255;
      if (a > 120 && r >= 134 && g >= 134 && b <= 134 && (r - b) >= 20 && (g - b) >= 20 && Math.abs(r - g) <= 14) {
        mask[y * w + x] = 1;
      }
    }
  }

  const visited = new Uint8Array(w * h);
  const qx = new Int32Array(w * h);
  const qy = new Int32Array(w * h);
  const siteBuckets = { A: [], B: [], C: [] };

  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const idx = y * w + x;
      if (!mask[idx] || visited[idx]) continue;
      let head = 0, tail = 0;
      qx[tail] = x; qy[tail] = y; tail++;
      visited[idx] = 1;
      let sumX = 0, sumZ = 0;
      const pts = [];
      while (head < tail) {
        const cx = qx[head], cy = qy[head]; head++;
        const u = (cx + 0.5) / w, v = (cy + 0.5) / h;
        const wx = (u - offsetU) / scaleU, wz = (v - offsetV) / scaleV;
        sumX += wx; sumZ += wz;
        pts.push([wx, wz]);
        for (const [dx, dy] of [[1,0],[-1,0],[0,1],[0,-1],[1,1],[-1,-1],[1,-1],[-1,1]]) {
          const nx = cx + dx, ny = cy + dy;
          if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
          const nidx = ny * w + nx;
          if (mask[nidx] && !visited[nidx]) {
            visited[nidx] = 1;
            qx[tail] = nx; qy[tail] = ny; tail++;
          }
        }
      }
      if (tail < 35) continue;
      const cx = sumX / tail, cz = sumZ / tail;
      const dA = ancA ? Math.hypot(cx - ancA.x, cz - ancA.z) : 1e9;
      const dB = ancB ? Math.hypot(cx - ancB.x, cz - ancB.z) : 1e9;
      const dC = ancC ? Math.hypot(cx - ancC.x, cz - ancC.z) : 1e9;
      const minD = Math.min(dA, dB, dC);
      if (minD > 26) continue;
      const label = minD === dA ? "A" : minD === dB ? "B" : "C";
      siteBuckets[label].push(...pts);
    }
  }

  const buildZone = (pts, yHint) => {
    if (!pts.length) return null;
    let sx = 0, sz = 0;
    const cellSet = new Set();
    for (const [x, z] of pts) {
      sx += x; sz += z;
      cellSet.add(`${Math.round(x)},${Math.round(z)}`);
    }
    return {
      center: [Number((sx / pts.length).toFixed(2)), yHint, Number((sz / pts.length).toFixed(2))],
      polygon: simplifyPoly(convexHull(pts)),
      cells: [...cellSet].map((s) => s.split(",").map(Number)),
    };
  };

  const hints = SITE_Y_HINT[mapId] || { A: 2.0, B: 2.0, C: 2.0 };
  result[mapId] = {
    A: buildZone(siteBuckets.A, hints.A),
    B: buildZone(siteBuckets.B, hints.B),
    C: buildZone(siteBuckets.C, hints.C),
  };
}

const outPath = path.join(ROOT, "native", "data", "maps", "site-zones.json");
fs.mkdirSync(path.dirname(outPath), { recursive: true });
fs.writeFileSync(outPath, JSON.stringify(result, null, 2) + "\n");

// Emit embedded header for av_sim so plant-zone checks need zero runtime file I/O
const hdrLines = [
  "#pragma once",
  "// Auto-generated by scripts/extract-site-zones.mjs from .minimap.png yellow bombsite zones.",
  "#include <array>",
  "#include <cstdint>",
  "#include <span>",
  "#include <string_view>",
  "",
  "namespace av::sim::detail {",
  "",
  "struct SiteCellXZ { std::int16_t x; std::int16_t z; };",
  "struct SiteZoneInfo {",
  "    std::array<double, 3> center{};",
  "    std::span<const SiteCellXZ> cells{};",
  "};",
  "struct MapSiteZones {",
  "    std::string_view map_id;",
  "    SiteZoneInfo a;",
  "    SiteZoneInfo b;",
  "    SiteZoneInfo c;",
  "};",
  "",
];

for (const mapId of MAPS) {
  const z = result[mapId];
  if (!z) continue;
  for (const k of ["A", "B", "C"]) {
    const arr = z[k]?.cells || [];
    hdrLines.push(`inline constexpr SiteCellXZ kCells_${mapId}_${k}[] = {`);
    if (arr.length) {
      hdrLines.push("    " + arr.map(([x, zz]) => `{${x}, ${zz}}`).join(", "));
    } else {
      hdrLines.push("    {0, 0}");
    }
    hdrLines.push("};");
  }
}

hdrLines.push("");
hdrLines.push("inline constexpr MapSiteZones kMinimapSiteZones[] = {");
for (const mapId of MAPS) {
  const z = result[mapId];
  if (!z) continue;
  const fmtSite = (k) => {
    const s = z[k];
    if (!s || !s.cells.length) return `{{0.0, 0.0, 0.0}, {}}`;
    return `{{${s.center[0]}, ${s.center[1]}, ${s.center[2]}}, kCells_${mapId}_${k}}`;
  };
  hdrLines.push(`    {"${mapId}", ${fmtSite("A")}, ${fmtSite("B")}, ${fmtSite("C")}},`);
}
hdrLines.push("};");
hdrLines.push("");
hdrLines.push("} // namespace av::sim::detail");
hdrLines.push("");

const hdrPath = path.join(ROOT, "native", "engine", "sim", "src", "site_zones_data.hpp");
fs.writeFileSync(hdrPath, hdrLines.join("\n"));
console.log("Wrote", outPath, "and", hdrPath);
