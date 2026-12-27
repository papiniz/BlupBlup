#!/usr/bin/env node
// game-files-v1: writes app/content-list.json (path + size of every file the setup leaves out). The installed game
// checks these on start and downloads what is missing (app/game-files.js). Runs in `npm run build` (prebuild).
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { contentFiles } from "./content-roots.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const appDir = path.resolve(here, "..", "app");
const files = contentFiles().map(({ rel, full }) => [rel, fs.statSync(full).size]);
const seen = new Set(files.map(([rel]) => rel.toLowerCase()));
const upstreamFile = path.join(here, "upstream-native-content.json");
if (fs.existsSync(upstreamFile)) {
  const up = JSON.parse(fs.readFileSync(upstreamFile, "utf8"));
  for (const entry of up.files || []) {
    if (entry?.path && !seen.has(entry.path.toLowerCase())) {
      seen.add(entry.path.toLowerCase());
      files.push([entry.path, entry.size]);
    }
  }
  files.sort((a, b) => (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0));
}
fs.writeFileSync(path.join(appDir, "content-list.json"), JSON.stringify({ format: 1, files }));
const gb = files.reduce((n, f) => n + f[1], 0) / 1073741824;
console.log(`content-list.json: ${files.length} files, ${gb.toFixed(2)} GB left out of the setup.`);
