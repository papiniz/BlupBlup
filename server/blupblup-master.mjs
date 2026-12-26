#!/usr/bin/env node
import { createRequire } from "node:module";
import path from "node:path";
import { fileURLToPath } from "node:url";

const require = createRequire(import.meta.url);
const master = require("./blupblup-master.cjs");

export const { startMasterServer, rankFromElo } = master;

const selfPath = path.resolve(fileURLToPath(import.meta.url));
if (process.argv[1] && path.resolve(process.argv[1]) === selfPath) {
  const args = process.argv.slice(2);
  const idx = args.indexOf("--port");
  const port = Number((idx >= 0 && args[idx + 1]) ? args[idx + 1] : (process.env.BLUP_MASTER_PORT || 27080));
  master.startMasterServer(port).then(() => {
    console.log(`BlupBlup Master Server listening on http://0.0.0.0:${port}`);
  }).catch((err) => {
    console.error("Failed to start Master Server:", err);
    process.exit(1);
  });
}
