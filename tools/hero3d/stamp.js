const fs = require("fs");
const path = require("path");
const crypto = require("crypto");

const docs = path.join(__dirname, "..", "..", "docs");
const hash = crypto.createHash("sha1").update(fs.readFileSync(path.join(docs, "js", "hero.js"))).digest("hex").slice(0, 8);
const page = path.join(docs, "index.html");
const html = fs.readFileSync(page, "utf8");
fs.writeFileSync(page, html.replace(/js\/hero\.js(\?v=[0-9a-f]+)?"/, `js/hero.js?v=${hash}"`));
