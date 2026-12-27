#!/usr/bin/env node
import fs from "node:fs";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, "..");
const outDir = path.join(here, "out");
fs.mkdirSync(outDir, { recursive: true });

const pkg = JSON.parse(fs.readFileSync(path.join(root, "app", "package.json"), "utf8"));
const { renderSetupHtml } = require(path.join(root, "app", "setup-ui.js"));
const htmlPath = path.join(outDir, "setup.html");
fs.writeFileSync(htmlPath, renderSetupHtml({ version: pkg.version, mode: "installer" }), "utf8");

const contentListPath = path.join(root, "app", "content-list.json");
if (!fs.existsSync(contentListPath)) {
  throw new Error("Missing app/content-list.json — run content-list.mjs or build first.");
}

const sdkBase = path.join(here, "sdk", "extracted");
const wv2Core = path.join(sdkBase, "lib", "net462", "Microsoft.Web.WebView2.Core.dll");
const wv2Forms = path.join(sdkBase, "lib", "net462", "Microsoft.Web.WebView2.WinForms.dll");
const wv2Loader = path.join(sdkBase, "runtimes", "win-x64", "native", "WebView2Loader.dll");
const csc = "C:\\Windows\\Microsoft.NET\\Framework64\\v4.0.30319\\csc.exe";
const ico = path.join(root, "app", "build", "icon.ico");
const manifest = path.join(here, "app.manifest");
const exeOut = path.join(outDir, "BlupBlup-Setup.exe");

const csSource = fs.readFileSync(path.join(here, "BlupSetup.cs"), "utf8")
  .replace(/const string (?:Default)?Version = "[^"]+";/, `const string DefaultVersion = "${pkg.version}";`);
const patchedCs = path.join(outDir, "BlupSetup.gen.cs");
fs.writeFileSync(patchedCs, csSource, "utf8");

execFileSync(csc, [
  "/nologo",
  "/optimize+",
  "/platform:x64",
  "/target:winexe",
  `/win32icon:${ico}`,
  `/win32manifest:${manifest}`,
  `/out:${exeOut}`,
  "/r:System.dll",
  "/r:System.Core.dll",
  "/r:System.Drawing.dll",
  "/r:System.Windows.Forms.dll",
  "/r:System.Net.Http.dll",
  "/r:System.IO.Compression.dll",
  "/r:System.IO.Compression.FileSystem.dll",
  "/r:System.Web.Extensions.dll",
  `/r:${wv2Core}`,
  `/r:${wv2Forms}`,
  `/resource:${htmlPath},setup.html`,
  `/resource:${wv2Core},Microsoft.Web.WebView2.Core.dll`,
  `/resource:${wv2Forms},Microsoft.Web.WebView2.WinForms.dll`,
  `/resource:${wv2Loader},WebView2Loader.dll`,
  `/resource:${contentListPath},content-list.json`,
  `/resource:${ico},blupblup.ico`,
  patchedCs,
], { stdio: "inherit" });

console.log(`Built ${exeOut} (${fs.statSync(exeOut).size} bytes)`);
