#include "cheat_menu.hpp"
#include "cheat_state.hpp"
#include "../../sdk/blup_plugin_sdk.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <numbers>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

using namespace aimval;

struct PendingMsg {
    unsigned msg{};
    std::uintptr_t wp{};
    std::intptr_t lp{};
};

struct PluginState {
    const BlupPluginApiV1* api = nullptr;
    CheatStore store;
    KeybindRuntime kb;
    std::filesystem::path cfg_path;
    std::string config_status;

    std::mutex esp_mu;
    EspFrameData latest_esp;

    std::mutex msg_mu;
    std::vector<PendingMsg> pending_msgs;

    ImGuiContext* imgui_ctx = nullptr;
    ImFont* font_head = nullptr;
    ImFont* font_label = nullptr;
    ImFont* font_val = nullptr;
    HWND hwnd = nullptr;
    bool imgui_ready = false;

    double aa_spin_angle_deg = 0.0;
    bool aa_jitter_flip = false;
    std::uint32_t aa_rng_state = 0x13572468u;
    std::atomic<bool> registered{false};
    std::atomic<bool> shutting_down{false};
};

PluginState& state()
{
    static PluginState s;
    return s;
}

void draw_custom_crosshair(ImDrawList* dl, float w, float h, const CheatSettings& cfg, const EspFrameData& esp)
{
    if (!cfg.xhair_override || !dl) return;
    float cx = w * 0.5f;
    float cy = h * 0.5f;
    if (cfg.xhair_follow_recoil || cfg.recoil_crosshair) {
        cx += std::clamp(-esp.recoil_yaw_rad * 0.48f, -0.18f, 0.18f) * h;
        cy += std::clamp(-esp.recoil_pitch_rad * 0.65f, -0.18f, 0.18f) * h;
    }
    std::array<float, 4> col = cfg.xhair_color;
    if (cfg.xhair_hit_flash && esp.hitmarker_age >= 0.0f && esp.hitmarker_age < 0.20f) {
        col = esp.hitmarker_kill ? std::array<float, 4>{1.0f, 0.22f, 0.30f, 1.0f}
                                 : std::array<float, 4>{1.0f, 0.85f, 0.25f, 1.0f};
    }
    const ImU32 ic = IM_COL32(
        static_cast<int>(std::clamp(col[0], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(col[1], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(col[2], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(cfg.xhair_opacity, 0.0f, 1.0f) * 255.0f));
    const ImU32 oc = IM_COL32(0, 0, 0, 200);
    const float gap = cfg.xhair_gap;
    const float len = cfg.xhair_length;
    const float th = std::max(1.0f, cfg.xhair_thickness);
    const float ot = cfg.xhair_outlines ? std::max(1.0f, cfg.xhair_outline_thickness) : 0.0f;

    const auto rect = [&](float x0, float y0, float x1, float y1) {
        if (ot > 0.1f) dl->AddRectFilled({x0 - ot, y0 - ot}, {x1 + ot, y1 + ot}, oc);
        dl->AddRectFilled({x0, y0}, {x1, y1}, ic);
    };
    if (len > 0.1f && cfg.xhair_opacity > 0.01f) {
        rect(cx - gap - len, cy - th * 0.5f, cx - gap, cy + th * 0.5f);
        rect(cx + gap, cy - th * 0.5f, cx + gap + len, cy + th * 0.5f);
        if (!cfg.xhair_t_style) {
            rect(cx - th * 0.5f, cy - gap - len, cx + th * 0.5f, cy - gap);
        }
        rect(cx - th * 0.5f, cy + gap, cx + th * 0.5f, cy + gap + len);
    }
    if (cfg.xhair_dot) {
        if (ot > 0.1f) dl->AddCircleFilled({cx, cy}, std::max(1.0f, cfg.xhair_dot_size) + ot, oc, 16);
        dl->AddCircleFilled({cx, cy}, std::max(1.0f, cfg.xhair_dot_size), ic, 16);
    }
    if (cfg.xhair_ring) {
        dl->AddCircle({cx, cy}, cfg.xhair_ring_radius, ic, 32, 1.4f);
    }
}

bool ensure_imgui(PluginState& st)
{
    if (st.imgui_ready) return true;
    if (!st.api) return false;
    HWND hwnd = st.api->get_window_hwnd();
    ID3D11Device* dev = st.api->get_d3d11_device();
    ID3D11DeviceContext* ctx = st.api->get_d3d11_context();
    if (!hwnd || !dev || !ctx) return false;

    auto* prev = ImGui::GetCurrentContext();
    st.imgui_ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(st.imgui_ctx);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    io.Fonts->AddFontDefault();
    if (const auto* windows = std::getenv("WINDIR")) {
        const auto segoe = std::filesystem::path(windows) / "Fonts/segoeui.ttf";
        const auto segoe_sb = std::filesystem::path(windows) / "Fonts/seguisb.ttf";
        const auto bahn = std::filesystem::path(windows) / "Fonts/bahnschrift.ttf";
        if (std::filesystem::exists(bahn)) st.font_head = io.Fonts->AddFontFromFileTTF(bahn.string().c_str(), 18.0f);
        if (std::filesystem::exists(segoe)) st.font_label = io.Fonts->AddFontFromFileTTF(segoe.string().c_str(), 14.0f);
        if (std::filesystem::exists(segoe_sb)) st.font_val = io.Fonts->AddFontFromFileTTF(segoe_sb.string().c_str(), 13.0f);
    }
    if (!ImGui_ImplWin32_Init(hwnd)) {
        ImGui::DestroyContext(st.imgui_ctx);
        st.imgui_ctx = nullptr;
        ImGui::SetCurrentContext(prev);
        return false;
    }
    if (!ImGui_ImplDX11_Init(dev, ctx)) {
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(st.imgui_ctx);
        st.imgui_ctx = nullptr;
        ImGui::SetCurrentContext(prev);
        return false;
    }
    st.hwnd = hwnd;
    st.imgui_ready = true;
    ImGui::SetCurrentContext(prev);
    return true;
}

void shutdown_imgui(PluginState& st)
{
    if (!st.imgui_ready || !st.imgui_ctx) return;
    auto* prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(st.imgui_ctx);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext(st.imgui_ctx);
    st.imgui_ctx = nullptr;
    st.imgui_ready = false;
    ImGui::SetCurrentContext(prev);
}

void on_wndproc_cb(void* ud, HWND hwnd, unsigned msg, std::uintptr_t wp, std::intptr_t lp, bool* handled)
{
    (void)hwnd;
    auto& st = *static_cast<PluginState*>(ud);
    if (st.shutting_down.load()) return;

    if (st.store.snapshot().menu_open) {
        std::scoped_lock lk(st.msg_mu);
        st.pending_msgs.push_back({msg, wp, lp});
        if (st.pending_msgs.size() > 256) st.pending_msgs.erase(st.pending_msgs.begin());
        if (handled) *handled = true;
    }
}

void on_tick_assist_cb(void* ud, const BlupCameraState* cam,
                       const BlupTargetInfo* targets, std::size_t target_count,
                       BlupAssistOverride* out_assist, float dt_sec)
{
    auto& st = *static_cast<PluginState*>(ud);
    if (!cam || !out_assist || st.shutting_down.load()) return;

    if (const auto act = st.store.take_config_action(); act == CheatStore::ConfigAction::save) {
        if (save_cheat_config(st.store.snapshot(), st.cfg_path)) st.config_status = "Saved";
    } else if (act == CheatStore::ConfigAction::load) {
        st.store.mutate([&](CheatSettings& s) {
            if (load_cheat_config(s, st.cfg_path)) st.config_status = "Loaded";
        });
    }

    HWND fg = GetForegroundWindow();
    const bool focused = (!st.hwnd || fg == st.hwnd);

    std::array<bool, 256> key_state{};
    if (focused) {
        for (int vk = 1; vk < 255; ++vk) {
            key_state[static_cast<std::size_t>(vk)] = (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
    }
    st.kb.begin_frame(key_state);

    CheatSettings cfg = st.store.snapshot();
    const int menu_vk = (cfg.kb_menu.vk > 0 && cfg.kb_menu.vk < 255) ? cfg.kb_menu.vk : VK_INSERT;
    if (st.kb.pressed_edge(menu_vk, focused) ||
        (menu_vk == VK_INSERT && st.kb.pressed_edge(VK_F1, focused))) {
        st.store.toggle_menu();
        cfg = st.store.snapshot();
    }
    if (cfg.menu_open && st.kb.pressed_edge(VK_ESCAPE, focused)) {
        st.store.mutate([](CheatSettings& s) { s.menu_open = false; });
        cfg.menu_open = false;
    }

    const bool bind_input = focused && !cfg.menu_open;
    CheatSettings::ResolvedBinds resolved{};
    CheatSettings updated = cfg;
    resolved.aim = st.kb.process_feature(cfg.kb_aim, updated.aim_enabled, bind_input);
    resolved.trigger = st.kb.process_feature(cfg.kb_trigger, updated.trigger_enabled, bind_input);
    resolved.aa = st.kb.process_feature(cfg.kb_aa, updated.aa_enabled, bind_input);
    resolved.esp = st.kb.process_feature(cfg.kb_esp, updated.esp_enabled, bind_input);
    resolved.chams = st.kb.process_feature(cfg.kb_chams, updated.chams_enabled, bind_input);
    resolved.third_person = st.kb.process_feature(cfg.kb_third_person, updated.third_person, bind_input);
    bool speed_on = cfg.speed_multiplier > 1.01f;
    resolved.speed = st.kb.process_feature(cfg.kb_speed, speed_on, bind_input);
    resolved.fake_duck = st.kb.process_feature(cfg.kb_fake_duck, updated.fake_duck, bind_input);
    resolved.slow_walk = st.kb.process_feature(cfg.kb_slow_walk, updated.slow_walk, bind_input);

    if (updated.aim_enabled != cfg.aim_enabled || updated.trigger_enabled != cfg.trigger_enabled ||
        updated.aa_enabled != cfg.aa_enabled || updated.esp_enabled != cfg.esp_enabled ||
        updated.chams_enabled != cfg.chams_enabled || updated.third_person != cfg.third_person ||
        updated.fake_duck != cfg.fake_duck || updated.slow_walk != cfg.slow_walk) {
        st.store.mutate([&](CheatSettings& s) {
            s.aim_enabled = updated.aim_enabled;
            s.trigger_enabled = updated.trigger_enabled;
            s.aa_enabled = updated.aa_enabled;
            s.esp_enabled = updated.esp_enabled;
            s.chams_enabled = updated.chams_enabled;
            s.third_person = updated.third_person;
            s.fake_duck = updated.fake_duck;
            s.slow_walk = updated.slow_walk;
        });
        cfg = updated;
    }

    int manual_aa = 0;
    if (st.kb.held(cfg.kb_aa_left.vk, bind_input)) manual_aa = 1;
    else if (st.kb.held(cfg.kb_aa_right.vk, bind_input)) manual_aa = 2;
    else if (st.kb.held(cfg.kb_aa_back.vk, bind_input)) manual_aa = 3;

    float aa_yaw = cam->sim_yaw_rad;
    float aa_pitch = cam->pitch_rad;
    if (cfg.aa_enabled && resolved.aa) {
        float base_yaw = cam->sim_yaw_rad;
        if (cfg.aa_at_targets && targets && target_count > 0) {
            double best_d2 = 1e18;
            for (std::size_t i = 0; i < target_count; ++i) {
                const auto& t = targets[i];
                if (!t.visible || t.is_ally) continue;
                const double dx = t.feet.x - cam->local_feet.x;
                const double dz = t.feet.z - cam->local_feet.z;
                const double d2 = dx * dx + dz * dz;
                if (d2 > 1e-4 && d2 < best_d2) {
                    best_d2 = d2;
                    base_yaw = static_cast<float>(std::atan2(-dx, -dz));
                }
            }
        }
        constexpr float deg2rad = std::numbers::pi_v<float> / 180.0f;
        st.aa_jitter_flip = !st.aa_jitter_flip;
        st.aa_rng_state = st.aa_rng_state * 1664525u + 1013904223u;
        if (cfg.aa_pitch == 1) aa_pitch = 89.0f * deg2rad;
        else if (cfg.aa_pitch == 2) aa_pitch = -89.0f * deg2rad;
        else if (cfg.aa_pitch == 3) aa_pitch = 0.0f;
        else if (cfg.aa_pitch == 4) aa_pitch = (st.aa_jitter_flip ? 89.0f : -89.0f) * deg2rad;

        float abs_yaw = base_yaw + cfg.aa_yaw_offset * deg2rad;
        if (manual_aa == 1) abs_yaw -= std::numbers::pi_v<float> * 0.5f;
        else if (manual_aa == 2) abs_yaw += std::numbers::pi_v<float> * 0.5f;
        else if (manual_aa == 3) abs_yaw += std::numbers::pi_v<float>;
        else if (cfg.aa_yaw == 1) abs_yaw += std::numbers::pi_v<float>;
        else if (cfg.aa_yaw == 2) {
            st.aa_spin_angle_deg = std::fmod(st.aa_spin_angle_deg + cfg.aa_spin_speed * dt_sec, 360.0);
            abs_yaw += static_cast<float>(st.aa_spin_angle_deg) * deg2rad;
        } else if (cfg.aa_yaw == 3) {
            abs_yaw += std::numbers::pi_v<float> + (st.aa_jitter_flip ? 1.0f : -1.0f) * cfg.aa_jitter_range * deg2rad;
        } else if (cfg.aa_yaw == 4) {
            const float u = static_cast<float>(st.aa_rng_state & 0xFFFFu) / 65535.0f;
            abs_yaw += (u * 2.0f - 1.0f) * std::numbers::pi_v<float>;
        } else if (cfg.aa_yaw == 5) {
            st.aa_spin_angle_deg = std::fmod(st.aa_spin_angle_deg + cfg.aa_spin_speed * dt_sec, 360.0);
            abs_yaw += std::numbers::pi_v<float> + std::sin(static_cast<float>(st.aa_spin_angle_deg) * deg2rad) * 55.0f * deg2rad;
        } else if (cfg.aa_yaw == 6) {
            abs_yaw += (st.aa_jitter_flip ? 90.0f : -90.0f) * deg2rad;
        } else if (cfg.aa_yaw == 7) {
            abs_yaw -= std::numbers::pi_v<float> * 0.5f;
        } else if (cfg.aa_yaw == 8) {
            abs_yaw += std::numbers::pi_v<float> * 0.5f;
        }
        aa_yaw = abs_yaw;
    }

    const float t_sec = static_cast<float>(GetTickCount64() % 1000000ULL) * 0.001f;
    *out_assist = cfg.to_assist_override(resolved, aa_yaw, aa_pitch, t_sec);

    EspFrameData esp{};
    esp.active = true;
    esp.camera.eye = {cam->eye[0], cam->eye[1], cam->eye[2]};
    esp.camera.yaw = cam->yaw_rad;
    esp.camera.pitch = cam->pitch_rad;
    esp.camera.fov_16_9 = cam->fov_deg;
    esp.local_feet = {cam->local_feet.x, cam->local_feet.y, cam->local_feet.z};
    esp.sim_yaw_rad = cam->sim_yaw_rad;
    esp.aa_rel_yaw_rad = aa_yaw - cam->sim_yaw_rad;
    esp.aa_active_now = cfg.aa_enabled && resolved.aa;
    esp.third_person_active = cfg.third_person && resolved.third_person;
    esp.esp_active_now = cfg.esp_enabled && resolved.esp;
    esp.weapon_name = cam->weapon_name;
    esp.speed_mps = cam->speed_mps;
    esp.on_ground = cam->on_ground;
    esp.hitmarker_age = cam->hitmarker_age;
    esp.kill_flash_age = cam->kill_flash_age;
    esp.hitmarker_headshot = cam->hitmarker_headshot;
    esp.hitmarker_kill = cam->hitmarker_kill;
    esp.recoil_yaw_rad = cam->recoil_yaw_rad;
    esp.recoil_pitch_rad = cam->recoil_pitch_rad;
    esp.is_sniper_unscoped = cam->is_sniper_unscoped;
    esp.local_health = cam->local_health;
    esp.local_max_health = cam->local_max_health;
    esp.local_armor = cam->local_armor;
    esp.local_dead = cam->local_dead;
    const auto add_bind = [&](const char* lbl, bool on, const Keybind& kb) {
        if (on) esp.active_binds.push_back({lbl, kb.vk != 0 ? kb.mode : 0});
    };
    add_bind("Aimbot", cfg.aim_enabled && resolved.aim, cfg.kb_aim);
    add_bind("Triggerbot", cfg.trigger_enabled && resolved.trigger, cfg.kb_trigger);
    add_bind("Spinbot / AA", cfg.aa_enabled && resolved.aa, cfg.kb_aa);
    add_bind("Third Person", cfg.third_person && resolved.third_person, cfg.kb_third_person);
    add_bind("Fake Duck", cfg.fake_duck && resolved.fake_duck, cfg.kb_fake_duck);
    add_bind("Slow Walk", cfg.slow_walk && resolved.slow_walk, cfg.kb_slow_walk);
    add_bind("Double Tap", cfg.double_tap, {});
    add_bind("Backtrack", cfg.backtrack_enabled, {});
    add_bind("Knife Aura", cfg.knife_aura, {});
    add_bind("God Mode", cfg.god_mode, {});

    if (targets && target_count > 0) {
        esp.targets.reserve(target_count);
        for (std::size_t i = 0; i < target_count; ++i) {
            const auto& in = targets[i];
            EspTarget t{};
            t.id = in.id;
            t.is_sphere = in.is_sphere;
            t.visible = in.visible;
            t.is_ally = in.is_ally;
            t.reloading = in.reloading;
            t.airborne = in.airborne;
            t.scoped = in.scoped;
            t.carrying_spike = in.carrying_spike;
            t.planting_spike = in.planting_spike;
            t.spawn_protected = in.spawn_protected;
            t.health = in.health;
            t.max_health = in.max_health;
            t.armor = in.armor;
            t.distance = in.distance;
            t.radius = in.radius;
            t.yaw_rad = in.yaw_rad;
            t.pitch_rad = in.pitch_rad;
            t.feet = {in.feet.x, in.feet.y, in.feet.z};
            t.head = {in.head.x, in.head.y, in.head.z};
            t.velocity = {in.velocity.x, in.velocity.y, in.velocity.z};
            t.name = in.name;
            t.weapon_name = in.weapon_name;
            t.joint_count = std::min<std::size_t>(in.joint_count, t.joints.size());
            for (std::size_t j = 0; j < t.joint_count; ++j) {
                t.joints[j] = {in.joints[j].x, in.joints[j].y, in.joints[j].z};
            }
            esp.targets.push_back(std::move(t));
        }
    }
    std::scoped_lock lk(st.esp_mu);
    st.latest_esp = std::move(esp);
}

void on_overlay_present_cb(void* ud, float screen_w, float screen_h)
{
    auto& st = *static_cast<PluginState*>(ud);
    if (st.shutting_down.load() || !ensure_imgui(st)) return;

    auto* prev = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(st.imgui_ctx);

    CheatSettings cfg = st.store.snapshot();
    auto& io = ImGui::GetIO();
    if (cfg.menu_open) {
        io.ConfigFlags &= ~(ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange);
    } else {
        io.ConfigFlags |= (ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange);
    }
    io.DisplaySize = ImVec2(screen_w, screen_h);

    std::vector<PendingMsg> msgs;
    {
        std::scoped_lock lk(st.msg_mu);
        msgs.swap(st.pending_msgs);
    }
    if (st.hwnd && cfg.menu_open) {
        for (const auto& m : msgs) {
            ImGui_ImplWin32_WndProcHandler(st.hwnd, m.msg, static_cast<WPARAM>(m.wp), static_cast<LPARAM>(m.lp));
        }
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    EspFrameData esp_copy;
    {
        std::scoped_lock lk(st.esp_mu);
        esp_copy = st.latest_esp;
    }

    const CheatFonts fonts{st.font_head, st.font_label, st.font_val};
    auto* bg = ImGui::GetBackgroundDrawList();
    const float fps = io.Framerate > 1.0f ? io.Framerate : 144.0f;
    draw_cheat_esp_and_hud(bg, screen_w, screen_h, esp_copy, cfg, fps, fonts);
    draw_custom_crosshair(bg, screen_w, screen_h, cfg, esp_copy);

    if (cfg.menu_open) {
        CheatStore::ConfigAction act = CheatStore::ConfigAction::none;
        draw_cheat_menu(cfg, fonts, screen_w, screen_h, &act, st.config_status);
        if (act != CheatStore::ConfigAction::none) st.store.request_config_action(act);
        st.store.mutate([&](CheatSettings& s) {
            const bool keep_open = s.menu_open;
            s = cfg;
            s.menu_open = keep_open;
        });
    }

    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ImGui::SetCurrentContext(prev);
}

void on_unload_cb(void* ud)
{
    auto& st = *static_cast<PluginState*>(ud);
    st.shutting_down.store(true);
    shutdown_imgui(st);
}

bool attach_with_api(const BlupPluginApiV1* api)
{
    if (!api || api->sdk_version != BLUP_PLUGIN_SDK_VERSION) return false;
    auto& st = state();
    if (st.registered.exchange(true)) return true;

    st.api = api;
    st.cfg_path = default_cheat_config_path();
    st.store.mutate([&](CheatSettings& s) { (void)load_cheat_config(s, st.cfg_path); });

    static const BlupPluginCallbacksV1 cb{
        static_cast<std::uint32_t>(sizeof(BlupPluginCallbacksV1)),
        &state(),
        &on_overlay_present_cb,
        &on_wndproc_cb,
        &on_tick_assist_cb,
        &on_unload_cb,
    };
    return api->register_callbacks(&cb);
}

DWORD WINAPI attach_worker(LPVOID)
{
    for (int i = 0; i < 200; ++i) {
        if (state().registered.load()) return 0;
        if (auto get_api = reinterpret_cast<BlupGetPluginApiFn>(
                GetProcAddress(GetModuleHandleW(nullptr), "BlupGetPluginApi"))) {
            if (const auto* api = get_api()) {
                if (attach_with_api(api)) return 0;
            }
        }
        Sleep(50);
    }
    return 0;
}

} // namespace

extern "C" __declspec(dllexport) bool BlupPluginInit(const BlupPluginApiV1* api)
{
    return attach_with_api(api);
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        HANDLE h = CreateThread(nullptr, 0, &attach_worker, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    } else if (reason == DLL_PROCESS_DETACH) {
        auto& st = state();
        st.shutting_down.store(true);
        if (st.api && st.registered.exchange(false)) {
            static const BlupPluginCallbacksV1 cb{
                static_cast<std::uint32_t>(sizeof(BlupPluginCallbacksV1)),
                &state(),
                &on_overlay_present_cb,
                &on_wndproc_cb,
                &on_tick_assist_cb,
                &on_unload_cb,
            };
            st.api->unregister_callbacks(&cb);
        }
        shutdown_imgui(st);
    }
    return TRUE;
}
