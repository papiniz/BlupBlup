"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");

test("BlupBlup Master Server: health, server browser, global 5v5 rank ELO & friends", async () => {
  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "blup-master-test-"));
  const dataFile = path.join(tmpDir, "master.json");
  const prevCwd = process.cwd();
  const prevArgv = process.argv.slice();
  process.argv = [process.argv[0], "blupblup-master.mjs", "--data", dataFile];

  const { startMasterServer, rankFromElo } = require("../server/blupblup-master.cjs");
  const srv = await startMasterServer(0);
  const { port } = srv.address();
  const base = `http://127.0.0.1:${port}`;

  try {
    const r0 = rankFromElo(1000);
    assert.equal(r0.tierName, "Gold");
    const rTop = rankFromElo(2750);
    assert.equal(rTop.tierName, "Radiant");

    let res = await fetch(`${base}/health`);
    let json = await res.json();
    assert.equal(json.ok, true);
    assert.equal(json.name, "BlupBlup Master");

    res = await fetch(`${base}/api/servers/heartbeat`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        id: "25.10.20.30:27015",
        name: "Hamachi 5v5 Lobby",
        ip: "25.10.20.30",
        port: 27015,
        map: "ascent",
        mode: "5v5",
        hasPassword: true,
        hamachi: true,
      }),
    });
    json = await res.json();
    assert.equal(json.ok, true);
    assert.equal(json.server.hamachi, true);
    assert.equal(json.server.hasPassword, true);

    res = await fetch(`${base}/api/servers`);
    json = await res.json();
    assert.equal(json.servers.length, 1);
    assert.equal(json.servers[0].name, "Hamachi 5v5 Lobby");

    res = await fetch(`${base}/api/profile/sync`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ tag: "Alice#1001", name: "Alice", status: "In 5v5" }),
    });
    json = await res.json();
    assert.equal(json.ok, true);
    assert.equal(json.profile.tierName, "Gold");

    res = await fetch(`${base}/api/profile/sync`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ tag: "Bob#2002", name: "Bob", status: "Hosting", serverIp: "25.10.20.30", serverPort: 27015 }),
    });
    assert.equal((await res.json()).ok, true);

    res = await fetch(`${base}/api/match-result`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        tag: "Alice#1001",
        name: "Alice",
        won: true,
        mode: "5v5",
        map: "ascent",
        score: "5:2",
        kills: 18,
        deaths: 9,
      }),
    });
    json = await res.json();
    assert.equal(json.ok, true);
    assert.ok(json.delta > 0);
    assert.ok(json.profile.elo > 1000);
    assert.equal(json.profile.wins, 1);
    assert.equal(json.profile.history[0].score, "5:2");

    await fetch(`${base}/api/friends/add`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ owner: "Alice#1001", target: "Bob#2002" }),
    });
    await fetch(`${base}/api/friends/invite`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        from: "Bob#2002",
        fromName: "Bob",
        to: "Alice#1001",
        ip: "25.10.20.30",
        port: 27015,
        map: "ascent",
        mode: "5v5",
      }),
    });

    res = await fetch(`${base}/api/friends/${encodeURIComponent("Alice#1001")}`);
    json = await res.json();
    assert.equal(json.friends.length, 1);
    assert.equal(json.friends[0].tag, "Bob#2002");
    assert.equal(json.friends[0].online, true);
    assert.equal(json.friends[0].serverIp, "25.10.20.30");
    assert.equal(json.invites.length, 1);
    assert.equal(json.invites[0].from, "Bob#2002");

    await fetch(`${base}/api/servers/${encodeURIComponent("25.10.20.30:27015")}`, { method: "DELETE" });
    res = await fetch(`${base}/api/servers`);
    assert.equal((await res.json()).servers.length, 0);
  } finally {
    process.argv = prevArgv;
    process.chdir(prevCwd);
    await new Promise((r) => srv.close(r));
    try { fs.rmSync(tmpDir, { recursive: true, force: true }); } catch {}
  }
});
