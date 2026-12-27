#pragma once

#include <cstddef>
#include <cstdint>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

struct ID3D11Device;
struct ID3D11DeviceContext;

// BlupBlup Internal Plugin SDK (C ABI v1)
// Allows external C/C++ DLLs (injected or loaded via --plugin=<path>) to hook
// D3D11/Win32 overlay rendering and per-tick simulation overrides without any
// cheat code existing inside aimval-engine.exe.

#define BLUP_PLUGIN_SDK_VERSION 1u

extern "C" {

struct BlupVec3 {
    double x;
    double y;
    double z;
};

struct BlupCameraState {
    float eye[3];
    float yaw_rad;
    float pitch_rad;
    float fov_deg;
    float screen_w;
    float screen_h;
    BlupVec3 local_feet;
    float sim_yaw_rad;
    double local_health;
    double local_max_health;
    double local_armor;
    bool local_dead;
    bool in_match;
    bool is_sniper_unscoped;
    bool on_ground;
    double speed_mps;
    float recoil_yaw_rad;
    float recoil_pitch_rad;
    float hitmarker_age;
    float kill_flash_age;
    bool hitmarker_headshot;
    bool hitmarker_kill;
    char weapon_name[64];
    bool input_suppressed;
};

struct BlupTargetInfo {
    std::uint32_t id;
    bool is_sphere;
    bool visible;
    bool is_ally;
    bool reloading;
    bool airborne;
    bool scoped;
    bool carrying_spike;
    bool planting_spike;
    bool spawn_protected;
    double health;
    double max_health;
    double armor;
    double distance;
    float radius;
    double yaw_rad;
    double pitch_rad;
    BlupVec3 feet;
    BlupVec3 head;
    BlupVec3 velocity;
    char name[48];
    char weapon_name[48];
    BlupVec3 joints[20];
    std::uint32_t joint_count;
};

struct BlupAssistOverride {
    bool enabled;
    bool menu_captures_input;
    bool hide_game_crosshair;

    // Combat / Aimbot
    bool silent_aim;
    bool aim_lock;
    int target_mode;
    int hitbox_mode;
    float fov_degrees;
    float aim_smooth;
    bool vis_check;
    bool auto_wall;
    float min_damage;
    bool multipoint_head;
    bool baim_low_hp;
    float baim_hp_threshold;
    bool auto_fire;
    bool auto_stop;
    bool auto_scope;
    bool rapid_fire;
    float fire_rate_scale;
    bool no_recoil;
    bool no_spread;
    bool infinite_ammo;
    bool force_limited_ammo;
    bool instant_equip;
    double hitbox_scale;
    bool resolver;
    bool double_tap;
    bool backtrack;
    float backtrack_ms;
    bool knife_aura;
    float damage_multiplier;
    bool pierce_all_walls;
    bool unlimited_abilities;
    bool freeze_bots;
    bool no_enemy_fire;
    bool triggerbot;
    bool trigger_head_only;

    // Movement & Exploit
    bool bhop;
    int auto_strafe;
    float speed_multiplier;
    bool fast_stop;
    bool omni_sprint;
    bool no_hit_slow;
    bool no_land_slow;
    bool fake_duck;
    bool slow_walk;
    float slow_walk_speed;
    bool god_mode;
    bool pause_timer;
    float time_scale;

    // Anti-Aim & Camera
    bool anti_aim_sim;
    bool anti_aim_visual;
    double aa_yaw_rad;
    double aa_pitch_rad;
    bool third_person;
    float tp_distance;
    float tp_right;
    float tp_up;
    bool tp_allow_ads;
    bool tp_crosshair_fix;
    bool fov_override_enabled;
    float fov_override;
    bool vm_fov_override_enabled;
    float vm_fov_override;
    bool aspect_override_enabled;
    float aspect_ratio;

    // Atmosphere & Chams
    bool chams_enabled;
    int chams_style;
    bool chams_xqz;
    bool chams_local;
    bool chams_targets;
    float chams_vis_rgba[4];
    float chams_occ_rgba[4];
    float chams_local_rgba[4];
    bool night_mode;
    float night_brightness;
    bool no_fog;
    bool custom_fog;
    float fog_near;
    float fog_far;
    float sky_rgb[3];
    bool no_flash;
    bool no_smoke;
    bool custom_tracers;
    float tracer_rgb[3];
};

struct BlupPluginCallbacksV1 {
    std::uint32_t struct_size;
    void* user_data;
    void (*on_overlay_present)(void* user_data, float screen_w, float screen_h);
    void (*on_wndproc)(void* user_data, HWND hwnd, unsigned msg, std::uintptr_t wparam,
                       std::intptr_t lparam, bool* handled);
    void (*on_tick_assist)(void* user_data, const BlupCameraState* cam,
                           const BlupTargetInfo* targets, std::size_t target_count,
                           BlupAssistOverride* out_assist, float dt_sec);
    void (*on_unload)(void* user_data);
};

struct BlupPluginApiV1 {
    std::uint32_t sdk_version;
    HWND (*get_window_hwnd)();
    ID3D11Device* (*get_d3d11_device)();
    ID3D11DeviceContext* (*get_d3d11_context)();
    bool (*register_callbacks)(const BlupPluginCallbacksV1* callbacks);
    void (*unregister_callbacks)(const BlupPluginCallbacksV1* callbacks);
    bool (*world_to_screen)(const BlupCameraState* cam, BlupVec3 world, float* out_x, float* out_y);
};

using BlupGetPluginApiFn = const BlupPluginApiV1* (*)();
using BlupPluginInitFn = bool (*)(const BlupPluginApiV1* api);

} // extern "C"
