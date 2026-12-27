'use strict';

const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { spawnSync } = require('node:child_process');
const { validatePair } = require(path.resolve(__dirname, '../../native/tools/skins/lib/viewmodel-pack.cjs'));

const REPO = path.resolve(__dirname, '../..');
const STAGE_ROOT = path.join(REPO, 'native/build/tmp/blender_skins');
const ASSETS_DIR = path.join(STAGE_ROOT, 'assets');
const PACK_ROOT = path.join(STAGE_ROOT, 'packs');
const IMPORTER = path.join(REPO, 'native/build/release/apps/import/aimval_import.exe');

if (!fs.existsSync(IMPORTER)) {
  throw new Error('Missing importer: ' + IMPORTER);
}
fs.mkdirSync(path.join(PACK_ROOT, 'viewmodels'), { recursive: true });

const skins = JSON.parse(fs.readFileSync(path.join(STAGE_ROOT, 'skins_index.json'), 'utf8'));
for (const spec of skins) {
  const vmJsonPath = path.join(ASSETS_DIR, 'aim-viewmodel', spec.id + '.json');
  const vmBinPath = path.join(ASSETS_DIR, 'aim-viewmodel', spec.id + '.bin');
  const manifestObj = JSON.parse(fs.readFileSync(vmJsonPath, 'utf8'));
  const binBuf = fs.readFileSync(vmBinPath);
  const problems = validatePair(manifestObj, binBuf);
  if (problems.length) {
    throw new Error(`${spec.id} validatePair failed:\n` + problems.join('\n'));
  }

  const outPack = path.join(PACK_ROOT, 'viewmodels', spec.id + '.pack');
  fs.rmSync(outPack, { force: true });
  const env = { ...process.env, AIMVAL_ASSETS: ASSETS_DIR, AIMVAL_PACK_ROOT: PACK_ROOT };
  const res = spawnSync(IMPORTER, ['--viewmodel', spec.id], { cwd: path.join(REPO, 'native'), env, stdio: 'inherit' });
  if (res.status !== 0 || !fs.existsSync(outPack)) {
    throw new Error(`aimval_import failed for ${spec.id} (code=${res.status})`);
  }

  const destDir = path.join(REPO, 'CustomSkins', spec.id);
  const destPackRel = `viewmodel/${spec.id}.pack`;
  const destThumbRel = 'ui/thumbnail.png';
  const destPack = path.join(destDir, destPackRel);
  const destThumb = path.join(destDir, destThumbRel);
  fs.mkdirSync(path.dirname(destPack), { recursive: true });
  fs.copyFileSync(outPack, destPack);

  const skinManifestPath = path.join(destDir, 'manifest.json');
  const skinManifest = JSON.parse(fs.readFileSync(skinManifestPath, 'utf8'));
  const packBytes = fs.readFileSync(destPack);
  const thumbBytes = fs.readFileSync(destThumb);
  skinManifest.level = 1;
  skinManifest.modelLevel = 1;
  skinManifest.files = {
    [destPackRel]: {
      bytes: packBytes.length,
      sha256: crypto.createHash('sha256').update(packBytes).digest('hex'),
    },
    [destThumbRel]: {
      bytes: thumbBytes.length,
      sha256: crypto.createHash('sha256').update(thumbBytes).digest('hex'),
    },
  };
  fs.writeFileSync(skinManifestPath, JSON.stringify(skinManifest, null, 2) + '\n', 'utf8');
  console.log(`PACKED: ${spec.id} (${(packBytes.length / 1024).toFixed(0)} KB pack, ${(thumbBytes.length / 1024).toFixed(0)} KB thumb)`);
}
