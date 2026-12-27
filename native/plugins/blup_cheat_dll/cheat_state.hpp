#pragma once

#include "../../sdk/blup_plugin_sdk.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace av::sim {
struct Vec3 {
    double x{};
    double y{};
    double z{};
    Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const noexcept { return {x * s, y * s, z * s}; }
};
struct BacktrackGhost {
    Vec3 head{};
    Vec3 feet{};
    double ageSeconds{};
};
struct DrillBodies {
    static constexpr std::size_t shapeCount = 20;
};
} // namespace av::sim

namespace av {
struct MapCamera {
    std::array<float, 3> eye{};
    float yaw{};
    float pitch{};
    float roll{};
    float fov_16_9{103.0f};
};
inline std::array<float, 3> map_forward(float yaw, float pitch) noexcept
{
    const float cp = std::cos(pitch);
    return {-std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp};
}
} // namespace av

namespace aimval {

struct Keybind {
    int vk = 0;   // Windows Virtual-Key code (0 = unbound)
    int mode = 0; // 0 = Always (follows checkbox), 1 = Hold (Basili Tut), 2 = Toggle
};

struct ActiveKeybindHudItem {
    std::string name;
    int mode = 0; // 1 = Hold, 2 = Toggle
};

struct BulletImpactMarker {
    av::sim::Vec3 point{};
    bool hit_bot = false;
    float age_seconds = 0.0f;
};

struct HitLogHudEntry {
    std::string text;
    bool headshot = false;
    bool kill = false;
    float age_seconds = 0.0f;
};

struct CheatSettings {
    bool menu_open = false;
    bool watermark = false;
    bool show_keybind_list = true;
    bool rainbow_mode = false;
    float rainbow_speed = 0.70f;

    // 1. Rage / Aimbot & Exploits
    bool aim_enabled = false;
    int aim_mode = 1;        // 0 = Aim Lock, 1 = Silent Aim, 2 = Hybrid (Lock + Silent)
    int aim_target_mode = 0; // 0 = Crosshair FOV, 1 = Closest Distance, 2 = Lowest HP
    int aim_hitbox = 0;      // 0 = Head, 1 = Body, 2 = Multipoint (Head > Body)
    float aim_fov = 360.0f;  // 1..360 deg (360 = full sphere)
    float aim_smooth = 1.0f; // 1.0 = instant snap .. 25.0 = smooth
    bool aim_vis_check = true;
    bool aim_autowall = false;
    float aim_min_damage = 10.0f;
    bool aim_multipoint_head = true;
    bool aim_baim_low_hp = false;
    float aim_baim_hp = 50.0f;
    bool aim_autofire = false;
    bool aim_autostop = false;
    bool aim_autoscope = false;
    bool aim_rapidfire = false;
    float aim_firerate_scale = 2.0f;
    bool aim_no_recoil = false;
    bool aim_no_spread = false;
    bool aim_infinite_ammo = false;
    bool limited_ammo_override = false;
    bool aim_instant_equip = false;
    bool hitbox_scale_enabled = false;
    float hitbox_scale = 1.45f;
    bool resolver_enabled = false;
    bool double_tap = false;
    bool backtrack_enabled = false;
    float backtrack_ms = 200.0f;
    bool knife_aura = false;
    float damage_multiplier = 1.0f;
    bool pierce_all_walls = false;
    bool unlimited_abilities = false;
    bool freeze_bots = false;
    bool no_enemy_fire = false;
    bool draw_fov = true;
    std::array<float, 4> fov_color{1.0f, 0.27f, 0.36f, 0.75f};

    // Triggerbot
    bool trigger_enabled = false;
    bool trigger_head_only = false;

    // Spinbot & Anti-Aim
    bool aa_enabled = false;
    bool aa_apply_to_sim = true;
    bool aa_at_targets = true;
    int aa_pitch = 1; // 0 = Off, 1 = Down (89), 2 = Up (-89), 3 = Zero, 4 = Jitter
    int aa_yaw = 2;   // 0=Off, 1=Back(180), 2=Spinbot, 3=Jitter, 4=Random, 5=Tank Sway, 6=Desync Flip(90/-90), 7=Left(-90), 8=Right(+90)
    float aa_spin_speed = 1080.0f;
    float aa_jitter_range = 65.0f;
    float aa_yaw_offset = 0.0f; // manual base trim in degrees
    bool aa_arrows = true;

    // 2. ESP, Radar & HUD Telemetry
    bool esp_enabled = false;
    int esp_box_mode = 2; // 0 = Off, 1 = Full Box, 2 = Corner Box
    bool esp_3d_box = false;
    bool esp_fill_box = true;
    bool esp_skeleton = true;
    bool esp_head_dot = true;
    bool esp_health_bar = true;
    bool esp_name = true;
    bool esp_distance = true;
    bool esp_flags = true;
    bool esp_wallbang_flag = true;
    bool esp_snaplines = false;
    int esp_snapline_origin = 0; // 0 = Bottom, 1 = Center, 2 = Top
    bool esp_oof_arrows = true;
    bool esp_spheres = true;
    bool esp_bullet_impacts = false;
    bool esp_hitmarker = true;
    bool esp_backtrack_trail = true;
    bool esp_eye_lasers = false;
    bool esp_velocity_vector = false;
    bool esp_footstep_rings = false;
    bool sniper_crosshair = true;
    bool recoil_crosshair = false;
    bool spinning_crosshair = false;
    float spinning_crosshair_speed = 240.0f;
    bool show_hit_logs = false;
    bool show_velocity_hud = false;
    bool show_bot_roster = false;
    bool show_fps_graph = false;
    bool kill_effect_tint = false;
    std::array<float, 4> esp_vis_color{0.15f, 0.96f, 0.58f, 1.0f};
    std::array<float, 4> esp_occ_color{1.0f, 0.22f, 0.36f, 1.0f};
    std::array<float, 4> esp_skel_color{0.92f, 0.95f, 1.0f, 0.90f};
    std::array<float, 4> esp_snap_color{1.0f, 0.27f, 0.36f, 0.65f};
    std::array<float, 4> impact_color{0.25f, 0.78f, 1.0f, 0.85f};

    // 2D Minimap Radar
    bool radar_enabled = false;
    bool radar_rotate = true;
    bool radar_show_fov = true;
    bool radar_show_names = false;
    float radar_range = 42.0f;
    float radar_size = 180.0f;
    float radar_x = 18.0f;
    float radar_y = 140.0f;
    float radar_alpha = 0.88f;

    // 3. Chams & World Atmosphere
    bool chams_enabled = false;
    int chams_style = 1; // 0 = Flat, 1 = Fresnel Glow, 2 = Textured Tint, 3 = Wireframe
    bool chams_xqz = true;
    bool chams_local = false;
    bool chams_targets = true;
    std::array<float, 4> chams_vis_color{0.10f, 0.95f, 0.55f, 0.92f};
    std::array<float, 4> chams_occ_color{1.00f, 0.16f, 0.38f, 0.85f};
    std::array<float, 4> chams_local_color{0.35f, 0.65f, 1.00f, 0.85f};
    bool night_mode = false;
    float night_brightness = 0.25f;
    bool no_fog = false;
    bool custom_fog = false;
    float fog_near = 8.0f;
    float fog_far = 36.0f;
    std::array<float, 4> world_sky_color{0.05f, 0.07f, 0.14f, 1.0f};

    // 4. Third Person & Camera
    bool third_person = false;
    float tp_distance = 2.75f;
    float tp_right = 0.0f; // Centered behind player by default
    float tp_up = 0.28f;
    bool tp_allow_ads = true;
    bool tp_crosshair_fix = true; // Shoots & triggers straight toward TP center crosshair target
    bool tp_show_converge_dot = true;
    bool fov_override_enabled = false;
    float fov_override = 112.0f;
    bool vm_fov_override_enabled = false;
    float vm_fov_override = 86.0f;
    bool aspect_override_enabled = false;
    float aspect_ratio = 1.333f; // e.g. 4:3 = 1.333

    // 5. Movement & Combat QoL
    bool bhop_enabled = false;
    int auto_strafe = 0; // 0 = Off, 1 = Directional, 2 = Rage
    float speed_multiplier = 1.0f;
    bool no_hit_slow = false;
    bool no_land_slow = false;
    bool fast_stop = false;
    bool omni_sprint = false;
    bool fake_duck = false;
    bool slow_walk = false;
    float slow_walk_speed = 0.45f;
    bool god_mode = false;
    bool pause_timer = false;
    bool no_flash = false;
    bool no_smoke = false;
    bool custom_tracers = false;
    float time_scale = 1.0f;
    std::array<float, 4> tracer_color{0.98f, 0.24f, 0.45f, 1.0f};

    // BlupBlup Experience: Hurt Vignette, Spectator, Wall Spray Key & Active Spray Id
    bool hurt_vignette_enabled = true;
    bool bm_spectate_on_death = true;
    std::string wall_spray_id = "cat-stare";
    Keybind kb_spray{'Y', 1};
    Keybind kb_chat{0x0D /* VK_RETURN */, 0};

    // 6. Keybinds (Aimbot & Trigger default to Hold-friendly mode when bound!)
    Keybind kb_menu{0x2D /* VK_INSERT */, 2};
    Keybind kb_aim{0, 1};
    Keybind kb_trigger{0, 1};
    Keybind kb_aa{0, 0};
    Keybind kb_aa_left{0, 1};
    Keybind kb_aa_right{0, 1};
    Keybind kb_aa_back{0, 1};
    Keybind kb_esp{0, 0};
    Keybind kb_chams{0, 0};
    Keybind kb_third_person{'V', 2};
    Keybind kb_speed{0, 0};
    Keybind kb_fake_duck{0, 1};
    Keybind kb_slow_walk{0, 1};

    // 7. CS Bot Match & Spike
    bool bm_enabled = false;
    int bm_bot_count = 5;        // 1..10
    int bm_rank = 5;             // 0=Off .. 9=Radiant
    int bm_mode = 0;             // 0=CS Spike Mode, 1=Roaming DM
    int bm_site = 0;             // 0=Auto/Rotate, 1=Site A, 2=Site B
    int bm_weapon_mode = 0;      // 0=Mixed, 1=Vandal, 2=Phantom, 3=Operator, 4=Sheriff
    float bm_move_speed = 1.0f;  // 0.5x..1.6x
    float bm_spike_fuse = 45.0f; // 20..60s
    bool bm_bots_plant = true;
    bool bm_teleport_spawn = true;
    bool bm_show_site_markers = true;
    Keybind kb_defuse{'E', 1};
    bool bm_pending_restart = false;

    // 8. BlupBlup Crosshair Studio
    bool xhair_override = false;
    int xhair_preset = 0; // 0=Custom, 1=TenZ Cyan, 2=ScreaM Dot, 3=cNed Static, 4=s1mple Green, 5=BlupBlup Bubble, 6=T-Shape
    float xhair_length = 4.0f;
    float xhair_thickness = 2.0f;
    float xhair_gap = 2.0f;
    float xhair_opacity = 0.95f;
    bool xhair_t_style = false;
    bool xhair_dot = false;
    float xhair_dot_size = 2.0f;
    bool xhair_outlines = true;
    float xhair_outline_thickness = 1.0f;
    bool xhair_dynamic_move = false;
    bool xhair_dynamic_fire = false;
    bool xhair_follow_recoil = false;
    bool xhair_hit_flash = true;
    bool xhair_ring = false;
    float xhair_ring_radius = 11.0f;
    std::array<float, 4> xhair_color{0.22f, 0.88f, 0.98f, 1.0f};
    float xhair_sniper_dot_size = 2.0f;

    void apply_crosshair_preset(int preset) noexcept
    {
        xhair_override = true;
        xhair_preset = preset;
        switch (preset) {
        case 1: // TenZ Cyan
            xhair_length = 4.0f; xhair_thickness = 2.0f; xhair_gap = 2.0f; xhair_opacity = 1.0f;
            xhair_t_style = false; xhair_dot = false; xhair_outlines = false;
            xhair_dynamic_move = false; xhair_dynamic_fire = false; xhair_ring = false;
            xhair_color = {0.0f, 1.0f, 1.0f, 1.0f};
            break;
        case 2: // ScreaM Crisp Dot
            xhair_length = 0.0f; xhair_thickness = 2.0f; xhair_gap = 0.0f; xhair_opacity = 0.0f;
            xhair_t_style = false; xhair_dot = true; xhair_dot_size = 3.0f; xhair_outlines = true; xhair_outline_thickness = 1.0f;
            xhair_dynamic_move = false; xhair_dynamic_fire = false; xhair_ring = false;
            xhair_color = {0.0f, 1.0f, 1.0f, 1.0f};
            break;
        case 3: // cNed 1-3-2-2 Static
            xhair_length = 3.0f; xhair_thickness = 2.0f; xhair_gap = 2.0f; xhair_opacity = 1.0f;
            xhair_t_style = false; xhair_dot = false; xhair_outlines = false;
            xhair_dynamic_move = false; xhair_dynamic_fire = false; xhair_ring = false;
            xhair_color = {1.0f, 1.0f, 1.0f, 1.0f};
            break;
        case 4: // s1mple Classic Green
            xhair_length = 5.0f; xhair_thickness = 2.0f; xhair_gap = 2.0f; xhair_opacity = 1.0f;
            xhair_t_style = false; xhair_dot = true; xhair_dot_size = 1.0f; xhair_outlines = true; xhair_outline_thickness = 1.0f;
            xhair_dynamic_move = false; xhair_dynamic_fire = false; xhair_ring = false;
            xhair_color = {0.15f, 1.0f, 0.25f, 1.0f};
            break;
        case 5: // BlupBlup Bubble Dynamic
            xhair_length = 5.0f; xhair_thickness = 2.0f; xhair_gap = 3.0f; xhair_opacity = 0.95f;
            xhair_t_style = false; xhair_dot = true; xhair_dot_size = 2.0f; xhair_outlines = true; xhair_outline_thickness = 1.0f;
            xhair_dynamic_move = true; xhair_dynamic_fire = true; xhair_ring = true; xhair_ring_radius = 12.0f; xhair_hit_flash = true;
            xhair_color = {0.22f, 0.88f, 0.98f, 1.0f};
            break;
        case 6: // T-Shape Pro
            xhair_length = 4.0f; xhair_thickness = 2.0f; xhair_gap = 2.0f; xhair_opacity = 1.0f;
            xhair_t_style = true; xhair_dot = true; xhair_dot_size = 2.0f; xhair_outlines = true; xhair_outline_thickness = 1.0f;
            xhair_dynamic_move = false; xhair_dynamic_fire = false; xhair_ring = false;
            xhair_color = {0.98f, 0.92f, 0.25f, 1.0f};
            break;
        default: break;
        }
    }

    [[nodiscard]] bool any_gameplay_mod() const noexcept
    {
        return bm_enabled || aim_enabled || trigger_enabled || aa_enabled || esp_enabled ||
               chams_enabled || third_person || fov_override_enabled ||
               vm_fov_override_enabled || aspect_override_enabled || radar_enabled ||
               bhop_enabled || auto_strafe > 0 || speed_multiplier > 1.01f ||
               fast_stop || omni_sprint || no_hit_slow || no_land_slow ||
               fake_duck || slow_walk || god_mode || pause_timer || no_flash || no_smoke ||
               aim_no_recoil || aim_no_spread || aim_rapidfire ||
               aim_infinite_ammo || limited_ammo_override || aim_instant_equip ||
               hitbox_scale_enabled || resolver_enabled || double_tap || backtrack_enabled ||
               knife_aura || damage_multiplier > 1.01f || pierce_all_walls ||
               unlimited_abilities || freeze_bots || no_enemy_fire ||
               night_mode || custom_fog || no_fog ||
               time_scale < 0.99f || time_scale > 1.01f;
    }

    struct ResolvedBinds {
        bool aim = false;
        bool trigger = false;
        bool aa = false;
        bool esp = false;
        bool chams = false;
        bool third_person = false;
        bool speed = false;
        bool fake_duck = false;
        bool slow_walk = false;
        bool defuse = false;
    };

    [[nodiscard]] BlupAssistOverride to_assist_override(
        const ResolvedBinds& active, double aa_yaw_rad, double aa_pitch_rad,
        float rainbow_time_sec) const noexcept
    {
        BlupAssistOverride out{};
        out.enabled = true;
        out.menu_captures_input = menu_open;
        out.hide_game_crosshair = xhair_override;

        const bool aim_on = aim_enabled && active.aim;
        out.silent_aim = aim_on && (aim_mode == 1 || aim_mode == 2);
        out.aim_lock = aim_on && (aim_mode == 0 || aim_mode == 2);
        out.target_mode = aim_target_mode;
        out.hitbox_mode = aim_hitbox;
        out.fov_degrees = aim_fov;
        out.aim_smooth = aim_smooth;
        out.vis_check = aim_vis_check;
        out.auto_wall = aim_autowall;
        out.min_damage = aim_min_damage;
        out.multipoint_head = aim_multipoint_head;
        out.baim_low_hp = aim_baim_low_hp;
        out.baim_hp_threshold = aim_baim_hp;
        out.auto_fire = aim_on && aim_autofire;
        out.auto_stop = aim_on && aim_autostop;
        out.auto_scope = aim_on && aim_autoscope;
        out.rapid_fire = aim_rapidfire;
        out.fire_rate_scale = aim_firerate_scale;
        out.no_recoil = aim_no_recoil;
        out.no_spread = aim_no_spread;
        out.infinite_ammo = aim_infinite_ammo;
        out.force_limited_ammo = limited_ammo_override;
        out.instant_equip = aim_instant_equip;
        out.hitbox_scale = hitbox_scale_enabled ? hitbox_scale : 1.0;
        out.resolver = resolver_enabled;
        out.double_tap = double_tap;
        out.backtrack = backtrack_enabled;
        out.backtrack_ms = backtrack_ms;
        out.knife_aura = knife_aura;
        out.damage_multiplier = damage_multiplier;
        out.pierce_all_walls = pierce_all_walls;
        out.unlimited_abilities = unlimited_abilities;
        out.freeze_bots = freeze_bots;
        out.no_enemy_fire = no_enemy_fire;
        out.triggerbot = trigger_enabled && active.trigger;
        out.trigger_head_only = trigger_head_only;
        out.bhop = bhop_enabled;
        out.auto_strafe = auto_strafe;
        out.speed_multiplier = active.speed ? speed_multiplier : 1.0f;
        out.fast_stop = fast_stop;
        out.omni_sprint = omni_sprint;
        out.no_hit_slow = no_hit_slow;
        out.no_land_slow = no_land_slow;
        out.fake_duck = fake_duck && active.fake_duck;
        out.slow_walk = slow_walk && active.slow_walk;
        out.slow_walk_speed = slow_walk_speed;
        out.god_mode = god_mode;
        out.pause_timer = pause_timer;
        out.time_scale = time_scale;
        out.anti_aim_sim = aa_enabled && aa_apply_to_sim && active.aa;
        out.anti_aim_visual = aa_enabled && active.aa;
        out.aa_yaw_rad = aa_yaw_rad;
        out.aa_pitch_rad = aa_pitch_rad;
        out.third_person = third_person && active.third_person;
        out.tp_distance = tp_distance;
        out.tp_right = tp_right;
        out.tp_up = tp_up;
        out.tp_allow_ads = tp_allow_ads;
        out.tp_crosshair_fix = tp_crosshair_fix;
        out.fov_override_enabled = fov_override_enabled;
        out.fov_override = fov_override;
        out.vm_fov_override_enabled = vm_fov_override_enabled;
        out.vm_fov_override = vm_fov_override;
        out.aspect_override_enabled = aspect_override_enabled;
        out.aspect_ratio = aspect_ratio;

        const auto hsv_rgb = [](float h, float offset) -> std::array<float, 3> {
            float hh = std::fmod(std::max(0.0f, h + offset), 1.0f) * 6.0f;
            int sec = static_cast<int>(hh) % 6;
            float f = hh - std::floor(hh);
            float q = 1.0f - f;
            switch (sec) {
            case 0: return {1.0f, f, 0.0f};
            case 1: return {q, 1.0f, 0.0f};
            case 2: return {0.0f, 1.0f, f};
            case 3: return {0.0f, q, 1.0f};
            case 4: return {f, 0.0f, 1.0f};
            default: return {1.0f, 0.0f, q};
            }
        };
        const float hue_base = rainbow_time_sec * rainbow_speed;
        out.chams_enabled = chams_enabled && active.chams;
        out.chams_style = chams_style;
        out.chams_xqz = chams_xqz;
        out.chams_local = chams_local;
        out.chams_targets = chams_targets;
        if (rainbow_mode) {
            const auto v = hsv_rgb(hue_base, 0.0f);
            const auto o = hsv_rgb(hue_base, 0.45f);
            const auto l = hsv_rgb(hue_base, 0.20f);
            const auto tr = hsv_rgb(hue_base, 0.20f);
            out.chams_vis_rgba[0] = v[0]; out.chams_vis_rgba[1] = v[1]; out.chams_vis_rgba[2] = v[2]; out.chams_vis_rgba[3] = chams_vis_color[3];
            out.chams_occ_rgba[0] = o[0]; out.chams_occ_rgba[1] = o[1]; out.chams_occ_rgba[2] = o[2]; out.chams_occ_rgba[3] = chams_occ_color[3];
            out.chams_local_rgba[0] = l[0]; out.chams_local_rgba[1] = l[1]; out.chams_local_rgba[2] = l[2]; out.chams_local_rgba[3] = chams_local_color[3];
            out.tracer_rgb[0] = tr[0]; out.tracer_rgb[1] = tr[1]; out.tracer_rgb[2] = tr[2];
        } else {
            for (int i = 0; i < 4; ++i) {
                out.chams_vis_rgba[i] = chams_vis_color[i];
                out.chams_occ_rgba[i] = chams_occ_color[i];
                out.chams_local_rgba[i] = chams_local_color[i];
            }
            out.tracer_rgb[0] = tracer_color[0]; out.tracer_rgb[1] = tracer_color[1]; out.tracer_rgb[2] = tracer_color[2];
        }
        out.night_mode = night_mode;
        out.night_brightness = night_brightness;
        out.no_fog = no_fog;
        out.custom_fog = custom_fog;
        out.fog_near = fog_near;
        out.fog_far = fog_far;
        out.sky_rgb[0] = world_sky_color[0]; out.sky_rgb[1] = world_sky_color[1]; out.sky_rgb[2] = world_sky_color[2];
        out.no_flash = no_flash;
        out.no_smoke = no_smoke;
        out.custom_tracers = custom_tracers;
        return out;
    }

    void apply_rage_preset() noexcept
    {
        aim_enabled = true;
        aim_mode = 1; // Silent Aim
        aim_target_mode = 0;
        aim_hitbox = 0;
        aim_fov = 360.0f;
        aim_smooth = 1.0f;
        aim_vis_check = true;
        aim_autowall = true;
        aim_min_damage = 10.0f;
        aim_multipoint_head = true;
        aim_baim_low_hp = true;
        aim_baim_hp = 45.0f;
        aim_autofire = true;
        aim_autostop = true;
        aim_autoscope = true;
        aim_rapidfire = true;
        aim_firerate_scale = 2.5f;
        aim_no_recoil = true;
        aim_no_spread = true;
        aim_infinite_ammo = true;
        aim_instant_equip = true;
        double_tap = true;
        backtrack_enabled = true;
        resolver_enabled = true;
        draw_fov = false;
        aa_enabled = true;
        aa_apply_to_sim = true;
        aa_at_targets = true;
        aa_pitch = 1;
        aa_yaw = 2;
        aa_spin_speed = 1440.0f;
        aa_arrows = true;
        esp_enabled = true;
        esp_box_mode = 2;
        esp_skeleton = true;
        esp_health_bar = true;
        esp_head_dot = true;
        esp_oof_arrows = true;
        esp_wallbang_flag = true;
        esp_bullet_impacts = true;
        esp_hitmarker = true;
        esp_backtrack_trail = true;
        sniper_crosshair = true;
        radar_enabled = true;
        chams_enabled = true;
        chams_style = 1;
        chams_xqz = true;
        chams_local = true;
        third_person = true;
        tp_right = 0.0f;
        tp_crosshair_fix = true;
        bhop_enabled = true;
        auto_strafe = 2;
        speed_multiplier = 1.85f;
        fast_stop = true;
        omni_sprint = true;
        no_hit_slow = true;
        no_land_slow = true;
        no_flash = true;
        no_smoke = true;
        god_mode = true;
        custom_tracers = true;
    }

    void apply_legit_preset() noexcept
    {
        aim_enabled = true;
        aim_mode = 0; // Aim Lock
        aim_target_mode = 0;
        aim_hitbox = 0;
        aim_fov = 14.0f;
        aim_smooth = 6.5f;
        aim_vis_check = true;
        aim_autowall = false;
        aim_autofire = false;
        aim_autostop = false;
        aim_autoscope = false;
        aim_rapidfire = false;
        aim_no_recoil = true;
        aim_no_spread = false;
        aim_infinite_ammo = false;
        aim_instant_equip = false;
        double_tap = false;
        hitbox_scale_enabled = false;
        pierce_all_walls = false;
        draw_fov = true;
        aa_enabled = false;
        esp_enabled = true;
        esp_box_mode = 2;
        esp_3d_box = false;
        esp_skeleton = false;
        esp_health_bar = true;
        esp_head_dot = false;
        esp_hitmarker = true;
        sniper_crosshair = true;
        radar_enabled = true;
        chams_enabled = true;
        chams_style = 2;
        chams_xqz = false;
        third_person = false;
        bhop_enabled = true;
        auto_strafe = 1;
        speed_multiplier = 1.0f;
        no_hit_slow = false;
        no_land_slow = false;
        god_mode = false;
        no_flash = false;
        no_smoke = false;
        custom_tracers = false;
        time_scale = 1.0f;
    }

    void reset_all() noexcept
    {
        const bool keep_open = menu_open;
        *this = CheatSettings{};
        menu_open = keep_open;
    }
};

struct EspTarget {
    std::uint32_t id = 0;
    bool is_sphere = false;
    bool visible = true;
    bool wallbangable = false;
    bool reloading = false;
    bool airborne = false;
    bool scoped = false;
    bool is_locked = false;
    bool carrying_spike = false;
    bool planting_spike = false;
    bool is_ally = false;
    bool spawn_protected = false;
    double health = 100.0;
    double max_health = 100.0;
    double armor = 0.0;
    double distance = 0.0;
    float radius = 0.36f;
    double yaw_rad = 0.0;
    double pitch_rad = 0.0;
    av::sim::Vec3 velocity{};
    std::string weapon_name;
    std::string name;
    av::sim::Vec3 feet{};
    av::sim::Vec3 head{};
    std::array<av::sim::Vec3, av::sim::DrillBodies::shapeCount> joints{};
    std::size_t joint_count = 0;
};

struct MpHudInfo {
    bool active = false;
    bool connected = false;
    bool is_idm = false;
    int idm_players = 1;
    int idm_max_players = 10;
    double spawn_protect_remaining = 0.0;
    bool local_dead = false;
    double respawn_remaining = 0.0;
    int my_kills = 0;
    int my_score = 0;
    int peer_kills = 0;
    float rtt_ms = 0.0f;
    std::string peer_name;
    std::string my_name;
    int my_rank_tier = 4;
    int my_rank_rr = 0;
    int peer_rank_tier = 4;
    int peer_rank_rr = 0;
    std::string mp_mode;
};

struct EspFrameData {
    av::MapCamera camera{};
    av::sim::Vec3 local_feet{};
    float sim_yaw_rad = 0.0f;
    float aa_rel_yaw_rad = 0.0f;
    bool aa_active_now = false;
    bool third_person_active = false;
    bool esp_active_now = true;
    std::optional<av::sim::Vec3> tp_aim_point;
    std::vector<EspTarget> targets;
    std::vector<av::sim::BacktrackGhost> backtrack_ghosts;
    std::optional<av::sim::Vec3> locked_point;
    std::vector<BulletImpactMarker> impacts;
    std::vector<HitLogHudEntry> hit_logs;
    float hitmarker_age = -1.0f;
    float kill_flash_age = -1.0f;
    bool hitmarker_headshot = false;
    bool hitmarker_kill = false;
    float recoil_yaw_rad = 0.0f;
    float recoil_pitch_rad = 0.0f;
    bool is_sniper_unscoped = false;
    std::vector<ActiveKeybindHudItem> active_binds;
    std::string weapon_name;
    double speed_mps = 0.0;
    bool on_ground = true;
    double local_health = 100.0;
    double local_max_health = 100.0;
    double local_armor = 0.0;
    double local_max_armor = 50.0;
    bool local_invuln = false;
    bool local_dead = false;
    bool active = false;
};

class KeybindRuntime {
public:
    void begin_frame(const std::array<bool, 256>& key_state)
    {
        prev_state_ = current_state_;
        current_state_ = key_state;
    }

    bool process_feature(const Keybind& kb, bool& setting_flag, bool can_accept_input)
    {
        if (kb.vk <= 0 || kb.vk >= 256) {
            return setting_flag;
        }
        if (kb.mode == 0) {
            return setting_flag;
        }
        const bool down = can_accept_input && current_state_[static_cast<std::size_t>(kb.vk)];
        const bool was_down = prev_state_[static_cast<std::size_t>(kb.vk)];
        if (kb.mode == 2) {
            if (down && !was_down) {
                setting_flag = !setting_flag;
            }
            return setting_flag;
        }
        return down;
    }

    [[nodiscard]] bool held(int vk, bool can_accept_input) const noexcept
    {
        if (!can_accept_input || vk <= 0 || vk >= 256) return false;
        return current_state_[static_cast<std::size_t>(vk)];
    }

    [[nodiscard]] bool pressed_edge(int vk, bool can_accept_input) const noexcept
    {
        if (!can_accept_input || vk <= 0 || vk >= 256) return false;
        const auto idx = static_cast<std::size_t>(vk);
        return current_state_[idx] && !prev_state_[idx];
    }

private:
    std::array<bool, 256> current_state_{};
    std::array<bool, 256> prev_state_{};
};

[[nodiscard]] inline std::filesystem::path default_cheat_config_path(
    const std::filesystem::path& settings_hint = {})
{
    if (!settings_hint.empty() && settings_hint.has_parent_path()) {
        return settings_hint.parent_path() / "sandbox_config.json";
    }
    if (const char* app = std::getenv("AV_APP_DATA"); app && *app) {
        return std::filesystem::path(app) / "sandbox_config.json";
    }
    if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata) {
        return std::filesystem::path(appdata) / "AimTrainer" / "sandbox_config.json";
    }
    return std::filesystem::current_path() / "sandbox_config.json";
}

[[nodiscard]] inline bool save_cheat_config(const CheatSettings& s, const std::filesystem::path& path)
{
    try {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        const auto kb_json = [](const Keybind& k) {
            return nlohmann::json{{"vk", k.vk}, {"mode", k.mode}};
        };
        nlohmann::json j = {
            {"watermark", s.watermark},
            {"show_keybind_list", s.show_keybind_list},
            {"rainbow_mode", s.rainbow_mode},
            {"rainbow_speed", s.rainbow_speed},
            {"aim_enabled", s.aim_enabled},
            {"aim_mode", s.aim_mode},
            {"aim_target_mode", s.aim_target_mode},
            {"aim_hitbox", s.aim_hitbox},
            {"aim_fov", s.aim_fov},
            {"aim_smooth", s.aim_smooth},
            {"aim_vis_check", s.aim_vis_check},
            {"aim_autowall", s.aim_autowall},
            {"aim_min_damage", s.aim_min_damage},
            {"aim_multipoint_head", s.aim_multipoint_head},
            {"aim_baim_low_hp", s.aim_baim_low_hp},
            {"aim_baim_hp", s.aim_baim_hp},
            {"aim_autofire", s.aim_autofire},
            {"aim_autostop", s.aim_autostop},
            {"aim_autoscope", s.aim_autoscope},
            {"aim_rapidfire", s.aim_rapidfire},
            {"aim_firerate_scale", s.aim_firerate_scale},
            {"aim_no_recoil", s.aim_no_recoil},
            {"aim_no_spread", s.aim_no_spread},
            {"aim_infinite_ammo", s.aim_infinite_ammo},
            {"limited_ammo_override", s.limited_ammo_override},
            {"aim_instant_equip", s.aim_instant_equip},
            {"hitbox_scale_enabled", s.hitbox_scale_enabled},
            {"hitbox_scale", s.hitbox_scale},
            {"resolver_enabled", s.resolver_enabled},
            {"double_tap", s.double_tap},
            {"backtrack_enabled", s.backtrack_enabled},
            {"backtrack_ms", s.backtrack_ms},
            {"knife_aura", s.knife_aura},
            {"damage_multiplier", s.damage_multiplier},
            {"pierce_all_walls", s.pierce_all_walls},
            {"unlimited_abilities", s.unlimited_abilities},
            {"freeze_bots", s.freeze_bots},
            {"no_enemy_fire", s.no_enemy_fire},
            {"draw_fov", s.draw_fov},
            {"fov_color", s.fov_color},
            {"trigger_enabled", s.trigger_enabled},
            {"trigger_head_only", s.trigger_head_only},
            {"aa_enabled", s.aa_enabled},
            {"aa_apply_to_sim", s.aa_apply_to_sim},
            {"aa_at_targets", s.aa_at_targets},
            {"aa_pitch", s.aa_pitch},
            {"aa_yaw", s.aa_yaw},
            {"aa_spin_speed", s.aa_spin_speed},
            {"aa_jitter_range", s.aa_jitter_range},
            {"aa_yaw_offset", s.aa_yaw_offset},
            {"aa_arrows", s.aa_arrows},
            {"esp_enabled", s.esp_enabled},
            {"esp_box_mode", s.esp_box_mode},
            {"esp_3d_box", s.esp_3d_box},
            {"esp_fill_box", s.esp_fill_box},
            {"esp_skeleton", s.esp_skeleton},
            {"esp_head_dot", s.esp_head_dot},
            {"esp_health_bar", s.esp_health_bar},
            {"esp_name", s.esp_name},
            {"esp_distance", s.esp_distance},
            {"esp_flags", s.esp_flags},
            {"esp_wallbang_flag", s.esp_wallbang_flag},
            {"esp_snaplines", s.esp_snaplines},
            {"esp_snapline_origin", s.esp_snapline_origin},
            {"esp_oof_arrows", s.esp_oof_arrows},
            {"esp_spheres", s.esp_spheres},
            {"esp_bullet_impacts", s.esp_bullet_impacts},
            {"esp_hitmarker", s.esp_hitmarker},
            {"esp_backtrack_trail", s.esp_backtrack_trail},
            {"esp_eye_lasers", s.esp_eye_lasers},
            {"esp_velocity_vector", s.esp_velocity_vector},
            {"esp_footstep_rings", s.esp_footstep_rings},
            {"sniper_crosshair", s.sniper_crosshair},
            {"recoil_crosshair", s.recoil_crosshair},
            {"spinning_crosshair", s.spinning_crosshair},
            {"spinning_crosshair_speed", s.spinning_crosshair_speed},
            {"show_hit_logs", s.show_hit_logs},
            {"show_velocity_hud", s.show_velocity_hud},
            {"show_bot_roster", s.show_bot_roster},
            {"show_fps_graph", s.show_fps_graph},
            {"kill_effect_tint", s.kill_effect_tint},
            {"esp_vis_color", s.esp_vis_color},
            {"esp_occ_color", s.esp_occ_color},
            {"esp_skel_color", s.esp_skel_color},
            {"esp_snap_color", s.esp_snap_color},
            {"impact_color", s.impact_color},
            {"radar_enabled", s.radar_enabled},
            {"radar_rotate", s.radar_rotate},
            {"radar_show_fov", s.radar_show_fov},
            {"radar_show_names", s.radar_show_names},
            {"radar_range", s.radar_range},
            {"radar_size", s.radar_size},
            {"radar_x", s.radar_x},
            {"radar_y", s.radar_y},
            {"radar_alpha", s.radar_alpha},
            {"chams_enabled", s.chams_enabled},
            {"chams_style", s.chams_style},
            {"chams_xqz", s.chams_xqz},
            {"chams_local", s.chams_local},
            {"chams_targets", s.chams_targets},
            {"chams_vis_color", s.chams_vis_color},
            {"chams_occ_color", s.chams_occ_color},
            {"chams_local_color", s.chams_local_color},
            {"night_mode", s.night_mode},
            {"night_brightness", s.night_brightness},
            {"no_fog", s.no_fog},
            {"custom_fog", s.custom_fog},
            {"fog_near", s.fog_near},
            {"fog_far", s.fog_far},
            {"world_sky_color", s.world_sky_color},
            {"third_person", s.third_person},
            {"tp_distance", s.tp_distance},
            {"tp_right", s.tp_right},
            {"tp_up", s.tp_up},
            {"tp_allow_ads", s.tp_allow_ads},
            {"tp_crosshair_fix", s.tp_crosshair_fix},
            {"tp_show_converge_dot", s.tp_show_converge_dot},
            {"fov_override_enabled", s.fov_override_enabled},
            {"fov_override", s.fov_override},
            {"vm_fov_override_enabled", s.vm_fov_override_enabled},
            {"vm_fov_override", s.vm_fov_override},
            {"aspect_override_enabled", s.aspect_override_enabled},
            {"aspect_ratio", s.aspect_ratio},
            {"bhop_enabled", s.bhop_enabled},
            {"auto_strafe", s.auto_strafe},
            {"speed_multiplier", s.speed_multiplier},
            {"no_hit_slow", s.no_hit_slow},
            {"no_land_slow", s.no_land_slow},
            {"fast_stop", s.fast_stop},
            {"omni_sprint", s.omni_sprint},
            {"fake_duck", s.fake_duck},
            {"slow_walk", s.slow_walk},
            {"slow_walk_speed", s.slow_walk_speed},
            {"god_mode", s.god_mode},
            {"pause_timer", s.pause_timer},
            {"no_flash", s.no_flash},
            {"no_smoke", s.no_smoke},
            {"custom_tracers", s.custom_tracers},
            {"time_scale", s.time_scale},
            {"tracer_color", s.tracer_color},
            {"hurt_vignette_enabled", s.hurt_vignette_enabled},
            {"bm_spectate_on_death", s.bm_spectate_on_death},
            {"wall_spray_id", s.wall_spray_id},
            {"kb_menu", kb_json(s.kb_menu)},
            {"kb_aim", kb_json(s.kb_aim)},
            {"kb_trigger", kb_json(s.kb_trigger)},
            {"kb_aa", kb_json(s.kb_aa)},
            {"kb_aa_left", kb_json(s.kb_aa_left)},
            {"kb_aa_right", kb_json(s.kb_aa_right)},
            {"kb_aa_back", kb_json(s.kb_aa_back)},
            {"kb_esp", kb_json(s.kb_esp)},
            {"kb_chams", kb_json(s.kb_chams)},
            {"kb_third_person", kb_json(s.kb_third_person)},
            {"kb_speed", kb_json(s.kb_speed)},
            {"kb_fake_duck", kb_json(s.kb_fake_duck)},
            {"kb_slow_walk", kb_json(s.kb_slow_walk)},
            {"kb_spray", kb_json(s.kb_spray)},
            {"kb_chat", kb_json(s.kb_chat)},
            {"bm_enabled", s.bm_enabled},
            {"bm_bot_count", s.bm_bot_count},
            {"bm_rank", s.bm_rank},
            {"bm_mode", s.bm_mode},
            {"bm_site", s.bm_site},
            {"bm_weapon_mode", s.bm_weapon_mode},
            {"bm_move_speed", s.bm_move_speed},
            {"bm_spike_fuse", s.bm_spike_fuse},
            {"bm_bots_plant", s.bm_bots_plant},
            {"bm_teleport_spawn", s.bm_teleport_spawn},
            {"bm_show_site_markers", s.bm_show_site_markers},
            {"kb_defuse", kb_json(s.kb_defuse)},
            {"xhair_override", s.xhair_override},
            {"xhair_preset", s.xhair_preset},
            {"xhair_length", s.xhair_length},
            {"xhair_thickness", s.xhair_thickness},
            {"xhair_gap", s.xhair_gap},
            {"xhair_opacity", s.xhair_opacity},
            {"xhair_t_style", s.xhair_t_style},
            {"xhair_dot", s.xhair_dot},
            {"xhair_dot_size", s.xhair_dot_size},
            {"xhair_outlines", s.xhair_outlines},
            {"xhair_outline_thickness", s.xhair_outline_thickness},
            {"xhair_dynamic_move", s.xhair_dynamic_move},
            {"xhair_dynamic_fire", s.xhair_dynamic_fire},
            {"xhair_follow_recoil", s.xhair_follow_recoil},
            {"xhair_hit_flash", s.xhair_hit_flash},
            {"xhair_ring", s.xhair_ring},
            {"xhair_ring_radius", s.xhair_ring_radius},
            {"xhair_color", s.xhair_color},
            {"xhair_sniper_dot_size", s.xhair_sniper_dot_size},
        };
        std::ofstream out(path, std::ios::trunc);
        if (!out) return false;
        out << j.dump(2);
        return static_cast<bool>(out);
    } catch (...) {
        return false;
    }
}

[[nodiscard]] inline bool load_cheat_config(CheatSettings& s, const std::filesystem::path& path)
{
    try {
        std::ifstream in(path);
        if (!in) return false;
        const nlohmann::json j = nlohmann::json::parse(in);
        if (!j.is_object()) return false;
        const bool keep_open = s.menu_open;
        const auto get_b = [&](const char* k, bool& v) {
            if (auto it = j.find(k); it != j.end() && it->is_boolean()) v = it->get<bool>();
        };
        const auto get_i = [&](const char* k, int& v) {
            if (auto it = j.find(k); it != j.end() && it->is_number_integer()) v = it->get<int>();
        };
        const auto get_f = [&](const char* k, float& v) {
            if (auto it = j.find(k); it != j.end() && it->is_number()) v = it->get<float>();
        };
        const auto get_col = [&](const char* k, std::array<float, 4>& v) {
            if (auto it = j.find(k); it != j.end() && it->is_array() && it->size() == 4) {
                for (std::size_t i = 0; i < 4; ++i) {
                    if ((*it)[i].is_number()) v[i] = (*it)[i].get<float>();
                }
            }
        };
        const auto get_kb = [&](const char* k, Keybind& v) {
            if (auto it = j.find(k); it != j.end() && it->is_object()) {
                v.vk = it->value("vk", v.vk);
                v.mode = it->value("mode", v.mode);
            }
        };
        get_b("watermark", s.watermark);
        get_b("show_keybind_list", s.show_keybind_list);
        get_b("rainbow_mode", s.rainbow_mode);
        get_f("rainbow_speed", s.rainbow_speed);
        get_b("aim_enabled", s.aim_enabled);
        get_i("aim_mode", s.aim_mode);
        get_i("aim_target_mode", s.aim_target_mode);
        get_i("aim_hitbox", s.aim_hitbox);
        get_f("aim_fov", s.aim_fov);
        get_f("aim_smooth", s.aim_smooth);
        get_b("aim_vis_check", s.aim_vis_check);
        get_b("aim_autowall", s.aim_autowall);
        get_f("aim_min_damage", s.aim_min_damage);
        get_b("aim_multipoint_head", s.aim_multipoint_head);
        get_b("aim_baim_low_hp", s.aim_baim_low_hp);
        get_f("aim_baim_hp", s.aim_baim_hp);
        get_b("aim_autofire", s.aim_autofire);
        get_b("aim_autostop", s.aim_autostop);
        get_b("aim_autoscope", s.aim_autoscope);
        get_b("aim_rapidfire", s.aim_rapidfire);
        get_f("aim_firerate_scale", s.aim_firerate_scale);
        get_b("aim_no_recoil", s.aim_no_recoil);
        get_b("aim_no_spread", s.aim_no_spread);
        get_b("aim_infinite_ammo", s.aim_infinite_ammo);
        get_b("limited_ammo_override", s.limited_ammo_override);
        get_b("aim_instant_equip", s.aim_instant_equip);
        get_b("hitbox_scale_enabled", s.hitbox_scale_enabled);
        get_f("hitbox_scale", s.hitbox_scale);
        get_b("resolver_enabled", s.resolver_enabled);
        get_b("double_tap", s.double_tap);
        get_b("backtrack_enabled", s.backtrack_enabled);
        get_f("backtrack_ms", s.backtrack_ms);
        get_b("knife_aura", s.knife_aura);
        get_f("damage_multiplier", s.damage_multiplier);
        get_b("pierce_all_walls", s.pierce_all_walls);
        get_b("unlimited_abilities", s.unlimited_abilities);
        get_b("freeze_bots", s.freeze_bots);
        get_b("no_enemy_fire", s.no_enemy_fire);
        get_b("draw_fov", s.draw_fov);
        get_col("fov_color", s.fov_color);
        get_b("trigger_enabled", s.trigger_enabled);
        get_b("trigger_head_only", s.trigger_head_only);
        get_b("aa_enabled", s.aa_enabled);
        get_b("aa_apply_to_sim", s.aa_apply_to_sim);
        get_b("aa_at_targets", s.aa_at_targets);
        get_i("aa_pitch", s.aa_pitch);
        get_i("aa_yaw", s.aa_yaw);
        get_f("aa_spin_speed", s.aa_spin_speed);
        get_f("aa_jitter_range", s.aa_jitter_range);
        get_f("aa_yaw_offset", s.aa_yaw_offset);
        get_b("aa_arrows", s.aa_arrows);
        get_b("esp_enabled", s.esp_enabled);
        get_i("esp_box_mode", s.esp_box_mode);
        get_b("esp_3d_box", s.esp_3d_box);
        get_b("esp_fill_box", s.esp_fill_box);
        get_b("esp_skeleton", s.esp_skeleton);
        get_b("esp_head_dot", s.esp_head_dot);
        get_b("esp_health_bar", s.esp_health_bar);
        get_b("esp_name", s.esp_name);
        get_b("esp_distance", s.esp_distance);
        get_b("esp_flags", s.esp_flags);
        get_b("esp_wallbang_flag", s.esp_wallbang_flag);
        get_b("esp_snaplines", s.esp_snaplines);
        get_i("esp_snapline_origin", s.esp_snapline_origin);
        get_b("esp_oof_arrows", s.esp_oof_arrows);
        get_b("esp_spheres", s.esp_spheres);
        get_b("esp_bullet_impacts", s.esp_bullet_impacts);
        get_b("esp_hitmarker", s.esp_hitmarker);
        get_b("esp_backtrack_trail", s.esp_backtrack_trail);
        get_b("esp_eye_lasers", s.esp_eye_lasers);
        get_b("esp_velocity_vector", s.esp_velocity_vector);
        get_b("esp_footstep_rings", s.esp_footstep_rings);
        get_b("sniper_crosshair", s.sniper_crosshair);
        get_b("recoil_crosshair", s.recoil_crosshair);
        get_b("spinning_crosshair", s.spinning_crosshair);
        get_f("spinning_crosshair_speed", s.spinning_crosshair_speed);
        get_b("show_hit_logs", s.show_hit_logs);
        get_b("show_velocity_hud", s.show_velocity_hud);
        get_b("show_bot_roster", s.show_bot_roster);
        get_b("show_fps_graph", s.show_fps_graph);
        get_b("kill_effect_tint", s.kill_effect_tint);
        get_col("esp_vis_color", s.esp_vis_color);
        get_col("esp_occ_color", s.esp_occ_color);
        get_col("esp_skel_color", s.esp_skel_color);
        get_col("esp_snap_color", s.esp_snap_color);
        get_col("impact_color", s.impact_color);
        get_b("radar_enabled", s.radar_enabled);
        get_b("radar_rotate", s.radar_rotate);
        get_b("radar_show_fov", s.radar_show_fov);
        get_b("radar_show_names", s.radar_show_names);
        get_f("radar_range", s.radar_range);
        get_f("radar_size", s.radar_size);
        get_f("radar_x", s.radar_x);
        get_f("radar_y", s.radar_y);
        get_f("radar_alpha", s.radar_alpha);
        get_b("chams_enabled", s.chams_enabled);
        get_i("chams_style", s.chams_style);
        get_b("chams_xqz", s.chams_xqz);
        get_b("chams_local", s.chams_local);
        get_b("chams_targets", s.chams_targets);
        get_col("chams_vis_color", s.chams_vis_color);
        get_col("chams_occ_color", s.chams_occ_color);
        get_col("chams_local_color", s.chams_local_color);
        get_b("night_mode", s.night_mode);
        get_f("night_brightness", s.night_brightness);
        get_b("no_fog", s.no_fog);
        get_b("custom_fog", s.custom_fog);
        get_f("fog_near", s.fog_near);
        get_f("fog_far", s.fog_far);
        get_col("world_sky_color", s.world_sky_color);
        get_b("third_person", s.third_person);
        get_f("tp_distance", s.tp_distance);
        get_f("tp_right", s.tp_right);
        get_f("tp_up", s.tp_up);
        get_b("tp_allow_ads", s.tp_allow_ads);
        get_b("tp_crosshair_fix", s.tp_crosshair_fix);
        get_b("tp_show_converge_dot", s.tp_show_converge_dot);
        get_b("fov_override_enabled", s.fov_override_enabled);
        get_f("fov_override", s.fov_override);
        get_b("vm_fov_override_enabled", s.vm_fov_override_enabled);
        get_f("vm_fov_override", s.vm_fov_override);
        get_b("aspect_override_enabled", s.aspect_override_enabled);
        get_f("aspect_ratio", s.aspect_ratio);
        get_b("bhop_enabled", s.bhop_enabled);
        get_i("auto_strafe", s.auto_strafe);
        get_f("speed_multiplier", s.speed_multiplier);
        get_b("no_hit_slow", s.no_hit_slow);
        get_b("no_land_slow", s.no_land_slow);
        get_b("fast_stop", s.fast_stop);
        get_b("omni_sprint", s.omni_sprint);
        get_b("fake_duck", s.fake_duck);
        get_b("slow_walk", s.slow_walk);
        get_f("slow_walk_speed", s.slow_walk_speed);
        get_b("god_mode", s.god_mode);
        get_b("pause_timer", s.pause_timer);
        get_b("no_flash", s.no_flash);
        get_b("no_smoke", s.no_smoke);
        get_b("custom_tracers", s.custom_tracers);
        get_f("time_scale", s.time_scale);
        get_col("tracer_color", s.tracer_color);
        get_b("hurt_vignette_enabled", s.hurt_vignette_enabled);
        get_b("bm_spectate_on_death", s.bm_spectate_on_death);
        if (j.contains("wall_spray_id") && j["wall_spray_id"].is_string()) s.wall_spray_id = j["wall_spray_id"].get<std::string>();
        get_kb("kb_menu", s.kb_menu);
        get_kb("kb_aim", s.kb_aim);
        get_kb("kb_trigger", s.kb_trigger);
        get_kb("kb_aa", s.kb_aa);
        get_kb("kb_aa_left", s.kb_aa_left);
        get_kb("kb_aa_right", s.kb_aa_right);
        get_kb("kb_aa_back", s.kb_aa_back);
        get_kb("kb_esp", s.kb_esp);
        get_kb("kb_chams", s.kb_chams);
        get_kb("kb_third_person", s.kb_third_person);
        get_kb("kb_speed", s.kb_speed);
        get_kb("kb_fake_duck", s.kb_fake_duck);
        get_kb("kb_slow_walk", s.kb_slow_walk);
        get_kb("kb_spray", s.kb_spray);
        get_kb("kb_chat", s.kb_chat);
        get_b("bm_enabled", s.bm_enabled);
        get_i("bm_bot_count", s.bm_bot_count);
        get_i("bm_rank", s.bm_rank);
        get_i("bm_mode", s.bm_mode);
        get_i("bm_site", s.bm_site);
        get_i("bm_weapon_mode", s.bm_weapon_mode);
        get_f("bm_move_speed", s.bm_move_speed);
        get_f("bm_spike_fuse", s.bm_spike_fuse);
        get_b("bm_bots_plant", s.bm_bots_plant);
        get_b("bm_teleport_spawn", s.bm_teleport_spawn);
        get_b("bm_show_site_markers", s.bm_show_site_markers);
        get_kb("kb_defuse", s.kb_defuse);
        get_b("xhair_override", s.xhair_override);
        get_i("xhair_preset", s.xhair_preset);
        get_f("xhair_length", s.xhair_length);
        get_f("xhair_thickness", s.xhair_thickness);
        get_f("xhair_gap", s.xhair_gap);
        get_f("xhair_opacity", s.xhair_opacity);
        get_b("xhair_t_style", s.xhair_t_style);
        get_b("xhair_dot", s.xhair_dot);
        get_f("xhair_dot_size", s.xhair_dot_size);
        get_b("xhair_outlines", s.xhair_outlines);
        get_f("xhair_outline_thickness", s.xhair_outline_thickness);
        get_b("xhair_dynamic_move", s.xhair_dynamic_move);
        get_b("xhair_dynamic_fire", s.xhair_dynamic_fire);
        get_b("xhair_follow_recoil", s.xhair_follow_recoil);
        get_b("xhair_hit_flash", s.xhair_hit_flash);
        get_b("xhair_ring", s.xhair_ring);
        get_f("xhair_ring_radius", s.xhair_ring_radius);
        get_col("xhair_color", s.xhair_color);
        get_f("xhair_sniper_dot_size", s.xhair_sniper_dot_size);
        s.bm_bot_count = std::clamp(s.bm_bot_count, 1, 10);
        s.bm_rank = std::clamp(s.bm_rank, 0, 9);
        s.menu_open = keep_open;
        return true;
    } catch (...) {
        return false;
    }
}

class CheatStore {
public:
    enum class ConfigAction { none, save, load };

    [[nodiscard]] CheatSettings snapshot() const
    {
        std::scoped_lock lock(mutex_);
        return settings_;
    }

    template <class Fn>
    void mutate(Fn&& fn)
    {
        std::scoped_lock lock(mutex_);
        fn(settings_);
    }

    void toggle_menu()
    {
        std::scoped_lock lock(mutex_);
        settings_.menu_open = !settings_.menu_open;
    }

    void request_config_action(ConfigAction action)
    {
        std::scoped_lock lock(mutex_);
        pending_action_ = action;
    }

    [[nodiscard]] ConfigAction take_config_action()
    {
        std::scoped_lock lock(mutex_);
        const auto a = pending_action_;
        pending_action_ = ConfigAction::none;
        return a;
    }

private:
    mutable std::mutex mutex_;
    CheatSettings settings_{};
    ConfigAction pending_action_ = ConfigAction::none;
};

} // namespace aimval
