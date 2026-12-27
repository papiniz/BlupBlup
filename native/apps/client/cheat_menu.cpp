#include "cheat_menu.hpp"
#include "mp_net.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <DirectXMath.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <format>
#include <numbers>
#include <string>

namespace aimval {
namespace {

using namespace DirectX;

ImU32 col_u32(const std::array<float, 4>& c, float alpha_mul = 1.0f)
{
    return IM_COL32(
        static_cast<int>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f),
        static_cast<int>(std::clamp(c[3] * alpha_mul, 0.0f, 1.0f) * 255.0f));
}

std::array<float, 4> hsv_rgba(float h, float s, float v, float a = 1.0f)
{
    float r = v, g = v, b = v;
    ImGui::ColorConvertHSVtoRGB(std::fmod(std::max(0.0f, h), 1.0f), s, v, r, g, b);
    return {r, g, b, a};
}

std::array<float, 4> resolve_color(const std::array<float, 4>& base, const CheatSettings& cfg, float phase_offset = 0.0f)
{
    if (!cfg.rainbow_mode) return base;
    const float hue = static_cast<float>(ImGui::GetTime()) * cfg.rainbow_speed + phase_offset;
    return hsv_rgba(hue, 0.90f, 1.0f, base[3]);
}

std::string vk_name(int vk)
{
    if (vk <= 0) return "NONE";
    switch (vk) {
    case VK_LBUTTON: return "M1";
    case VK_RBUTTON: return "M2";
    case VK_MBUTTON: return "M3";
    case VK_XBUTTON1: return "M4";
    case VK_XBUTTON2: return "M5";
    case VK_BACK: return "BACK";
    case VK_TAB: return "TAB";
    case VK_RETURN: return "ENTER";
    case VK_SHIFT:
    case VK_LSHIFT: return "LSHIFT";
    case VK_RSHIFT: return "RSHIFT";
    case VK_CONTROL:
    case VK_LCONTROL: return "LCTRL";
    case VK_RCONTROL: return "RCTRL";
    case VK_MENU:
    case VK_LMENU: return "LALT";
    case VK_RMENU: return "RALT";
    case VK_CAPITAL: return "CAPS";
    case VK_SPACE: return "SPACE";
    case VK_PRIOR: return "PGUP";
    case VK_NEXT: return "PGDN";
    case VK_END: return "END";
    case VK_HOME: return "HOME";
    case VK_LEFT: return "LEFT";
    case VK_UP: return "UP";
    case VK_RIGHT: return "RIGHT";
    case VK_DOWN: return "DOWN";
    case VK_INSERT: return "INS";
    case VK_DELETE: return "DEL";
    case VK_OEM_3: return "~";
    case VK_OEM_MINUS: return "-";
    case VK_OEM_PLUS: return "=";
    case VK_OEM_4: return "[";
    case VK_OEM_6: return "]";
    case VK_OEM_1: return ";";
    case VK_OEM_7: return "'";
    case VK_OEM_COMMA: return ",";
    case VK_OEM_PERIOD: return ".";
    case VK_OEM_2: return "/";
    case VK_OEM_5: return "\\";
    default: break;
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        return std::format("F{}", vk - VK_F1 + 1);
    }
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
        return std::string(1, static_cast<char>(vk));
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        return std::format("NUM{}", vk - VK_NUMPAD0);
    }
    return std::format("VK{:02X}", vk);
}

struct ScreenProj {
    XMMATRIX view_proj;
    float width{};
    float height{};
    XMFLOAT3 eye{};
    XMFLOAT3 forward{};
    XMFLOAT3 right{};
    XMFLOAT3 up{};
};

ScreenProj make_proj(const av::MapCamera& cam, float width, float height)
{
    const auto fwd = av::map_forward(cam.yaw, cam.pitch);
    const XMVECTOR eye_v = XMVectorSet(cam.eye[0], cam.eye[1], cam.eye[2], 1.0f);
    const XMVECTOR fwd_v = XMVectorSet(fwd[0], fwd[1], fwd[2], 0.0f);
    const XMVECTOR up_world = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    XMMATRIX view = XMMatrixLookToRH(eye_v, fwd_v, up_world);
    if (cam.roll != 0.0f) {
        view = view * XMMatrixRotationZ(cam.roll);
    }
    const float tan_y = std::tan(cam.fov_16_9 * (std::numbers::pi_v<float> / 360.0f)) * 9.0f / 16.0f;
    const XMMATRIX proj = XMMatrixPerspectiveFovRH(
        std::atan(tan_y) * 2.0f, std::max(1.0f, width) / std::max(1.0f, height), 0.1f, 200.0f);

    XMVECTOR right_v = XMVector3Normalize(XMVector3Cross(fwd_v, up_world));
    XMVECTOR up_v = XMVector3Cross(right_v, fwd_v);
    ScreenProj out{};
    out.view_proj = view * proj;
    out.width = width;
    out.height = height;
    out.eye = {cam.eye[0], cam.eye[1], cam.eye[2]};
    out.forward = {fwd[0], fwd[1], fwd[2]};
    XMStoreFloat3(&out.right, right_v);
    XMStoreFloat3(&out.up, up_v);
    return out;
}

bool world_to_screen(const ScreenProj& sp, const av::sim::Vec3& world, ImVec2& out)
{
    const XMVECTOR p = XMVectorSet(static_cast<float>(world.x), static_cast<float>(world.y),
                                   static_cast<float>(world.z), 1.0f);
    const XMVECTOR clip = XMVector4Transform(p, sp.view_proj);
    XMFLOAT4 c{};
    XMStoreFloat4(&c, clip);
    if (c.w <= 0.01f) {
        return false;
    }
    const float inv_w = 1.0f / c.w;
    const float ndc_x = c.x * inv_w;
    const float ndc_y = c.y * inv_w;
    out.x = (ndc_x * 0.5f + 0.5f) * sp.width;
    out.y = (0.5f - ndc_y * 0.5f) * sp.height;
    return std::isfinite(out.x) && std::isfinite(out.y);
}

void draw_world_box_3d(ImDrawList* dl, const ScreenProj& sp,
                       const av::sim::Vec3& min_pt, const av::sim::Vec3& max_pt,
                       ImU32 color, float thick = 1.3f, bool outline = true)
{
    const std::array<av::sim::Vec3, 8> corners{{
        {min_pt.x, min_pt.y, min_pt.z},
        {max_pt.x, min_pt.y, min_pt.z},
        {max_pt.x, min_pt.y, max_pt.z},
        {min_pt.x, min_pt.y, max_pt.z},
        {min_pt.x, max_pt.y, min_pt.z},
        {max_pt.x, max_pt.y, min_pt.z},
        {max_pt.x, max_pt.y, max_pt.z},
        {min_pt.x, max_pt.y, max_pt.z},
    }};
    std::array<ImVec2, 8> scr{};
    for (std::size_t i = 0; i < 8; ++i) {
        if (!world_to_screen(sp, corners[i], scr[i])) return;
    }
    static constexpr std::array<std::pair<int, int>, 12> kEdges{{
        {0, 1}, {1, 2}, {2, 3}, {3, 0},
        {4, 5}, {5, 6}, {6, 7}, {7, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7},
    }};
    for (const auto& [a, b] : kEdges) {
        if (outline) {
            dl->AddLine(scr[a], scr[b], IM_COL32(0, 0, 0, 175), thick + 1.6f);
        }
        dl->AddLine(scr[a], scr[b], color, thick);
    }
}

void draw_world_circle_3d(ImDrawList* dl, const ScreenProj& sp,
                          const av::sim::Vec3& center, double radius,
                          ImU32 color, int segs = 24, float thick = 1.4f)
{
    ImVec2 prev{};
    bool has_prev = false;
    ImVec2 first{};
    bool has_first = false;
    for (int i = 0; i < segs; ++i) {
        const double ang = (2.0 * std::numbers::pi * i) / segs;
        const av::sim::Vec3 wp{center.x + std::cos(ang) * radius, center.y + 0.03,
                               center.z + std::sin(ang) * radius};
        ImVec2 scr{};
        if (world_to_screen(sp, wp, scr)) {
            if (!has_first) {
                first = scr;
                has_first = true;
            }
            if (has_prev) {
                dl->AddLine(prev, scr, color, thick);
            }
            prev = scr;
            has_prev = true;
        } else {
            has_prev = false;
        }
    }
    if (has_prev && has_first) {
        dl->AddLine(prev, first, color, thick);
    }
}

void draw_corner_box(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 color, float thick)
{
    const float w = x1 - x0;
    const float h = y1 - y0;
    const float cw = std::max(4.0f, w * 0.24f);
    const float ch = std::max(4.0f, h * 0.22f);
    const ImU32 outline = IM_COL32(0, 0, 0, 210);

    const auto corner = [&](float sx, float sy, float dx, float dy) {
        dl->AddLine({sx, sy}, {sx + dx, sy}, outline, thick + 2.0f);
        dl->AddLine({sx, sy}, {sx, sy + dy}, outline, thick + 2.0f);
        dl->AddLine({sx, sy}, {sx + dx, sy}, color, thick);
        dl->AddLine({sx, sy}, {sx, sy + dy}, color, thick);
    };
    corner(x0, y0, cw, ch);
    corner(x1, y0, -cw, ch);
    corner(x0, y1, cw, -ch);
    corner(x1, y1, -cw, -ch);
}

void draw_shadow_text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text)
{
    dl->AddText(font, size, {pos.x + 1.0f, pos.y + 1.0f}, IM_COL32(0, 0, 0, 220), text);
    dl->AddText(font, size, pos, color, text);
}

void draw_radar_overlay(ImDrawList* dl, const EspFrameData& data, const CheatSettings& cfg,
                        ImFont* font, float screen_w, float screen_h)
{
    const float size = std::clamp(cfg.radar_size, 110.0f, 360.0f);
    const float rx = std::clamp(cfg.radar_x, 8.0f, std::max(8.0f, screen_w - size - 8.0f));
    const float ry = std::clamp(cfg.radar_y, 8.0f, std::max(8.0f, screen_h - size - 8.0f));
    const float half = size * 0.5f;
    const ImVec2 rc{rx + half, ry + half};
    const int alpha_u8 = static_cast<int>(std::clamp(cfg.radar_alpha, 0.25f, 1.0f) * 235.0f);

    dl->PushClipRect({rx, ry}, {rx + size, ry + size}, true);
    dl->AddRectFilled({rx, ry}, {rx + size, ry + size}, IM_COL32(10, 12, 18, alpha_u8), 8.0f);
    dl->AddCircle(rc, half * 0.36f, IM_COL32(255, 255, 255, 20), 40, 1.0f);
    dl->AddCircle(rc, half * 0.72f, IM_COL32(255, 255, 255, 26), 48, 1.0f);
    dl->AddLine({rx, rc.y}, {rx + size, rc.y}, IM_COL32(255, 255, 255, 24), 1.0f);
    dl->AddLine({rc.x, ry}, {rc.x, ry + size}, IM_COL32(255, 255, 255, 24), 1.0f);

    const float yaw = data.camera.yaw;
    const float half_fov_rad = (data.camera.fov_16_9 * 0.5f) * (std::numbers::pi_v<float> / 180.0f);

    if (cfg.radar_show_fov) {
        const float cone_len = half * 0.85f;
        const float base_ang = cfg.radar_rotate ? -std::numbers::pi_v<float> * 0.5f
                                                : std::atan2(-std::cos(yaw), -std::sin(yaw));
        const ImVec2 p1{rc.x + std::cos(base_ang - half_fov_rad) * cone_len,
                        rc.y + std::sin(base_ang - half_fov_rad) * cone_len};
        const ImVec2 p2{rc.x + std::cos(base_ang + half_fov_rad) * cone_len,
                        rc.y + std::sin(base_ang + half_fov_rad) * cone_len};
        dl->AddTriangleFilled(rc, p1, p2, IM_COL32(255, 255, 255, 16));
        dl->AddLine(rc, p1, IM_COL32(255, 255, 255, 48), 1.0f);
        dl->AddLine(rc, p2, IM_COL32(255, 255, 255, 48), 1.0f);
    }

    const float px_per_m = (half - 10.0f) / std::max(10.0f, cfg.radar_range);
    const float sin_y = std::sin(yaw);
    const float cos_y = std::cos(yaw);
    for (const auto& t : data.targets) {
        if (t.is_sphere && !cfg.esp_spheres) continue;
        const float dx = static_cast<float>(t.feet.x - data.local_feet.x);
        const float dz = static_cast<float>(t.feet.z - data.local_feet.z);
        const float dy = static_cast<float>(t.feet.y - data.local_feet.y);
        float rx_m = dx;
        float ry_m = dz;
        if (cfg.radar_rotate) {
            rx_m = dx * cos_y - dz * sin_y;
            const float fwd_m = -dx * sin_y - dz * cos_y;
            ry_m = -fwd_m;
        }
        float sx = rx_m * px_per_m;
        float sy = ry_m * px_per_m;
        const float max_d = half - 8.0f;
        const float dist_px = std::hypot(sx, sy);
        if (dist_px > max_d) {
            const float k = max_d / dist_px;
            sx *= k;
            sy *= k;
        }
        const ImVec2 dot{rc.x + sx, rc.y + sy};
        ImU32 col = t.visible ? col_u32(cfg.esp_vis_color)
                              : (t.wallbangable ? IM_COL32(255, 175, 55, 255) : col_u32(cfg.esp_occ_color));
        if (t.is_locked) col = IM_COL32(255, 225, 65, 255);
        dl->AddCircleFilled(dot, 4.4f, IM_COL32(0, 0, 0, 220), 12);
        dl->AddCircleFilled(dot, 3.2f, col, 12);
        if (dy > 1.75f) {
            dl->AddTriangleFilled({dot.x, dot.y - 7.5f}, {dot.x - 3.0f, dot.y - 4.0f},
                                  {dot.x + 3.0f, dot.y - 4.0f}, col);
        } else if (dy < -1.75f) {
            dl->AddTriangleFilled({dot.x, dot.y + 7.5f}, {dot.x - 3.0f, dot.y + 4.0f},
                                  {dot.x + 3.0f, dot.y + 4.0f}, col);
        }
        if (cfg.radar_show_names && !t.name.empty()) {
            draw_shadow_text(dl, font, 10.0f, {dot.x + 5.0f, dot.y - 5.0f}, IM_COL32(235, 238, 245, 230),
                             t.name.c_str());
        }
    }

    const float p_ang = cfg.radar_rotate ? -std::numbers::pi_v<float> * 0.5f
                                         : std::atan2(-cos_y, -sin_y);
    const ImVec2 tip{rc.x + std::cos(p_ang) * 7.0f, rc.y + std::sin(p_ang) * 7.0f};
    const ImVec2 lw{rc.x + std::cos(p_ang - 2.35f) * 5.5f, rc.y + std::sin(p_ang - 2.35f) * 5.5f};
    const ImVec2 rw{rc.x + std::cos(p_ang + 2.35f) * 5.5f, rc.y + std::sin(p_ang + 2.35f) * 5.5f};
    dl->AddTriangleFilled(tip, lw, rw, IM_COL32(255, 255, 255, 255));
    dl->AddTriangle(tip, lw, rw, IM_COL32(0, 0, 0, 220), 1.2f);
    dl->PopClipRect();

    const ImU32 accent = col_u32(resolve_color({1.0f, 0.20f, 0.34f, 0.90f}, cfg, 0.1f));
    dl->AddRect({rx, ry}, {rx + size, ry + size}, IM_COL32(45, 54, 76, 220), 8.0f, 0, 1.3f);
    dl->AddRectFilled({rx + 12.0f, ry}, {rx + size - 12.0f, ry + 2.5f}, accent, 1.5f);
    const std::string hdr = std::format("RADAR  {:.0f}m", cfg.radar_range);
    draw_shadow_text(dl, font, 10.5f, {rx + 7.0f, ry + 4.0f}, IM_COL32(190, 198, 214, 220), hdr.c_str());
}

void draw_keybind_hud(ImDrawList* dl, const EspFrameData& data, const CheatSettings& cfg,
                      ImFont* font, float screen_h)
{
    if (!cfg.show_keybind_list || data.active_binds.empty()) return;
    const float x = cfg.radar_enabled ? cfg.radar_x : 18.0f;
    const float y = cfg.radar_enabled ? (cfg.radar_y + cfg.radar_size + 12.0f) : 140.0f;
    if (y > screen_h - 40.0f) return;

    const float row_h = 17.0f;
    const float w = 186.0f;
    const float h = 24.0f + static_cast<float>(data.active_binds.size()) * row_h + 6.0f;
    const ImU32 accent = col_u32(resolve_color({1.0f, 0.20f, 0.34f, 1.0f}, cfg, 0.2f));

    dl->AddRectFilled({x, y}, {x + w, y + h}, IM_COL32(10, 12, 18, 205), 6.0f);
    dl->AddRect({x, y}, {x + w, y + h}, IM_COL32(45, 54, 76, 190), 6.0f);
    dl->AddRectFilled({x, y}, {x + w, y + 2.5f}, accent, 2.0f);
    draw_shadow_text(dl, font, 11.0f, {x + 8.0f, y + 5.0f}, IM_COL32(236, 240, 248, 245), "KEYBINDS");

    float ry = y + 23.0f;
    for (const auto& item : data.active_binds) {
        draw_shadow_text(dl, font, 11.5f, {x + 9.0f, ry}, IM_COL32(232, 236, 246, 240), item.name.c_str());
        const char* tag = item.mode == 1 ? "[HOLD]" : item.mode == 2 ? "[TOGGLE]" : "[ON]";
        const ImVec2 tsz = font->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, tag);
        draw_shadow_text(dl, font, 10.5f, {x + w - tsz.x - 8.0f, ry + 0.5f},
                         item.mode == 1 ? IM_COL32(115, 220, 255, 240) : IM_COL32(100, 255, 165, 240), tag);
        ry += row_h;
    }
}

void draw_velocity_graph_hud(ImDrawList* dl, const EspFrameData& data, const CheatSettings& cfg,
                             ImFont* font, float width, float height)
{
    static std::deque<float> vel_hist;
    vel_hist.push_back(static_cast<float>(data.speed_mps));
    if (vel_hist.size() > 96) vel_hist.pop_front();

    const float gw = 210.0f;
    const float gh = 48.0f;
    const float gx = (width - gw) * 0.5f;
    const float gy = height - 115.0f;
    const ImU32 accent = col_u32(resolve_color({1.0f, 0.25f, 0.42f, 1.0f}, cfg, 0.3f));

    dl->AddRectFilled({gx, gy}, {gx + gw, gy + gh}, IM_COL32(10, 12, 18, 195), 6.0f);
    dl->AddRect({gx, gy}, {gx + gw, gy + gh}, IM_COL32(45, 54, 76, 180), 6.0f);

    if (vel_hist.size() >= 2) {
        const float max_v = 12.0f;
        for (std::size_t i = 1; i < vel_hist.size(); ++i) {
            const float x0 = gx + 6.0f + (gw - 12.0f) * static_cast<float>(i - 1) / 95.0f;
            const float x1 = gx + 6.0f + (gw - 12.0f) * static_cast<float>(i) / 95.0f;
            const float y0 = gy + gh - 6.0f - std::clamp(vel_hist[i - 1] / max_v, 0.0f, 1.0f) * (gh - 22.0f);
            const float y1 = gy + gh - 6.0f - std::clamp(vel_hist[i] / max_v, 0.0f, 1.0f) * (gh - 22.0f);
            dl->AddLine({x0, y0}, {x1, y1}, accent, 1.5f);
        }
    }
    const std::string spd = std::format("{:.2f} m/s  |  {}", data.speed_mps, data.on_ground ? "GND" : "AIR");
    const ImVec2 sz = font->CalcTextSizeA(11.5f, FLT_MAX, 0.0f, spd.c_str());
    draw_shadow_text(dl, font, 11.5f, {gx + (gw - sz.x) * 0.5f, gy + 3.0f},
                     data.on_ground ? IM_COL32(238, 242, 250, 245) : IM_COL32(105, 225, 255, 255), spd.c_str());
}

void draw_fps_graph_hud(ImDrawList* dl, float fps, const CheatSettings& cfg, ImFont* font, float width)
{
    static std::deque<float> fps_hist;
    fps_hist.push_back(fps > 1.0f ? fps : 60.0f);
    if (fps_hist.size() > 80) fps_hist.pop_front();

    const float gw = 178.0f;
    const float gh = 44.0f;
    const float gx = width - gw - 18.0f;
    const float gy = 46.0f;
    const ImU32 accent = col_u32(resolve_color({0.25f, 0.90f, 0.65f, 1.0f}, cfg, 0.45f));

    dl->AddRectFilled({gx, gy}, {gx + gw, gy + gh}, IM_COL32(10, 12, 18, 190), 6.0f);
    dl->AddRect({gx, gy}, {gx + gw, gy + gh}, IM_COL32(45, 54, 76, 180), 6.0f);
    float peak = 120.0f;
    for (float f : fps_hist) peak = std::max(peak, f);
    if (fps_hist.size() >= 2) {
        for (std::size_t i = 1; i < fps_hist.size(); ++i) {
            const float x0 = gx + 5.0f + (gw - 10.0f) * static_cast<float>(i - 1) / 79.0f;
            const float x1 = gx + 5.0f + (gw - 10.0f) * static_cast<float>(i) / 79.0f;
            const float y0 = gy + gh - 5.0f - std::clamp(fps_hist[i - 1] / peak, 0.0f, 1.0f) * (gh - 20.0f);
            const float y1 = gy + gh - 5.0f - std::clamp(fps_hist[i] / peak, 0.0f, 1.0f) * (gh - 20.0f);
            dl->AddLine({x0, y0}, {x1, y1}, accent, 1.4f);
        }
    }
    const std::string lbl = std::format("FPS GRAPH  {:.0f} ({:.1f}ms)", fps, fps > 1.f ? 1000.f / fps : 0.f);
    draw_shadow_text(dl, font, 10.5f, {gx + 7.0f, gy + 3.0f}, IM_COL32(218, 224, 236, 240), lbl.c_str());
}

void draw_hit_logs_hud(ImDrawList* dl, const EspFrameData& data, ImFont* font)
{
    if (data.hit_logs.empty()) return;
    float y = 64.0f;
    for (const auto& item : data.hit_logs) {
        const float fade = std::clamp(1.0f - item.age_seconds / 4.0f, 0.0f, 1.0f);
        if (fade <= 0.05f) continue;
        const ImU32 col = item.kill ? IM_COL32(255, 80, 100, static_cast<int>(fade * 255))
            : item.headshot ? IM_COL32(255, 220, 75, static_cast<int>(fade * 255))
                            : IM_COL32(150, 235, 255, static_cast<int>(fade * 255));
        draw_shadow_text(dl, font, 12.0f, {18.0f, y}, col, item.text.c_str());
        y += 16.0f;
    }
}

void draw_bot_roster_hud(ImDrawList* dl, const EspFrameData& data, const CheatSettings& cfg,
                         ImFont* font, float width)
{
    if (data.targets.empty()) return;
    const std::size_t max_rows = std::min<std::size_t>(data.targets.size(), 8);
    const float w = 228.0f;
    const float row_h = 17.0f;
    const float h = 24.0f + static_cast<float>(max_rows) * row_h + 6.0f;
    const float x = width - w - 18.0f;
    const float y = cfg.show_fps_graph ? 98.0f : 48.0f;
    const ImU32 accent = col_u32(resolve_color({1.0f, 0.22f, 0.38f, 1.0f}, cfg, 0.6f));

    dl->AddRectFilled({x, y}, {x + w, y + h}, IM_COL32(10, 12, 18, 200), 6.0f);
    dl->AddRect({x, y}, {x + w, y + h}, IM_COL32(45, 54, 76, 185), 6.0f);
    dl->AddRectFilled({x, y}, {x + w, y + 2.5f}, accent, 2.0f);
    draw_shadow_text(dl, font, 11.0f, {x + 8.0f, y + 5.0f}, IM_COL32(236, 240, 248, 245), "TARGET ROSTER");

    float ry = y + 23.0f;
    for (std::size_t i = 0; i < max_rows; ++i) {
        const auto& t = data.targets[i];
        const char* st = t.visible ? "VIS" : (t.wallbangable ? "BANG" : "WALL");
        const ImU32 st_col = t.visible ? IM_COL32(85, 255, 165, 255)
            : (t.wallbangable ? IM_COL32(255, 180, 60, 255) : IM_COL32(255, 95, 115, 255));
        const std::string line = std::format("{} ({:.0f}HP | {:.0f}m)", t.name, std::max(0.0, t.health), t.distance);
        draw_shadow_text(dl, font, 11.0f, {x + 8.0f, ry}, IM_COL32(228, 232, 242, 240), line.c_str());
        const ImVec2 st_sz = font->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, st);
        draw_shadow_text(dl, font, 10.5f, {x + w - st_sz.x - 8.0f, ry}, st_col, st);
        ry += row_h;
    }
}

bool custom_toggle(const char* label, bool* v, std::array<float, 4>* color = nullptr)
{
    static std::unordered_map<const void*, float> toggle_anim;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    float& anim = toggle_anim[v];
    const float target = *v ? 1.0f : 0.0f;
    if (std::abs(anim - target) < 0.001f) anim = target;
    else anim += (target - anim) * std::min(1.0f, dt * 16.0f);

    ImGui::PushID(label);
    const float h = 18.0f;
    const float w = 36.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float right_reserve = color ? 26.0f : 0.0f;
    const float btn_w = std::max(w, avail - right_reserve);
    ImGui::InvisibleButton("##toggle", ImVec2(btn_w, h + 6.0f));
    const bool clicked = ImGui::IsItemClicked();
    if (clicked) {
        *v = !*v;
    }
    const bool hovered = ImGui::IsItemHovered();
    auto* dl = ImGui::GetWindowDrawList();

    const ImU32 text_col = hovered ? IM_COL32(255, 255, 255, 255)
        : (*v ? IM_COL32(240, 246, 255, 255) : IM_COL32(160, 170, 188, 255));
    dl->AddText(ImVec2(p.x, p.y + 3.0f), text_col, label);

    const float sx = p.x + btn_w - w;
    const float sy = p.y + 3.0f;
    const int tr = static_cast<int>(std::lerp(30.0f, hovered ? 56.0f : 42.0f, anim));
    const int tg = static_cast<int>(std::lerp(35.0f, hovered ? 196.0f : 178.0f, anim));
    const int tb = static_cast<int>(std::lerp(48.0f, 248.0f, anim));
    const ImU32 track = IM_COL32(tr, tg, tb, 255);
    const ImU32 border = IM_COL32(
        static_cast<int>(std::lerp(58.0f, 125.0f, anim)),
        static_cast<int>(std::lerp(68.0f, 220.0f, anim)),
        static_cast<int>(std::lerp(88.0f, 255.0f, anim)),
        static_cast<int>(std::lerp(140.0f, 220.0f, anim)));
    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + w, sy + h), track, h * 0.5f);
    dl->AddRect(ImVec2(sx, sy), ImVec2(sx + w, sy + h), border, h * 0.5f, 0, 1.1f);

    const float knob_r = (h - 6.0f) * 0.5f + (hovered ? 0.6f : 0.0f);
    const float kx = std::lerp(sx + knob_r + 3.0f, sx + w - knob_r - 3.0f, anim);
    if (anim > 0.05f) {
        dl->AddCircleFilled(ImVec2(kx, sy + h * 0.5f), knob_r + 3.0f,
                            IM_COL32(56, 189, 248, static_cast<int>(anim * 58.0f)), 16);
    }
    dl->AddCircleFilled(ImVec2(kx, sy + h * 0.5f), knob_r, IM_COL32(248, 250, 255, 255), 16);
    if (color) {
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::ColorEdit4("##col", color->data(),
            ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaBar);
    }
    ImGui::PopID();
    return clicked;
}

void keybind_row(const char* label, Keybind& kb, bool allow_mode = true,
                 int default_capture_mode = 2, bool* auto_enable = nullptr)
{
    static const void* capturing_ptr = nullptr;
    static bool wait_lmb_release = false;

    ImGui::PushID(&kb);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImVec4(0.84f, 0.87f, 0.94f, 1.0f), "%s", label);

    const float avail = ImGui::GetContentRegionAvail().x;
    const float mode_w = allow_mode ? 54.0f : 0.0f;
    const float key_w = std::max(72.0f, avail * 0.48f - mode_w - (allow_mode ? 4.0f : 0.0f));
    ImGui::SameLine(std::max(118.0f, avail - key_w - mode_w - (allow_mode ? 4.0f : 0.0f)));

    const bool is_capturing = (capturing_ptr == &kb);
    const std::string btn_label = is_capturing
        ? std::string("[PRESS]")
        : std::format("[{}]", vk_name(kb.vk));

    if (is_capturing) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.96f, 0.24f, 0.38f, 0.85f));
    }
    if (ImGui::Button(btn_label.c_str(), ImVec2(key_w, 22.0f))) {
        capturing_ptr = is_capturing ? nullptr : &kb;
        wait_lmb_release = true;
    }
    if (is_capturing) {
        ImGui::PopStyleColor();
    }

    if (allow_mode) {
        ImGui::SameLine(0.0f, 4.0f);
        const char* mode_tag = kb.mode == 1 ? "HOLD" : kb.mode == 2 ? "TOG" : "ALL";
        const ImVec4 mode_bg = kb.mode == 1
            ? ImVec4(0.18f, 0.56f, 0.85f, 0.55f)
            : kb.mode == 2 ? ImVec4(0.85f, 0.24f, 0.40f, 0.55f) : ImVec4(0.16f, 0.20f, 0.28f, 0.90f);
        ImGui::PushStyleColor(ImGuiCol_Button, mode_bg);
        if (ImGui::Button(mode_tag, ImVec2(mode_w, 22.0f))) {
            kb.mode = (kb.mode + 1) % 3;
            if (auto_enable && kb.vk != 0) *auto_enable = true;
        }
        ImGui::PopStyleColor();
    }

    if (allow_mode && ImGui::BeginPopupContextItem("##kb_ctx")) {
        if (ImGui::MenuItem("Always (Ignore Key)", nullptr, kb.mode == 0)) kb.mode = 0;
        if (ImGui::MenuItem("Hold Key (Basili Tut)", nullptr, kb.mode == 1)) kb.mode = 1;
        if (ImGui::MenuItem("Toggle On Press", nullptr, kb.mode == 2)) kb.mode = 2;
        ImGui::Separator();
        if (ImGui::MenuItem("Unbind Key")) {
            kb.vk = 0;
            if (capturing_ptr == &kb) capturing_ptr = nullptr;
        }
        ImGui::EndPopup();
    }

    if (is_capturing) {
        if (wait_lmb_release) {
            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0) {
                wait_lmb_release = false;
            }
        } else {
            if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
                kb.vk = 0;
                capturing_ptr = nullptr;
            } else {
                for (int vk = 1; vk < 255; ++vk) {
                    if (vk == VK_CANCEL || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) continue;
                    if ((GetAsyncKeyState(vk) & 0x8000) != 0) {
                        kb.vk = vk;
                        if (allow_mode && kb.mode == 0) kb.mode = default_capture_mode;
                        if (auto_enable) *auto_enable = true;
                        capturing_ptr = nullptr;
                        break;
                    }
                }
            }
        }
    }
    ImGui::PopID();
}

void draw_slider_skin(const ImVec2& rmin, const ImVec2& rmax, float t, bool active, bool hovered)
{
    auto* dl = ImGui::GetWindowDrawList();
    const float cy = 0.5f * (rmin.y + rmax.y);
    const float track_h = 5.0f;
    const float pad_x = 5.0f;
    const float x0 = rmin.x + pad_x;
    const float x1 = std::max(x0 + 8.0f, rmax.x - pad_x);
    const float kx = std::lerp(x0, x1, std::clamp(t, 0.0f, 1.0f));
    dl->AddRectFilled({x0, cy - track_h * 0.5f}, {x1, cy + track_h * 0.5f}, IM_COL32(24, 30, 44, 255), 3.0f);
    dl->AddRectFilled({x0, cy - track_h * 0.5f}, {kx, cy + track_h * 0.5f},
                      active ? IM_COL32(103, 218, 255, 255) : IM_COL32(56, 189, 248, 235), 3.0f);
    const float r = active ? 6.5f : (hovered ? 6.0f : 5.2f);
    if (active || hovered) {
        dl->AddCircleFilled({kx, cy}, r + 3.5f, IM_COL32(56, 189, 248, 65), 16);
    }
    dl->AddCircleFilled({kx, cy}, r, IM_COL32(245, 250, 255, 255), 16);
    dl->AddCircle({kx, cy}, r, IM_COL32(14, 116, 144, 200), 16, 1.2f);
}

void ui_slider_float(const char* label, float* v, float vmin, float vmax, const char* fmt)
{
    ImGui::PushID(label);
    ImGui::TextColored(ImVec4(0.86f, 0.90f, 0.96f, 1.0f), "%s", label);
    char val_buf[48]{};
    std::snprintf(val_buf, sizeof(val_buf), fmt, *v);
    const float vw = ImGui::CalcTextSize(val_buf).x;
    ImGui::SameLine(std::max(120.0f, ImGui::GetContentRegionAvail().x - vw));
    ImGui::TextColored(ImVec4(0.38f, 0.84f, 1.0f, 1.0f), "%s", val_buf);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0, 0, 0, 0));
    ImGui::SliderFloat("##sl", v, vmin, vmax, "");
    ImGui::PopStyleColor(5);
    const float span = std::max(1e-6f, vmax - vmin);
    draw_slider_skin(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                     (*v - vmin) / span, ImGui::IsItemActive(), ImGui::IsItemHovered());
    ImGui::PopID();
}

void ui_slider_int(const char* label, int* v, int vmin, int vmax, const char* fmt)
{
    ImGui::PushID(label);
    ImGui::TextColored(ImVec4(0.86f, 0.90f, 0.96f, 1.0f), "%s", label);
    char val_buf[48]{};
    std::snprintf(val_buf, sizeof(val_buf), fmt, *v);
    const float vw = ImGui::CalcTextSize(val_buf).x;
    ImGui::SameLine(std::max(120.0f, ImGui::GetContentRegionAvail().x - vw));
    ImGui::TextColored(ImVec4(0.38f, 0.84f, 1.0f, 1.0f), "%s", val_buf);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0, 0, 0, 0));
    ImGui::SliderInt("##sli", v, vmin, vmax, "");
    ImGui::PopStyleColor(5);
    const float span = std::max(1.0f, static_cast<float>(vmax - vmin));
    draw_slider_skin(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                     static_cast<float>(*v - vmin) / span, ImGui::IsItemActive(), ImGui::IsItemHovered());
    ImGui::PopID();
}

bool ui_combo(const char* label, int* v, const char* const items[], int count)
{
    ImGui::PushID(label);
    ImGui::TextColored(ImVec4(0.86f, 0.90f, 0.96f, 1.0f), "%s", label);
    ImGui::SetNextItemWidth(-1.0f);
    const bool changed = ImGui::Combo("##cmb", v, items, count);
    ImGui::PopID();
    return changed;
}

void begin_card(const char* title, float height = 0.0f)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.056f, 0.072f, 0.108f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.16f, 0.22f, 0.34f, 0.72f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
    ImGui::BeginChild(title, ImVec2(0.0f, height),
                      ImGuiChildFlags_Borders | (height <= 0.0f ? ImGuiChildFlags_AutoResizeY : 0));
    auto* cdl = ImGui::GetWindowDrawList();
    const ImVec2 cp = ImGui::GetCursorScreenPos();
    cdl->AddCircleFilled({cp.x + 4.0f, cp.y + 7.5f}, 3.2f, IM_COL32(56, 189, 248, 240), 12);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 14.0f);
    ImGui::TextColored(ImVec4(0.49f, 0.86f, 1.0f, 1.0f), "%s", title);
    ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.18f, 0.26f, 0.38f, 0.55f));
    ImGui::Separator();
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0.0f, 3.0f));
}

void end_card()
{
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

} // namespace

void draw_cheat_esp_and_hud(ImDrawList* draw, float width, float height,
                            const EspFrameData& data, const CheatSettings& cfg,
                            float fps, const CheatFonts& fonts)
{
    if (!draw || width <= 1.0f || height <= 1.0f) {
        return;
    }

    ImFont* font = fonts.value ? fonts.value : (fonts.label ? fonts.label : ImGui::GetFont());
    const float text_sz = 13.0f;
    const float small_sz = 11.0f;
    const auto accent_rgba = resolve_color({0.22f, 0.74f, 0.97f, 1.0f}, cfg, 0.0f);
    const ImU32 accent_col = col_u32(accent_rgba);

    // Kill Screen Pulse Vignette
    if (cfg.kill_effect_tint && data.kill_flash_age >= 0.0f && data.kill_flash_age < 0.45f) {
        const float a = std::clamp(1.0f - data.kill_flash_age / 0.45f, 0.0f, 1.0f);
        const ImU32 edge_col = IM_COL32(255, 55, 95, static_cast<int>(a * 72.0f));
        draw->AddRectFilledMultiColor({0, 0}, {width, 46.0f}, edge_col, edge_col, 0, 0);
        draw->AddRectFilledMultiColor({0, height - 46.0f}, {width, height}, 0, 0, edge_col, edge_col);
        draw->AddRectFilledMultiColor({0, 0}, {46.0f, height}, edge_col, 0, 0, edge_col);
        draw->AddRectFilledMultiColor({width - 46.0f, 0}, {width, height}, 0, edge_col, edge_col, 0);
    }

    draw_keybind_hud(draw, data, cfg, font, height);
    if (cfg.show_fps_graph) {
        draw_fps_graph_hud(draw, fps, cfg, font, width);
    }

    if (!data.active) {
        return;
    }

    const ScreenProj sp = make_proj(data.camera, width, height);
    const ImVec2 center{width * 0.5f, height * 0.5f};

    // Subtle 3D Bombsite Pins & Planted/Dropped Spike Badge (no obstructing giant ground rings)
    if (data.bot_match.active && data.show_site_markers) {
        const auto& bm = data.bot_match;
        const auto draw_site = [&](const av::sim::Vec3& p, const char* label, bool target) {
            ImVec2 s{};
            if (world_to_screen(sp, p + av::sim::Vec3{0.0, 2.25, 0.0}, s)) {
                draw->AddCircleFilled(s, 11.5f, target ? IM_COL32(34, 24, 8, 215) : IM_COL32(12, 18, 28, 195), 16);
                draw->AddCircle(s, 11.5f, target ? IM_COL32(255, 205, 72, 245) : IM_COL32(130, 190, 255, 210), 16, 1.5f);
                const ImVec2 tsz = font->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, label);
                draw_shadow_text(draw, font, 12.5f, {s.x - tsz.x * 0.5f, s.y - tsz.y * 0.5f},
                                 IM_COL32(255, 255, 255, 255), label);
            }
        };
        if (bm.mode == 0 || bm.mode == 3) {
            draw_site(bm.siteAPos, "A", bm.activeSite == 'A');
            draw_site(bm.siteBPos, "B", bm.activeSite == 'B');
            if (bm.hasSiteC) draw_site(bm.siteCPos, "C", bm.activeSite == 'C');
            if (bm.spikePlanted || bm.spikeDropped) {
                const ImU32 scol = bm.spikePlanted ? IM_COL32(255, 70, 82, 255) : IM_COL32(255, 215, 72, 245);
                ImVec2 s{};
                if (world_to_screen(sp, bm.spikePos + av::sim::Vec3{0.0, 0.95, 0.0}, s)) {
                    const std::string lbl = bm.spikePlanted
                        ? std::format("SPIKE {:.1f}s", std::max(0.0, bm.spikeTimerRemaining))
                        : std::string("DROPPED SPIKE");
                    const ImVec2 lsz = font->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, lbl.c_str());
                    draw->AddRectFilled({s.x - lsz.x * 0.5f - 7.0f, s.y - 10.0f},
                                        {s.x + lsz.x * 0.5f + 7.0f, s.y + 10.0f},
                                        IM_COL32(14, 10, 14, 225), 4.0f);
                    draw->AddRect({s.x - lsz.x * 0.5f - 7.0f, s.y - 10.0f},
                                  {s.x + lsz.x * 0.5f + 7.0f, s.y + 10.0f}, scol, 4.0f, 0, 1.1f);
                    draw_shadow_text(draw, font, 12.0f, {s.x - lsz.x * 0.5f, s.y - 6.0f}, scol, lbl.c_str());
                }
            }
        }
    }

    if (cfg.radar_enabled) {
        draw_radar_overlay(draw, data, cfg, font, width, height);
    }
    if (cfg.show_hit_logs) {
        draw_hit_logs_hud(draw, data, font);
    }
    if (cfg.show_velocity_hud) {
        draw_velocity_graph_hud(draw, data, cfg, font, width, height);
    }
    if (cfg.show_bot_roster) {
        draw_bot_roster_hud(draw, data, cfg, font, width);
    }

    // Backtrack Ghost Trails
    if (cfg.backtrack_enabled && cfg.esp_backtrack_trail && !data.backtrack_ghosts.empty()) {
        for (const auto& g : data.backtrack_ghosts) {
            ImVec2 gh{}, gf{};
            if (world_to_screen(sp, g.head, gh) && world_to_screen(sp, g.feet, gf)) {
                const float fade = std::clamp(1.0f - static_cast<float>(g.ageSeconds) / std::max(0.05f, cfg.backtrack_ms / 1000.0f), 0.15f, 1.0f);
                const ImU32 gcol = IM_COL32(120, 210, 255, static_cast<int>(fade * 175.0f));
                draw->AddCircle(gh, 4.0f, gcol, 12, 1.3f);
                draw->AddLine(gh, gf, IM_COL32(120, 210, 255, static_cast<int>(fade * 95.0f)), 1.0f);
            }
        }
    }

    // Third-Person Converged Crosshair Target Indicator
    if (data.third_person_active && cfg.tp_crosshair_fix && cfg.tp_show_converge_dot && data.tp_aim_point) {
        ImVec2 tp_scr{};
        if (world_to_screen(sp, *data.tp_aim_point, tp_scr)) {
            draw->AddCircle(tp_scr, 4.2f, IM_COL32(0, 0, 0, 210), 12, 2.2f);
            draw->AddCircle(tp_scr, 4.2f, IM_COL32(85, 255, 220, 240), 12, 1.3f);
        }
    }

    // Bullet Impact 3D Markers
    if (cfg.esp_bullet_impacts && !data.impacts.empty()) {
        for (const auto& imp : data.impacts) {
            const float fade = std::clamp(1.0f - imp.age_seconds / 2.0f, 0.0f, 1.0f);
            if (fade <= 0.01f) continue;
            const auto base = imp.hit_bot ? std::array<float, 4>{1.0f, 0.25f, 0.35f, 0.9f}
                                          : resolve_color(cfg.impact_color, cfg, 0.35f);
            const double half = imp.hit_bot ? 0.055 : 0.042;
            draw_world_box_3d(draw, sp,
                              {imp.point.x - half, imp.point.y - half, imp.point.z - half},
                              {imp.point.x + half, imp.point.y + half, imp.point.z + half},
                              col_u32(base, fade), 1.3f, false);
        }
    }

    // Spinning Tactical Crosshair
    if (cfg.spinning_crosshair) {
        const float base_ang = static_cast<float>(ImGui::GetTime()) * (cfg.spinning_crosshair_speed * std::numbers::pi_v<float> / 180.0f);
        for (int i = 0; i < 4; ++i) {
            const float a = base_ang + static_cast<float>(i) * (std::numbers::pi_v<float> * 0.5f);
            const ImVec2 p0{center.x + std::cos(a) * 5.0f, center.y + std::sin(a) * 5.0f};
            const ImVec2 p1{center.x + std::cos(a) * 14.0f, center.y + std::sin(a) * 14.0f};
            const float perp = a + std::numbers::pi_v<float> * 0.5f;
            const ImVec2 p2{p1.x + std::cos(perp) * 6.0f, p1.y + std::sin(perp) * 6.0f};
            draw->AddLine(p0, p1, IM_COL32(0, 0, 0, 210), 2.8f);
            draw->AddLine(p1, p2, IM_COL32(0, 0, 0, 210), 2.8f);
            draw->AddLine(p0, p1, accent_col, 1.5f);
            draw->AddLine(p1, p2, accent_col, 1.5f);
        }
    }

    // Sniper & Recoil Crosshairs
    if (cfg.sniper_crosshair && data.is_sniper_unscoped && !data.third_person_active) {
        draw->AddLine({center.x - 9.0f, center.y}, {center.x - 3.0f, center.y}, IM_COL32(255, 255, 255, 230), 1.6f);
        draw->AddLine({center.x + 3.0f, center.y}, {center.x + 9.0f, center.y}, IM_COL32(255, 255, 255, 230), 1.6f);
        draw->AddLine({center.x, center.y - 9.0f}, {center.x, center.y - 3.0f}, IM_COL32(255, 255, 255, 230), 1.6f);
        draw->AddLine({center.x, center.y + 3.0f}, {center.x, center.y + 9.0f}, IM_COL32(255, 255, 255, 230), 1.6f);
        draw->AddCircleFilled(center, 2.0f, accent_col, 12);
    }
    if (cfg.recoil_crosshair && (std::abs(data.recoil_yaw_rad) > 1e-4f || std::abs(data.recoil_pitch_rad) > 1e-4f)) {
        const float tan_y = std::tan(data.camera.fov_16_9 * (std::numbers::pi_v<float> / 360.0f)) * 9.0f / 16.0f;
        const float ox = -(std::tan(data.recoil_yaw_rad) / std::max(0.001f, tan_y)) * (height * 0.5f);
        const float oy = -(std::tan(data.recoil_pitch_rad) / std::max(0.001f, tan_y)) * (height * 0.5f);
        const ImVec2 rc_pos{center.x + ox, center.y + oy};
        draw->AddCircleFilled(rc_pos, 3.5f, IM_COL32(0, 0, 0, 210), 12);
        draw->AddCircleFilled(rc_pos, 2.3f, IM_COL32(255, 215, 65, 255), 12);
    }

    if (cfg.xhair_override && cfg.xhair_ring) {
        const ImU32 rcol = col_u32(cfg.xhair_color);
        if (cfg.xhair_outlines) {
            draw->AddCircle(center, cfg.xhair_ring_radius, IM_COL32(0, 0, 0, 190), 32, 2.5f);
        }
        draw->AddCircle(center, cfg.xhair_ring_radius, rcol, 32, 1.3f);
    }

    // Hitmarker
    if (cfg.esp_hitmarker && data.hitmarker_age >= 0.0f && data.hitmarker_age < 0.35f) {
        const float alpha = std::clamp(1.0f - data.hitmarker_age / 0.35f, 0.0f, 1.0f);
        const float d0 = 4.5f + data.hitmarker_age * 16.0f;
        const float d1 = 11.5f + data.hitmarker_age * 22.0f;
        const ImU32 hm_col = data.hitmarker_kill ? IM_COL32(255, 65, 85, static_cast<int>(alpha * 255))
            : data.hitmarker_headshot ? IM_COL32(255, 215, 60, static_cast<int>(alpha * 255))
                                      : IM_COL32(255, 255, 255, static_cast<int>(alpha * 255));
        for (const auto& [sx, sy] : std::array<std::pair<float, float>, 4>{{{1.0f, 1.0f}, {-1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}}}) {
            draw->AddLine({center.x + sx * d0, center.y + sy * d0},
                          {center.x + sx * d1, center.y + sy * d1},
                          IM_COL32(0, 0, 0, static_cast<int>(alpha * 190)), 3.0f);
            draw->AddLine({center.x + sx * d0, center.y + sy * d0},
                          {center.x + sx * d1, center.y + sy * d1}, hm_col, 1.6f);
        }
    }

    // Anti-Aim Yaw Indicator Arrow
    if (data.aa_active_now && cfg.aa_arrows) {
        const float scr_ang = -data.aa_rel_yaw_rad - std::numbers::pi_v<float> * 0.5f;
        const float dist = 54.0f;
        const ImVec2 tip{center.x + std::cos(scr_ang) * (dist + 11.0f),
                         center.y + std::sin(scr_ang) * (dist + 11.0f)};
        const ImVec2 b1{center.x + std::cos(scr_ang - 0.16f) * dist,
                        center.y + std::sin(scr_ang - 0.16f) * dist};
        const ImVec2 b2{center.x + std::cos(scr_ang + 0.16f) * dist,
                        center.y + std::sin(scr_ang + 0.16f) * dist};
        draw->AddTriangleFilled(tip, b1, b2, accent_col);
        draw->AddTriangle(tip, b1, b2, IM_COL32(0, 0, 0, 220), 1.4f);
    }

    if (cfg.aim_enabled && cfg.draw_fov && cfg.aim_fov < 179.0f) {
        const float tan_y = std::tan(data.camera.fov_16_9 * (std::numbers::pi_v<float> / 360.0f)) * 9.0f / 16.0f;
        const float half_rad = (cfg.aim_fov * 0.5f) * (std::numbers::pi_v<float> / 180.0f);
        const float radius_px = (std::tan(half_rad) / std::max(0.001f, tan_y)) * (height * 0.5f);
        if (radius_px > 2.0f && radius_px < width * 1.5f) {
            const auto fov_c = resolve_color(cfg.fov_color, cfg, 0.45f);
            draw->AddCircle(center, radius_px, IM_COL32(0, 0, 0, 140), 72, 2.5f);
            draw->AddCircle(center, radius_px, col_u32(fov_c), 72, 1.35f);
        }
    }

    if (cfg.aim_enabled && data.locked_point) {
        ImVec2 lp{};
        if (world_to_screen(sp, *data.locked_point, lp)) {
            draw->AddCircle(lp, 6.0f, IM_COL32(0, 0, 0, 200), 16, 2.5f);
            draw->AddCircle(lp, 6.0f, accent_col, 16, 1.5f);
        }
    }

    if (!data.esp_active_now) {
        return;
    }

    static constexpr std::array<std::pair<std::size_t, std::size_t>, 18> kSkeletonBones{{
        {3, 4}, {4, 5}, {5, 6}, {6, 7}, {7, 21}, {21, 12},
        {7, 13}, {13, 14}, {14, 15},
        {7, 20}, {20, 19}, {19, 18},
        {3, 0}, {0, 1}, {1, 2},
        {3, 17}, {17, 9}, {9, 16},
    }};

    for (const auto& t : data.targets) {
        if (t.is_sphere && !cfg.esp_spheres) {
            continue;
        }
        const auto vis_c = t.is_ally
            ? std::array<float, 4>{0.20f, 0.85f, 1.0f, 1.0f}
            : resolve_color(cfg.esp_vis_color, cfg, 0.0f);
        const auto occ_c = t.is_ally
            ? std::array<float, 4>{0.14f, 0.56f, 0.78f, 0.85f}
            : (t.wallbangable && !t.visible
                ? std::array<float, 4>{1.0f, 0.68f, 0.22f, cfg.esp_occ_color[3]}
                : resolve_color(cfg.esp_occ_color, cfg, 0.5f));
        const ImU32 box_col = col_u32(t.visible ? vis_c : occ_c);
        const ImU32 fill_col = col_u32(t.visible ? vis_c : occ_c, 0.10f);

        // 3D Footstep Sound Rings for moving bots
        const double speed_3d = std::hypot(t.velocity.x, t.velocity.y, t.velocity.z);
        if (cfg.esp_footstep_rings && !t.is_sphere && speed_3d > 0.6) {
            const float pulse = std::fmod(static_cast<float>(ImGui::GetTime()) * 1.4f + t.id * 0.21f, 1.0f);
            draw_world_circle_3d(draw, sp, t.feet, 0.35 + pulse * 0.95,
                                 col_u32(vis_c, (1.0f - pulse) * 0.75f), 20, 1.5f);
        }

        // 3D Eye Laser
        if (cfg.esp_eye_lasers && !t.is_sphere) {
            const auto lf = av::map_forward(static_cast<float>(t.yaw_rad), static_cast<float>(t.pitch_rad));
            const av::sim::Vec3 end_pt{t.head.x + lf[0] * 3.0, t.head.y + lf[1] * 3.0, t.head.z + lf[2] * 3.0};
            ImVec2 p0{}, p1{};
            if (world_to_screen(sp, t.head, p0) && world_to_screen(sp, end_pt, p1)) {
                draw->AddLine(p0, p1, IM_COL32(255, 65, 95, 220), 1.6f);
            }
        }

        // 3D Velocity Vector
        if (cfg.esp_velocity_vector && speed_3d > 0.25) {
            const av::sim::Vec3 end_v{t.feet.x + t.velocity.x * 0.45,
                                      t.feet.y + 0.05 + t.velocity.y * 0.25,
                                      t.feet.z + t.velocity.z * 0.45};
            ImVec2 p0{}, p1{};
            if (world_to_screen(sp, {t.feet.x, t.feet.y + 0.05, t.feet.z}, p0) && world_to_screen(sp, end_v, p1)) {
                draw->AddLine(p0, p1, IM_COL32(85, 215, 255, 230), 2.0f);
                draw->AddCircleFilled(p1, 2.8f, IM_COL32(85, 215, 255, 255), 8);
            }
        }

        if (cfg.esp_3d_box) {
            const double half_w = t.is_sphere ? static_cast<double>(t.radius) : 0.34;
            const double min_y = t.is_sphere ? (t.head.y - t.radius) : t.feet.y;
            const double max_y = t.is_sphere ? (t.head.y + t.radius) : (t.head.y + 0.18);
            draw_world_box_3d(draw, sp,
                              {t.feet.x - half_w, min_y, t.feet.z - half_w},
                              {t.feet.x + half_w, max_y, t.feet.z + half_w}, box_col, 1.35f, true);
        }

        ImVec2 head_scr{}, feet_scr{};
        const bool head_ok = world_to_screen(sp, t.head, head_scr);
        (void)world_to_screen(sp, t.feet, feet_scr);

        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        bool any_visible_pt = false;
        if (t.is_sphere) {
            if (head_ok) {
                const av::sim::Vec3 right_pt{
                    t.head.x + sp.right.x * t.radius,
                    t.head.y + sp.right.y * t.radius,
                    t.head.z + sp.right.z * t.radius};
                const av::sim::Vec3 top_pt{
                    t.head.x + sp.up.x * t.radius,
                    t.head.y + sp.up.y * t.radius,
                    t.head.z + sp.up.z * t.radius};
                ImVec2 rs{}, ts{};
                float rad_px = 18.0f;
                if (world_to_screen(sp, right_pt, rs)) {
                    rad_px = std::max(6.0f, std::hypot(rs.x - head_scr.x, rs.y - head_scr.y));
                } else if (world_to_screen(sp, top_pt, ts)) {
                    rad_px = std::max(6.0f, std::hypot(ts.x - head_scr.x, ts.y - head_scr.y));
                }
                x0 = head_scr.x - rad_px;
                x1 = head_scr.x + rad_px;
                y0 = head_scr.y - rad_px;
                y1 = head_scr.y + rad_px;
                any_visible_pt = true;
            }
        } else {
            const auto expand = [&](const av::sim::Vec3& p) {
                ImVec2 s{};
                if (world_to_screen(sp, p, s)) {
                    x0 = std::min(x0, s.x);
                    y0 = std::min(y0, s.y);
                    x1 = std::max(x1, s.x);
                    y1 = std::max(y1, s.y);
                    any_visible_pt = true;
                }
            };
            expand(t.feet);
            expand({t.head.x, t.head.y + 0.16, t.head.z});
            for (std::size_t i = 0; i < t.joint_count; ++i) {
                expand(t.joints[i]);
            }
            if (any_visible_pt) {
                const float bh = std::max(14.0f, y1 - y0);
                const float pad_x = std::max(6.0f, bh * 0.14f);
                const float pad_y = std::max(3.0f, bh * 0.04f);
                x0 -= pad_x;
                x1 += pad_x;
                y0 -= pad_y;
                y1 += pad_y;
                if (x1 - x0 < bh * 0.42f) {
                    const float cx = (x0 + x1) * 0.5f;
                    x0 = cx - bh * 0.21f;
                    x1 = cx + bh * 0.21f;
                }
            }
        }

        const bool on_screen = any_visible_pt && x1 >= -20.0f && x0 <= width + 20.0f &&
                               y1 >= -20.0f && y0 <= height + 20.0f;

        if (!on_screen) {
            if (cfg.esp_oof_arrows) {
                const float dx = static_cast<float>(t.head.x) - sp.eye.x;
                const float dy = static_cast<float>(t.head.y) - sp.eye.y;
                const float dz = static_cast<float>(t.head.z) - sp.eye.z;
                const float rx = dx * sp.right.x + dy * sp.right.y + dz * sp.right.z;
                const float ry = dx * sp.up.x + dy * sp.up.y + dz * sp.up.z;
                const float ang = std::atan2(-ry, rx);
                const float rad = std::min(width, height) * 0.36f;
                const ImVec2 tip{center.x + std::cos(ang) * rad, center.y + std::sin(ang) * rad};
                const ImVec2 base1{tip.x - std::cos(ang - 0.45f) * 14.0f, tip.y - std::sin(ang - 0.45f) * 14.0f};
                const ImVec2 base2{tip.x - std::cos(ang + 0.45f) * 14.0f, tip.y - std::sin(ang + 0.45f) * 14.0f};
                draw->AddTriangleFilled(tip, base1, base2, box_col);
                draw->AddTriangle(tip, base1, base2, IM_COL32(0, 0, 0, 220), 1.5f);
            }
            continue;
        }

        if (cfg.esp_snaplines) {
            const ImVec2 from{
                width * 0.5f,
                cfg.esp_snapline_origin == 0 ? height : cfg.esp_snapline_origin == 1 ? height * 0.5f : 0.0f};
            const ImVec2 to{(x0 + x1) * 0.5f, y1};
            draw->AddLine(from, to, col_u32(resolve_color(cfg.esp_snap_color, cfg, 0.25f)), 1.25f);
        }

        if (cfg.esp_box_mode != 0) {
            if (cfg.esp_fill_box) {
                draw->AddRectFilled({x0, y0}, {x1, y1}, fill_col);
            }
            if (cfg.esp_box_mode == 1) {
                draw->AddRect({x0 - 1.0f, y0 - 1.0f}, {x1 + 1.0f, y1 + 1.0f}, IM_COL32(0, 0, 0, 200), 0.0f, 0, 1.0f);
                draw->AddRect({x0, y0}, {x1, y1}, box_col, 0.0f, 0, 1.4f);
            } else {
                draw_corner_box(draw, x0, y0, x1, y1, box_col, 1.5f);
            }
        }

        if (cfg.esp_skeleton && !t.is_sphere && t.joint_count >= 22) {
            const ImU32 skel_col = col_u32(resolve_color(cfg.esp_skel_color, cfg, 0.7f));
            for (const auto& [a, b] : kSkeletonBones) {
                ImVec2 pa{}, pb{};
                if (world_to_screen(sp, t.joints[a], pa) && world_to_screen(sp, t.joints[b], pb)) {
                    draw->AddLine(pa, pb, IM_COL32(0, 0, 0, 160), 2.5f);
                    draw->AddLine(pa, pb, skel_col, 1.25f);
                }
            }
        }

        if (cfg.esp_head_dot && head_ok) {
            const float r = t.is_sphere ? 4.0f : std::clamp((y1 - y0) * 0.045f, 3.0f, 9.0f);
            draw->AddCircle(head_scr, r, IM_COL32(0, 0, 0, 210), 16, 2.2f);
            draw->AddCircle(head_scr, r, IM_COL32(255, 225, 80, 255), 16, 1.2f);
        }

        if (cfg.esp_health_bar && !t.is_sphere && t.max_health > 0.0) {
            const float frac = static_cast<float>(std::clamp(t.health / t.max_health, 0.0, 1.0));
            const float bx = x0 - 6.0f;
            const float bh = y1 - y0;
            const float filled = bh * frac;
            draw->AddRectFilled({bx - 1.0f, y0 - 1.0f}, {bx + 3.0f, y1 + 1.0f}, IM_COL32(0, 0, 0, 210));
            const int r = static_cast<int>(std::clamp((1.0f - frac) * 2.0f, 0.0f, 1.0f) * 255.0f);
            const int g = static_cast<int>(std::clamp(frac * 2.0f, 0.0f, 1.0f) * 255.0f);
            draw->AddRectFilled({bx, y1 - filled}, {bx + 2.0f, y1}, IM_COL32(r, g, 65, 255));
            if (t.armor > 0.0) {
                const float af = static_cast<float>(std::clamp(t.armor / 50.0, 0.0, 1.0));
                draw->AddRectFilled({bx - 4.0f, y0 - 1.0f}, {bx - 2.0f, y1 + 1.0f}, IM_COL32(0, 0, 0, 210));
                draw->AddRectFilled({bx - 3.5f, y1 - bh * af}, {bx - 2.5f, y1}, IM_COL32(80, 185, 255, 255));
            }
            if (t.health < t.max_health) {
                const std::string hp_txt = std::format("{:.0f}", std::max(0.0, t.health));
                draw_shadow_text(draw, font, small_sz, {bx - 16.0f, y1 - filled - 5.0f},
                                 IM_COL32(255, 255, 255, 255), hp_txt.c_str());
            }
        }

        if (cfg.esp_name && !t.name.empty()) {
            const ImVec2 nsz = font->CalcTextSizeA(text_sz, FLT_MAX, 0.0f, t.name.c_str());
            draw_shadow_text(draw, font, text_sz, {(x0 + x1 - nsz.x) * 0.5f, y0 - nsz.y - 3.0f},
                             IM_COL32(242, 244, 250, 255), t.name.c_str());
        }

        if (cfg.esp_distance) {
            const std::string dist_txt = std::format("{:.1f}m", t.distance);
            const ImVec2 dsz = font->CalcTextSizeA(small_sz, FLT_MAX, 0.0f, dist_txt.c_str());
            draw_shadow_text(draw, font, small_sz, {(x0 + x1 - dsz.x) * 0.5f, y1 + 2.0f},
                             IM_COL32(205, 212, 226, 255), dist_txt.c_str());
        }

        if (cfg.esp_flags && !t.is_sphere) {
            float fy = y0;
            const auto push_flag = [&](const char* label, ImU32 color) {
                draw_shadow_text(draw, font, small_sz, {x1 + 4.0f, fy}, color, label);
                fy += small_sz + 1.0f;
            };
            if (t.is_locked) {
                push_flag("TARGET", IM_COL32(255, 225, 65, 255));
            }
            if (t.spawn_protected) {
                push_flag("SHIELD", IM_COL32(80, 235, 255, 255));
            }
            if (cfg.resolver_enabled) {
                push_flag("RESOLVED", IM_COL32(130, 210, 255, 255));
            }
            if (t.visible) {
                push_flag("VIS", IM_COL32(80, 255, 160, 255));
            } else if (cfg.esp_wallbang_flag && t.wallbangable) {
                push_flag("BANG", IM_COL32(255, 178, 55, 255));
            } else {
                push_flag("WALL", IM_COL32(255, 95, 115, 255));
            }
            if (t.is_ally) push_flag("ALLY", IM_COL32(75, 205, 255, 255));
            if (t.reloading) push_flag("RELOAD", IM_COL32(255, 200, 70, 255));
            if (t.airborne) push_flag("AIR", IM_COL32(105, 210, 255, 255));
            if (t.scoped) push_flag("ADS", IM_COL32(210, 150, 255, 255));
            if (t.planting_spike) push_flag("PLANT!", IM_COL32(255, 65, 75, 255));
            else if (t.carrying_spike) push_flag("SPIKE", IM_COL32(255, 200, 65, 255));
        }
    }
}

void draw_cheat_menu(CheatSettings& cfg, const CheatFonts& fonts, float screen_w, float screen_h,
                     CheatStore::ConfigAction* out_config_action, const std::string& config_status,
                     MpBridge* mp_bridge)
{
    (void)mp_bridge;
    static int active_tab = 0;
    static float open_anim = 0.0f;
    static float indicator_y = 0.0f;
    if (!cfg.menu_open) {
        open_anim = 0.0f;
        return;
    }
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    open_anim = std::min(1.0f, open_anim + dt * 9.5f);

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, open_anim);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 7.0f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.036f, 0.046f, 0.072f, 0.96f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.74f, 0.97f, 0.34f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.088f, 0.114f, 0.168f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.125f, 0.162f, 0.235f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.16f, 0.21f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.22f, 0.74f, 0.97f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.45f, 0.85f, 1.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.098f, 0.132f, 0.20f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.52f, 0.76f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.22f, 0.74f, 0.97f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.18f, 0.62f, 0.86f, 0.65f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.22f, 0.74f, 0.97f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.35f, 0.84f, 1.0f, 1.0f));

    if (fonts.value) {
        ImGui::PushFont(fonts.value);
    } else if (fonts.label) {
        ImGui::PushFont(fonts.label);
    }

    const float win_w = std::min(1040.0f, screen_w * 0.92f);
    const float win_h = std::min(680.0f, screen_h * 0.90f);
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2((screen_w - win_w) * 0.5f, (screen_h - win_h) * 0.5f + (1.0f - open_anim) * 14.0f), ImGuiCond_FirstUseEver);

    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("BlupBlup Overlay", nullptr, flags)) {
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();
        auto* wdl = ImGui::GetWindowDrawList();
        const ImU32 accent = IM_COL32(56, 189, 248, 255);

        wdl->AddRectFilled(win_pos, ImVec2(win_pos.x + win_sz.x, win_pos.y + 2.5f), accent);

        // Modern left sidebar with BlupBlup double-bubble vector emblem and sliding tab bar
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.028f, 0.036f, 0.058f, 1.0f));
        ImGui::BeginChild("##sidebar", ImVec2(216.0f, 0.0f), ImGuiChildFlags_None);
        const ImVec2 sb_pos = ImGui::GetWindowPos();
        const float ix = sb_pos.x + 16.0f, iy = sb_pos.y + 16.0f, isz = 32.0f;
        wdl->AddRectFilled({ix, iy}, {ix + isz, iy + isz}, IM_COL32(10, 26, 44, 255), 8.0f);
        wdl->AddRect({ix, iy}, {ix + isz, iy + isz}, IM_COL32(56, 189, 248, 175), 8.0f, 0, 1.2f);
        wdl->AddCircleFilled({ix + 12.5f, iy + 18.5f}, 6.2f, IM_COL32(56, 189, 248, 235), 24);
        wdl->AddCircleFilled({ix + 10.6f, iy + 16.5f}, 1.8f, IM_COL32(224, 246, 255, 220), 12);
        wdl->AddCircleFilled({ix + 22.0f, iy + 11.5f}, 4.3f, IM_COL32(125, 211, 252, 240), 20);
        wdl->AddCircleFilled({ix + 20.6f, iy + 10.1f}, 1.2f, IM_COL32(240, 252, 255, 225), 10);

        ImGui::SetCursorPos(ImVec2(58.0f, 15.0f));
        if (fonts.heading) ImGui::PushFont(fonts.heading);
        ImGui::TextColored(ImVec4(0.95f, 0.98f, 1.0f, 1.0f), "BLUPBLUP");
        if (fonts.heading) ImGui::PopFont();
        ImGui::SetCursorPos(ImVec2(58.0f, 35.0f));
        ImGui::TextColored(ImVec4(0.49f, 0.76f, 0.92f, 0.88f), "openVaim fork");
        ImGui::Dummy(ImVec2(0.0f, 18.0f));

        static constexpr std::array<const char*, 6> kTabs{
            "AIMBOT & HVH", "VISUALS & ESP", "CHAMS & WORLD", "MOVEMENT", "CROSSHAIR & CFG", "BOT MATCH & MODES"
        };
        active_tab = std::clamp(active_tab, 0, static_cast<int>(kTabs.size()) - 1);
        float first_tab_y = sb_pos.y + 68.0f;
        float target_ind_y = first_tab_y;
        for (int i = 0; i < static_cast<int>(kTabs.size()); ++i) {
            const bool selected = active_tab == i;
            ImGui::SetCursorPosX(12.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, selected
                ? ImVec4(0.22f, 0.74f, 0.97f, 0.16f)
                : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, selected
                ? ImVec4(0.98f, 0.99f, 1.0f, 1.0f)
                : ImVec4(0.60f, 0.68f, 0.78f, 1.0f));
            if (ImGui::Button(kTabs[i], ImVec2(192.0f, 38.0f))) {
                active_tab = i;
            }
            const ImVec2 bmin = ImGui::GetItemRectMin();
            if (i == 0) first_tab_y = bmin.y;
            if (selected) target_ind_y = bmin.y;
            ImGui::PopStyleColor(2);
        }
        if (indicator_y <= 1.0f) indicator_y = target_ind_y;
        else indicator_y += (target_ind_y - indicator_y) * std::min(1.0f, dt * 18.0f);
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(sb_pos.x + 12.0f, indicator_y + 7.0f),
            ImVec2(sb_pos.x + 15.5f, indicator_y + 31.0f), accent, 2.0f);

        ImGui::SetCursorPos(ImVec2(14.0f, win_sz.y - 82.0f));
        ImGui::BeginGroup();
        if (ImGui::Button("Legit Preset", ImVec2(184.0f, 28.0f))) cfg.apply_legit_preset();
        if (ImGui::Button("Reset All Settings", ImVec2(184.0f, 28.0f))) cfg.reset_all();
        ImGui::EndGroup();
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::SameLine(0.0f, 0.0f);

        // Spacious header + 2-column content pane
        ImGui::BeginChild("##content", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        ImGui::SetCursorPos(ImVec2(18.0f, 14.0f));
        ImGui::TextColored(ImVec4(0.94f, 0.97f, 1.0f, 1.0f), "%s", kTabs[active_tab]);
        const std::string close_hint = std::format("Press [{}] to close", vk_name(cfg.kb_menu.vk));
        const float ch_w = ImGui::CalcTextSize(close_hint.c_str()).x;
        ImGui::SameLine(std::max(260.0f, win_sz.x - 236.0f - ch_w));
        ImGui::TextColored(ImVec4(0.54f, 0.62f, 0.74f, 1.0f), "%s", close_hint.c_str());
        ImGui::SetCursorPos(ImVec2(18.0f, 40.0f));
        ImGui::BeginChild("##inner", ImVec2(win_sz.x - 248.0f, win_sz.y - 54.0f), ImGuiChildFlags_None);

        if (active_tab == 0) {
            ImGui::Columns(2, nullptr, false);
            begin_card("AIMBOT & HOLD CONFIG");
            custom_toggle("Enable Aimbot", &cfg.aim_enabled);
            static constexpr const char* kActModes[] = {"Always On", "Hold Key", "Toggle On Key"};
            ui_combo("Activation Mode", &cfg.kb_aim.mode, kActModes, IM_ARRAYSIZE(kActModes));
            keybind_row("Aimbot Key", cfg.kb_aim, true, 1, &cfg.aim_enabled);
            static constexpr const char* kAimModes[] = {"Aim Lock (Camera)", "Silent Aim (pSilent)", "Hybrid (Lock + Silent)"};
            ui_combo("Aim Mode", &cfg.aim_mode, kAimModes, IM_ARRAYSIZE(kAimModes));
            static constexpr const char* kTargetModes[] = {"Crosshair FOV", "Closest Distance", "Lowest Health"};
            ui_combo("Target Priority", &cfg.aim_target_mode, kTargetModes, IM_ARRAYSIZE(kTargetModes));
            static constexpr const char* kHitboxes[] = {"Head", "Body / Chest", "Multipoint (Head > Body)"};
            ui_combo("Hitbox Selection", &cfg.aim_hitbox, kHitboxes, IM_ARRAYSIZE(kHitboxes));
            custom_toggle("Head Edge Multipoint", &cfg.aim_multipoint_head);
            custom_toggle("Force Baim Low HP", &cfg.aim_baim_low_hp);
            if (cfg.aim_baim_low_hp) {
                ui_slider_float("Baim Threshold", &cfg.aim_baim_hp, 5.0f, 100.0f, "%.0f HP");
            }
            ui_slider_float("Aimbot FOV", &cfg.aim_fov, 1.0f, 360.0f, "%.0f deg");
            ui_slider_float("Lock Smoothing", &cfg.aim_smooth, 1.0f, 25.0f, "%.1f");
            custom_toggle("Wallcheck (Visibility)", &cfg.aim_vis_check);
            custom_toggle("Auto-Wall (Wallbang)", &cfg.aim_autowall);
            if (cfg.aim_autowall) {
                ui_slider_float("Min Wallbang Damage", &cfg.aim_min_damage, 1.0f, 150.0f, "%.0f DMG");
            }
            custom_toggle("Draw FOV Circle", &cfg.draw_fov, &cfg.fov_color);
            end_card();

            ImGui::Spacing();
            begin_card("HVH & COMBAT EXPLOITS");
            custom_toggle("Double Tap (2x Burst)", &cfg.double_tap);
            custom_toggle("Backtrack Lag-Comp", &cfg.backtrack_enabled);
            if (cfg.backtrack_enabled) {
                ui_slider_float("Backtrack Window", &cfg.backtrack_ms, 40.0f, 400.0f, "%.0f ms");
            }
            custom_toggle("Hitbox Expander", &cfg.hitbox_scale_enabled);
            if (cfg.hitbox_scale_enabled) {
                ui_slider_float("Hitbox Scale", &cfg.hitbox_scale, 1.0f, 2.5f, "%.2fx");
            }
            custom_toggle("HvH Resolver Flag", &cfg.resolver_enabled);
            custom_toggle("Knife Aura (Auto Melee)", &cfg.knife_aura);
            ui_slider_float("Damage Multiplier", &cfg.damage_multiplier, 1.0f, 10.0f, "%.1fx");
            custom_toggle("Pierce All Walls (Wall Eraser)", &cfg.pierce_all_walls);
            custom_toggle("Unlimited Abilities", &cfg.unlimited_abilities);
            custom_toggle("Freeze Bots In Place", &cfg.freeze_bots);
            custom_toggle("Pacifist Bots (No Enemy Fire)", &cfg.no_enemy_fire);
            end_card();

            ImGui::NextColumn();
            begin_card("RAGE WEAPON MODS");
            custom_toggle("Rage Auto-Fire", &cfg.aim_autofire);
            custom_toggle("Auto-Stop", &cfg.aim_autostop);
            custom_toggle("Auto-Scope (Snipers)", &cfg.aim_autoscope);
            custom_toggle("Rapid Fire", &cfg.aim_rapidfire);
            if (cfg.aim_rapidfire) {
                ui_slider_float("Fire Rate Scale", &cfg.aim_firerate_scale, 1.0f, 5.0f, "%.1fx");
            }
            custom_toggle("No Recoil (RCS)", &cfg.aim_no_recoil);
            custom_toggle("No Spread (0 Error)", &cfg.aim_no_spread);
            custom_toggle("Infinite Ammo", &cfg.aim_infinite_ammo);
            if (!cfg.aim_infinite_ammo) {
                custom_toggle("Realistic Magazine (Reload)", &cfg.limited_ammo_override);
            }
            custom_toggle("Instant Equip / Draw", &cfg.aim_instant_equip);
            ImGui::Spacing();
            custom_toggle("Triggerbot", &cfg.trigger_enabled);
            keybind_row("Trigger Key", cfg.kb_trigger, true, 1, &cfg.trigger_enabled);
            if (cfg.trigger_enabled) {
                custom_toggle("Trigger Head Only", &cfg.trigger_head_only);
            }
            end_card();

            ImGui::Spacing();
            begin_card("SPINBOT & ANTI-AIM");
            custom_toggle("Enable Spinbot / AA", &cfg.aa_enabled);
            keybind_row("AA Keybind", cfg.kb_aa);
            custom_toggle("Apply to Sim (Real AA)", &cfg.aa_apply_to_sim);
            custom_toggle("At-Targets Yaw Base", &cfg.aa_at_targets);
            custom_toggle("Yaw Indicator Arrows", &cfg.aa_arrows);
            static constexpr const char* kPitches[] = {"Off", "Down (89 deg)", "Up (-89 deg)", "Zero", "Jitter"};
            ui_combo("Pitch Mode", &cfg.aa_pitch, kPitches, IM_ARRAYSIZE(kPitches));
            static constexpr const char* kYaws[] = {
                "Off", "Backward (180)", "Spinbot", "Jitter", "Random",
                "Tank Sway", "Desync Flip (90/-90)", "Manual Left (-90)", "Manual Right (+90)"
            };
            ui_combo("Yaw Pattern", &cfg.aa_yaw, kYaws, IM_ARRAYSIZE(kYaws));
            ui_slider_float("Base Yaw Offset", &cfg.aa_yaw_offset, -180.0f, 180.0f, "%.0f deg");
            if (cfg.aa_yaw == 2 || cfg.aa_yaw == 5) {
                ui_slider_float("Spin / Sway Speed", &cfg.aa_spin_speed, 180.0f, 3600.0f, "%.0f deg/s");
            } else if (cfg.aa_yaw == 3 || cfg.aa_yaw == 6) {
                ui_slider_float("Jitter / Flip Range", &cfg.aa_jitter_range, 15.0f, 180.0f, "%.0f deg");
            }
            keybind_row("Manual Left Hold", cfg.kb_aa_left, true, 1);
            keybind_row("Manual Right Hold", cfg.kb_aa_right, true, 1);
            keybind_row("Manual Back Hold", cfg.kb_aa_back, true, 1);
            end_card();
            ImGui::Columns(1);
        } else if (active_tab == 1) {
            ImGui::Columns(2, nullptr, false);
            begin_card("ESP & 3D OVERLAYS");
            custom_toggle("Enable ESP", &cfg.esp_enabled);
            keybind_row("ESP Keybind", cfg.kb_esp);
            static constexpr const char* kBoxModes[] = {"Off", "Full 2D Box", "Corner Box"};
            ui_combo("2D Box Style", &cfg.esp_box_mode, kBoxModes, IM_ARRAYSIZE(kBoxModes));
            custom_toggle("3D Bounding Box", &cfg.esp_3d_box);
            custom_toggle("Box Fill", &cfg.esp_fill_box);
            custom_toggle("Anatomical Skeleton", &cfg.esp_skeleton, &cfg.esp_skel_color);
            custom_toggle("Head Circle", &cfg.esp_head_dot);
            custom_toggle("Health & Armor Bar", &cfg.esp_health_bar);
            custom_toggle("Name & Distance", &cfg.esp_name);
            custom_toggle("Distance Label", &cfg.esp_distance);
            custom_toggle("State & Wallbang Flags", &cfg.esp_flags);
            custom_toggle("Wallbangable Flag (BANG)", &cfg.esp_wallbang_flag);
            custom_toggle("Backtrack Ghost Trail", &cfg.esp_backtrack_trail);
            custom_toggle("3D Bot Eye Lasers", &cfg.esp_eye_lasers);
            custom_toggle("3D Velocity Vectors", &cfg.esp_velocity_vector);
            custom_toggle("3D Footstep Sound Rings", &cfg.esp_footstep_rings);
            custom_toggle("Sphere Target ESP", &cfg.esp_spheres);
            custom_toggle("Out-of-FOV Arrows", &cfg.esp_oof_arrows);
            custom_toggle("Snaplines", &cfg.esp_snaplines, &cfg.esp_snap_color);
            if (cfg.esp_snaplines) {
                static constexpr const char* kOrigins[] = {"Bottom", "Center", "Top"};
                ui_combo("Snapline Origin", &cfg.esp_snapline_origin, kOrigins, IM_ARRAYSIZE(kOrigins));
            }
            ImGui::ColorEdit4("Visible Color", cfg.esp_vis_color.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            ImGui::ColorEdit4("Occluded Color", cfg.esp_occ_color.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            end_card();

            ImGui::NextColumn();
            begin_card("2D MINIMAP RADAR");
            custom_toggle("Enable 2D Radar", &cfg.radar_enabled);
            custom_toggle("Rotate with View", &cfg.radar_rotate);
            custom_toggle("Show FOV Cone", &cfg.radar_show_fov);
            custom_toggle("Radar Target Names", &cfg.radar_show_names);
            ui_slider_float("Radar Range", &cfg.radar_range, 15.0f, 100.0f, "%.0f m");
            ui_slider_float("Radar Size", &cfg.radar_size, 120.0f, 320.0f, "%.0f px");
            ui_slider_float("Radar X Position", &cfg.radar_x, 8.0f, 1200.0f, "%.0f px");
            ui_slider_float("Radar Y Position", &cfg.radar_y, 8.0f, 700.0f, "%.0f px");
            ui_slider_float("Radar Opacity", &cfg.radar_alpha, 0.30f, 1.0f, "%.2f");
            end_card();

            ImGui::Spacing();
            begin_card("HUD TELEMETRY & CROSSHAIRS");
            custom_toggle("Live Hit/Kill Feed Logs", &cfg.show_hit_logs);
            custom_toggle("Velocity & Bhop Graph", &cfg.show_velocity_hud);
            custom_toggle("Bot Tactical Roster", &cfg.show_bot_roster);
            custom_toggle("FPS & Frametime Graph", &cfg.show_fps_graph);
            custom_toggle("Kill Screen Vignette Pulse", &cfg.kill_effect_tint);
            custom_toggle("Red Screen on Bullet Hit", &cfg.hurt_vignette_enabled);
            custom_toggle("3D Bullet Impacts", &cfg.esp_bullet_impacts, &cfg.impact_color);
            custom_toggle("Hitmarker Cross", &cfg.esp_hitmarker);
            custom_toggle("Sniper Unscoped Crosshair", &cfg.sniper_crosshair);
            custom_toggle("Dynamic Recoil Crosshair", &cfg.recoil_crosshair);
            custom_toggle("Spinning Tactical Crosshair", &cfg.spinning_crosshair);
            if (cfg.spinning_crosshair) {
                ui_slider_float("Crosshair Spin Speed", &cfg.spinning_crosshair_speed, 30.0f, 720.0f, "%.0f deg/s");
            }
            custom_toggle("Custom Bullet Tracers", &cfg.custom_tracers, &cfg.tracer_color);
            custom_toggle("No Flashbangs", &cfg.no_flash);
            custom_toggle("No Smokes / Cages", &cfg.no_smoke);
            custom_toggle("Rainbow RGB Mode", &cfg.rainbow_mode);
            if (cfg.rainbow_mode) {
                ui_slider_float("RGB Cycle Speed", &cfg.rainbow_speed, 0.1f, 3.0f, "%.2f");
            }
            end_card();
            ImGui::Columns(1);
        } else if (active_tab == 2) {
            ImGui::Columns(2, nullptr, false);
            begin_card("BOT & LOCAL CHAMS");
            custom_toggle("Enable Chams", &cfg.chams_enabled);
            keybind_row("Chams Keybind", cfg.kb_chams);
            static constexpr const char* kChamsStyles[] = {"Flat Solid", "Fresnel Glow", "Textured Tint", "Wireframe"};
            ui_combo("Material Style", &cfg.chams_style, kChamsStyles, IM_ARRAYSIZE(kChamsStyles));
            custom_toggle("Through Walls (XQZ)", &cfg.chams_xqz);
            custom_toggle("Target Sphere Chams", &cfg.chams_targets);
            ImGui::ColorEdit4("Visible Chams", cfg.chams_vis_color.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            ImGui::ColorEdit4("Occluded (XQZ) Chams", cfg.chams_occ_color.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            ImGui::Separator();
            custom_toggle("Local 3P Chams", &cfg.chams_local);
            ImGui::ColorEdit4("Local Color", cfg.chams_local_color.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar);
            end_card();

            ImGui::NextColumn();
            begin_card("WORLD ATMOSPHERE & LIGHTING");
            custom_toggle("Night Mode (Dark Map)", &cfg.night_mode);
            if (cfg.night_mode) {
                ui_slider_float("Night Brightness", &cfg.night_brightness, 0.05f, 1.0f, "%.2f");
            }
            custom_toggle("Remove Fog (No Fog)", &cfg.no_fog);
            custom_toggle("Custom Sky / Atmosphere Fog", &cfg.custom_fog, &cfg.world_sky_color);
            if (cfg.custom_fog && !cfg.no_fog) {
                ui_slider_float("Fog Near Distance", &cfg.fog_near, 1.0f, 50.0f, "%.1f m");
                ui_slider_float("Fog Far Distance", &cfg.fog_far, 8.0f, 120.0f, "%.1f m");
            }
            ImGui::Spacing();
            ImGui::TextWrapped("Night Mode dims static map lighting & skybox for maximum Chams and ESP clarity.");
            ImGui::Spacing();
            ImGui::TextDisabled("Sprays, custom 3D skins & custom agents live in Collection and the [N] Agent Picker.");
            keybind_row("Wall Spray Key", cfg.kb_spray, false);
            end_card();
            ImGui::Columns(1);
        } else if (active_tab == 3) {
            ImGui::Columns(2, nullptr, false);
            begin_card("MOVEMENT HACKS");
            custom_toggle("Bunny Hop (Hold Jump)", &cfg.bhop_enabled);
            static constexpr const char* kStrafe[] = {"Off", "Directional (WASD)", "Rage Auto-Strafe"};
            ui_combo("Auto Air-Strafe", &cfg.auto_strafe, kStrafe, IM_ARRAYSIZE(kStrafe));
            ui_slider_float("Speed Hack Multiplier", &cfg.speed_multiplier, 1.0f, 5.0f, "%.2fx");
            keybind_row("Speed Key", cfg.kb_speed);
            custom_toggle("Instant Fast-Stop", &cfg.fast_stop);
            custom_toggle("Omni-Sprint / Air Accel", &cfg.omni_sprint);
            custom_toggle("No Hit-Slow (Anti-Tag)", &cfg.no_hit_slow);
            custom_toggle("No Landing Slowdown", &cfg.no_land_slow);
            custom_toggle("Slow Walk (Accurate)", &cfg.slow_walk);
            keybind_row("Slow Walk Key", cfg.kb_slow_walk, true, 1, &cfg.slow_walk);
            if (cfg.slow_walk) {
                ui_slider_float("Slow Walk Factor", &cfg.slow_walk_speed, 0.20f, 0.75f, "%.2fx");
            }
            end_card();

            ImGui::NextColumn();
            begin_card("THIRD PERSON & CAMERA");
            custom_toggle("Third Person", &cfg.third_person);
            keybind_row("3rd Person Key", cfg.kb_third_person, true, 2, &cfg.third_person);
            if (cfg.third_person) {
                if (ImGui::Button("Center TP Camera (0m Offset)", ImVec2(-1.0f, 26.0f))) {
                    cfg.tp_right = 0.0f;
                    cfg.tp_up = 0.28f;
                    cfg.tp_distance = 2.75f;
                }
                custom_toggle("TP Crosshair Aim Fix", &cfg.tp_crosshair_fix);
                custom_toggle("Show Converged Hit Dot", &cfg.tp_show_converge_dot);
                ui_slider_float("Camera Distance", &cfg.tp_distance, 1.0f, 6.0f, "%.2f m");
                ui_slider_float("Horizontal Offset", &cfg.tp_right, -1.5f, 1.5f, "%.2f m");
                ui_slider_float("Height Offset", &cfg.tp_up, -0.5f, 1.5f, "%.2f m");
                custom_toggle("Keep 3P While Scoped", &cfg.tp_allow_ads);
            }
            ImGui::Separator();
            custom_toggle("Fake Duck (Oscillate)", &cfg.fake_duck);
            keybind_row("Fake Duck Key", cfg.kb_fake_duck, true, 1, &cfg.fake_duck);
            custom_toggle("God Mode (Invincible)", &cfg.god_mode);
            custom_toggle("Pause Round Timer", &cfg.pause_timer);
            ui_slider_float("Sim Time Scale", &cfg.time_scale, 0.25f, 3.0f, "%.2fx");
            custom_toggle("World FOV Override", &cfg.fov_override_enabled);
            if (cfg.fov_override_enabled) {
                ui_slider_float("World FOV", &cfg.fov_override, 60.0f, 145.0f, "%.0f deg");
            }
            custom_toggle("Viewmodel FOV Override", &cfg.vm_fov_override_enabled);
            if (cfg.vm_fov_override_enabled) {
                ui_slider_float("Viewmodel FOV", &cfg.vm_fov_override, 50.0f, 130.0f, "%.0f deg");
            }
            custom_toggle("Aspect Ratio Changer", &cfg.aspect_override_enabled);
            if (cfg.aspect_override_enabled) {
                ui_slider_float("Aspect Ratio", &cfg.aspect_ratio, 0.80f, 2.50f, "%.3f");
                if (ImGui::Button("4:3 Stretched", ImVec2(110.0f, 24.0f))) cfg.aspect_ratio = 4.0f / 3.0f;
                ImGui::SameLine();
                if (ImGui::Button("5:4", ImVec2(68.0f, 24.0f))) cfg.aspect_ratio = 1.25f;
                ImGui::SameLine();
                if (ImGui::Button("21:9", ImVec2(68.0f, 24.0f))) cfg.aspect_ratio = 21.0f / 9.0f;
            }
            end_card();
            ImGui::Columns(1);
        } else if (active_tab == 4) {
            ImGui::Columns(2, nullptr, false);
            begin_card("ALL KEYBINDS");
            ImGui::TextColored(ImVec4(0.66f, 0.72f, 0.84f, 1.0f), "[KEY] = Bind  |  [ALL/HOLD/TOG] = Mode");
            ImGui::Spacing();
            keybind_row("Menu Open Key", cfg.kb_menu, false);
            keybind_row("Aimbot", cfg.kb_aim, true, 1, &cfg.aim_enabled);
            keybind_row("Triggerbot", cfg.kb_trigger, true, 1, &cfg.trigger_enabled);
            keybind_row("Anti-Aim", cfg.kb_aa);
            keybind_row("AA Manual Left", cfg.kb_aa_left, true, 1);
            keybind_row("AA Manual Right", cfg.kb_aa_right, true, 1);
            keybind_row("AA Manual Back", cfg.kb_aa_back, true, 1);
            keybind_row("ESP", cfg.kb_esp);
            keybind_row("Chams", cfg.kb_chams);
            keybind_row("Third Person", cfg.kb_third_person);
            keybind_row("Speed Hack", cfg.kb_speed);
            keybind_row("Fake Duck", cfg.kb_fake_duck, true, 1, &cfg.fake_duck);
            keybind_row("Slow Walk", cfg.kb_slow_walk, true, 1, &cfg.slow_walk);
            keybind_row("Defuse Spike", cfg.kb_defuse);
            keybind_row("Wall Spray", cfg.kb_spray, false);
            keybind_row("Chat Key", cfg.kb_chat, false);
            end_card();

            ImGui::NextColumn();
            begin_card("PRO CROSSHAIR STUDIO");
            custom_toggle("Override Engine Crosshair", &cfg.xhair_override);
            {
                const ImVec2 pv0 = ImGui::GetCursorScreenPos();
                const float pvw = ImGui::GetContentRegionAvail().x;
                const float pvh = 68.0f;
                wdl->AddRectFilled(pv0, {pv0.x + pvw, pv0.y + pvh}, IM_COL32(16, 22, 34, 255), 6.0f);
                wdl->AddRect(pv0, {pv0.x + pvw, pv0.y + pvh}, IM_COL32(56, 189, 248, 80), 6.0f);
                const ImVec2 pc{pv0.x + pvw * 0.5f, pv0.y + pvh * 0.5f};
                const ImU32 xc = col_u32(cfg.xhair_color, cfg.xhair_opacity);
                const float gap = cfg.xhair_gap * 1.6f;
                const float len = cfg.xhair_length * 1.6f;
                const float th = std::max(1.0f, cfg.xhair_thickness);
                if (len > 0.1f) {
                    wdl->AddRectFilled({pc.x - gap - len, pc.y - th * 0.5f}, {pc.x - gap, pc.y + th * 0.5f}, xc);
                    wdl->AddRectFilled({pc.x + gap, pc.y - th * 0.5f}, {pc.x + gap + len, pc.y + th * 0.5f}, xc);
                    if (!cfg.xhair_t_style) {
                        wdl->AddRectFilled({pc.x - th * 0.5f, pc.y - gap - len}, {pc.x + th * 0.5f, pc.y - gap}, xc);
                    }
                    wdl->AddRectFilled({pc.x - th * 0.5f, pc.y + gap}, {pc.x + th * 0.5f, pc.y + gap + len}, xc);
                }
                if (cfg.xhair_dot) wdl->AddCircleFilled(pc, std::max(1.2f, cfg.xhair_dot_size), xc, 12);
                if (cfg.xhair_ring) wdl->AddCircle(pc, cfg.xhair_ring_radius * 1.3f, xc, 24, 1.3f);
                ImGui::Dummy({pvw, pvh + 4.0f});
            }
            static constexpr const char* kXPresets[] = {
                "Custom", "TenZ Cyan", "ScreaM Dot", "cNed Static", "s1mple Green", "BlupBlup Bubble", "T-Shape Pro"
            };
            int psel = cfg.xhair_preset;
            if (ui_combo("Crosshair Preset", &psel, kXPresets, IM_ARRAYSIZE(kXPresets))) {
                cfg.apply_crosshair_preset(psel);
            }
            ImGui::ColorEdit4("Crosshair Color", cfg.xhair_color.data(), ImGuiColorEditFlags_NoInputs);
            ui_slider_float("Line Length", &cfg.xhair_length, 0.0f, 18.0f, "%.1f px");
            ui_slider_float("Line Thickness", &cfg.xhair_thickness, 1.0f, 6.0f, "%.1f px");
            ui_slider_float("Center Gap", &cfg.xhair_gap, 0.0f, 16.0f, "%.1f px");
            custom_toggle("T-Style (No Top Line)", &cfg.xhair_t_style);
            custom_toggle("Center Dot", &cfg.xhair_dot);
            if (cfg.xhair_dot) ui_slider_float("Dot Size", &cfg.xhair_dot_size, 1.0f, 6.0f, "%.1f px");
            custom_toggle("Outlines", &cfg.xhair_outlines);
            custom_toggle("Dynamic Move / Fire", &cfg.xhair_dynamic_fire);
            cfg.xhair_dynamic_move = cfg.xhair_dynamic_fire;
            custom_toggle("Follow Recoil Spray", &cfg.xhair_follow_recoil);
            custom_toggle("Hit-Confirm Color Flash", &cfg.xhair_hit_flash);
            custom_toggle("Outer Ring Circle", &cfg.xhair_ring);
            if (cfg.xhair_ring) ui_slider_float("Ring Radius", &cfg.xhair_ring_radius, 5.0f, 26.0f, "%.1f px");
            end_card();

            ImGui::Spacing();
            begin_card("CONFIG & HUD");
            custom_toggle("Active Keybinds HUD", &cfg.show_keybind_list);
            if (ImGui::Button("Save Config", ImVec2(-1.0f, 28.0f)) && out_config_action) *out_config_action = CheatStore::ConfigAction::save;
            if (ImGui::Button("Load Config", ImVec2(-1.0f, 28.0f)) && out_config_action) *out_config_action = CheatStore::ConfigAction::load;
            if (!config_status.empty()) {
                ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.65f, 1.0f), "%s", config_status.c_str());
            }
            ImGui::TextDisabled("Multiplayer, 5v5, Servers & Friends live in the BlupBlup Client Hub.");
            end_card();
            ImGui::Columns(1);
        } else {
            ImGui::Columns(2, nullptr, false);
            begin_card("BOT MATCH & MODES");
            custom_toggle("Enable Bot Match", &cfg.bm_enabled);
            static constexpr const char* kBmModes[] = {
                "CS Spike Mode (1vN)", "Roaming DM", "Deathmatch (FFA - Free For All)", "5v5 Spike (4 Allies + You vs 5)"
            };
            ui_combo("Match Mode", &cfg.bm_mode, kBmModes, IM_ARRAYSIZE(kBmModes));
            if (cfg.bm_mode != 3) {
                ui_slider_int("Bot Count", &cfg.bm_bot_count, 1, 10, "%d Bots");
            }
            static constexpr const char* kBmRanks[] = {
                "Off (Passive Walk)", "Iron", "Bronze", "Silver", "Gold",
                "Platinum", "Diamond", "Ascendant", "Immortal", "Radiant"
            };
            ui_combo("Bot Rank", &cfg.bm_rank, kBmRanks, IM_ARRAYSIZE(kBmRanks));
            static constexpr const char* kBmSites[] = {
                "Auto (Alternate A / B / C)", "Force Site A", "Force Site B"
            };
            ui_combo("Target Bombsite", &cfg.bm_site, kBmSites, IM_ARRAYSIZE(kBmSites));
            static constexpr const char* kBmWeapons[] = {
                "Mixed Rifles & AWP", "Vandal Only", "Phantom Only", "Operator Only", "Sheriff Only"
            };
            ui_combo("Bot Loadout", &cfg.bm_weapon_mode, kBmWeapons, IM_ARRAYSIZE(kBmWeapons));
            ui_slider_float("Bot Move Speed", &cfg.bm_move_speed, 0.50f, 1.60f, "%.2fx");
            ui_slider_float("Spike Fuse Timer", &cfg.bm_spike_fuse, 20.0f, 60.0f, "%.0f s");
            custom_toggle("Bots Carry & Plant Spike", &cfg.bm_bots_plant);
            custom_toggle("Teleport Spawn on Round", &cfg.bm_teleport_spawn);
            custom_toggle("Spectator Mode on Death", &cfg.bm_spectate_on_death);
            custom_toggle("3D Site Pins & Spike Tags", &cfg.bm_show_site_markers);
            keybind_row("Defuse Spike Key", cfg.kb_defuse);
            end_card();

            ImGui::NextColumn();
            begin_card("QUICK MODES & CONTROL");
            if (ImGui::Button("RESTART MATCH / RESET SCORE", ImVec2(-1.0f, 32.0f))) {
                cfg.bm_enabled = true;
                cfg.bm_pending_restart = true;
            }
            ImGui::Spacing();
            if (ImGui::Button("5v5 SPIKE MATCH (PLATINUM)", ImVec2(-1.0f, 30.0f))) {
                cfg.bm_enabled = true; cfg.bm_mode = 3; cfg.bm_bot_count = 5; cfg.bm_rank = 5; cfg.bm_bots_plant = true; cfg.bm_pending_restart = true;
            }
            if (ImGui::Button("DEATHMATCH FFA (8 BOTS)", ImVec2(-1.0f, 30.0f))) {
                cfg.bm_enabled = true; cfg.bm_mode = 2; cfg.bm_bot_count = 8; cfg.bm_rank = 6; cfg.bm_pending_restart = true;
            }
            if (ImGui::Button("5v1 COMPETITIVE (PLATINUM)", ImVec2(-1.0f, 30.0f))) {
                cfg.bm_enabled = true; cfg.bm_mode = 0; cfg.bm_bot_count = 5; cfg.bm_rank = 5; cfg.bm_bots_plant = true; cfg.bm_pending_restart = true;
            }
            if (ImGui::Button("5v1 RADIANT NIGHTMARE", ImVec2(-1.0f, 30.0f))) {
                cfg.bm_enabled = true; cfg.bm_mode = 0; cfg.bm_bot_count = 5; cfg.bm_rank = 9; cfg.bm_bots_plant = true; cfg.bm_pending_restart = true;
            }
            if (ImGui::Button("5v1 PASSIVE (OFF RANK)", ImVec2(-1.0f, 30.0f))) {
                cfg.bm_enabled = true; cfg.bm_mode = 0; cfg.bm_bot_count = 5; cfg.bm_rank = 0; cfg.bm_bots_plant = true; cfg.bm_pending_restart = true;
            }
            end_card();
            ImGui::Columns(1);
        }

        ImGui::EndChild();
        ImGui::EndChild();
    }
    ImGui::End();

    if (fonts.value || fonts.label) {
        ImGui::PopFont();
    }
    ImGui::PopStyleColor(13);
    ImGui::PopStyleVar(7);
}

} // namespace aimval
