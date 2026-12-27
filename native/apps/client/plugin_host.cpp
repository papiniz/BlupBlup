#include "plugin_host.hpp"

#include "av/render/static_map.hpp"

#include <cmath>
#include <cstring>

namespace aimval {
namespace {

bool sdk_register_callbacks(const BlupPluginCallbacksV1* cb)
{
    return PluginHost::instance().register_callbacks(cb);
}

void sdk_unregister_callbacks(const BlupPluginCallbacksV1* cb)
{
    PluginHost::instance().unregister_callbacks(cb);
}

HWND sdk_get_hwnd() { return PluginHost::instance().hwnd(); }
ID3D11Device* sdk_get_device() { return PluginHost::instance().device(); }
ID3D11DeviceContext* sdk_get_context() { return PluginHost::instance().context(); }

bool sdk_world_to_screen(const BlupCameraState* cam, BlupVec3 world, float* out_x, float* out_y)
{
    if (!cam || !out_x || !out_y || cam->screen_w <= 1.0f || cam->screen_h <= 1.0f) return false;
    const auto fwd_a = av::map_forward(cam->yaw_rad, cam->pitch_rad);
    const double fx = fwd_a[0], fy = fwd_a[1], fz = fwd_a[2];
    const double rx = std::cos(static_cast<double>(cam->yaw_rad));
    const double ry = 0.0;
    const double rz = -std::sin(static_cast<double>(cam->yaw_rad));
    const double ux = fy * rz - fz * ry;
    const double uy = fz * rx - fx * rz;
    const double uz = fx * ry - fy * rx;

    const double dx = world.x - static_cast<double>(cam->eye[0]);
    const double dy = world.y - static_cast<double>(cam->eye[1]);
    const double dz = world.z - static_cast<double>(cam->eye[2]);
    const double depth = dx * fx + dy * fy + dz * fz;
    if (depth <= 0.05) return false;

    const double tan_half_h = std::tan((static_cast<double>(cam->fov_deg) * 3.14159265358979323846 / 180.0) * 0.5);
    const double aspect = static_cast<double>(cam->screen_w) / static_cast<double>(cam->screen_h);
    const double nx = (dx * rx + dy * ry + dz * rz) / (depth * tan_half_h);
    const double ny = (dx * ux + dy * uy + dz * uz) / (depth * (tan_half_h / aspect));
    *out_x = static_cast<float>((nx + 1.0) * 0.5 * cam->screen_w);
    *out_y = static_cast<float>((1.0 - ny) * 0.5 * cam->screen_h);
    return true;
}

const BlupPluginApiV1 kApi{
    BLUP_PLUGIN_SDK_VERSION,
    &sdk_get_hwnd,
    &sdk_get_device,
    &sdk_get_context,
    &sdk_register_callbacks,
    &sdk_unregister_callbacks,
    &sdk_world_to_screen,
};

} // namespace

PluginHost& PluginHost::instance()
{
    static PluginHost inst;
    return inst;
}

void PluginHost::set_render_env(HWND hwnd, ID3D11Device* device, ID3D11DeviceContext* context)
{
    std::scoped_lock lk(mu_);
    hwnd_ = hwnd;
    device_ = device;
    context_ = context;
}

void PluginHost::clear_render_env()
{
    unload_all();
    std::scoped_lock lk(mu_);
    hwnd_ = nullptr;
    device_ = nullptr;
    context_ = nullptr;
}

bool PluginHost::load_cli_plugin(const std::filesystem::path& dll_path)
{
    HMODULE mod = LoadLibraryW(dll_path.c_str());
    if (!mod) return false;
    {
        std::scoped_lock lk(mu_);
        loaded_modules_.push_back(mod);
    }
    if (auto init_fn = reinterpret_cast<BlupPluginInitFn>(GetProcAddress(mod, "BlupPluginInit"))) {
        if (!init_fn(&kApi)) {
            return false;
        }
    }
    return true;
}

void PluginHost::unload_all()
{
    std::vector<BlupPluginCallbacksV1> cbs;
    std::vector<HMODULE> mods;
    {
        std::scoped_lock lk(mu_);
        cbs.swap(callbacks_);
        mods.swap(loaded_modules_);
        plugin_count_.store(0, std::memory_order_relaxed);
        menu_captures_input_.store(false, std::memory_order_relaxed);
    }
    for (const auto& cb : cbs) {
        if (cb.on_unload) cb.on_unload(cb.user_data);
    }
    for (HMODULE mod : mods) {
        if (mod) FreeLibrary(mod);
    }
}

bool PluginHost::register_callbacks(const BlupPluginCallbacksV1* cb)
{
    if (!cb || cb->struct_size < sizeof(BlupPluginCallbacksV1)) return false;
    std::scoped_lock lk(mu_);
    for (const auto& existing : callbacks_) {
        if (existing.user_data == cb->user_data &&
            existing.on_overlay_present == cb->on_overlay_present &&
            existing.on_tick_assist == cb->on_tick_assist) {
            return true;
        }
    }
    callbacks_.push_back(*cb);
    plugin_count_.store(callbacks_.size(), std::memory_order_relaxed);
    return true;
}

void PluginHost::unregister_callbacks(const BlupPluginCallbacksV1* cb)
{
    if (!cb) return;
    std::scoped_lock lk(mu_);
    std::erase_if(callbacks_, [&](const BlupPluginCallbacksV1& x) {
        return x.user_data == cb->user_data && x.on_overlay_present == cb->on_overlay_present;
    });
    plugin_count_.store(callbacks_.size(), std::memory_order_relaxed);
    if (callbacks_.empty()) menu_captures_input_.store(false, std::memory_order_relaxed);
}

bool PluginHost::dispatch_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    std::vector<BlupPluginCallbacksV1> copy;
    {
        std::scoped_lock lk(mu_);
        if (callbacks_.empty()) return false;
        copy = callbacks_;
    }
    bool handled = false;
    for (const auto& cb : copy) {
        if (cb.on_wndproc) {
            bool one = false;
            cb.on_wndproc(cb.user_data, hwnd, msg, static_cast<std::uintptr_t>(wparam),
                          static_cast<std::intptr_t>(lparam), &one);
            if (one) handled = true;
        }
    }
    return handled;
}

BlupAssistOverride PluginHost::dispatch_tick_assist(const BlupCameraState& cam,
                                                      const BlupTargetInfo* targets,
                                                      std::size_t target_count,
                                                      float dt_sec)
{
    BlupAssistOverride out{};
    out.fire_rate_scale = 1.0f;
    out.hitbox_scale = 1.0;
    out.damage_multiplier = 1.0f;
    out.speed_multiplier = 1.0f;
    out.slow_walk_speed = 0.45f;
    out.time_scale = 1.0f;
    out.fov_degrees = 180.0f;
    out.aim_smooth = 1.0f;
    out.tp_distance = 2.75f;
    out.tp_up = 0.28f;
    out.fov_override = 112.0f;
    out.vm_fov_override = 86.0f;
    out.aspect_ratio = 1.333f;
    out.night_brightness = 0.25f;
    out.fog_near = 8.0f;
    out.fog_far = 36.0f;

    std::vector<BlupPluginCallbacksV1> copy;
    {
        std::scoped_lock lk(mu_);
        if (callbacks_.empty()) {
            menu_captures_input_.store(false, std::memory_order_relaxed);
            return out;
        }
        copy = callbacks_;
    }
    bool any_capture = false;
    for (const auto& cb : copy) {
        if (cb.on_tick_assist) {
            cb.on_tick_assist(cb.user_data, &cam, targets, target_count, &out, dt_sec);
            if (out.menu_captures_input) any_capture = true;
        }
    }
    menu_captures_input_.store(any_capture, std::memory_order_relaxed);
    // Hard engine restrictions: external/internal plugins cannot enable godmode, time stop, freeze, fly or noclip.
    out.god_mode = false;
    out.pause_timer = false;
    out.time_scale = 1.0f;
    out.freeze_bots = false;
    return out;
}

void PluginHost::dispatch_overlay_present(float screen_w, float screen_h)
{
    std::vector<BlupPluginCallbacksV1> copy;
    {
        std::scoped_lock lk(mu_);
        if (callbacks_.empty()) return;
        copy = callbacks_;
    }
    for (const auto& cb : copy) {
        if (cb.on_overlay_present) {
            cb.on_overlay_present(cb.user_data, screen_w, screen_h);
        }
    }
}

HWND PluginHost::hwnd() const noexcept
{
    std::scoped_lock lk(mu_);
    return hwnd_;
}

ID3D11Device* PluginHost::device() const noexcept
{
    std::scoped_lock lk(mu_);
    return device_;
}

ID3D11DeviceContext* PluginHost::context() const noexcept
{
    std::scoped_lock lk(mu_);
    return context_;
}

} // namespace aimval

extern "C" __declspec(dllexport) const BlupPluginApiV1* BlupGetPluginApi()
{
    return &aimval::kApi;
}
