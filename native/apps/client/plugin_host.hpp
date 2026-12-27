#pragma once

#include "../../sdk/blup_plugin_sdk.hpp"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <vector>

namespace aimval {

class PluginHost {
public:
    static PluginHost& instance();

    void set_render_env(HWND hwnd, ID3D11Device* device, ID3D11DeviceContext* context);
    void clear_render_env();

    bool load_cli_plugin(const std::filesystem::path& dll_path);
    void unload_all();

    bool register_callbacks(const BlupPluginCallbacksV1* cb);
    void unregister_callbacks(const BlupPluginCallbacksV1* cb);

    bool has_plugins() const noexcept { return plugin_count_.load(std::memory_order_relaxed) > 0; }
    bool captures_input() const noexcept { return menu_captures_input_.load(std::memory_order_relaxed); }

    bool dispatch_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    BlupAssistOverride dispatch_tick_assist(const BlupCameraState& cam,
                                            const BlupTargetInfo* targets,
                                            std::size_t target_count,
                                            float dt_sec);
    void dispatch_overlay_present(float screen_w, float screen_h);

    HWND hwnd() const noexcept;
    ID3D11Device* device() const noexcept;
    ID3D11DeviceContext* context() const noexcept;

private:
    PluginHost() = default;

    mutable std::mutex mu_;
    HWND hwnd_{};
    ID3D11Device* device_{};
    ID3D11DeviceContext* context_{};
    std::vector<BlupPluginCallbacksV1> callbacks_;
    std::vector<HMODULE> loaded_modules_;
    std::atomic<std::size_t> plugin_count_{0};
    std::atomic<bool> menu_captures_input_{false};
};

} // namespace aimval

extern "C" __declspec(dllexport) const BlupPluginApiV1* BlupGetPluginApi();
