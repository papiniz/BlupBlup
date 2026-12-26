#pragma once

#include "cheat_state.hpp"

struct ImDrawList;
struct ImFont;

namespace aimval {

class MpBridge;

struct CheatFonts {
    ImFont* heading = nullptr;
    ImFont* label = nullptr;
    ImFont* value = nullptr;
};

void draw_cheat_esp_and_hud(ImDrawList* draw, float width, float height,
                            const EspFrameData& data, const CheatSettings& cfg,
                            float fps, const CheatFonts& fonts);

void draw_cheat_menu(CheatSettings& cfg, const CheatFonts& fonts, float screen_w, float screen_h,
                     CheatStore::ConfigAction* out_config_action = nullptr,
                     const std::string& config_status = {},
                     MpBridge* mp_bridge = nullptr);

} // namespace aimval
