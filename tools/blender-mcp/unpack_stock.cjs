'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { readPackBlobs } = require(path.resolve(__dirname, '../../native/tools/skins/lib/viewmodel-pack.cjs'));

const STOCK_DIR = 'C:/Users/bilgi/AppData/Local/Programs/openVaim/resources/native/assets-local/content/viewmodels';
const PNG_SEARCH_DIRS = [
  path.resolve(__dirname, '../../app/site/aim-viewmodel'),
  'C:/Users/bilgi/AppData/Local/Programs/openVaim/resources/base/aim-viewmodel',
];
const STAGE_ROOT = path.resolve(__dirname, '../../native/build/tmp/blender_skins');

function findRealAsset(filename) {
  for (const dir of PNG_SEARCH_DIRS) {
    const p = path.join(dir, filename);
    if (fs.existsSync(p)) return p;
  }
  return null;
}

const SKINS = [
  { id: 'vanguard-classic', weapon: 'classic', base: 'classic', name: 'Vanguard Classic', primary: [0.09, 0.14, 0.22], accent: [0.22, 0.78, 0.99], style: 'tactical_cryo' },
  { id: 'breach-shorty', weapon: 'shorty', base: 'shorty', name: 'Breach Shorty', primary: [0.18, 0.08, 0.11], accent: [0.99, 0.36, 0.46], style: 'breacher_saw' },
  { id: 'pulse-frenzy', weapon: 'frenzy', base: 'classic', name: 'Pulse Frenzy', primary: [0.14, 0.09, 0.22], accent: [0.68, 0.35, 0.99], style: 'auto_flux' },
  { id: 'arc-bandit', weapon: 'bandit', base: 'bandit', name: 'Arc Bandit', primary: [0.15, 0.12, 0.09], accent: [0.96, 0.72, 0.10], style: 'dynamo_arc' },
  { id: 'volt-stinger', weapon: 'stinger', base: 'stinger', name: 'Volt Stinger', primary: [0.08, 0.15, 0.20], accent: [0.14, 0.85, 0.95], style: 'rail_coil' },
  { id: 'prism-spectre', weapon: 'spectre', base: 'spectre', name: 'Prism Spectre', primary: [0.18, 0.11, 0.20], accent: [0.96, 0.45, 0.74], style: 'prism_shards' },
  { id: 'breaker-bucky', weapon: 'bucky', base: 'bucky', name: 'Breaker Bucky', primary: [0.18, 0.11, 0.08], accent: [0.99, 0.46, 0.10], style: 'foundry_heat' },
  { id: 'enforcer-judge', weapon: 'judge', base: 'judge', name: 'Enforcer Judge', primary: [0.08, 0.16, 0.12], accent: [0.10, 0.78, 0.54], style: 'reactor_drum' },
  { id: 'striker-bulldog', weapon: 'bulldog', base: 'bulldog', name: 'Striker Bulldog', primary: [0.20, 0.08, 0.10], accent: [0.96, 0.28, 0.28], style: 'apex_wings' },
  { id: 'citadel-warden', weapon: 'warden', base: 'warden', name: 'Citadel Warden', primary: [0.16, 0.13, 0.08], accent: [0.98, 0.64, 0.06], style: 'citadel_astro' },
  { id: 'horizon-marshal', weapon: 'marshal', base: 'marshal', name: 'Horizon Marshal', primary: [0.08, 0.15, 0.22], accent: [0.08, 0.76, 0.88], style: 'horizon_rings' },
  { id: 'apex-outlaw', weapon: 'outlaw', base: 'outlaw', name: 'Apex Outlaw', primary: [0.19, 0.08, 0.11], accent: [0.98, 0.26, 0.39], style: 'apex_twin' },
  { id: 'titan-ares', weapon: 'ares', base: 'ares', name: 'Titan Ares', primary: [0.10, 0.11, 0.21], accent: [0.42, 0.44, 0.98], style: 'gatling_rotor' },
  { id: 'colossus-odin', weapon: 'odin', base: 'odin', name: 'Colossus Odin', primary: [0.18, 0.14, 0.07], accent: [0.99, 0.76, 0.16], style: 'sovereign_gyro' },
];

fs.mkdirSync(STAGE_ROOT, { recursive: true });
const assetsOut = path.join(STAGE_ROOT, 'assets', 'aim-viewmodel');
fs.mkdirSync(assetsOut, { recursive: true });

for (const spec of SKINS) {
  const packPath = path.join(STOCK_DIR, spec.base + '.pack');
  const blobs = readPackBlobs(packPath);
  const manifest = JSON.parse(blobs.get(`aim-viewmodel/${spec.base}.json`).toString('utf8'));
  const bin = blobs.get(`aim-viewmodel/${spec.base}.bin`);

  const skinDir = path.join(STAGE_ROOT, spec.id);
  fs.mkdirSync(skinDir, { recursive: true });

  // Copy real PNGs and equip/loco files cleanly
  for (const [k, buf] of blobs) {
    if (!k.startsWith('aim-viewmodel/')) continue;
    const fname = k.slice('aim-viewmodel/'.length);
    if (fname.endsWith('.png')) {
      const realPng = findRealAsset(fname);
      if (realPng) {
        fs.copyFileSync(realPng, path.join(assetsOut, fname));
      } else if (buf.length >= 8 && buf.subarray(0, 8).toString('hex') === '89504e470d0a1a0a') {
        fs.writeFileSync(path.join(assetsOut, fname), buf);
      }
    }
    if (fname.startsWith(spec.base + '.equip.')) {
      const targetName = spec.id + fname.slice(spec.base.length);
      const realFile = findRealAsset(fname);
      if (realFile) fs.copyFileSync(realFile, path.join(assetsOut, targetName));
      else fs.writeFileSync(path.join(assetsOut, targetName), buf);
    }
    if (fname.startsWith(spec.base + '.loco.')) {
      const targetName = spec.id + fname.slice(spec.base.length);
      const realFile = findRealAsset(fname);
      if (realFile) fs.copyFileSync(realFile, path.join(assetsOut, targetName));
      else fs.writeFileSync(path.join(assetsOut, targetName), buf);
    }
  }

  let baseTexture = manifest.gun.texture || `${spec.base}.gun.png`;
  if (!fs.existsSync(path.join(assetsOut, baseTexture))) {
    const fallbackTex = findRealAsset(`${spec.base}.gun.png`) || findRealAsset(`${spec.base}-color.png`) || findRealAsset(`${spec.base}-smite-color.png`);
    if (fallbackTex) {
      const fbName = path.basename(fallbackTex);
      fs.copyFileSync(fallbackTex, path.join(assetsOut, fbName));
      baseTexture = fbName;
    }
  }

  let baseNormal = manifest.gun.normalTexture || `${spec.base}-normal.png`;
  if (!fs.existsSync(path.join(assetsOut, baseNormal))) {
    const realN = findRealAsset(baseNormal);
    if (realN) fs.copyFileSync(realN, path.join(assetsOut, baseNormal));
    else baseNormal = '';
  }

  let baseOrm = manifest.gun.ormTexture || `${spec.base}-orm.png`;
  if (!fs.existsSync(path.join(assetsOut, baseOrm))) {
    const realO = findRealAsset(baseOrm);
    if (realO) fs.copyFileSync(realO, path.join(assetsOut, baseOrm));
    else baseOrm = '';
  }

  const [gunOff] = manifest.offsets['gun.mesh'];
  const V = manifest.gun.verts;
  const T = manifest.gun.tris;
  const posOff = gunOff;
  const normOff = posOff + V * 12;
  const uvOff = normOff + V * 12;
  const jntOff = uvOff + V * 8;
  const wgtOff = jntOff + V * 4;
  const idxOff = wgtOff + V * 4;

  const positions = [];
  const normals = [];
  const uvs = [];
  const joints = [];
  const weights = [];
  const indices = [];
  for (let i = 0; i < V; i++) {
    positions.push([
      bin.readFloatLE(posOff + i * 12),
      bin.readFloatLE(posOff + i * 12 + 4),
      bin.readFloatLE(posOff + i * 12 + 8),
    ]);
    normals.push([
      bin.readFloatLE(normOff + i * 12),
      bin.readFloatLE(normOff + i * 12 + 4),
      bin.readFloatLE(normOff + i * 12 + 8),
    ]);
    uvs.push([
      bin.readFloatLE(uvOff + i * 8),
      bin.readFloatLE(uvOff + i * 8 + 4),
    ]);
    joints.push([bin[jntOff + i * 4], bin[jntOff + i * 4 + 1], bin[jntOff + i * 4 + 2], bin[jntOff + i * 4 + 3]]);
    weights.push([bin[wgtOff + i * 4], bin[wgtOff + i * 4 + 1], bin[wgtOff + i * 4 + 2], bin[wgtOff + i * 4 + 3]]);
  }
  for (let i = 0; i < T * 3; i++) {
    indices.push(bin.readUInt16LE(idxOff + i * 2));
  }

  fs.writeFileSync(path.join(skinDir, 'base_manifest.json'), JSON.stringify(manifest));
  fs.writeFileSync(path.join(skinDir, 'base.bin'), bin);
  fs.writeFileSync(path.join(skinDir, 'stock_gun.json'), JSON.stringify({
    spec,
    verts: V,
    tris: T,
    positions,
    normals,
    uvs,
    joints,
    weights,
    indices,
    skeleton: manifest.gun.skeleton,
    baseTexture,
    baseNormal,
    baseOrm,
  }));
}

fs.writeFileSync(path.join(STAGE_ROOT, 'skins_index.json'), JSON.stringify(SKINS, null, 2));
console.log(`Unpacked ${SKINS.length} stock weapons + real PNGs to ${STAGE_ROOT}`);
