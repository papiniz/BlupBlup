#pragma once

#include "av/render/static_map.hpp"
#include "av/sim/drill_round.hpp"

namespace aimval {

// Legitimate match-state overlay data rendered cleanly inside Overlay::draw (bombsite pins & spike timer).
struct MatchSiteMarkers {
    av::MapCamera camera{};
    av::sim::BotMatchStatus bot_match{};
    bool show_site_markers = true;
    bool active = false;
};

struct BotMatchRuntimeConfig {
    bool bm_enabled = false;
    int bm_bot_count = 5;
    int bm_rank = 5;
    int bm_mode = 0; // 0 = CS Spike, 2 = FFA, 3 = 5v5
    int bm_site = 0;
    int bm_weapon_mode = 0;
    float bm_move_speed = 1.0f;
    float bm_spike_fuse = 45.0f;
    bool bm_bots_plant = true;
    bool bm_teleport_spawn = true;
    bool bm_show_site_markers = true;
    bool bm_spectate_on_death = true;
    bool bm_pending_restart = false;
};

} // namespace aimval
