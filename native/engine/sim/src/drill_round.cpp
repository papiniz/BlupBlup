#include "drill_runtime.hpp"
#include "drill_record.hpp"
#include "site_zones_data.hpp"
#include "weapon_model.hpp"
#include "av/sim/raze_anim.hpp"
#include "av/sim/route_planner.hpp"

#include <map>
#include <av/sim/drill_shuffle.hpp>

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <numbers>
#include <unordered_set>
#include <av/core/json.hpp>
#include <glm/geometric.hpp>

namespace av::sim {
namespace {

using namespace drill_detail;
using nlohmann::json;

Settings settings(const json& drill, const json& movement)
{
    const auto& combat = drill.at("combat");
    const auto& bots = drill.at("bots");
    const auto& base = movement.at("base");
    const auto& jump = movement.at("jump");
    const auto& capsule = movement.at("capsule");
    const auto& eye = movement.at("eye");
    const auto& smoke = drill.at("copycatSmoke");
    const double halfJump = jump.at("duration").get<double>() / 2;
    return {
        combat.at("playerHealth"), combat.at("botHealth"), combat.at("regenDelay"),
        combat.at("regenRate"), eye.at("stand"), eye.at("crouch"),
        combat.at("minTargetDistance"), combat.at("headOrLegChance"), capsule.at("radius"),
        capsule.at("halfHeight"), base.at("accel"), base.at("friction"), base.at("frictionMin"),
        base.at("braking"), base.at("maxSpeed"), movement.at("aboveMaxDecay"),
        2 * jump.at("height").get<double>() / (halfJump * halfJump), bots.at("jumpGravity"),
        bots.at("spawnGroundUp"), bots.at("spawnGroundDown"), bots.at("groundFollow"),
        bots.at("stopEpsilon"), bots.at("movingThreshold"), bots.at("turnJump"),
        bots.at("turnEpsilon"), bots.at("engagedTurnRate"), bots.at("idleTurnRate"),
        bots.at("engagedTurnEase"), bots.at("idleTurnEase"), combat.at("resumeRunRatio"),
        combat.at("strafeFireRatio"), combat.at("rankRange"), combat.at("sightGraceTicks"),
        range(combat.at("fireInterval")), range(combat.at("resumeDelay")),
        movement.at("crouch").at("transitionSeconds"),
        movement.at("modes").at("crouch").at("maxSpeed"),
        smoke.at("radius"), smoke.at("expansion"), smoke.at("life"), smoke.at("fade"),
        smoke.at("growCurve"), smoke.at("fadeCurve"), bots.at("tagFarMeters"), bots.at("tag"),
        FlashRules::load(drill)
    };
}

// port: app/site/next/js/OkAdunfX.js (beautified 12893-12905) @f74986c
// A Studio drill may list extra starts. The round seed picks one and the scene keeps only it.
void pick_player_spawn(SceneDoc& doc, std::uint32_t seed)
{
    if (doc.playerSpawns.empty()) {
        return;
    }
    std::vector<PlayerSpawn> starts{doc.playerSpawn};
    starts.insert(starts.end(), doc.playerSpawns.begin(), doc.playerSpawns.end());
    std::uint32_t hash = seed ^ 2654435769u;
    hash = (hash ^ (hash >> 16)) * 73244475u;
    hash = (hash ^ (hash >> 16)) * 73244475u;
    hash ^= hash >> 16;
    doc.playerSpawn = starts[hash % starts.size()];
    doc.playerSpawns.clear();
}

// port: app/site/next/js/BPUvDycd.js (beautified 8-42) @f74986c
int moment_stars(const std::optional<double>& parSeconds, const DrillResult& result)
{
    const auto round2 = [](double value) { return std::round(value * 100) / 100; };
    if (result.endReason != "cleared") {
        return 0;
    }
    const double seconds = round2(std::max(0.0, result.time));
    const bool allDowned = result.targetsTotal && result.kills >= *result.targetsTotal;
    const bool unhurt = result.damageTaken <= 0;
    if (!parSeconds || *parSeconds <= 0) {
        return allDowned ? (unhurt ? 3 : 2) : 1;
    }
    const double par = round2(*parSeconds);
    if (seconds > round2(par * 1.5)) {
        return 1;
    }
    return seconds <= par && unhurt && allDowned ? 3 : 2;
}

Vec3 direction(ViewAngles view)
{
    const double cosine = std::cos(view.pitch);
    return {-std::sin(view.yaw) * cosine, std::sin(view.pitch), -std::cos(view.yaw) * cosine};
}

}

// A lethal enemy shot held back by lethal grace, applied a moment later.
struct HeldShot {
    std::uint32_t botId = 0;
    std::uint64_t bornTick = 0;
    std::int64_t tick = 0;
    DrillEnemyShot shot;
};

// port: app/site/next/js/CnrSARj_.js:12-14 @91eb5be
struct WaveState {
    json config, plans = json::array();
    Random rng;
    int index = -1, started = 0;
    bool live = false, over = false;
    double nextAt = 0, startAt = 0;
    std::vector<int> bag;
    struct Entry {
        std::string id;
        double at = 0;
        int left = 1;
        bool armed = false, pending = true, came = false;
    };
    std::vector<Entry> entries;
};

struct DrillRound::State {
    const DrillBodies& bodies;
    const MovementRules& movement;
    const WeaponRules& weapons;
    std::optional<CollisionWorld> ownedCollision;
    std::optional<ProjectileWorld> ownedProjectiles;
    const CollisionWorld& collision;
    const ProjectileWorld& projectiles;
    const ProjectileWorld& botGround;
    DrillFile drill;
    Settings tuning;
    json rules;
    AbilityRules abilityRules;
    const WeaponDefinition* weapon;
    WeaponState gun;
    const WeaponDefinition* baseWeapon;
    WeaponState baseGun;
    AbilityState ability;
    AbilityView abilityView;
    std::vector<AbilityEvent> abilityEvents;
    // raze-bot-sounds-v1: bot ability sounds made this tick (DrillRound::bot_sounds).
    std::vector<DrillBotSound> botSounds;
    std::vector<AbilityEvent> pendingAbilityEvents;
    std::string abilityWeaponId;
    bool abilityWeaponActive = false;
    struct PendingEquip {
        std::string id;
        WeaponState state;
        double readySeconds = 0;
    };
    std::optional<PendingEquip> pendingEquip;
    ShotRandom random;
    PlayerState player;
    DrillResult result;
    bool timerPaused = false; // pause-timer-native-v1
    double pausedSeconds = 0.0;
    std::vector<Spawner> spawners;
    std::vector<Dispatcher> dispatchers;
    std::optional<WaveState> waves;
    std::vector<Bot> actors;
    std::vector<MovementBlocker> blockers;
    std::vector<DrillBot> views;
    std::vector<DrillSpawn> spawns;
    std::vector<DrillEnemyShot> enemyShots;
    std::vector<HeldShot> heldShots;
    bool moveCrouch = false, moveWalk = false; // Held this tick, for the hit slow's stance.
    std::vector<DrillHit> hits;
    // melee-hits-v1: swings waiting for their hit tick, and this tick's knife hits.
    struct QueuedMelee { std::int64_t at; bool heavy; };
    std::vector<QueuedMelee> meleeQueue;
    std::int64_t meleeQueuedTick = -1;
    std::vector<DrillMeleeHit> meleeHits;
    double assistHitboxScale = 1.0;
    double assistDamageMult = 1.0;
    bool assistPierceAllWalls = false;
    bool assistBacktrack = false;
    double assistBacktrackMs = 200.0;
    std::int64_t lastKnifeAuraTick = -100;
    bool assistPausedByCheat = false;
    bool networkMode = false;
    bool networkHideAi = true;
    bool pvpDead = false;
    double pvpRespawnSeconds = 0.0;
    double pvpSpawnProtectDuration = 0.0;
    double pvpSpawnProtectRemaining = 0.0;
    std::uint32_t pvpDeaths = 0;
    Vec3 pvpRespawnPos{};
    double pvpRespawnYaw = 0.0;
    bool hasCustomPvpSpawn = false;
    struct NetPeerSlot {
        SceneActor actor;
        std::string userId;
        std::string name = "Peer";
        std::string look = "jett";
        std::string weapon = "vandal";
        std::uint64_t bornGen = 1;
        bool prevAlive = false;
        bool spawnProtected = false;
    };
    std::array<NetPeerSlot, kMaxNetPeers> netPeers{};
    std::uint32_t netShotSeq = 0;
    std::vector<NetworkHitDealt> netHitsOut;
    // cs-bot-match-v1
    struct BotMapSites {
        Vec3 ctSpawn{};
        Vec3 tSpawn{};
        Vec3 atkMid{};
        Vec3 atkAlt{};
        Vec3 midPoint{};
        Vec3 siteA{};
        Vec3 siteB{};
        Vec3 siteC{};
        std::span<const detail::SiteCellXZ> cellsA{};
        std::span<const detail::SiteCellXZ> cellsB{};
        std::span<const detail::SiteCellXZ> cellsC{};
    };
    BotMatchConfig botMatchCfg{};
    BotMatchStatus botMatchStatus{};
    std::array<SceneActor, 16> csActors{};
    std::array<SceneActor, 4> csAllyActors{};
    std::array<double, 16> csBotFireCd{};
    std::array<double, 4> csAllyFireCd{};
    std::array<double, 16> csDmRespawn{};
    std::array<int, 16> csPatrolTarget{};
    std::array<double, 16> csPatrolTimer{};
    std::array<bool, 16> csMidReached{};
    std::array<int, 16> csBotStuckTicks{};
    std::array<int, 16> csBotSteerSide{};
    std::array<int, 16> csBotDetourTicks{};
    std::array<int, 4> csAllyStuckTicks{};
    std::array<int, 4> csAllySteerSide{};
    std::array<int, 4> csAllyDetourTicks{};
    int csPlayerKills = 0;
    int csPlayerAssists = 0;
    int csLastDamagerIdx = -1;
    std::array<int, 16> csBotKills{};
    std::array<int, 16> csBotDeaths{};
    std::array<int, 16> csBotAssists{};
    std::array<bool, 16> csBotCountedDead{};
    std::array<bool, 16> csBotHitByPlayer{};
    std::array<bool, 16> csBotLastHeadshot{};
    std::array<int, 4> csAllyKills{};
    std::array<int, 4> csAllyDeaths{};
    std::array<int, 4> csAllyAssists{};
    std::vector<BotMatchRoundEntry> csRoundHistory;
    std::vector<BotMatchKillFeedEntry> csKillFeed;
    double csKillFeedClock = 0.0;
    BotMapSites csSites{};
    bool csNavBuilt = false;
    std::optional<RouteGrid> csGrid{};
    ReverseField csFieldA{};
    ReverseField csFieldB{};
    ReverseField csFieldC{};
    ReverseField csFieldMid{};
    Vec3 csPlantSpot{};
    bool csHasPendingPlayerSpawn = false;
    bool csPendingRoundResetAmmo = false;
    bool csPlayerPlanting = false;
    bool csPlayerDefusing = false;
    Vec3 csPendingPlayerSpawn{};
    double csPendingPlayerYaw = 0.0;
    std::uint64_t csBotBornGen = 200;
    std::int64_t csLastBotDamageTick = -1000;
    bool csPausedByBotMatch = false;
    struct PoseHistoryEntry {
        std::int64_t tick = 0;
        std::uint64_t bornTick = 0;
        DrillBodies::Pose pose{};
        Vec3 head{};
    };
    std::unordered_map<std::uint32_t, std::deque<PoseHistoryEntry>> botHistory;
    // round-record-v1
    record::Recorder recorder;
    std::vector<std::uint32_t> tickKills;
    DrillBodies::Shapes recordShapes{};
    std::vector<DrillFlash> flashes;
    std::vector<DrillFlashThrow> flashThrows;
    DrillBlind blind;
    bool nearsight = false; // agent-flash-v1
    ResolvedShot resolved;
    std::vector<DrillBodies::Shapes> shapes;
    std::vector<ShotTarget> targets;
    // presented-hit-v1 (port: app/site/local/presented-hitboxes.mjs): bot hit shapes as they were
    // before this tick moved the bots, i.e. the frame on screen when the click came in.
    struct PresentedTarget {
        std::uint32_t id{};
        std::uint64_t bornTick{};
        bool humanoid{};
        std::size_t count{};
        DrillBodies::Shapes shapes{};
    };
    std::vector<PresentedTarget> presented;
    std::int64_t presentedTick = -1;
    std::int64_t tick = 0, lastKill = -1, lastHurt = -1;
    std::uint32_t equipCount = 0;
    std::uint32_t lastId = 0;
    std::size_t misses = 0, expired = 0;
    double killScore = 0, reactionScore = 0, coverage = 0;
    double health, armor, armorMax, armorAbsorb, armorPool, armorReserve;
    std::map<std::string, std::array<double, 3>, std::less<>> armorTable; // kind -> points, absorb, pool
    std::string armorKind;

    // port: app/site/next/js/BiMsX6Xn.js (w5: armorKind, armor = points, armorPool = pool) @buy-menu-v1
    bool buy_armor(std::string_view kind)
    {
        const auto it = armorTable.find(kind);
        if (it == armorTable.end()) return false;
        armorKind = std::string(kind);
        armor = armorMax = it->second[0];
        armorAbsorb = it->second[1];
        armorPool = armorReserve = it->second[2];
        return true;
    }

    bool buy_skill(std::string_view kind)
    {
        bool changed = false;
        if (ability.agent == AgentId::none) {
            ability.agent = AgentId::jett;
            changed = true;
        }
        if (!ability.enabled) {
            ability.enabled = true;
            changed = true;
        }
        const bool all = (kind == "skill_all");
        const bool q = all || (kind == "skill_q");
        const bool e = all || (kind == "skill_e");
        const bool x = all || (kind == "skill_x");
        if (!q && !e && !x) return false;
        if (q) {
            auto refill = [&](int& v, int target) {
                if (v < target) { v = target; changed = true; }
            };
            switch (ability.agent) {
            case AgentId::jett:
                refill(ability.cloudburst.charges, 2);
                refill(ability.updraftCharges, 2);
                break;
            case AgentId::reyna:
                refill(ability.reCharges, 2);
                break;
            case AgentId::iso:
                refill(ability.isoCharges, 2);
                break;
            case AgentId::raze:
                refill(ability.rzCharges, 2);
                break;
            case AgentId::cypher:
                refill(ability.cyCageCharges, 2);
                refill(ability.cyTrapCharges, 2);
                break;
            case AgentId::chamber:
                refill(ability.headhunterAmmo, 8);
                break;
            default:
                break;
            }
        }
        if (e) {
            auto refill = [&](int& v, int target) {
                if (v < target) { v = target; changed = true; }
            };
            switch (ability.agent) {
            case AgentId::jett:
                if (ability.tailwindCharges < 1) { ability.tailwindCharges = 1; changed = true; }
                ability.tailwindKills = 0;
                break;
            case AgentId::reyna:
                refill(ability.reCharges, 2);
                break;
            case AgentId::iso:
                if (!ability.isoShield) { ability.isoShield = true; changed = true; }
                refill(ability.isoCharges, 2);
                break;
            case AgentId::raze:
                refill(ability.rzCharges, 2);
                break;
            case AgentId::cypher:
                if (ability.cyCamCooldownUntilTick > tick || ability.cyDartCooldownUntilTick > tick) {
                    ability.cyCamCooldownUntilTick = -1;
                    ability.cyDartCooldownUntilTick = -1;
                    changed = true;
                }
                break;
            default:
                break;
            }
        }
        if (x) {
            switch (ability.agent) {
            case AgentId::jett:
                if (ability.blades < 5 && !ability.bladestormActive) { ability.blades = 5; changed = true; }
                break;
            case AgentId::chamber:
                if (ability.tourdeforceAmmo < 5) { ability.tourdeforceAmmo = 5; changed = true; }
                break;
            case AgentId::raze:
                if (ability.rzUltUsed) { ability.rzUltUsed = false; changed = true; }
                break;
            default:
                break;
            }
        }
        if (changed) abilityView = ability_view(ability, abilityRules, tick);
        return changed;
    }
    bool tracking, trackingZones, trackPct, trackMs, botSmokes;
    std::vector<PropSmoke> propSmokes;
    std::size_t sceneSmokeCount = 0;
    std::array<double, 3> killPoints;
    double reactionBonus, quickReaction, slowReaction, trackingPoints, trackingBody;
    double expiredPenalty;
    
    // port: app/site/next/js/CnrSARj_.js (beautified 10038-10220) @f74986c
    MoveDodgeState moveDodgeState;
    MoveDodgeRules moveDodgeRules;
    MirrorHistory mirrorHistory;
    HunterSharedState hunterState;

    // auto-trades-native-v1 (port: app/site/local/auto-trades.mjs)
    struct AutoTradesState {
        struct Entry {
            std::size_t index = 0;
            std::vector<Vec3> pts;
        };
        struct Queued {
            std::size_t index = 0;
            double kpX = 0, kpZ = 0;
            double t0 = 0;
            bool back = false;
            bool punish = false;
        };
        std::vector<Entry> entries;
        std::int64_t seen = -1;
        std::vector<std::string> recent;
        double idleAt = -1;
        std::vector<double> ttk;
        std::vector<Queued> q;
        std::uint32_t rng = 1;
        double next_rand()
        {
            rng = rng + 0x6d2b79f5u;
            std::uint32_t t = (rng ^ (rng >> 15)) * (1u | rng);
            t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
            return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
        }
    };
    AutoTradesState autoTrades;

    // hold-dot-native-v1 (port: app/site/local/hold-dot.mjs, hold-dot-display.mjs)
    struct HoldDotState {
        enum class Phase { hold, extra, lead };
        enum class Green { always, bot, short_ };
        Vec3 pos{};
        double deg = 1.5;
        double ready = 0.2;
        double lead = 0.0;
        bool keep = false;
        double waitMin = 0.0;
        double waitMax = 0.0;
        bool every = false;
        Green green = Green::always;
        Random rng;
        bool wait = true;
        Phase phase = Phase::hold;
        bool on = false;
        double inside = 0.0;
        double outside = 0.0;
        double extra = 0.0;
        double left = 0.0;
        std::int64_t base = 0;
        std::int64_t off = 0;
        std::optional<std::int64_t> freeTick;
        std::optional<std::int64_t> seenTick;
        double roll()
        {
            if (waitMax <= waitMin) return waitMin;
            return rng.range({waitMin, waitMax});
        }
    };
    std::optional<HoldDotState> holdDot;

    // copycat-reyna-iso-native-v1 (port: BiMsX6Xn.js aimReplayIso, CnrSARj_.js aimCcGhost, copycat-raze.mjs)
    struct CopycatState {
        std::uint64_t bornTick = 0;
        bool parsed = false;
        std::vector<double> isoCasts;
        int isoN = -1;
        double isoLastTime = -1e9;
        bool isoShield = false;
        bool dismiss = false;
        struct RzAct { double t; int kind; }; // 1=throw, 2=equip/back, 3=away, 4=fire, 5=jEquip, 6=jAway, 7=jAtk, 8=jSmoke
        struct RzFire { double t; Vec3 from, dir; };
        struct RzKnife { double t; Vec3 dir; int count; bool fan; };
        std::vector<RzAct> rzActs;
        std::vector<RzFire> rzFires;
        std::vector<RzKnife> rzKnives;
        int rzSeen = 0;
        int jkSeen = 0;
        bool rocketActive = false;
        Vec3 rocketPos{}, rocketDir{};
        double rocketAge = 0.0;
        std::int64_t rocketBorn = -1;
        std::optional<Vec3> boomPos;
        std::int64_t boomTick = -1;
    };
    std::unordered_map<std::uint32_t, CopycatState> copycats;

    // studio-take-native-v1 (port: CnrSARj_.js aimStudioRecord / aimStudioMoveState /
    // aimStudioRazeEvents / aimStudioJettEvents, copycat-record-ms-v1/v2, copycat-raze-arms-v1,
    // copycat-jett-arms-v1). While the scene has rules.studioRecord every tick of the player is kept,
    // keyed by tick, and handed out in the worker's "studio-take" message shape.
    struct StudioTake {
        bool active = false;
        double dt = 0;
        std::int64_t last = 0;
        std::map<std::int64_t, std::vector<double>> rows;
        std::map<std::int64_t, std::int64_t> rq;
        std::map<std::int64_t, std::array<std::int64_t, 6>> rzs;
        std::map<std::int64_t, std::array<std::int64_t, 4>> jts;
        std::map<std::int64_t, Vec3> smokes;
        nlohmann::json out = nlohmann::json::array();
        nlohmann::json outSmokes = nlohmann::json::array();
        bool sendReset = false;
    };
    StudioTake take;
    std::optional<DrillRound::TrackOn> trackOn;
    bool cypherPrevFire = false;
    bool cypherFireBuffered = false;
    bool cypherWaitFireRelease = false;
    bool cypherPrevUse = false;
    ViewAngles cypherPrevView{};
    bool cypherWasCamPossessed = false;
    std::vector<CypherBotTarget> cypherBots;
    std::vector<CypherBotEffect> cypherEffects;
    std::int64_t takeKnifeTick = -1;
    bool takeKnifeBurst = false;
    int takeKnifeBefore = 5;

    bool noGun() const
    {
        return drill.doc.rules.scoring == "tracking" && drill.doc.rules.extras.value("trackNoFire", false);
    }

    int take_agent_code() const
    {
        if (!ability.enabled) return 0;
        switch (ability.agent) {
        case AgentId::neon: return 2;
        case AgentId::raze: return 3;
        case AgentId::reyna: return 4;
        case AgentId::iso: return 5;
        case AgentId::chamber: return 6;
        case AgentId::jett: return 1;
        default: return 0;
        }
    }

    void studio_record(const MovementInput& move, bool fire)
    {
        if (!drill.doc.rules.extras.value("studioRecord", false)) return;
        const auto t = static_cast<std::int64_t>(tick);
        if (!take.active || t <= 1) {
            take = StudioTake{};
            take.active = true;
            take.dt = tick_seconds;
            take.sendReset = true;
        }
        const auto& p = player;
        const auto& A = ability;
        std::vector<double> row{p.position.x, p.position.y, p.position.z, p.crouchAmount,
                                fire ? 1.0 : 0.0, p.grounded ? 0.0 : 1.0};
        // aimStudioMoveState
        const auto prevIt = take.rows.find(t - 1);
        const std::vector<double>* prev = prevIt != take.rows.end() ? &prevIt->second : nullptr;
        std::int64_t q = -1;
        if (!p.grounded) {
            for (const auto& m : A.rzMods) if (!m.ult && m.at == t) q = t;
            if (q < 0) {
                const auto it = take.rq.find(t - 1);
                q = it != take.rq.end() ? it->second : -1;
            }
        }
        take.rq[t] = q;
        int ms = 0;
        std::int64_t at = -1;
        const bool reyna = A.enabled && A.agent == AgentId::reyna;
        if (reyna && A.reDismissUntil > t) { ms = 8; at = A.reDismissAt >= 0 ? A.reDismissAt : t; }
        else if (reyna && A.reRecoveryUntil > t) { ms = 9; at = A.reDismissUntil; }
        else if (A.isoCastUntil > t) { ms = 10; at = A.isoFocusAt >= 0 ? A.isoFocusAt : t; }
        else if (A.slideAt >= 0) { ms = 2; at = A.slideAt; }
        else if (A.gliding) ms = 5;
        else {
            if (A.tailwindPhase == 3) { ms = 3; at = A.tailwindSince; }
            if (A.updraftAt >= 0 && t < A.updraftUntil && A.updraftAt >= at) { ms = 4; at = A.updraftAt; }
            if (q >= 0 && q >= at) { ms = 6; at = q; }
            if (ms == 0 && A.highGear) { ms = 1; at = A.highGearAt; }
            if (ms == 0 && move.walk && p.grounded) ms = 7;
        }
        if (at < 0) at = prev && prev->size() > 7 && (*prev)[6] == ms ? static_cast<std::int64_t>((*prev)[7]) : t;
        const double yaw = p.view.yaw;
        const double sp = std::hypot(p.velocity.x, p.velocity.z);
        const double dir = ms == 2 && (A.slideDirX != 0 || A.slideDirZ != 0) ? std::atan2(-A.slideDirX, -A.slideDirZ)
            : ms == 3 && (A.tailwindDirX != 0 || A.tailwindDirZ != 0) ? std::atan2(-A.tailwindDirX, -A.tailwindDirZ)
            : sp > .1 ? std::atan2(-p.velocity.x, -p.velocity.z) : yaw;
        const auto r4 = [](double v) { return std::round(v * 1e4) / 1e4; };
        const auto r3 = [](double v) { return std::round(v * 1e3) / 1e3; };
        row.insert(row.end(), {double(ms), double(at), r4(yaw), r4(dir), double(take_agent_code())});
        // aimStudioRazeEvents
        if (A.enabled && A.agent == AgentId::raze) {
            const auto bIt = take.rzs.find(t - 1);
            const std::array<std::int64_t, 6> b = bIt != take.rzs.end() ? bIt->second
                : std::array<std::int64_t, 6>{-1, -1, -1, -1, -1, -1};
            const auto& s = A.rzSat;
            const std::array<std::int64_t, 6> now{A.rzThrowAt, s && s->stuck ? std::int64_t(s->id) : -1,
                A.rzSatchelBoomTick, A.rzEquipAt, A.rzFireAt, A.rzRocketBoom ? A.rzRocketBoomTick : -1};
            take.rzs[t] = now;
            const auto ev = [&](int k, double a = 0, double b2 = 0, double c = 0, double d = 0, double e = 0, double f = 0) {
                row.insert(row.end(), {double(k), r3(a), r3(b2), r3(c), r3(d), r3(e), r3(f)});
            };
            if (now[2] != b[2] && now[2] == t && A.rzSatchelBoom)
                ev(3, A.rzSatchelBoom->x, A.rzSatchelBoom->y, A.rzSatchelBoom->z, A.rzSatchelBoomArmed ? 1 : 0);
            if (now[0] != b[0] && now[0] == t && s && s->born == t)
                ev(1, s->position.x, s->position.y, s->position.z, s->velocity.x, s->velocity.y, s->velocity.z);
            if (now[1] != b[1] && now[1] >= 0)
                ev(2, s->position.x, s->position.y, s->position.z, s->normal.x, s->normal.y, s->normal.z);
            if (now[3] != b[3] && now[3] == t) ev(4, A.rzQuick ? 1 : 0);
            if (now[4] != b[4] && now[4] == t && A.rzRocket)
                ev(5, A.rzRocket->position.x, A.rzRocket->position.y, A.rzRocket->position.z,
                   A.rzRocket->direction.x, A.rzRocket->direction.y, A.rzRocket->direction.z);
            if (now[5] != b[5] && now[5] == t && A.rzRocketBoom)
                ev(6, A.rzRocketBoom->x, A.rzRocketBoom->y, A.rzRocketBoom->z);
            if (b[3] >= 0 && now[3] < 0 && now[4] < 0 && b[4] < 0 && now[0] != t) ev(7);
        }
        // aimStudioJettEvents
        if (A.enabled && A.agent == AgentId::jett) {
            const auto bIt = take.jts.find(t - 1);
            const std::array<std::int64_t, 4> b = bIt != take.jts.end() ? bIt->second
                : std::array<std::int64_t, 4>{0, -1, 5, -1};
            const std::array<std::int64_t, 4> now{A.bladestormActive ? 1 : 0, takeKnifeTick,
                A.blades, A.cloudburst.phase == 1 ? A.cloudburst.since : -1};
            take.jts[t] = now;
            const auto ev = [&](int k, double a = 0, double b2 = 0, double c = 0, double d = 0, double e = 0, double f = 0) {
                row.insert(row.end(), {double(k), r4(a), r4(b2), r4(c), r4(d), r4(e), r4(f)});
            };
            if (now[0] && !b[0]) ev(8);
            const bool burst = takeKnifeTick == t && takeKnifeBurst;
            if (now[0] && (burst || (b[0] && (now[1] != b[1] || now[2] < b[2])))) {
                const double x = p.view.pitch, c = std::cos(x);
                ev(9, -std::sin(yaw) * c, std::sin(x), -std::cos(yaw) * c,
                   burst ? std::max(1, takeKnifeBefore) : 1, burst ? 1 : 0);
            }
            if (!now[0] && b[0]) ev(11);
            if (now[3] == t && b[3] != t) ev(12);
        }
        take.rows[t] = row;
        // Smokes: the tick a Cloudburst lands.
        std::optional<Vec3> smoke;
        for (const auto& z : A.cloudburst.zones) {
            if (z.bornTick == t) { smoke = z.position; break; }
        }
        const bool had = take.smokes.contains(t);
        if (smoke) take.smokes[t] = *smoke;
        else if (had) take.smokes.erase(t);
        take.last = t;
        take.out.push_back(t);
        take.out.push_back(row);
        if (smoke || had) {
            take.outSmokes.push_back(t);
            take.outSmokes.push_back(smoke ? nlohmann::json{smoke->x, smoke->y, smoke->z} : nlohmann::json(nullptr));
        }
    }

    std::optional<nlohmann::json> take_drain()
    {
        if (!take.active || take.out.empty()) return std::nullopt;
        nlohmann::json m{{"dt", take.dt}, {"last", take.last}, {"reset", take.sendReset},
                         {"rows", std::exchange(take.out, nlohmann::json::array())},
                         {"smokes", std::exchange(take.outSmokes, nlohmann::json::array())}};
        take.sendReset = false;
        return m;
    }

    // safeSpawn / sight (port: BiMsX6Xn.js aimSafeSpawn)
    struct SafeSpawnConfig {
        std::vector<Vec3> spots;
        double minDist = 12.0;
        bool sight = true;
    };
    std::unordered_map<std::string, SafeSpawnConfig> safeSpawns;

    // raze-intercept-double-satchel (port: app/site/local/raze-intercept.mjs)
    struct RazeInterceptState {
        struct Satchel {
            Vec3 from{}, to{}, pos{};
            double throwT = 0.0, stickT = 0.0, boomT = 0.0;
            bool thrown = false, done = false;
            std::int64_t boomTick = -1; // raze-satchel-fx-v1: its own blast (web pack.boomTick)
        };
        struct Run {
            std::string wall, style, quality, shot;
            double seconds = 0.0, fireAt = 0.0, see = 0.5, equipT = -1.0;
            std::vector<std::pair<double, bool>> launcherAt; // raze-bot-anim-v2: (t, launcher out)
            std::vector<double> f;
            bool mirror = false;
            std::vector<Satchel> packs;
        };
        std::string templateId;
        std::vector<Run> runs;
        bool active = false;
        int attempt = 0;
        std::uint32_t actorId = 0;
        std::uint64_t bornTick = 0;
        std::int64_t startTick = 0;
        int holdState = 0; // 0=wait, 1=hold, 2=free, 3=left
        double holdInside = 0.0, holdOutside = 0.0;
        std::int64_t freeTick = -1;
        std::vector<std::string> recentWalls;
        std::vector<std::size_t> usedRuns;
        std::size_t runIdx = 0;
        double delay = 0.0, launchT = 0.0, lastBoomT = 0.0, fireAt = 0.0, seconds = 0.0;
        bool fired = false, rocketActive = false, finished = false, redo = false, equipped = false;
        double equipT = -1.0;
        // raze-bot-anim-v2 (raze-intercept.mjs stepRun / bodyState): run clock, velocity, launcher
        // and the layered body animation state (web s.anim, s.jumpFire).
        double now = 0.0;
        Vec3 velocity{};
        std::vector<std::pair<double, bool>> launcherAt;
        bool launcher = false;
        int jumpFire = -1; // -1 undefined, 0 ground fire, 1 jump fire
        struct Anim {
            bool init = false;
            double air = 0, airT = 0, run = 0, gait = 0, f = 0, r = 0, old = 0, mixed = 1;
            bool was = true;
            double N = 1, E = 0, S = 0, W = 0;
        } anim;
        Vec3 rocketPos{}, rocketDir{};
        double rocketAge = 0.0;
        std::int64_t rocketBorn = -1;
        std::optional<Vec3> boomPos;
        std::int64_t boomTick = -1;
        std::vector<Satchel> packs;
    };
    std::optional<RazeInterceptState> razeIntercept;

    // iso-ult-kill-contract (port: app/site/local/iso-duel-bot.mjs)
    struct IsoDuelState {
        bool enabled = false;
        double dropAt = 4.3;
        double timeout = 13.0;
        bool botShield = false;
        std::uint64_t bornTick = 0;
        std::string plan;
        double dir = 1.0;
        double at = -1.0;
        double phEnd = -1.0;
        std::string ph = "init";
        double vx = 0.0, vz = 0.0;
        int dk = -1;
        std::vector<Vec3> covers;
        Vec3 playerCover{};
        bool hasPlayerCover = false;
        // iso-duel-result-native-v1 (CnrSARj_.js __isoRes): this duel's result and the duel count.
        std::string result;
        double resultAt = 0.0;
        std::uint32_t duels = 0;
    };
    IsoDuelState isoDuel;

    struct DropBlockRange {
        std::size_t first = 0;
        std::size_t end = 0;
        double dropAt = 0.0;
        bool active = true;
    };
    std::vector<DropBlockRange> dropCollisionRanges;
    std::vector<DropBlockRange> dropProjectileRanges;

    static bool has_drop_block(const SceneDoc& doc)
    {
        return std::ranges::any_of(doc.blocks, [](const SceneBlock& b) {
            const auto it = b.extras.find("dropAt");
            return it != b.extras.end() && it->is_number();
        });
    }

    State(DrillFile file, const std::filesystem::path& drillRules,
          const DrillBodies& bodyRules, const MovementRules& movementRules,
          const WeaponRules& weaponRules, const CollisionWorld& pawn,
          const ProjectileWorld& bullets, const DrillOptions& options)
        : bodies(bodyRules), movement(movementRules), weapons(weaponRules),
          ownedCollision(has_drop_block(file.doc) ? std::optional(pawn) : std::nullopt),
          ownedProjectiles(has_drop_block(file.doc) ? std::optional(bullets) : std::nullopt),
          collision(ownedCollision ? *ownedCollision : pawn),
          projectiles(ownedProjectiles ? *ownedProjectiles : bullets),
          botGround(options.botGround ? *options.botGround : bullets),
          drill(std::move(file)),
          rules(av::read_json(drillRules)),
          abilityRules(AbilityRules::load(
              av::read_json(drillRules.parent_path() / "upstream.json"))),
          weapon(&weapons.weapon(drill.doc.rules.weapon)),
          gun(equip_weapon(*weapon)), baseWeapon(weapon), baseGun(gun), random(seed(options))
    {
        tuning = settings(rules, movementRules.document());
        const auto scene = drill.doc.rules;
        const auto lockAgentStr = scene.extras.value("lockAgent", std::string{});
        const bool noAgent = lockAgentStr == "none" || (scene.agent && *scene.agent == "none");
        const auto playerAgentStr = scene.extras.value("playerAgent", std::string{});
        const auto chosen = noAgent ? AgentId::none
            : scene.agent ? agent_from_string(*scene.agent)
            : !playerAgentStr.empty() ? agent_from_string(playerAgentStr)
            : options.agent.value_or(AgentId::jett);
        ability.agent = noAgent ? AgentId::none : (chosen == AgentId::none ? AgentId::jett : chosen);
        // port: app/site/local/jett-kit.mjs, neon-kit.mjs, chamber-kit.mjs @f74986c
        // Jett and Neon need a movable, non-melee round or their own scene rules. Chamber
        // needs any non-melee weapon; upstream does not require a movable round for it.
        const bool melee = scene.weapon == "melee";
        const auto agentKey = agent_name(ability.agent);
        const bool sceneOptIn = !melee && scene.playerMovable
            || scene.extras.contains(agentKey) && !scene.extras.at(agentKey).is_null();
        const bool kitEnabled = (ability.agent == AgentId::chamber
            || ability.agent == AgentId::reyna || ability.agent == AgentId::iso
            || ability.agent == AgentId::raze || ability.agent == AgentId::cypher) ? !melee : sceneOptIn;
        ability.enabled = !noAgent && !is_no_kit_agent(ability.agent) && abilityRules.enabled &&
                          scene.abilities.value_or(true) && kitEnabled;
        ability.tailwindCharges = abilityRules.jett.tailwind.maxCharges;
        ability.updraftCharges = abilityRules.jett.updraft.maxCharges;
        ability.blades = abilityRules.jett.bladestormKnives;
        ability.cloudburst.charges = abilityRules.jett.cloudburst.maxCharges;
        ability.headhunterAmmo = weapons.weapon(
            abilityRules.chamber.headhunterWeapon).magazineSize;
        ability.tourdeforceAmmo = weapons.weapon(
            abilityRules.chamber.tourdeforceWeapon).magazineSize;
        ability.reCharges = abilityRules.reyna.devourCharges;
        ability.reHealth = tuning.health;
        ability.isoCharges = abilityRules.iso.charges;
        ability.rzCharges = abilityRules.raze.charges;
        apply_rank(drill, rules, options, result);
        // port: app/drill-shuffle.js (v1.5.0) Creator-to-lobby scene shuffle @f74986c
        const std::string* share = drill.item.shareCode.empty() ? nullptr : &drill.item.shareCode;
        Random shuffleRng{seed(options)};
        drill_detail::apply_scene_shuffle(drill.doc, shuffleRng, share);
        pick_player_spawn(drill.doc, seed(options));
        const Random round{seed(options)};
        spawners = make_spawners(drill.doc, round);
        dispatchers = make_dispatchers(drill.doc, round);
        if (const auto it = drill.doc.extras.find("dispatchers");
            it != drill.doc.extras.end() && it->is_array()) {
            const std::int64_t docSeed = drill.doc.rules.extras.value("seed", std::int64_t{0});
            autoTrades.rng = static_cast<std::uint32_t>(
                docSeed != 0 ? docSeed : static_cast<std::int64_t>(seed(options)));
            for (const auto& node : *it) {
                if (!node.is_object() || !node.value("auto", false)) continue;
                const auto id = node.value("id", std::string{});
                const auto d = std::ranges::find(dispatchers, id, &Dispatcher::id);
                if (d == dispatchers.end()) continue;
                d->gate.afterKill = {"__auto_trade_never__"};
                d->gate.killSeen = 0;
                d->gate.initialized = true;
                AutoTradesState::Entry entry;
                entry.index = static_cast<std::size_t>(std::distance(dispatchers.begin(), d));
                if (const auto pts = node.find("autoPts"); pts != node.end() && pts->is_array()) {
                    for (const auto& p : *pts) {
                        if (p.is_object()) {
                            entry.pts.push_back(
                                {p.value("x", 0.0), p.value("y", 0.0), p.value("z", 0.0)});
                        }
                    }
                }
                autoTrades.entries.push_back(std::move(entry));
            }
            for (const auto& node : *it) {
                if (!node.is_object() || !node.contains("safeSpawn") || !node["safeSpawn"].is_object()) continue;
                const auto& ss = node["safeSpawn"];
                if (!ss.contains("spots") || !ss["spots"].is_array() || ss["spots"].empty()) continue;
                SafeSpawnConfig cfg;
                cfg.minDist = ss.value("min", 12.0);
                cfg.sight = ss.value("sight", true);
                for (const auto& sp : ss["spots"]) {
                    if (sp.is_object()) {
                        cfg.spots.push_back({sp.value("x", 0.0), sp.value("y", 0.0), sp.value("z", 0.0)});
                    }
                }
                if (!cfg.spots.empty()) {
                    safeSpawns[node.value("id", std::string{})] = std::move(cfg);
                }
            }
        }
        if (const auto it = drill.doc.rules.extras.find("razeIntercept");
            it != drill.doc.rules.extras.end() && it->is_object()
            && it->contains("runs") && (*it)["runs"].is_array() && !(*it)["runs"].empty()) {
            RazeInterceptState ri;
            ri.active = true;
            ri.templateId = it->value("templateId", std::string{});
            for (const auto& r : (*it)["runs"]) {
                if (!r.is_object() || !r.contains("f") || !r["f"].is_array()) continue;
                for (int mirror = 0; mirror <= 1; ++mirror) {
                    RazeInterceptState::Run run;
                    run.wall = (mirror ? "R" : "L") + r.value("wall", std::string("L1")).substr(1);
                    run.style = r.value("style", std::string("cancel"));
                    run.quality = r.value("quality", std::string("perfect"));
                    run.seconds = r.value("seconds", 4.5);
                    run.fireAt = r.value("fireAt", 3.5);
                    double boom = 0.0;
                    if (r.contains("events") && r["events"].is_array()) {
                        for (const auto& ev : r["events"]) {
                            const auto kind = ev.value("kind", std::string{});
                            const double t = ev.value("t", 0.0);
                            const auto& pos = ev.contains("position") ? ev["position"] : nlohmann::json::object();
                            const double m = mirror ? -1.0 : 1.0;
                            const Vec3 p{m * pos.value("x", 0.0), pos.value("y", 0.0), pos.value("z", 0.0)};
                            if (kind == "razeUltEquip" && run.equipT < 0.0) run.equipT = t;
                            if (kind == "razeUltEquip" || kind == "razeUltReequip") run.launcherAt.push_back({t, true});
                            if (kind == "razeSatchelThrow") run.launcherAt.push_back({t, false});
                            if (kind == "razeSatchelThrow") {
                                RazeInterceptState::Satchel sat;
                                sat.throwT = t;
                                sat.from = p;
                                run.packs.push_back(sat);
                            } else if (kind == "razeSatchelStick" && !run.packs.empty()) {
                                run.packs.back().stickT = t;
                                run.packs.back().to = p;
                            } else if (kind == "razeSatchelBoom" && !run.packs.empty()) {
                                run.packs.back().boomT = t;
                                run.packs.back().to = p;
                                if (run.packs.back().stickT <= 0.0) run.packs.back().stickT = t;
                                boom = t;
                            }
                        }
                    }
                    const double d = r.contains("see") ? r.value("see", 0.5) : (run.fireAt - boom);
                    run.see = d;
                    run.shot = d < 0.55 ? "fast" : (d < 0.95 ? "mid" : "slow");
                    run.f = r["f"].get<std::vector<double>>();
                    run.mirror = (mirror == 1);
                    ri.runs.push_back(std::move(run));
                }
            }
            if (!ri.runs.empty()) razeIntercept = std::move(ri);
        }
        if (const auto it = drill.doc.rules.extras.find("isoDuel");
            it != drill.doc.rules.extras.end() && it->is_object()) {
            isoDuel.enabled = true;
            isoDuel.dropAt = it->value("dropAt", 4.3);
            isoDuel.timeout = it->value("timeout", 13.0);
            isoDuel.botShield = it->value("botShield", false);
        }
        init_drop_blocks();
        if (const auto it = drill.doc.extras.find("waves"); it != drill.doc.extras.end()
            && it->is_object() && it->contains("plans") && (*it)["plans"].is_array()) {
            waves.emplace();
            waves->config = *it;
            waves->rng = round.fork(57005);
            waves->nextAt = std::max(0.0, it->value("first", 0.0));
            for (const auto& plan : (*it)["plans"]) {
                if (plan.is_object() && plan.contains("bots") && plan["bots"].is_array()
                    && !plan["bots"].empty()) waves->plans.push_back(plan);
            }
            waves->over = waves->plans.empty();
        }
        result.targetsTotal = targets_total(drill.doc, dispatchers);
        if (const auto it = drill.doc.rules.extras.find("holdDot");
            it != drill.doc.rules.extras.end() && it->is_object()
            && it->contains("x") && it->contains("y") && it->contains("z")
            && (*it)["x"].is_number() && (*it)["y"].is_number() && (*it)["z"].is_number()) {
            HoldDotState hd;
            hd.pos = {(*it)["x"].get<double>(), (*it)["y"].get<double>(), (*it)["z"].get<double>()};
            hd.deg = std::clamp(it->value("deg", 1.5), 0.3, 10.0);
            hd.ready = std::clamp(it->value("ready", 0.2), 0.0, 5.0);
            hd.lead = std::clamp(it->value("lead", 0.0), 0.0, 3.0);
            hd.keep = it->value("keep", false);
            if (it->contains("wait") && (*it)["wait"].is_array() && (*it)["wait"].size() >= 2
                && (*it)["wait"][0].is_number() && (*it)["wait"][1].is_number()) {
                hd.waitMin = std::clamp((*it)["wait"][0].get<double>(), 0.0, 10.0);
                hd.waitMax = std::max(hd.waitMin, std::clamp((*it)["wait"][1].get<double>(), 0.0, 10.0));
            }
            hd.every = it->value("every", false);
            const auto g = it->value("green", std::string("always"));
            hd.green = g == "bot" ? HoldDotState::Green::bot
                : (g == "short" ? HoldDotState::Green::short_ : HoldDotState::Green::always);
            hd.rng = round.fork(0x48444F54u);
            hd.extra = hd.roll();
            holdDot = std::move(hd);
        }
        propSmokes = make_prop_smokes(drill.doc, rules);
        sceneSmokeCount = propSmokes.size();
        botSmokes = !propSmokes.empty()
            || std::ranges::any_of(drill.doc.actors, [](const SceneActor& actor) {
            return std::ranges::any_of(actor.behaviors, [](const Behavior& entry) {
                const auto* replay = entry.as<ReplayBehavior>();
                return replay && !replay->smokes.empty();
            });
        });
        reset_player();
        player.view.yaw = drill.doc.playerSpawn.yaw;
        const auto& score = rules.at("scoring");
        tracking = drill.doc.rules.scoring == "tracking";
        trackingZones = tracking && drill.doc.rules.extras.value("trackingZones", false);
        trackPct = tracking && drill.doc.rules.extras.value("trackPct", false);
        trackMs = tracking && drill.doc.rules.extras.value("trackMs", false);
        result.trackingZones = trackingZones;
        result.trackPct = trackPct;
        result.trackMs = trackMs;
        killPoints = score.at("killPoints");
        reactionBonus = score.at("reactionBonus");
        quickReaction = score.at("quickReaction");
        slowReaction = score.at("slowReaction");
        trackingPoints = score.at("trackingPoints");
        trackingBody = score.at("trackingBody");
        expiredPenalty = std::max(0.0, drill.doc.rules.extras.value("expiredPenalty", 0.0));
        
        // port: app/site/next/js/CnrSARj_.js (beautified 10038-10220) @f74986c
        moveDodgeRules = move_dodge_rules(drill.doc.rules.extras);
        const auto kind = drill.doc.rules.extras.value("startArmor", std::string("heavy"));
        // buy-menu-v1: keep the armor table so the buy menu can swap kinds mid-round.
        for (const auto& [name, row] : rules.at("combat").at("armor").items()) {
            armorTable[name] = row.get<std::array<double, 3>>();
        }
        armorKind = kind == "none" ? std::string() : kind;
        const std::array<double, 3> armorSettings = kind == "none" ? std::array<double, 3>{}
            : rules.at("combat").at("armor").at(kind).get<std::array<double, 3>>();
        armor = armorMax = armorSettings[0];
        armorAbsorb = armorSettings[1];
        armorPool = armorReserve = armorSettings[2];
        health = tuning.health;
    }

    std::uint32_t seed(const DrillOptions& options) const
    {
        return options.seed.value_or(static_cast<std::uint32_t>(drill.doc.meta.seed));
    }

    // port: app/site/next/js/BiMsX6Xn.js (v5 initial player) @f74986c
    void reset_player()
    {
        const auto& spawn = drill.doc.playerSpawn;
        player.position = point(spawn.position);
        player.velocity = {};
        player.grounded = true;
        player.stationaryTicks = 0;
        player.jumpStartY = player.position.y;
        player.jumpHighY = player.position.y;
        player.landSlowElapsed = 0;
        player.landSlowIntensity = 0;
        player.hitSlowType = -1;
        player.hitSlowAirDrag = false;
    }

    // port: app/site/next/js/BiMsX6Xn.js (b5 fall respawn) @f74986c
    void respawn_player()
    {
        reset_player();
        ropeIndex = -1; // player-ropes-v1
        ropeTicks.reset();
        player.grounded = false;
    }

    // Ability events emitted between ticks (weapon key, slot switch) survive the next clear.
    void stage_pending_events(std::size_t before)
    {
        if (abilityEvents.size() > before) {
            pendingAbilityEvents.insert(pendingAbilityEvents.end(),
                abilityEvents.begin() + static_cast<std::ptrdiff_t>(before), abilityEvents.end());
            abilityEvents.resize(before);
        }
    }

    // port: app/site/next/js/CnrSARj_.js (Blade Storm toggle, chamber-kit-v1) @f74986c
    void save_ability_ammo()
    {
        if (!abilityWeaponActive) {
            return;
        }
        if (abilityWeaponId == abilityRules.jett.bladestormWeapon) {
            ability.blades = gun.magazine;
        } else if (abilityWeaponId == abilityRules.chamber.headhunterWeapon) {
            ability.headhunterAmmo = gun.magazine;
        } else if (abilityWeaponId == abilityRules.chamber.tourdeforceWeapon) {
            ability.tourdeforceAmmo = gun.magazine;
        }
    }

    void end_ability_weapon()
    {
        if (!abilityWeaponActive) {
            return;
        }
        save_ability_ammo();
        const auto slot = abilityWeaponId == abilityRules.jett.bladestormWeapon ? AbilitySlot::x
            : abilityWeaponId == abilityRules.chamber.headhunterWeapon ? AbilitySlot::q
                                                                       : AbilitySlot::x;
        abilityEvents.push_back({AbilityEventType::end, slot, 0, "weapon"});
        abilityWeaponActive = false;
        abilityWeaponId.clear();
        ability.bladestormActive = false;
        ability.chamberActive = false;
        weapon = baseWeapon;
        gun = baseGun;
        if (weapon->id == "melee") {
            // port: app/site/next/js/OkAdunfX.js:852,948 (Ur clears melee events, reset to katana) @91eb5be
            gun.naru = {av::melee::NaruForm::katana, -1, true};
            gun.melee = {};
        }
        gun.tick = tick;
        // chamber-ads-swap-v1: the gun comes back unscoped, like any equip (it was saved as it went
        // away, scope included, so it used to return still aimed in).
        gun.zoomLevel = 0;
        gun.adsAmount = 0;
        gun.zoomMagnification = gun.zoomFrom = gun.zoomTarget = 1;
        gun.zoomAmount = 1;
        gun.zoomDuration = 0;
        gun.zoomUnlockTick = 0;
        gun.equipReadyTick = tick + static_cast<std::int64_t>(
            std::ceil(baseWeapon->equipReadySeconds * tick_rate - 1e-9));
        ++equipCount;
    }

    void begin_ability_weapon(std::string_view id, int ammo)
    {
        if (abilityWeaponActive) {
            save_ability_ammo();
            if (abilityWeaponId == id) {
                end_ability_weapon();
                return;
            }
        } else {
            baseWeapon = weapon;
            baseGun = gun;
        }
        weapon = &weapons.weapon(id);
        gun = equip_weapon(*weapon);
        gun.tick = tick;
        gun.equipReadyTick = tick + static_cast<std::int64_t>(
            std::ceil(weapon->equipReadySeconds * tick_rate - 1e-9));
        gun.magazine = ammo;
        abilityWeaponActive = true;
        abilityWeaponId = id;
        ability.bladestormActive = id == abilityRules.jett.bladestormWeapon;
        ability.chamberActive = !ability.bladestormActive;
        if (ability.bladestormActive) {
            ability.bladeBurst = false;
        }
        abilityEvents.push_back({AbilityEventType::swap,
            ability.bladestormActive ? AbilitySlot::x
                : id == abilityRules.chamber.headhunterWeapon ? AbilitySlot::q : AbilitySlot::x,
            0, "equip"});
        ++equipCount;
    }

    void apply_ability_weapon(AbilityWeaponRequest request)
    {
        switch (request) {
        case AbilityWeaponRequest::bladeStorm:
            if (!abilityRules.jett.bladestorm) {
                return;
            }
            if (!ability.bladestormActive && ability.blades <= 0) {
                return;
            }
            begin_ability_weapon(abilityRules.jett.bladestormWeapon, ability.blades);
            break;
        case AbilityWeaponRequest::chamberHeadhunter:
            if (!abilityRules.chamber.headhunter) {
                return;
            }
            begin_ability_weapon(abilityRules.chamber.headhunterWeapon,
                                 ability.headhunterAmmo);
            break;
        case AbilityWeaponRequest::chamberTourdeForce:
            if (!abilityRules.chamber.tourdeforce) {
                return;
            }
            begin_ability_weapon(abilityRules.chamber.tourdeforceWeapon,
                                 ability.tourdeforceAmmo);
            break;
        default:
            break;
        }
    }

    [[nodiscard]] double floor_distance() const
    {
        // port: app/site/next/js/CnrSARj_.js (wD pawn ray) and jett-kit.mjs @f74986c
        const auto& glide = abilityRules.jett.glide;
        const double reach = glide.floorRayMeters;
        const double hit = collision.floor_distance(
            player.position + Vec3{0, glide.floorRayOffset, 0}, reach,
            glide.floorRayMinNormal);
        return hit < reach ? std::max(0.0, hit - glide.floorRayOffset)
                           : std::numeric_limits<double>::infinity();
    }

    // port: app/site/local/weapon-loadout.mjs (select) @f74986c
    // port: app/site/next/js/CnrSARj_.js (switch request and equipTick) @f74986c
    void equip(std::string_view id, WeaponState state, double readySeconds)
    {
        // agent-kits-v1: reyna-switch-mid-dismiss-v1 (CnrSARj_.js:20850,22519).
        if (ability.enabled && ability.agent == AgentId::reyna && reyna_hands_busy(ability, tick)) {
            pendingEquip = PendingEquip{std::string(id), state, readySeconds};
            return;
        }
        const auto before = abilityEvents.size();
        // A slot switch while an ability weapon is out returns the held gun and then
        // applies the requested slot, so the player's choice wins over the restore.
        if (abilityWeaponActive) {
            end_ability_weapon();
        }
        weapon = &weapons.weapon(id);
        state.tick = tick;
        state.zoomLevel = 0;
        state.adsAmount = 0;
        state.zoomMagnification = state.zoomFrom = state.zoomTarget = 1;
        state.zoomAmount = 1;
        state.zoomDuration = 0;
        state.zoomUnlockTick = 0;
        state.reloadEndTick = 0;
        state.reloadRoundEndTick = 0;
        state.reloadDurationSeconds = 0;
        state.reloadEmpty = false;
        state.reloadPerRound = false;
        state.burstRemaining = 0;
        state.firedThisPress = false;
        if (weapon->id == "melee") state.viewmodel_burst = {};
        state.equipReadyTick = tick + std::max<std::int64_t>(0,
            std::llround(readySeconds * tick_rate));
        if (weapon->id == "melee") {
            // port: app/site/next/js/OkAdunfX.js:852,948 (Ur clears melee events, reset to katana) @91eb5be
            state.naru = {av::melee::NaruForm::katana, -1, true};
            state.melee = {};
        } else {
            state.naru.was_melee = false;
        }
        gun = state;
        ++equipCount;
        stage_pending_events(before);
    }

    void cancel_ability_weapon()
    {
        const auto before = abilityEvents.size();
        end_ability_weapon();
        stage_pending_events(before);
    }

    void snapshot_presented()
    {
        presented.clear();
        for (const auto& actor : actors) {
            const auto& bot = actor.view;
            if (!bot.visible || !bot.alive) continue;
            auto& entry = presented.emplace_back();
            entry.id = bot.id;
            entry.bornTick = bot.bornTick;
            entry.humanoid = bot.body->shape == BodyShape::humanoid;
            entry.count = bodies.place(*bot.body, bot_pose(bot), entry.shapes).size();
        }
        presentedTick = tick;
    }

    void make_targets()
    {
        shapes.resize(actors.size());
        targets.clear();
        const double scale = std::clamp(assistHitboxScale, 1.0, 3.0);
        const auto apply_scale = [&](std::span<HitShape> sp) {
            if (scale <= 1.001) return;
            for (auto& s : sp) {
                s.radius *= scale;
                s.halfLength *= scale;
                s.halfExtents *= scale;
            }
        };
        for (std::size_t i = 0; i < actors.size(); ++i) {
            const auto& bot = actors[i].view;
            if (!bot.visible || !bot.alive || bot.ccDismiss || is_cs_ally_bot(bot.id)) {
                continue;
            }
            if (presentedTick == tick && scale <= 1.001) {
                // Same bot (id and spawn) as on screen: test the shown pose; damage stays live.
                const auto shown = std::ranges::find_if(presented, [&](const PresentedTarget& t) {
                    return t.id == bot.id && t.bornTick == bot.bornTick;
                });
                if (shown != presented.end()) {
                    targets.push_back({bot.id, std::span<const HitShape>(shown->shapes.data(), shown->count),
                                       shown->humanoid});
                    continue;
                }
            }
            const auto boxes = bodies.place(*bot.body, bot_pose(bot), shapes[i]);
            apply_scale(std::span<HitShape>(shapes[i].data(), boxes.size()));
            targets.push_back({bot.id, std::span<const HitShape>(shapes[i].data(), boxes.size()),
                               bot.body->shape == BodyShape::humanoid});
        }
    }

    // port: app/site/next/js/OkAdunfX.js (beautified 421-467, 9565-9627) @f74986c
    void killed(Bot& bot)
    {
        bot.view.alive = false;
        bot.tagType = -1;
        bot.killedTick = tick;
        ++result.kills;
        tickKills.push_back(bot.view.id);
        recorder.out.kills.push_back({tick, bot.view.id, std::string(bot.view.templateId),
            std::ranges::any_of(hits, [&](const DrillHit& h) { return h.id == bot.view.id && h.zone == HitZone::head; }),
            bot.view.position.x + bot.view.offset.x, bot.view.position.z + bot.view.offset.z});
        std::optional<std::int64_t> reactionTicks;
        killScore += killPoints[std::min<std::size_t>(misses, killPoints.size() - 1)];
        const auto killMisses = static_cast<std::uint64_t>(misses);
        misses = 0;
        if (drill.doc.empty_arena()) {
            auto reaction = tick - static_cast<std::int64_t>(bot.view.bornTick);
            if (lastKill >= 0) {
                reaction = std::min(reaction, tick - lastKill);
            }
            reactionTicks = reaction;
            reactionScore += reactionBonus * std::clamp(
                (slowReaction - reaction * tick_seconds) / (slowReaction - quickReaction),
                0.0, 1.0);
        }
        result.killLog.push_back({bot.view.id, killMisses, reactionTicks});
        lastKill = tick;
        if (ability.enabled && ability.agent == AgentId::reyna) {
            reyna_on_kill(ability, abilityRules, bot.view.id,
                          bot.view.position + bot.view.offset, tick, abilityEvents);
        }
    }

    // port: app/site/next/js/BiMsX6Xn.js T5 and CnrSARj_.js __aimKRFlush @91eb5be
    void apply_kill_refill()
    {
        const auto& scene = drill.doc.rules;
        const bool healOnKill = scene.healOnKill.value_or(false);
        const double ha = scene.extras.value("healAmount", 0.0);
        const bool part = ha > 0.0 && ha < tuning.health;
        const bool hp = healOnKill;
        const bool sh = scene.shieldOnKill.has_value()
            ? *scene.shieldOnKill
            : (hp && !part);
        if (hp) {
            health = part ? std::min(tuning.health, std::max(0.0, health) + ha)
                          : tuning.health;
        }
        if (sh && armorMax > 0) {
            const double sa = scene.shieldAmount.value_or(0.0);
            if (sa > 0.0 && sa < armorMax) {
                armor = std::min(armorMax, std::max(0.0, armor) + sa);
            } else {
                armor = armorMax;
                if (armorReserve > 0) {
                    armorPool = armorReserve;
                }
            }
        }
    }

    void flush_kill_refills(int count)
    {
        if (count <= 0) {
            return;
        }
        const auto& scene = drill.doc.rules;
        if (!scene.healOnKill.value_or(false) && !scene.shieldOnKill.value_or(false)) {
            return;
        }
        if (scene.playerDeath == "endRound" && health <= 0) {
            return;
        }
        for (int i = 0; i < count; ++i) {
            apply_kill_refill();
        }
    }

    // port: app/site/next/js/CnrSARj_.js:12-14 @91eb5be
    void step_waves(const Frame& frame)
    {
        if (!waves || waves->over) return;
        auto& w = *waves;
        const auto size = static_cast<int>(w.plans.size());
        const auto order = w.config.value("order", std::string{});
        if (!w.live) {
            if (frame.elapsed < w.nextAt) return;
            int pick = 0;
            if (size > 1 && order == "sequence") {
                pick = (w.index + 1) % size;
            } else if (size > 1 && order == "weighted") {
                double total = 0;
                for (const auto& plan : w.plans) total += std::max(0.0, plan.value("weight", 0.0));
                if (total <= 0) pick = static_cast<int>(w.rng.index(size));
                else {
                    double value = w.rng.next() * total;
                    pick = size - 1;
                    for (int i = 0; i < size; ++i) {
                        value -= std::max(0.0, w.plans[i].value("weight", 0.0));
                        if (value < 0) { pick = i; break; }
                    }
                }
            } else if (size > 1) {
                if (w.bag.empty()) {
                    for (int i = 0; i < size; ++i) w.bag.push_back(i);
                    for (int i = size - 1; i > 0; --i)
                        std::swap(w.bag[i], w.bag[w.rng.index(i + 1)]);
                    if (w.bag.front() == w.index)
                        std::swap(w.bag.front(), w.bag[1 + w.rng.index(size - 1)]);
                }
                pick = w.bag.front();
                w.bag.erase(w.bag.begin());
            }
            w.index = pick;
            ++w.started;
            w.live = true;
            w.startAt = frame.elapsed;
            w.entries.clear();
            const auto& plan = w.plans[pick];
            for (const auto& row : plan["bots"]) {
                if (!row.is_object() || !row.contains("d") || !row["d"].is_string()) continue;
                const auto id = row["d"].get<std::string>();
                w.entries.push_back({id, std::max(0.0, row.value("at", 0.0)),
                    std::max(1, row.value("n", 1))});
                const auto d = std::ranges::find(dispatchers, id, &Dispatcher::id);
                if (d != dispatchers.end() && !d->gate.afterKill.empty()) {
                    d->gate.killSeen = frame.tick;
                    d->gate.initialized = true;
                    d->gate.killWait = row.value("free", false) || row.value("first", false)
                        ? std::optional(frame.elapsed) : std::nullopt;
                }
            }
            if (w.started > 1 && plan.value("refill", true)) {
                if (w.config.value("hp", false)) {
                    const double amount = w.config.value("hpAmount", 0.0);
                    if (amount > 0 && amount < 100) health = std::min(tuning.health, std::max(0.0, health) + amount);
                    // port: app/site/next/js/BiMsX6Xn.js T5 @91eb5be, non-kill heal
                    else { health = tuning.health; armor = armorMax; }
                }
                if (w.config.value("ammo", false) && drill.doc.rules.limitedAmmo.value_or(false)) {
                    gun.magazine = weapon->magazineSize;
                    gun.reloadEndTick = 0;
                    gun.reloadRoundEndTick = 0;
                    gun.reloadDurationSeconds = 0;
                    gun.reloadEmpty = false;
                    gun.reloadPerRound = false;
                }
            }
        }
        for (auto& entry : w.entries) {
            if (entry.pending && frame.elapsed >= w.startAt + entry.at) {
                entry.pending = false;
                entry.armed = true;
            }
        }
        const auto belongs = [&](const Bot& bot) {
            return std::ranges::any_of(w.entries, [&](const auto& e) { return e.id == bot.view.spawnerId; });
        };
        const double limit = w.config.value("limit", 0.0);
        const bool timeout = limit > 0 && frame.elapsed >= w.startAt + limit;
        if (timeout) {
            for (auto& bot : actors) if (bot.view.alive && belongs(bot)) {
                bot.view.alive = bot.view.visible = false;
                bot.expiredTick = frame.tick;
                bot.leaveAt = -1;
            }
        }
        const bool pending = std::ranges::any_of(w.entries, [](const auto& e) { return e.pending || e.armed; });
        const bool alive = std::ranges::any_of(actors, [&](const auto& bot) { return bot.view.alive && belongs(bot); });
        if (!timeout && (pending || alive)) return;
        w.live = false;
        const int count = std::max(0, w.config.value("count", 0));
        if (count && w.started >= count) { w.over = true; return; }
        double lo = 0, hi = 0;
        const auto& next = w.plans[(w.index + 1) % size];
        if (order == "sequence" && next.contains("gap") && next["gap"].is_number()) {
            lo = hi = next["gap"].get<double>();
        } else if (w.config.contains("gap") && w.config["gap"].is_array() && w.config["gap"].size() >= 2) {
            lo = w.config["gap"][0].get<double>(); hi = w.config["gap"][1].get<double>();
        } else if (w.config.contains("gap") && w.config["gap"].is_number()) {
            lo = hi = w.config["gap"].get<double>();
        }
        lo = std::max(0.0, lo); hi = std::max(lo, hi);
        w.nextAt = frame.elapsed + (hi > lo ? w.rng.range({lo, hi}) : lo);
    }

    void step_auto_trades(const Frame& frame)
    {
        if (autoTrades.entries.empty()) return;
        struct PressCfg {
            std::array<double, 3> n;
            int cap;
            std::array<double, 2> win;
            double dbl, idle, behind;
        };
        static constexpr PressCfg kEasy{{0.65, 0.3, 0.05}, 2, {0.45, 1.1}, 0.08, 1.2, 2.0};
        static constexpr PressCfg kNormal{{0.4, 0.4, 0.2}, 3, {0.3, 0.85}, 0.15, 0.9, 1.5};
        static constexpr PressCfg kHard{{0.25, 0.45, 0.3}, 4, {0.18, 0.6}, 0.25, 0.6, 0.8};
        const auto p = drill.doc.rules.extras.value("p", std::string("normal"));
        const PressCfg& cfg = p == "easy" ? kEasy : (p == "hard" ? kHard : kNormal);
        constexpr double kLate = 0.12;
        constexpr double kDeg = 180.0 / std::numbers::pi;
        const double now = frame.elapsed;
        const Vec3 eye = frame.eye;
        const Vec3 feet = player.position;

        std::unordered_set<std::string_view> aliveBy;
        std::unordered_set<std::string_view> autoIds;
        for (const auto& e : autoTrades.entries) autoIds.insert(dispatchers[e.index].id);
        int others = 0;
        for (const auto& a : actors) {
            if (!a.view.alive) continue;
            aliveBy.insert(a.view.spawnerId);
            if (!autoIds.contains(a.view.spawnerId)) ++others;
        }
        const auto out = [&]() {
            int count = others;
            for (const auto& e : autoTrades.entries) {
                const auto& d = dispatchers[e.index];
                if (aliveBy.contains(d.id) || d.gate.killWait.has_value()) ++count;
            }
            return count;
        };

        std::optional<Vec3> killAt;
        std::int64_t killTick = -1;
        std::int64_t maxTick = autoTrades.seen;
        for (const auto& a : actors) {
            if (a.killedTick < 0 || a.killedTick <= autoTrades.seen) continue;
            if (a.killedTick > maxTick) maxTick = a.killedTick;
            if (!killAt || a.killedTick >= killTick) {
                killTick = a.killedTick;
                killAt = a.view.position + a.view.offset;
            }
            if (a.killedTick >= static_cast<std::int64_t>(a.view.bornTick)) {
                autoTrades.ttk.push_back(
                    static_cast<double>(a.killedTick - static_cast<std::int64_t>(a.view.bornTick))
                    * tick_seconds);
                if (autoTrades.ttk.size() > 6) autoTrades.ttk.erase(autoTrades.ttk.begin());
            }
        }
        autoTrades.seen = maxTick;

        std::erase_if(autoTrades.q, [&](AutoTradesState::Queued& e) {
            auto& d = dispatchers[e.index];
            if (!d.gate.killWait || aliveBy.contains(d.id)) return true;
            const double moved = std::hypot(feet.x - e.kpX, feet.z - e.kpZ);
            if (!e.back && moved > 1.2) {
                e.back = true;
                *d.gate.killWait += 0.25 + autoTrades.next_rand() * 0.35;
            } else if (!e.punish && !e.back && moved < 0.35 && now - e.t0 > 0.2
                       && *d.gate.killWait - now > 0.2) {
                e.punish = true;
                *d.gate.killWait -= 0.12;
            }
            return false;
        });

        const auto pick_count = [&]() {
            double r = autoTrades.next_rand();
            for (int i = 0; i < 3; ++i) {
                if ((r -= cfg.n[i]) <= 0.0) return i + 1;
            }
            return 1;
        };

        const auto send = [&](int count, std::optional<Vec3> kAt) {
            if (count <= 0) return;
            const double fwdX = -std::sin(player.view.yaw);
            const double fwdZ = -std::cos(player.view.yaw);
            std::vector<std::size_t> freeEntries;
            for (std::size_t i = 0; i < autoTrades.entries.size(); ++i) {
                const auto& d = dispatchers[autoTrades.entries[i].index];
                if (!aliveBy.contains(d.id) && !d.gate.killWait.has_value()) {
                    freeEntries.push_back(i);
                }
            }
            std::vector<std::size_t> chosen;
            const auto score = [&](std::size_t ei) {
                const auto& entry = autoTrades.entries[ei];
                const auto& d = dispatchers[entry.index];
                double s = 0.0;
                if (!entry.pts.empty()) {
                    const bool anySees = std::ranges::any_of(entry.pts, [&](Vec3 pt) {
                        return projectiles.sight_clear(pt, eye);
                    });
                    s += anySees ? 3.0 : -1.0;
                    const Vec3 pt = entry.pts[0];
                    const double dx = pt.x - eye.x;
                    const double dz = pt.z - eye.z;
                    double len = std::hypot(dx, dz);
                    if (len == 0.0) len = 1.0;
                    const double ang = std::acos(std::clamp((dx * fwdX + dz * fwdZ) / len, -1.0, 1.0)) * kDeg;
                    if (ang < 15.0) s -= 2.0;
                    else if (ang <= 95.0) s += 1.5;
                    else if (ang > 130.0) s -= cfg.behind;
                    if (kAt) {
                        s += 2.0 * std::max(0.0, 1.0 - std::hypot(pt.x - kAt->x, pt.z - kAt->z) / 25.0);
                    }
                    const double a1 = std::atan2(dx, dz);
                    for (const auto ci : chosen) {
                        const auto& cpts = autoTrades.entries[ci].pts;
                        if (cpts.empty()) continue;
                        const double a2 = std::atan2(cpts[0].x - eye.x, cpts[0].z - eye.z);
                        if (std::abs(std::atan2(std::sin(a1 - a2), std::cos(a1 - a2))) * kDeg < 20.0) {
                            s -= 2.5;
                        }
                    }
                }
                const auto it = std::ranges::find(autoTrades.recent, d.id);
                if (it != autoTrades.recent.end()) {
                    const auto idx = std::distance(autoTrades.recent.begin(), it);
                    if (idx == 0) s -= 3.0;
                    else if (idx == 1) s -= 2.0;
                    else if (idx <= 3) s -= 1.0;
                }
                return s;
            };
            for (int i = 0; i < count && !freeEntries.empty(); ++i) {
                std::vector<double> scores;
                scores.reserve(freeEntries.size());
                double top = -1e9;
                for (const auto ei : freeEntries) {
                    const double sc = score(ei);
                    scores.push_back(sc);
                    top = std::max(top, sc);
                }
                std::vector<double> weights;
                weights.reserve(scores.size());
                double sum = 0.0;
                for (const double sc : scores) {
                    const double wt = std::exp((sc - top) * 0.9);
                    weights.push_back(wt);
                    sum += wt;
                }
                double pick = autoTrades.next_rand() * sum;
                std::size_t k = 0;
                while (k + 1 < weights.size() && (pick -= weights[k]) > 0.0) ++k;
                chosen.push_back(freeEntries[k]);
                freeEntries.erase(freeEntries.begin() + static_cast<std::ptrdiff_t>(k));
            }
            double ttk = 0.7;
            if (autoTrades.ttk.size() >= 3) {
                double sum = 0.0;
                for (const double v : autoTrades.ttk) sum += v;
                ttk = sum / static_cast<double>(autoTrades.ttk.size());
            }
            const double speed = ttk < 0.45 ? 0.85 : (ttk > 1.1 ? 1.15 : 1.0);
            double at = now;
            for (std::size_t i = 0; i < chosen.size(); ++i) {
                const auto& entry = autoTrades.entries[chosen[i]];
                if (i == 0) {
                    double d = (cfg.win[0] + (cfg.win[1] - cfg.win[0])
                        * (autoTrades.next_rand() + autoTrades.next_rand()) * 0.5) * speed;
                    if (kAt && !entry.pts.empty()) {
                        const double dist = std::hypot(entry.pts[0].x - kAt->x, entry.pts[0].z - kAt->z);
                        d *= dist < 8.0 ? 0.85 : (dist > 25.0 ? 1.15 : 1.0);
                    }
                    at = now + (kAt ? d : autoTrades.next_rand() * 0.3);
                } else {
                    at += autoTrades.next_rand() < cfg.dbl
                        ? autoTrades.next_rand() * 0.08
                        : 0.15 + autoTrades.next_rand() * 0.45;
                }
                double when = at;
                if (i + 1 == chosen.size() && autoTrades.next_rand() < kLate) {
                    when = now + 1.8 + autoTrades.next_rand() * 1.2;
                }
                auto& d = dispatchers[entry.index];
                d.gate.killWait = when;
                autoTrades.q.push_back({entry.index, feet.x, feet.z, now, false, false});
                autoTrades.recent.insert(autoTrades.recent.begin(), d.id);
                if (autoTrades.recent.size() > 6) autoTrades.recent.resize(6);
            }
        };

        if (killAt) {
            autoTrades.idleAt = -1;
            send(std::min(pick_count(), cfg.cap - out()), killAt);
        } else if (out() == 0) {
            if (autoTrades.idleAt < 0) {
                autoTrades.idleAt = now + (tick <= 1 ? 0.6 + autoTrades.next_rand() * 0.6
                                                     : cfg.idle + autoTrades.next_rand() * 0.6);
            } else if (now >= autoTrades.idleAt) {
                autoTrades.idleAt = -1;
                send(std::max(1, std::min(pick_count(), cfg.cap)), std::nullopt);
            }
        } else {
            autoTrades.idleAt = -1;
        }
    }

    // reyna-eye-shot-v1: the nearest open Reyna eye on this pellet's line takes the bullet.
    // Returns the distance it stopped at (infinity when no eye was hit).
    double reyna_eye_shot(const PelletResult& pellet)
    {
        constexpr double radius = .6, health = 60, middle = .3;
        const double now = double(tick) * tick_seconds;
        Bot::FlashThrow* best = nullptr;
        double bestT = std::numeric_limits<double>::infinity();
        for (auto& bot : actors) {
            auto& c = bot.flashThrow;
            if (!c.active || c.agent != "reyna" || c.resolved || c.brokenAt >= 0) continue;
            if (now < c.detonateAt || now >= c.endAt) continue;
            const HitShape shape{HitShapeKind::sphere, HitZone::body, c.boom, {1, 0, 0, 0}, radius};
            const auto t = ray_hit_shape(pellet.origin, pellet.direction, shape);
            if (!t || *t >= pellet.range || *t >= bestT) continue;
            if (pellet.first && pellet.first->distance < *t) continue;
            best = &c;
            bestT = *t;
        }
        if (!best) return std::numeric_limits<double>::infinity();
        if (best->eyeHp < 0) best->eyeHp = health;
        const Vec3 toCenter = best->boom - pellet.origin;
        const double along = glm::dot(toCenter, pellet.direction);
        const double miss = glm::length(toCenter - pellet.direction * along);
        best->eyeHp = miss <= middle ? 0 : best->eyeHp - weapon_damage(*weapon, HitZone::body, bestT);
        if (!(best->eyeHp > 0)) best->brokenAt = now;
        return bestT;
    }

    // melee-hits-v1: port of app/site/next/js/CnrSARj_.js queueMelee + __aimMeleeTick
    // (melee-attacks-v1, melee-wall-v1). A light/heavy swing queues a hit 0.18 s later; at that
    // tick, with the knife still out, the nearest humanoid bot whose body (0.1..1.85 m x scale)
    // lies within reach of the view line takes 50/75 damage (100/150 from behind), else a wall
    // within reach gets a knife mark.
    void melee_step(Vec3 eye)
    {
        const bool knife = weapon && weapon->id == "melee" && !abilityWeaponActive;
        const auto& swing = gun.melee;
        if (knife && swing.tick >= 0 && swing.tick != meleeQueuedTick && swing.tick == gun.tick
            && !swing.inspect && !swing.transform) {
            meleeQueuedTick = swing.tick;
            meleeQueue.push_back({swing.tick + std::llround(.18 / tick_seconds), swing.heavy});
            if (meleeQueue.size() > 4) meleeQueue.erase(meleeQueue.begin());
        }
        const bool invincible = drill.doc.rules.extras.value("targetsInvincible", false);
        while (!meleeQueue.empty() && meleeQueue.front().at <= tick) {
            const auto queued = meleeQueue.front();
            meleeQueue.erase(meleeQueue.begin());
            if (!knife) continue;
            const double reach = queued.heavy ? 1.25 : 1.35, radius = queued.heavy ? .3 : .4;
            const double front = queued.heavy ? 75 : 50, back = queued.heavy ? 150 : 100;
            const Vec3 e = eye;
            const Vec3 d = direction(player.view);
            Bot* best = nullptr;
            double bestK = 0, bestX = 0, bestZ = 0, bestY = 0;
            for (auto& bot : actors) {
                const auto& v = bot.view;
                if (!v.alive || !v.visible || v.ccDismiss || is_cs_ally_bot(v.id)
                    || !v.body || v.body->shape != BodyShape::humanoid) {
                    continue;
                }
                const double s = std::isfinite(v.scale) ? v.scale : 1.0;
                const double bx = v.position.x + v.offset.x, bz = v.position.z + v.offset.z;
                const double b0 = v.position.y + v.offset.y + .1 * s;
                const double b1 = v.position.y + v.offset.y + 1.85 * s;
                const double h2 = d.x * d.x + d.z * d.z;
                double k = h2 > 1e-9 ? ((bx - e.x) * d.x + (bz - e.z) * d.z) / h2 : 0.0;
                k = std::clamp(k, 0.0, reach);
                const Vec3 p = e + d * k;
                const double cy = std::min(b1, std::max(b0, p.y));
                const double gap = std::sqrt((p.x - bx) * (p.x - bx) + (p.y - cy) * (p.y - cy)
                                             + (p.z - bz) * (p.z - bz));
                if (gap > radius + .2 * s) continue;
                const Vec3 w{bx - e.x, cy - e.y, bz - e.z};
                const double j = glm::length(w);
                if (j > 1e-6) {
                    const auto blocked = projectiles.first_sight_hit(e, w / j, j - .05);
                    if (blocked && blocked->distance < j - .25) continue;
                }
                if (!best || k < bestK) {
                    best = &bot;
                    bestK = k;
                    bestX = bx;
                    bestZ = bz;
                    bestY = cy;
                }
            }
            DrillMeleeHit hit;
            hit.heavy = queued.heavy;
            hit.direction = d;
            if (!best) {
                if (const auto wall = projectiles.first_sight_hit(e, d, reach);
                    wall && wall->distance < reach) {
                    hit.wall = true;
                    hit.point = e + d * wall->distance;
                    hit.normal = glm::dot(wall->normal, d) > 0 ? -wall->normal : wall->normal;
                }
                meleeHits.push_back(hit);
                continue;
            }
            auto& v = best->view;
            const double f = std::isfinite(v.yaw) ? v.yaw : 0.0;
            hit.backstab = std::sin(f) * (player.position.x - bestX)
                + std::cos(f) * (player.position.z - bestZ) < 0;
            hit.damage = hit.backstab ? back : front;
            hit.actor = v.id;
            {
                const double s = std::isfinite(v.scale) ? v.scale : 1.0;
                const double hx = e.x - bestX, hz = e.z - bestZ;
                double hl = std::sqrt(hx * hx + hz * hz);
                if (hl == 0) hl = 1;
                hit.point = {bestX + hx / hl * .2 * s, bestY, bestZ + hz / hl * .2 * s};
            }
            meleeHits.push_back(hit);
            hits.push_back({v.id, HitZone::body, hit.damage});
            if (invincible) continue;
            v.health -= hit.damage;
            if (v.health <= 0) {
                killed(*best);
            } else if (best->actor->hitSlow.value_or(false) && tuning.tag[0][1] <= tag_scale(*best, tuning)) {
                best->tagType = 0;
                best->tagTime = 0;
            }
        }
    }

    // port: app/site/next/js/CnrSARj_.js (beautified 2653-2678) @f74986c
    void player_shot(const WeaponShot& shot, bool append = false)
    {
        ++result.shots;
        result.shootingErrors.push_back(DrillResult::ErrorSample::from_shot(
            static_cast<std::uint64_t>(tick), shot));
        auto shotResolved = resolve_weapon_shot(projectiles, weapons, *weapon, shot, targets,
                                                assistPierceAllWalls);
        if (assistBacktrack && assistBacktrackMs > 1.0 && !shotResolved.pellets.empty()) {
            const bool anyHit = std::ranges::any_of(shotResolved.pellets, [](const PelletResult& p) {
                return p.first && p.first->actor.has_value();
            });
            if (!anyHit) {
                const std::int64_t maxAgeTicks = std::max<std::int64_t>(
                    1, static_cast<std::int64_t>(std::llround((assistBacktrackMs / 1000.0) * tick_rate)));
                const auto& primaryShot = shot.pellets[0];
                std::vector<DrillBodies::Shapes> btShapes;
                std::vector<ShotTarget> btTargets;
                double bestDot = -1.0;
                std::int64_t bestHistTick = -1;
                const auto check_hist = [&](std::int64_t histTick) {
                    btShapes.clear();
                    btTargets.clear();
                    btShapes.resize(actors.size());
                    for (std::size_t i = 0; i < actors.size(); ++i) {
                        const auto& bot = actors[i].view;
                        if (!bot.alive || !bot.visible || bot.ccDismiss || !bot.body) continue;
                        const auto it = botHistory.find(bot.id);
                        if (it == botHistory.end()) continue;
                        for (const auto& entry : it->second) {
                            if (entry.tick == histTick && entry.bornTick == bot.bornTick) {
                                const auto placed = bodies.place(*bot.body, entry.pose, btShapes[i]);
                                btTargets.push_back({bot.id, std::span<const HitShape>(btShapes[i].data(), placed.size()),
                                                     bot.body->shape == BodyShape::humanoid});
                                break;
                            }
                        }
                    }
                };
                for (const auto& [botId, hist] : botHistory) {
                    (void)botId;
                    for (const auto& entry : hist) {
                        if (tick - entry.tick <= 0 || tick - entry.tick > maxAgeTicks) continue;
                        const Vec3 d = entry.head - shot.origin;
                        const double dl = glm::length(d);
                        if (dl < 1e-4) continue;
                        const double dot = glm::dot(d / dl, primaryShot.direction);
                        if (dot > bestDot) {
                            bestDot = dot;
                            bestHistTick = entry.tick;
                        }
                    }
                }
                if (bestHistTick >= 0 && bestDot > 0.992) {
                    check_hist(bestHistTick);
                    if (!btTargets.empty()) {
                        auto btResolved = resolve_weapon_shot(projectiles, weapons, *weapon, shot,
                                                              btTargets, assistPierceAllWalls);
                        const bool btHit = std::ranges::any_of(btResolved.pellets, [](const PelletResult& p) {
                            return p.first && p.first->actor.has_value();
                        });
                        if (btHit) {
                            shotResolved = std::move(btResolved);
                        }
                    }
                }
            }
        }
        const std::size_t startIdx = append ? resolved.pellets.size() : 0;
        if (append) {
            resolved.pellets.insert(resolved.pellets.end(),
                                    shotResolved.pellets.begin(), shotResolved.pellets.end());
        } else {
            resolved = std::move(shotResolved);
        }
        const bool invincible = drill.doc.rules.extras.value("targetsInvincible", false);
        for (std::size_t pi = startIdx; pi < resolved.pellets.size(); ++pi) {
            const auto& pellet = resolved.pellets[pi];
            // reyna-eye-shot-v1: port of CnrSARj_.js nE / HE. A Reyna eye between detonateAt and
            // endAt is a 0.6 m sphere with 60 HP that takes body damage (2 Vandal bullets).
            // Added on request: a bullet through the middle (within 0.3 m of the centre)
            // breaks it at once.
            const double eyeAt = reyna_eye_shot(pellet);
            const auto damage = [&](const ShotImpact& hit) {
                if (!hit.actor || !hit.zone || hit.distance > eyeAt) {
                    return;
                }
                // Ported from open-aim/app/site/next/js/index.uPZ7wDgX.js @ 91eb5be (rules.headshotOnly).
                if (drill.doc.rules.extras.value("headshotOnly", false) && *hit.zone != HitZone::head) {
                    return;
                }
                const auto bot = std::ranges::find_if(actors, [&](const Bot& item) {
                    return item.view.id == *hit.actor;
                });
                double dealt = hit.damage * std::clamp(assistDamageMult, 1.0, 20.0);
                if (bot != actors.end() && bot->actor->dotBody.value_or(false)) {
                    if (shot.buckyAlternate && &pellet == &resolved.pellets.front()
                        && pellet.first && &hit == &*pellet.first && weapon->model) {
                        dealt = weapon->model->altDamage[static_cast<std::size_t>(HitZone::body)]
                            * hit.wallMultiplier * std::clamp(assistDamageMult, 1.0, 20.0);
                    } else {
                        dealt = weapon_damage(*weapon, HitZone::body, hit.distance)
                            * hit.wallMultiplier * std::clamp(assistDamageMult, 1.0, 20.0);
                    }
                }
                if (bot == actors.end() || !bot->view.alive || invincible) {
                    if (bot != actors.end() && bot->view.isoShield) {
                        bot->view.isoShield = false;
                        if (const auto cc = copycats.find(bot->view.id); cc != copycats.end()) {
                            cc->second.isoShield = false;
                        }
                        hits.push_back({*hit.actor, *hit.zone, 0.0});
                        return;
                    }
                    hits.push_back({*hit.actor, *hit.zone, dealt});
                    return;
                }
                if (bot->view.isoShield && dealt > 0.0) {
                    bot->view.isoShield = false;
                    if (const auto cc = copycats.find(bot->view.id); cc != copycats.end()) {
                        cc->second.isoShield = false;
                    }
                    hits.push_back({*hit.actor, *hit.zone, 0.0});
                    return;
                }
                hits.push_back({*hit.actor, *hit.zone, dealt});
                if (networkMode && is_net_peer_id(*hit.actor)) {
                    const std::size_t slotIdx = static_cast<std::size_t>(*hit.actor - kNetPeerBotId);
                    if (slotIdx < kMaxNetPeers && netPeers[slotIdx].spawnProtected) {
                        hits.back().damage = 0.0;
                        return;
                    }
                    std::string targetUid;
                    if (slotIdx < kMaxNetPeers) {
                        targetUid = netPeers[slotIdx].userId;
                    }
                    netHitsOut.push_back({++netShotSeq, *hit.actor, std::move(targetUid),
                                          *hit.zone, dealt, pellet.origin, pellet.direction, hit.point});
                }
                bot->view.health -= dealt;
                if (bot->view.health <= 0) {
                    killed(*bot);
                    refill_weapon_on_kill(gun, *weapon, shot);
                } else if (bot->actor->hitSlow.value_or(false)) {
                    const int type = hit.wallMultiplier < 1 ? 2
                        : shot.pelletCount > 1 && hit.distance > tuning.tagFarMeters ? 1 : 0;
                    if (tuning.tag[type][1] <= tag_scale(*bot, tuning)) {
                        bot->tagType = type;
                        bot->tagTime = 0;
                    }
                }
            };
            if (pellet.first) {
                damage(*pellet.first);
            }
            for (const auto& impact : pellet.additional) {
                damage(impact);
            }
        }
        if (!hits.empty()) {
            ++result.hits;
            const ShotImpact* primary = resolved.primary < resolved.pellets.size()
                && resolved.pellets[resolved.primary].first
                ? &*resolved.pellets[resolved.primary].first : nullptr;
            const auto first = primary && primary->actor ? std::ranges::find_if(
                actors, [&](const Bot& item) { return item.view.id == *primary->actor; })
                : actors.end();
            if (first != actors.end() && first->view.body->shape == BodyShape::humanoid) {
                ++result.humanoidHits;
                result.headshots += primary->zone == HitZone::head;
            }
        } else if (!targets.empty()) {
            ++misses;
        }
    }

    // port: app/site/next/js/BiMsX6Xn.js (beautified 6821-6873) @f74986c
    // port: app/site/next/js/CnrSARj_.js (beautified 2713-2795) @f74986c
    // openVaim 1.5.0 post-kill-grace-v1: CnrSARj_.js __aimPKOn. A kill opens a window
    // (rules.postKillGrace seconds, default 1, false turns it off) where a shot that
    // would kill the player misses instead.
    [[nodiscard]] bool post_kill_grace() const
    {
        const auto& value = drill.doc.rules.extras.value("postKillGrace", nlohmann::json(1.0));
        if (!value.is_number() && !value.is_boolean()) return post_kill_window(1.0);
        if (value.is_boolean()) return value.get<bool>() && post_kill_window(1.0);
        return post_kill_window(value.get<double>());
    }

    [[nodiscard]] bool post_kill_window(double seconds) const
    {
        const auto window = static_cast<std::int64_t>(std::llround(seconds * 128));
        return window > 0 && lastKill >= 0 && tick >= lastKill && tick - lastKill <= window;
    }

    // Armor first, then health; returns the damage dealt.
    double take_damage(double raw)
    {
        if (ability.enabled && ability.agent == AgentId::reyna
            && (reyna_protected(ability, tick) || (botMatchCfg.enabled && !networkMode && ability.reRecoveryUntil > tick))) {
            return 0.0;
        }
        if (ability.enabled && ability.agent == AgentId::iso && iso_absorb(ability, tick, raw)) {
            abilityEvents.push_back({AbilityEventType::end, AbilitySlot::e, 0, "isoShieldBreak"});
            return 0.0;
        }
        const double absorbed = std::min(armor, raw * armorAbsorb);
        const double lost = std::min(health, raw - absorbed);
        armor -= absorbed;
        health -= lost;
        if (absorbed + lost > 0) {
            lastHurt = tick;
            if (ability.enabled && ability.agent == AgentId::reyna) {
                reyna_damage(ability, abilityRules, absorbed + lost, health, tick);
            }
        }
        return absorbed + lost;
    }

    void record_enemy_shot(DrillEnemyShot shot)
    {
        shot.healthAfter = health;
        ++result.enemyShotsFaced;
        if (shot.hit) {
            ++result.enemyShotsHit;
            result.damageTaken += shot.damage;
            if (is_cs_bot(shot.id)) {
                csLastDamagerIdx = static_cast<int>(shot.id - kCsBotIdBase);
            }
        }
        enemyShots.push_back(std::move(shot));
        if (health <= 0 && drill.doc.rules.playerDeath == "endRound") {
            result.playerDied = result.complete = true;
        }
    }

    // Rush mimic bots (replay copy 1) skip move-dodge and lethal grace upstream.
    static bool mimic(const Bot& bot)
    {
        return std::ranges::any_of(bot.actor->behaviors, [](const auto& behavior) {
            const auto* replay = behavior.template as<ReplayBehavior>();
            return replay && replay->extras.value("copy", 0) == 1;
        });
    }

    static DrillEnemyShot traded_miss(DrillEnemyShot shot, int traded)
    {
        shot.hit = false;
        shot.damage = 0;
        shot.traded = traded;
        return shot;
    }

    // openVaim 1.5.0 lethal-grace-v1: CnrSARj_.js hB queue. A held lethal shot lands
    // 0.15 s later unless its bot died or respawned, or post-kill grace started.
    void apply_held_shots()
    {
        const auto hold = static_cast<std::int64_t>(std::llround(0.15 * 128));
        std::vector<HeldShot> waiting;
        for (auto& held : heldShots) {
            if (held.tick > tick) continue;
            if (tick - held.tick < hold) {
                waiting.push_back(std::move(held));
                continue;
            }
            const auto bot = std::ranges::find_if(actors, [&](const Bot& b) {
                return b.view.id == held.botId;
            });
            if (bot == actors.end() || !bot->view.alive || bot->view.bornTick != held.bornTick) {
                record_enemy_shot(traded_miss(std::move(held.shot), 1));
            } else if (post_kill_grace()) {
                record_enemy_shot(traded_miss(std::move(held.shot), 2));
            } else {
                held.shot.damage = take_damage(held.shot.damage);
                record_enemy_shot(std::move(held.shot));
            }
        }
        heldShots = std::move(waiting);
    }

    void apply_enemy_shots(Vec3 eye)
    {
        if (ability.enabled && ability.agent == AgentId::reyna && reyna_protected(ability, tick)) {
            heldShots.clear();
        }
        apply_held_shots();
        const auto lethalGrace = drill.doc.rules.extras.value("lethalGrace", nlohmann::json(true));
        const bool lethalGraceOn = !(lethalGrace.is_boolean() && !lethalGrace.get<bool>());
        for (auto& bot : actors) {
            if (!bot.pendingShot) {
                continue;
            }
            auto shot = *bot.pendingShot;
            bot.pendingShot.reset();
            if (!bot.view.alive) {
                continue;
            }
            ++bot.view.shotSerial;
            const auto& botWeapon = weapons.weapon(bot.actor->body.weapon.value_or("vandal"));
            
            // port: app/site/next/js/CnrSARj_.js (beautified 3163-3180, 12030-12311, openVaim 1.5.0)
            // Move-dodge check before wall collision (skipped for rush mimic bots).
            if (shot.hit && moveDodgeRules.enabled && !mimic(bot)) {
                double aimErrorDeg = 2.8;
                for (const auto& behavior : bot.actor->behaviors) {
                    if (const auto* shooter = behavior.as<ShooterBehavior>()) {
                        aimErrorDeg = shooter->aimErrorDeg;
                        break;
                    }
                }
                // The shooter sets damage = hits x zone damage; recover hits to rebuild it.
                const double each = weapon_damage(botWeapon, shot.zone, shot.distance);
                const int hits = each > 0
                    ? std::max(1, static_cast<int>(std::llround(shot.damage / each))) : 1;
                const auto dodged = aim_move_dodge(moveDodgeState, moveDodgeRules, player.position,
                    tick, bot.view.id, {true, shot.zone, hits}, aimErrorDeg,
                    bot.view.position + bot.view.offset);
                shot.hit = dodged.hit;
                shot.zone = dodged.zone;
                shot.damage = dodged.hit
                    ? dodged.hits * weapon_damage(botWeapon, dodged.zone, shot.distance) : 0;
            }
            
            if (shot.hit) {
                auto target = eye;
                if (shot.zone != HitZone::head) {
                    const auto& combat = rules.at("combat");
                    const double ratio = combat.at(
                        shot.zone == HitZone::body ? "bodyAimHeight" : "legAimHeight");
                    target.y = player.position.y + (eye.y - player.position.y) * ratio;
                }
                const auto origin = bot.view.position + bot.view.offset + Vec3{0, tuning.eyeStand, 0};
                const auto delta = target - origin;
                const double distance = glm::length(delta);
                if (distance > 0) {
                    const HitShape shape{HitShapeKind::sphere, shot.zone, target};
                    const ShotTarget probe{0, std::span(&shape, 1), false};
                    auto wall = hitscan(projectiles, weapons, botWeapon, origin,
                                        delta / distance, std::span(&probe, 1));
                    if (wall.first && !wall.first->actor && wall.first->distance < distance) {
                        shot.hit = false;
                        shot.damage = 0;
                    } else if (wall.first && wall.first->actor) {
                        shot.damage *= wall.first->wallMultiplier;
                    }
                    shot.trace = std::move(wall);
                }
            }
            if (!shot.trace) {
                shot.trace = hitscan(projectiles, weapons, botWeapon, shot.origin, shot.direction, {});
            }
            if (botMatchCfg.enabled && !networkMode && is_cs_bot(bot.view.id) && shot.hit && shot.damage > 0.0) {
                // Throttle simultaneous multi-bot damage stacking & cap per-hit damage so a player
                // never gets 1-tapped in a single frame from full 100 HP + 50 Heavy Armor.
                if (tick - csLastBotDamageTick < 22) {
                    shot.hit = false;
                    shot.damage = 0.0;
                } else {
                    const double cap = (botMatchCfg.rankIndex <= 4) ? 28.0
                        : (botMatchCfg.rankIndex <= 7) ? 36.0 : 45.0;
                    shot.damage = std::min(shot.damage, cap);
                    csLastBotDamageTick = tick;
                }
            }
            const bool reynaImmuneNow = ability.enabled && ability.agent == AgentId::reyna
                && (reyna_protected(ability, tick) || (botMatchCfg.enabled && !networkMode && ability.reRecoveryUntil > tick));
            if (shot.hit && shot.damage > 0 && !reynaImmuneNow && lethalGraceOn && health > 0 && !mimic(bot)) {
                const double absorbed = std::min(armor, shot.damage * armorAbsorb);
                if (shot.damage - absorbed >= health) {
                    if (post_kill_grace()) {
                        record_enemy_shot(traded_miss(std::move(shot), 2));
                    } else {
                        heldShots.push_back({bot.view.id, bot.view.bornTick, tick, std::move(shot)});
                    }
                    continue;
                }
            }
            if (shot.hit) {
                const double raw = shot.damage;
                shot.damage = take_damage(raw);
                // player-hit-slow-v1 (port: CnrSARj_.js hB -> sE): no slow when Iso's shield or
                // Reyna's Dismiss ate the shot, nor for a killing shot held by lethal grace.
                if (shot.damage > 0) {
                    const bool wall = shot.trace && shot.trace->first
                        && shot.trace->first->wallMultiplier < 1;
                    const int type = wall ? 2
                        : botWeapon.model->pellets > 1 && shot.distance > tuning.tagFarMeters ? 1 : 0;
                    movement.hit_slow(player, type, ropeIndex >= 0 ? 4u : !player.grounded ? 2u
                        : moveCrouch ? 3u : moveWalk ? 0u : 1u);
                }
            }
            record_enemy_shot(std::move(shot));
        }
        if (armorPool > 0 && lastHurt >= 0
            && (tick - lastHurt) * tick_seconds >= tuning.regenDelay) {
            const double restored = std::min({armorMax - armor, armorPool,
                                              tuning.regenRate * tick_seconds});
            armor += restored;
            armorPool -= restored;
        }
    }

    bool step_hold_dot(Vec3 eye)
    {
        if (!holdDot) return false;
        auto& s = *holdDot;
        constexpr double kGrace = 0.15;
        constexpr double kDeg = 180.0 / std::numbers::pi;
        const bool present = std::ranges::any_of(actors, [](const Bot& a) {
            return a.view.alive && !a.relocate;
        });
        if (!s.wait) {
            if (present && !s.seenTick) s.seenTick = tick;
            if (!s.every || present || !s.seenTick) return false;
            s.wait = true;
            s.phase = HoldDotState::Phase::hold;
            s.inside = 0.0;
            s.outside = 0.0;
            s.left = 0.0;
            s.base = tick - 1 - s.off;
            s.extra = s.roll();
            s.seenTick.reset();
            s.freeTick.reset();
        }
        const double dx = s.pos.x - eye.x;
        const double dz = s.pos.z - eye.z;
        const double yawDiff = std::atan2(-dx, -dz) - player.view.yaw;
        const double pitchDiff = std::atan2(s.pos.y - eye.y, std::hypot(dx, dz)) - player.view.pitch;
        const double wrappedYaw = std::atan2(std::sin(yawDiff), std::cos(yawDiff));
        const double offDeg = std::hypot(wrappedYaw, pitchDiff) * kDeg;
        s.on = offDeg <= s.deg;
        s.inside = s.on ? s.inside + tick_seconds : 0.0;
        s.outside = s.on ? 0.0 : s.outside + tick_seconds;
        s.off = tick - s.base;
        if (s.phase == HoldDotState::Phase::lead) {
            s.left -= tick_seconds;
            if (s.left <= 1e-9) s.wait = false;
            return s.wait;
        }
        if (s.phase == HoldDotState::Phase::hold) {
            if (s.inside >= s.ready) {
                s.phase = HoldDotState::Phase::extra;
                s.left = s.extra;
            }
        } else if (s.keep && s.outside > kGrace) {
            s.phase = HoldDotState::Phase::hold;
            s.inside = 0.0;
            s.extra = s.roll();
        } else {
            s.left -= tick_seconds;
        }
        if (s.phase == HoldDotState::Phase::extra && s.left <= 1e-9) {
            s.freeTick = tick;
            if (s.lead > 0.0) {
                s.phase = HoldDotState::Phase::lead;
                s.left = s.lead;
            } else {
                s.wait = false;
            }
        }
        return s.wait;
    }

    void apply_safe_spawn(Bot& bot, Vec3 eye)
    {
        const auto it = safeSpawns.find(std::string(bot.view.spawnerId));
        if (it == safeSpawns.end() || it->second.spots.empty()) return;
        const auto& S = it->second;
        struct Cand {
            Vec3 p{};
            double dx = 0, dz = 0, d = 0, gap = 99.0;
            std::optional<bool> seen;
        };
        std::vector<Cand> rate;
        rate.reserve(S.spots.size());
        for (const auto& p : S.spots) {
            Cand c;
            c.p = p;
            c.dx = p.x - eye.x;
            c.dz = p.z - eye.z;
            c.d = std::hypot(c.dx, c.dz);
            for (const auto& o : actors) {
                if (&o == &bot || !o.view.alive) continue;
                c.gap = std::min(c.gap, std::hypot(o.view.position.x - p.x, o.view.position.z - p.z));
            }
            rate.push_back(c);
        }
        const auto seen_at = [&](Cand& q) {
            if (q.seen) return *q.seen;
            if (!S.sight) { q.seen = false; return false; }
            static constexpr std::array<std::array<double, 3>, 6> parts{{
                {0.0, 1.62, 0.0}, {0.0, 1.05, 0.0}, {0.38, 1.35, 0.0},
                {-0.38, 1.35, 0.0}, {0.0, 0.35, 0.3}, {0.0, 0.35, -0.3}
            }};
            const double dd = q.d > 0.0 ? q.d : 1.0;
            const double sx = -q.dz / dd, sz = q.dx / dd;
            bool s = false;
            for (const auto& [w, h, f] : parts) {
                const Vec3 target{q.p.x + sx * w + (q.dx / dd) * f, q.p.y + h, q.p.z + sz * w + (q.dz / dd) * f};
                if (projectiles.sight_clear(eye, target)) { s = true; break; }
            }
            q.seen = s;
            return s;
        };
        std::vector<std::size_t> order(rate.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        for (std::size_t i = 0; i < order.size(); ++i) {
            std::swap(order[i], order[i + bot.rng.index(order.size() - i)]);
        }
        std::optional<std::size_t> chosen;
        for (const auto idx : order) {
            if (rate[idx].gap >= 4.0 && rate[idx].d >= S.minDist && !seen_at(rate[idx])) { chosen = idx; break; }
        }
        if (!chosen) {
            for (const auto idx : order) {
                if (rate[idx].gap >= 2.0 && rate[idx].d >= S.minDist && !seen_at(rate[idx])) { chosen = idx; break; }
            }
        }
        if (!chosen) {
            double bestD = -1.0;
            for (std::size_t i = 0; i < rate.size(); ++i) {
                if (rate[i].gap >= 2.0 && !seen_at(rate[i]) && rate[i].d > bestD) { bestD = rate[i].d; chosen = i; }
            }
        }
        if (!chosen) {
            double bestD = -1.0;
            for (std::size_t i = 0; i < rate.size(); ++i) {
                if (rate[i].gap >= 2.0 && rate[i].d > bestD) { bestD = rate[i].d; chosen = i; }
            }
        }
        if (!chosen) {
            double bestD = -1.0;
            for (std::size_t i = 0; i < rate.size(); ++i) {
                if (rate[i].d > bestD) { bestD = rate[i].d; chosen = i; }
            }
        }
        if (chosen) {
            bot.view.position = rate[*chosen].p;
            bot.view.home = rate[*chosen].p;
        }
    }

    // raze-bot-anim-v2 (port: raze-intercept.mjs bodyState): her body like the game's slots: LowerBody
    // (run / jump blend spaces by movement against her facing), UpperBody (throw, equip, launcher),
    // FullBody jump fire; plus the launcher's own clip (s.gunAnim) and whether it is out.
    void raze_body_state(RazeInterceptState& s, DrillBot& view, bool air, double t)
    {
        constexpr double dt = tick_seconds, THROW = .735, EQUIP = 2, FIRE = 1.3;
        const auto ease = [](double x, double to, double rate, double step) {
            return x + (to - x) * std::min(1.0, rate * step);
        };
        auto& a = s.anim;
        if (!a.init) { a = {}; a.init = true; a.air = air ? 1 : 0; }
        if (air && !a.was && a.air > .02) { a.old = a.airT; a.mixed = 0; }
        else if (a.mixed < 1) { a.mixed = std::min(1.0, a.mixed + dt / .14); a.old += dt; }
        if (air && !a.was) a.airT = 0;
        a.was = air;
        a.airT += dt;
        a.air = ease(a.air, air ? 1 : 0, 12, dt);
        const double c = std::cos(view.yaw), n = std::sin(view.yaw);
        const double fwd = s.velocity.x * n + s.velocity.z * c, right = s.velocity.x * -c + s.velocity.z * n;
        const double speed = std::hypot(fwd, right);
        a.f = ease(a.f, fwd, 14, dt);
        a.r = ease(a.r, right, 14, dt);
        a.run = ease(a.run, air ? a.run : std::min(1.0, speed / 2), 12, dt);
        a.gait += dt * std::min(1.6, std::max(.3, speed / 5.85));
        struct Dir { double N, S, E, W, left; };
        const auto dir = [](double f, double r, double max) {
            Dir d{std::max(0.0, f) / max, std::max(0.0, -f) / max, std::max(0.0, r) / max, std::max(0.0, -r) / max, 0};
            const double sum = d.N + d.S + d.E + d.W;
            if (sum > 1) { d.N /= sum; d.S /= sum; d.E /= sum; d.W /= sum; }
            d.left = std::max(0.0, 1 - d.N - d.S - d.E - d.W);
            return d;
        };
        auto anim = std::make_shared<RazeAnim>();
        const double ground = 1 - a.air;
        if (ground > .002) {
            const double h = std::hypot(a.f, a.r);
            if (h > .4) {
                const auto d = dir(a.f, a.r, h);
                const double sum = d.N + d.S + d.E + d.W;
                a.N = ease(a.N, d.N / sum, 10, dt);
                a.E = ease(a.E, d.E / sum, 10, dt);
                a.S = ease(a.S, d.S / sum, 10, dt);
                a.W = ease(a.W, d.W / sum, 10, dt);
            }
            anim->lower.push_back({"l.idle", t, ground * (1 - a.run)});
            anim->lower.push_back({"l.runN", a.gait, ground * a.run * a.N});
            anim->lower.push_back({"l.runE", a.gait, ground * a.run * a.E});
            anim->lower.push_back({"l.runS", a.gait, ground * a.run * a.S});
            anim->lower.push_back({"l.runW", a.gait, ground * a.run * a.W});
        }
        if (a.air > .002) {
            const auto d = dir(a.f, a.r, 7.2);
            std::vector<std::pair<double, double>> jumps;
            if (a.mixed < 1) jumps = {{a.old + .05, 1 - a.mixed}, {a.airT + .05, a.mixed}};
            else jumps = {{a.airT + .05, 1}};
            for (const auto& [jt, w] : jumps) {
                anim->lower.push_back({"l.jump", jt, a.air * w * d.left});
                if (d.N > 0) anim->lower.push_back({"l.jumpN", jt, a.air * w * d.N});
                if (d.E > 0) anim->lower.push_back({"l.jumpE", jt, a.air * w * d.E});
                if (d.S > 0) anim->lower.push_back({"l.jumpS", jt, a.air * w * d.S});
                if (d.W > 0) anim->lower.push_back({"l.jumpW", jt, a.air * w * d.W});
            }
        }
        // Upper body: the last thing she did, blended in over the one before.
        RazeAnim::Layer from{"u.rest", 0}, to{"u.rest", 0};
        double at = 0, blend = .15;
        enum Kind { kThrow, kEquip, kBack };
        std::vector<std::pair<double, Kind>> act;
        for (const auto& k : s.packs) act.push_back({k.throwT, kThrow});
        act.push_back({s.equipT, kEquip});
        for (const auto& [x, on] : s.launcherAt) if (on && std::abs(x - s.equipT) > .01) act.push_back({x, kBack});
        std::stable_sort(act.begin(), act.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        const auto clip = [&](double x, Kind kind) -> RazeAnim::Layer {
            const double u = t - x;
            if (kind == kThrow) return {"u.throw", u};
            if (kind == kEquip) return u < EQUIP ? RazeAnim::Layer{"u.equip", u} : RazeAnim::Layer{"u.idle", u - EQUIP};
            return {"u.idle", u};
        };
        bool out = false;
        double when = -9;
        for (const auto& [x, kind] : act) {
            if (t < x) break;
            from = to; to = clip(x, kind); at = x;
            blend = kind == kThrow ? .06 : kind == kEquip ? .1 : .22;
            if (kind != kThrow) { if (!out) when = x; out = true; }
            else { out = false; when = x; }
            if (kind == kThrow && t - x > THROW - .2
                && !std::ranges::any_of(act, [&](const auto& q) { return q.second == kBack && q.first > x && q.first < x + 1; })) {
                // Hands back to rest, unless the launcher returns.
                from = to; to = {"u.rest", 0}; at = x + THROW - .2; blend = .2;
            }
        }
        const bool fired = t >= s.fireAt;
        const double ft = t - s.fireAt;
        if (fired && !air && ft < FIRE && s.jumpFire != 1) { from = to; to = {"u.fire", ft}; at = s.fireAt; blend = .02; }
        if (fired && s.jumpFire < 0) s.jumpFire = air ? 1 : 0;
        if (fired && ft > .7 && !(s.jumpFire == 1 && ft < FIRE)) {
            from = to; to = {"u.rest", 0}; at = s.fireAt + (s.jumpFire == 1 ? FIRE : .7); blend = .2; out = false;
        }
        anim->from = from;
        anim->to = to;
        anim->upperWeight = std::clamp((t - at) / blend, 0.0, 1.0);
        if (fired && s.jumpFire == 1 && ft < FIRE) {
            anim->fullFire = true;
            anim->fireTime = ft;
            anim->fireWeight = std::min(1.0, ft / .05) * std::min(1.0, (FIRE - ft) / .1);
        }
        // Aim pitch with the launcher out: her shoulder to the player's floor.
        const Vec3 pos = view.position;
        anim->pitch = out ? std::atan2(player.position.y + .12 - (pos.y + 1.5),
                                       std::hypot(player.position.x - pos.x, player.position.z - pos.z))
                                * std::min(1.0, (t - when) / .3) * std::clamp((t - s.launchT + .1) / .2, 0.0, 1.0)
                          : 0;
        // Launcher model: folds out with the equip, idle, native fire.
        if (fired && ft < FIRE) { view.razeGunClip = 2; view.razeGunTime = ft; }
        else if (t - s.equipT < EQUIP) { view.razeGunClip = 1; view.razeGunTime = std::max(0.0, t - s.equipT); }
        else { view.razeGunClip = 0; view.razeGunTime = 0; }
        if (fired && ft > .7) s.launcher = false;
        view.razeLauncher = s.launcher;
        view.razeAnim = std::move(anim);
    }

    void step_raze_intercept(Vec3 eye)
    {
        if (!razeIntercept || !razeIntercept->active) return;
        auto& s = *razeIntercept;
        Bot* actor = nullptr;
        for (auto& b : actors) {
            if (b.view.alive && b.view.templateId == s.templateId) { actor = &b; break; }
        }
        if (actor && (s.actorId != actor->view.id || s.bornTick != actor->view.bornTick || s.redo)) {
            const bool redo = s.redo && s.actorId == actor->view.id && s.bornTick == actor->view.bornTick;
            s.redo = false;
            if (!redo) ++s.attempt;
            s.actorId = actor->view.id;
            s.bornTick = actor->view.bornTick;
            s.startTick = tick;
            s.holdState = redo ? 3 : 0;
            s.holdInside = 0.0;
            s.holdOutside = 0.0;
            s.freeTick = -1;
            s.fired = false;
            s.rocketActive = false;
            s.finished = false;
            s.equipped = false;
            s.launcher = false;
            s.jumpFire = -1;
            s.anim = {};
            s.velocity = {};
            std::vector<std::size_t> pool;
            for (std::size_t i = 0; i < s.runs.size(); ++i) {
                if (std::ranges::find(s.recentWalls, s.runs[i].wall) == s.recentWalls.end()) pool.push_back(i);
            }
            if (pool.empty()) {
                for (std::size_t i = 0; i < s.runs.size(); ++i) pool.push_back(i);
            }
            s.runIdx = pool[actor->rng.index(pool.size())];
            const auto& run = s.runs[s.runIdx];
            s.recentWalls.push_back(run.wall);
            if (s.recentWalls.size() > 3) s.recentWalls.erase(s.recentWalls.begin());
            s.delay = actor->rng.range({0.0, 0.9}) - 0.25;
            s.fireAt = run.fireAt + s.delay;
            s.seconds = run.seconds + s.delay;
            s.packs = run.packs;
            for (auto& p : s.packs) { p.throwT += s.delay; p.stickT += s.delay; p.boomT += s.delay; }
            s.equipT = run.equipT >= 0.0 ? run.equipT + s.delay : -1.0;
            s.launcherAt = run.launcherAt;
            for (auto& [at, on] : s.launcherAt) at += s.delay;
            s.launchT = s.packs.empty() ? 1.0 : s.packs.front().boomT;
            s.lastBoomT = s.packs.empty() ? 1.5 : s.packs.back().boomT;
            if (run.f.size() >= 5) {
                const double m = run.mirror ? -1.0 : 1.0;
                actor->view.position = {m * run.f[0] / 100.0, 0.0, run.f[2] / 100.0};
                actor->view.offset = {0.0, 0.0, 0.0};
                actor->view.yaw = std::numbers::pi;
            }
            if (!redo) {
                health = tuning.health;
                ability.reCharges = abilityRules.reyna.devourCharges;
                ability.reOrbs.clear();
                ability.reDismissUntil = -1;
                ability.reRecoveryUntil = -1;
                ability.reOverheal = 0.0;
            }
        }
        if (actor && !s.finished && s.holdState != 2) {
            constexpr double kDeg = 180.0 / std::numbers::pi;
            const double dx = 0.0 - player.position.x, dz = -23.2 - player.position.z;
            const double yawD = std::atan2(-dx, -dz) - player.view.yaw;
            const double pitchD = std::atan2(3.0 - eye.y, std::hypot(dx, dz)) - player.view.pitch;
            const double off = std::hypot(std::atan2(std::sin(yawD), std::cos(yawD)), pitchD) * kDeg;
            const bool on = off <= 1.5;
            s.holdInside = on ? s.holdInside + tick_seconds : 0.0;
            s.holdOutside = on ? 0.0 : s.holdOutside + tick_seconds;
            if (s.holdState == 0 || s.holdState == 3) {
                s.startTick = tick;
                if (s.holdInside >= 0.2) s.holdState = 1;
            } else if (static_cast<double>(tick - s.startTick) * tick_seconds
                       >= std::max(s.launchT - 0.3, s.fireAt - s.runs[s.runIdx].see - 0.5)) {
                s.holdState = 2;
                s.freeTick = tick;
            } else if (s.holdOutside > 0.15) {
                s.redo = true;
            }
        }
        const double t = static_cast<double>(tick - s.startTick) * tick_seconds;
        s.now = t;
        // raze-bot-sounds-v1 (aim-audio/raze-intercept.mjs observe): levels as the web plays them.
        const auto sound = [&](std::string_view cue, Vec3 at, double level, bool spatial = true) {
            botSounds.push_back({cue, 1, at, level, spatial});
        };
        if (actor && !s.finished) {
            const auto& run = s.runs[s.runIdx];
            const std::size_t n = run.f.size() / 5;
            if (n > 0) {
                const double x = std::clamp((t - s.delay) * 32.0, 0.0, static_cast<double>(n - 1));
                const std::size_t i = static_cast<std::size_t>(x);
                const std::size_t j = std::min(n - 1, i + 1);
                const double u = x - static_cast<double>(i);
                const double m = run.mirror ? -1.0 : 1.0;
                const Vec3 pos{
                    m * (run.f[i * 5] + (run.f[j * 5] - run.f[i * 5]) * u) / 100.0,
                    (run.f[i * 5 + 1] + (run.f[j * 5 + 1] - run.f[i * 5 + 1]) * u) / 100.0,
                    (run.f[i * 5 + 2] + (run.f[j * 5 + 2] - run.f[i * 5 + 2]) * u) / 100.0
                };
                // web razeRunAt: yaw (mrad, mirrored) and air from row i; velocity from 1/32 s ahead.
                const double dYaw = std::atan2(std::sin((run.f[j * 5 + 3] - run.f[i * 5 + 3]) / 1e3),
                                               std::cos((run.f[j * 5 + 3] - run.f[i * 5 + 3]) / 1e3));
                const double runYaw = m * (run.f[i * 5 + 3] / 1e3 + dYaw * u);
                const double airRow = run.f[i * 5 + 4];
                {
                    const double x2 = std::clamp((t - s.delay + 1.0 / 32.0) * 32.0, 0.0, static_cast<double>(n - 1));
                    const std::size_t i2 = static_cast<std::size_t>(x2);
                    const std::size_t j2 = std::min(n - 1, i2 + 1);
                    const double u2 = x2 - static_cast<double>(i2);
                    const Vec3 next{
                        m * (run.f[i2 * 5] + (run.f[j2 * 5] - run.f[i2 * 5]) * u2) / 100.0,
                        (run.f[i2 * 5 + 1] + (run.f[j2 * 5 + 1] - run.f[i2 * 5 + 1]) * u2) / 100.0,
                        (run.f[i2 * 5 + 2] + (run.f[j2 * 5 + 2] - run.f[i2 * 5 + 2]) * u2) / 100.0
                    };
                    s.velocity = (next - pos) * 32.0;
                }
                actor->view.position = pos;
                actor->view.offset = {0.0, 0.0, 0.0};
                // Her own look until she is up, then onto the player, who may have moved.
                const double want = std::atan2(player.position.x - pos.x, player.position.z - pos.z);
                const double own = runYaw + std::numbers::pi;
                const double turn = std::clamp((t - s.lastBoomT) / std::max(.1, s.fireAt - .1 - s.lastBoomT), 0.0, 1.0);
                actor->view.yaw = own + std::atan2(std::sin(want - own), std::cos(want - own)) * turn;
                actor->view.pitch = 0.0;
                actor->view.airPhase = airRow != 0.0 ? (s.velocity.y > 0 ? 1 : 2) : 0;
                actor->view.airTime = std::max(0.0, t - s.launchT);
                s.launcher = false;
                for (const auto& [at, on] : s.launcherAt) if (t >= at) s.launcher = on;
                raze_body_state(s, actor->view, airRow == 1.0 || airRow > .5, t);
            }
            for (auto& pack : s.packs) {
                if (!pack.thrown && t >= pack.throwT) {
                    pack.thrown = true;
                    pack.pos = pack.from;
                    sound("raze-intercept/throw", pack.from, .5);
                }
                if (pack.thrown && !pack.done) {
                    const double dur = std::max(0.01, pack.stickT - pack.throwT);
                    const double u = std::clamp((t - pack.throwT) / dur, 0.0, 1.0);
                    pack.pos = pack.from + (pack.to - pack.from) * u;
                    pack.pos.y += 0.5 * 17.5 * dur * dur * u * (1.0 - u);
                    if (t >= pack.boomT) {
                        pack.done = true;
                        pack.pos = pack.to;
                        // raze-satchel-fx-v1: a satchel blast is the pack's own (web pack.boomTick);
                        // s.boomPos/boomTick are the rocket's blast only (web s.boom).
                        pack.boomTick = tick;
                        sound("raze-intercept/satchel", pack.to, .5);
                    }
                }
            }
            if (!s.equipped && s.equipT >= 0.0 && t >= s.equipT) {
                s.equipped = true;
                const Vec3 at = actor->view.position;
                sound("raze-intercept/activate", at, .85, false);
                sound("raze-intercept/activate-energy", at, .3);
                sound("raze-intercept/activate-mechanical", at, .3);
            }
            if (t >= s.fireAt && !s.fired) {
                s.fired = true;
                const Vec3 pos = actor->view.position;
                Vec3 toward{player.position.x - pos.x, 0.0, player.position.z - pos.z};
                const double tLen = glm::length(toward);
                if (tLen > 1e-6) toward /= tLen;
                const Vec3 from{pos.x + toward.x * 0.75, pos.y + 1.3, pos.z + toward.z * 0.75};
                Vec3 dir{player.position.x - from.x, player.position.y + 0.12 - from.y, player.position.z - from.z};
                const double dLen = glm::length(dir);
                if (dLen > 1e-6) dir /= dLen;
                s.rocketActive = true;
                s.rocketPos = from;
                s.rocketDir = dir;
                s.rocketAge = 0.0;
                s.rocketBorn = tick;
                sound("raze-intercept/fire", from, .5);
            }
            if (t >= s.seconds && !s.rocketActive && !s.fired) {
                s.finished = true;
                actor->view.alive = actor->view.visible = false;
                actor->expiredTick = tick;
            }
        } else if (!actor && !s.finished) {
            s.finished = true; // Killed!
        }
        if (s.rocketActive && tick > s.rocketBorn) {
            const auto& rz = abilityRules.raze;
            const double d = raze_rocket_speed(rz, s.rocketAge + tick_seconds * 0.5) * tick_seconds;
            const Vec3 old = s.rocketPos;
            const Vec3 dir = s.rocketDir;
            std::optional<double> hit;
            for (const auto& c : projectiles.crossings(old, dir, d)) {
                if (c.entering && c.surface != ShotSurface::ignored && c.surface != ShotSurface::free) {
                    hit = c.distance;
                    break;
                }
            }
            if (!(ability.enabled && ability.agent == AgentId::reyna && reyna_protected(ability, tick))) {
                const Vec3 c{player.position.x, player.position.y + 0.9, player.position.z};
                const double cl = std::clamp(glm::dot(c - old, dir), 0.0, d);
                if (glm::length(old + dir * cl - c) < 0.4 && (!hit || cl < *hit)) hit = cl;
            }
            s.rocketPos = old + dir * hit.value_or(d);
            s.rocketAge += tick_seconds;
            if (hit || s.rocketAge >= rz.rocketLife) {
                const Vec3 boom = s.rocketPos;
                const Vec3 center{player.position.x, player.position.y + 0.9, player.position.z};
                const double distance = glm::length(boom - center);
                const Vec3 delta = center - boom;
                const double L = glm::length(delta);
                bool wall = false;
                if (L > 0.1) {
                    for (const auto& c : projectiles.crossings(boom + (delta / L) * 0.08, delta / L, std::max(0.0, L - 0.15))) {
                        if (c.entering && c.surface != ShotSurface::ignored && c.surface != ShotSurface::free) {
                            wall = true;
                            break;
                        }
                    }
                }
                double raw = 0.0;
                if (distance <= rz.rocketRadius && !wall) {
                    const double u = rz.rocketRadius > rz.rocketInner
                        ? std::clamp((distance - rz.rocketInner) / (rz.rocketRadius - rz.rocketInner), 0.0, 1.0)
                        : 0.0;
                    raw = rz.rocketMax + (rz.rocketMin - rz.rocketMax) * u;
                }
                const double dealt = take_damage(raw);
                if (dealt > 0.0) result.damageTaken += dealt;
                s.boomPos = boom;
                s.boomTick = tick;
                sound("raze-intercept/explode", boom, .65);
                s.rocketActive = false;
                s.finished = true;
                if (actor && actor->view.alive) {
                    actor->view.alive = actor->view.visible = false;
                    actor->expiredTick = tick;
                }
            }
        }
    }

    void init_drop_blocks()
    {
        const bool anyDrop = std::ranges::any_of(drill.doc.blocks, [](const SceneBlock& b) {
            const auto it = b.extras.find("dropAt");
            return it != b.extras.end() && it->is_number();
        });
        if (!anyDrop) return;
        const auto collect = [&](bool proj, std::vector<DropBlockRange>& out) {
            std::size_t offset = 0;
            SceneDoc single;
            single.blocks.resize(1);
            for (const auto& b : drill.doc.blocks) {
                single.blocks[0] = b;
                const auto count = drill_blocks(single, proj).size();
                if (const auto it = b.extras.find("dropAt"); it != b.extras.end() && it->is_number()) {
                    if (count > 0) {
                        out.push_back({offset, offset + count, it->get<double>(), true});
                    }
                }
                offset += count;
            }
        };
        collect(false, dropCollisionRanges);
        collect(true, dropProjectileRanges);
    }

    double iso_duel_elapsed() const
    {
        std::uint64_t born = isoDuel.bornTick;
        for (const auto& bot : actors) {
            if (bot.view.alive) {
                born = bot.view.bornTick;
                break;
            }
        }
        return born > 0 && tick >= static_cast<std::int64_t>(born)
            ? static_cast<double>(tick - static_cast<std::int64_t>(born)) * tick_seconds
            : 0.0;
    }

    void step_drop_blocks()
    {
        if (dropCollisionRanges.empty() && dropProjectileRanges.empty()) return;
        const double el = isoDuel.enabled ? iso_duel_elapsed()
                                           : static_cast<double>(tick) * tick_seconds;
        if (ownedCollision) {
            for (auto& r : dropCollisionRanges) {
                const bool want = el < r.dropAt;
                if (want != r.active) {
                    r.active = want;
                    ownedCollision->set_block_range_enabled(r.first, r.end, want);
                }
            }
        }
        if (ownedProjectiles) {
            for (auto& r : dropProjectileRanges) {
                const bool want = el < r.dropAt;
                if (want != r.active) {
                    r.active = want;
                    ownedProjectiles->set_block_range_enabled(r.first, r.end, want);
                }
            }
        }
    }

    void step_iso_duel()
    {
        if (!isoDuel.enabled) return;
        for (auto& bot : actors) {
            if (!bot.view.alive) continue;
            if (isoDuel.bornTick != bot.view.bornTick) {
                // a new duel: the bot's spawn starts the clock (iso-duel-v2)
                isoDuel.bornTick = bot.view.bornTick;
                isoDuel.result.clear();
                isoDuel.resultAt = 0.0;
                ++isoDuel.duels;
                if (isoDuel.botShield) bot.view.isoShield = true;
                // back to the spawn for every duel after the first (the wave refills health)
                if (tick > 2) {
                    respawn_player();
                }
            }
        }
        // iso-duel-result-native-v1: win (the bot died), loss (you died), timeout (both die at 13 s);
        // the bot leaves on a loss or a timeout, so the next wave starts the next duel.
        if (!isoDuel.result.empty() || isoDuel.bornTick == 0) return;
        Bot* duelBot = nullptr;
        for (auto& bot : actors) {
            if (bot.view.bornTick == isoDuel.bornTick) {
                duelBot = &bot;
                break;
            }
        }
        if (!duelBot) return;
        const double el = static_cast<double>(tick - static_cast<std::int64_t>(isoDuel.bornTick)) * tick_seconds;
        if (!duelBot->view.alive && duelBot->killedTick >= static_cast<std::int64_t>(isoDuel.bornTick)) {
            isoDuel.result = "win";
        } else if (health <= 0.0) {
            isoDuel.result = "loss";
        } else if (isoDuel.timeout > 0.0 && el >= isoDuel.timeout) {
            isoDuel.result = "timeout";
        }
        if (isoDuel.result.empty()) return;
        isoDuel.resultAt = el;
        if (isoDuel.result != "win" && duelBot->view.alive) {
            duelBot->view.alive = duelBot->view.visible = false;
            duelBot->expiredTick = tick;
        }
    }

    void step_copycats(const Frame&)
    {
        const auto ray = [this](Vec3 from, Vec3 dir, double len) -> std::optional<double> {
            for (const auto& c : projectiles.crossings(from, dir, len)) {
                if (c.entering && c.surface != ShotSurface::ignored && c.surface != ShotSurface::free) {
                    return c.distance;
                }
            }
            return std::nullopt;
        };
        const auto deal_player = [&](double raw) {
            if (raw <= 0.0) return;
            const double dealt = take_damage(raw);
            if (dealt > 0.0) {
                result.damageTaken += dealt;
                if (health <= 0.0 && drill.doc.rules.playerDeath == "endRound") {
                    result.playerDied = result.complete = true;
                }
            }
        };

        for (auto& bot : actors) {
            const ReplayBehavior* replay = nullptr;
            for (const auto& b : bot.actor->behaviors) {
                if (const auto* r = b.as<ReplayBehavior>(); r && r->live.value_or(0) == 0) {
                    replay = r;
                    break;
                }
            }
            if (!replay) {
                bot.view.ccDismiss = false;
                // duel-shield-keep-v1: the Kill Contract duel bot owns its shield (step_iso_duel); only copycats clear it here.
                if (!isoDuel.enabled) bot.view.isoShield = false;
                continue;
            }
            auto& cc = copycats[bot.view.id];
            if (!cc.parsed || cc.bornTick != bot.view.bornTick) {
                cc = CopycatState{};
                cc.bornTick = bot.view.bornTick;
                cc.parsed = true;
                if (const auto it = replay->extras.find("moves");
                    it != replay->extras.end() && it->is_array()) {
                    const double hz = replay->hz > 0.0 ? replay->hz : 128.0;
                    const std::size_t F = it->size() / 4;
                    for (std::size_t f = 0; f < F; ++f) {
                        const int code = static_cast<int>(std::llround((*it)[f * 4].get<double>()));
                        if (code != 10) continue;
                        const double age = (*it)[f * 4 + 1].get<double>();
                        const bool isNew = f == 0
                            || static_cast<int>(std::llround((*it)[(f - 1) * 4].get<double>())) != 10
                            || age < (*it)[(f - 1) * 4 + 1].get<double>();
                        if (isNew) {
                            cc.isoCasts.push_back(static_cast<double>(f) / hz - age);
                        }
                    }
                }
                if (const auto it = replay->extras.find("rz");
                    it != replay->extras.end() && it->is_array()) {
                    const auto& R = *it;
                    for (std::size_t i = 0; i + 7 < R.size(); i += 8) {
                        const double t = R[i].get<double>();
                        const int k = static_cast<int>(std::llround(R[i + 1].get<double>()));
                        if (k == 1) cc.rzActs.push_back({t, 1});
                        else if (k == 4) cc.rzActs.push_back({t, 2});
                        else if (k == 7) cc.rzActs.push_back({t, 3});
                        else if (k == 8) cc.rzActs.push_back({t, 5});
                        else if (k == 11) cc.rzActs.push_back({t, 6});
                        else if (k == 12) cc.rzActs.push_back({t, 8});
                        else if (k == 9) {
                            cc.rzActs.push_back({t, 7});
                            cc.rzKnives.push_back({t, {R[i + 2].get<double>(), R[i + 3].get<double>(), R[i + 4].get<double>()},
                                                   std::clamp(static_cast<int>(R[i + 5].get<double>()), 1, 5),
                                                   R[i + 6].get<double>() == 1.0});
                        } else if (k == 5) {
                            cc.rzActs.push_back({t, 4});
                            cc.rzFires.push_back({t,
                                {R[i + 2].get<double>(), R[i + 3].get<double>(), R[i + 4].get<double>()},
                                {R[i + 5].get<double>(), R[i + 6].get<double>(), R[i + 7].get<double>()}});
                        }
                    }
                    std::ranges::sort(cc.rzActs, {}, &CopycatState::RzAct::t);
                }
            }

            if (!bot.view.alive) {
                bot.view.ccDismiss = false;
                bot.view.isoShield = false;
            } else {
                const double length = replay->hz > 0.0 && replay->frames.size() >= 6
                    ? std::max(0.0, (static_cast<double>(replay->frames.size() / 6) - 1.0) / replay->hz)
                    : 0.0;
                double time = std::max(0.0, bot.replayPrevious);
                if (length <= 0.0) time = 0.0;
                else if (replay->playback == "pingpong") {
                    time = std::fmod(time, 2.0 * length);
                    if (time > length) time = 2.0 * length - time;
                } else if (replay->playback == "once") {
                    time = std::min(time, length);
                } else {
                    time = std::fmod(time, length);
                }

                // moves: code 8 = Reyna Dismiss (intangible), code 10 = Iso Double Tap shield (12s)
                bool dismiss = false;
                if (const auto it = replay->extras.find("moves");
                    it != replay->extras.end() && it->is_array() && it->size() >= 4) {
                    const double hz = replay->hz > 0.0 ? replay->hz : 128.0;
                    const std::size_t F = it->size() / 4;
                    const std::size_t a = std::min(F - 1, static_cast<std::size_t>(time * hz));
                    const std::size_t b = std::min(F - 1, a + 1);
                    const double ta = static_cast<double>(a) / hz;
                    const double tb = static_cast<double>(b) / hz;
                    const double t0 = tb - (*it)[b * 4 + 1].get<double>();
                    const std::size_t idx = (b > a && t0 > ta + 1e-4 && time >= t0 - 0.002) ? b : a;
                    const int ms = static_cast<int>(std::llround((*it)[idx * 4].get<double>()));
                    dismiss = (ms == 8);
                }
                bot.view.ccDismiss = dismiss;
                cc.dismiss = dismiss;

                if (!cc.isoCasts.empty()) {
                    if (time < cc.isoLastTime - 1e-6) cc.isoN = -1;
                    cc.isoLastTime = time;
                    int activeCast = -1;
                    for (int j = 0; j < static_cast<int>(cc.isoCasts.size()); ++j) {
                        if (cc.isoCasts[j] <= time + 1e-6) activeCast = j;
                    }
                    if (activeCast >= 0 && time - cc.isoCasts[activeCast] < 12.0) {
                        if (cc.isoN != activeCast) {
                            cc.isoN = activeCast;
                            cc.isoShield = true;
                        }
                    } else {
                        cc.isoShield = false;
                    }
                    bot.view.isoShield = cc.isoShield;
                }

                // track.rz: Raze rockets & Jett Blade Storm knives + hands-busy fire suppression
                if (!cc.rzActs.empty()) {
                    bool launcher = false, knives = false;
                    double throwT = -1e9, fireT = -1e9, smokeT = -1e9;
                    for (const auto& act : cc.rzActs) {
                        if (act.t > time) break;
                        if (act.kind == 5) knives = true;
                        else if (act.kind == 6) knives = false;
                        else if (act.kind == 8) smokeT = act.t;
                        else if (act.kind == 1) { throwT = act.t; launcher = false; }
                        else if (act.kind == 2) launcher = true;
                        else if (act.kind == 3) launcher = false;
                        else if (act.kind == 4) fireT = act.t;
                    }
                    const double ft = time - fireT;
                    if (ft >= 0.0 && ft >= 0.7) launcher = false;
                    const bool busy = launcher || (time - throwT < 0.735)
                        || (ft >= 0.0 && ft < 1.3) || knives || (time - smokeT < 0.5);
                    if (busy) bot.replayFire = false;
                }

                int rzFires = 0;
                for (const auto& f : cc.rzFires) if (f.t <= time + 1e-6) ++rzFires;
                if (rzFires < cc.rzSeen) cc.rzSeen = rzFires;
                if (rzFires > cc.rzSeen && bot.view.visible && !cc.rocketActive) {
                    cc.rzSeen = rzFires;
                    const Vec3 pos = bot.view.position + bot.view.offset;
                    Vec3 toward{player.position.x - pos.x, 0.0, player.position.z - pos.z};
                    const double tLen = glm::length(toward);
                    if (tLen > 1e-6) toward /= tLen;
                    const Vec3 from{pos.x + toward.x * 0.75, pos.y + 1.3, pos.z + toward.z * 0.75};
                    Vec3 dir{player.position.x - from.x, player.position.y + 0.12 - from.y, player.position.z - from.z};
                    const double dLen = glm::length(dir);
                    if (dLen > 1e-6) dir /= dLen;
                    cc.rocketActive = true;
                    cc.rocketPos = from;
                    cc.rocketDir = dir;
                    cc.rocketAge = 0.0;
                    cc.rocketBorn = tick;
                } else if (rzFires > cc.rzSeen) {
                    cc.rzSeen = rzFires;
                }

                int jKnives = 0;
                for (const auto& kn : cc.rzKnives) if (kn.t <= time + 1e-6) ++jKnives;
                if (jKnives < cc.jkSeen) cc.jkSeen = jKnives;
                for (int i = cc.jkSeen; i < jKnives && i < static_cast<int>(cc.rzKnives.size()); ++i) {
                    if (!bot.view.visible) continue;
                    const auto& kn = cc.rzKnives[i];
                    const Vec3 from = bot.view.position + bot.view.offset + Vec3{0.0, 1.55, 0.0};
                    const int n0 = kn.fan ? kn.count : 1;
                    for (int j = 0; j < n0; ++j) {
                        const double ang = (static_cast<double>(j) - static_cast<double>(n0 - 1) * 0.5)
                            * 3.0 * (std::numbers::pi / 180.0);
                        const double c = std::cos(ang), sn = std::sin(ang);
                        Vec3 dir{kn.dir.x * c - kn.dir.z * sn, kn.dir.y, kn.dir.x * sn + kn.dir.z * c};
                        const double dLen = glm::length(dir);
                        if (dLen > 1e-6) dir /= dLen;
                        const double reach = ray(from, dir, 60.0).value_or(60.0);
                        const double hor = std::max(1e-6, std::hypot(dir.x, dir.z));
                        const double along = (player.position.x - from.x) * dir.x + (player.position.z - from.z) * dir.z;
                        const double tt = std::clamp(along / (hor * hor), 0.0, reach);
                        const Vec3 pt = from + dir * tt;
                        const double off = std::hypot(pt.x - player.position.x, pt.z - player.position.z);
                        const double h = pt.y - player.position.y;
                        if (off < 0.38 && h > 0.05 && h < 1.9
                            && !(ability.enabled && ability.agent == AgentId::reyna && reyna_protected(ability, tick))) {
                            deal_player(h > 1.5 ? 150.0 : 50.0);
                        }
                    }
                }
                cc.jkSeen = jKnives;
            }

            // Step active copycat rocket even if bot died after firing it.
            if (cc.rocketActive && tick > cc.rocketBorn) {
                const auto& rz = abilityRules.raze;
                const double speed = raze_rocket_speed(rz, cc.rocketAge + tick_seconds * 0.5);
                const double d = speed * tick_seconds;
                const Vec3 old = cc.rocketPos;
                const Vec3 dir = cc.rocketDir;
                std::optional<double> hit = ray(old, dir, d);
                if (!(ability.enabled && ability.agent == AgentId::reyna && reyna_protected(ability, tick))) {
                    const Vec3 c{player.position.x, player.position.y + 0.9, player.position.z};
                    const Vec3 v = c - old;
                    const double along = glm::dot(v, dir);
                    const double cl = std::clamp(along, 0.0, d);
                    const double dist = glm::length(old + dir * cl - c);
                    if (dist < 0.4 && (!hit || cl < *hit)) {
                        hit = cl;
                    }
                }
                const double k = hit.value_or(d);
                cc.rocketPos = old + dir * k;
                cc.rocketAge += tick_seconds;
                if (hit || cc.rocketAge >= rz.rocketLife) {
                    const Vec3 boom = cc.rocketPos;
                    const Vec3 center{player.position.x, player.position.y + 0.9, player.position.z};
                    const double distance = glm::length(boom - center);
                    const Vec3 delta = center - boom;
                    const double L = glm::length(delta);
                    const bool wall = L > 0.1 && ray(boom + (delta / L) * 0.08, delta / L, std::max(0.0, L - 0.15)).has_value();
                    double raw = 0.0;
                    if (distance <= rz.rocketRadius && !wall) {
                        const double u = rz.rocketRadius > rz.rocketInner
                            ? std::clamp((distance - rz.rocketInner) / (rz.rocketRadius - rz.rocketInner), 0.0, 1.0)
                            : 0.0;
                        raw = rz.rocketMax + (rz.rocketMin - rz.rocketMax) * u;
                    }
                    deal_player(raw);
                    cc.boomPos = boom;
                    cc.boomTick = tick;
                    cc.rocketActive = false;
                }
            }
        }
    }

    // port: app/site/next/js/CnrSARj_.js (beautified 61100-61240) @f74986c
    // A flash pops when its detonation tick arrives. The line from the eye to the boom is
    // blocked by walls and smokes; the blind then depends on the player's view angles.
    void resolve_flashes(const Frame& frame, Vec3 eye, const ProjectileWorld& walls)
    {
        // Web `ew`: walls (0.05 m short of the source) and smokes block the line.
        const auto sight_blocked = [&](Vec3 from, Vec3 to) {
            const auto delta = to - from;
            const double distance = glm::length(delta);
            if (distance > 1e-4) {
                for (const auto& hit : walls.crossings(from, delta / distance, distance)) {
                    if (hit.entering && hit.distance < distance - tuning.flash.occlusionMargin) {
                        return true;
                    }
                }
            }
            return smoke_blocks(from, to, frame);
        };
        bool near = false;
        for (auto& bot : actors) {
            auto& throw_ = bot.flashThrow;
            if (!throw_.active || throw_.resolved) {
                continue;
            }
            // agent-flash-v1 / kayo-sim-v1: the Kayo knife flies, bounces and pops on its path.
            if (throw_.agent == "kayo" && throw_.thrownAt >= 0 && !throw_.kayoFlown) {
                kayo_flight(throw_, walls);
            }
            // agent-flash-v1: a Reyna eye blinds while it is in view (web GE).
            if (throw_.agent == "reyna") {
                const double x = frame.elapsed;
                const double QA = throw_.detonateAt, j = throw_.endAt;
                const double wA = throw_.brokenAt >= 0 && throw_.brokenAt < j ? throw_.brokenAt : j;
                if (x >= QA && x < wA && reyna_in_view(eye, player.view.yaw, player.view.pitch, throw_.boom)
                    && !sight_blocked(eye, throw_.boom)) {
                    ++throw_.nearTicks;
                    near = true;
                }
                if (x >= wA) {
                    throw_.resolved = true;
                    const double seconds = throw_.nearTicks * tick_seconds;
                    const auto angles = flash_view_angles(eye, player.view.yaw, player.view.pitch, throw_.boom);
                    flashes.push_back({bot.view.id, throw_.boom, seconds, angles.yawDeg, angles.pitchDeg,
                                       angles.angleDeg, seconds > 0 ? 1.0 : 0.0,
                                       wA < j ? "destroyed" : seconds > 0 ? std::string_view{} : "turned-away",
                                       "reyna"});
                    throw_.flashed = seconds > .1;
                    count_flash();
                }
                continue;
            }
            if (throw_.detonateAt > frame.elapsed + 1e-9
                || throw_.detonateAt <= frame.elapsed - tick_seconds - 1e-9) {
                continue;
            }
            throw_.resolved = true;
            if (throw_.fizzle || throw_.brokenAt >= 0) {
                continue;
            }
            const Vec3 V = throw_.boom;
            Vec3 test = V;
            if (throw_.agent == "breach") {
                // aim-breach-blind: test sight 1 m (its max air gap) toward the eye.
                const Vec3 d = eye - V;
                const double L = glm::length(d);
                const double k = L > 1e-6 ? std::min(1.0, L * .9) / L : 0;
                test = V + d * k;
            }
            const bool blocked = sight_blocked(eye, test);
            if (throw_.agent == "phoenix") {
                const auto blindness = flash_blind(tuning.flash,
                    {eye, player.view.yaw, player.view.pitch, V, blocked});
                flashes.push_back({bot.view.id, V, blindness.seconds, blindness.yawDeg,
                                   blindness.pitchDeg, blindness.angleDeg, blindness.fraction,
                                   blindness.blocked, "phoenix"});
            } else {
                const auto blindness = flash_blind_agent(throw_.agent, eye, player.view.yaw,
                    player.view.pitch, V, blocked, throw_.maxBlind);
                flashes.push_back({bot.view.id, V, blindness.seconds, blindness.yawDeg,
                                   blindness.pitchDeg, blindness.angleDeg, blindness.fraction,
                                   blindness.blocked, throw_.agent});
            }
            const double seconds = flashes.back().seconds;
            throw_.flashed = seconds > .1;
            if (seconds > 0) {
                blind = {V, throw_.detonateAt, throw_.detonateAt + seconds, seconds, throw_.agent};
            }
            count_flash();
        }
        nearsight = near;
    }

    void count_flash()
    {
        ++this->result.flashesFaced;
        if (flash_counts_as_blind(tuning.flash, flashes.back())) {
            ++this->result.flashesBlinded;
            this->result.flashBlindSeconds += flashes.back().seconds;
        }
    }

    // port: BiMsX6Xn.js __aimKyoFlight (kayo-sim-v1): 1/120 s steps, gravity 2.94, bounces
    // keep 0.4 of the velocity, the fuse is cut to 0.5 s after the first bounce.
    void kayo_flight(Bot::FlashThrow& c, const ProjectileWorld& walls)
    {
        c.kayoFlown = true;
        c.kpath.clear();
        c.kBounce = -1;
        constexpr double fuseFull = 1.3, fuseUnder = .7, telegraph = .3, speed = 18, gravityReal = 9.8 * .3,
                         afterBounce = .5;
        const double fuse = c.kUnder ? fuseUnder : fuseFull;
        const Vec3 o = c.origin;
        const double floorY = o.y - 1.2;
        struct Hit { double t; Vec3 n; };
        const bool world = walls.triangle_count() > 0;
        const auto ray = [&](Vec3 p, Vec3 d, double L) -> std::optional<Hit> {
            if (world) {
                const auto h = walls.raycast_solid(p, d, L);
                if (!h) return std::nullopt;
                return Hit{h->distance, h->normal};
            }
            if (d.y >= 0) return std::nullopt;
            const double q = (p.y - floorY) / -d.y;
            return q >= 0 && q < L ? std::optional<Hit>{Hit{q, {0, 1, 0}}} : std::nullopt;
        };
        const Vec3 tgt = c.target;
        const Vec3 d0 = tgt - o;
        double L0 = glm::length(d0);
        if (L0 == 0) L0 = 1;
        Vec3 v = d0 / L0 * speed, p = o;
        double t = 0, end = fuse, bounce = -1, rec = .05;
        constexpr double st = 1.0 / 120;
        std::vector<double> pts{o.x, o.y, o.z};
        for (int k = 0; k < 4000 && t < end - 1e-9; ++k) {
            const double h = std::min(st, end - t);
            v.y -= gravityReal * h;
            double rem = h;
            int g = 0;
            while (rem > 1e-9 && g++ < 4) {
                const Vec3 m = v * rem;
                const double M = glm::length(m);
                if (M < 1e-7) break;
                const auto q = ray(p, m / M, M);
                if (!q || !(q->t < M)) {
                    p = p + m;
                    break;
                }
                const double f = std::max(0.0, q->t - .01) / M;
                p = p + m * f;
                rem *= 1 - f;
                Vec3 n = q->n;
                double vn = glm::dot(v, n);
                if (vn > 0) {
                    n = -n;
                    vn = -vn;
                }
                const Vec3 u = v - n * vn;
                v = u * .4 - n * (vn * .4);
                if (bounce < 0) {
                    bounce = t + h - rem;
                    end = std::min(fuse, bounce + afterBounce);
                }
                if (glm::length(v) < 1) {
                    v = {0, 0, 0};
                    break;
                }
            }
            t += h;
            for (; t >= rec - 1e-9; rec += .05) {
                pts.insert(pts.end(), {p.x, p.y, p.z});
            }
        }
        pts.insert(pts.end(), {p.x, p.y, p.z});
        for (auto& x : pts) x = std::round(x * 1e3) / 1e3;
        c.kpath = std::move(pts);
        c.kBounce = bounce < 0 ? -1 : std::round(bounce * 1e4) / 1e4;
        c.boom = p;
        c.detonateAt = c.thrownAt + end;
        c.teleAt = c.detonateAt - telegraph;
        c.endAt = c.detonateAt;
    }

    // round-record-v1: one recorder tick (drill_record.hpp).
    record::Tick record_input(Vec3 eye, bool shot)
    {
        record::Tick t;
        t.tick = tick;
        t.view = player.view;
        t.eye = eye;
        t.feet = player.position;
        t.blind = blind.active(tick * tick_seconds);
        t.dead = health <= 0;
        t.bots = views;
        t.shot = shot;
        if (shot) {
            for (const auto& pellet : resolved.pellets) {
                if (pellet.first && pellet.first->actor) { t.hitActor = pellet.first->actor; break; }
            }
        }
        t.kills = tickKills;
        return t;
    }

    void record_tick(const Frame&, Vec3 eye, bool shot)
    {
        if (!recorder.head) {
            recorder.trackingDrill = tracking;
            recorder.pawn = &collision; recorder.sight = &projectiles; recorder.player = &player; recorder.gun = &gun; recorder.enemyShots = &enemyShots;
            recorder.head = [this](const DrillBot& bot) {
                record::Head head{bot.position + bot.offset + Vec3{0, 1.6 * bot.scale, 0}, 0.12 * bot.scale};
                if (!bot.body) return head;
                const auto shapes = bodies.place(*bot.body, bot_pose(bot), recordShapes);
                bool found = false;
                for (const auto& shape : shapes) {
                    if (shape.zone == HitZone::head && (!found || shape.radius > head.radius)) {
                        head = {shape.center, shape.radius};
                        found = true;
                    }
                }
                if (!found && !shapes.empty()) head = {shapes.front().center, shapes.front().radius};
                return head;
            };
            recorder.sightClear = [this](Vec3 from, Vec3 to) { return projectiles.sight_clear(from, to); };
        }
        recorder.observe(record_input(eye, shot));
        if (result.playerDied && !recorder.out.killerId) {
            for (const auto& s : enemyShots) {
                if (s.damage > 0 && s.healthAfter <= 0) recorder.out.killerId = s.id;
            }
            if (recorder.out.killerId) {
                for (const auto& b : actors) {
                    if (b.view.id == *recorder.out.killerId) recorder.out.killerTemplate = std::string(b.view.templateId);
                }
            }
        }
    }

    // player-ropes-v1: port of the web rope ride (CnrSARj_.js uP, dQ, OP, $g, TP; rope-attachment.mjs).
    // Points are the capsule centre, so the path is lowered by the capsule half height to the feet.
    struct RopePath {
        const MapRope* source = nullptr;
        std::vector<Vec3> points;
        std::vector<double> segStart, segLen;
        double total = 0;
    };
    std::vector<RopePath> ropePaths, ropeUsePaths;
    bool ropePathsBuilt = false;
    int ropeIndex = -1;
    double ropeT = 0, ropeSpeed = 0, ropePull = 0;
    std::optional<std::uint64_t> ropeTicks; // ticks since the last attach or detach (web: unset = forever)
    Vec3 ropeOffset{};

    static RopePath make_rope_path(const MapRope* source, std::span<const Vec3> pts, double drop)
    {
        RopePath r;
        r.source = source;
        for (const auto& p : pts) r.points.push_back({p.x, p.y - drop, p.z});
        for (std::size_t i = 0; i + 1 < r.points.size(); ++i) {
            const double len = glm::length(r.points[i + 1] - r.points[i]);
            r.segStart.push_back(r.total);
            r.segLen.push_back(len);
            r.total += len;
        }
        return r;
    }
    void build_rope_paths()
    {
        ropePathsBuilt = true;
        const double drop = movement.capsule().halfHeight;
        for (const auto& rope : collision.ropes()) {
            auto path = make_rope_path(&rope, rope.points, drop);
            if (path.points.size() < 2 || !(path.total > 0)) continue;
            RopePath use;
            if (rope.interactionPoints.size() > 1) use = make_rope_path(&rope, rope.interactionPoints, drop);
            ropePaths.push_back(std::move(path));
            ropeUsePaths.push_back(std::move(use));
        }
    }
    static std::size_t rope_segment(const RopePath& r, double t)
    {
        for (std::size_t d = r.segStart.size() - 1; d > 0; --d) {
            if (t >= r.segStart[d]) return d;
        }
        return 0;
    }
    static Vec3 rope_point(const RopePath& r, double t)
    {
        const auto d = rope_segment(r, t);
        const double len = r.segLen[d];
        const double q = len > 0 ? std::clamp((t - r.segStart[d]) / len, 0.0, 1.0) : 0.0;
        return r.points[d] + (r.points[d + 1] - r.points[d]) * q;
    }
    static Vec3 rope_dir(const RopePath& r, double t)
    {
        const auto d = rope_segment(r, t);
        const double len = r.segLen[d] > 0 ? r.segLen[d] : 1.0;
        return (r.points[d + 1] - r.points[d]) / len;
    }
    static double rope_closest_t(const RopePath& r, Vec3 g)
    {
        double bestT = 0, bestD = std::numeric_limits<double>::infinity();
        for (std::size_t w = 0; w < r.segLen.size(); ++w) {
            const double q = r.segLen[w];
            if (q <= 0) continue;
            const Vec3 b = r.points[w], dir = (r.points[w + 1] - b) / q;
            const double o = std::clamp(glm::dot(g - b, dir), 0.0, q);
            const double f = glm::length(b + dir * o - g);
            if (f < bestD) { bestD = f; bestT = r.segStart[w] + o; }
        }
        return bestT;
    }
    // web JP: closest approach between the view ray (length up to maxAlong) and the rope.
    static std::pair<double, double> rope_ray(const RopePath& r, Vec3 g, Vec3 dv, double maxAlong)
    {
        double bestDist = std::numeric_limits<double>::infinity(), bestAlong = 0;
        for (std::size_t c = 0; c < r.segLen.size(); ++c) {
            const Vec3 q = r.points[c], e = r.points[c + 1] - q, f = g - q;
            const double m = glm::dot(dv, dv), sv = glm::dot(dv, e), y = glm::dot(e, e);
            const double l = glm::dot(dv, f), k = glm::dot(e, f), n = m * y - sv * sv;
            double along = n > 1e-12 ? (sv * k - y * l) / n : 0;
            along = std::clamp(along, 0.0, maxAlong);
            double x = y > 0 ? (sv * along + k) / y : 0;
            if (x < 0 || x > 1) {
                x = std::clamp(x, 0.0, 1.0);
                along = std::clamp((sv * x - l) / m, 0.0, maxAlong);
            }
            const double u = glm::length(g + dv * along - (q + e * x));
            if (u < bestDist) { bestDist = u; bestAlong = along; }
        }
        return {bestDist, bestAlong};
    }
    // rope-attachment.mjs capsuleOverlapsRopeVolume: capsule segment to oriented box distance.
    bool capsule_touches(const MapRope::Volume& v) const
    {
        const auto& cap = movement.capsule();
        const double radius = cap.radius, segment = std::max(0.0, cap.halfHeight - radius);
        const Vec3 delta{player.position.x - v.center.x, player.position.y + cap.halfHeight - v.center.y,
                         player.position.z - v.center.z};
        std::array<double, 3> a{}, d{}, h{v.half.x, v.half.y, v.half.z};
        for (int i = 0; i < 3; ++i) {
            a[i] = glm::dot(v.axes[i], delta) - v.axes[i].y * segment;
            d[i] = 2 * v.axes[i].y * segment;
        }
        std::vector<double> cuts{0, 1};
        for (int i = 0; i < 3; ++i) {
            if (std::abs(d[i]) <= 1e-12) continue;
            for (const double edge : {-h[i], h[i]}) {
                const double t = (edge - a[i]) / d[i];
                if (t > 0 && t < 1) cuts.push_back(t);
            }
        }
        std::ranges::sort(cuts);
        const auto distance = [&](double t) {
            double sum = 0;
            for (int i = 0; i < 3; ++i) {
                const double gap = std::max(0.0, std::abs(a[i] + d[i] * t) - h[i]);
                sum += gap * gap;
            }
            return sum;
        };
        double best = std::min(distance(0), distance(1));
        for (std::size_t j = 1; j < cuts.size(); ++j) {
            const double lo = cuts[j - 1], hi = cuts[j], mid = (lo + hi) / 2;
            double num = 0, den = 0;
            for (int i = 0; i < 3; ++i) {
                const double val = a[i] + d[i] * mid;
                if (val > h[i] || val < -h[i]) {
                    const double edge = val > 0 ? h[i] : -h[i];
                    num += d[i] * (a[i] - edge);
                    den += d[i] * d[i];
                }
            }
            const double t = den ? std::clamp(-num / den, lo, hi) : mid;
            best = std::min(best, distance(t));
        }
        return best <= radius * radius + 1e-10;
    }
    // web dQ: the rope the crosshair points at, within reach and not behind a wall.
    int rope_in_view() const
    {
        constexpr double kReach = .5, kBack = .3; // web RP, xP
        const Vec3 eye = movement.interpolate(player, player, 1).eye;
        const Vec3 dv = direction(player.view);
        const Vec3 origin{eye.x, eye.y - movement.capsule().halfHeight, eye.z};
        int best = -1;
        double bestDist = std::numeric_limits<double>::infinity();
        for (std::size_t p = 0; p < ropePaths.size(); ++p) {
            const auto& src = *ropePaths[p].source;
            if (src.attachVolume && !capsule_touches(*src.attachVolume)) continue;
            const auto& path = ropeUsePaths[p].points.size() > 1 ? ropeUsePaths[p] : ropePaths[p];
            const auto [dist, along] = rope_ray(path, origin, dv, src.useDistance / 100.0);
            if (dist > kReach || dist >= bestDist) continue;
            const double reach = along - kBack;
            if (reach > 0 && !projectiles.sight_clear(eye, eye + dv * reach, 0)) continue;
            best = static_cast<int>(p);
            bestDist = dist;
        }
        return best;
    }
    std::uint64_t rope_ticks(double seconds) const { return static_cast<std::uint64_t>(std::llround(seconds * 128.0)); }
    void rope_detach(double vx, double vy, double vz)
    {
        ropeIndex = -1;
        ropeTicks = 0;
        ropeSpeed = ropePull = 0;
        ropeOffset = {};
        player.velocity = {vx, vy, vz};
        player.grounded = false;
    }
    static double approach(double value, double target, double step)
    {
        return value < target ? std::min(target, value + step) : std::max(target, value - step);
    }
    // web yP: what the rope prompt shows after this tick.
    std::optional<DrillRound::RopeHint> rope_hint() const
    {
        if (ropePaths.empty() || !drill.doc.rules.playerMovable || result.complete) return std::nullopt;
        if (ropeIndex >= 0) {
            const auto& src = *ropePaths[ropeIndex].source;
            return DrillRound::RopeHint{true, src.allowDetachAnywhere && ropeTicks
                && *ropeTicks >= rope_ticks(src.minimumAttachTime)};
        }
        const int r = rope_in_view();
        if (r < 0 || (ropeTicks && *ropeTicks < rope_ticks(ropePaths[r].source->minimumDetachTime))) return std::nullopt;
        return DrillRound::RopeHint{};
    }
    // Returns true while the player rides a rope this tick (the normal movement step is skipped).
    bool step_rope(const MovementInput& move, bool usePressed, bool movable)
    {
        if (!ropePathsBuilt) build_rope_paths();
        if (ropePaths.empty()) return false;
        const double dt = tick_seconds;
        if (ropeIndex < 0) {
            if (ropeTicks) ++*ropeTicks;
            if (!usePressed || !movable) return false;
            const int r = rope_in_view();
            if (r < 0) return false;
            if (ropeTicks && *ropeTicks < rope_ticks(ropePaths[r].source->minimumDetachTime)) return false;
            const auto& path = ropePaths[r];
            ropeIndex = r;
            ropeT = rope_closest_t(path, player.position);
            ropeSpeed = ropePull = 0;
            ropeTicks = 0;
            ropeOffset = player.position - rope_point(path, ropeT);
            player.velocity = {};
            player.grounded = false;
            usePressed = false; // the attaching press does not also detach (web uQ / XQ order)
        }
        const auto& path = ropePaths[ropeIndex];
        const auto& src = *path.source;
        if (!movable) { rope_detach(0, 0, 0); return false; }
        ++*ropeTicks;
        player.crouchAmount = approach(player.crouchAmount, 0, dt / std::max(.01, movement.crouch_transition()));
        const double t0 = ropeT, speed0 = ropeSpeed;
        const Vec3 along0 = rope_dir(path, t0);
        if (move.jump) {
            const double fx = -std::sin(player.view.yaw), fz = -std::cos(player.view.yaw);
            const double run = movement.run_speed();
            rope_detach(fx * run + along0.x * speed0, movement.jump_launch_speed(), fz * run + along0.z * speed0);
            return false;
        }
        const bool canDetach = src.allowDetachAnywhere && *ropeTicks >= rope_ticks(src.minimumAttachTime);
        if (usePressed && canDetach) {
            rope_detach(along0.x * speed0, along0.y * speed0, along0.z * speed0);
            return false;
        }
        const Vec3 e = direction(player.view);
        const double cy = std::cos(player.view.yaw), sy = -std::sin(player.view.yaw);
        const double wx = e.x * move.forward + cy * move.strafe;
        const double wy = e.y * move.forward;
        const double wz = e.z * move.forward + sy * move.strafe;
        const double push = wx * along0.x + wy * along0.y + wz * along0.z + std::sin(30.0 * std::numbers::pi / 180) * move.forward;
        const double maxSpeed = (move.walk ? src.walkSpeed : src.runSpeed) / 100.0;
        const double target = push > 1e-12 ? maxSpeed : push < -1e-12 ? -maxSpeed : 0.0;
        const double force = (target == 0 ? src.brakingForce : src.accelerationForce) / 100.0;
        const double speed = approach(speed0, target, force * dt);
        const double t = std::clamp(t0 + speed * dt, 0.0, path.total);
        const double off = glm::length(ropeOffset);
        if (off > 0) {
            ropePull = std::min(6.75, ropePull + src.lateralForce / 100.0 * dt);
            const double pull = ropePull * dt;
            if (off <= pull + 1e-4) { ropeOffset = {}; ropePull = 0; }
            else ropeOffset *= (off - pull) / off;
        }
        player.position = rope_point(path, t) + ropeOffset;
        const Vec3 along = rope_dir(path, t);
        player.velocity = along * speed;
        player.grounded = false;
        player.hitWall = false;
        player.inKillVolume = false;
        ropeT = t;
        ropeSpeed = speed;
        player.stationaryTicks = speed != 0 ? 0 : player.stationaryTicks + 1;
        if (speed > 0 && t >= path.total - 1e-6) rope_detach(along.x * speed, 0, along.z * speed);
        else if (speed < 0 && t <= 1e-6) rope_detach(0, 0, 0);
        return true;
    }

    bool can_wallbang(std::uint32_t botId, Vec3 targetPt, double minDmg, bool pierceAllWalls) const
    {
        const Vec3 eye = movement.interpolate(player, player, 1).eye;
        const Vec3 delta = targetPt - eye;
        const double dist = glm::length(delta);
        if (dist < 1e-5) return false;
        const Vec3 dir = delta / dist;
        DrillBodies::Shapes buf{};
        for (const auto& bot : actors) {
            if (bot.view.id != botId || !bot.view.alive || !bot.view.visible || !bot.view.body) continue;
            const auto shapesSpan = bodies.place(*bot.view.body, bot_pose(bot.view), buf);
            if (shapesSpan.empty()) return false;
            const ShotTarget single{bot.view.id, shapesSpan,
                                    bot.view.body->shape == BodyShape::humanoid};
            const std::array<ShotTarget, 1> list{single};
            const auto pellet = hitscan(projectiles, weapons, *weapon, eye, dir, list, pierceAllWalls);
            double dealt = 0.0;
            if (pellet.first && pellet.first->actor == bot.view.id) {
                dealt = std::max(dealt, pellet.first->damage);
            }
            for (const auto& add : pellet.additional) {
                if (add.actor == bot.view.id) dealt = std::max(dealt, add.damage);
            }
            return dealt >= minDmg;
        }
        return false;
    }

    std::optional<AimTargetResult> best_aim_target(const AimTargetQuery& query,
                                                   ViewAngles referenceView) const
    {
        const Vec3 eye = movement.interpolate(player, player, 1).eye;
        const Vec3 refDir = direction(referenceView);
        std::optional<AimTargetResult> best;
        double bestScore = std::numeric_limits<double>::infinity();
        DrillBodies::Shapes buf{};
        for (const auto& bot : actors) {
            if (!bot.view.alive || !bot.view.visible || bot.view.ccDismiss || !bot.view.body
                || is_cs_ally_bot(bot.view.id)) {
                continue;
            }
            const auto shapesSpan = bodies.place(*bot.view.body, bot_pose(bot.view), buf);
            if (shapesSpan.empty()) continue;

            std::array<Vec3, 8> candidates{};
            std::size_t candCount = 0;
            const auto push_cand = [&](Vec3 p) {
                if (candCount < candidates.size()) candidates[candCount++] = p;
            };
            const double totalHp = std::max(0.0, bot.view.health + bot.view.armor);
            const bool preferBaim = query.baimLowHp && totalHp <= query.baimHpThreshold;
            if (bot.view.body->shape == BodyShape::sphere) {
                push_cand(shapesSpan[0].center);
            } else {
                const auto pick_zone = [&](HitZone z, std::size_t preferred) -> std::optional<Vec3> {
                    if (preferred < shapesSpan.size() && shapesSpan[preferred].zone == z) {
                        return shapesSpan[preferred].center;
                    }
                    for (const auto& s : shapesSpan) {
                        if (s.zone == z) return s.center;
                    }
                    return std::nullopt;
                };
                const auto push_head = [&] {
                    if (const auto p = pick_zone(HitZone::head, 12)) {
                        push_cand(*p);
                        if (query.multipointHead) {
                            const Vec3 toBot = *p - eye;
                            const double len = std::hypot(toBot.x, toBot.z);
                            const Vec3 side = len > 1e-4 ? Vec3{-toBot.z / len, 0.0, toBot.x / len}
                                                         : Vec3{1.0, 0.0, 0.0};
                            push_cand(*p + Vec3{0.0, 0.055, 0.0});
                            push_cand(*p + side * 0.065);
                            push_cand(*p - side * 0.065);
                        }
                    }
                };
                const auto push_body = [&] {
                    if (const auto p = pick_zone(HitZone::body, 6)) push_cand(*p);
                    if (const auto p = pick_zone(HitZone::body, 3)) push_cand(*p);
                };
                if (preferBaim) {
                    push_body();
                    if (query.hitboxMode != 1) push_head();
                } else if (query.hitboxMode == 0) {
                    push_head();
                } else if (query.hitboxMode == 1) {
                    push_body();
                } else {
                    push_head();
                    push_body();
                }
            }
            const Vec3 camEye = query.cameraOrigin.value_or(eye);
            for (std::size_t ci = 0; ci < candCount; ++ci) {
                const Vec3 pt = candidates[ci];
                const Vec3 delta = pt - eye;
                const double dist = glm::length(delta);
                if (dist < 1e-5) continue;
                const Vec3 dir = delta / dist;
                const Vec3 camDelta = pt - camEye;
                const double camDist = glm::length(camDelta);
                if (camDist < 1e-5) continue;
                const Vec3 camDir = camDelta / camDist;
                const double cosAng = std::clamp(glm::dot(refDir, camDir), -1.0, 1.0);
                const double angDeg = std::acos(cosAng) * (180.0 / std::numbers::pi);
                if (query.fovDegrees < 359.5 && angDeg > query.fovDegrees * 0.5) continue;
                const bool vis = query.pierceAllWalls || projectiles.sight_clear(eye, pt);
                if (!vis) {
                    if (query.visCheck && !query.autoWall) continue;
                    if (query.autoWall) {
                        const ShotTarget single{bot.view.id, shapesSpan,
                                                bot.view.body->shape == BodyShape::humanoid};
                        const std::array<ShotTarget, 1> list{single};
                        const auto pellet = hitscan(projectiles, weapons, *weapon, eye, dir, list,
                                                    query.pierceAllWalls);
                        double dealt = 0.0;
                        if (pellet.first && pellet.first->actor == bot.view.id) {
                            dealt = std::max(dealt, pellet.first->damage);
                        }
                        for (const auto& add : pellet.additional) {
                            if (add.actor == bot.view.id) dealt = std::max(dealt, add.damage);
                        }
                        if (dealt < query.minDamage) continue;
                    }
                }
                const double score = query.targetMode == 1 ? dist
                    : query.targetMode == 2 ? totalHp : angDeg;
                if (score < bestScore) {
                    bestScore = score;
                    const double pitchRad = std::asin(std::clamp(camDir.y, -1.0, 1.0));
                    const double yawRad = std::atan2(-camDir.x, -camDir.z);
                    best = AimTargetResult{bot.view.id, pt, yawRad, pitchRad, angDeg, dist, vis};
                }
                break;
            }
        }
        return best;
    }

    void step(const DrillInput& input)
    {
        if (result.complete) {
            return;
        }
        ++tick;
        if (input.assist.pauseTimer || networkMode || botMatchCfg.enabled) {
            timerPaused = true;
            assistPausedByCheat = true;
        } else if (assistPausedByCheat) {
            timerPaused = false;
            assistPausedByCheat = false;
        }
        assistHitboxScale = input.assist.hitboxScale;
        assistDamageMult = input.assist.damageMultiplier;
        assistPierceAllWalls = input.assist.pierceAllWalls;
        assistBacktrack = input.assist.backtrack;
        assistBacktrackMs = input.assist.backtrackMs;
        if (input.assist.unlimitedAbilities && ability.enabled) {
            ability.cloudburst.charges = std::max(ability.cloudburst.charges, 2);
            ability.tailwindCharges = std::max(ability.tailwindCharges, 1);
            ability.updraftCharges = std::max(ability.updraftCharges, 2);
            if (ability.bladestormActive) ability.blades = std::max(ability.blades, 5);
            ability.headhunterAmmo = std::max(ability.headhunterAmmo, 8);
            ability.tourdeforceAmmo = std::max(ability.tourdeforceAmmo, 5);
            ability.reCharges = std::max(ability.reCharges, 2);
            ability.isoCharges = std::max(ability.isoCharges, 1);
            ability.rzCharges = std::max(ability.rzCharges, 2);
        }
        const auto& scene = drill.doc.rules;
        const bool movable = scene.playerMovable;
        update_weapon_zoom(gun, *weapon, input.zoom);
        auto move = input.movement;
        if (!movable) {
            move = {};
            move.view = input.movement.view;
        }
        abilityEvents.clear();
        botSounds.clear();
        abilityEvents.insert(abilityEvents.end(), pendingAbilityEvents.begin(),
                             pendingAbilityEvents.end());
        pendingAbilityEvents.clear();
        if (input.weaponSelect) {
            end_ability_weapon();
        }
        const bool bmEliminated = botMatchCfg.enabled
            && (botMatchCfg.mode == 0 || botMatchCfg.mode == 3) && health <= 0.0;
        const bool localDead = (networkMode && pvpDead) || bmEliminated;

        AbilityInput actions;
        actions.cPressed = !localDead && input.ability1;
        actions.qPressed = !localDead && input.ability2;
        actions.ePressed = !localDead && input.ability3;
        actions.xPressed = !localDead && input.ultimate;
        actions.alternatePressed = !localDead && input.alternate;
        actions.alternateHeld = !localDead && input.alternate;
        actions.glideHeld = !localDead && input.glide;
        actions.weaponKeyPressed = !localDead && input.weaponSelect;
        actions.fireHeld = !localDead && input.fire;
        const bool previousGrounded = player.grounded;
        // port: app/site/next/js/CnrSARj_.js (air-tracking-v2 jump pads) @91eb5be
        if (movable && player.grounded) {
            if (const auto it = scene.extras.find("jumpPads");
                it != scene.extras.end() && it->is_array()) {
                for (const auto& p : *it) {
                    const double px = p.value("x", 0.0);
                    const double py = p.value("y", 0.0);
                    const double pz = p.value("z", 0.0);
                    const double pr = p.value("r", 0.0);
                    if (std::hypot(player.position.x - px, player.position.z - pz) < pr
                        && player.position.y < py + 0.4) {
                        const double vx = player.velocity.x;
                        const double vz = player.velocity.z;
                        const double s = std::hypot(vx, vz);
                        const double push = p.value("push", 0.0);
                        const double k = s > 0.5 ? push / s : 0.0;
                        player.velocity.x = vx + vx * k;
                        player.velocity.y = p.value("vy", 0.0);
                        player.velocity.z = vz + vz * k;
                        player.grounded = false;
                        break;
                    }
                }
            }
        }
        // port: app/site/next/js/CnrSARj_.js (__aimGlideFloor) @f74986c
        // The ray runs only while glide is held, the player is airborne and falling. On the
        // first tick after walking off a ledge the vertical velocity is exactly 0, so the
        // distance is unlimited that tick.
        const bool glideFloorRay = actions.glideHeld && !player.grounded
            && player.velocity.y < 0;
        AbilityStep abilityStep;
        ability.reHealth = health;
        std::optional<RazeMoveMods> razeMods;
        if (ability.enabled && ability.agent == AgentId::reyna) {
            const Vec3 preEye = movement.interpolate(player, player, 1).eye;
            step_reyna(ability, abilityRules, tick, actions.qPressed, actions.ePressed, preEye,
                       [this](Vec3 a, Vec3 b) { return projectiles.sight_clear(a, b); },
                       health, abilityStep.events);
            if (pendingEquip && !reyna_hands_busy(ability, tick)
                && ability.reDismissUntil != tick) {
                const auto prevReady = gun.equipReadyTick;
                const bool silentReequip = ability.reEquipFastAt == tick;
                auto req = std::move(*pendingEquip);
                pendingEquip.reset();
                equip(req.id, req.state, req.readySeconds);
                if (silentReequip) {
                    gun.equipReadyTick = prevReady;
                }
            }
            const auto mod = reyna_movement(ability, abilityRules, tick);
            abilityStep.runSpeedMultiplier = mod.speed;
            // reyna-dismiss-web-move-v1: web "game" movement uses only the speed (via gunM).
            abilityStep.blockFire = reyna_fire_blocked(ability, abilityRules, tick);
        } else if (ability.enabled && ability.agent == AgentId::raze) {
            player.view = move.view;
            if (actions.weaponKeyPressed) {
                (void)raze_holster(ability);
            }
            const Vec3 preEye = movement.interpolate(player, player, 1).eye;
            const auto rayFn = [this](Vec3 from, Vec3 dir, double len) -> std::optional<RazeRayHit> {
                for (const auto& c : projectiles.crossings(from, dir, len)) {
                    if (c.entering && c.surface != ShotSurface::ignored && c.surface != ShotSurface::free) {
                        return RazeRayHit{c.distance, c.normal};
                    }
                }
                return std::nullopt;
            };
            const auto hurtFn = [this](Vec3 from, double radius, double inner, double maxDmg, double minDmg) {
                for (auto& bot : actors) {
                    if (!bot.view.alive || bot.view.ccDismiss) continue;
                    const Vec3 feet = bot.view.position + bot.view.offset;
                    const double seg = abilityRules.raze.capsuleHalf - abilityRules.raze.capsuleRadius;
                    const double cy = feet.y + abilityRules.raze.capsuleHalf;
                    const double dy = std::max(0.0, std::abs(from.y - cy) - seg);
                    const double d = std::max(0.0, std::hypot(from.x - feet.x, dy, from.z - feet.z)
                                                   - abilityRules.raze.capsuleRadius);
                    if (d > radius) continue;
                    const double u = radius > inner ? std::clamp((d - inner) / (radius - inner), 0.0, 1.0) : 0.0;
                    const double dmg = maxDmg + (minDmg - maxDmg) * u;
                    if (dmg <= 0) continue;
                    if (bot.view.isoShield) {
                        bot.view.isoShield = false;
                        if (const auto cc = copycats.find(bot.view.id); cc != copycats.end()) {
                            cc->second.isoShield = false;
                        }
                        continue;
                    }
                    bot.view.health -= dmg;
                    if (bot.view.health <= 0) {
                        killed(bot);
                    }
                }
            };
            step_raze(ability, abilityRules, tick, actions.qPressed, actions.xPressed,
                      actions.fireHeld, scene.limitedAmmo.value_or(false), player, preEye,
                      rayFn, hurtFn, abilityStep.events);
            razeMods = raze_mods(ability, abilityRules, tick);
            abilityStep.blockFire = raze_hands_busy(ability, abilityRules, tick);
            if (abilityStep.blockFire && weapon->runSpeed > 0) {
                abilityStep.runSpeedOverride = abilityRules.raze.runSpeed;
            }
        } else if (ability.enabled && ability.agent == AgentId::cypher) {
            if (!input.fire) cypherWaitFireRelease = false;
            if (actions.cPressed || actions.ePressed) cypherFireBuffered = false;
            const bool fireEdge = input.fire && !cypherPrevFire;
            if (fireEdge && ability.cyEquipping != 0) cypherFireBuffered = true;
            if (!input.fire && ability.cyEquipping == 0) cypherFireBuffered = false;
            const bool fireForCypher = ability.cyEquipping != 0
                ? (fireEdge || input.fire || cypherFireBuffered)
                : fireEdge;
            const bool usePressed = input.use && !cypherPrevUse;
            cypherPrevFire = input.fire;
            cypherPrevUse = input.use;
            const int prevEquipping = ability.cyEquipping;
            const ViewAngles rawView = move.view;
            if (ability.cyCamPossessed) {
                if (cypherWasCamPossessed) {
                    const double dyaw = std::remainder(rawView.yaw - cypherPrevView.yaw, 2.0 * std::numbers::pi);
                    const double dpitch = rawView.pitch - cypherPrevView.pitch;
                    const double maxYaw = 85.0 * std::numbers::pi / 180.0;
                    const double maxPitch = 80.0 * std::numbers::pi / 180.0;
                    double relYaw = std::remainder(ability.cyCam.yaw + dyaw - ability.cyCam.baseYaw, 2.0 * std::numbers::pi);
                    relYaw = std::clamp(relYaw, -maxYaw, maxYaw);
                    ability.cyCam.yaw = ability.cyCam.baseYaw + relYaw;
                    ability.cyCam.pitch = std::clamp(ability.cyCam.pitch + dpitch, -maxPitch, maxPitch);
                }
                move.view = player.view;
                move.forward = 0;
                move.strafe = 0;
                move.jump = false;
                move.crouch = false;
            }
            cypherPrevView = rawView;
            player.view = move.view;
            const Vec3 preEye = movement.interpolate(player, player, 1).eye;
            cypherBots.clear();
            for (const auto& bot : actors) {
                if (!bot.view.alive || !bot.view.visible || bot.view.ccDismiss) continue;
                const double rawH = bot.view.body ? bot.view.body->bodyHeight.value_or(0.0) : 0.0;
                const double rawR = bot.view.body ? bot.view.body->radius.value_or(0.0) : 0.0;
                const double h = (rawH > 0.2 ? rawH : 1.8) * bot.view.scale;
                const double r = (rawR > 0.05 ? rawR : 0.42) * bot.view.scale;
                cypherBots.push_back({bot.view.id, bot.view.position + bot.view.offset, h, r});
            }
            step_cypher(ability, abilityRules, tick, actions.cPressed, actions.qPressed, actions.ePressed,
                        fireForCypher, usePressed, actions.weaponKeyPressed, preEye, move.view,
                        projectiles, cypherBots, cypherEffects, abilityStep.events);
            cypherWasCamPossessed = ability.cyCamPossessed;
            if (prevEquipping != 0 && ability.cyEquipping == 0) {
                cypherFireBuffered = false;
                if (input.fire) cypherWaitFireRelease = true;
            }
            for (const auto& ef : cypherEffects) {
                for (auto& bot : actors) {
                    if (bot.view.id != ef.botId || !bot.view.alive) continue;
                    if (ef.damage > 0.0) {
                        bot.view.health -= ef.damage;
                        if (bot.view.health <= 0.0) {
                            killed(bot);
                        }
                    }
                    // cypher-trap-stun-v1: the tether holds the bot in place, the zap also stops its fire.
                    if (ef.speedMultiplier < 1.0 || ef.concussed) {
                        bot.cypherHoldTick = tick;
                        bot.cypherDazed = ef.concussed;
                    }
                    if (ef.pullTo) {
                        const Vec3 to = *ef.pullTo - bot.view.position;
                        const double len = std::hypot(to.x, to.z);
                        if (len > 1e-4) {
                            const double stepPull = std::min(len, 8.0 * tick_seconds);
                            bot.view.position.x += (to.x / len) * stepPull;
                            bot.view.position.z += (to.z / len) * stepPull;
                        }
                    }
                }
            }
            abilityStep.blockFire = cypher_hands_busy(ability, tick) || cypherWaitFireRelease;
        } else {
            abilityStep = ability_before_movement(ability, abilityRules, tick, actions, move,
                player, previousGrounded, player.hitWall, player.wallNormal,
                glideFloorRay ? floor_distance() : std::numeric_limits<double>::infinity(),
                weapon->runSpeed);
        }
        apply_ability_weapon(abilityStep.weapon);
        for (const auto& event : abilityStep.events) {
            abilityEvents.push_back(event);
        }
        csPlayerDefusing = false;
        csPlayerPlanting = false;
        if (botMatchStatus.active && health > 0.0 && !localDead) {
            if (botMatchStatus.spikeDropped && (botMatchCfg.mode == 0 || botMatchCfg.mode == 3) && !botMatchStatus.spikePlanted) {
                const double dPick = std::hypot(player.position.x - botMatchStatus.spikePos.x,
                                                player.position.z - botMatchStatus.spikePos.z);
                if (dPick <= 2.2 && std::abs(player.position.y - botMatchStatus.spikePos.y) <= 2.2) {
                    botMatchStatus.spikeDropped = false;
                    botMatchStatus.carrierBotId = 1u;
                    botMatchStatus.spikePos = player.position;
                }
            }
            const bool inDefuseRange = botMatchStatus.spikePlanted
                && std::hypot(player.position.x - botMatchStatus.spikePos.x,
                              player.position.z - botMatchStatus.spikePos.z) <= 2.8
                && std::abs(player.position.y - botMatchStatus.spikePos.y) <= 2.5;
            if (inDefuseRange && (input.assist.defuseHeld || input.useHeld || input.use)) {
                csPlayerDefusing = true;
            } else if ((botMatchCfg.mode == 0 || botMatchCfg.mode == 3) && botMatchStatus.roundPhase == 0
                && !botMatchStatus.spikePlanted && (input.assist.defuseHeld || input.useHeld || input.use)
                && (botMatchStatus.carrierBotId == 0 || botMatchStatus.carrierBotId == 1u)) {
                const bool inAnySite = in_cs_plant_zone('A', player.position)
                    || in_cs_plant_zone('B', player.position)
                    || (botMatchStatus.hasSiteC && in_cs_plant_zone('C', player.position));
                if (inAnySite) csPlayerPlanting = true;
            }
        }
        if (csPlayerDefusing || csPlayerPlanting) {
            move.crouch = true;
            move.forward = 0.0;
            move.strafe = 0.0;
            move.jump = false;
            abilityStep.blockFire = true;
            abilityStep.blockAlternate = true;
        }
        if (abilityStep.forceCrouch) {
            move.crouch = true;
        }
        if (abilityStep.blockJump) {
            move.jump = false;
        }
        if (localDead) {
            move.forward = 0.0;
            move.strafe = 0.0;
            move.jump = false;
            move.crouch = false;
            move.walk = false;
        }
        if (!localDead && input.assist.bhop && input.jumpHeld && player.grounded && !abilityStep.blockJump) {
            move.jump = true;
        }
        if (!localDead && input.assist.autoStrafe > 0 && !player.grounded && movable && !abilityStep.forceSlide) {
            const double vx = player.velocity.x;
            const double vz = player.velocity.z;
            const double hspeed = std::hypot(vx, vz);
            const double moveMag = std::hypot(move.forward, move.strafe);
            if (hspeed > 0.25 && (moveMag > 0.01 || input.assist.autoStrafe >= 2)) {
                double desX = -std::sin(move.view.yaw);
                double desZ = -std::cos(move.view.yaw);
                if (moveMag > 0.01) {
                    const double f = move.forward / moveMag;
                    const double r = move.strafe / moveMag;
                    const double sn = std::sin(move.view.yaw);
                    const double cs = std::cos(move.view.yaw);
                    desX = cs * r - sn * f;
                    desZ = -sn * r - cs * f;
                }
                const double velAng = std::atan2(vz, vx);
                const double desAng = std::atan2(desZ, desX);
                const double diff = std::remainder(desAng - velAng, 2.0 * std::numbers::pi);
                const double side = std::abs(diff) > 0.08 ? (diff > 0.0 ? 1.0 : -1.0)
                                                          : (((tick / 6) % 2 == 0) ? 1.0 : -1.0);
                const double airLimit = 0.75 * std::max(1.0, input.assist.speedMultiplier);
                const double optOffset = hspeed > airLimit * 0.8
                    ? std::acos(std::clamp((airLimit * 0.5) / hspeed, 0.0, 0.92))
                    : std::clamp(std::abs(diff), 0.35, 1.35);
                const double steer = std::max(optOffset, std::min(std::abs(diff), 1.48));
                const double wishAng = velAng + side * steer;
                const double wx = std::cos(wishAng);
                const double wz = std::sin(wishAng);
                const double cs = std::cos(move.view.yaw);
                const double sn = std::sin(move.view.yaw);
                move.strafe = cs * wx - sn * wz;
                move.forward = -sn * wx - cs * wz;
            }
        }
        if (!localDead && input.assist.autoStop && input.assist.autoFire && weapon->canFire &&
            gun.reloadEndTick == 0 && tick >= gun.equipReadyTick && !abilityStep.blockFire && !noGun()) {
            const AimTargetQuery q{input.assist.targetMode, input.assist.hitboxMode,
                                   input.assist.fovDegrees, input.assist.visCheck,
                                   input.assist.autoWall, input.assist.minDamage,
                                   input.assist.multipointHead, input.assist.baimLowHp,
                                   input.assist.baimHpThreshold};
            if (best_aim_target(q, move.view)) {
                move.forward = 0.0;
                move.strafe = 0.0;
                if (player.grounded) {
                    player.velocity.x *= 0.1;
                    player.velocity.z *= 0.1;
                }
            }
        }
        if (input.assist.fakeDuck) {
            move.crouch = ((tick / 14) % 2) == 0;
        }
        if (input.assist.slowWalk) {
            move.walk = true;
        }
        moveCrouch = move.crouch;
        moveWalk = move.walk;
        MovementModifiers modifiers{weapon->runSpeed, weapon_movement_ratio(gun, *weapon)};
        if (input.assist.slowWalk) {
            modifiers.weaponRunSpeed *= std::clamp(input.assist.slowWalkSpeed, 0.1, 1.0);
        }
        modifiers.speedMultiplier = std::max(1.0, input.assist.speedMultiplier);
        modifiers.noHitSlow = input.assist.noHitSlow;
        modifiers.noLandSlow = input.assist.noLandSlow;
        modifiers.fastStop = input.assist.fastStop;
        modifiers.omniSprint = input.assist.omniSprint;
        modifiers.gravityScale = abilityStep.gravityScale;
        if (abilityStep.runSpeedOverride > 0) {
            modifiers.weaponRunSpeed = abilityStep.runSpeedOverride;
        }
        modifiers.weaponRunSpeed *= abilityStep.runSpeedMultiplier;
        modifiers.accelMultiplier = abilityStep.accelMultiplier;
        if (razeMods) {
            modifiers.accelMultiplier *= razeMods->accel;
            modifiers.frictionMultiplier = razeMods->friction;
            modifiers.brakingMultiplier = razeMods->braking;
            modifiers.aboveMaxDecayOverride = razeMods->decay;
        }
        modifiers.forceVelocity = abilityStep.forceSlide;
        modifiers.glide = abilityStep.glide;
        // port: CnrSARj_.js:47 (bot-collision-v1) @91eb5be.
        blockers.clear();
        for (const auto& actor : actors) {
            const auto& bot = actor.view;
            if (bot.alive && bot.visible && bot.body && bot.body->shape == BodyShape::humanoid) {
                blockers.push_back({bot.position + bot.offset, bot.scale});
            }
        }
        modifiers.blockers = blockers;
        // player-ropes-v1: on a rope the ride replaces the movement step (web TP before the mover).
        if (!step_rope(move, input.use, movable)) {
            movement.step(player, move, collision, modifiers);
        }
        
        // port: app/site/next/js/CnrSARj_.js (beautified 10038-10220) @f74986c
        // Record position history for move-dodge system.
        if (moveDodgeRules.enabled) {
            aim_pos_hist(moveDodgeState, player.position, static_cast<double>(tick), 
                         static_cast<int>(move.strafe), moveDodgeRules);
        }
        
        ability_after_movement(ability, abilityRules, tick, actions, player, player.hitWall,
                               player.wallNormal, abilityEvents);
        if (player.inKillVolume) {
            result.fell = true;
            if (scene.playerDeath == "endRound") {
                result.playerDied = result.complete = true;
            } else {
                respawn_player();
            }
        }
        const auto eye = movement.interpolate(player, player, 1).eye;
        // upstream-pick-a89394b: Jett Cloudburst (C).
        if (ability.enabled && ability.agent == AgentId::jett) {
            const auto& cb = abilityRules.jett.cloudburst;
            const auto sceneJett = scene.extras.value("jett", nlohmann::json::object());
            const bool defaultCloudburst = scene.playerMovable && scene.weapon != "melee";
            if (sceneJett.is_object() ? sceneJett.value("cloudburst", defaultCloudburst)
                                      : defaultCloudburst) {
                const int previousPhase = ability.cloudburst.phase;
                const ViewAngles cloudAim{player.view.yaw + gun.shotRecoil.yaw,
                                          player.view.pitch + gun.shotRecoil.pitch};
                step_cloudburst(ability.cloudburst, cb, abilityRules.jett.unlimited, tick,
                                input.ability1, input.ability1Held, eye, cloudAim,
                                tuning.gravity, projectiles);
                if (previousPhase == 0 && ability.cloudburst.phase == 1) {
                    abilityEvents.push_back({AbilityEventType::accepted, AbilitySlot::c, 0,
                                             "cloudburst"});
                }
                if (previousPhase == 2 && ability.cloudburst.phase == 0) {
                    abilityEvents.push_back({AbilityEventType::end, AbilitySlot::c, 0,
                                             "cloudburst"});
                }
                abilityStep.blockFire |= (tick < ability.cloudburst.blockUntil
                    || ability.cloudburst.phase == 1
                    || (ability.cloudburst.phase == 2 && ability.cloudburst.bending));
            }
        }
        propSmokes.resize(sceneSmokeCount);
        const auto& cb = abilityRules.jett.cloudburst;
        for (const auto& zone : ability.cloudburst.zones) {
            if (zone.bornTick < 0 || tick - zone.bornTick >= cb.lifeTicks) continue;
            propSmokes.push_back({zone.position, zone.bornTick,
                {cb.expandTicks, cb.lifeTicks, 0, cb.telegraphTicks, cb.radius, true,
                 cb.expandCurve, cb.contractCurve}});
        }
        // cage-blocks-sight-v1 (18 Dec 2026, user): bots saw and shot the player through an active Cyber Cage.
        // Like VALORANT, the cage now blocks sight both ways, as a smoke cylinder of the cage's size that rises
        // over the deploy time and drops over the contract time (same timing as abilities.cpp step 6).
        const auto& cyr = abilityRules.cypher;
        const auto secs = [](double s) { return static_cast<std::int64_t>(std::llround(s / tick_seconds)); };
        for (const auto& cage : ability.cyCages) {
            if (!cage.activated || cage.activateTick < 0) continue;
            const std::int64_t deploy = secs(cyr.cageDeploySeconds);
            propSmokes.push_back({cage.position - Vec3{0, 0.25, 0}, cage.activateTick,
                {deploy, deploy + secs(cyr.cageSustainSeconds), secs(cyr.cageContractSeconds), 0,
                 cyr.cageRadius, false, {{0.0, 0.0}, {1.0, 1.0}}, {{0.0, 1.0}, {1.0, 0.0}},
                 true, cyr.cageHeight + 0.25}});
        }
        const bool hasSmokes = botSmokes || propSmokes.size() > sceneSmokeCount;
        mirrorHistory.write(player, tick);
        const bool holdWaiting = step_hold_dot(eye);
        const double drillElapsed = holdDot
            ? static_cast<double>(tick - holdDot->off) * tick_seconds
            : tick * tick_seconds;
        Frame frame{tick, drillElapsed, eye, tuning, collision,
                    projectiles, botGround, weapons, {}, hasSmokes, propSmokes,
                    &mirrorHistory, player.view.yaw, &hunterState};
        frame.faceAlways = noGun();
        frame.playerPitch = player.view.pitch;
        frame.bodies = &bodies;

        spawns.clear();
        enemyShots.clear();
        hits.clear();
        meleeHits.clear();
        tickKills.clear();
        flashes.clear();
        flashThrows.clear();
        resolved.pellets.clear();
        if (networkMode && !pvpDead && pvpSpawnProtectRemaining > 0.0) {
            pvpSpawnProtectRemaining = std::max(0.0, pvpSpawnProtectRemaining - tick_seconds);
        }
        if ((networkMode && pvpDead) || (botMatchCfg.enabled && !networkMode && pvpDead)) {
            move = {};
            move.view = input.movement.view;
            pvpRespawnSeconds = std::max(0.0, pvpRespawnSeconds - tick_seconds);
            if (pvpRespawnSeconds <= 0.0) {
                if (botMatchCfg.enabled && !networkMode) {
                    const Vec3 resp = (botMatchCfg.mode == 2) ? csSites.atkMid : csSites.ctSpawn;
                    const double yaw = std::atan2(-(csSites.siteA.x - resp.x),
                                                  -(csSites.siteA.z - resp.z));
                    pvp_respawn_at(resp, yaw);
                    csHasPendingPlayerSpawn = true;
                    csPendingPlayerSpawn = resp;
                    csPendingPlayerYaw = yaw;
                } else if (hasCustomPvpSpawn) {
                    pvp_respawn_at(pvpRespawnPos, pvpRespawnYaw);
                } else {
                    const auto& sp = drill.doc.playerSpawn;
                    pvp_respawn_at(point(sp.position), sp.yaw);
                }
            }
        }
        if (botMatchCfg.enabled && !networkMode && (botMatchCfg.mode == 0 || botMatchCfg.mode == 3)
            && (botMatchStatus.roundPhase == 2 || botMatchStatus.roundPhase == 3) && health <= 0.0) {
            move = {};
            move.view = input.movement.view;
        }
        const bool suppressAi = (networkMode && networkHideAi) || botMatchCfg.enabled;
        if (!holdWaiting && !suppressAi) {
            step_auto_trades(frame);
            step_waves(frame);
            std::vector<std::string> armedWaves;
            if (waves && waves->live && !waves->over) {
                auto& entries = waves->entries;
                const auto alive = [&](std::string_view id) {
                    return std::ranges::any_of(actors, [&](const Bot& b) {
                        return b.view.alive && b.view.spawnerId == id;
                    });
                };
                for (auto& e : entries) {
                    if (!e.armed) continue;
                    const auto d = std::ranges::find(dispatchers, e.id, &Dispatcher::id);
                    if (d == dispatchers.end() || d->gate.afterKill.empty() || d->tradeDispatcher.empty()
                        || d->gate.killWait) continue;
                    const auto target = std::ranges::find(entries, d->tradeDispatcher, &WaveState::Entry::id);
                    if (target == entries.end() || target->armed || target->pending || alive(target->id)
                        || alive(e.id)) continue;
                    const bool unseenKill = std::ranges::any_of(actors, [&](const Bot& b) {
                        return b.killedTick > d->gate.killSeen && std::ranges::find(
                            d->gate.afterKill, b.view.templateId) != d->gate.afterKill.end();
                    });
                    if (!unseenKill) e.armed = false;
                }
                const bool pending = std::ranges::any_of(entries, [](const auto& e) { return e.pending; });
                const bool anyAlive = std::ranges::any_of(entries, [&](const auto& e) { return alive(e.id); });
                if (!pending && !anyAlive) {
                    Dispatcher* first = nullptr;
                    Dispatcher* fresh = nullptr;
                    bool stuck = true;
                    for (const auto& e : entries) {
                        if (!e.armed) continue;
                        const auto d = std::ranges::find(dispatchers, e.id, &Dispatcher::id);
                        if (d == dispatchers.end() || d->gate.afterKill.empty() || d->gate.killWait
                            || std::ranges::any_of(actors, [&](const Bot& b) {
                                return std::ranges::find(d->gate.afterKill, b.view.templateId)
                                    != d->gate.afterKill.end() && (b.view.alive || b.killedTick > d->gate.killSeen);
                            })) { stuck = false; break; }
                        if (!first) first = &*d;
                        if (!fresh && !e.came) fresh = &*d;
                    }
                    if (stuck && (fresh || first)) (fresh ? fresh : first)->gate.killWait = frame.elapsed;
                }
                for (const auto& e : entries) if (e.armed) armedWaves.push_back(e.id);
            }
            std::vector<int> emitted;
            emitted.reserve(dispatchers.size());
            for (const auto& d : dispatchers) emitted.push_back(d.emitted);
            spawn_bots(actors, spawners, dispatchers, lastId, spawns, frame, armedWaves);
            if (!safeSpawns.empty()) {
                for (const auto& sp : spawns) {
                    const auto it = std::ranges::find_if(actors, [&](const Bot& b) { return b.view.id == sp.id; });
                    if (it != actors.end()) apply_safe_spawn(*it, eye);
                }
            }
            if (waves && waves->live) {
                for (std::size_t i = 0; i < dispatchers.size(); ++i) {
                    if (!dispatchers[i].wave || dispatchers[i].emitted == emitted[i]) continue;
                    const auto e = std::ranges::find(waves->entries, dispatchers[i].id, &WaveState::Entry::id);
                    if (e != waves->entries.end()) {
                        e->came = true;
                        if (--e->left <= 0) e->armed = false;
                    }
                }
            }
        }
        if (botMatchCfg.enabled && !networkMode) {
            step_bot_match_pre(frame, input, eye);
        }
        if (suppressAi) {
            for (auto& bot : actors) {
                const bool keepCs = botMatchCfg.enabled && !networkMode && is_cs_bot(bot.view.id);
                if (!is_net_peer_id(bot.view.id) && !keepCs) {
                    bot.view.alive = bot.view.visible = false;
                }
            }
        }
        frame.actors = actors;
        if (input.fire || input.alternate) snapshot_presented();
        if (!input.assist.freezeBots) {
            for (auto& bot : actors) {
                if (is_net_peer_id(bot.view.id) || is_cs_bot(bot.view.id)) continue;
                if (suppressAi) {
                    bot.view.alive = bot.view.visible = false;
                    continue;
                }
                update_bot(bot, frame);
            }
            if (!suppressAi) {
                step_copycats(frame);
                step_raze_intercept(eye);
                step_iso_duel();
            }
        }
        step_drop_blocks();
        resolve_flashes(frame, eye, projectiles);
        if (input.assist.backtrack) {
            DrillBodies::Shapes btBuf{};
            for (const auto& bot : actors) {
                if (!bot.view.alive || !bot.view.visible || !bot.view.body) continue;
                const auto pose = bot_pose(bot.view);
                const auto placed = bodies.place(*bot.view.body, pose, btBuf);
                const Vec3 headPt = bot.view.body->shape == BodyShape::sphere
                    ? pose.position
                    : (placed.size() > 12 ? placed[12].center : pose.position + Vec3{0.0, 1.55 * bot.view.scale, 0.0});
                auto& hist = botHistory[bot.view.id];
                hist.push_back({tick, bot.view.bornTick, pose, headPt});
                if (hist.size() > 52) hist.pop_front();
            }
        } else if (!botHistory.empty()) {
            botHistory.clear();
        }
        // port: app/site/next/js/CnrSARj_.js leave-after-v1 @91eb5be, after flash resolution
        // and before the expired events.
        for (auto& bot : actors) {
            const bool timed_out = bot.actor->leaveAfter && *bot.actor->leaveAfter > 0.0
                && (frame.tick - static_cast<std::int64_t>(bot.view.bornTick)) * tick_seconds
                    >= *bot.actor->leaveAfter - 1e-9;
            const bool left_early = bot.leaveAt >= 0.0 && frame.elapsed >= bot.leaveAt - 1e-9;
            if (bot.view.alive && (timed_out || left_early)) {
                bot.view.alive = bot.view.visible = false;
                bot.expiredTick = frame.tick;
                bot.leaveAt = -1;
            }
            expired += bot.expiredTick == tick;
        }
        for (const auto& bot : actors) {
            // agent-flash-v1: keep the shot while its effects play (web keeps the cross shot until
            // the next throw; the longest system, brc.action, lasts 2.5 s after the pop).
            const auto& throw_ = bot.flashThrow;
            if (throw_.active && std::max(throw_.detonateAt, throw_.endAt) + 3 > frame.elapsed) {
                DrillFlashThrow t{bot.view.id, throw_.origin, throw_.target, throw_.thrownAt,
                                  throw_.detonateAt, throw_.yaw, throw_.scale, throw_.right,
                                  throw_.agent};
                t.boom = throw_.boom;
                t.teleAt = throw_.teleAt;
                t.endAt = throw_.endAt;
                t.normal = throw_.normal;
                t.swing = throw_.swing;
                t.hasRebound = throw_.hasRebound;
                t.rebound = throw_.rebound;
                t.fizzle = throw_.fizzle;
                t.brokenAt = throw_.brokenAt;
                t.kUnder = throw_.kUnder;
                t.kBounce = throw_.kBounce;
                t.kpath = throw_.kpath;
                t.flashed = throw_.flashed;
                flashThrows.push_back(std::move(t));
            }
        }

        const bool blockAllWeaponFire = localDead || abilityStep.blockFire || csPlayerDefusing || csPlayerPlanting;
        WeaponInput fire;
        fire.meleeSwingCount = input.meleeSwingCount;
        fire.fire = !blockAllWeaponFire && input.fire;
        fire.reload = !localDead && !csPlayerDefusing && !csPlayerPlanting && input.reload;
        fire.alternate = !blockAllWeaponFire && input.alternate && !abilityStep.blockAlternate;
        fire.inspect = !blockAllWeaponFire && input.inspect;
        fire.inspectHeld = !localDead && input.inspectHeld;
        fire.naruKami = !localDead && input.naruKami;
        fire.kuronamiMelee = !localDead && input.kuronamiMelee;
        fire.holdFire = scene.fireMode == "hold";
        fire.limitedAmmo = !input.assist.infiniteAmmo &&
            (scene.limitedAmmo.value_or(false)
             || input.assist.forceLimitedAmmo
             || botMatchCfg.enabled
             || networkMode
             || (abilityWeaponActive && abilityWeaponId == abilityRules.jett.bladestormWeapon));
        fire.movable = movable;
        fire.blocked = abilityStep.blockFire || csPlayerDefusing || csPlayerPlanting;
        fire.crouchHeld = move.crouch;
        if (player.hitSlowType >= 0) { // player-hit-slow-v1: gun error while slowed.
            fire.taggedStance = player.hitSlowStance;
            fire.taggedSpeed = player.hitSlowSpeed;
        }
        // bot-tracking-nogun-v1 (CnrSARj_.js GD = !trackNoFire && canFire): no gun at all, so no
        // shot, recoil, sound, tracer, reload or inspect. Holding fire still scores the tracking.
        if (noGun()) {
            fire.fire = false;
            fire.alternate = false;
            fire.inspect = false;
            fire.reload = false;
        }
        // fire-window-v1 (port: CnrSARj_.js rules.fireWindowSec): the gun does not fire once you
        // have stood still that long (the web plays a jam click; no shot, no ammo, no recoil).
        if (const auto it = scene.extras.find("fireWindowSec"); it != scene.extras.end() && it->is_number()
            && static_cast<double>(player.stationaryTicks) * tick_seconds >= it->get<double>()) {
            fire.fire = false;
            fire.alternate = false;
        }
        std::optional<AimTargetResult> assistTarget;
        if (!localDead && (input.assist.silentAim || input.assist.autoFire || input.assist.autoScope)) {
            const AimTargetQuery q{input.assist.targetMode, input.assist.hitboxMode,
                                   input.assist.fovDegrees, input.assist.visCheck,
                                   input.assist.autoWall, input.assist.minDamage,
                                   input.assist.multipointHead, input.assist.baimLowHp,
                                   input.assist.baimHpThreshold, input.assist.pierceAllWalls};
            assistTarget = best_aim_target(q, player.view);
        }
        if (input.assist.instantEquip) {
            gun.equipReadyTick = std::min(gun.equipReadyTick, tick);
            gun.zoomUnlockTick = 0;
        }
        if (input.assist.infiniteAmmo && weapon->magazineSize > 0) {
            gun.magazine = weapon->magazineSize;
            gun.reloadEndTick = 0;
            gun.reloadRoundEndTick = 0;
        }
        if (!localDead && input.assist.autoScope && assistTarget && !weapon->levels.empty() && gun.zoomLevel == 0 &&
            (weapon->id == "marshal" || weapon->id == "outlaw" ||
             weapon->id == "operator" || weapon->id == "tourdeforce")) {
            update_weapon_zoom(gun, *weapon, 1);
        }
        if (!blockAllWeaponFire && input.assist.autoFire && assistTarget && weapon->canFire && gun.reloadEndTick == 0 &&
            tick >= gun.equipReadyTick && !noGun()) {
            fire.fire = true;
            fire.ignoreSemiAutoDelay = true;
            gun.firedThisPress = false;
        } else if (!blockAllWeaponFire && input.assist.triggerbot && !fire.fire && weapon->canFire &&
                   gun.reloadEndTick == 0 && tick >= gun.equipReadyTick && !noGun()) {
            make_targets();
            ViewAngles trigBase = player.view;
            if (input.assist.hasTpAimPoint) {
                const Vec3 td = input.assist.tpAimPoint - eye;
                const double tlen = glm::length(td);
                if (tlen > 1e-4) {
                    const Vec3 u = td / tlen;
                    trigBase.yaw = std::atan2(-u.x, -u.z);
                    trigBase.pitch = std::asin(std::clamp(u.y, -1.0, 1.0));
                }
            }
            const ViewAngles trigView{
                trigBase.yaw + (input.assist.noRecoil ? 0.0 : gun.shotRecoil.yaw),
                trigBase.pitch + (input.assist.noRecoil ? 0.0 : gun.shotRecoil.pitch)};
            const auto trigDir = direction(trigView);
            const auto wallHit = input.assist.pierceAllWalls
                ? std::nullopt : projectiles.first_sight_hit(eye, trigDir, 200.0);
            const double wallDist = wallHit ? wallHit->distance : std::numeric_limits<double>::infinity();
            double bestDist = wallDist;
            std::optional<HitZone> hitZone;
            for (const auto& t : targets) {
                for (const auto& s : t.shapes) {
                    if (const auto d = ray_hit_shape(eye, trigDir, s); d && *d < bestDist) {
                        bestDist = *d;
                        hitZone = s.zone;
                    }
                }
            }
            if (hitZone && (!input.assist.triggerHeadOnly || *hitZone == HitZone::head)) {
                fire.fire = true;
                fire.ignoreSemiAutoDelay = true;
                gun.firedThisPress = false;
            }
        }
        fire.noRecoil = input.assist.noRecoil;
        fire.noSpread = input.assist.noSpread;
        fire.fireRateScale = input.assist.rapidFire ? std::max(1.0, input.assist.fireRateScale) : 1.0;
        fire.ignoreSemiAutoDelay |= input.assist.rapidFire;
        const ViewAngles savedView = player.view;
        const bool applySilent = input.assist.silentAim && assistTarget && (fire.fire || tracking);
        bool applyTpConverge = false;
        if (applySilent) {
            player.view.yaw = assistTarget->yawRad - (fire.noRecoil ? 0.0 : gun.shotRecoil.yaw);
            player.view.pitch = std::clamp(
                assistTarget->pitchRad - (fire.noRecoil ? 0.0 : gun.shotRecoil.pitch),
                -std::numbers::pi * 0.495, std::numbers::pi * 0.495);
        } else if (input.assist.hasTpAimPoint && (fire.fire || tracking)) {
            const Vec3 td = input.assist.tpAimPoint - eye;
            const double tlen = glm::length(td);
            if (tlen > 1e-4) {
                const Vec3 u = td / tlen;
                const double yawTp = std::atan2(-u.x, -u.z);
                const double pitchTp = std::asin(std::clamp(u.y, -1.0, 1.0));
                player.view.yaw = yawTp - (fire.noRecoil ? 0.0 : gun.shotRecoil.yaw);
                player.view.pitch = std::clamp(
                    pitchTp - (fire.noRecoil ? 0.0 : gun.shotRecoil.pitch),
                    -std::numbers::pi * 0.495, std::numbers::pi * 0.495);
                applyTpConverge = true;
            }
        } else if (input.assist.antiAimSim && !fire.fire) {
            player.view.yaw = input.assist.aaYawRad;
            player.view.pitch = std::clamp(input.assist.aaPitchRad,
                                           -std::numbers::pi * 0.495, std::numbers::pi * 0.495);
        }
        const auto killsBefore = result.kills;
        const auto shot = step_weapon(gun, *weapon, fire, player, eye, random);
        if (applySilent || applyTpConverge) {
            presentedTick = -1;
        }
        if ((tracking && input.fire) || shot) {
            make_targets();
        }
        trackOn.reset(); // bot-tracking-v1: which bot / part the crosshair holds this tick
        if (tracking && input.fire) {
            ++recorder.out.frames;
            const ViewAngles aim{player.view.yaw + gun.shotRecoil.yaw,
                                 player.view.pitch + gun.shotRecoil.pitch};
            const auto ray = direction(aim);
            double nearest = std::numeric_limits<double>::infinity();
            HitZone hitZone = HitZone::body;
            std::uint32_t hitId = 0;
            for (const auto& target : targets) {
                for (const auto& shape : target.shapes) {
                    const auto distance = ray_hit_shape(eye, ray, shape);
                    if (distance && *distance < nearest) {
                        nearest = *distance;
                        hitZone = shape.zone;
                        hitId = target.id;
                    }
                }
            }
            if (std::isfinite(nearest)) {
                trackOn = DrillRound::TrackOn{hitId, hitZone == HitZone::head};
                ++result.covered;
                if (trackingZones && hitZone == HitZone::head) {
                    ++result.coveredHead;
                }
                coverage += trackingZones && hitZone != HitZone::head ? trackingBody : 1.0;
                // track-nogun-v1 (16 Dec 2026): Studio "No gun" Damage: the held bot loses
                // rules.trackDamage HP per second (head x2 with Head counts double), then dies.
                if (noGun()) {
                    const double dps = drill.doc.rules.extras.value("trackDamage", 0.0);
                    const auto bot = std::ranges::find_if(actors, [&](const Bot& item) {
                        return item.view.id == hitId;
                    });
                    if (dps > 0 && bot != actors.end() && bot->view.alive) {
                        const double dealt = dps * tick_seconds
                            * (trackingZones && hitZone == HitZone::head ? 2.0 : 1.0);
                        bot->view.health -= dealt; // no DrillHit: the tracking blip is the feedback
                        if (bot->view.health <= 0) {
                            killed(*bot);
                        }
                    }
                }
            }
        }
        if (applySilent || applyTpConverge || (input.assist.antiAimSim && !fire.fire)) {
            player.view = savedView;
        }
        if (shot) {
            if (ability.bladestormActive) {
                // jett-ult-v1: port CnrSARj_.js YD (bsLastThrow, bsLastBurst).
                const int beforeBlades = ability.blades > 0
                    ? ability.blades : abilityRules.jett.bladestormKnives;
                ability.bladeThrowIndex = abilityRules.jett.unlimited
                    ? (ability.bladeThrowIndex % 5) + 1
                    : std::clamp(6 - beforeBlades, 1, 5);
                ability.bladeBurst = shot->knifeBurst;
                takeKnifeTick = static_cast<std::int64_t>(tick); // studio-take-native-v1
                takeKnifeBurst = shot->knifeBurst;
                takeKnifeBefore = beforeBlades;
            }
            hunterState.playerShotTick = tick;
            player_shot(*shot, false);
            if (input.assist.doubleTap && !noGun() && weapon->canFire &&
                (weapon->magazineSize == 0 || gun.magazine > 0)) {
                ViewAngles dtSaved = player.view;
                if (applySilent && assistTarget) {
                    player.view.yaw = assistTarget->yawRad;
                    player.view.pitch = std::clamp(assistTarget->pitchRad,
                                                   -std::numbers::pi * 0.495, std::numbers::pi * 0.495);
                } else if (applyTpConverge) {
                    const Vec3 td = input.assist.tpAimPoint - eye;
                    const double tlen = glm::length(td);
                    if (tlen > 1e-4) {
                        const Vec3 u = td / tlen;
                        player.view.yaw = std::atan2(-u.x, -u.z);
                        player.view.pitch = std::clamp(std::asin(std::clamp(u.y, -1.0, 1.0)),
                                                       -std::numbers::pi * 0.495, std::numbers::pi * 0.495);
                    }
                }
                const auto prevLastFireTick = gun.lastFireTick;
                const auto prevLastFireAt = gun.lastFireAt;
                gun.lastFireTick = std::numeric_limits<std::int64_t>::lowest() / 2;
                gun.lastFireAt = -1e15;
                gun.firedThisPress = false;
                WeaponInput dtFire = fire;
                dtFire.fire = true;
                dtFire.ignoreSemiAutoDelay = true;
                dtFire.noRecoil = true;
                if (const auto dtShot = step_weapon(gun, *weapon, dtFire, player, eye, random)) {
                    player_shot(*dtShot, true);
                } else {
                    gun.lastFireTick = prevLastFireTick;
                    gun.lastFireAt = prevLastFireAt;
                }
                player.view = dtSaved;
            }
        }
        if (!localDead && input.assist.knifeAura && tick - lastKnifeAuraTick >= 30) {
            Bot* auraTarget = nullptr;
            double bestD = 2.45;
            for (auto& bot : actors) {
                if (!bot.view.alive || !bot.view.visible || bot.view.ccDismiss) continue;
                const Vec3 bc = bot.view.position + bot.view.offset + Vec3{0.0, 1.0 * bot.view.scale, 0.0};
                const double d = glm::length(bc - eye);
                if (d < bestD && (input.assist.pierceAllWalls || projectiles.sight_clear(eye, bc))) {
                    bestD = d;
                    auraTarget = &bot;
                }
            }
            if (auraTarget) {
                lastKnifeAuraTick = tick;
                const double kDmg = 75.0 * std::clamp(assistDamageMult, 1.0, 20.0);
                if (networkMode && is_net_peer_id(auraTarget->view.id)) {
                    const std::size_t slotIdx = static_cast<std::size_t>(auraTarget->view.id - kNetPeerBotId);
                    if (slotIdx < kMaxNetPeers && netPeers[slotIdx].spawnProtected) {
                        hits.push_back({auraTarget->view.id, HitZone::body, 0.0});
                    } else {
                        hits.push_back({auraTarget->view.id, HitZone::body, kDmg});
                        const Vec3 tgtPos = auraTarget->view.position + Vec3{0.0, 1.0, 0.0};
                        const Vec3 diff = tgtPos - eye;
                        const double dl = std::max(1e-4, glm::length(diff));
                        std::string targetUid = (slotIdx < kMaxNetPeers) ? netPeers[slotIdx].userId : std::string{};
                        netHitsOut.push_back({++netShotSeq, auraTarget->view.id, std::move(targetUid),
                                              HitZone::body, kDmg, eye, diff / dl, tgtPos});
                        auraTarget->view.health -= kDmg;
                        if (auraTarget->view.health <= 0.0) {
                            killed(*auraTarget);
                        }
                    }
                } else {
                    hits.push_back({auraTarget->view.id, HitZone::body, kDmg});
                    auraTarget->view.health -= kDmg;
                    if (auraTarget->view.health <= 0.0) {
                        killed(*auraTarget);
                    }
                }
            }
        }
        if (abilityWeaponActive) {
            save_ability_ammo();
        }
        // port: app/site/next/js/CnrSARj_.js (YD, unlimited Blade Storm) @f74986c
        // Upstream forces jettRules unlimited, so every throw restores all five knives.
        if (ability.bladestormActive && abilityRules.jett.unlimited) {
            ability.blades = abilityRules.jett.bladestormKnives;
            gun.magazine = ability.blades;
        }
        const int tickKills = static_cast<int>(result.kills - killsBefore);
        if (tickKills > 0) {
            ability_on_kill(ability, abilityRules, tickKills, abilityEvents);
            if (ability.bladestormActive && shot && !shot->knifeBurst) {
                abilityEvents.push_back({AbilityEventType::refill, AbilitySlot::x,
                                         ability.blades, "kill"});
            }
        } else if (ability.bladestormActive && !abilityRules.jett.unlimited) {
            ability.blades = gun.magazine;
            if (ability.blades <= 0) {
                end_ability_weapon();
            }
        }
        if (ability.enabled && ability.agent == AgentId::iso) {
            std::vector<IsoShotRay> isoShots;
            if (shot && shot->pelletCount > 0) {
                IsoShotRay r;
                r.origin = shot->origin;
                r.direction = shot->pellets[0].direction;
                r.hitActor = !hits.empty();
                if (!r.hitActor) {
                    for (const auto& c : projectiles.crossings(r.origin, r.direction, 200.0)) {
                        if (c.entering && c.surface != ShotSurface::ignored && c.surface != ShotSurface::free) {
                            r.hasHitPoint = true;
                            r.hitPoint = r.origin + r.direction * c.distance;
                            break;
                        }
                    }
                }
                isoShots.push_back(r);
            }
            std::vector<IsoKillTarget> isoKills;
            for (const auto kid : this->tickKills) {
                if (const auto it = std::ranges::find_if(actors, [&](const Bot& b) { return b.view.id == kid; });
                    it != actors.end()) {
                    isoKills.push_back({kid, it->view.position + it->view.offset});
                }
            }
            const auto orbOnly = iso_after_tick(
                ability, abilityRules, tick, isoShots, isoKills, eye,
                [this](Vec3 a, Vec3 b) { return projectiles.sight_clear(a, b); },
                [this](Vec3 from, Vec3 dir, double len) -> std::optional<double> {
                    for (const auto& c : projectiles.crossings(from, dir, len)) {
                        if (c.entering && c.surface != ShotSurface::ignored && c.surface != ShotSurface::free) {
                            return c.distance;
                        }
                    }
                    return std::nullopt;
                },
                abilityEvents);
            if (!orbOnly.empty()) {
                if (result.shots > 0) --result.shots;
                if (misses > 0) --misses;
            }
        }
        melee_step(eye);
        if (!input.assist.noEnemyFire) {
            apply_enemy_shots(eye);
        }
        if (input.assist.godMode) {
            health = tuning.health;
            if (armorMax > 0) armor = armorMax;
            result.playerDied = false;
            result.complete = false;
        }
        flush_kill_refills(static_cast<int>(result.kills - killsBefore));

        if (networkMode && !pvpDead && health <= 0.0) {
            pvpDead = true;
            pvpRespawnSeconds = 2.0;
            health = 0.0;
        }
        if (botMatchCfg.enabled && !networkMode) {
            step_bot_match_post(input);
        }
        views.clear();
        for (const auto& bot : actors) {
            views.push_back(bot.view);
        }
        result.time = frame.elapsed;
        result.expired = expired;
        record_tick(frame, eye, shot.has_value());
        result.healthLeft = health;
        const bool waveAlive = waves && std::ranges::any_of(actors, [&](const Bot& b) {
            return b.view.alive && std::ranges::any_of(dispatchers, [&](const Dispatcher& d) {
                return d.wave && d.id == b.view.spawnerId;
            });
        });
        const bool cleared = waves
            ? (waves->over && !waveAlive && (waves->config.value("endRound", false)
                || targets_exhausted(actors, spawners, dispatchers, true)))
            : targets_exhausted(actors, spawners, dispatchers);
        if (timerPaused) pausedSeconds += tick_seconds; // pause-timer-native-v1
        result.complete |= frame.elapsed - pausedSeconds >= scene.duration || cleared;
        if (networkMode || botMatchCfg.enabled) {
            result.complete = false;
            result.playerDied = false;
        }
        if (result.complete) {
            result.endReason = cleared ? "cleared" : result.playerDied ? "died" : "time";
            if (drill.doc.rules.moment) {
                result.stars = moment_stars(drill.doc.rules.moment->parSeconds, result);
            }
        }
        // port: app/site/next/js/OkAdunfX.js Dc() @91eb5be
        if (tracking) {
            if (trackPct) {
                result.score = std::min(100.0, std::round(
                    static_cast<double>(result.covered + result.coveredHead) * tick_seconds
                    / std::max(0.001, scene.duration) * 100.0));
            } else if (trackMs) {
                const double head = static_cast<double>(result.coveredHead);
                const double body = static_cast<double>(result.covered - result.coveredHead);
                result.score = std::round((head * 2.0 + body) * tick_seconds * 1000.0);
            } else {
                result.score = std::round(
                    std::clamp(coverage * tick_seconds / scene.duration, 0.0, 1.0)
                    * trackingPoints);
            }
        } else {
            result.score = std::max(
                0.0, killScore + std::round(reactionScore) - expired * expiredPenalty);
        }
        studio_record(move, input.fire); // studio-take-native-v1
        if (result.complete) {
            recorder.finish(record_input(eye, shot.has_value()));
        }
        abilityView = ability_view(ability, abilityRules, tick);
        abilityView.fireBlocked |= tick < ability.cloudburst.blockUntil
                                || csPlayerDefusing || csPlayerPlanting;
        abilityView.abilityWeapon = abilityWeaponActive ? std::string_view(abilityWeaponId)
                                                       : std::string_view{};
        abilityView.chamberWeapon = ability.chamberActive ? abilityView.abilityWeapon
                                                          : std::string_view{};
    }

    void pvp_respawn_at(Vec3 pos, double yawRad)
    {
        pos = safe_spawn_spot(pos);
        pvpDead = false;
        pvpRespawnSeconds = 0.0;
        pvpSpawnProtectRemaining = pvpSpawnProtectDuration;
        pvpRespawnPos = pos;
        pvpRespawnYaw = yawRad;
        hasCustomPvpSpawn = true;
        player.position = pos;
        player.velocity = {};
        player.grounded = false;
        player.hitSlowType = -1;
        player.hitSlowAirDrag = false;
        player.view.yaw = yawRad;
        player.view.pitch = 0.0;
        health = tuning.health;
        armor = armorMax > 0.0 ? armorMax : 50.0;
        if (armorMax <= 0.0) {
            armorMax = 50.0;
            armorAbsorb = 0.66;
        }
        gun = equip_weapon(*weapon);
        result.playerDied = false;
        result.complete = false;
    }

    static bool is_cs_enemy_bot(std::uint32_t id) noexcept
    {
        return id >= kCsBotIdBase && id < kCsBotIdBase + 16;
    }

    static bool is_cs_ally_bot(std::uint32_t id) noexcept
    {
        return id >= kCsAllyIdBase && id < kCsAllyIdBase + 8;
    }

    static bool is_cs_bot(std::uint32_t id) noexcept
    {
        return is_cs_enemy_bot(id) || is_cs_ally_bot(id);
    }

    static std::string lower_ascii(std::string_view s)
    {
        std::string out(s);
        for (char& ch : out) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        return out;
    }

    Vec3 snap_cs_ground(Vec3 pos, double upProbe = 1.8) const
    {
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
            return {0.0, 0.0, 0.0};
        }
        const auto probe_down = [&](double up, double reach, Vec3& out) -> bool {
            const Vec3 probe{pos.x, pos.y + up, pos.z};
            if (const auto hit = collision.ray_hit(probe, {0.0, -1.0, 0.0}, reach, 0.55)) {
                out = {pos.x, probe.y - *hit, pos.z};
                return true;
            }
            for (const auto& c : botGround.crossings(probe, {0.0, -1.0, 0.0}, reach)) {
                if (c.entering) {
                    out = {pos.x, probe.y - c.distance, pos.z};
                    return true;
                }
            }
            return false;
        };
        Vec3 best{};
        if (probe_down(upProbe, upProbe + 10.0, best)) {
            if (!collision.overlaps_capsule(best + Vec3{0.0, 0.92, 0.0}, 0.36, 0.42)) {
                return best;
            }
            Vec3 higher{};
            if (probe_down(upProbe + 3.6, upProbe + 13.6, higher) &&
                !collision.overlaps_capsule(higher + Vec3{0.0, 0.92, 0.0}, 0.36, 0.42)) {
                return higher;
            }
            return best;
        }
        Vec3 fallback{};
        if (probe_down(upProbe + 4.5, upProbe + 16.0, fallback)) {
            return fallback;
        }
        return pos;
    }

    Vec3 snap_plant_ground(Vec3 pos) const
    {
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
            return {0.0, 0.0, 0.0};
        }
        const Vec3 probe{pos.x, pos.y + 0.90, pos.z};
        if (const auto hit = collision.ray_hit(probe, {0.0, -1.0, 0.0}, 1.65, 0.55)) {
            const double y = probe.y - *hit;
            if (y >= pos.y - 0.65 && y <= pos.y + 0.55) {
                return {pos.x, y, pos.z};
            }
        }
        return pos;
    }

    Vec3 safe_spawn_spot(Vec3 pos) const
    {
        Vec3 p = snap_cs_ground(pos, 2.8);
        if (!collision.overlaps_capsule(p + Vec3{0.0, 0.94, 0.0}, 0.36, 0.44)) {
            return p;
        }
        for (int step = 1; step <= 20; ++step) {
            const Vec3 lifted{p.x, p.y + static_cast<double>(step) * 0.25, p.z};
            if (!collision.overlaps_capsule(lifted + Vec3{0.0, 0.94, 0.0}, 0.36, 0.44)) {
                return snap_cs_ground(lifted, 1.2);
            }
        }
        return find_clear_bot_spot(pos, 0);
    }

    Vec3 find_clear_bot_spot(Vec3 anchor, int slot) const
    {
        static constexpr std::array<Vec3, 9> kOffsets{{
            {0.0, 0.0, 0.0}, {2.2, 0.0, 0.0}, {-2.2, 0.0, 0.0},
            {0.0, 0.0, 2.2}, {0.0, 0.0, -2.2}, {3.0, 0.0, 2.4},
            {-3.0, 0.0, 2.4}, {3.0, 0.0, -2.4}, {-3.0, 0.0, -2.4}
        }};
        for (int k = 0; k < 9; ++k) {
            const auto& off = kOffsets[(slot + k) % 9];
            const Vec3 p = snap_cs_ground(anchor + off);
            if (!collision.overlaps_capsule(p + Vec3{0.0, 0.92, 0.0}, 0.42, 0.45)) {
                return p;
            }
        }
        return snap_cs_ground(anchor);
    }

    void resolve_cs_sites()
    {
        const std::string mapId = lower_ascii(drill.doc.environment.map.value_or(""));
        struct Preset { const char* id; BotMapSites sites; };
        // Site A / B centroids extracted directly from each map's .minimap.png yellow plant zones.
        static constexpr std::array<Preset, 12> kPresets{{
            {"ascent",   {{-90.0, 2.5, -20.0}, {-31.0, 4.0, -44.7}, {-25.0, 4.0, -22.0}, {-45.5, 1.0, 22.5},  {-53.0, 2.5, -15.0}, {-71.73, 4.5, -60.65}, {-77.41, -0.5, 31.48}}},
            {"duality",  {{-12.0, 1.0, -115.0},{17.9, 1.0, -63.6},  {38.0, 1.0, -67.1},  {-35.0, 1.0, -65.0}, {-8.0, 1.0, -82.0},  {25.25, 1.5, -108.50}, {-48.15, 2.0, -117.68}}},
            {"triad",    {{-108.0, 2.0, -20.0},{-45.5, 3.0, -30.4}, {-55.0, 2.5, -60.0}, {-65.0, 1.5, 22.0},  {-75.0, 2.0, -20.0}, {-95.64, 1.5, -66.98}, {-98.14, 2.5, 26.43}}},
            {"bonsai",   {{-81.3, 5.0, 4.1},   {-35.0, 3.0, 10.0},  {-32.0, 3.0, -28.0}, {-29.7, 3.0, -70.2}, {-52.0, 3.0, -28.0}, {-66.74, 4.0, 15.65},  {-65.99, 1.0, -77.47}}},
            {"port",     {{45.0, 1.5, 22.0},   {-8.6, 1.0, 50.6},   {-11.0, 1.0, 20.0},  {-11.0, 1.0, 4.0},   {10.0, 2.0, 26.0},   {37.05, 1.5, 69.83},   {21.34, 1.5, -12.45}}},
            {"jam",      {{5.0, 2.0, -92.0},   {16.6, 3.0, -21.5},  {6.7, 3.0, -30.7},   {-25.0, 2.0, -30.0}, {2.02, 2.0, -67.69}, {60.02, 3.5, -83.51},  {-46.92, 2.0, -63.05}}},
            {"pitt",     {{4.0, 3.0, -96.0},   {24.2, 8.0, -15.0},  {2.0, 5.0, -16.0},   {-28.0, 4.0, -25.0}, {4.0, 4.0, -42.0},   {47.17, 5.0, -76.91},  {-37.60, 3.0, -65.99}}},
            {"juliett",  {{-4.0, 2.0, -38.0},  {28.4, 0.5, 14.2},   {-4.0, 1.5, 18.0},   {-35.0, 2.0, 12.0},  {-2.0, 2.0, 0.0},    {41.09, 1.5, -17.95},  {-47.27, 2.5, -12.85}}},
            {"canyon",   {{-10.0, 5.0, -92.0}, {35.0, 6.0, -48.0},  {8.9, 5.4, -42.2},   {-50.0, 5.5, -48.0}, {-10.0, 4.0, -50.0}, {40.79, 6.3, -83.31},  {-58.67, 5.8, -81.26}}},
            {"infinity", {{-38.0, 7.0, 2.0},   {36.5, 8.0, -22.4},  {24.0, 8.0, 2.0},    {28.0, 6.0, 28.0},   {6.0, 8.0, 0.0},     {-10.48, 8.0, -49.58}, {-16.10, 4.5, 51.10}}},
            {"rook",     {{-36.0, 5.0, -4.0},  {19.1, 4.0, -29.4},  {22.0, 4.5, -12.0},  {26.5, 5.0, 8.8},    {2.0, 5.0, -4.0},    {-18.06, 4.5, -43.98}, {-17.96, 6.0, 38.35}}},
            {"plummet",  {{64.0, 2.0, -98.0},  {76.4, 2.0, -31.6},  {52.0, 2.0, -34.0},  {24.0, 2.0, -40.0},  {64.0, 2.0, -54.0},  {116.21, 1.5, -71.73}, {11.36, 1.5, -90.28}}},
        }};
        bool matched = false;
        for (const auto& p : kPresets) {
            if (mapId == p.id) {
                csSites = p.sites;
                matched = true;
                break;
            }
        }
        if (!matched) {
            const Vec3 sp = point(drill.doc.playerSpawn.position);
            const double arenaR = std::clamp(
                drill.doc.environment.studioArenaSize.value_or(44.0) * 0.38, 12.0, 28.0);
            csSites.ctSpawn = sp;
            csSites.tSpawn = sp + Vec3{0.0, 0.0, -arenaR * 1.35};
            csSites.atkMid = sp + Vec3{-arenaR * 0.45, 0.0, -arenaR * 1.25};
            csSites.atkAlt = sp + Vec3{arenaR * 0.45, 0.0, -arenaR * 1.25};
            csSites.midPoint = sp + Vec3{0.0, 0.0, -arenaR * 0.72};
            csSites.siteA = sp + Vec3{-arenaR * 0.72, 0.0, -arenaR * 0.65};
            csSites.siteB = sp + Vec3{arenaR * 0.72, 0.0, -arenaR * 0.65};
        }
        csSites.ctSpawn = snap_cs_ground(csSites.ctSpawn, 2.4);
        csSites.tSpawn = snap_cs_ground(csSites.tSpawn, 2.4);
        csSites.atkMid = snap_cs_ground(csSites.atkMid, 2.4);
        csSites.atkAlt = snap_cs_ground(csSites.atkAlt, 2.4);
        csSites.midPoint = snap_cs_ground(csSites.midPoint, 2.4);
        csSites.siteA = snap_cs_ground(csSites.siteA, 1.5);
        csSites.siteB = snap_cs_ground(csSites.siteB, 1.5);
        csSites.siteC = {};
        csSites.cellsA = {};
        csSites.cellsB = {};
        csSites.cellsC = {};
        for (const auto& z : detail::kMinimapSiteZones) {
            if (mapId == z.map_id) {
                if (!z.a.cells.empty()) {
                    csSites.cellsA = z.a.cells;
                    csSites.siteA = snap_cs_ground({z.a.center[0], z.a.center[1], z.a.center[2]}, 1.5);
                }
                if (!z.b.cells.empty()) {
                    csSites.cellsB = z.b.cells;
                    csSites.siteB = snap_cs_ground({z.b.center[0], z.b.center[1], z.b.center[2]}, 1.5);
                }
                if (!z.c.cells.empty()) {
                    csSites.cellsC = z.c.cells;
                    csSites.siteC = snap_cs_ground({z.c.center[0], z.c.center[1], z.c.center[2]}, 1.5);
                }
                break;
            }
        }
    }

    [[nodiscard]] bool in_cs_plant_zone(char site, const Vec3& pos) const
    {
        const Vec3 center = site == 'C' && !csSites.cellsC.empty() ? csSites.siteC
            : site == 'B' ? csSites.siteB : csSites.siteA;
        if (std::abs(pos.y - center.y) > 4.2) return false;
        const auto cells = site == 'C' ? csSites.cellsC
            : site == 'B' ? csSites.cellsB : csSites.cellsA;
        if (cells.empty()) {
            return std::hypot(pos.x - center.x, pos.z - center.z) <= 4.5;
        }
        for (const auto& c : cells) {
            if (std::hypot(pos.x - static_cast<double>(c.x), pos.z - static_cast<double>(c.z)) <= 1.05) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] Vec3 pick_cs_plant_spot(char site, int roundNum) const
    {
        const Vec3 center = site == 'C' && !csSites.cellsC.empty() ? csSites.siteC
            : site == 'B' ? csSites.siteB : csSites.siteA;
        const auto cells = site == 'C' ? csSites.cellsC
            : site == 'B' ? csSites.cellsB : csSites.cellsA;
        if (cells.empty()) return center;
        const std::size_t start = static_cast<std::size_t>(std::max(0, roundNum * 31 + 7)) % cells.size();
        for (std::size_t k = 0; k < cells.size(); ++k) {
            const auto& c = cells[(start + k * 7) % cells.size()];
            const Vec3 cand = snap_cs_ground({static_cast<double>(c.x), center.y, static_cast<double>(c.z)}, 1.6);
            if (!collision.overlaps_capsule(cand + Vec3{0.0, 0.92, 0.0}, 0.42, 0.42)) {
                return cand;
            }
        }
        return center;
    }

    void ensure_cs_nav()
    {
        if (csNavBuilt) return;
        csNavBuilt = true;
        csGrid.reset();
        csFieldA = {};
        csFieldB = {};
        csFieldC = {};
        csFieldMid = {};
        if (collision.triangle_count() == 0) {
            return;
        }
        std::array<Vec3, 9> pts{
            csSites.ctSpawn, csSites.tSpawn, csSites.atkMid, csSites.atkAlt,
            csSites.midPoint, csSites.siteA, csSites.siteB,
            csSites.cellsC.empty() ? csSites.siteB : csSites.siteC, player.position};
        RouteBounds bounds{};
        bounds.minX = bounds.maxX = pts[0].x;
        bounds.minY = bounds.maxY = pts[0].y;
        bounds.minZ = bounds.maxZ = pts[0].z;
        for (const Vec3& p : pts) {
            bounds.minX = std::min(bounds.minX, p.x);
            bounds.maxX = std::max(bounds.maxX, p.x);
            bounds.minY = std::min(bounds.minY, p.y);
            bounds.maxY = std::max(bounds.maxY, p.y);
            bounds.minZ = std::min(bounds.minZ, p.z);
            bounds.maxZ = std::max(bounds.maxZ, p.z);
        }
        bounds.minX -= 28.0;
        bounds.maxX += 28.0;
        bounds.minZ -= 28.0;
        bounds.maxZ += 28.0;
        bounds.minY -= 6.0;
        bounds.maxY += 12.0;

        RouteGridOptions opts{};
        opts.bounds = bounds;
        opts.maxNodes = 110000;
        const std::array<Vec3, 4> seeds{csSites.tSpawn, csSites.siteA, csSites.midPoint, csSites.ctSpawn};
        for (const Vec3& s : seeds) {
            if (auto g = build_route_grid(collision, s, opts); g && g->count() > 8) {
                csGrid = std::move(g);
                break;
            }
        }
        if (csGrid) {
            int nA = csGrid->nearest(csSites.siteA, 6.0, 3.0, 4.0);
            if (nA < 0) nA = csGrid->closest(csSites.siteA);
            if (nA >= 0) {
                const std::array<int, 1> sa{nA};
                csFieldA = build_reverse_field(*csGrid, sa);
            }
            int nB = csGrid->nearest(csSites.siteB, 6.0, 3.0, 4.0);
            if (nB < 0) nB = csGrid->closest(csSites.siteB);
            if (nB >= 0) {
                const std::array<int, 1> sb{nB};
                csFieldB = build_reverse_field(*csGrid, sb);
            }
            if (!csSites.cellsC.empty()) {
                int nC = csGrid->nearest(csSites.siteC, 6.0, 3.0, 4.0);
                if (nC < 0) nC = csGrid->closest(csSites.siteC);
                if (nC >= 0) {
                    const std::array<int, 1> sc{nC};
                    csFieldC = build_reverse_field(*csGrid, sc);
                }
            }
            int nM = csGrid->nearest(csSites.midPoint, 6.0, 3.0, 4.0);
            if (nM < 0) nM = csGrid->closest(csSites.midPoint);
            if (nM >= 0) {
                const std::array<int, 1> sm{nM};
                csFieldMid = build_reverse_field(*csGrid, sm);
            }
        }
    }

    void configure_cs_actor(int idx, int rankIndex, int weaponMode)
    {
        static constexpr std::array<const char*, 10> kAgents{
            "phoenix", "reyna", "jett", "raze", "omen",
            "sova", "cypher", "breach", "sage", "brimstone"
        };
        static constexpr std::array<const char*, 10> kMixedWeapons{
            "vandal", "phantom", "vandal", "spectre", "operator",
            "vandal", "phantom", "sheriff", "guardian", "vandal"
        };
        struct CsRankTuning {
            double reactMin;
            double reactMax;
            double aimErrDeg;
            bool hardHeads;
        };
        static constexpr std::array<CsRankTuning, 10> kCsRanks{{
            {1.0,  1.2,   10.0, false}, // 0: Off
            {0.72, 1.00,  7.5,  false}, // 1: Iron
            {0.56, 0.78,  5.8,  false}, // 2: Bronze
            {0.42, 0.58,  4.4,  false}, // 3: Silver
            {0.31, 0.44,  3.2,  false}, // 4: Gold
            {0.23, 0.33,  2.2,  true},  // 5: Platinum
            {0.17, 0.25,  1.5,  true},  // 6: Diamond
            {0.12, 0.18,  1.0,  true},  // 7: Ascendant
            {0.075,0.125, 0.55, true},  // 8: Immortal
            {0.035,0.075, 0.28, true},  // 9: Radiant
        }};
        const int rIdx = std::clamp(rankIndex, 0, 9);
        const char* wep = weaponMode == 1 ? "vandal"
            : weaponMode == 2 ? "phantom"
            : weaponMode == 3 ? "operator"
            : weaponMode == 4 ? "sheriff"
            : kMixedWeapons[idx % 10];
        auto& actor = csActors[idx];
        actor.id = "cs_bot_" + std::to_string(idx + 1);
        actor.name = std::string("BOT ") + std::to_string(idx + 1);
        actor.body.shape = BodyShape::humanoid;
        actor.body.headSize = 1.0;
        actor.body.look = std::string(kAgents[idx % 10]);
        actor.body.weapon = std::string(wep);
        actor.body.weaponPose = std::string("hip");
        actor.health = 100.0;
        actor.armor = rIdx >= 3 ? 50.0 : (rIdx >= 1 ? 25.0 : 0.0);
        actor.behaviors.clear();
        if (rIdx > 0) {
            const auto& rt = kCsRanks[rIdx];
            ShooterBehavior sb{};
            sb.difficulty = rt.hardHeads ? "hard" : "easy";
            sb.reaction = {rt.reactMin, rt.reactMax};
            sb.aimErrorDeg = rt.aimErrDeg;
            sb.cadence = "weapon";
            sb.maxRangeM = rules.contains("combat") ? rules.at("combat").value("rankRange", 90.0) : 90.0;
            sb.engage = "stop";
            sb.resumeDelay = {0.18, 0.35};
            actor.behaviors.push_back(Behavior{BehaviorKind::shooter, std::move(sb)});
        }
    }

    Bot* find_cs_bot(int idx)
    {
        const std::uint32_t id = kCsBotIdBase + static_cast<std::uint32_t>(idx);
        for (auto& b : actors) {
            if (b.view.id == id) return &b;
        }
        return nullptr;
    }

    Bot* find_cs_ally(int idx)
    {
        const std::uint32_t id = kCsAllyIdBase + static_cast<std::uint32_t>(idx);
        for (auto& b : actors) {
            if (b.view.id == id) return &b;
        }
        return nullptr;
    }

    void spawn_cs_ally_slot(int idx, Vec3 anchor)
    {
        static constexpr std::array<const char*, 4> kAllyAgents{"sage", "sova", "cypher", "omen"};
        auto& actor = csAllyActors[idx];
        actor.id = "cs_ally_" + std::to_string(idx + 1);
        actor.name = std::string("ALLY ") + std::to_string(idx + 1);
        actor.body.shape = BodyShape::humanoid;
        actor.body.headSize = 1.0;
        actor.body.look = std::string(kAllyAgents[idx % 4]);
        actor.body.weapon = std::string(idx == 1 ? "phantom" : "vandal");
        actor.body.weaponPose = std::string("hip");
        actor.health = 100.0;
        actor.armor = botMatchCfg.rankIndex >= 3 ? 50.0 : 25.0;
        actor.behaviors.clear();

        const Vec3 spot = find_clear_bot_spot(anchor, idx + 4);
        Bot* existing = find_cs_ally(idx);
        if (!existing) {
            Bot b{};
            b.view.id = kCsAllyIdBase + static_cast<std::uint32_t>(idx);
            actors.push_back(std::move(b));
            existing = &actors.back();
        }
        Bot& bot = *existing;
        bot.actor = &csAllyActors[idx];
        bot.rng = Random(static_cast<std::uint32_t>(tick + 73 + idx * 59 + botMatchStatus.roundNumber * 19));
        bot.view.templateId = csAllyActors[idx].id;
        bot.view.spawnerId = bot.view.templateId;
        bot.view.body = &csAllyActors[idx].body;
        bot.view.position = spot;
        bot.view.home = spot;
        bot.view.offset = {};
        bot.view.scale = 1.0;
        bot.view.crouch = 0.0;
        bot.view.health = 100.0;
        bot.view.armor = actor.armor.value_or(50.0);
        bot.fullHealth = bot.view.health + bot.view.armor;
        bot.view.alive = true;
        bot.view.visible = true;
        bot.view.bornTick = ++csBotBornGen;
        bot.view.armed = true;
        bot.view.reloading = false;
        bot.view.airborne = false;
        bot.view.airPhase = 0;
        bot.view.airTime = 0.0;
        bot.view.poseMoving = false;
        bot.view.poseRunning = false;
        bot.view.walkVelocity = {};
        bot.view.hasWalkVelocity = true;
        bot.view.walkTime = idx * 0.41;
        bot.view.shotSerial = 0;
        bot.walkBorn = 0;
        bot.snap = true;
        csAllyFireCd[idx] = 0.2;
        csAllyStuckTicks[idx] = 0;
        csAllySteerSide[idx] = (idx % 2 == 0) ? 1 : -1;
        csAllyDetourTicks[idx] = 0;
        const Vec3 lookAt = csSites.tSpawn;
        bot.view.yaw = std::atan2(lookAt.x - spot.x, lookAt.z - spot.z);
        bot.view.pitch = 0.0;
    }

    std::string local_agent_look_id() const
    {
        switch (ability.agent) {
        case AgentId::jett: return "jett";
        case AgentId::neon: return "neon";
        case AgentId::chamber: return "chamber";
        case AgentId::reyna: return "reyna";
        case AgentId::iso: return "iso";
        case AgentId::raze: return "raze";
        case AgentId::cypher: return "cypher";
        case AgentId::smonk: return "omen";
        case AgentId::soldier: return "soldier";
        case AgentId::michelle: return "michelle";
        case AgentId::xbot: return "xbot";
        case AgentId::robomech: return "robomech";
        case AgentId::none: return "jett";
        }
        return "jett";
    }

    void push_cs_killfeed(std::string killerName, std::string killerLook, int killerTeam,
                          std::string victimName, std::string victimLook, int victimTeam,
                          std::string weaponId, bool headshot)
    {
        csKillFeed.push_back(BotMatchKillFeedEntry{
            std::move(killerName), std::move(killerLook), killerTeam,
            std::move(victimName), std::move(victimLook), victimTeam,
            std::move(weaponId), headshot, csKillFeedClock});
        if (csKillFeed.size() > 8) {
            csKillFeed.erase(csKillFeed.begin());
        }
    }

    void refresh_cs_roster()
    {
        botMatchStatus.playerKills = csPlayerKills;
        botMatchStatus.playerAssists = csPlayerAssists;
        botMatchStatus.roundHistory = csRoundHistory;
        botMatchStatus.killFeed.clear();
        for (const auto& kf : csKillFeed) {
            if (csKillFeedClock - kf.seconds <= 6.0) {
                botMatchStatus.killFeed.push_back(kf);
            }
        }
        botMatchStatus.roster.clear();
        BotMatchParticipant me{};
        me.id = 0;
        me.name = "YOU";
        me.look = local_agent_look_id();
        me.weapon = weapon ? weapon->id : std::string("vandal");
        me.team = 0;
        me.alive = health > 0.0;
        me.isLocal = true;
        me.kills = csPlayerKills;
        me.deaths = botMatchStatus.playerDeaths;
        me.assists = csPlayerAssists;
        me.health = static_cast<int>(std::max(0.0, std::round(health)));
        me.armor = static_cast<int>(std::max(0.0, std::round(armor)));
        me.ultPoints = ability.enabled ? std::min(7, 2 + csPlayerKills) : 0;
        me.ultMax = 7;
        me.credits = 3900 + botMatchStatus.playerScore * 600 + csPlayerKills * 200;
        me.pingMs = 12;
        botMatchStatus.roster.push_back(std::move(me));

        if (botMatchCfg.mode == 3) {
            for (int a = 0; a < 4; ++a) {
                BotMatchParticipant al{};
                al.id = kCsAllyIdBase + static_cast<std::uint32_t>(a);
                al.name = csAllyActors[a].name.empty() ? ("ALLY " + std::to_string(a + 1)) : csAllyActors[a].name;
                al.look = csAllyActors[a].body.look.value_or("sage");
                al.weapon = csAllyActors[a].body.weapon.value_or("vandal");
                al.team = 0;
                const Bot* b = find_cs_ally(a);
                al.alive = b ? b->view.alive : false;
                al.health = b ? static_cast<int>(std::max(0.0, std::round(b->view.health))) : 0;
                al.armor = b ? static_cast<int>(std::max(0.0, std::round(b->view.armor))) : 0;
                al.kills = csAllyKills[a];
                al.deaths = csAllyDeaths[a];
                al.assists = csAllyAssists[a];
                al.ultPoints = std::min(7, 3 + csAllyKills[a]);
                al.ultMax = 7;
                al.credits = 3600 + botMatchStatus.playerScore * 550 + csAllyKills[a] * 200;
                al.pingMs = 16 + a * 5;
                botMatchStatus.roster.push_back(std::move(al));
            }
        }
        const int n = (botMatchCfg.mode == 3) ? 5 : std::clamp(botMatchCfg.botCount, 1, 10);
        for (int i = 0; i < n; ++i) {
            BotMatchParticipant eb{};
            eb.id = kCsBotIdBase + static_cast<std::uint32_t>(i);
            eb.name = csActors[i].name.empty() ? ("BOT " + std::to_string(i + 1)) : csActors[i].name;
            eb.look = csActors[i].body.look.value_or("reyna");
            eb.weapon = csActors[i].body.weapon.value_or("vandal");
            eb.team = 1;
            const Bot* b = find_cs_bot(i);
            eb.alive = b ? b->view.alive : false;
            eb.health = b ? static_cast<int>(std::max(0.0, std::round(b->view.health))) : 0;
            eb.armor = b ? static_cast<int>(std::max(0.0, std::round(b->view.armor))) : 0;
            eb.kills = csBotKills[i];
            eb.deaths = csBotDeaths[i];
            eb.assists = csBotAssists[i];
            eb.ultPoints = std::min(7, 2 + csBotKills[i]);
            eb.ultMax = 7;
            eb.credits = 3800 + botMatchStatus.botScore * 550 + csBotKills[i] * 200;
            eb.pingMs = 19 + (i * 7) % 34;
            botMatchStatus.roster.push_back(std::move(eb));
        }
    }

    bool step_ai_vs_ai_fire(Bot& shooter, Bot& victim, double& cd, bool allowHeadshot = true)
    {
        cd = std::max(0.0, cd - tick_seconds);
        if (cd > 0.0 || botMatchCfg.rankIndex <= 0) return false;
        const double rate = 0.48 - std::clamp(botMatchCfg.rankIndex, 1, 9) * 0.035;
        cd = std::max(0.14, rate);
        ++shooter.view.shotSerial;
        const double hitChance = 0.16 + std::clamp(botMatchCfg.rankIndex, 1, 9) * 0.065;
        if (shooter.rng.next() < hitChance) {
            const bool isHs = allowHeadshot && (shooter.rng.next() < 0.24);
            const double dmg = isHs ? 140.0 : 40.0;
            if (victim.view.armor > 0.0) {
                const double absorb = std::min(victim.view.armor, dmg * 0.45);
                victim.view.armor -= absorb;
                victim.view.health -= (dmg - absorb);
            } else {
                victim.view.health -= dmg;
            }
            if (victim.view.health <= 0.0) {
                victim.view.health = 0.0;
                victim.view.alive = false;
                victim.view.visible = false;
                const int sBot = is_cs_bot(shooter.view.id) ? static_cast<int>(shooter.view.id - kCsBotIdBase) : -1;
                const int sAlly = (shooter.view.id >= kCsAllyIdBase && shooter.view.id < kCsAllyIdBase + 4)
                    ? static_cast<int>(shooter.view.id - kCsAllyIdBase) : -1;
                const int vBot = is_cs_bot(victim.view.id) ? static_cast<int>(victim.view.id - kCsBotIdBase) : -1;
                const int vAlly = (victim.view.id >= kCsAllyIdBase && victim.view.id < kCsAllyIdBase + 4)
                    ? static_cast<int>(victim.view.id - kCsAllyIdBase) : -1;
                if (sBot >= 0 && sBot < 16) ++csBotKills[sBot];
                if (sAlly >= 0 && sAlly < 4) ++csAllyKills[sAlly];
                if (vBot >= 0 && vBot < 16) {
                    ++csBotDeaths[vBot];
                    csBotCountedDead[vBot] = true;
                    if (csBotHitByPlayer[vBot]) ++csPlayerAssists;
                }
                if (vAlly >= 0 && vAlly < 4) ++csAllyDeaths[vAlly];
                const std::string kName = shooter.actor ? shooter.actor->name : std::string("BOT");
                const std::string kLook = shooter.actor ? shooter.actor->body.look.value_or("jett") : std::string("jett");
                const int kTeam = (sAlly >= 0) ? 0 : 1;
                const std::string vName = victim.actor ? victim.actor->name : std::string("BOT");
                const std::string vLook = victim.actor ? victim.actor->body.look.value_or("reyna") : std::string("reyna");
                const int vTeam = (vAlly >= 0) ? 0 : 1;
                const std::string wId = shooter.actor ? shooter.actor->body.weapon.value_or("vandal") : std::string("vandal");
                push_cs_killfeed(kName, kLook, kTeam, vName, vLook, vTeam, wId, isHs);
            }
        }
        return true;
    }

    void spawn_cs_bot_slot(int idx, Vec3 anchor)
    {
        configure_cs_actor(idx, botMatchCfg.rankIndex, botMatchCfg.weaponMode);
        const Vec3 spot = find_clear_bot_spot(anchor, idx);
        Bot* existing = find_cs_bot(idx);
        if (!existing) {
            Bot b{};
            b.view.id = kCsBotIdBase + static_cast<std::uint32_t>(idx);
            actors.push_back(std::move(b));
            existing = &actors.back();
        }
        Bot& bot = *existing;
        bot.actor = &csActors[idx];
        bot.rng = Random(static_cast<std::uint32_t>(tick + 17 + idx * 97 + botMatchStatus.roundNumber * 31));
        bot.view.templateId = csActors[idx].id;
        bot.view.spawnerId = bot.view.templateId;
        bot.view.body = &csActors[idx].body;
        bot.view.position = spot;
        bot.view.home = spot;
        bot.view.offset = {};
        bot.view.scale = 1.0;
        bot.view.crouch = 0.0;
        bot.view.health = csActors[idx].health.value_or(100.0);
        bot.view.armor = csActors[idx].armor.value_or(0.0);
        bot.fullHealth = bot.view.health + bot.view.armor;
        bot.view.alive = true;
        bot.view.visible = true;
        bot.view.bornTick = ++csBotBornGen;
        bot.view.armed = true;
        bot.view.reloading = false;
        bot.view.airborne = false;
        bot.view.airPhase = 0;
        bot.view.airTime = 0.0;
        bot.view.poseMoving = false;
        bot.view.poseRunning = false;
        bot.view.walkVelocity = {};
        bot.view.hasWalkVelocity = true;
        bot.view.walkTime = idx * 0.37;
        bot.view.shotSerial = 0;
        bot.readyTick = bot.seenTick = bot.resumeTick = bot.reloadTick = -1;
        bot.magazine = -1;
        bot.shooterPosition.reset();
        bot.shooterWeapon = {};
        bot.combatHold = false;
        bot.peeked = false;
        bot.reactScale = 1.0;
        bot.replayFire = true;
        bot.walkBorn = 0;
        bot.snap = true;
        csDmRespawn[idx] = 0.0;
        csPatrolTarget[idx] = (idx % 2);
        csPatrolTimer[idx] = 0.0;
        csMidReached[idx] = false;
        csBotStuckTicks[idx] = 0;
        csBotSteerSide[idx] = (idx % 2 == 0) ? 1 : -1;
        csBotDetourTicks[idx] = 0;
        const Vec3 lookAt = botMatchStatus.activeSite == 'A' ? csSites.siteA : csSites.siteB;
        // Bot model forward axis in agent_renderer is {+sin(yaw), +cos(yaw)}.
        bot.view.yaw = std::atan2(lookAt.x - spot.x, lookAt.z - spot.z);
        bot.view.pitch = 0.0;
    }

    Vec3 choose_cs_spawn_anchor(int slot) const
    {
        if (botMatchCfg.mode == 1) {
            return (slot % 3 == 2) ? csSites.siteB
                : (slot % 3 == 1) ? csSites.siteA
                : csSites.atkMid;
        }
        const int lane = slot % 3;
        Vec3 cand = lane == 0 ? (botMatchStatus.activeSite == 'A' ? csSites.tSpawn : csSites.atkAlt)
                  : lane == 1 ? csSites.atkMid
                  : (botMatchStatus.activeSite == 'A' ? csSites.atkAlt : csSites.tSpawn);
        if (csGrid && csGrid->nearest(cand, 4.0, 3.0, 4.0) < 0) {
            cand = csSites.tSpawn;
        }
        return cand;
    }

    void start_cs_round(bool resetScores, bool teleportPlayer)
    {
        resolve_cs_sites();
        ensure_cs_nav();
        csHasPendingPlayerSpawn = false;
        csLastBotDamageTick = -1000;
        std::erase_if(actors, [](const Bot& b) { return is_cs_bot(b.view.id); });
        csBotCountedDead.fill(false);
        csBotHitByPlayer.fill(false);
        csBotLastHeadshot.fill(false);
        csLastDamagerIdx = -1;
        if (resetScores) {
            botMatchStatus.playerScore = 0;
            botMatchStatus.botScore = 0;
            botMatchStatus.playerDeaths = 0;
            botMatchStatus.roundNumber = 1;
            botMatchStatus.matchOver = false;
            botMatchStatus.matchWinner = 0;
            csPlayerKills = 0;
            csPlayerAssists = 0;
            csBotKills.fill(0);
            csBotDeaths.fill(0);
            csBotAssists.fill(0);
            csAllyKills.fill(0);
            csAllyDeaths.fill(0);
            csAllyAssists.fill(0);
            csRoundHistory.clear();
            csKillFeed.clear();
            csKillFeedClock = 0.0;
        }
        const bool isSpike = (botMatchCfg.mode == 0 || botMatchCfg.mode == 3);
        const bool is5v5 = (botMatchCfg.mode == 3);
        const int n = is5v5 ? 5 : std::clamp(botMatchCfg.botCount, 1, 10);
        botMatchStatus.active = true;
        botMatchStatus.mode = botMatchCfg.mode;
        botMatchStatus.botCount = n;
        botMatchStatus.botsAlive = n;
        botMatchStatus.allyCount = is5v5 ? 4 : 0;
        botMatchStatus.allyAlive = is5v5 ? 4 : 0;
        botMatchStatus.rankIndex = std::clamp(botMatchCfg.rankIndex, 0, 9);
        botMatchStatus.roundPhase = 0;
        if (botMatchCfg.targetSite == 1) botMatchStatus.activeSite = 'A';
        else if (botMatchCfg.targetSite == 2) botMatchStatus.activeSite = 'B';
        else if (!csSites.cellsC.empty()) {
            const int rMod = (botMatchStatus.roundNumber - 1) % 3;
            botMatchStatus.activeSite = rMod == 0 ? 'A' : (rMod == 1 ? 'B' : 'C');
        } else {
            botMatchStatus.activeSite = (botMatchStatus.roundNumber % 2 == 1) ? 'A' : 'B';
        }

        botMatchStatus.spikePlanted = false;
        botMatchStatus.spikeDropped = false;
        botMatchStatus.canDefuse = false;
        botMatchStatus.defusing = false;
        botMatchStatus.planting = false;
        botMatchStatus.spikeTimerRemaining = botMatchCfg.spikeFuseSeconds;
        botMatchStatus.spikeFuseTotal = botMatchCfg.spikeFuseSeconds;
        botMatchStatus.plantProgress = 0.0;
        botMatchStatus.defuseProgress = 0.0;
        botMatchStatus.roundEndRemaining = 0.0;
        botMatchStatus.carrierBotId = isSpike
            ? (botMatchCfg.botsPlantSpike ? kCsBotIdBase : 1u)
            : 0;
        botMatchStatus.planterBotId = 0;
        botMatchStatus.siteAPos = csSites.siteA;
        botMatchStatus.siteBPos = csSites.siteB;
        botMatchStatus.siteCPos = csSites.siteC;
        botMatchStatus.hasSiteC = !csSites.cellsC.empty();
        csPlantSpot = pick_cs_plant_spot(botMatchStatus.activeSite, botMatchStatus.roundNumber);

        for (int i = 0; i < n; ++i) {
            csBotFireCd[i] = 0.15;
            spawn_cs_bot_slot(i, choose_cs_spawn_anchor(i));
        }
        if (is5v5) {
            const std::array<Vec3, 4> allySpawns{csSites.siteA, csSites.ctSpawn, csSites.midPoint, csSites.siteB};
            for (int a = 0; a < 4; ++a) {
                spawn_cs_ally_slot(a, allySpawns[a]);
            }
        }
        if (botMatchStatus.carrierBotId == 1u) {
            botMatchStatus.spikePos = (botMatchCfg.mode == 2) ? csSites.atkMid : csSites.ctSpawn;
        } else if (const auto* cBot = find_cs_bot(0)) {
            botMatchStatus.spikePos = cBot->view.position;
        }
        if (teleportPlayer) {
            const Vec3 psp = (botMatchCfg.mode == 2) ? csSites.atkMid : csSites.ctSpawn;
            const Vec3 mid = (csSites.siteA + csSites.siteB) * 0.5;
            const double yaw = std::atan2(-(mid.x - psp.x), -(mid.z - psp.z));
            pvp_respawn_at(psp, yaw);
            csHasPendingPlayerSpawn = true;
            csPendingPlayerSpawn = psp;
            csPendingPlayerYaw = yaw;
        } else {
            health = tuning.health;
            if (armorMax <= 0.0) {
                armorMax = 50.0;
                armorAbsorb = 0.66;
            }
            armor = armorMax;
            gun = equip_weapon(*weapon);
            result.playerDied = false;
            result.complete = false;
        }
        gun = equip_weapon(*weapon);
        baseGun = equip_weapon(*baseWeapon);
        csPendingRoundResetAmmo = true;
        armorMax = std::max(armorMax, 50.0);
        armor = armorMax;
        armorAbsorb = 0.66;
        refresh_cs_roster();
    }

    void set_bot_match(const BotMatchConfig& cfg)
    {
        const BotMatchConfig prev = botMatchCfg;
        botMatchCfg = cfg;
        botMatchCfg.botCount = std::clamp(botMatchCfg.botCount, 1, 10);
        botMatchCfg.rankIndex = std::clamp(botMatchCfg.rankIndex, 0, 9);
        if (!botMatchCfg.enabled) {
            std::erase_if(actors, [](const Bot& b) { return is_cs_bot(b.view.id); });
            botMatchStatus = {};
            csHasPendingPlayerSpawn = false;
            return;
        }
        if (!prev.enabled || prev.mode != botMatchCfg.mode) {
            start_cs_round(true, botMatchCfg.teleportOnRoundStart);
            return;
        }
        if (botMatchCfg.targetSite == 1) botMatchStatus.activeSite = 'A';
        else if (botMatchCfg.targetSite == 2) botMatchStatus.activeSite = 'B';
        botMatchStatus.rankIndex = botMatchCfg.rankIndex;
        botMatchStatus.botCount = botMatchCfg.botCount;
        // Adjust active bot count and rank/weapons live.
        std::erase_if(actors, [&](const Bot& b) {
            if (!is_cs_bot(b.view.id)) return false;
            return static_cast<int>(b.view.id - kCsBotIdBase) >= botMatchCfg.botCount;
        });
        for (int i = 0; i < botMatchCfg.botCount; ++i) {
            if (!find_cs_bot(i)) {
                spawn_cs_bot_slot(i, choose_cs_spawn_anchor(i));
            } else {
                configure_cs_actor(i, botMatchCfg.rankIndex, botMatchCfg.weaponMode);
            }
        }
    }

    bool bot_dir_clear(Vec3 pos, Vec3 dirXZ, double dist) const
    {
        const Vec3 side{-dirXZ.z, 0.0, dirXZ.x};
        for (double h : {0.58, 1.24}) {
            for (double lat : {-0.30, 0.0, 0.30}) {
                const Vec3 o{pos.x + side.x * lat, pos.y + h, pos.z + side.z * lat};
                if (collision.ray_blocked(o, dirXZ, dist)) return false;
            }
        }
        return true;
    }

    Vec3 steer_cs_waypoint(Vec3 pos, Vec3 goal, const ReverseField* field, int slot,
                           int& steerSide, int detourTicks) const
    {
        Vec3 target = goal;
        if (steerSide == 0) steerSide = (slot % 2 == 0) ? 1 : -1;
        if (detourTicks <= 0 && csGrid && field && field->next.size() == static_cast<std::size_t>(csGrid->count())) {
            int node = csGrid->nearest(pos, 3.2, 2.0, 3.2);
            if (node >= 0 && field->next[node] >= 0) {
                int nextNode = field->next[node];
                if (nextNode >= 0 && field->next[nextNode] >= 0) {
                    const int hop2 = field->next[nextNode];
                    const Vec3 p2{csGrid->x[hop2], csGrid->y[hop2], csGrid->z[hop2]};
                    const Vec3 d2{p2.x - pos.x, 0.0, p2.z - pos.z};
                    const double l2 = std::hypot(d2.x, d2.z);
                    if (l2 > 0.4 && bot_dir_clear(pos, {d2.x / l2, 0.0, d2.z / l2}, std::min(3.5, l2))) {
                        nextNode = hop2;
                    }
                }
                if (nextNode >= 0 && nextNode < csGrid->count()) {
                    target = {csGrid->x[nextNode], csGrid->y[nextNode], csGrid->z[nextNode]};
                    const double lateral = static_cast<double>((slot % 3) - 1) * 0.36;
                    const Vec3 diff = target - pos;
                    const double hl = std::hypot(diff.x, diff.z);
                    if (hl > 1.0) {
                        const Vec3 dir{diff.x / hl, 0.0, diff.z / hl};
                        if (bot_dir_clear(pos, dir, std::min(2.8, hl))) {
                            target.x += (-diff.z / hl) * lateral;
                            target.z += (diff.x / hl) * lateral;
                            return target;
                        }
                    }
                }
            }
        }
        // Persistent multi-height shoulder-width whisker steering around pillars & corners.
        Vec3 diff = target - pos;
        diff.y = 0.0;
        const double len = std::hypot(diff.x, diff.z);
        if (len < 0.25) return target;
        const Vec3 baseDir{diff.x / len, 0.0, diff.z / len};
        const double probeDist = std::min(2.4, std::max(1.1, len));
        if (detourTicks <= 0 && bot_dir_clear(pos, baseDir, probeDist)) {
            return target;
        }
        const double sgn = steerSide >= 0 ? 1.0 : -1.0;
        static constexpr std::array<double, 5> kAbsAngles{0.55, 0.95, 1.38, 1.80, 2.35};
        for (double mag : kAbsAngles) {
            for (double mult : {sgn, -sgn}) {
                const double a = mag * mult;
                const double c = std::cos(a), sn = std::sin(a);
                const Vec3 alt{baseDir.x * c - baseDir.z * sn, 0.0, baseDir.x * sn + baseDir.z * c};
                if (bot_dir_clear(pos, alt, 1.85)) {
                    steerSide = (mult > 0.0) ? 1 : -1;
                    return pos + alt * 3.2;
                }
            }
        }
        // Backstep out of deep corners
        return pos - baseDir * 2.5 + Vec3{-baseDir.z * sgn * 1.4, 0.0, baseDir.x * sgn * 1.4};
    }

    void step_bot_match_pre(const Frame& frame, const DrillInput& input, Vec3 eye)
    {
        const bool isSpike = (botMatchCfg.mode == 0 || botMatchCfg.mode == 3);
        const bool isDM = (botMatchCfg.mode == 1 || botMatchCfg.mode == 2);
        const bool isFFA = (botMatchCfg.mode == 2);
        const bool is5v5 = (botMatchCfg.mode == 3);
        const int n = is5v5 ? 5 : std::clamp(botMatchCfg.botCount, 1, 10);
        botMatchStatus.active = true;
        botMatchStatus.mode = botMatchCfg.mode;
        botMatchStatus.botCount = n;
        botMatchStatus.rankIndex = std::clamp(botMatchCfg.rankIndex, 0, 9);
        botMatchStatus.siteAPos = csSites.siteA;
        botMatchStatus.siteBPos = csSites.siteB;

        if (isSpike && (botMatchStatus.roundPhase == 2 || botMatchStatus.roundPhase == 3)) {
            botMatchStatus.roundEndRemaining = std::max(0.0, botMatchStatus.roundEndRemaining - tick_seconds);
            if (botMatchStatus.roundEndRemaining <= 0.0) {
                if (botMatchStatus.matchOver) {
                    start_cs_round(true, botMatchCfg.teleportOnRoundStart);
                } else {
                    ++botMatchStatus.roundNumber;
                    start_cs_round(false, botMatchCfg.teleportOnRoundStart);
                }
            }
            return;
        }

        if (isDM) {
            for (int i = 0; i < n; ++i) {
                if (Bot* b = find_cs_bot(i); b && !b->view.alive) {
                    if (csDmRespawn[i] <= 0.0) {
                        csDmRespawn[i] = isFFA ? 1.8 : 2.4;
                    } else {
                        csDmRespawn[i] -= tick_seconds;
                        if (csDmRespawn[i] <= 0.0) {
                            const double dT = glm::length(player.position - csSites.tSpawn);
                            const double dC = glm::length(player.position - csSites.ctSpawn);
                            spawn_cs_bot_slot(i, dT >= dC ? csSites.tSpawn : csSites.ctSpawn);
                        }
                    }
                }
            }
        }

        const Vec3 targetSitePos = (botMatchStatus.activeSite == 'C' && botMatchStatus.hasSiteC) ? csSites.siteC
            : (botMatchStatus.activeSite == 'A') ? csSites.siteA : csSites.siteB;
        const Vec3 plantGoalPos = (csPlantSpot != Vec3{}) ? csPlantSpot : targetSitePos;
        const ReverseField* siteField = (botMatchStatus.activeSite == 'C' && botMatchStatus.hasSiteC) ? &csFieldC
            : (botMatchStatus.activeSite == 'A') ? &csFieldA : &csFieldB;
        const Capsule botCapsule{0.42, 0.90, 0.45, 0.55};
        int aliveCount = 0;
        bool plantingThisTick = false;

        for (int i = 0; i < n; ++i) {
            Bot* botPtr = find_cs_bot(i);
            if (!botPtr || !botPtr->view.alive) continue;
            Bot& bot = *botPtr;
            ++aliveCount;

            if (input.assist.freezeBots) {
                bot.view.poseMoving = false;
                bot.view.poseRunning = false;
                bot.view.walkVelocity = {};
                continue;
            }

            const Vec3 botEye = bot.view.position + Vec3{0.0, 1.52, 0.0};
            const bool activeCombat = !input.assist.noEnemyFire && botMatchCfg.rankIndex > 0;
            // In FFA (mode 2) or 5v5 (mode 3), check if another rival bot is closer with clear sight.
            Bot* rivalBot = nullptr;
            double rivalDist = std::numeric_limits<double>::infinity();
            if (activeCombat && (isFFA || is5v5)) {
                if (is5v5) {
                    for (int a = 0; a < 4; ++a) {
                        if (Bot* al = find_cs_ally(a); al && al->view.alive) {
                            const double d = glm::length(al->view.position - bot.view.position);
                            if (d < rivalDist && projectiles.sight_clear(botEye, al->view.position + Vec3{0, 1.5, 0})) {
                                rivalDist = d; rivalBot = al;
                            }
                        }
                    }
                } else {
                    for (int j = 0; j < n; ++j) {
                        if (j == i) continue;
                        if (Bot* ob = find_cs_bot(j); ob && ob->view.alive) {
                            const double d = glm::length(ob->view.position - bot.view.position);
                            if (d < rivalDist && projectiles.sight_clear(botEye, ob->view.position + Vec3{0, 1.5, 0})) {
                                rivalDist = d; rivalBot = ob;
                            }
                        }
                    }
                }
            }
            const bool playerVisible = activeCombat && projectiles.sight_clear(botEye, eye);
            const double plDist = glm::length(player.position - bot.view.position);
            const bool fightRival = (rivalBot != nullptr) && (!playerVisible || rivalDist < plDist);
            const bool seesPlayerNow = playerVisible && !fightRival;
            if (seesPlayerNow || fightRival) {
                bot.combatHold = true;
                // Counter-strafe to zero velocity immediately so update_shooter fires without moving spread.
                bot.shooterPosition = bot.view.position + bot.view.offset;
                bot.shooterWeapon.movementError = 0.0;
            } else if (bot.seenTick < 0 || frame.tick - bot.seenTick > 10) {
                bot.combatHold = false;
            }

            if (fightRival) {
                step_ai_vs_ai_fire(bot, *rivalBot, csBotFireCd[i]);
            } else if (const auto* sb = [&]() -> const ShooterBehavior* {
                    for (const auto& bh : bot.actor->behaviors) {
                        if (const auto* p = bh.as<ShooterBehavior>()) return p;
                    }
                    return nullptr;
                }()) {
                update_shooter(bot, *sb, frame);
            }
            bot.view.reloading = (bot.reloadTick >= 0 && frame.tick < bot.reloadTick);

            const bool isCarrier = (isSpike && !botMatchStatus.spikePlanted
                                    && !botMatchStatus.spikeDropped && bot.view.id == botMatchStatus.carrierBotId);
            if (isCarrier) {
                botMatchStatus.spikePos = bot.view.position;
                botMatchStatus.carrierYaw = bot.view.yaw;
            }

            Vec3 goal = targetSitePos;
            const ReverseField* activeField = siteField;
            if (isDM) {
                csPatrolTimer[i] += tick_seconds;
                const Vec3 curGoal = csPatrolTarget[i] == 0 ? csSites.siteA
                    : csPatrolTarget[i] == 1 ? csSites.siteB : player.position;
                if (std::hypot(bot.view.position.x - curGoal.x, bot.view.position.z - curGoal.z) < 2.8
                    || csPatrolTimer[i] > 10.0) {
                    csPatrolTarget[i] = (csPatrolTarget[i] + 1) % 3;
                    csPatrolTimer[i] = 0.0;
                }
                goal = csPatrolTarget[i] == 0 ? csSites.siteA
                    : csPatrolTarget[i] == 1 ? csSites.siteB : player.position;
                activeField = csPatrolTarget[i] == 0 ? &csFieldA
                    : csPatrolTarget[i] == 1 ? &csFieldB : nullptr;
            } else if (botMatchStatus.spikePlanted) {
                if (botMatchStatus.defusing) {
                    goal = botMatchStatus.spikePos;
                } else {
                    const double ang = i * 1.45 + botMatchStatus.roundNumber * 0.7;
                    const double rad = 5.2 + (i % 3) * 1.8;
                    goal = snap_cs_ground(botMatchStatus.spikePos + Vec3{std::cos(ang) * rad, 0.0, std::sin(ang) * rad});
                }
            } else if (botMatchStatus.spikeDropped) {
                goal = botMatchStatus.spikePos;
            } else if (isCarrier) {
                goal = plantGoalPos;
                activeField = siteField;
            } else {
                const int lane = i % 3;
                if (lane == 1 && !csMidReached[i]) {
                    const double dMid = std::hypot(bot.view.position.x - csSites.midPoint.x,
                                                   bot.view.position.z - csSites.midPoint.z);
                    if (dMid < 6.5) {
                        csMidReached[i] = true;
                    } else {
                        goal = csSites.midPoint;
                        activeField = &csFieldMid;
                    }
                }
                if (lane != 1 || csMidReached[i]) {
                    if (lane == 2 && !csMidReached[i]) {
                        const double dPl = std::hypot(bot.view.position.x - player.position.x,
                                                      bot.view.position.z - player.position.z);
                        if (dPl < 12.0) {
                            goal = player.position;
                            activeField = nullptr;
                        } else {
                            goal = targetSitePos;
                            activeField = siteField;
                        }
                    } else {
                        const double ang = i * 1.25;
                        const double rad = 3.2 + (i % 3) * 1.4;
                        goal = snap_cs_ground(targetSitePos + Vec3{std::cos(ang) * rad, 0.0, std::sin(ang) * rad}, 1.5);
                        activeField = siteField;
                    }
                }
            }

            bool thisPlanting = false;
            const double distPlayer = glm::length(bot.view.position - player.position);
            if (isCarrier && botMatchCfg.botsPlantSpike) {
                // Plant anywhere inside the minimap yellow site zone!
                const bool insideYellowSite = in_cs_plant_zone(botMatchStatus.activeSite, bot.view.position);
                if (insideYellowSite && (!seesPlayerNow || distPlayer > 11.0 || botMatchStatus.plantProgress > 0.25)) {
                    thisPlanting = true;
                    plantingThisTick = true;
                    botMatchStatus.planting = true;
                    botMatchStatus.planterBotId = bot.view.id;
                    botMatchStatus.plantProgress += tick_seconds / std::max(0.5, botMatchCfg.plantDuration);
                    botMatchStatus.spikePos = bot.view.position;
                    bot.view.crouch = std::min(1.0, bot.view.crouch + tick_seconds * 6.0);
                    if (botMatchStatus.plantProgress >= 1.0) {
                        botMatchStatus.plantProgress = 0.0;
                        botMatchStatus.planting = false;
                        botMatchStatus.spikePlanted = true;
                        botMatchStatus.roundPhase = 1;
                        botMatchStatus.spikeTimerRemaining = botMatchCfg.spikeFuseSeconds;
                        botMatchStatus.carrierBotId = 0;
                        botMatchStatus.planterBotId = 0;
                        botMatchStatus.spikePos = snap_plant_ground(bot.view.position);
                        bot.view.crouch = 0.0;
                    }
                }
            }
            if (!thisPlanting) {
                bot.view.crouch = std::max(0.0, bot.view.crouch - tick_seconds * 6.0);
            }

            if (csBotDetourTicks[i] > 0) --csBotDetourTicks[i];
            Vec3 moveVel{};
            const double goalDist = std::hypot(goal.x - bot.view.position.x, goal.z - bot.view.position.z);
            const bool seesRecently = activeCombat && (seesPlayerNow || fightRival || (bot.seenTick >= 0 && frame.tick - bot.seenTick <= 14));
            // Rhythmic counter-strafe duel peeking instead of standing frozen like turrets
            const int duelPhase = (static_cast<int>(frame.tick) + i * 23) % 120;
            const bool combatPause = seesRecently && !thisPlanting && (duelPhase < 74);
            const bool holdToShoot = thisPlanting || combatPause;

            if (seesRecently && !thisPlanting && duelPhase >= 74) {
                // Micro-strafe laterally across sightline to evade & re-peek cleanly
                const Vec3 ref = fightRival && rivalBot ? rivalBot->view.position : eye;
                Vec3 toT{ref.x - bot.view.position.x, 0.0, ref.z - bot.view.position.z};
                const double tl = std::hypot(toT.x, toT.z);
                if (tl > 0.3) {
                    const double strafeDir = ((frame.tick / 23 + i) % 2 == 0) ? 1.0 : -1.0;
                    const Vec3 lat{(-toT.z / tl) * strafeDir, 0.0, (toT.x / tl) * strafeDir};
                    if (bot_dir_clear(bot.view.position, lat, 1.15)) {
                        const double spd = 3.2 * std::clamp(botMatchCfg.moveSpeedScale, 0.5, 1.6);
                        const Vec3 disp = lat * (spd * tick_seconds);
                        const Vec3 oldPos = bot.view.position;
                        if (collision.triangle_count() > 0) {
                            const auto cr = collision.move(oldPos + Vec3{0.0, botCapsule.halfHeight, 0.0}, disp, botCapsule, true);
                            bot.view.position = cr.center - Vec3{0.0, botCapsule.halfHeight, 0.0};
                            if (!cr.grounded) bot.view.position = snap_cs_ground(bot.view.position);
                        } else {
                            bot.view.position = snap_cs_ground(oldPos + disp);
                        }
                        moveVel = (bot.view.position - oldPos) / tick_seconds;
                        moveVel.y = 0.0;
                    }
                }
            } else if (!holdToShoot && goalDist > 0.75) {
                const Vec3 wp = steer_cs_waypoint(bot.view.position, goal, activeField, i,
                                                  csBotSteerSide[i], csBotDetourTicks[i]);
                Vec3 dir{wp.x - bot.view.position.x, 0.0, wp.z - bot.view.position.z};
                const double dirLenPre = std::hypot(dir.x, dir.z);
                if (dirLenPre > 1e-4) dir = {dir.x / dirLenPre, 0.0, dir.z / dirLenPre};
                // Wall-safe pairwise separation so bots never jam one another into walls or pillars
                Vec3 sepForce{};
                for (int j = 0; j < n; ++j) {
                    if (j == i) continue;
                    if (const Bot* other = find_cs_bot(j); other && other->view.alive) {
                        const Vec3 sep = bot.view.position - other->view.position;
                        const double d = std::hypot(sep.x, sep.z);
                        if (d > 1e-4 && d < 2.2) {
                            const Vec3 push{sep.x / d, 0.0, sep.z / d};
                            if (!collision.ray_blocked(bot.view.position + Vec3{0.0, 1.0, 0.0}, push, 0.9)) {
                                const double w = (2.2 - d) * 0.75;
                                sepForce.x += push.x * w;
                                sepForce.z += push.z * w;
                            }
                        }
                    }
                }
                dir.x += sepForce.x;
                dir.z += sepForce.z;
                const double dLen = std::hypot(dir.x, dir.z);
                if (dLen > 1e-4) {
                    const auto& wDef = weapons.weapon(bot.actor->body.weapon.value_or("vandal"));
                    const double spd = wDef.runSpeed * 0.92 * std::clamp(botMatchCfg.moveSpeedScale, 0.35, 2.0);
                    const Vec3 disp{(dir.x / dLen) * spd * tick_seconds, 0.0,
                                    (dir.z / dLen) * spd * tick_seconds};
                    const Vec3 oldPos = bot.view.position;
                    const Vec3 center = oldPos + Vec3{0.0, botCapsule.halfHeight, 0.0};
                    if (collision.triangle_count() > 0) {
                        const auto cr = collision.move(center, disp, botCapsule, true);
                        bot.view.position = cr.center - Vec3{0.0, botCapsule.halfHeight, 0.0};
                        if (!cr.grounded) {
                            bot.view.position = snap_cs_ground(bot.view.position);
                        }
                    } else {
                        bot.view.position = snap_cs_ground(oldPos + disp);
                    }
                    moveVel = (bot.view.position - oldPos) / tick_seconds;
                    moveVel.y = 0.0;
                    const double movedSpd = std::hypot(moveVel.x, moveVel.z);
                    if (movedSpd < 1.15) {
                        ++csBotStuckTicks[i];
                        if (csBotStuckTicks[i] >= 16) {
                            csBotSteerSide[i] = (csBotSteerSide[i] >= 0) ? -1 : 1;
                            csBotDetourTicks[i] = 55;
                            csBotStuckTicks[i] = 0;
                            if (isDM) {
                                csPatrolTarget[i] = (csPatrolTarget[i] + 1) % 3;
                                csPatrolTimer[i] = 0.0;
                            }
                        }
                    } else {
                        csBotStuckTicks[i] = 0;
                    }
                }
            } else {
                csBotStuckTicks[i] = 0;
            }

            const double actualSpd = std::hypot(moveVel.x, moveVel.z);
            double desiredYaw = bot.view.yaw;
            double desiredPitch = 0.0;
            if (fightRival && rivalBot) {
                const Vec3 toR = (rivalBot->view.position + Vec3{0.0, 1.52, 0.0}) - (bot.view.position + Vec3{0.0, 1.52, 0.0});
                desiredYaw = std::atan2(toR.x, toR.z);
                desiredPitch = std::atan2(toR.y, std::max(0.01, std::hypot(toR.x, toR.z)));
            } else if (seesRecently && botMatchCfg.rankIndex > 0) {
                const Vec3 toEye = eye - (bot.view.position + Vec3{0.0, 1.52, 0.0});
                desiredYaw = std::atan2(toEye.x, toEye.z);
                desiredPitch = std::atan2(toEye.y, std::max(0.01, std::hypot(toEye.x, toEye.z)));
            } else if (actualSpd > 0.25) {
                desiredYaw = std::atan2(moveVel.x, moveVel.z);
            }
            double dyaw = std::remainder(desiredYaw - bot.view.yaw, 2.0 * std::numbers::pi);
            const double maxTurn = (seesRecently ? (14.0 + botMatchCfg.rankIndex * 2.2) : 11.0) * tick_seconds;
            if (std::abs(dyaw) > maxTurn) dyaw = (dyaw > 0 ? maxTurn : -maxTurn);
            bot.view.yaw += dyaw;
            bot.view.pitch += (desiredPitch - bot.view.pitch) * std::min(1.0, tick_seconds * 16.0);
            bot.view.walkVelocity = moveVel;
            bot.view.hasWalkVelocity = true;
            bot.view.poseMoving = actualSpd > 0.25;
            bot.view.poseRunning = actualSpd > 3.1;
            bot.view.walkTime += tick_seconds * (actualSpd > 0.25 ? std::clamp(actualSpd / 2.97, 0.25, 1.5) : 1.0);
        }

        if (csPlayerPlanting && !botMatchStatus.spikePlanted) {
            plantingThisTick = true;
            botMatchStatus.planting = true;
            botMatchStatus.planterBotId = 1u;
            botMatchStatus.spikePos = snap_plant_ground(player.position);
            botMatchStatus.plantProgress += tick_seconds / std::max(0.5, botMatchCfg.plantDuration);
            if (botMatchStatus.plantProgress >= 1.0) {
                botMatchStatus.plantProgress = 0.0;
                botMatchStatus.planting = false;
                botMatchStatus.spikePlanted = true;
                botMatchStatus.roundPhase = 1;
                botMatchStatus.spikeTimerRemaining = botMatchCfg.spikeFuseSeconds;
                botMatchStatus.carrierBotId = 0;
                botMatchStatus.planterBotId = 0;
                botMatchStatus.spikePos = snap_plant_ground(player.position);
            }
        }
        if (!plantingThisTick && botMatchStatus.planting) {
            botMatchStatus.planting = false;
            botMatchStatus.plantProgress = 0.0;
            botMatchStatus.planterBotId = 0;
        }
        botMatchStatus.botsAlive = aliveCount;

        // 5v5 Allied CT Bots step (navigate, hold sites, push planted Spike, duel visible T bots).
        int allyAliveCnt = 0;
        if (is5v5 && !input.assist.freezeBots) {
            for (int a = 0; a < 4; ++a) {
                Bot* allyPtr = find_cs_ally(a);
                if (!allyPtr || !allyPtr->view.alive) continue;
                Bot& al = *allyPtr;
                ++allyAliveCnt;
                const Vec3 alEye = al.view.position + Vec3{0.0, 1.52, 0.0};
                Bot* tgt = nullptr;
                double tgtDist = std::numeric_limits<double>::infinity();
                if (!input.assist.noEnemyFire && botMatchCfg.rankIndex > 0) {
                    for (int i = 0; i < n; ++i) {
                        if (Bot* eb = find_cs_bot(i); eb && eb->view.alive) {
                            const double d = glm::length(eb->view.position - al.view.position);
                            if (d < tgtDist && projectiles.sight_clear(alEye, eb->view.position + Vec3{0, 1.5, 0})) {
                                tgtDist = d; tgt = eb;
                            }
                        }
                    }
                }
                Vec3 agoal = botMatchStatus.spikePlanted ? botMatchStatus.spikePos
                    : (a == 0 ? csSites.siteA : a == 1 ? csSites.midPoint : a == 2 ? csSites.ctSpawn : csSites.siteB);
                const ReverseField* aField = botMatchStatus.spikePlanted ? siteField
                    : (a == 0 ? &csFieldA : a == 1 ? &csFieldMid : a == 3 ? &csFieldB : nullptr);
                Vec3 moveVel{};
                if (csAllyDetourTicks[a] > 0) --csAllyDetourTicks[a];
                if (tgt) {
                    step_ai_vs_ai_fire(al, *tgt, csAllyFireCd[a]);
                    const Vec3 toE = (tgt->view.position + Vec3{0.0, 1.52, 0.0}) - alEye;
                    al.view.yaw = std::atan2(toE.x, toE.z);
                    al.view.pitch = std::atan2(toE.y, std::max(0.01, std::hypot(toE.x, toE.z)));
                } else {
                    const double gd = std::hypot(agoal.x - al.view.position.x, agoal.z - al.view.position.z);
                    if (gd > 1.2) {
                        const Vec3 wp = steer_cs_waypoint(al.view.position, agoal, aField, a + 5,
                                                          csAllySteerSide[a], csAllyDetourTicks[a]);
                        Vec3 dir{wp.x - al.view.position.x, 0.0, wp.z - al.view.position.z};
                        const double dlp = std::hypot(dir.x, dir.z);
                        if (dlp > 1e-4) dir = {dir.x / dlp, 0.0, dir.z / dlp};
                        for (int b = 0; b < 4; ++b) {
                            if (b == a) continue;
                            if (const Bot* ob = find_cs_ally(b); ob && ob->view.alive) {
                                const Vec3 sep = al.view.position - ob->view.position;
                                const double d = std::hypot(sep.x, sep.z);
                                if (d > 1e-4 && d < 2.0) {
                                    dir.x += (sep.x / d) * (2.0 - d) * 0.7;
                                    dir.z += (sep.z / d) * (2.0 - d) * 0.7;
                                }
                            }
                        }
                        const double dLen = std::hypot(dir.x, dir.z);
                        if (dLen > 1e-4) {
                            const double spd = 4.9 * std::clamp(botMatchCfg.moveSpeedScale, 0.35, 2.0);
                            const Vec3 disp{(dir.x / dLen) * spd * tick_seconds, 0.0, (dir.z / dLen) * spd * tick_seconds};
                            const Vec3 oldP = al.view.position;
                            if (collision.triangle_count() > 0) {
                                const auto cr = collision.move(oldP + Vec3{0.0, botCapsule.halfHeight, 0.0}, disp, botCapsule, true);
                                al.view.position = cr.center - Vec3{0.0, botCapsule.halfHeight, 0.0};
                                if (!cr.grounded) al.view.position = snap_cs_ground(al.view.position);
                            } else {
                                al.view.position = snap_cs_ground(oldP + disp);
                            }
                            moveVel = (al.view.position - oldP) / tick_seconds;
                            moveVel.y = 0.0;
                            al.view.yaw = std::atan2(moveVel.x, moveVel.z);
                            if (std::hypot(moveVel.x, moveVel.z) < 1.1) {
                                ++csAllyStuckTicks[a];
                                if (csAllyStuckTicks[a] >= 16) {
                                    csAllySteerSide[a] = (csAllySteerSide[a] >= 0) ? -1 : 1;
                                    csAllyDetourTicks[a] = 55;
                                    csAllyStuckTicks[a] = 0;
                                }
                            } else {
                                csAllyStuckTicks[a] = 0;
                            }
                        }
                    }
                    al.view.pitch = 0.0;
                }
                const double spd = std::hypot(moveVel.x, moveVel.z);
                al.view.walkVelocity = moveVel;
                al.view.hasWalkVelocity = true;
                al.view.poseMoving = spd > 0.25;
                al.view.poseRunning = spd > 3.1;
                al.view.walkTime += tick_seconds * (spd > 0.25 ? std::clamp(spd / 2.97, 0.25, 1.5) : 1.0);
            }
        }
        botMatchStatus.allyAlive = allyAliveCnt;
    }

    void check_5v5_match_end()
    {
        if (botMatchCfg.mode != 3 || botMatchCfg.roundsToWin <= 0) return;
        if (botMatchStatus.playerScore >= botMatchCfg.roundsToWin) {
            botMatchStatus.matchOver = true;
            botMatchStatus.matchWinner = 1;
            botMatchStatus.roundEndRemaining = 3.5;
        } else if (botMatchStatus.botScore >= botMatchCfg.roundsToWin) {
            botMatchStatus.matchOver = true;
            botMatchStatus.matchWinner = 2;
            botMatchStatus.roundEndRemaining = 3.5;
        }
    }

    void step_bot_match_post(const DrillInput& input)
    {
        if (!botMatchCfg.enabled || networkMode) return;
        const bool is5v5 = (botMatchCfg.mode == 3);
        const bool isDM = (botMatchCfg.mode == 1 || botMatchCfg.mode == 2);
        const int n = is5v5 ? 5 : std::clamp(botMatchCfg.botCount, 1, 10);
        csKillFeedClock += tick_seconds;
        for (const auto& h : hits) {
            if (is_cs_bot(h.id)) {
                const int idx = static_cast<int>(h.id - kCsBotIdBase);
                if (idx >= 0 && idx < 16) {
                    csBotHitByPlayer[idx] = true;
                    csBotLastHeadshot[idx] = (h.zone == HitZone::head);
                }
            }
        }
        for (const auto& mh : meleeHits) {
            if (mh.actor && is_cs_bot(*mh.actor)) {
                const int idx = static_cast<int>(*mh.actor - kCsBotIdBase);
                if (idx >= 0 && idx < 16) {
                    csBotHitByPlayer[idx] = true;
                    csBotLastHeadshot[idx] = false;
                }
            }
        }

        int aliveCount = 0;
        bool carrierAlive = false;
        if (botMatchStatus.carrierBotId == 1u && health > 0.0 && !result.playerDied && !pvpDead) {
            carrierAlive = true;
            if (!botMatchStatus.spikePlanted && !botMatchStatus.spikeDropped) {
                botMatchStatus.spikePos = player.position;
            }
        }
        Bot* nearestAlive = nullptr;
        double nearestDist = std::numeric_limits<double>::infinity();

        for (int i = 0; i < n; ++i) {
            Bot* b = find_cs_bot(i);
            if (!b) continue;
            if (!b->view.alive) {
                if (!csBotCountedDead[i]) {
                    csBotCountedDead[i] = true;
                    ++csPlayerKills;
                    ++csBotDeaths[i];
                    const std::string vName = b->actor ? b->actor->name : ("BOT " + std::to_string(i + 1));
                    const std::string vLook = b->actor ? b->actor->body.look.value_or("reyna") : std::string("reyna");
                    const std::string pw = weapon ? weapon->id : std::string("vandal");
                    push_cs_killfeed("YOU", local_agent_look_id(), 0,
                                     vName, vLook, 1, pw, csBotLastHeadshot[i]);
                }
                continue;
            }
            ++aliveCount;
            if (b->view.id == botMatchStatus.carrierBotId) {
                carrierAlive = true;
            }
            const double d = glm::length(b->view.position - botMatchStatus.spikePos);
            if (d < nearestDist) {
                nearestDist = d;
                nearestAlive = b;
            }
        }
        botMatchStatus.botsAlive = aliveCount;
        if (is5v5) {
            int aa = 0;
            for (int a = 0; a < 4; ++a) if (auto* al = find_cs_ally(a); al && al->view.alive) ++aa;
            botMatchStatus.allyAlive = aa;
        }

        if (isDM) {
            for (int i = 0; i < n; ++i) {
                if (Bot* b = find_cs_bot(i); b && !b->view.alive && csDmRespawn[i] <= 0.0) {
                    csDmRespawn[i] = (botMatchCfg.mode == 2) ? 1.8 : 2.4;
                    ++botMatchStatus.playerScore;
                    csBotCountedDead[i] = false;
                }
            }
            if (!pvpDead && health <= 0.0) {
                pvpDead = true;
                pvpRespawnSeconds = 2.0;
                health = 0.0;
                ++botMatchStatus.botScore;
                ++botMatchStatus.playerDeaths;
                const int kIdx = std::clamp(csLastDamagerIdx, 0, n - 1);
                if (kIdx >= 0 && kIdx < n) ++csBotKills[kIdx];
                const std::string kName = (kIdx >= 0 && kIdx < n) ? csActors[kIdx].name : "BOT";
                const std::string kLook = (kIdx >= 0 && kIdx < n) ? csActors[kIdx].body.look.value_or("reyna") : "reyna";
                const std::string kWep = (kIdx >= 0 && kIdx < n) ? csActors[kIdx].body.weapon.value_or("vandal") : "vandal";
                push_cs_killfeed(kName, kLook, 1, "YOU", local_agent_look_id(), 0, kWep, false);
            }
            result.complete = false;
            result.playerDied = false;
            refresh_cs_roster();
            return;
        }

        if (botMatchStatus.roundPhase == 2 || botMatchStatus.roundPhase == 3) {
            result.complete = false;
            result.playerDied = false;
            refresh_cs_roster();
            return;
        }

        if (health <= 0.0 && !pvpDead) {
            pvpDead = true;
            health = 0.0;
            ++botMatchStatus.playerDeaths;
            const int kIdx = (csLastDamagerIdx >= 0 && csLastDamagerIdx < n) ? csLastDamagerIdx : 0;
            if (kIdx < n) ++csBotKills[kIdx];
            const std::string kName = (kIdx < n) ? csActors[kIdx].name : "BOT";
            const std::string kLook = (kIdx < n) ? csActors[kIdx].body.look.value_or("reyna") : "reyna";
            const std::string kWep = (kIdx < n) ? csActors[kIdx].body.weapon.value_or("vandal") : "vandal";
            push_cs_killfeed(kName, kLook, 1, "YOU", local_agent_look_id(), 0, kWep, false);
        }

        if (health <= 0.0 && (!is5v5 || botMatchStatus.allyAlive == 0)) {
            health = 0.0;
            result.playerDied = false;
            result.complete = false;
            botMatchStatus.roundPhase = 3;
            ++botMatchStatus.botScore;
            botMatchStatus.roundEndRemaining = 2.6;
            botMatchStatus.defusing = false;
            botMatchStatus.defuseProgress = 0.0;
            csRoundHistory.push_back({botMatchStatus.roundNumber, 2, 0});
            check_5v5_match_end();
            refresh_cs_roster();
            return;
        }

        if (!botMatchStatus.spikePlanted) {
            if (!carrierAlive && !botMatchStatus.spikeDropped && botMatchStatus.carrierBotId != 0) {
                botMatchStatus.spikeDropped = true;
                botMatchStatus.carrierBotId = 0;
                botMatchStatus.planting = false;
                botMatchStatus.plantProgress = 0.0;
                botMatchStatus.spikePos = snap_cs_ground(botMatchStatus.spikePos);
            }
            if (botMatchCfg.botsPlantSpike && botMatchStatus.spikeDropped && nearestAlive && nearestDist <= 2.1) {
                botMatchStatus.carrierBotId = nearestAlive->view.id;
                botMatchStatus.spikeDropped = false;
            }
            if (aliveCount == 0) {
                botMatchStatus.roundPhase = 2;
                ++botMatchStatus.playerScore;
                botMatchStatus.roundEndRemaining = 2.6;
                csRoundHistory.push_back({botMatchStatus.roundNumber, 1, 0});
                check_5v5_match_end();
                refresh_cs_roster();
                return;
            }
        } else {
            botMatchStatus.roundPhase = 1;
            botMatchStatus.spikeTimerRemaining = std::max(0.0, botMatchStatus.spikeTimerRemaining - tick_seconds);
            if (botMatchStatus.spikeTimerRemaining <= 0.0) {
                botMatchStatus.roundPhase = 3;
                ++botMatchStatus.botScore;
                botMatchStatus.roundEndRemaining = 2.6;
                botMatchStatus.defusing = false;
                botMatchStatus.defuseProgress = 0.0;
                csRoundHistory.push_back({botMatchStatus.roundNumber, 2, 1});
                check_5v5_match_end();
                refresh_cs_roster();
                return;
            }
            if (health > 0.0) {
                const double dDefuse = std::hypot(player.position.x - botMatchStatus.spikePos.x,
                                                  player.position.z - botMatchStatus.spikePos.z);
                const double dyDefuse = std::abs(player.position.y - botMatchStatus.spikePos.y);
                botMatchStatus.canDefuse = (dDefuse <= 2.8 && dyDefuse <= 2.5);
                if (botMatchStatus.canDefuse && (input.assist.defuseHeld || input.use)) {
                    botMatchStatus.defusing = true;
                    botMatchStatus.defuseProgress += tick_seconds / std::max(0.5, botMatchCfg.defuseDuration);
                    if (botMatchStatus.defuseProgress >= 1.0) {
                        botMatchStatus.defuseProgress = 1.0;
                        botMatchStatus.defusing = false;
                        botMatchStatus.spikePlanted = false;
                        botMatchStatus.roundPhase = 2;
                        ++botMatchStatus.playerScore;
                        botMatchStatus.roundEndRemaining = 2.6;
                        csRoundHistory.push_back({botMatchStatus.roundNumber, 1, 2});
                        check_5v5_match_end();
                        refresh_cs_roster();
                        return;
                    }
                } else {
                    botMatchStatus.defusing = false;
                    botMatchStatus.defuseProgress = 0.0;
                }
            } else {
                botMatchStatus.canDefuse = false;
                botMatchStatus.defusing = false;
                botMatchStatus.defuseProgress = 0.0;
            }
        }
        refresh_cs_roster();
    }
};

DrillRound::DrillRound(DrillFile file, const std::filesystem::path& drillRules,
                       const DrillBodies& bodies, const MovementRules& movement,
                       const WeaponRules& weapons, const CollisionWorld& collision,
                       const ProjectileWorld& projectiles, DrillOptions options)
    : state_(std::make_unique<State>(std::move(file), drillRules, bodies, movement, weapons,
                                     collision, projectiles, options))
{
}

DrillRound::~DrillRound() = default;
void DrillRound::step(const DrillInput& input) { state_->step(input); }
void DrillRound::equip(std::string_view weapon, WeaponState state, double readySeconds)
{
    state_->equip(weapon, state, readySeconds);
}
void DrillRound::cancel_ability_weapon() { state_->cancel_ability_weapon(); }
std::uint64_t DrillRound::tick() const { return state_->tick; }
const PlayerState& DrillRound::player() const { return state_->player; }
const WeaponState& DrillRound::weapon_state() const { return state_->gun; }
const WeaponDefinition& DrillRound::weapon() const { return *state_->weapon; }
std::uint32_t DrillRound::equip_count() const { return state_->equipCount; }
MovementPose DrillRound::pose() const
{
    return state_->movement.interpolate(state_->player, state_->player, 1);
}
const DrillResult& DrillRound::result() const { return state_->result; }
void DrillRound::set_timer_paused(bool on) { state_->timerPaused = on; }
bool DrillRound::timer_paused() const { return state_->timerPaused; }
double DrillRound::paused_seconds() const { return state_->pausedSeconds; }
const DrillRecord& DrillRound::record() const { return state_->recorder.out; }
std::optional<DrillWaves> DrillRound::wave_state() const
{
    if (!state_->waves || state_->waves->plans.empty()) return std::nullopt;
    const auto& w = *state_->waves;
    const auto size = static_cast<int>(w.plans.size());
    const bool nextSequence = !w.live && !w.over && w.config.value("order", std::string{}) == "sequence";
    const int index = nextSequence ? (w.index + 1) % size : std::max(0, w.index);
    const auto& p = w.plans[index];
    DrillWaves result;
    result.phase = w.over ? DrillWaves::Phase::done : w.live ? DrillWaves::Phase::live : DrillWaves::Phase::gap;
    result.next = w.live || w.over ? 0 : std::max(0.0, std::round((w.nextAt - state_->result.time) * 10) / 10);
    result.wave = p.value("w", 1); result.waves = w.config.value("total", 1);
    result.group = p.value("g", 1); result.groups = p.value("gs", 1);
    result.play = p.value("pl", 1); result.plays = p.value("pls", 1);
    result.round = std::max(0, w.started - 1) / size + 1;
    result.first = w.started == 0;
    return result;
}
std::optional<DrillHoldDot> DrillRound::hold_dot() const
{
    if (state_->razeIntercept && state_->razeIntercept->active) {
        const auto& s = *state_->razeIntercept;
        const bool free = (s.holdState == 2);
        const std::int64_t since = s.freeTick >= 0 ? state_->tick - s.freeTick : 0;
        const bool visible = !free || since <= 96;
        return DrillHoldDot{{0.0, 3.0, -23.2}, 1.5, !free, free, visible};
    }
    if (!state_->holdDot) return std::nullopt;
    const auto& s = *state_->holdDot;
    const bool free = !s.wait || s.phase == State::HoldDotState::Phase::lead;
    const std::int64_t since = s.freeTick ? state_->tick - *s.freeTick : 0;
    const bool visible = !free
        || (s.green == State::HoldDotState::Green::always ? true
            : s.green == State::HoldDotState::Green::bot ? (!s.seenTick && since <= 1280)
            : (since <= 96));
    return DrillHoldDot{s.pos, s.deg, s.wait, free, visible};
}
std::vector<Vec3> DrillRound::copycat_rockets() const
{
    std::vector<Vec3> out;
    for (const auto& [id, cc] : state_->copycats) {
        if (cc.rocketActive) out.push_back(cc.rocketPos);
    }
    if (state_->razeIntercept && state_->razeIntercept->rocketActive) {
        out.push_back(state_->razeIntercept->rocketPos);
    }
    return out;
}
std::vector<std::pair<Vec3, std::int64_t>> DrillRound::copycat_booms() const
{
    std::vector<std::pair<Vec3, std::int64_t>> out;
    for (const auto& [id, cc] : state_->copycats) {
        if (cc.boomPos && cc.boomTick >= 0) out.emplace_back(*cc.boomPos, cc.boomTick);
    }
    if (state_->razeIntercept && state_->razeIntercept->boomPos && state_->razeIntercept->boomTick >= 0) {
        out.emplace_back(*state_->razeIntercept->boomPos, state_->razeIntercept->boomTick);
    }
    return out;
}
std::vector<Vec3> DrillRound::intercept_satchels() const
{
    std::vector<Vec3> out;
    if (state_->razeIntercept) {
        for (const auto& p : state_->razeIntercept->packs) {
            if (p.thrown && !p.done) out.push_back(p.pos);
        }
    }
    return out;
}
bool DrillRound::track_enemy_outline() const
{
    return state_->drill.doc.rules.extras.value("trackEnemyOutline", false);
}
std::optional<DrillIsoDuel> DrillRound::iso_duel() const
{
    if (!state_->isoDuel.enabled) return std::nullopt;
    const auto& d = state_->isoDuel;
    return DrillIsoDuel{state_->iso_duel_elapsed(), d.dropAt, d.timeout, d.result, d.resultAt, d.duels};
}
std::optional<nlohmann::json> DrillRound::take_drain() { return state_->take_drain(); }
std::optional<DrillRound::TrackOn> DrillRound::track_on() const { return state_->trackOn; }

bool DrillRound::has_drop_blocks() const
{
    return !state_->dropCollisionRanges.empty() || !state_->dropProjectileRanges.empty();
}
std::vector<std::pair<std::size_t, std::size_t>> DrillRound::hidden_block_ranges() const
{
    std::vector<std::pair<std::size_t, std::size_t>> out;
    for (const auto& r : state_->dropCollisionRanges) {
        if (!r.active) out.emplace_back(r.first, r.end);
    }
    return out;
}
std::vector<std::pair<std::size_t, std::size_t>> DrillRound::hidden_projectile_block_ranges() const
{
    std::vector<std::pair<std::size_t, std::size_t>> out;
    for (const auto& r : state_->dropProjectileRanges) {
        if (!r.active) out.emplace_back(r.first, r.end);
    }
    return out;
}
std::span<const DrillBot> DrillRound::bots() const { return state_->views; }
std::span<const DrillSpawn> DrillRound::spawns() const { return state_->spawns; }
std::span<const DrillEnemyShot> DrillRound::enemy_shots() const { return state_->enemyShots; }
double DrillRound::health() const { return state_->health; }
std::optional<double> DrillRound::armor() const
{
    return state_->armorMax > 0 ? std::optional(state_->armor) : std::nullopt;
}
double DrillRound::armor_max() const { return state_->armorMax; }
bool DrillRound::buy_armor(std::string_view kind) { return state_->buy_armor(kind); }
bool DrillRound::buy_skill(std::string_view kind) { return state_->buy_skill(kind); }
std::string_view DrillRound::armor_kind() const { return state_->armorKind; }
std::span<const PelletResult> DrillRound::pellets() const { return state_->resolved.pellets; }
std::span<const DrillHit> DrillRound::hits() const { return state_->hits; }
std::span<const DrillMeleeHit> DrillRound::melee_hits() const { return state_->meleeHits; }
std::optional<DrillRound::RopeHint> DrillRound::rope_hint() const { return state_->rope_hint(); }
std::span<const DrillFlash> DrillRound::flashes() const { return state_->flashes; }
std::span<const DrillFlashThrow> DrillRound::flash_throws() const { return state_->flashThrows; }
const DrillBlind& DrillRound::blind() const { return state_->blind; }
bool DrillRound::nearsight() const { return state_->nearsight; }
const FlashRules& DrillRound::flash_rules() const { return state_->tuning.flash; }
const AbilityView& DrillRound::abilities() const { return state_->abilityView; }
const AbilityState& DrillRound::ability_state() const { return state_->ability; }
const CloudburstRules& DrillRound::cloudburst_rules() const { return state_->abilityRules.jett.cloudburst; }
std::span<const AbilityEvent> DrillRound::ability_events() const
{
    return state_->abilityEvents;
}
std::optional<AimTargetResult> DrillRound::best_aim_target(const AimTargetQuery& query,
                                                             ViewAngles referenceView) const
{
    return state_->best_aim_target(query, referenceView);
}
bool DrillRound::can_wallbang(std::uint32_t botId, Vec3 targetPt, double minDmg, bool pierceAllWalls) const
{
    return state_->can_wallbang(botId, targetPt, minDmg, pierceAllWalls);
}
void DrillRound::set_network_mode(bool enabled, bool hideAiBots)
{
    state_->networkMode = enabled;
    state_->networkHideAi = hideAiBots;
    if (!enabled) {
        std::erase_if(state_->actors, [](const Bot& b) { return is_net_peer_id(b.view.id); });
        state_->pvpDead = false;
        state_->pvpRespawnSeconds = 0.0;
        state_->pvpSpawnProtectRemaining = 0.0;
        for (auto& slot : state_->netPeers) {
            slot.prevAlive = false;
            slot.spawnProtected = false;
            slot.userId.clear();
        }
    } else if (state_->armor <= 0.0 && state_->armorMax <= 0.0) {
        state_->armor = state_->armorMax = 50.0;
        state_->armorAbsorb = 0.66;
    }
}
void DrillRound::set_network_peer(const std::optional<NetworkPeerSnapshot>& peer)
{
    if (!peer || !peer->active) {
        set_network_peers({});
        return;
    }
    NetworkPeerSnapshot single = *peer;
    single.peerId = kNetPeerBotId;
    set_network_peers(std::span<const NetworkPeerSnapshot>(&single, 1));
}
void DrillRound::set_network_peers(std::span<const NetworkPeerSnapshot> peers)
{
    std::array<bool, kMaxNetPeers> seen{};
    for (std::size_t idx = 0; idx < peers.size() && idx < kMaxNetPeers; ++idx) {
        const auto& p = peers[idx];
        if (!p.active) continue;
        std::size_t slotIdx = idx;
        if (is_net_peer_id(p.peerId)) {
            slotIdx = static_cast<std::size_t>(p.peerId - kNetPeerBotId);
        }
        if (slotIdx >= kMaxNetPeers) continue;
        seen[slotIdx] = true;
        const std::uint32_t botId = kNetPeerBotId + static_cast<std::uint32_t>(slotIdx);
        auto& slot = state_->netPeers[slotIdx];
        slot.userId = p.id;
        slot.name = p.name.empty() ? std::format("Player {}", slotIdx + 1) : p.name;
        slot.look = p.look.empty() ? "jett" : p.look;
        slot.weapon = p.weapon.empty() ? "vandal" : p.weapon;
        slot.spawnProtected = p.spawnProtected || p.spawnProtectSeconds > 0.0;
        slot.actor.id = "net_peer";
        slot.actor.name = slot.name;
        slot.actor.body.shape = BodyShape::humanoid;
        slot.actor.body.headSize = 1.0;
        slot.actor.body.look = slot.look;
        slot.actor.body.weapon = slot.weapon;
        slot.actor.body.weaponPose = p.ads ? std::string("ads") : std::string("hip");

        if (p.alive && !slot.prevAlive) {
            ++slot.bornGen;
        }
        slot.prevAlive = p.alive;

        auto it = std::ranges::find_if(state_->actors, [&](const Bot& b) { return b.view.id == botId; });
        if (it == state_->actors.end()) {
            Bot b;
            b.actor = &slot.actor;
            b.view.id = botId;
            b.view.templateId = slot.actor.id;
            state_->actors.push_back(std::move(b));
            it = std::prev(state_->actors.end());
        }
        it->actor = &slot.actor;
        auto& v = it->view;
        v.id = botId;
        v.templateId = slot.actor.id;
        v.spawnerId = slot.name;
        v.body = &slot.actor.body;
        v.position = p.position;
        v.home = p.position;
        v.offset = {};
        v.yaw = p.yaw;
        v.pitch = p.pitch;
        v.scale = 1.0;
        v.crouch = std::clamp(p.crouch, 0.0, 1.0);
        v.health = p.health;
        v.armor = p.armor;
        v.alive = p.alive;
        v.visible = p.alive;
        v.bornTick = slot.bornGen;
        v.armed = true;
        v.reloading = p.reloading;
        v.airborne = !p.grounded;
        v.airPhase = p.airPhase;
        v.airTime = p.airTime;
        v.poseMoving = p.moving;
        v.poseRunning = p.moving;
        v.walkTime = p.walkTime;
        v.walkVelocity = p.velocity;
        v.hasWalkVelocity = true;
        v.shotSerial = p.shotSerial;
    }

    for (std::size_t slotIdx = 0; slotIdx < kMaxNetPeers; ++slotIdx) {
        if (seen[slotIdx]) continue;
        const std::uint32_t botId = kNetPeerBotId + static_cast<std::uint32_t>(slotIdx);
        std::erase_if(state_->actors, [&](const Bot& b) { return b.view.id == botId; });
        state_->netPeers[slotIdx].prevAlive = false;
        state_->netPeers[slotIdx].spawnProtected = false;
        state_->netPeers[slotIdx].userId.clear();
    }
}
void DrillRound::set_pvp_spawn_protect_duration(double seconds)
{
    state_->pvpSpawnProtectDuration = std::max(0.0, seconds);
}
void DrillRound::activate_pvp_spawn_protection(double seconds)
{
    state_->pvpSpawnProtectRemaining = std::max(state_->pvpSpawnProtectRemaining, std::max(0.0, seconds));
}
double DrillRound::pvp_spawn_protect_remaining() const noexcept
{
    return state_->pvpSpawnProtectRemaining;
}
bool DrillRound::is_network_peer_protected(std::uint32_t peerId) const noexcept
{
    if (!is_net_peer_id(peerId)) return false;
    const std::size_t idx = static_cast<std::size_t>(peerId - kNetPeerBotId);
    return idx < kMaxNetPeers && state_->netPeers[idx].spawnProtected;
}
std::string DrillRound::network_peer_user_id(std::uint32_t peerId) const
{
    if (!is_net_peer_id(peerId)) return {};
    const std::size_t idx = static_cast<std::size_t>(peerId - kNetPeerBotId);
    return idx < kMaxNetPeers ? state_->netPeers[idx].userId : std::string{};
}
std::vector<NetworkHitDealt> DrillRound::drain_network_hits()
{
    auto out = std::move(state_->netHitsOut);
    state_->netHitsOut.clear();
    return out;
}
bool DrillRound::apply_network_damage(double damage, Vec3 fromOrigin, HitZone zone, bool godMode)
{
    if (!state_->networkMode || state_->pvpDead || godMode || state_->pvpSpawnProtectRemaining > 0.0 || damage <= 0.0) {
        return false;
    }
    const double dealt = state_->take_damage(damage);
    DrillEnemyShot ev{};
    ev.id = kNetPeerBotId;
    ev.hit = dealt > 0.0;
    ev.zone = zone;
    ev.damage = dealt;
    ev.distance = glm::length(state_->player.position - fromOrigin);
    ev.origin = fromOrigin;
    const Vec3 delta = state_->player.position - fromOrigin;
    const double dl = glm::length(delta);
    ev.direction = dl > 1e-4 ? (delta / dl) : Vec3{0, 0, -1};
    state_->record_enemy_shot(std::move(ev));
    if (state_->health <= 0.0) {
        state_->pvpDead = true;
        state_->pvpRespawnSeconds = 2.0;
        state_->health = 0.0;
        ++state_->pvpDeaths;
    }
    return dealt > 0.0;
}
void DrillRound::pvp_respawn_at(Vec3 pos, double yawRad)
{
    state_->pvp_respawn_at(pos, yawRad);
}
bool DrillRound::pvp_dead() const noexcept
{
    return state_->pvpDead;
}
double DrillRound::pvp_respawn_remaining() const noexcept
{
    return state_->pvpRespawnSeconds;
}
void DrillRound::set_bot_match(const BotMatchConfig& cfg)
{
    state_->set_bot_match(cfg);
}
void DrillRound::restart_bot_match(bool resetScores)
{
    if (state_->botMatchCfg.enabled) {
        state_->start_cs_round(resetScores, state_->botMatchCfg.teleportOnRoundStart);
    }
}
BotMatchStatus DrillRound::bot_match_status() const
{
    return state_->botMatchStatus;
}
bool DrillRound::consume_bot_match_spawn(Vec3& outPos, double& outYawRad)
{
    if (!state_->csHasPendingPlayerSpawn) return false;
    outPos = state_->csPendingPlayerSpawn;
    outYawRad = state_->csPendingPlayerYaw;
    state_->csHasPendingPlayerSpawn = false;
    return true;
}
bool DrillRound::consume_bot_match_round_reset()
{
    if (!state_->csPendingRoundResetAmmo) return false;
    state_->csPendingRoundResetAmmo = false;
    return true;
}
std::vector<BacktrackGhost> DrillRound::backtrack_ghosts() const
{
    std::vector<BacktrackGhost> out;
    if (!state_->assistBacktrack) return out;
    const std::int64_t maxAgeTicks = std::max<std::int64_t>(
        1, static_cast<std::int64_t>(std::llround((state_->assistBacktrackMs / 1000.0) * tick_rate)));
    for (const auto& bot : state_->actors) {
        if (!bot.view.alive || !bot.view.visible) continue;
        const auto it = state_->botHistory.find(bot.view.id);
        if (it == state_->botHistory.end() || it->second.empty()) continue;
        const auto& hist = it->second;
        const std::size_t step = std::max<std::size_t>(1, hist.size() / 4);
        for (std::size_t idx = 0; idx < hist.size(); idx += step) {
            const auto& e = hist[idx];
            if (e.bornTick != bot.view.bornTick) continue;
            const std::int64_t ageT = state_->tick - e.tick;
            if (ageT > 0 && ageT <= maxAgeTicks) {
                out.push_back({bot.view.id, e.head, e.pose.position,
                               static_cast<double>(ageT) * tick_seconds});
            }
        }
    }
    return out;
}
const ProjectileWorld& DrillRound::projectile_world() const { return state_->projectiles; }
void DrillRound::coast(const DrillInput& input) { (void)input; }
std::span<const DrillBotSound> DrillRound::bot_sounds() const { return state_->botSounds; }
std::vector<DrillRound::CopycatSmoke> DrillRound::copycat_smokes() const
{
    return {};
}
DrillRazeFx DrillRound::raze_intercept_fx() const
{
    DrillRazeFx out;
    if (state_->razeIntercept && state_->razeIntercept->active) {
        const auto& s = *state_->razeIntercept;
        out.actorId = s.actorId;
        out.attempt = s.attempt;
        for (std::size_t i = 0; i < s.packs.size(); ++i) {
            const auto& p = s.packs[i];
            if (p.thrown && !p.done) {
                out.satchels.push_back({p.pos, static_cast<std::uint32_t>(i), s.now >= p.stickT + 1.5, s.now >= p.stickT});
            }
        }
        // raze-satchel-fx-v1 (raze-intercept-display.mjs: vfx.satchelBoom; armed = boomT-stickT >= 1.5).
        for (const auto& p : s.packs) {
            if (p.done && p.boomTick >= 0) {
                out.satchelBooms.push_back({p.to, p.boomTick, p.boomT - p.stickT >= 1.5});
            }
        }
        if (s.rocketActive) {
            out.rocket = DrillRazeFx::Rocket{s.rocketPos, s.rocketDir, s.rocketBorn};
        }
        if (s.boomPos && s.boomTick >= 0) {
            out.rocketBoom = DrillRazeFx::Boom{*s.boomPos, s.boomTick, false};
        }
    }
    return out;
}

}
