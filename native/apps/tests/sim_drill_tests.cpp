#include "av/core/json.hpp"
#include "av/assets/scene.hpp"
#include "av/sim/drill_history.hpp"
#include "av/sim/studio.hpp"
#include "drill_runtime.hpp"
#include "mp_net.hpp"
#include "sim_drill_fixture.hpp"

#include <algorithm>
#include <chrono>
#include <numbers>
#include <set>
#include <thread>
#include <sqlite3.h>
#include <doctest/doctest.h>

using namespace av::sim;

TEST_CASE("Drill bodies expose upstream sphere and humanoid hit zones")
{
    const auto bodies = DrillBodies::load(
        std::filesystem::path(AV_TEST_SOURCE_ROOT) / "data/rulesets/upstream-drills.json");
    DrillBodies::Shapes buffer;
    ActorBody body;
    body.shape = BodyShape::sphere;
    body.headSize = 0.5;
    auto shapes = bodies.place(body, {{0, 1, -8}}, buffer);
    REQUIRE(shapes.size() == 1);
    CHECK(shapes[0].zone == HitZone::head);
    const auto hit = ray_hit_shape({0, 1, 0}, {0, 0, -1}, shapes[0]);
    REQUIRE(hit);
    CHECK(*hit == doctest::Approx(7.82));

    body.shape = BodyShape::humanoid;
    body.headSize = 1;
    shapes = bodies.place(body, {{0, 0, -8}}, buffer);
    REQUIRE(shapes.size() == 22);
    CHECK(shapes[10].kind == HitShapeKind::capsule);
    CHECK(shapes[10].zone == HitZone::head);
    CHECK(shapes[10].radius == doctest::Approx(0.1147));
    CHECK(shapes[2].kind == HitShapeKind::box);
    CHECK(shapes[2].zone == HitZone::legs);
    const auto unarmed = shapes[10].center;
    body.weapon = "vandal";
    shapes = bodies.place(body, {{0, 0, -8}}, buffer);
    CHECK(shapes[10].center != unarmed);
}

TEST_CASE("Drill bodies pose animated skeleton across crouch, walk, run, air, and pitch")
{
    const auto bodies = DrillBodies::load(
        std::filesystem::path(AV_TEST_SOURCE_ROOT) / "data/rulesets/upstream-drills.json");
    DrillBodies::Shapes standBuf, crouchMidBuf, crouchBuf, walkBuf, walkStrafeBuf, runBuf, jumpBuf,
        fallBuf, landBuf, pitchBuf;
    ActorBody body;
    body.shape = BodyShape::humanoid;
    body.headSize = 1;
    body.weapon = "vandal";

    DrillBodies::Pose standPose{{0, 0, -8}};
    standPose.walkTime = 0.62;
    const auto stand = bodies.place(body, standPose, standBuf);
    REQUIRE(stand.size() == 22);

    auto crouchMidPose = standPose;
    crouchMidPose.crouch = 0.5;
    const auto crouchMid = bodies.place(body, crouchMidPose, crouchMidBuf);
    auto crouchPose = standPose;
    crouchPose.crouch = 1.0;
    const auto crouch = bodies.place(body, crouchPose, crouchBuf);
    CHECK(crouchMid[10].center.y < stand[10].center.y);
    CHECK(crouch[10].center.y < crouchMid[10].center.y);

    auto walkPose = standPose;
    walkPose.moving = true;
    walkPose.velocity = {0, 0, 3.0};
    walkPose.hasVelocity = true;
    walkPose.walkTime = 0.35;
    const auto walk = bodies.place(body, walkPose, walkBuf);
    CHECK(walk[2].center != stand[2].center);

    auto walkStrafePose = walkPose;
    walkStrafePose.velocity = {3.0, 0, 0};
    walkStrafePose.moveDir = "right";
    const auto walkStrafe = bodies.place(body, walkStrafePose, walkStrafeBuf);
    CHECK(walkStrafe[2].center != walk[2].center);

    auto runPose = walkPose;
    runPose.running = true;
    runPose.velocity = {0, 0, 5.4};
    const auto run = bodies.place(body, runPose, runBuf);
    CHECK(run[2].center != walk[2].center);

    auto jumpPose = standPose;
    jumpPose.airPhase = 1;
    jumpPose.airTime = 0.15;
    const auto jump = bodies.place(body, jumpPose, jumpBuf);
    CHECK(jump[2].center != stand[2].center);

    auto fallPose = standPose;
    fallPose.airPhase = 2;
    fallPose.airTime = 0.25;
    const auto fall = bodies.place(body, fallPose, fallBuf);
    CHECK(fall[2].center != jump[2].center);

    auto landPose = standPose;
    landPose.airPhase = 3;
    landPose.airTime = 0.08;
    const auto land = bodies.place(body, landPose, landBuf);
    CHECK(land[10].center != stand[10].center);

    auto pitchPose = standPose;
    pitchPose.pitch = -0.35;
    const auto pitched = bodies.place(body, pitchPose, pitchBuf);
    CHECK(pitched[10].center != stand[10].center);
    CHECK(pitched[2].center.y == doctest::Approx(stand[2].center.y).epsilon(1e-6));
}

TEST_CASE("Drill rounds honor seeded spawner picks, limits and duration")
{
    const test::DrillResources resources;
    DrillFile file;
    file.doc.rules.duration = 0.0625;
    file.doc.rules.weapon = "vandal";
    file.doc.rules.fireMode = "single";
    file.doc.rules.scoring = "clicking";
    SceneActor actor;
    actor.id = "sphere";
    actor.body.shape = BodyShape::sphere;
    file.doc.actors.push_back(actor);
    for (const auto* id : {"one", "two", "always"}) {
        SceneSpawner node;
        node.id = id;
        node.actorTemplateId = actor.id;
        node.kind = SpawnerKind::fixed;
        node.maxAlive = 2;
        node.position = {0, 1.75, -8};
        node.faceTarget = true;
        node.spawnDelay = {0.015625, 0.015625};
        file.doc.spawners.push_back(node);
    }
    file.doc.rules.spawnerPick = SpawnerPick{{"one", "two"}, 1};
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 42});
    round.step({});
    CHECK(round.spawns().empty());
    round.step({});
    REQUIRE(round.spawns().size() == 4);
    REQUIRE(round.bots().size() == 4);
    CHECK(round.bots()[0].spawnerId == round.bots()[1].spawnerId);
    CHECK(round.bots()[2].spawnerId == "always");
    CHECK(round.bots()[3].spawnerId == "always");
    while (!round.result().complete) {
        round.step({});
    }
    CHECK(round.tick() == 8);
    CHECK(round.result().time == doctest::Approx(0.0625));
    CHECK(round.bots().size() == 4);
}

namespace {

SceneActor sphere_actor(std::string id)
{
    SceneActor actor;
    actor.id = std::move(id);
    actor.body.shape = BodyShape::sphere;
    actor.body.headSize = 1;
    return actor;
}

SceneSpawner fixed_spawner(std::string id, const SceneActor& actor, ScenePoint position)
{
    SceneSpawner node;
    node.id = std::move(id);
    node.actorTemplateId = actor.id;
    node.kind = SpawnerKind::fixed;
    node.maxAlive = 1;
    node.position = position;
    node.spawnDelay = {0.015625, 0.015625};
    return node;
}

DrillFile base_drill(double duration)
{
    DrillFile file;
    file.doc.rules.duration = duration;
    file.doc.rules.weapon = "vandal";
    file.doc.rules.fireMode = "single";
    file.doc.rules.scoring = "clicking";
    SceneBlock floor;
    floor.id = "floor";
    floor.position = {0, -0.5, 0};
    floor.size = {80, 1, 80};
    floor.color = "#888888";
    floor.collidable = true;
    file.doc.blocks.push_back(floor);
    return file;
}

}

TEST_CASE("Drill bots match upstream movement under both rulesets")
{
    const test::DrillResources resources;
    const auto rulesets = std::filesystem::path(AV_TEST_SOURCE_ROOT) / "data/rulesets";
    const auto valorant = MovementRules::load_ruleset(rulesets, "valorant");
    const auto run = [&](const MovementRules& movement) {
        auto file = base_drill(2);
        auto actor = sphere_actor("runner");
        PathBehavior path;
        path.waypoints = {{0, 0, -4}, {0, 0, 4}};
        path.speed = 6;
        actor.behaviors.push_back({BehaviorKind::path, path});
        file.doc.actors.push_back(actor);
        file.doc.spawners.push_back(fixed_spawner("only", actor, {0, 0, -4}));
        const auto world = test::drill_world(file.doc, movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, movement, resources.weapons,
                         world.collision, world.projectiles, {.seed = 5});
        for (int step = 0; step < 24; ++step) {
            round.step({});
        }
        REQUIRE(round.bots().size() == 1);
        return round.bots()[0].position;
    };
    const auto upstream = run(resources.movement);
    const auto calibrated = run(valorant);
    CHECK(calibrated.z == doctest::Approx(upstream.z));
}

TEST_CASE("Drill rounds end early when no spawner can produce another target")
{
    const test::DrillResources resources;
    auto file = base_drill(5);
    file.doc.rules.moment = SceneMoment{10};
    auto actor = sphere_actor("once");
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    actor.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(actor);
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    const auto probe = DrillRound(file, test::rules, resources.bodies, resources.movement,
                                  resources.weapons, world.collision, world.projectiles);
    const auto eye = probe.pose().eye;
    file.doc.spawners.push_back(fixed_spawner("only", actor, {eye.x, eye.y, eye.z - 8}));
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 7});
    DrillInput input;
    while (!round.result().complete && round.tick() < 640) {
        input.fire = !round.bots().empty() && round.tick() % 2 == 0;
        round.step(input);
    }
    CHECK(round.result().kills == 1);
    CHECK(round.result().complete);
    CHECK(round.result().time < 1);
    CHECK(round.result().endReason == "cleared");
    CHECK(round.result().targetsTotal == 1);
    CHECK(round.result().stars == 3);
    CHECK(round.result().killLog.size() == 1);
}

TEST_CASE("Wave groups start advance and clear while non-wave bots spawn")
{
    const test::DrillResources resources;
    auto file = base_drill(5);
    auto free = sphere_actor("free");
    RespawnBehavior never;
    never.mode = "never";
    free.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(free);
    file.doc.spawners.push_back(fixed_spawner("free-spawner", free, {3, 1, -8}));
    for (const auto* id : {"first", "second"}) {
        auto actor = sphere_actor(id);
        actor.leaveAfter = 0.1;
        file.doc.actors.push_back(actor);
    }
    using nlohmann::json;
    file.doc.extras["dispatchers"] = json::array({
        {{"id", "d1"}, {"wave", true}, {"interval", {0, 0}},
         {"routes", json::array({{{"templateId", "first"}, {"at", {{"x", 0}, {"y", 1}, {"z", -8}}}}})}},
        {{"id", "d2"}, {"wave", true}, {"interval", {0, 0}},
         {"routes", json::array({{{"templateId", "second"}, {"at", {{"x", 0}, {"y", 1}, {"z", -8}}}}})}}
    });
    file.doc.extras["waves"] = {{"order", "sequence"}, {"first", 0.2}, {"gap", {0.1, 0.1}},
        {"count", 2}, {"endRound", true}, {"plans", json::array({
            {{"bots", json::array({{{"d", "d1"}, {"at", 0}}})}},
            {{"bots", json::array({{{"d", "d2"}, {"at", 0}}})}}
        })}};
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 5});
    bool sawFree = false, sawFirst = false, sawSecond = false;
    double firstTime = 0, secondTime = 0;
    while (!round.result().complete && round.tick() < 640) {
        round.step({});
        for (const auto& spawn : round.spawns()) {
            if (spawn.templateId == "free") sawFree = true;
            if (spawn.templateId == "first") { sawFirst = true; firstTime = round.result().time; }
            if (spawn.templateId == "second") { sawSecond = true; secondTime = round.result().time; }
        }
        if (round.result().time < 0.2) CHECK_FALSE(sawFirst);
        if (sawSecond) CHECK(sawFirst);
    }
    CHECK(sawFree);
    CHECK(sawFirst);
    CHECK(sawSecond);
    CHECK(secondTime >= firstTime + 0.2);
    CHECK(round.result().complete);
    CHECK(round.result().endReason == "cleared");
}

TEST_CASE("Wave trade waits for its group target")
{
    const test::DrillResources resources;
    auto file = base_drill(5);
    file.doc.actors.push_back(sphere_actor("target"));
    file.doc.actors.push_back(sphere_actor("trader"));
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    const auto probe = DrillRound(file, test::rules, resources.bodies, resources.movement,
                                  resources.weapons, world.collision, world.projectiles);
    const auto eye = probe.pose().eye;
    using nlohmann::json;
    const json at = {{"x", eye.x}, {"y", eye.y}, {"z", eye.z - 8}};
    file.doc.extras["dispatchers"] = json::array({
        {{"id", "d1"}, {"wave", true}, {"interval", {0, 0}},
         {"routes", json::array({{{"templateId", "target"}, {"at", at}}})}},
        {{"id", "d2"}, {"wave", true}, {"interval", {0, 0}}, {"spawnDelay", {0, 0}},
         {"afterKill", {"target"}}, {"tradeD", "d1"},
         {"routes", json::array({{{"templateId", "trader"}, {"at", at}}})}}
    });
    file.doc.extras["waves"] = {{"order", "sequence"}, {"first", 0}, {"count", 1},
        {"endRound", true}, {"plans", json::array({{{"bots", json::array({
            {{"d", "d1"}, {"at", 0}}, {{"d", "d2"}, {"at", 0}}
        })}}})}};
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 5});
    bool sawTarget = false, sawTrader = false;
    while (!round.result().complete && round.tick() < 640) {
        DrillInput input;
        input.fire = sawTarget && round.tick() % 2 == 0;
        round.step(input);
        for (const auto& spawn : round.spawns()) {
            if (spawn.templateId == "target") sawTarget = true;
            if (spawn.templateId == "trader") {
                CHECK(round.result().kills >= 1);
                sawTrader = true;
            }
        }
    }
    CHECK(sawTarget);
    CHECK(sawTrader);
    CHECK(round.result().endReason == "cleared");
}

TEST_CASE("Wave rusher walks its route once and clears")
{
    const test::DrillResources resources;
    const auto path = std::filesystem::path(AV_TEST_SOURCE_ROOT)
        / "apps/tests/fixtures/studio/drills/range-waves.json";
    auto drill = av::read_json(path);
    drill["round"]["waves"]["first"] = 0;
    drill["round"]["waves"]["waves"].erase(1);
    drill["items"].erase(1);
    auto& bot = drill["items"][0];
    bot["move"] = "patrol";
    bot["route"] = nlohmann::json::array({
        {{"x", -2}, {"y", 0}, {"z", -4}}, {{"x", -1}, {"y", 0}, {"z", -4}}});
    DrillFile file;
    file.doc = compile(drill).doc;
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 5});
    bool spawned = false, moved = false;
    double startX = 0;
    int appearances = 0;
    while (!round.result().complete && round.tick() < 1280) {
        round.step({});
        appearances += static_cast<int>(round.spawns().size());
        if (!round.bots().empty()) {
            if (!spawned) { spawned = true; startX = round.bots()[0].position.x; }
            moved |= round.bots()[0].position.x > startX + 0.1;
        }
    }
    CHECK(spawned);
    CHECK(moved);
    CHECK(appearances == 1);
    CHECK(round.result().complete);
    CHECK(round.result().endReason == "cleared");
    REQUIRE(round.wave_state());
    CHECK(round.wave_state()->phase == DrillWaves::Phase::done);
}

TEST_CASE("All shipped wave drills advance through their plans")
{
    const test::DrillResources resources;
    const auto scenarios = test::upstream() / "scenarios";
    REQUIRE(std::filesystem::is_directory(scenarios));
    std::vector<DrillFile> drills;
    int scanned = 0;
    for (const auto& entry : std::filesystem::directory_iterator(scenarios)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        ++scanned;
        auto file = load_drill(entry.path());
        if (file.doc.extras.contains("waves")) drills.push_back(std::move(file));
    }
    CHECK(scanned > 0);
    // The pinned corpus has no wave scenes; exercise the Creator fixture too.
    const auto fixture = av::read_json(test::root / "apps/tests/fixtures/studio/drills/range-waves.json");
    drills.push_back(parse_drill(export_scenario(fixture), "wave-fixture"));
    for (auto& file : drills) {
        auto& waves = file.doc.extras["waves"];
        if (!waves.contains("plans") || !waves["plans"].is_array() || waves["plans"].empty()) continue;
        const int count = static_cast<int>(waves["plans"].size());
        waves["order"] = "sequence";
        waves["first"] = 0;
        waves["gap"] = {0, 0};
        waves["count"] = count;
        waves["endRound"] = true;
        for (auto& plan : waves["plans"]) {
            plan["gap"] = 0;
            for (auto& bot : plan["bots"]) bot["at"] = 0;
        }
        for (auto& actor : file.doc.actors) actor.leaveAfter = 0.05;
        file.doc.rules.duration = 60;
        file.doc.rules.playerDeath.reset();
        file.doc.environment.map.reset();
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                         world.collision, world.projectiles, {.seed = 5});
        std::set<int> visited;
        while (!round.result().complete && round.tick() < 7680) {
            round.step({});
            const auto state = round.wave_state();
            if (state && state->phase == DrillWaves::Phase::live) visited.insert(state->wave);
        }
        CHECK(round.result().complete);
        CHECK(round.result().endReason == "cleared");
        for (const auto& plan : waves["plans"]) CHECK(visited.contains(plan.value("w", 1)));
    }
}

TEST_CASE("Drill rounds pick one player start from the seed")
{
    const test::DrillResources resources;
    auto file = base_drill(1);
    file.doc.playerSpawn.position = {0, 0, 0};
    file.doc.playerSpawns = {{{10, 0, 0}, 1}, {{20, 0, 0}, 2}};
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    std::set<double> starts;
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = seed});
        DrillRound again(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = seed});
        CHECK(round.player().position.x == again.player().position.x);
        starts.insert(round.player().position.x);
    }
    CHECK(starts.size() == 3);
}

TEST_CASE("Smoke props hide a shooter from the player")
{
    const test::DrillResources resources;
    const auto count_shots = [&](bool smoke) {
        auto file = base_drill(4);
        auto actor = sphere_actor("shooter");
        actor.body.shape = BodyShape::humanoid;
        ShooterBehavior shooter;
        shooter.difficulty = "hard";
        shooter.reaction = {0.1, 0.1};
        shooter.aimErrorDeg = 0;
        shooter.maxRangeM = 60;
        actor.behaviors.push_back({BehaviorKind::shooter, shooter});
        file.doc.actors.push_back(actor);
        auto node = fixed_spawner("only", actor, {0, 0, -10});
        node.faceTarget = true;
        file.doc.spawners.push_back(node);
        if (smoke) {
            file.doc.extras["props"] = nlohmann::json::array({{
                {"kind", "smoke"}, {"id", "smoke-1"}, {"agent", "omen"}, {"at", 0},
                {"position", {{"x", 0}, {"y", 0.8}, {"z", -3}}}}});
        }
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 3});
        std::size_t shots = 0;
        while (!round.result().complete) {
            round.step({});
            shots += round.tick() > 256 ? round.enemy_shots().size() : 0;
        }
        return shots;
    };
    CHECK(count_shots(false) > 0);
    CHECK(count_shots(true) == 0);
}

TEST_CASE("Cloudburst blocks a shooter sight line")
{
    const test::DrillResources resources;
    const auto count_shots = [&](bool cast) {
        auto file = base_drill(4);
        file.doc.rules.playerMovable = true;
        auto actor = sphere_actor("shooter");
        actor.body.shape = BodyShape::humanoid;
        ShooterBehavior shooter;
        shooter.difficulty = "hard";
        shooter.reaction = {0.1, 0.1};
        shooter.aimErrorDeg = 0;
        shooter.maxRangeM = 60;
        actor.behaviors.push_back({BehaviorKind::shooter, shooter});
        file.doc.actors.push_back(actor);
        auto node = fixed_spawner("only", actor, {0, 0, -10});
        node.faceTarget = true;
        file.doc.spawners.push_back(node);
        SceneBlock shelf;
        shelf.id = "shelf";
        shelf.position = {0, 2.1, -3};
        shelf.size = {10, .2, .1};
        shelf.color = "#888888";
        shelf.bulletCollidable = true;
        file.doc.blocks.push_back(shelf);
        SceneBlock floor;
        floor.id = "floor";
        floor.position = {0, -.5, 0};
        floor.size = {40, 1, 40};
        floor.color = "#888888";
        floor.collidable = true;
        floor.bulletCollidable = true;
        file.doc.blocks.push_back(floor);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 3});
        std::size_t shots = 0;
        while (!round.result().complete && round.tick() < 300) {
            DrillInput input;
            input.ability1 = cast && round.tick() == 0;
            round.step(input);
            if (round.tick() > 128 && round.tick() < 280) shots += round.enemy_shots().size();
        }
        if (cast) CHECK(round.ability_state().cloudburst.zones[0].bornTick >= 0);
        return shots;
    };
    CHECK(count_shots(false) > 0);
    CHECK(count_shots(true) == 0);
}

TEST_CASE("Lethal grace holds a killing shot for 0.15 seconds")
{
    // openVaim 1.5.0 lethal-grace-v1: a shot that would kill waits 19 ticks at 128 Hz.
    const test::DrillResources resources;
    struct Outcome {
        std::int64_t deathTick = -1;
        std::size_t recorded = 0, traded = 0;
        DrillResult result;
    };
    const auto play = [&](bool grace) {
        auto file = base_drill(20);
        file.doc.rules.playerDeath = "endRound";
        if (!grace) file.doc.rules.extras["lethalGrace"] = false;
        auto actor = sphere_actor("shooter");
        actor.body.shape = BodyShape::humanoid;
        ShooterBehavior shooter;
        shooter.difficulty = "hard";
        shooter.reaction = {0.1, 0.1};
        shooter.aimErrorDeg = 0;
        shooter.maxRangeM = 60;
        actor.behaviors.push_back({BehaviorKind::shooter, shooter});
        file.doc.actors.push_back(actor);
        auto node = fixed_spawner("only", actor, {0, 0, -10});
        node.faceTarget = true;
        file.doc.spawners.push_back(node);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 3});
        Outcome out;
        while (!round.result().complete) {
            round.step({});
            for (const auto& shot : round.enemy_shots()) {
                ++out.recorded;
                out.traded += shot.traded != 0;
            }
        }
        if (round.result().playerDied) out.deathTick = round.tick();
        out.result = round.result();
        return out;
    };
    const auto held = play(true);
    const auto off = play(false);
    REQUIRE(off.deathTick > 0);
    REQUIRE(held.deathTick > 0);
    CHECK(held.deathTick - off.deathTick == 19);
    CHECK(held.traded == 0);
    CHECK(held.recorded == held.result.enemyShotsFaced);
    CHECK(off.recorded == off.result.enemyShotsFaced);
}

TEST_CASE("A bot's bullet slows the player")
{
    // player-hit-slow-v1: starts with the first damaging shot, never before it. Upstream does not
    // slow for a killing shot that lethal grace held back, and this bot kills with one headshot.
    const test::DrillResources resources;
    const auto slow_after_hit = [&](bool grace) {
        auto file = base_drill(20);
        file.doc.rules.playerDeath = "endRound";
        if (!grace) file.doc.rules.extras["lethalGrace"] = false;
        auto actor = sphere_actor("shooter");
        actor.body.shape = BodyShape::humanoid;
        ShooterBehavior shooter;
        shooter.difficulty = "hard";
        shooter.reaction = {0.1, 0.1};
        shooter.aimErrorDeg = 0;
        shooter.maxRangeM = 60;
        actor.behaviors.push_back({BehaviorKind::shooter, shooter});
        file.doc.actors.push_back(actor);
        auto node = fixed_spawner("only", actor, {0, 0, -10});
        node.faceTarget = true;
        file.doc.spawners.push_back(node);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 3});
        bool hurt = false;
        while (!round.result().complete && !hurt) {
            CHECK(round.player().hitSlowType == -1);
            round.step({});
            for (const auto& shot : round.enemy_shots()) {
                hurt |= shot.hit && shot.damage > 0;
            }
        }
        REQUIRE(hurt);
        return round.player().hitSlowType;
    };
    CHECK(slow_after_hit(false) == 0);
    CHECK(slow_after_hit(true) == -1);
}

TEST_CASE("Drill rounds accept every enemy rank and report it")
{
    const test::DrillResources resources;
    auto file = base_drill(1);
    auto actor = sphere_actor("target");
    actor.body.shape = BodyShape::humanoid;
    ShooterBehavior shooter;
    shooter.difficulty = "easy";
    shooter.reaction = {0.5, 0.9};
    shooter.aimErrorDeg = 3;
    shooter.maxRangeM = 40;
    actor.behaviors.push_back({BehaviorKind::shooter, shooter});
    file.doc.actors.push_back(actor);
    file.doc.spawners.push_back(fixed_spawner("only", actor, {0, 0, -10}));
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    for (const auto* rank : {"off", "iron", "bronze", "silver", "gold", "platinum", "diamond",
                             "ascendant", "immortal", "radiant"}) {
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.rank = rank});
        CHECK(round.result().rank == rank);
    }
    CHECK_THROWS(DrillRound(file, test::rules, resources.bodies, resources.movement,
                            resources.weapons, world.collision, world.projectiles,
                            {.rank = "mythic"}));
}

TEST_CASE("Flash blind follows the upstream angle and turn-away checks")
{
    const auto rules = FlashRules::load(av::read_json(test::rules));
    const Vec3 eye{0, 1.6, 0};
    const Vec3 source{0, 2.2, -10};

    const auto front = flash_blind(rules, {eye, 0, 0, source, false});
    CHECK(front.blocked.empty());
    CHECK(front.seconds == doctest::Approx(rules.maxBlind));
    CHECK(front.yawDeg == doctest::Approx(0).epsilon(1e-9));
    CHECK(front.fraction == doctest::Approx(1));

    // A third of a radian off to the side: the yaw curve starts falling at 50 degrees.
    const auto side = flash_blind(rules, {eye, 60 * std::numbers::pi / 180, 0, source, false});
    CHECK(side.seconds > 0);
    CHECK(side.seconds < rules.maxBlind);
    CHECK(side.fraction < 1);

    // Past 120 degrees the player turned away from the pop: no blind at all.
    const auto away = flash_blind(rules, {eye, std::numbers::pi, 0, source, false});
    CHECK(away.blocked == "turned-away");
    CHECK(away.seconds == 0);

    // Looking level while the flash sits about 50 degrees below the view: the pitch curve
    // falls off after 34 degrees.
    const Vec3 low{0, -5.5, -6};
    const auto down = flash_blind(rules, {eye, 0, 0, low, false});
    CHECK(down.blocked.empty());
    CHECK(down.seconds > 0);
    CHECK(down.seconds < rules.maxBlind);

    CHECK(flash_blind(rules, {eye, 0, 0, source, true}).blocked == "occluded");
    CHECK(flash_blind(rules, {eye, 0, 0, source, true}).seconds == 0);

    DrillFlash flash{1, source, 1.0, 0, 0, 0, 1, {}};
    CHECK(flash_counts_as_blind(rules, flash));
    flash.yawDeg = 80;
    CHECK_FALSE(flash_counts_as_blind(rules, flash));
    flash.yawDeg = 0;
    flash.seconds = rules.minAffectedSeconds;
    CHECK_FALSE(flash_counts_as_blind(rules, flash));
}

TEST_CASE("Flash throw arc lands on its target")
{
    const auto rules = FlashRules::load(av::read_json(test::rules));
    const Vec3 origin{1, 1.2, 2};
    const Vec3 target{7, 1.2, -3};
    double yaw = 0, scale = 1;
    flash_throw_curve(rules, origin, target, true, yaw, scale);
    const auto end = flash_arc_point(rules, origin, yaw, true, scale, rules.pop);
    CHECK(end.x == doctest::Approx(target.x).epsilon(1e-6));
    CHECK(end.z == doctest::Approx(target.z).epsilon(1e-6));
    double leftYaw = 0;
    flash_throw_curve(rules, origin, target, false, leftYaw, scale);
    CHECK(leftYaw != doctest::Approx(yaw));
}

TEST_CASE("Flash drills pop a blind at the cross stop and turn-away skips it")
{
    const test::DrillResources resources;
    const auto rules = FlashRules::load(av::read_json(test::rules));
    const auto play = [&](double yaw, double& maxBlind) {
        auto file = base_drill(4);
        file.doc.playerSpawn.position = {0, 0, 0};
        file.doc.playerSpawn.yaw = yaw;
        auto actor = sphere_actor("flasher");
        actor.body.shape = BodyShape::humanoid;
        CrossBehavior cross;
        cross.waypoints = {{0, 0, -4}, {0, 0, -6}};
        cross.speed = 5;
        cross.interval = {0.5, 0.5};
        cross.respawn = true;
        cross.flashStops.push_back({1, {0, 3, -6}, 1, std::nullopt, "left"});
        actor.behaviors.push_back({BehaviorKind::cross, cross});
        file.doc.actors.push_back(actor);
        file.doc.spawners.push_back(fixed_spawner("only", actor, {0, 0, -4}));
        const auto world = test::drill_world(file.doc,
            resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 11});
        DrillInput input;
        input.movement.view = {yaw, 0};
        while (!round.result().complete && round.tick() < 640) {
            round.step(input);
            maxBlind = std::max(maxBlind, round.blind().seconds);
        }
        return round.result();
    };
    double frontBlind = 0;
    const auto front = play(0, frontBlind);
    CHECK(front.flashesFaced > 0);
    CHECK(front.flashesBlinded > 0);
    CHECK(front.flashBlindSeconds > 0);
    CHECK(frontBlind > 0.9);
    CHECK(frontBlind <= rules.maxBlind + 1e-9);

    double awayBlind = 0;
    const auto away = play(std::numbers::pi, awayBlind);
    CHECK(away.flashesFaced > 0);
    CHECK(away.flashesBlinded == 0);
    CHECK(away.flashBlindSeconds == 0);
    CHECK(awayBlind == 0);
}

TEST_CASE("Drill history persists the best completed result per rank")
{
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::path(AV_TEST_SCRATCH)
        / ("drill-history-" + std::to_string(suffix));
    DrillResult result;
    result.complete = true;
    result.rank = "gold";
    result.score = 1000;
    result.time = 3;
    result.shots = 4;
    result.hits = 3;
    result.shootingErrors.push_back({42, 0.25, 0.5});
    {
        DrillHistory history(path);
        history.append("drill", result);
        result.score = 600;
        result.time = 1;
        history.append("drill", result);
        result.rank = "radiant";
        history.append("drill", result);
    }
    {
        DrillHistory history(path);
        const auto gold = history.record("drill", "gold");
        REQUIRE(gold);
        CHECK(gold->score == 1000);
        CHECK(gold->time == 3);
        CHECK(gold->hit_rate() == doctest::Approx(0.75));
        REQUIRE(gold->shootingErrors.size() == 1);
        CHECK(gold->shootingErrors.front().tick == 42);
        const auto radiant = history.record("drill", "radiant");
        REQUIRE(radiant);
        CHECK(radiant->score == 600);
        CHECK_FALSE(history.record("drill", "iron"));
    }
    std::filesystem::remove(path / "drills.sqlite3");
    std::filesystem::remove(path);
}

TEST_CASE("Duel history counts each map generation scene once and separates opponents")
{
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::path(AV_TEST_SCRATCH)
        / ("duel-history-" + std::to_string(suffix));
    const auto row = [](std::string_view session, std::uint32_t generation, std::uint32_t scene,
                        bool bot, bool won, bool skipped) {
        DuelSceneInput input;
        input.session = session;
        input.mapGeneration = generation;
        input.scene = scene;
        input.bot = bot;
        input.won = won;
        input.skipped = skipped;
        input.outcome = skipped ? DuelOutcome::skipped
            : won ? DuelOutcome::elimination : DuelOutcome::timeout;
        input.map = "ascent";
        input.opponent = bot ? "Bot" : "Player";
        input.damageDealt = static_cast<std::int64_t>(scene) * 100;
        input.damageTaken = 250;
        input.hits = {1, 2, 3};
        return input;
    };
    {
        DrillHistory history(path);
        auto first = row("first", 1, 1, false, true, false);
        first.reactionMs = 180;
        first.timeToKillMs = 400;
        first.firstShotHit = true;
        first.counterStrafe = true;
        history.append_duel(first);
        auto duplicate = first;
        duplicate.reactionMs = 100;
        duplicate.timeToKillMs = 500;
        history.append_duel(duplicate);
        auto second = row("first", 1, 2, false, false, false);
        second.reactionMs = 220;
        history.append_duel(second);
        auto skipped = row("first", 1, 3, false, true, true);
        skipped.reactionMs = 500;
        skipped.timeToKillMs = 550;
        skipped.firstShotHit = false;
        skipped.counterStrafe = false;
        history.append_duel(skipped);
        auto nextGeneration = row("first", 2, 1, false, true, false);
        nextGeneration.reactionMs = 160;
        nextGeneration.timeToKillMs = 200;
        nextGeneration.firstShotHit = true;
        nextGeneration.counterStrafe = false;
        history.append_duel(nextGeneration);
        auto bot = row("second", 1, 1, true, true, false);
        bot.timeToKillMs = 300;
        history.append_duel(bot);
    }
    {
        DrillHistory history(path);
        const auto [players, bots] = history.duel_stats();
        // The two wins in four played scenes include a skip in the 50% win rate.
        CHECK(players.scenes == 4);
        CHECK(players.won == 2);
        CHECK(static_cast<double>(players.won) / players.scenes == 0.5);
        CHECK(players.reactionMs.value_or(0) == doctest::Approx(560.0 / 3));
        CHECK(players.timeToKillMs == 300);
        CHECK(players.firstShotAccuracy.value_or(0) == doctest::Approx(2.0 / 3));
        CHECK(players.counterStrafeRate.value_or(0) == doctest::Approx(1.0 / 3));
        CHECK(bots.scenes == 1);
        CHECK(bots.won == 1);
        CHECK_FALSE(bots.reactionMs);
        CHECK(bots.timeToKillMs == 300);
    }
    std::filesystem::remove(path / "drills.sqlite3");
    std::filesystem::remove(path);
}

TEST_CASE("Duel session summary keeps one row per scene and reports D13 stats")
{
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::path(AV_TEST_SCRATCH)
        / ("duel-summary-" + std::to_string(suffix));
    const auto row = [](std::uint32_t scene, bool won, bool skipped) {
        DuelSceneInput input;
        input.session = "match";
        input.mapGeneration = 1;
        input.scene = scene;
        input.sceneId = "scene-" + std::to_string(scene);
        input.map = "ascent";
        input.opponent = "Rival";
        input.won = won;
        input.skipped = skipped;
        input.outcome = skipped ? DuelOutcome::skipped
            : won ? DuelOutcome::elimination : DuelOutcome::timeout;
        return input;
    };
    {
        DrillHistory history(path);
        auto win = row(1, true, false);
        win.damageDealt = 12000;
        win.damageTaken = 3400;
        win.hits = {2, 4, 1};
        win.reactionMs = 180;
        win.timeToKillMs = 420;
        win.firstShotHit = true;
        win.counterStrafe = true;
        history.append_duel(win);
        auto loss = row(2, false, false);
        loss.outcome = DuelOutcome::elimination;
        loss.damageDealt = 6000;
        loss.damageTaken = 10000;
        loss.hits = {1, 2, 0};
        loss.reactionMs = 240;
        loss.firstShotHit = false;
        loss.counterStrafe = false;
        history.append_duel(loss);
        auto skipped = row(3, false, true);
        skipped.damageDealt = 999;
        skipped.reactionMs = 900;
        history.append_duel(skipped);
        history.append_duel(win);
    }
    {
        DrillHistory history(path);
        const auto summary = history.duel_session("match");
        REQUIRE(summary);
        CHECK(summary->scenes == 3);
        CHECK(summary->wins == 1);
        CHECK(summary->losses == 1);
        CHECK(summary->draws == 0);
        CHECK(summary->skipped == 1);
        CHECK(summary->map == "ascent");
        CHECK(summary->opponent == "Rival");
        CHECK(summary->damageDealt == 18000);
        CHECK(summary->damageTaken == 13400);
        CHECK(summary->hits == std::array<std::int64_t, 3>{3, 6, 1});
        CHECK(summary->reactionMs.value_or(0) == doctest::Approx(210));
        CHECK(summary->timeToKillMs.value_or(0) == doctest::Approx(420));
        CHECK(summary->firstShotAccuracy.value_or(0) == doctest::Approx(0.5));
        CHECK(summary->counterStrafeRate.value_or(0) == doctest::Approx(0.5));
        REQUIRE(summary->rounds.size() == 3);
        CHECK(summary->rounds[0].sceneId == "scene-1");
        CHECK(summary->rounds[0].outcome == DuelOutcome::elimination);
        CHECK(summary->rounds[2].outcome == DuelOutcome::skipped);
        CHECK_FALSE(history.duel_session("missing"));
    }
    {
        DrillHistory history(path);
        const auto recent = history.duel_history(2);
        REQUIRE(recent.size() == 2);
        CHECK(recent[0].scene == 3);
        CHECK(recent[1].scene == 2);
    }
    std::filesystem::remove(path / "drills.sqlite3");
    std::filesystem::remove(path);
}

TEST_CASE("Duel history migrates legacy duel_rounds without map_generation")
{
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::path(AV_TEST_SCRATCH)
        / ("duel-history-migrate-" + std::to_string(suffix));
    std::filesystem::create_directories(path);
    const auto dbPath = (path / "drills.sqlite3").u8string();
    sqlite3* db = nullptr;
    REQUIRE(sqlite3_open_v2(reinterpret_cast<const char*>(dbPath.c_str()), &db,
                            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK);
    const char* legacySql =
        "CREATE TABLE duel_rounds ("
        " session TEXT NOT NULL, scene INTEGER NOT NULL, bot INTEGER NOT NULL,"
        " won INTEGER NOT NULL, skipped INTEGER NOT NULL, reaction_ms REAL, ttk_ms REAL,"
        " PRIMARY KEY(session, scene));"
        "INSERT INTO duel_rounds VALUES('old', 1, 0, 1, 0, 150.0, 320.0);"
        "INSERT INTO duel_rounds VALUES('old', 2, 0, 1, 1, 400.0, 500.0);";
    REQUIRE(sqlite3_exec(db, legacySql, nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(db);

    {
        DrillHistory history(path);
        DuelSceneInput row;
        row.session = "old";
        row.mapGeneration = 2;
        row.scene = 1;
        row.reactionMs = 250.0;
        history.append_duel(row);
        const auto [players, bots] = history.duel_stats();
        CHECK(players.scenes == 3);
        CHECK(players.won == 1);
        CHECK(players.reactionMs.value_or(0) == doctest::Approx(200.0));
        CHECK(players.timeToKillMs == 320.0);
        CHECK_FALSE(players.firstShotAccuracy);
        CHECK(bots.scenes == 0);
        const auto recent = history.duel_history(10);
        REQUIRE(recent.size() == 3);
        // The two old rows keep their normal win normalization and land on generation 1.
        CHECK(std::ranges::count_if(recent, [](const auto& record) {
            return record.mapGeneration == 1;
        }) == 2);
        const auto skipped = std::ranges::find_if(recent, [](const auto& record) {
            return record.skipped;
        });
        REQUIRE(skipped != recent.end());
        CHECK_FALSE(skipped->won);
        CHECK(skipped->outcome == DuelOutcome::skipped);
    }
    {
        sqlite3* checkDb = nullptr;
        REQUIRE(sqlite3_open_v2(reinterpret_cast<const char*>(dbPath.c_str()), &checkDb,
                                SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK);
        sqlite3_stmt* version = nullptr;
        REQUIRE(sqlite3_prepare_v2(checkDb, "PRAGMA user_version", -1, &version, nullptr) ==
                SQLITE_OK);
        REQUIRE(sqlite3_step(version) == SQLITE_ROW);
        CHECK(sqlite3_column_int(version, 0) == 2);
        sqlite3_finalize(version);
        sqlite3_close(checkDb);
    }
    {
        DrillHistory reopened(path);
        const auto [players, bots] = reopened.duel_stats();
        CHECK(players.scenes == 3);
        CHECK(players.won == 1);
        CHECK(players.reactionMs.value_or(0) == doctest::Approx(200.0));
        CHECK(players.timeToKillMs == 320.0);
        CHECK(bots.scenes == 0);
    }
    {
        DrillHistory reopened_twice(path);
        const auto [players, bots] = reopened_twice.duel_stats();
        CHECK(players.scenes == 3);
        CHECK(players.won == 1);
        CHECK(players.reactionMs.value_or(0) == doctest::Approx(200.0));
        CHECK(players.timeToKillMs == 320.0);
        CHECK(bots.scenes == 0);
    }
    std::filesystem::remove(path / "drills.sqlite3");
    std::filesystem::remove(path);
}

TEST_CASE("Duel history adds D13 columns to a v1 table without losing rows")
{
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::path(AV_TEST_SCRATCH)
        / ("duel-history-columns-" + std::to_string(suffix));
    std::filesystem::create_directories(path);
    const auto dbPath = (path / "drills.sqlite3").u8string();
    sqlite3* db = nullptr;
    REQUIRE(sqlite3_open_v2(reinterpret_cast<const char*>(dbPath.c_str()), &db,
                            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK);
    const char* v1Sql =
        "CREATE TABLE duel_rounds ("
        " session TEXT NOT NULL, map_generation INTEGER NOT NULL,"
        " scene INTEGER NOT NULL, bot INTEGER NOT NULL,"
        " won INTEGER NOT NULL, skipped INTEGER NOT NULL, reaction_ms REAL, ttk_ms REAL,"
        " PRIMARY KEY(session, map_generation, scene));"
        "INSERT INTO duel_rounds VALUES('v1', 1, 1, 0, 1, 0, 200.0, 500.0);";
    REQUIRE(sqlite3_exec(db, v1Sql, nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(db);

    {
        DrillHistory history(path);
        const auto before = history.duel_stats();
        CHECK(before[0].scenes == 1);
        CHECK(before[0].won == 1);
        CHECK_FALSE(before[0].firstShotAccuracy);
        DuelSceneInput row;
        row.session = "v1";
        row.mapGeneration = 1;
        row.scene = 2;
        row.won = true;
        row.outcome = DuelOutcome::elimination;
        row.map = "bind";
        row.opponent = "Bot";
        row.bot = true;
        row.damageDealt = 10000;
        row.hits = {1, 0, 0};
        row.reactionMs = 150;
        row.firstShotHit = true;
        row.counterStrafe = true;
        history.append_duel(row);
        const auto summary = history.duel_session("v1");
        REQUIRE(summary);
        CHECK(summary->scenes == 2);
        CHECK(summary->wins == 2);
        CHECK(summary->map == "bind");
        CHECK(summary->opponent == "Bot");
        CHECK(summary->firstShotAccuracy.value_or(0) == doctest::Approx(1));
        CHECK(summary->counterStrafeRate.value_or(0) == doctest::Approx(1));
        const auto [players, bots] = history.duel_stats();
        CHECK(players.scenes == 1);
        CHECK(bots.scenes == 1);
        CHECK(bots.won == 1);
        CHECK(bots.firstShotAccuracy.value_or(0) == doctest::Approx(1));
    }
    std::filesystem::remove(path / "drills.sqlite3");
    std::filesystem::remove(path);
}

TEST_CASE("Mirror bot copies player movement with side, depth, delay, reach and solids")
{
    const test::DrillResources resources;
    const auto run_mirror = [&](int side, int depth, double lag, double reach,
                                std::optional<std::vector<double>> solids,
                                double strafe, double forward, int steps) {
        auto file = base_drill(10);
        file.doc.rules.playerMovable = true;
        file.doc.playerSpawn.position = {0, 0, 8};
        file.doc.playerSpawn.yaw = 0;
        auto actor = sphere_actor("mirror");
        actor.body.shape = BodyShape::humanoid;
        av::sim::ReplayBehavior replay;
        replay.live = 1;
        replay.tx = 0.0;
        replay.tz = 1.0;
        replay.side = side;
        replay.depth = depth;
        replay.lag = lag;
        replay.reach = reach;
        replay.maxSpeed = 14.0;
        replay.solids = solids.value_or(std::vector<double>{});
        replay.bounds = std::vector<double>{-20.0, 20.0, -20.0, 20.0};
        actor.behaviors.push_back({av::sim::BehaviorKind::replay, replay});
        file.doc.actors.push_back(actor);
        file.doc.spawners.push_back(fixed_spawner("only", actor, {0, 0, -6}));
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 11});
        DrillInput input;
        input.movement.strafe = strafe;
        input.movement.forward = forward;
        for (int i = 0; i < steps; ++i) {
            round.step(input);
        }
        REQUIRE(round.bots().size() == 1);
        return std::pair{round.player().position, round.bots()[0].position};
    };

    // Player strafes right (+x): same side moves +x, flip moves -x.
    const auto [playerSame, botSame] = run_mirror(1, -1, 0.0, 1.0, std::nullopt, 1.0, 0.0, 48);
    CHECK(playerSame.x > 1.0);
    CHECK(botSame.x == doctest::Approx(playerSame.x).epsilon(0.02));

    const auto [playerFlip, botFlip] = run_mirror(-1, -1, 0.0, 1.0, std::nullopt, 1.0, 0.0, 48);
    CHECK(botFlip.x == doctest::Approx(-playerFlip.x).epsilon(0.02));

    // Reach 1.5 scales displacement, and delay 0.25 s (32 ticks) holds bot near origin at tick 30.
    const auto [playerReach, botReach] = run_mirror(1, -1, 0.0, 1.5, std::nullopt, 1.0, 0.0, 48);
    CHECK(botReach.x == doctest::Approx(playerReach.x * 1.5).epsilon(0.03));

    const auto [playerEarly, botDelayed] = run_mirror(1, -1, 0.25, 1.0, std::nullopt, 1.0, 0.0, 30);
    CHECK(playerEarly.x > 0.5);
    CHECK(std::abs(botDelayed.x) < 0.01);

    // Depth away vs toward when player walks forward (-z).
    const auto [playerToward, botToward] = run_mirror(1, -1, 0.0, 1.0, std::nullopt, 0.0, 1.0, 48);
    const auto [playerAway, botAway] = run_mirror(1, 1, 0.0, 1.0, std::nullopt, 0.0, 1.0, 48);
    CHECK(playerToward.z < 8.0);
    CHECK(botToward.z > -6.0);
    CHECK(botAway.z < -6.0);

    // Box solid at x = 1.0, z = -6.0 (halfW = 0.5, halfD = 2.0) blocks bot before x = 0.1 (radius 0.4).
    const auto [playerBox, botBox] = run_mirror(
        1, -1, 0.0, 1.0, std::vector<double>{1.0, -6.0, 0.5, 2.0, 1.0, 0.0}, 1.0, 0.0, 80);
    CHECK(playerBox.x > 1.5);
    CHECK(botBox.x <= 0.11);
}

TEST_CASE("Bots with leaveAfter expire at the exact timeout")
{
    const test::DrillResources resources;
    auto file = base_drill(10);
    auto actor = sphere_actor("leaver");
    actor.leaveAfter = 2.0;
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    actor.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(actor);
    file.doc.spawners.push_back(fixed_spawner("only", actor, {0, 1.5, -8}));
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 1});

    // Spawner spawnDelay = 1/64 s = 2 ticks -> bornTick = 2.
    while (round.tick() < 257) {
        round.step({});
    }
    REQUIRE(round.bots().size() == 1);
    CHECK(round.bots()[0].bornTick == 2);
    CHECK(round.bots()[0].alive);
    CHECK(round.bots()[0].visible);
    CHECK(round.result().expired == 0);

    round.step({}); // tick 258: (258 - 2) / 128 == 2.0 s -> expires.
    CHECK_FALSE(round.bots()[0].alive);
    CHECK_FALSE(round.bots()[0].visible);
    CHECK(round.result().expired == 1);
}

TEST_CASE("High HP humanoid bot and dotBody sphere take exact hit counts")
{
    const test::DrillResources resources;
    // Dot with dotBody = true centered at eye height (head zone) takes 40 body dmg instead of 160 head dmg.
    {
        auto file = base_drill(10);
        auto dot = sphere_actor("dot");
        dot.body.headSize = 0.2;
        dot.body.radius = 0.2;
        dot.health = 150;
        dot.dotBody = true;
        RespawnBehavior never;
        never.delay = {0, 0};
        never.mode = "never";
        dot.behaviors.push_back({BehaviorKind::respawn, never});
        file.doc.actors.push_back(dot);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        const auto probe = DrillRound(file, test::rules, resources.bodies, resources.movement,
                                      resources.weapons, world.collision, world.projectiles);
        const auto eye = probe.pose().eye;
        file.doc.spawners.push_back(fixed_spawner("only", dot, {eye.x, eye.y, eye.z - 8}));
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 7});

        auto shoot_once = [&]() {
            DrillInput in;
            in.fire = true;
            round.step(in);
            const auto shotHits = std::vector<av::sim::DrillHit>(round.hits().begin(), round.hits().end());
            for (int i = 0; i < 40; ++i) {
                round.step({});
            }
            return shotHits;
        };
        round.step({});
        round.step({});
        REQUIRE(round.bots().size() == 1);
        const auto hit1 = shoot_once();
        REQUIRE(hit1.size() == 1);
        CHECK(hit1[0].damage == doctest::Approx(40.0));
        CHECK(round.bots()[0].health == doctest::Approx(110.0));
        CHECK(round.bots()[0].alive);

        shoot_once();
        shoot_once();
        CHECK(round.bots()[0].health == doctest::Approx(30.0));
        CHECK(round.bots()[0].alive);

        shoot_once();
        CHECK_FALSE(round.bots()[0].alive);
        CHECK(round.result().kills == 1);
    }

    // Humanoid bot with 1000 HP survives 6 Vandal headshots (960 dmg) and dies on the 7th (1120 dmg).
    {
        auto file = base_drill(20);
        auto tank = sphere_actor("tank");
        tank.body.shape = BodyShape::humanoid;
        tank.body.headSize = 1;
        tank.health = 1000;
        RespawnBehavior never;
        never.delay = {0, 0};
        never.mode = "never";
        tank.behaviors.push_back({BehaviorKind::respawn, never});
        file.doc.actors.push_back(tank);
        // Compute exact pitch to aim at the humanoid head sphere center (shape[10]).
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        file.doc.spawners.push_back(fixed_spawner("only", tank, {0, 0, -8}));
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 7});
        round.step({});
        round.step({});
        REQUIRE(round.bots().size() == 1);
        DrillBodies::Shapes buffer;
        const auto shapes = resources.bodies.place(tank.body, {round.bots()[0].position}, buffer);
        const auto delta = shapes[10].center - round.pose().eye;
        const double headPitch = std::atan2(delta.y, std::hypot(delta.x, delta.z));
        const double headYaw = std::atan2(-delta.x, -delta.z);
        for (int s = 0; s < 6; ++s) {
            DrillInput in;
            in.movement.view = {headYaw, headPitch};
            in.fire = true;
            round.step(in);
            REQUIRE(round.hits().size() == 1);
            CHECK(round.hits()[0].zone == av::sim::HitZone::head);
            CHECK(round.hits()[0].damage == doctest::Approx(160.0));
            for (int i = 0; i < 40; ++i) {
                round.step({});
            }
        }
        CHECK(round.bots()[0].health == doctest::Approx(40.0));
        CHECK(round.bots()[0].alive);
        CHECK(round.result().kills == 0);

        DrillInput fin;
        fin.movement.view = {headYaw, headPitch};
        fin.fire = true;
        round.step(fin);
        CHECK_FALSE(round.bots()[0].alive);
        CHECK(round.result().kills == 1);
    }
}

TEST_CASE("Knife swing hits a bot in reach 0.18 s later (melee-hits-v1)")
{
    const test::DrillResources resources;
    const auto run = [&](double distance) {
        auto file = base_drill(20);
        file.doc.rules.weapon = "melee";
        auto bot = sphere_actor("bot");
        bot.body.shape = BodyShape::humanoid;
        bot.health = 1000;
        RespawnBehavior never;
        never.delay = {0, 0};
        never.mode = "never";
        bot.behaviors.push_back({BehaviorKind::respawn, never});
        file.doc.actors.push_back(bot);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        file.doc.spawners.push_back(fixed_spawner("only", bot, {0, 0, -distance}));
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 7});
        for (int i = 0; i < 80; ++i) round.step({}); // past the knife draw
        REQUIRE(round.bots().size() == 1);
        DrillInput swing;
        swing.fire = true;
        round.step(swing);
        int ticks = 0;
        std::optional<DrillMeleeHit> hit;
        for (; ticks < 40 && !hit; ++ticks) {
            round.step({});
            if (!round.melee_hits().empty()) hit = round.melee_hits().front();
        }
        return std::tuple{hit, ticks, round.bots()[0].health};
    };
    const auto [near, ticks, health] = run(1.0);
    REQUIRE(near);
    REQUIRE(near->actor);
    CHECK(ticks * tick_seconds == doctest::Approx(.18).epsilon(.15));
    CHECK(near->damage == doctest::Approx(near->backstab ? 100.0 : 50.0));
    CHECK(health == doctest::Approx(1000.0 - near->damage));
    const auto [far, farTicks, farHealth] = run(3.0);
    REQUIRE(far);
    CHECK_FALSE(far->actor);
    CHECK(farHealth == doctest::Approx(1000.0));
}

TEST_CASE("Shield and heal kill refills follow refill-split-v1 rules")
{
    const test::DrillResources resources;
    const auto run_refill = [&](std::optional<bool> healOnKill, double healAmount,
                                std::optional<bool> shieldOnKill,
                                std::optional<double> shieldAmount) {
        auto file = base_drill(20);
        file.doc.rules.healOnKill = healOnKill;
        if (healAmount > 0) {
            file.doc.rules.extras["healAmount"] = healAmount;
        }
        file.doc.rules.shieldOnKill = shieldOnKill;
        file.doc.rules.shieldAmount = shieldAmount;

        // One accurate shooter off to the side wounds the player once, then a sphere sits at aim center.
        auto shooterActor = sphere_actor("shooter");
        shooterActor.body.shape = BodyShape::humanoid;
        ShooterBehavior shooter;
        shooter.difficulty = "hard";
        shooter.reaction = {0.05, 0.05};
        shooter.aimErrorDeg = 0;
        shooter.maxRangeM = 40;
        shooterActor.behaviors.push_back({BehaviorKind::shooter, shooter});
        file.doc.actors.push_back(shooterActor);
        auto spShooter = fixed_spawner("shooter", shooterActor, {6, 0, -6});
        spShooter.faceTarget = true;
        file.doc.spawners.push_back(spShooter);

        auto targetActor = sphere_actor("target");
        targetActor.body.headSize = 0.25;
        targetActor.body.radius = 0.25;
        targetActor.health = 100;
        file.doc.actors.push_back(targetActor);

        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        const auto probe = DrillRound(file, test::rules, resources.bodies, resources.movement,
                                      resources.weapons, world.collision, world.projectiles);
        const auto eye = probe.pose().eye;
        file.doc.spawners.push_back(fixed_spawner("target", targetActor, {eye.x, eye.y, eye.z - 8}));

        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 3});
        // Wait until shooter wounds us (armor < 50), then shoot target dead center.
        while (!round.result().complete && round.armor().value_or(50.0) >= 50.0 && round.tick() < 400) {
            round.step({});
        }
        const double hpBefore = round.health();
        const double armorBefore = round.armor().value_or(0.0);
        REQUIRE(armorBefore < 50.0);

        DrillInput in;
        in.fire = true;
        round.step(in);
        REQUIRE(round.result().kills == 1);
        return std::tuple{hpBefore, armorBefore, round.health(), round.armor().value_or(0.0)};
    };

    // 1. shieldOnKill = true, shieldAmount = 15, healOnKill = false -> +15 armor, no HP heal.
    {
        const auto [hp0, sh0, hp1, sh1] = run_refill(false, 0.0, true, 15.0);
        CHECK(hp1 <= hp0 + 0.01);
        CHECK(sh1 == doctest::Approx(std::min(50.0, sh0 + 15.0)));
    }
    // 2. Partial heal (healAmount = 25) without shieldOnKill -> +25 HP, no armor refill.
    {
        const auto [hp0, sh0, hp1, sh1] = run_refill(true, 25.0, std::nullopt, std::nullopt);
        CHECK(hp1 == doctest::Approx(std::min(100.0, hp0 + 25.0)));
        CHECK(sh1 == doctest::Approx(sh0));
    }
    // 3. Legacy full heal (healOnKill = true, no shieldOnKill, no healAmount) -> full HP and full armor.
    {
        const auto [hp0, sh0, hp1, sh1] = run_refill(true, 0.0, std::nullopt, std::nullopt);
        CHECK(hp1 == doctest::Approx(100.0));
        CHECK(sh1 == doctest::Approx(50.0));
    }
    // 4. shieldOnKill = true (full), healOnKill = false -> full armor, HP unchanged.
    {
        const auto [hp0, sh0, hp1, sh1] = run_refill(false, 0.0, true, std::nullopt);
        CHECK(hp1 <= hp0 + 0.01);
        CHECK(sh1 == doctest::Approx(50.0));
    }
}

TEST_CASE("Hunter navigation grid, BFS field, walk height and pathfinder match upstream rules")
{
    using namespace av::sim::drill_detail;

    ReplayBehavior replay;
    replay.gridKey = "test:nav1";
    replay.bounds = {-10.0, 10.0, -10.0, 10.0};
    // Center wall at (0, 0) spanning x in [-3, 3], z in [-0.5, 0.5]
    replay.solids = {0.0, 0.0, 3.0, 0.5, 1.0, 0.0};

    HunterSharedState shared;
    auto& grid = aim_rush_grid(shared, replay);
    CHECK(grid.w == 40);
    CHECK(grid.h == 40);
    CHECK(grid.block[static_cast<std::size_t>(aim_rush_cell(grid, 0.0, 0.0))] == 1);
    CHECK(grid.block[static_cast<std::size_t>(aim_rush_cell(grid, 0.0, 0.85))] == 1);
    CHECK(grid.block[static_cast<std::size_t>(aim_rush_cell(grid, 5.0, 0.0))] == 0);
    CHECK_FALSE(aim_rush_clear(grid, 0.0, -3.0, 0.0, 3.0));
    CHECK(aim_rush_clear(grid, 5.0, -3.0, 5.0, 3.0));

    const auto& field = aim_rush_field(grid, 0.0, 4.0, 0, "");
    const double startDist = field[static_cast<std::size_t>(aim_rush_cell(grid, 0.0, -4.0))];
    CHECK(std::isfinite(startDist));
    // Going straight through z = 0 is blocked; path must detour around |x| > 3.45.
    CHECK(startDist > 16.0);

    HunterH2State h2;
    const double d = aim_h2_path(grid, h2, 0, 0.0, 4.0, {0.0, 0.0, -4.0}, "h2:0,400");
    CHECK(d == doctest::Approx(startDist));
    CHECK(std::abs(h2.wx) > 0.5); // steers toward corner around box
    CHECK_FALSE(aim_h2_stuck(h2, d, 0, tick_seconds));
    CHECK(aim_h2_stuck(h2, d, 130, tick_seconds)); // > 1.0s without progress

    // Walk grid step-up <= 0.6 and drop <= 2.5 validation
    DecodedWalkGrid raw;
    raw.x0 = -5.0;
    raw.z0 = -5.0;
    raw.c = 0.5;
    raw.w = 20;
    raw.h = 20;
    raw.block.assign(400, 0);
    raw.hgt.assign(400, 0.0);
    for (int gz = 0; gz < 20; ++gz) {
        for (int gx = 0; gx < 20; ++gx) {
            const int idx = gz * 20 + gx;
            if (gx == 10 && gz < 12) {
                raw.hgt[static_cast<std::size_t>(idx)] = 0.7; // ledge > 0.6 m climb from 0
            } else if (gx > 12) {
                raw.hgt[static_cast<std::size_t>(idx)] = 0.5; // 0.5 m step-up <= 0.6 m
            }
        }
    }
    ReplayBehavior walkReplay;
    walkReplay.gridKey = "test:walk1";
    walkReplay.walk = pack_walk(raw);
    auto& wgrid = aim_rush_grid(shared, walkReplay);
    CHECK(wgrid.hasWalk);
    const int fromCell = aim_rush_cell(wgrid, -0.25, -2.0); // gx = 9, y = 0.0
    const int highCell = aim_rush_cell(wgrid, 0.25, -2.0);  // gx = 10, y = 0.7
    const int lowCell = aim_rush_cell(wgrid, 1.75, -2.0);   // gx = 13, y = 0.5
    CHECK_FALSE(aim_rush_step(wgrid, fromCell, highCell));
    CHECK(aim_rush_step(wgrid, highCell, fromCell)); // drop 0.7 <= 2.5
    CHECK(aim_rush_step(wgrid, fromCell, lowCell));  // climb 0.5 <= 0.6
    HunterBotState wst;
    const double fy = aim_rush_walk_y(wgrid, 1.75, -2.0, wst, tick_seconds, 0.0);
    CHECK(fy == doctest::Approx(0.5).epsilon(0.05));
    double ox = 0.25;
    double oz = -2.0;
    aim_rush_walk_move(wgrid, {-0.25, 0.0, -2.0}, ox, oz);
    CHECK(ox == doctest::Approx(-0.25)); // blocked from stepping up 0.7m

    Bot b;
    SceneActor act;
    act.id = "actor-2";
    b.actor = &act;
    CHECK(aim_rush_lane(b) == -1);
    act.id = "actor-3";
    CHECK(aim_rush_lane(b) == 1);
}

TEST_CASE("Hunter v1 navigates around solid box to holdRange and honors v2 chaos=0 determinism")
{
    const test::DrillResources resources;

    // 1. Hunter v1 in a box arena reaches hunterHold without passing through the center box.
    {
        StudioDrill drill = new_drill("range");
        drill["round"]["goal"] = "score";
        drill["round"]["time"] = 30;
        drill["round"]["move"] = true;
        drill["start"] = {{"x", 0.0}, {"y", 0.0}, {"z", 8.0}, {"facing", 0.0}};

        auto box = new_block("box", {0.0, 0.0, 0.0});
        box["w"] = 4.0;
        box["d"] = 1.5;
        box["h"] = 2.5;
        drill["items"].push_back(box);

        auto h1 = new_bot("hunter", {0.0, 0.0, -10.0});
        h1["hunterV"] = 1;
        h1["hunterFight"] = false;
        h1["hunterHold"] = 6;
        h1["shoots"] = "off";
        h1["delay"] = 0.05;
        drill["items"].push_back(h1);

        const auto compiled = compile(drill, 1);
        DrillFile file;
        file.doc = compiled.doc;
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 1});

        bool sawSpawn = false;
        bool passedBox = false;
        double minDist = 1e9;
        for (int t = 0; t < 512; ++t) {
            round.step({});
            if (!round.bots().empty() && round.bots()[0].alive) {
                sawSpawn = true;
                const auto p = round.bots()[0].position;
                // Must never clip inside the 4m x 1.5m box.
                CHECK_FALSE((std::abs(p.x) < 1.95 && std::abs(p.z) < 0.7));
                if (p.z > 0.8) {
                    passedBox = true;
                }
                minDist = std::min(minDist, std::hypot(p.x - 0.0, p.z - 8.0));
            }
        }
        CHECK(sawSpawn);
        CHECK(passedBox);
        CHECK(minDist < 6.5);
        CHECK(minDist > 4.0); // stops when it sees player within hunterHold = 6 m
    }

    // 2. Hunter v2 with hunterChaos = 0 repeats the exact same trajectory twice and withholds fire while running.
    {
        StudioDrill drill = new_drill("range");
        drill["round"]["goal"] = "score";
        drill["round"]["time"] = 30;
        drill["round"]["move"] = true;
        drill["start"] = {{"x", 0.0}, {"y", 0.0}, {"z", 8.0}, {"facing", 0.0}};

        auto h2 = new_bot("hunter", {0.0, 0.0, -10.0});
        h2["hunterV"] = 2;
        h2["hunterDots"] = {{{"x", 2.0}, {"z", -2.0}}};
        h2["hunterVias"] = {{{"x", 4.0}, {"z", -6.0}}};
        h2["hunterMoves"] = {"wide"};
        h2["hunterAfter"] = {"hold"};
        h2["hunterFights"] = {"crouch"};
        h2["hunterChaos"] = 0;
        h2["shoots"] = "gold";
        h2["delay"] = 0.05;
        drill["items"].push_back(h2);

        const auto compiled = compile(drill, 42);
        DrillFile file;
        file.doc = compiled.doc;
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);

        auto runOnce = [&]() {
            DrillRound round(file, test::rules, resources.bodies, resources.movement,
                             resources.weapons, world.collision, world.projectiles, {.seed = 42});
            std::vector<std::array<double, 5>> trace;
            int shotsEarly = 0;
            int shotsLate = 0;
            for (int t = 0; t < 560; ++t) {
                round.step({});
                if (!round.bots().empty() && round.bots()[0].alive) {
                    const auto& b = round.bots()[0];
                    trace.push_back({b.position.x, b.position.y, b.position.z, b.yaw, b.crouch});
                }
                if (t < 80) {
                    shotsEarly += static_cast<int>(round.enemy_shots().size());
                } else {
                    shotsLate += static_cast<int>(round.enemy_shots().size());
                }
            }
            return std::tuple{trace, shotsEarly, shotsLate};
        };

        const auto [traceA, earlyA, lateA] = runOnce();
        const auto [traceB, earlyB, lateB] = runOnce();
        REQUIRE(traceA.size() > 300);
        CHECK(traceA.size() == traceB.size());
        CHECK(earlyA == 0); // does not fire while running in
        CHECK(lateA > 0);   // fires after arriving + peeking
        CHECK(earlyB == 0);
        CHECK(lateB == lateA);
        for (std::size_t i = 0; i < traceA.size(); ++i) {
            for (int k = 0; k < 5; ++k) {
                CHECK(traceA[i][k] == doctest::Approx(traceB[i][k]).epsilon(1e-12));
            }
        }
        // Ended crouched while shooting
        CHECK(traceA.back()[4] > 0.9);
    }

    // 3. Hunter v1 rush mode expires (leaveAt) when reaching player.
    {
        StudioDrill drill = new_drill("range");
        drill["round"]["goal"] = "score";
        drill["round"]["time"] = 30;
        drill["start"] = {{"x", 0.0}, {"y", 0.0}, {"z", 4.0}, {"facing", 0.0}};

        auto rush = new_bot("hunter", {0.0, 0.0, 0.0});
        rush["hunterV"] = 1;
        rush["hunterFight"] = "rush";
        rush["shoots"] = "off";
        rush["back"] = false;
        rush["delay"] = 0.05;
        drill["items"].push_back(rush);

        const auto compiled = compile(drill, 1);
        DrillFile file;
        file.doc = compiled.doc;
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 1});
        bool vanished = false;
        bool spawned = false;
        for (int t = 0; t < 256; ++t) {
            round.step({});
            if (!round.bots().empty()) {
                if (round.bots()[0].alive) {
                    spawned = true;
                } else if (spawned) {
                    vanished = true;
                    break;
                }
            }
        }
        CHECK(spawned);
        CHECK(vanished);
    }
}

TEST_CASE("Sway and decay behaviors animate target offset, scale, and expiry")
{
    const test::DrillResources resources;
    auto file = base_drill(3.0);
    auto actor = sphere_actor("target");
    SwayBehavior sway;
    sway.amplitude = {1.0, 0.5};
    sway.frequency = 0.5;
    sway.unit = "hz";
    DecayBehavior decay;
    decay.lifetime = 1.0;
    decay.growTime = 0.1;
    decay.minScale = 0.5;
    actor.behaviors.push_back({BehaviorKind::sway, sway});
    actor.behaviors.push_back({BehaviorKind::decay, decay});
    file.doc.actors.push_back(actor);
    file.doc.spawners.push_back(fixed_spawner("sp", actor, {0, 2, -6}));
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 7});
    bool sawOffset = false, sawGrow = false, sawExpired = false;
    for (int i = 0; i < 200; ++i) {
        round.step({});
        if (!round.bots().empty()) {
            const auto& b = round.bots()[0];
            if (b.alive) {
                if (std::abs(b.offset.x) > 0.05 || std::abs(b.offset.y) > 0.05) sawOffset = true;
                if (b.scale > 0.08 && b.scale < 1.0) sawGrow = true;
            } else if (sawOffset) {
                sawExpired = true;
                CHECK(b.scale == doctest::Approx(0.0));
                break;
            }
        }
    }
    CHECK(sawOffset);
    CHECK(sawGrow);
    CHECK(sawExpired);
}

TEST_CASE("Orbit strafe keeps bot on circle radius around center")
{
    const test::DrillResources resources;
    auto file = base_drill(5.0);
    auto actor = sphere_actor("orbiter");
    actor.body.shape = BodyShape::humanoid;
    StrafeBehavior strafe;
    strafe.speed = {5.4, 5.4};
    strafe.travel = {7.0, 7.0};
    strafe.counterStrafe = true;
    strafe.extras["orbit"] = {
        {"center", {{"x", 0.0}, {"z", 0.0}}},
        {"radius", 6.0},
        {"move", {1.0, 1.5}},
        {"stop", {0.2, 0.3}},
        {"flip", 0.5}
    };
    actor.behaviors.push_back({BehaviorKind::strafe, strafe});
    file.doc.actors.push_back(actor);
    file.doc.spawners.push_back(fixed_spawner("sp", actor, {0, 0, -6}));
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 13});
    double maxRadiusErr = 0.0;
    bool moved = false;
    for (int i = 0; i < 256; ++i) {
        round.step({});
        if (!round.bots().empty() && round.bots()[0].alive) {
            const auto& p = round.bots()[0].position;
            const double r = std::hypot(p.x, p.z);
            maxRadiusErr = std::max(maxRadiusErr, std::abs(r - 6.0));
            if (std::abs(p.x) > 0.5) moved = true;
        }
    }
    CHECK(moved);
    CHECK(maxRadiusErr < 0.15);
}

TEST_CASE("AirHop strafe and jumpPads launch bot and player")
{
    const test::DrillResources resources;
    auto file = base_drill(5.0);
    file.doc.rules.playerMovable = true;
    file.doc.rules.extras["jumpPads"] = nlohmann::json::array({
        {{"x", 0.0}, {"z", 0.0}, {"r", 1.5}, {"vy", 15.0}, {"push", 3.0}}
    });
    auto actor = sphere_actor("airbot");
    actor.body.shape = BodyShape::humanoid;
    StrafeBehavior strafe;
    strafe.speed = {9.0, 12.0};
    strafe.travel = {7.0, 7.0};
    strafe.counterStrafe = true;
    strafe.extras["airHop"] = {
        {"speed", {9.0, 12.0}},
        {"hopVy", 5.2},
        {"gravity", 18.0},
        {"padVy", 14.0},
        {"padSpeed", 7.0},
        {"padChance", 0.15},
        {"box", 9.5},
        {"pads", {{0.0, -8.5}, {0.0, 8.5}, {-8.5, 0.0}, {8.5, 0.0}}}
    };
    actor.behaviors.push_back({BehaviorKind::strafe, strafe});
    file.doc.actors.push_back(actor);
    file.doc.spawners.push_back(fixed_spawner("sp", actor, {3, 0, -7}));
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                     world.collision, world.projectiles, {.seed = 21});
    bool botAirborne = false;
    bool playerLaunched = false;
    for (int i = 0; i < 64; ++i) {
        round.step({});
        if (!round.player().grounded && round.player().velocity.y > 5.0) {
            playerLaunched = true;
        }
        if (!round.bots().empty() && round.bots()[0].offset.y > 0.1) {
            botAirborne = true;
        }
    }
    CHECK(playerLaunched);
    CHECK(botAirborne);
}

TEST_CASE("Tracking counters record covered, coveredHead, trackPct, and trackMs")
{
    const test::DrillResources resources;
    const auto run_tracking = [&](bool pct, bool ms) {
        auto file = base_drill(1.0);
        file.doc.rules.scoring = "tracking";
        file.doc.rules.fireMode = "hold";
        file.doc.rules.extras["targetsInvincible"] = true;
        file.doc.rules.extras["trackingZones"] = true;
        file.doc.rules.extras["trackNoFire"] = true;
        if (pct) file.doc.rules.extras["trackPct"] = true;
        if (ms) file.doc.rules.extras["trackMs"] = true;
        auto actor = sphere_actor("sphere");
        file.doc.actors.push_back(actor);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        const auto probe = DrillRound(file, test::rules, resources.bodies, resources.movement,
                                      resources.weapons, world.collision, world.projectiles);
        const auto eye = probe.pose().eye;
        file.doc.spawners.push_back(fixed_spawner("sp", actor, {eye.x, eye.y, eye.z - 6}));
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 1});
        DrillInput input;
        input.fire = true;
        while (!round.result().complete) {
            round.step(input);
        }
        return round.result();
    };
    const auto pctRes = run_tracking(true, false);
    CHECK(pctRes.covered > 0);
    CHECK(pctRes.coveredHead == pctRes.covered);
    CHECK(pctRes.trackingZones);
    CHECK(pctRes.trackPct);
    CHECK_FALSE(pctRes.trackMs);
    CHECK(pctRes.score == doctest::Approx(
        std::min(100.0, std::round(static_cast<double>(pctRes.covered + pctRes.coveredHead)
            / 128.0 * 100.0))));

    const auto msRes = run_tracking(false, true);
    CHECK(msRes.trackMs);
    CHECK_FALSE(msRes.trackPct);
    CHECK(msRes.score == doctest::Approx(
        std::round(static_cast<double>(msRes.coveredHead * 2) / 128.0 * 1000.0)));
}

TEST_CASE("No-gun tracking damage drains a held bot's HP until it dies (track-nogun-v1)")
{
    const test::DrillResources resources;
    const auto run = [&](double dps, bool fire) {
        auto file = base_drill(2.0);
        file.doc.rules.scoring = "tracking";
        file.doc.rules.fireMode = "hold";
        file.doc.rules.extras["trackNoFire"] = true;
        if (dps > 0) file.doc.rules.extras["trackDamage"] = dps;
        else file.doc.rules.extras["targetsInvincible"] = true;
        auto actor = sphere_actor("sphere");
        actor.health = 150;
        file.doc.actors.push_back(actor);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        const auto probe = DrillRound(file, test::rules, resources.bodies, resources.movement,
                                      resources.weapons, world.collision, world.projectiles);
        const auto eye = probe.pose().eye;
        file.doc.spawners.push_back(fixed_spawner("sp", actor, {eye.x, eye.y, eye.z - 6}));
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 1});
        DrillInput input;
        input.fire = fire;
        int ticks = 0, deadAt = -1;
        while (!round.result().complete) {
            round.step(input);
            ++ticks;
            if (deadAt < 0 && round.result().kills > 0) deadAt = ticks;
        }
        return std::pair{round.result(), deadAt};
    };
    const auto [hit, deadAt] = run(300, true);   // 150 HP at 300 HP/s = 0.5 s on target
    CHECK(hit.kills >= 2);                       // it comes back and dies again
    CHECK(hit.shots == 0);                       // no gun: nothing is fired
    CHECK(deadAt == doctest::Approx(64).epsilon(0.05));
    CHECK(run(0, true).first.kills == 0);       // Damage off: can't die (old tracking)
    CHECK(run(300, false).first.kills == 0);    // not holding fire: no damage
}

TEST_CASE("Use rides Fracture's B rope to the top (player-ropes-v1)")
{
    const test::DrillResources resources;
    auto file = base_drill(30);
    file.doc.blocks.clear();
    file.doc.environment.map = "canyon";
    file.doc.rules.playerMovable = true;
    // B-site ascender bottom point (capsule centre) is (-51.808, 6.3861, -100.7684).
    file.doc.playerSpawn.position = {-51.2, 6.3861 - 0.98, -100.7684};
    file.doc.playerSpawn.yaw = std::numbers::pi / 2; // facing -x, at the rope
    if (!std::filesystem::is_regular_file(test::upstream() / "app/site/aim-maps/canyon.ropes.json")) return;
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    REQUIRE_FALSE(world.collision.ropes().empty());
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 7});
    DrillInput look;
    look.movement.view = {std::numbers::pi / 2, 0};
    for (int i = 0; i < 64; ++i) round.step(look);
    const double startY = round.player().position.y;
    REQUIRE(round.rope_hint());
    CHECK_FALSE(round.rope_hint()->attached);
    auto use = look;
    use.use = true;
    round.step(use);
    REQUIRE(round.rope_hint());
    CHECK(round.rope_hint()->attached);
    CHECK_FALSE(round.rope_hint()->canDetach); // F only lets go after 0.6 s
    auto climb = look;
    climb.movement.view.pitch = 1.0;
    climb.movement.forward = 1;
    double top = startY;
    for (int i = 0; i < 128 * 3; ++i) {
        round.step(climb);
        top = std::max(top, round.player().position.y);
    }
    CHECK(top > startY + 3.5); // rope rises ~4.9 m
    for (int i = 0; i < 256; ++i) round.step(climb); // walk off the top onto B's upper floor
    MESSAGE("top=" << top << " end=" << round.player().position.y);
    CHECK(round.player().position.y > startY + 3.5);
}

TEST_CASE("Dispatcher firstDelay holds the first appearance (aim-dispatch-first)")
{
    const test::DrillResources resources;
    const auto firstSpawn = [&](std::optional<double> delay) {
        auto file = base_drill(5);
        file.doc.actors.push_back(sphere_actor("copy"));
        using nlohmann::json;
        json node{{"id", "d1"}, {"interval", {0, 0}}, {"maxAlive", 1}, {"total", 1},
                  {"routes", json::array({{{"templateId", "copy"}, {"at", {{"x", 0}, {"y", 1}, {"z", -8}}}}})}};
        if (delay) node["firstDelay"] = {*delay, *delay};
        file.doc.extras["dispatchers"] = json::array({node});
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement, resources.weapons,
                         world.collision, world.projectiles, {.seed = 5});
        while (round.tick() < 640) {
            round.step({});
            for (const auto& spawn : round.spawns()) {
                if (spawn.templateId == "copy") return round.result().time;
            }
        }
        return -1.0;
    };
    CHECK(firstSpawn(std::nullopt) < 0.1);
    CHECK(firstSpawn(1.5) == doctest::Approx(1.5).epsilon(0.02));
}

// copycat-hitbox-v1 / raze-bot-anim-v1: the hitboxes play the copycat and Raze bot clips the body
// is drawn with (the drawn head is pulled to the head hitbox, so a standing hitbox bent the neck).
TEST_CASE("Drill bodies follow copycat slide / Dismiss and Raze bot clips")
{
    const auto bodies = DrillBodies::load(
        std::filesystem::path(AV_TEST_SOURCE_ROOT) / "data/rulesets/upstream-drills.json");
    ActorBody body;
    body.shape = BodyShape::humanoid;
    body.headSize = 1;
    body.weapon = "vandal";
    DrillBodies::Shapes standBuf, slideBuf, dismissBuf, razeBuf, jumpBuf;
    DrillBodies::Pose stand{{0, 0, -8}};
    const double standHead = bodies.place(body, stand, standBuf)[10].center.y;

    auto slide = stand;
    slide.ccMs = 2;
    slide.ccMst = .4;
    slide.velocity = {0, 0, -6};
    slide.hasVelocity = true;
    const double slideHead = bodies.place(body, slide, slideBuf)[10].center.y;
    if (slideHead == standHead) {
        MESSAGE("copycat clips not found (original/app/site/local/copycat-anims)");
        return;
    }
    CHECK(slideHead < standHead - .3);

    auto dismiss = stand;
    dismiss.ccMs = 8;
    dismiss.ccMst = .5;
    CHECK(bodies.place(body, dismiss, dismissBuf)[10].center != bodies.place(body, stand, standBuf)[10].center);

    const auto* clips = bodies.raze_clips();
    REQUIRE(clips != nullptr);
    CHECK(clips->duration("u.throw") == doctest::Approx(1.5));
    auto anim = std::make_shared<RazeAnim>();
    anim->lower = {{"l.jump", .4, 1.0}};
    anim->from = {"u.equip", .5};
    anim->to = {"u.idle", 0};
    anim->upperWeight = .5;
    anim->pitch = -.3;
    auto raze = stand;
    raze.raze = anim;
    const auto razeShapes = bodies.place(body, raze, razeBuf);
    auto jump = stand;
    jump.airPhase = 1;
    jump.airTime = .4;
    const auto jumpShapes = bodies.place(body, jump, jumpBuf);
    for (const auto& s : razeShapes) {
        CHECK(std::isfinite(s.center.x));
        CHECK(std::isfinite(s.center.y));
    }
    CHECK(razeShapes[10].center.y > 1.2);
    CHECK(razeShapes[10].center.y < 2.1);
    CHECK(razeShapes[10].center != jumpShapes[10].center);
}

TEST_CASE("Cypher Trapwire, Cyber Cage, and Spycam")
{
    const test::DrillResources resources;
    auto file = base_drill(20.0);
    file.doc.rules.playerMovable = true;
    file.doc.playerSpawn = {0.0, 0.0, 0.0, 0.0};
    // Floor at y=0 and two parallel walls at x=-3 and x=+3 (6m apart, within 15m Trapwire max length).
    std::vector<ProjectileTriangle> tris;
    const auto add_quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        tris.push_back({{a, b, c}, ShotSurface::concrete});
        tris.push_back({{a, c, d}, ShotSurface::concrete});
    };
    add_quad({-10, 0, 10}, {10, 0, 10}, {10, 0, -10}, {-10, 0, -10});
    add_quad({-3, 0, -10}, {-3, 5, -10}, {-3, 5, 10}, {-3, 0, 10});
    add_quad({3, 0, 10}, {3, 5, 10}, {3, 5, -10}, {3, 0, -10});
    const ProjectileWorld world(tris);
    const std::vector<Triangle> floorTris{
        Triangle{Vec3{-10, 0, 10}, Vec3{10, 0, 10}, Vec3{10, 0, -10}},
        Triangle{Vec3{-10, 0, 10}, Vec3{10, 0, -10}, Vec3{-10, 0, -10}},
    };
    const CollisionWorld collision(floorTris);
    DrillRound round(std::move(file), test::rules, resources.bodies,
                     resources.movement, resources.weapons, collision, world,
                     DrillOptions{.agent = AgentId::cypher});
    round.step({});
    REQUIRE(round.abilities().agent == AgentId::cypher);
    REQUIRE(round.abilities().enabled);
    CHECK(round.abilities().cypherTrapCharges == 2);
    CHECK(round.abilities().cypherCageCharges == 2);
    CHECK(round.abilities().cypherCamReady);

    // 1. Throw Cyber Cage (Q), let it land, then remote-activate with Use (F).
    DrillInput in{};
    in.movement.view = {-std::numbers::pi * 0.5, 0.0}; // Look +X toward x=+3 wall
    in.ability2 = true;
    round.step(in);
    in.ability2 = false;
    CHECK(round.abilities().cypherCageCharges == 1);
    REQUIRE(round.ability_state().cyCages.size() == 1);
    for (int i = 0; i < 128 && !round.ability_state().cyCages[0].landed; ++i) {
        round.step(in);
    }
    CHECK(round.ability_state().cyCages[0].landed);
    const Vec3 cagePos = round.ability_state().cyCages[0].position;
    const Vec3 eye = round.pose().eye;
    in.movement.view = {std::atan2(-(cagePos.x - eye.x), -(cagePos.z - eye.z)),
                        std::asin(std::clamp((cagePos.y - eye.y) / glm::length(cagePos - eye), -1.0, 1.0))};
    in.use = true;
    round.step(in);
    in.use = false;
    CHECK(round.ability_state().cyCages[0].activated);

    // 2. Equip Trapwire (C), wait 0.8s equip, aim at x=+3 wall, fire to place.
    for (int i = 0; i < 100; ++i) round.step(in); // wait Q unequip (0.7s)
    in.movement.view = {-std::numbers::pi * 0.5, 0.0};
    in.ability1 = true;
    round.step(in);
    in.ability1 = false;
    CHECK(round.abilities().cypherEquipping == 1);
    for (int i = 0; i < 110; ++i) round.step(in);
    CHECK(round.ability_state().cyTrapPreviewValid);
    in.fire = true;
    round.step(in);
    in.fire = false;
    CHECK(round.abilities().cypherTrapCharges == 1);
    CHECK(round.ability_state().cyTraps.size() == 1);

    // 3. Equip Spycam (E), wait 0.8s equip, place on x=+3 wall, possess, fire dart.
    for (int i = 0; i < 150; ++i) round.step(in); // wait recovery
    in.ability3 = true;
    round.step(in);
    in.ability3 = false;
    CHECK(round.abilities().cypherEquipping == 3);
    for (int i = 0; i < 110; ++i) round.step(in);
    CHECK(round.ability_state().cyCamPreviewValid);
    in.fire = true;
    round.step(in);
    in.fire = false;
    CHECK(round.abilities().cypherCamPlaced);
    for (int i = 0; i < 150; ++i) round.step(in); // wait recovery
    in.ability3 = true;
    round.step(in);
    in.ability3 = false;
    CHECK(round.abilities().cypherCamPossessed);
    in.fire = true;
    round.step(in);
    in.fire = false;
    CHECK(round.abilities().cypherCamDartCooldownSeconds > 5.0f);
}

TEST_CASE("CrosshairSensor spawner gate respects dwell, delay, resetOnLeave, and sight occlusion")
{
    const test::DrillResources resources;

    auto make_case = [&](bool withWall) {
        auto file = base_drill(10);
        auto holder = sphere_actor("holder");
        holder.body.headSize = 0.25;
        holder.body.radius = 0.25;
        RespawnBehavior never;
        never.delay = {0, 0};
        never.mode = "never";
        holder.behaviors.push_back({BehaviorKind::respawn, never});
        file.doc.actors.push_back(holder);

        auto peeker = sphere_actor("peeker");
        peeker.behaviors.push_back({BehaviorKind::respawn, never});
        file.doc.actors.push_back(peeker);

        auto hSpawner = fixed_spawner("s_holder", holder, {0, 1.5, -10});
        hSpawner.spawnDelay = {0, 0};
        file.doc.spawners.push_back(hSpawner);

        auto pSpawner = fixed_spawner("s_peeker", peeker, {3, 1.5, -10});
        pSpawner.spawnDelay = {0, 0};
        CrosshairTrigger ct;
        ct.targets = {"holder"};
        ct.requireSight = true;
        ct.dwell = {0.1, 0.1};
        ct.delay = {0.05, 0.05};
        ct.resetOnLeave = true;
        ct.repeatable = false;
        pSpawner.crosshairTrigger = ct;
        file.doc.spawners.push_back(pSpawner);

        if (withWall) {
            SceneBlock wall;
            wall.shape = BlockShape::box;
            wall.position = {0, 1.5, -5};
            wall.size = {4, 3, 0.5};
            file.doc.blocks.push_back(wall);
        }
        return file;
    };

    // 1. Wall occlusion blocks crosshair sensor even when aiming directly at holder.
    {
        auto file = make_case(true);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 1});
        for (int i = 0; i < 40; ++i) {
            round.step({});
        }
        CHECK(round.bots().size() == 1);
        CHECK(round.bots()[0].templateId == "holder");
    }

    // 2. Looking away, short swipe (resetOnLeave), then full dwell + reaction delay.
    {
        auto file = make_case(false);
        const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
        DrillRound round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles, {.seed = 1});
        // Spawn holder first.
        round.step({});
        REQUIRE(round.bots().size() == 1);
        const auto eye = round.pose().eye;
        const auto holderPos = round.bots()[0].position;
        const double aimPitch = std::atan2(holderPos.y - eye.y, std::hypot(holderPos.x - eye.x, holderPos.z - eye.z));

        // Look away for 20 ticks: peeker does not spawn.
        for (int i = 0; i < 20; ++i) {
            DrillInput in;
            in.movement.view = {0.8, 0.0};
            round.step(in);
        }
        CHECK(round.bots().size() == 1);

        // Swipe onto holder for 6 ticks (< 0.1s dwell), then look away: resets dwell.
        for (int i = 0; i < 6; ++i) {
            DrillInput in;
            in.movement.view = {0.0, aimPitch};
            round.step(in);
        }
        for (int i = 0; i < 25; ++i) {
            DrillInput in;
            in.movement.view = {0.8, 0.0};
            round.step(in);
        }
        CHECK(round.bots().size() == 1);

        // Now hold crosshair on holder for 0.1s (13 ticks) + 0.05s delay (7 ticks).
        for (int i = 0; i < 15; ++i) {
            DrillInput in;
            in.movement.view = {0.0, aimPitch};
            round.step(in);
        }
        // Still waiting on delay or just armed; look away and let delay finish.
        for (int i = 0; i < 10; ++i) {
            DrillInput in;
            in.movement.view = {0.8, 0.0};
            round.step(in);
        }
        REQUIRE(round.bots().size() == 2);
        CHECK(round.bots()[1].templateId == "peeker");
    }
}

TEST_CASE("CrosshairSensor pre-spawned hold-then-swing wakes peeker along path")
{
    const test::DrillResources resources;
    auto file = base_drill(10);

    auto holder = sphere_actor("holder");
    holder.body.headSize = 0.25;
    holder.body.radius = 0.25;
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    holder.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(holder);

    auto peeker = sphere_actor("peeker");
    PathBehavior path;
    path.waypoints = {{4, 1.5, -10}, {0, 1.5, -10}};
    path.speed = 5.0;
    path.loop = false;
    peeker.behaviors.push_back({BehaviorKind::path, path});
    peeker.behaviors.push_back({BehaviorKind::respawn, never});
    CrosshairTrigger ct;
    ct.targets = {"holder"};
    ct.dwell = {0, 0};
    ct.delay = {0, 0};
    peeker.crosshairTrigger = ct;
    file.doc.actors.push_back(peeker);

    auto hSpawner = fixed_spawner("s_holder", holder, {0, 1.5, -10});
    hSpawner.spawnDelay = {0, 0};
    file.doc.spawners.push_back(hSpawner);

    auto pSpawner = fixed_spawner("s_peeker", peeker, {4, 1.5, -10});
    pSpawner.spawnDelay = {0, 0};
    file.doc.spawners.push_back(pSpawner);

    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 1});

    // Look away for 20 ticks: peeker is spawned at x=4 and stays held there.
    for (int i = 0; i < 20; ++i) {
        DrillInput in;
        in.movement.view = {0.9, 0.0};
        round.step(in);
    }
    REQUIRE(round.bots().size() == 2);
    CHECK(round.bots()[1].position.x == doctest::Approx(4.0));

    // Aim at holder: peeker wakes and swings toward x=0.
    const auto eye = round.pose().eye;
    const auto holderPos = round.bots()[0].position;
    const double aimPitch = std::atan2(holderPos.y - eye.y, std::hypot(holderPos.x - eye.x, holderPos.z - eye.z));
    for (int i = 0; i < 25; ++i) {
        DrillInput in;
        in.movement.view = {0.0, aimPitch};
        round.step(in);
    }
    CHECK(round.bots()[1].position.x < 3.8);
}

TEST_CASE("CrosshairSensor head zone ignores body aim and triggers on head")
{
    const test::DrillResources resources;
    auto file = base_drill(10);

    auto holder = sphere_actor("holder");
    holder.body.shape = BodyShape::humanoid;
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    holder.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(holder);

    auto peeker = sphere_actor("peeker");
    peeker.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(peeker);

    auto hSpawner = fixed_spawner("s_holder", holder, {0, 0, -10});
    hSpawner.spawnDelay = {0, 0};
    file.doc.spawners.push_back(hSpawner);

    auto pSpawner = fixed_spawner("s_peeker", peeker, {3, 1.5, -10});
    pSpawner.spawnDelay = {0, 0};
    CrosshairTrigger ct;
    ct.targets = {"holder"};
    ct.zone = CrosshairZone::head;
    ct.repeatable = false;
    pSpawner.crosshairTrigger = ct;
    file.doc.spawners.push_back(pSpawner);

    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 1});

    // Aim at lower torso/legs (pitch = -0.06 rad): should NOT trigger head-only sensor.
    for (int i = 0; i < 15; ++i) {
        DrillInput in;
        in.movement.view = {0.0, -0.06};
        round.step(in);
    }
    CHECK(round.bots().size() == 1);

    // Raise crosshair to head height (pitch = 0.0): triggers peeker.
    for (int i = 0; i < 5; ++i) {
        DrillInput in;
        in.movement.view = {0.0, 0.0};
        round.step(in);
    }
    CHECK(round.bots().size() == 2);
}

TEST_CASE("Sandbox assist supports 360 silent aim, auto-fire, bhop, and speed hack")
{
    const test::DrillResources resources;
    auto file = base_drill(10);
    file.doc.rules.playerMovable = true;
    auto bot = sphere_actor("bot");
    bot.body.shape = BodyShape::humanoid;
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    bot.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(bot);

    auto sp = fixed_spawner("s_bot", bot, {0, 0, -12});
    sp.spawnDelay = {0, 0};
    file.doc.spawners.push_back(sp);

    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 1});

    // Step once to spawn the bot while facing the opposite direction (yaw = pi).
    DrillInput idle;
    idle.movement.view = {std::numbers::pi, 0.0};
    round.step(idle);
    REQUIRE(round.bots().size() == 1);
    REQUIRE(round.bots()[0].alive);

    // Enable 360 silent aim + auto-fire + no recoil + no spread while still facing backward.
    DrillInput rage;
    rage.movement.view = {std::numbers::pi, 0.0};
    rage.assist.silentAim = true;
    rage.assist.autoFire = true;
    rage.assist.noRecoil = true;
    rage.assist.noSpread = true;
    rage.assist.fovDegrees = 360.0;
    rage.assist.hitboxMode = 0; // head
    round.step(rage);

    CHECK(round.player().view.yaw == doctest::Approx(std::numbers::pi));
    CHECK(round.result().shots == 1);
    CHECK(round.result().headshots == 1);
    CHECK(round.result().kills == 1);
    CHECK_FALSE(round.bots()[0].alive);
}

TEST_CASE("Sandbox assist bhop, auto-strafe, and speed hack boost movement")
{
    const test::DrillResources resources;
    auto file = base_drill(10);
    file.doc.rules.playerMovable = true;
    auto bot = sphere_actor("bot");
    file.doc.actors.push_back(bot);
    auto sp = fixed_spawner("s_bot", bot, {0, 1.5, -20});
    file.doc.spawners.push_back(sp);

    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 1});

    DrillInput move;
    move.movement.view = {0.0, 0.0};
    move.movement.forward = 1.0;
    move.jumpHeld = true;
    move.assist.bhop = true;
    move.assist.autoStrafe = 2;
    move.assist.speedMultiplier = 2.5;
    for (int i = 0; i < 40; ++i) {
        round.step(move);
    }
    const double hspeed = std::hypot(round.player().velocity.x, round.player().velocity.z);
    CHECK(hspeed > 8.0);
    CHECK(!round.player().grounded);
}

TEST_CASE("Sandbox assist supports no-spread, infinite ammo, speed, and wallcheck")
{
    const test::DrillResources resources;
    auto file = base_drill(10);
    file.doc.rules.playerMovable = true;

    SceneBlock thin_wall;
    thin_wall.id = "thin_wall";
    thin_wall.position = {0, 1.5, -5};
    thin_wall.size = {4, 3, 0.2};
    thin_wall.collidable = true;
    thin_wall.bulletCollidable = true;
    thin_wall.surface = "wood";
    file.doc.blocks.push_back(thin_wall);

    auto bot = sphere_actor("bot");
    bot.body.shape = BodyShape::humanoid;
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    bot.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(bot);

    auto sp = fixed_spawner("s_bot", bot, {0, 0, -10});
    sp.spawnDelay = {0, 0};
    file.doc.spawners.push_back(sp);

    const auto pawn_blocks = drill_blocks(file.doc, false);
    const auto bullet_blocks = drill_blocks(file.doc, true);
    std::vector<ProjectileTriangle> proj_tris;
    proj_tris.reserve(bullet_blocks.size());
    for (const auto& t : bullet_blocks) {
        proj_tris.push_back({t, ShotSurface::wood});
    }
    CollisionWorld collision(pawn_blocks);
    ProjectileWorld projectiles(proj_tris);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 1});

    DrillInput init;
    round.step(init);
    REQUIRE(round.bots().size() == 1);

    // Target is occluded behind the thin wall, so wallbang probe should succeed for Vandal.
    const Vec3 head_pt = round.bots()[0].position + Vec3{0.0, 1.55, 0.0};
    CHECK_FALSE(round.projectile_world().sight_clear(
        round.player().position + Vec3{0.0, 1.62, 0.0}, head_pt));
    CHECK(round.can_wallbang(round.bots()[0].id, head_pt, 5.0));

    // Move + jump with noSpread + omniSprint + speedMultiplier first (before killing the single bot ends the round).
    const int start_mag = round.weapon_state().magazine;
    DrillInput move_in;
    move_in.movement.view = {std::numbers::pi, 0.0};
    move_in.movement.forward = 1.0;
    move_in.movement.jump = true;
    move_in.assist.noSpread = true;
    move_in.assist.omniSprint = true;
    move_in.assist.speedMultiplier = 1.5;
    for (int i = 0; i < 15; ++i) {
        round.step(move_in);
    }
    CHECK(round.weapon_state().movementError == doctest::Approx(0.0));
    CHECK(round.player().position.y > 0.15);

    // Then fire with infiniteAmmo + noRecoil + godMode + antiAimSim + 360 silentAim + autoWall.
    DrillInput fly_rage = move_in;
    fly_rage.assist.noRecoil = true;
    fly_rage.assist.infiniteAmmo = true;
    fly_rage.assist.instantEquip = true;
    fly_rage.assist.godMode = true;
    fly_rage.assist.antiAimSim = true;
    fly_rage.assist.aaYawRad = 1.23;
    fly_rage.assist.aaPitchRad = 1.4;
    fly_rage.assist.silentAim = true;
    fly_rage.assist.autoWall = true;
    fly_rage.assist.minDamage = 5.0;
    fly_rage.assist.autoFire = true;
    fly_rage.assist.fovDegrees = 360.0;
    for (int i = 0; i < 5; ++i) {
        round.step(fly_rage);
    }

    CHECK(round.weapon_state().magazine == start_mag);
    CHECK(round.health() >= 100.0);
    CHECK(round.result().hits >= 1);
}

TEST_CASE("Sandbox assist supports TP crosshair convergence, double tap, pierce all, and fast stop")
{
    const test::DrillResources resources;
    auto file = base_drill(10);
    file.doc.rules.playerMovable = true;

    // Impenetrable concrete wall between player and bot.
    SceneBlock wall;
    wall.id = "solid_wall";
    wall.position = {0, 1.5, -5};
    wall.size = {6, 4, 0.5};
    wall.collidable = true;
    wall.bulletCollidable = true;
    file.doc.blocks.push_back(wall);

    auto bot = sphere_actor("bot");
    bot.body.shape = BodyShape::humanoid;
    RespawnBehavior never;
    never.delay = {0, 0};
    never.mode = "never";
    bot.behaviors.push_back({BehaviorKind::respawn, never});
    file.doc.actors.push_back(bot);

    auto sp = fixed_spawner("s_bot", bot, {0, 0, -10});
    sp.spawnDelay = {0, 0};
    file.doc.spawners.push_back(sp);

    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 2});

    DrillInput init;
    round.step(init);
    REQUIRE(round.bots().size() == 1);

    // 1. Test backtrack recording + freezeBots + standard jump.
    DrillInput move_in;
    move_in.movement.view = {0.0, 0.0};
    move_in.movement.forward = 1.0;
    move_in.movement.jump = true;
    move_in.assist.backtrack = true;
    move_in.assist.backtrackMs = 200.0;
    move_in.assist.freezeBots = true;
    round.step(move_in);
    CHECK(round.player().velocity.y > 3.0);

    // 2. Look off-angle by 20 deg in FPS, but provide Third-Person converged aim point at bot head
    //    with pierceAllWalls + doubleTap + damageMultiplier!
    const Vec3 bot_head = round.bots()[0].position + Vec3{0.0, 1.56, 0.0};
    DrillInput tp_fire;
    tp_fire.movement.view = {0.35, 0.1};
    tp_fire.fire = true;
    tp_fire.assist.hasTpAimPoint = true;
    tp_fire.assist.tpAimPoint = bot_head;
    tp_fire.assist.pierceAllWalls = true;
    tp_fire.assist.doubleTap = true;
    tp_fire.assist.damageMultiplier = 3.0;
    tp_fire.assist.noRecoil = true;
    tp_fire.assist.noSpread = true;
    round.step(tp_fire);

    CHECK(round.result().shots == 2); // Double Tap fired 2 shots
    CHECK(round.result().hits >= 1);
    CHECK(round.result().kills == 1);
}

TEST_CASE("Sandbox multiplayer peer sync, PvP damage, silent aim on peer, and respawn work without ending round")
{
    const test::DrillResources resources;
    auto file = base_drill(10);
    file.doc.rules.playerMovable = true;

    auto bot = sphere_actor("ai_bot");
    file.doc.actors.push_back(bot);
    auto sp = fixed_spawner("s_ai", bot, {0, 1.5, -20});
    file.doc.spawners.push_back(sp);

    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles, {.seed = 3});

    round.set_network_mode(true, true);

    NetworkPeerSnapshot peer;
    peer.active = true;
    peer.position = {0.0, 0.0, -8.0};
    peer.alive = true;
    peer.health = 100.0;
    peer.armor = 50.0;
    peer.name = "FriendHamachi";
    peer.look = "reyna";
    peer.weapon = "vandal";
    round.set_network_peer(peer);

    // AI bots are suppressed, only the network peer is alive and targetable.
    DrillInput aim_in;
    aim_in.movement.view = {std::numbers::pi, 0.0};
    aim_in.assist.silentAim = true;
    aim_in.assist.autoFire = true;
    aim_in.assist.noRecoil = true;
    aim_in.assist.noSpread = true;
    aim_in.assist.fovDegrees = 360.0;
    aim_in.assist.hitboxMode = 0; // head
    round.step(aim_in);

    const auto hits = round.drain_network_hits();
    REQUIRE(hits.size() >= 1);
    CHECK(hits[0].zone == HitZone::head);
    CHECK(hits[0].damage >= 150.0);
    CHECK_FALSE(round.result().complete);

    // Simulate receiving lethal damage from peer -> enters 2s PvP respawn without ending round.
    CHECK(round.apply_network_damage(200.0, {0.0, 1.6, -8.0}, HitZone::head, false));
    CHECK(round.pvp_dead());
    CHECK(round.pvp_respawn_remaining() == doctest::Approx(2.0));
    CHECK_FALSE(round.result().complete);

    // Advance 2.1 seconds -> auto respawns at full HP/Armor.
    DrillInput wait_in;
    for (int i = 0; i < 270; ++i) {
        round.step(wait_in);
    }
    CHECK_FALSE(round.pvp_dead());
    CHECK(round.health() >= 100.0);
    CHECK_FALSE(round.result().complete);
}

TEST_CASE("Sandbox WinSock UDP loopback exchanges handshake, state, spinbot angles, and PvP shot damage")
{
    aimval::MpSession host;
    aimval::MpSession client;
    constexpr std::uint16_t kTestPort = 27491;

    REQUIRE(host.start_host(kTestPort, "HostPlayer", "jett"));
    REQUIRE(client.start_join("127.0.0.1", kTestPort, "ClientPlayer", "reyna"));

    aimval::MpLocalState h_state{};
    h_state.position = {1.0, 0.0, 2.0};
    h_state.velocity = {3.0, 0.0, 0.0};
    h_state.yaw = 2.15;
    h_state.pitch = 1.4;
    h_state.weapon = "vandal";
    h_state.look = "jett";
    h_state.name = "HostPlayer";

    aimval::MpLocalState c_state{};
    c_state.position = {0.0, 0.0, -10.0};
    c_state.yaw = 0.0;
    c_state.weapon = "phantom";
    c_state.look = "reyna";
    c_state.name = "ClientPlayer";

    // Pump both sides for ~180ms so hello + hello_ack + state + shot packets cross UDP loopback.
    for (int i = 0; i < 20; ++i) {
        std::vector<av::sim::NetworkHitDealt> hits;
        if (i == 10) {
            hits.push_back({.shotSeq = 1u, .zone = av::sim::HitZone::head, .damage = 160.0,
                            .origin = {1.0, 1.6, 2.0}, .direction = {0.0, 0.0, -1.0}, .hitPoint = {0.0, 1.56, -10.0}});
        }
        host.step(0.01, h_state, std::move(hits), false, {}, {}, {});
        client.step(0.01, c_state, {}, false, {}, {}, {});
        std::this_thread::sleep_for(std::chrono::milliseconds(9));
    }

    CHECK(host.connected());
    CHECK(client.connected());
    CHECK(host.peer_name() == "ClientPlayer");
    CHECK(client.peer_name() == "HostPlayer");

    const auto seen_host = client.peer_snapshot();
    REQUIRE(seen_host.has_value());
    CHECK(seen_host->look == "jett");
    CHECK(seen_host->yaw == doctest::Approx(2.15));
    CHECK(seen_host->position.x >= 1.0);

    const auto rx_shots = client.drain_remote_shots();
    REQUIRE(rx_shots.size() >= 1);
    CHECK(rx_shots[0].hit_us);
    CHECK(rx_shots[0].hit_zone == av::sim::HitZone::head);
    CHECK(rx_shots[0].damage == doctest::Approx(160.0));

    client.notify_local_died();
    for (int i = 0; i < 4; ++i) {
        client.step(0.01, c_state, {}, false, {}, {}, {});
        host.step(0.01, h_state, {}, false, {}, {}, {});
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(host.my_kills() == 1);
}

TEST_CASE("Sandbox CS Bot Match spawns 5 bots with rank scaling, walks and plants Spike, and supports player defuse")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.studioArenaSize = 34.0;
    file.doc.playerSpawn = {{0.0, 0.0, 10.0}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-120.f, 0.f, -120.f}, glm::vec3{120.f, 0.f, -120.f}, glm::vec3{120.f, 0.f, 120.f}},
        {glm::vec3{-120.f, 0.f, -120.f}, glm::vec3{120.f, 0.f, 120.f}, glm::vec3{-120.f, 0.f, 120.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 7});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 5;
    cfg.rankIndex = 9; // Radiant
    cfg.mode = 0;
    cfg.targetSite = 1; // Site A
    cfg.plantDuration = 0.8;
    cfg.defuseDuration = 0.8;
    cfg.spikeFuseSeconds = 40.0;
    cfg.botsPlantSpike = true;
    cfg.teleportOnRoundStart = true;
    round.set_bot_match(cfg);

    const auto st0 = round.bot_match_status();
    REQUIRE(st0.active);
    CHECK(st0.botCount == 5);
    CHECK(st0.botsAlive == 5);
    CHECK(st0.rankIndex == 9);
    CHECK(st0.carrierBotId == av::sim::kCsBotIdBase);
    CHECK(st0.activeSite == 'A');

    DrillInput tick_in;
    tick_in.assist.godMode = true;
    tick_in.assist.noEnemyFire = true;
    round.step(tick_in);
    REQUIRE(round.bots().size() == 5);
    const Vec3 carrier_start = round.bots()[0].position;
    bool checked_forward_facing = false;
    bool planted = false;
    for (int t = 0; t < 450; ++t) {
        round.step(tick_in);
        if (!checked_forward_facing && t > 20 && glm::length(round.bots()[0].walkVelocity) > 1.0) {
            const Vec3 v = round.bots()[0].walkVelocity;
            const double vl = std::hypot(v.x, v.z);
            const double dot = std::sin(round.bots()[0].yaw) * (v.x / vl)
                             + std::cos(round.bots()[0].yaw) * (v.z / vl);
            CHECK(dot > 0.85);
            checked_forward_facing = true;
        }
        const auto s = round.bot_match_status();
        if (s.spikePlanted) {
            planted = true;
            break;
        }
    }
    CHECK(checked_forward_facing);
    REQUIRE(planted);
    const auto st_planted = round.bot_match_status();
    CHECK(st_planted.roundPhase == 1);
    CHECK(st_planted.spikeTimerRemaining > 30.0);
    CHECK(glm::length(round.bots()[0].position - carrier_start) > 1.5);

    // Move player next to planted Spike and hold Defuse key until round won.
    round.pvp_respawn_at(st_planted.spikePos, 0.0);
    DrillInput defuse_in;
    defuse_in.assist.godMode = true;
    defuse_in.assist.noEnemyFire = true;
    defuse_in.assist.defuseHeld = true;
    bool won = false;
    for (int t = 0; t < 150; ++t) {
        round.step(defuse_in);
        if (round.bot_match_status().roundPhase == 2) {
            won = true;
            break;
        }
    }
    REQUIRE(won);
    CHECK(round.bot_match_status().playerScore == 1);
    CHECK_FALSE(round.result().complete);
}

TEST_CASE("Sandbox CS Bot Match adjusts bot count live and respawns killed bots in Roaming DM")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.studioArenaSize = 26.0;
    file.doc.playerSpawn = {{0.0, 0.0, 8.0}, 0.0};

    CollisionWorld collision;
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 9});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 5;
    cfg.rankIndex = 0; // Passive
    cfg.mode = 1; // Roaming DM
    cfg.teleportOnRoundStart = true;
    round.set_bot_match(cfg);
    CHECK(round.bot_match_status().botCount == 5);

    // Shrink live bot count 5 -> 3.
    cfg.botCount = 3;
    round.set_bot_match(cfg);
    DrillInput kill_in;
    kill_in.assist.godMode = true;
    kill_in.assist.silentAim = true;
    kill_in.assist.autoFire = true;
    kill_in.assist.noSpread = true;
    kill_in.assist.noRecoil = true;
    kill_in.assist.damageMultiplier = 5.0;
    kill_in.assist.fovDegrees = 360.0;
    for (int t = 0; t < 20; ++t) {
        round.step(kill_in);
    }
    CHECK(round.bot_match_status().botCount == 3);
    CHECK(round.bot_match_status().playerScore >= 1);

    // Wait > 2.5s without shooting so killed DM bots respawn cleanly.
    DrillInput idle_in;
    idle_in.assist.godMode = true;
    for (int t = 0; t < 360; ++t) {
        round.step(idle_in);
    }
    CHECK(round.bot_match_status().botsAlive == 3);
}

TEST_CASE("Sandbox CS Bot Match Radiant rank reacts quickly with multi-lane spread")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.studioArenaSize = 24.0;
    file.doc.playerSpawn = {{0.0, 0.0, 8.0}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}},
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}, glm::vec3{-100.f, 0.f, 100.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 11});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 5;
    cfg.rankIndex = 9; // Radiant
    cfg.mode = 0;
    cfg.teleportOnRoundStart = true;
    round.set_bot_match(cfg);

    DrillInput in;
    in.assist.godMode = true;
    round.step(in);
    REQUIRE(round.bots().size() == 5);
    // Multi-lane spawns spread bots out instead of stacking at one point.
    CHECK(glm::length(round.bots()[0].position - round.bots()[1].position) > 2.5);
    CHECK(glm::length(round.bots()[1].position - round.bots()[2].position) > 4.0);

    bool fired_fast = false;
    for (int t = 0; t < 25; ++t) {
        round.step(in);
        if (!round.enemy_shots().empty()) {
            fired_fast = true;
            break;
        }
    }
    CHECK(fired_fast);
}

TEST_CASE("Sandbox 5v5 Spike spawns 4 allies + 5 enemies, aimbot ignores allies, and completes match")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.studioArenaSize = 24.0;
    file.doc.playerSpawn = {{0.0, 0.0, 12.0}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}},
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}, glm::vec3{-100.f, 0.f, 100.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 19});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 5;
    cfg.rankIndex = 7;
    cfg.mode = 3; // 5v5 Spike
    cfg.roundsToWin = 1;
    cfg.teleportOnRoundStart = true;
    round.set_bot_match(cfg);

    DrillInput in;
    in.assist.godMode = true;
    round.step(in);

    int allies = 0, enemies = 0;
    for (const auto& b : round.bots()) {
        if (b.id >= av::sim::kCsAllyIdBase && b.id < av::sim::kCsAllyIdBase + 16) ++allies;
        if (b.id >= av::sim::kCsBotIdBase && b.id < av::sim::kCsBotIdBase + 16) ++enemies;
    }
    CHECK(allies == 4);
    CHECK(enemies == 5);
    const auto st0 = round.bot_match_status();
    CHECK(st0.mode == 3);
    CHECK(st0.allyCount == 4);
    CHECK(st0.botCount == 5);

    // Aimbot must never target an allied CT bot even when searching 360 degrees.
    av::sim::AimTargetQuery aq;
    aq.fovDegrees = 360.0;
    aq.visCheck = false;
    const auto best = round.best_aim_target(aq, round.player().view);
    REQUIRE(best.has_value());
    CHECK(best->id >= av::sim::kCsBotIdBase);
    CHECK(best->id < av::sim::kCsBotIdBase + 16);

    // Clear all 5 enemy bots with silent aim to win the 1-round 5v5 match.
    in.assist.silentAim = true;
    in.assist.autoFire = true;
    in.assist.noRecoil = true;
    in.assist.noSpread = true;
    in.assist.rapidFire = true;
    in.assist.fireRateScale = 4.0;
    in.assist.damageMultiplier = 5.0;
    in.assist.infiniteAmmo = true;
    in.assist.pierceAllWalls = true;
    in.assist.fovDegrees = 360.0;
    in.assist.visCheck = false;
    for (int t = 0; t < 80; ++t) {
        round.step(in);
        if (round.bot_match_status().matchOver) break;
    }
    const auto st_end = round.bot_match_status();
    CHECK(st_end.playerScore >= 1);
    CHECK(st_end.matchOver);
    CHECK(st_end.matchWinner == 1);
}

TEST_CASE("Sandbox FFA Deathmatch spawns arena bots and supports AI respawn")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.studioArenaSize = 24.0;
    file.doc.playerSpawn = {{0.0, 0.0, 12.0}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}},
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}, glm::vec3{-100.f, 0.f, 100.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 23});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 6;
    cfg.rankIndex = 6;
    cfg.mode = 2; // FFA Deathmatch
    cfg.teleportOnRoundStart = false;
    round.set_bot_match(cfg);

    DrillInput in;
    in.assist.godMode = true;
    round.step(in);
    CHECK(round.bots().size() == 6);
    CHECK(round.bot_match_status().mode == 2);

    in.assist.silentAim = true;
    in.assist.autoFire = true;
    in.assist.noRecoil = true;
    in.assist.noSpread = true;
    in.assist.damageMultiplier = 5.0;
    in.assist.pierceAllWalls = true;
    in.assist.fovDegrees = 360.0;
    in.assist.visCheck = false;
    for (int t = 0; t < 25; ++t) round.step(in);
    CHECK(round.result().kills >= 1);
    in.assist.silentAim = false;
    in.assist.autoFire = false;
    // Sim runs at 128 Hz: 280 ticks (~2.19s) exceeds the 1.8s FFA respawn timer.
    for (int t = 0; t < 280; ++t) round.step(in);
    CHECK(round.bot_match_status().botsAlive >= 1);
    CHECK(round.bot_match_status().botsAlive <= 6);
}

TEST_CASE("Sandbox MpSession enforces server password and exchanges Global 5v5 rank tier and RR")
{
    aimval::MpSession host;
    aimval::MpSession bad_client;
    aimval::MpSession good_client;
    constexpr std::uint16_t kPassPort = 27493;

    REQUIRE(host.start_host(kPassPort, "HostBlup", "jett", "secret99", 7, 65));
    REQUIRE(bad_client.start_join("127.0.0.1", kPassPort, "Intruder", "reyna", "wrongpass", 2, 10));

    aimval::MpLocalState hs{};
    hs.position = {1.0, 0.0, 1.0};
    hs.name = "HostBlup";
    aimval::MpLocalState cs{};
    cs.position = {0.0, 0.0, -6.0};
    cs.name = "Intruder";

    for (int i = 0; i < 8; ++i) {
        host.step(0.01, hs, {}, false, {}, {}, {});
        bad_client.step(0.01, cs, {}, false, {}, {}, {});
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    CHECK_FALSE(host.connected());
    CHECK_FALSE(bad_client.connected());
    bad_client.stop();

    REQUIRE(good_client.start_join("127.0.0.1", kPassPort, "AllyBlup", "reyna", "secret99", 8, 44));
    cs.name = "AllyBlup";
    for (int i = 0; i < 16; ++i) {
        host.step(0.01, hs, {}, false, {}, {}, {});
        good_client.step(0.01, cs, {}, false, {}, {}, {});
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    CHECK(host.connected());
    CHECK(good_client.connected());
    CHECK(host.peer_rank_tier() == 8);
    CHECK(host.peer_rank_rr() == 44);
    CHECK(good_client.peer_rank_tier() == 7);
    CHECK(good_client.peer_rank_rr() == 65);
}

TEST_CASE("Sandbox Reyna Dismiss blocks lethal bot damage and Radiant bots never 1-shot full HP+armor")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.rules.agent = "reyna";
    file.doc.environment.studioArenaSize = 24.0;
    file.doc.playerSpawn = {{0.0, 0.0, 12.0}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}},
        {glm::vec3{-100.f, 0.f, -100.f}, glm::vec3{100.f, 0.f, 100.f}, glm::vec3{-100.f, 0.f, 100.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 31, .agent = av::sim::AgentId::reyna});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 5;
    cfg.rankIndex = 9; // Radiant
    cfg.mode = 0;      // vs Bots Spike
    cfg.weaponMode = 1; // Vandal (160 HS base)
    cfg.teleportOnRoundStart = true;
    round.set_bot_match(cfg);

    DrillInput in;
    round.step(in);
    REQUIRE(round.health() == doctest::Approx(100.0));
    REQUIRE(round.armor().value_or(0.0) == doctest::Approx(50.0));

    // Step until bots fire a shot at us; a single hit must NEVER 1-tap from 100 HP + 50 Armor.
    for (int t = 0; t < 60; ++t) {
        round.step(in);
        if (!round.enemy_shots().empty() && round.enemy_shots()[0].hit) {
            CHECK(round.health() > 0.0);
            break;
        }
    }

    // Kill 1 bot to spawn a Soul Orb, then activate Dismiss (E = ability3).
    DrillInput kill_one;
    kill_one.assist.godMode = true;
    kill_one.assist.silentAim = true;
    kill_one.assist.autoFire = true;
    kill_one.assist.noRecoil = true;
    kill_one.assist.noSpread = true;
    kill_one.assist.damageMultiplier = 5.0;
    kill_one.assist.pierceAllWalls = true;
    kill_one.assist.fovDegrees = 360.0;
    kill_one.assist.visCheck = false;
    for (int t = 0; t < 15; ++t) {
        round.step(kill_one);
        if (round.result().kills >= 1) break;
    }
    REQUIRE(round.result().kills >= 1);

    DrillInput dismiss_in;
    dismiss_in.ability3 = true; // E: Dismiss
    round.step(dismiss_in);
    REQUIRE(round.abilities().reynaDismissing);

    const double hp_before = round.health();
    const double ar_before = round.armor().value_or(0.0);
    DrillInput wait_dismiss;
    for (int t = 0; t < 80; ++t) {
        round.step(wait_dismiss);
        if (!round.abilities().reynaDismissing) break;
    }
    // Even under heavy Radiant bot fire during Dismiss & recovery, health/armor must stay intact.
    for (int t = 0; t < 25; ++t) round.step(wait_dismiss);
    CHECK(round.health() == doctest::Approx(hp_before));
    CHECK(round.armor().value_or(0.0) == doctest::Approx(ar_before));
}

TEST_CASE("Sandbox CS Bot Match plants anywhere inside minimap yellow site zones including Site C")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.map = "triad"; // Haven has A, B, and C yellow zones on minimap
    file.doc.playerSpawn = {{-45.5, 3.0, -30.4}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-200.f, 0.f, -200.f}, glm::vec3{200.f, 0.f, -200.f}, glm::vec3{200.f, 0.f, 200.f}},
        {glm::vec3{-200.f, 0.f, -200.f}, glm::vec3{200.f, 0.f, 200.f}, glm::vec3{-200.f, 0.f, 200.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 11});

    av::sim::BotMatchConfig cfg;
    cfg.enabled = true;
    cfg.botCount = 5;
    cfg.rankIndex = 5;
    cfg.mode = 0;
    cfg.targetSite = 0; // Auto: rotates A, B, C on Haven
    cfg.plantDuration = 0.6;
    cfg.botsPlantSpike = true;
    round.set_bot_match(cfg);

    const auto st = round.bot_match_status();
    REQUIRE(st.active);
    CHECK(st.hasSiteC);
    CHECK(glm::length(st.siteCPos - st.siteAPos) > 20.0);
    CHECK(glm::length(st.siteBPos - st.siteAPos) > 20.0);
}

TEST_CASE("Infinite Deathmatch supports 10 real players with 0 bots and 3-second spawn protection")
{
    const test::DrillResources resources;
    auto file = base_drill(120);
    file.doc.rules.playerMovable = true;
    file.doc.rules.weapon = "vandal";
    file.doc.environment.map = "ascent";
    file.doc.playerSpawn = {{0.0, 0.0, 0.0}, 0.0};

    const std::vector<Triangle> floor_tris{
        {glm::vec3{-200.f, 0.f, -200.f}, glm::vec3{200.f, 0.f, -200.f}, glm::vec3{200.f, 0.f, 200.f}},
        {glm::vec3{-200.f, 0.f, -200.f}, glm::vec3{200.f, 0.f, 200.f}, glm::vec3{-200.f, 0.f, 200.f}},
    };
    CollisionWorld collision(floor_tris);
    ProjectileWorld projectiles;
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, collision, projectiles, {.seed = 77});

    round.set_network_mode(true, true);
    round.set_pvp_spawn_protect_duration(3.0);
    round.pvp_respawn_at({0.0, 0.0, 0.0}, 0.0);
    CHECK(round.pvp_spawn_protect_remaining() == doctest::Approx(3.0));

    // Attach 9 remote players (total 10 real players with local player) and 0 AI bots.
    // Place peer 0 straight ahead (-Z) with spawn protection active, and peers 1..8 spread laterally.
    std::vector<av::sim::NetworkPeerSnapshot> peers;
    for (int i = 0; i < 9; ++i) {
        av::sim::NetworkPeerSnapshot p{};
        p.peerId = av::sim::kNetPeerBotId + static_cast<std::uint32_t>(i);
        p.id = std::format("user_{}", i + 1);
        p.name = std::format("Player{}", i + 1);
        p.active = true;
        p.alive = true;
        p.position = {static_cast<double>(i) * 3.0, 0.0, -6.0};
        p.spawnProtected = (i == 0);
        peers.push_back(std::move(p));
    }
    round.set_network_peers(peers);

    DrillInput idle_in{};
    round.step(idle_in);

    int remote_count = 0;
    int ai_count = 0;
    for (const auto& v : round.bots()) {
        if (!v.alive) continue;
        if (av::sim::is_net_peer_id(v.id)) ++remote_count;
        else ++ai_count;
    }
    CHECK(remote_count == 9);
    CHECK(ai_count == 0);

    // Local damage is blocked during 3-second spawn protection.
    CHECK_FALSE(round.apply_network_damage(160.0, {0.0, 1.5, -5.0}, HitZone::head, false));
    CHECK(round.health() == doctest::Approx(100.0));
    CHECK_FALSE(round.pvp_dead());

    // Shooting a spawn-protected peer (slot 0) emits zero network hit damage.
    DrillInput shoot_in{};
    shoot_in.fire = true;
    round.step(shoot_in);
    CHECK(round.drain_network_hits().empty());

    // Advance past 3.0s spawn protection -> protection expires and lethal damage now kills.
    for (int t = 0; t < 395; ++t) {
        round.step(idle_in);
    }
    CHECK(round.pvp_spawn_protect_remaining() == doctest::Approx(0.0));
    CHECK(round.apply_network_damage(160.0, {0.0, 1.5, -5.0}, HitZone::head, false));
    CHECK(round.pvp_dead());
}

TEST_CASE("DrillRound buy_skill refills missing ability charges")
{
    const test::DrillResources resources;
    auto file = base_drill(1);
    file.doc.rules.agent = "jett";
    file.doc.rules.extras["buyMenu"] = true;
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);
    DrillRound round(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles,
                     {.seed = 42, .agent = av::sim::AgentId::jett});

    round.step({});
    // Jett starts with Q updraft at 1/2 (buy_skill("skill_q") enables/refills to 2, repeat returns false).
    CHECK(round.buy_skill("skill_q"));
    REQUIRE(round.abilities().enabled);
    CHECK_FALSE(round.buy_skill("skill_q"));
    CHECK_FALSE(round.buy_skill("skill_e"));

    // Also check Iso Double Tap shield & Undercut charges via buy_skill("skill_e" / "skill_q").
    file.doc.rules.agent = "iso";
    DrillRound iso_round(file, test::rules, resources.bodies, resources.movement,
                         resources.weapons, world.collision, world.projectiles,
                         {.seed = 43, .agent = av::sim::AgentId::iso});
    iso_round.step({});
    CHECK(iso_round.buy_skill("skill_e"));
    CHECK(iso_round.ability_state().isoShield);
    CHECK(iso_round.ability_state().isoCharges == 2);
    CHECK_FALSE(iso_round.buy_skill("skill_e"));
}

TEST_CASE("Dead bot-match fire lock, finite magazine reload, 3P aimbot cameraOrigin and custom GLB agents")
{
    const test::DrillResources resources;
    auto file = base_drill(1);
    const auto world = test::drill_world(file.doc, resources.movement.capsule().walkableNormal);

    // 1. Custom rigged GLB agents load cleanly and carry zero abilities (kit disabled).
    for (const auto aid : {AgentId::soldier, AgentId::michelle, AgentId::xbot, AgentId::robomech}) {
        CHECK(is_no_kit_agent(aid));
        DrillRound r(file, test::rules, resources.bodies, resources.movement,
                     resources.weapons, world.collision, world.projectiles,
                     {.seed = 101, .agent = aid});
        r.step({});
        CHECK_FALSE(r.abilities().enabled);
        CHECK_FALSE(r.ability_state().enabled);

        const auto glb_path = std::filesystem::path(AV_TEST_SOURCE_ROOT) /
            "data/overrides/agents/custom" / (std::string(agent_name(aid)) + ".glb");
        const auto mesh = av::assets::load_skinned_glb(glb_path);
        CHECK_FALSE(mesh.vertices.empty());
        CHECK_FALSE(mesh.indices.empty());
        CHECK_FALSE(mesh.joints.empty());
    }

    // 2. Bot Match: finite magazine decrements when firing; killing the player locks firing.
    DrillRound bm(file, test::rules, resources.bodies, resources.movement,
                  resources.weapons, world.collision, world.projectiles,
                  {.seed = 202, .agent = AgentId::soldier});
    BotMatchConfig bcfg{};
    bcfg.enabled = true;
    bcfg.mode = 3; // 5v5 Spike
    bcfg.botCount = 5;
    bm.set_bot_match(bcfg);

    DrillInput init_in{};
    init_in.assist.forceLimitedAmmo = true;
    bm.step(init_in);
    const int start_mag = bm.weapon_state().magazine;
    REQUIRE(start_mag > 0);
    // Advance past equip window then fire one shot.
    for (int t = 0; t < 160 && bm.weapon_state().magazine == start_mag; ++t) {
        DrillInput fire_in{};
        fire_in.assist.forceLimitedAmmo = true;
        fire_in.fire = true;
        bm.step(fire_in);
    }
    CHECK(bm.weapon_state().magazine == start_mag - 1);

    // Enable network damage hook to inflict lethal hit and verify dead fire/movement lock.
    bm.set_network_mode(true, false);
    REQUIRE(bm.apply_network_damage(200.0, {0.0, 1.5, -5.0}, HitZone::head, false));
    REQUIRE(bm.pvp_dead());
    REQUIRE(bm.bot_match_status().roster.size() >= 6);
    const int dead_mag = bm.weapon_state().magazine;
    for (int i = 0; i < 15; ++i) {
        DrillInput sp{};
        sp.assist.forceLimitedAmmo = true;
        sp.fire = true;
        sp.movement.forward = 1.0;
        bm.step(sp);
    }
    CHECK(bm.weapon_state().magazine == dead_mag);

    // 3. 3P cameraOrigin shifts aim solver angles relative to eye position.
    AimTargetQuery q1{};
    q1.visCheck = false;
    q1.fovDegrees = 360.0;
    const auto res_eye = bm.best_aim_target(q1, bm.player().view);
    AimTargetQuery q2 = q1;
    q2.cameraOrigin = Vec3{bm.player().position.x, bm.player().position.y + 0.8, bm.player().position.z + 2.5};
    const auto res_cam = bm.best_aim_target(q2, bm.player().view);
    if (res_eye && res_cam) {
        CHECK(std::abs(res_eye->pitchRad - res_cam->pitchRad) > 1e-4);
    }
}



