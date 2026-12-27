#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ingame_hud.hpp"
#include "font_sizes.hpp"
#include "../installer_common/theme.hpp"

#include "av/assets/image.hpp"
#include "av/assets/pack.hpp"
#include "av/core/json.hpp"

#include <d3dcompiler.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>

#include <algorithm>
#include <unordered_map>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <numbers>
#include <stdexcept>

namespace aimval {

// port: app/site/local/wave-hud.mjs:30-44 @91eb5be
WaveHudText wave_hud_text(const av::sim::DrillWaves& w)
{
    using Phase = av::sim::DrillWaves::Phase;
    if (w.phase == Phase::done) return {"All waves", "Cleared", {}};
    const auto wave = std::format("{}/{}", w.wave, w.waves);
    if (w.phase == Phase::gap) {
        const auto suffix = w.next > 0 ? std::format(" in {:.1f} s", w.next) : std::string{};
        if (w.group > 1) return {"Next group" + suffix,
            std::format("{}/{}", w.group, w.groups), "Wave " + wave};
        return {std::string(w.first ? "First wave" : "Next wave") + suffix, wave,
            w.plays > 1 ? std::format("Play {}/{}", w.play, w.plays) : std::string{}};
    }
    std::string sub;
    const auto add = [&](std::string text) { if (!sub.empty()) sub += "   "; sub += text; };
    if (w.groups > 1) add(std::format("Group {}/{}", w.group, w.groups));
    if (w.plays > 1) add(std::format("Play {}/{}", w.play, w.plays));
    if (w.round > 1) add(std::format("Round {}", w.round));
    return {"Wave", wave, sub};
}

namespace {

using Microsoft::WRL::ComPtr;
namespace theme = av::installer::theme;

constexpr ImU32 hud_color(COLORREF color, int alpha = 255)
{
    return color | static_cast<ImU32>(alpha) << 24;
}

void draw_shot_error(ImDrawList& draw, ImFont* font, const IngameHudData& data,
                     float width, float scale)
{
    if (data.shot_graph_mode == ShotGraphMode::off) return;
    // app/shooting-error.js:21-26,66-116 and app/theme-esports.css:554-563 at 91eb5be.
    // web-shot-graph-v1: exact port of app/shooting-error.js paint() + theme-esports.css
    // .es-shotgraph (fixed, right 16px, top 120px). CSS px 1:1 like the web (no 1080p scale);
    // canvas fillText y is the text baseline.
    (void)scale;
    const auto& graph = data.shot_errors;
    const bool numbers = data.shot_graph_mode == ShotGraphMode::numbers;
    constexpr float axis = 30, plot_width = 30 * 3 + 1, plot_height = 34, title_h = 15;
    const float x = std::round(width - 16.f - (axis + plot_width + (numbers ? 40.f : 2.f)));
    constexpr float y = 120.f;
    const auto label = [&](float dx, float baseline, float px, bool bold, ImU32 color,
                           const std::string& text, bool right = false) {
        auto* f = pick_font(font, px, bold);
        const float sz = snap_px(f, px);
        float tx = x + dx;
        if (right) tx -= f->CalcTextSizeA(sz, FLT_MAX, 0, text.c_str()).x;
        const ImVec2 at{std::round(tx), std::round(y + baseline - f->Ascent * sz / f->FontSize)};
        draw.AddText(f, sz, {at.x + 1.f, at.y + 1.f}, IM_COL32(0, 0, 0, 204), text.c_str());
        draw.AddText(f, sz, at, color, text.c_str());
    };
    const auto rect = [&](float rx, float ry, float rw, float rh, ImU32 color) {
        if (rw > 0 && rh > 0) draw.AddRectFilled({x + rx, y + ry}, {x + rx + rw, y + ry + rh}, color);
    };
    const ImU32 firing = IM_COL32(0xff, 0xd2, 0x5a, 255), movement = IM_COL32(0x5c, 0xe1, 0xe6, 255);
    label(0, 10, 11, true, IM_COL32_WHITE, "Shooting Error");
    constexpr float top = title_h, bottom = top + plot_height;
    rect(axis, top, plot_width, plot_height, IM_COL32(0, 0, 0, 89));
    // strokeRect(left + .5, top + .5, w - 1, h - 1), 1px rgba(255,210,90,.75).
    const ImU32 frame = IM_COL32(255, 210, 90, 191);
    rect(axis, top, plot_width, 1, frame);
    rect(axis, bottom - 1, plot_width, 1, frame);
    rect(axis, top + 1, 1, plot_height - 2, frame);
    rect(axis + plot_width - 1, top + 1, 1, plot_height - 2, frame);
    rect(axis + 1, std::round(top + plot_height / 2), plot_width - 2, 1, IM_COL32(255, 255, 255, 31));
    const double limit = graph.scale();
    const int digits = limit < 1 ? 2 : 1;
    const ImU32 axis_text = IM_COL32(0xc9, 0xce, 0xd6, 255);
    label(axis - 3, top + 8, 9, false, axis_text, std::format("{:.{}f}\xc2\xb0", limit, digits), true);
    label(axis - 3, top + plot_height / 2 + 3, 9, false, axis_text,
          std::format("{:.{}f}\xc2\xb0", limit / 2, digits), true);
    constexpr float area = plot_height - 2, base = bottom - 1;
    const auto bar = [&](double degrees) {
        return degrees > 0 ? std::max(1.f, std::round(float(degrees / limit) * area)) : 0.f;
    };
    for (std::size_t i = 0; i < graph.count; ++i) {
        const auto& shot = graph.at(i);
        const float left = axis + 1 + float(ShotErrorGraph::capacity - graph.count + i) * 3;
        const float fire = bar(shot.firing);
        const float move = shot.movement > .01 ? std::min(area - fire, bar(shot.movement)) : 0;
        rect(left, base - fire, 2, fire, firing);
        rect(left, base - fire - move, 2, move, movement);
    }
    if (numbers) {
        const auto* shot = graph.count ? &graph.at(graph.count - 1) : nullptr;
        label(axis + plot_width + 4, top + 12, 10, true, movement,
              shot ? std::format("{:.2f}\xc2\xb0", shot->movement) : "-");
        label(axis + plot_width + 4, top + 27, 10, true, firing,
              shot ? std::format("{:.2f}\xc2\xb0", shot->firing) : "-");
    }
}

void draw_angle_aids(ImDrawList& draw, const IngameHudData& data, ImVec2 center, float scale)
{
    // app/angle-aids.js:13-28,41-67 at 91eb5be.
    if (data.guide_ndc) {
        const auto& ndc = *data.guide_ndc;
        const ImVec2 target{center.x * (1.f + ndc[0]), center.y * (1.f - ndc[1])};
        draw.AddLine(center, target, hud_color(theme::background, 64), 4 * scale);
        draw.AddLine(center, target, hud_color(theme::accent, int(data.guide_alpha * 255)), 2 * scale);
    }
    if (data.order_total) {
        const float start = center.x - (data.order_total - 1) * 5.5f * scale;
        for (unsigned i = 0; i < data.order_total; ++i) {
            const ImVec2 point{start + float(i) * 11 * scale, center.y + 29 * scale};
            draw.AddCircleFilled(point, 3 * scale, i < data.order_done
                ? hud_color(theme::text, 217) : hud_color(theme::background, 64));
            if (i >= data.order_done)
                draw.AddCircle(point, 3 * scale, hud_color(theme::text, 179), 0, scale);
        }
    }
    if (data.height_tick) {
        const auto tick = *data.height_tick;
        const float y = center.y + tick.offset * scale;
        draw.AddRectFilled({center.x + 16 * scale, center.y - scale},
                           {center.x + 19 * scale, center.y + scale}, hud_color(theme::text, 115));
        draw.AddRectFilled({center.x + 19 * scale, y - 2 * scale},
                           {center.x + 29 * scale, y + 2 * scale}, hud_color(theme::background, 153));
        draw.AddRectFilled({center.x + 20 * scale, y - scale}, {center.x + 28 * scale, y + scale},
                           hud_color(tick.level ? theme::green : theme::amber));
    }
}

constexpr char sprite_shader[] = R"(
    cbuffer Sprite : register(b0) {
        float4 rect;
        float4 tint;
        float4 xform; // x = cos(angle), y = sin(angle), z = flip_x (-1 or +1)
    };
    Texture2D tex : register(t0);
    SamplerState samp : register(s0);
    struct Vertex { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
    Vertex vs(uint id : SV_VERTEXID) {
        const float2 corner[4] = {
            float2(-1,  1),
            float2( 1,  1),
            float2(-1, -1),
            float2( 1, -1)
        };
        const float2 uv[4] = {
            float2(0, 0),
            float2(1, 0),
            float2(0, 1),
            float2(1, 1)
        };
        const float2 local = corner[id] * rect.zw;
        const float2 rotated = float2(
            local.x * xform.x - local.y * xform.y,
            local.x * xform.y + local.y * xform.x
        );
        Vertex output;
        output.position = float4(rect.xy + rotated, 0, 1);
        output.uv = float2(xform.z < 0.0 ? (1.0 - uv[id].x) : uv[id].x, uv[id].y);
        return output;
    }
    float4 ps(Vertex vertex) : SV_TARGET {
        return tex.Sample(samp, vertex.uv) * tint;
    }
)";

constexpr char minimap_shader[] = R"(
    cbuffer Minimap : register(b0) {
        float4 rect;      // xy center NDC, zw half-size NDC
        float4 player_uv; // xy player uv, z cos(yaw), w sin(yaw)
        float4 scale_uv;  // xy radius_m * scaleU / scaleV
    };
    Texture2D map_tex : register(t0);
    SamplerState map_samp : register(s0);
    struct Vertex { float4 position : SV_POSITION; float2 local : TEXCOORD0; };
    Vertex vs(uint id : SV_VERTEXID) {
        const float2 corner[4] = {
            float2(-1,  1),
            float2( 1,  1),
            float2(-1, -1),
            float2( 1, -1)
        };
        Vertex output;
        output.position = float4(rect.xy + corner[id] * rect.zw, 0, 1);
        output.local = float2(corner[id].x, -corner[id].y); // +y down, -y up
        return output;
    }
    float4 ps(Vertex vertex) : SV_TARGET {
        const float r = length(vertex.local);

        // Rotate screen offset (sy < 0 is forward) into world XZ then map UV.
        const float cos_y = player_uv.z;
        const float sin_y = player_uv.w;
        const float wx = vertex.local.x * cos_y + vertex.local.y * sin_y;
        const float wz = -vertex.local.x * sin_y + vertex.local.y * cos_y;
        const float2 uv = player_uv.xy + float2(wx * scale_uv.x, wz * scale_uv.y);
        const float4 map_col = map_tex.Sample(map_samp, uv);

        // web-hud-v1 (scale_uv.z = 1): see-through, globalAlpha .9, brightness(1.3);
        // scale_uv.w > 0 clips to that radius (centred mode), 0 draws the whole square.
        if (scale_uv.z > 0.5) {
            if (scale_uv.w > 0.0 && r > scale_uv.w) discard;
            return float4(saturate(map_col.rgb * 1.3), map_col.a * 0.9);
        }

        if (r > 1.0) discard;
        const float edge_aa = smoothstep(1.0, 0.985, r);
        float4 out_col = float4(0.095, 0.110, 0.105, 0.985);

        // Valorant minimap geometry: muted grey walls over a dark green-grey dish.
        const float3 map_rgb = lerp(float3(0.24, 0.26, 0.25), float3(0.63, 0.65, 0.63), map_col.rgb);
        out_col.rgb = lerp(out_col.rgb, map_rgb, map_col.a * 0.95);
        out_col.a = max(out_col.a, map_col.a * 0.95) * edge_aa;
        return out_col;
    }
)";

void require(HRESULT result, const char* op)
{
    if (FAILED(result)) {
        throw std::runtime_error(op);
    }
}

ComPtr<ID3DBlob> compile(const char* source, std::size_t size, const char* entry,
                         const char* profile, const char* label)
{
    ComPtr<ID3DBlob> code;
    require(D3DCompile(source, size, label, nullptr, nullptr, entry, profile,
                       D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, nullptr),
            label);
    return code;
}

std::filesystem::path find_map_pack(const std::filesystem::path& root, std::string_view map_id)
{
    for (auto dir = root; !dir.empty(); dir = dir.parent_path()) {
        std::error_code ec;
        const auto p1 = av::pack_root(dir) / "maps" / (std::string(map_id) + ".pack");
        if (std::filesystem::is_regular_file(p1, ec)) {
            return p1;
        }
        const auto p2 = dir / "content" / "maps" / (std::string(map_id) + ".pack");
        if (std::filesystem::is_regular_file(p2, ec)) {
            return p2;
        }
        if (dir == dir.root_path()) {
            break;
        }
    }
    return {};
}

ImU32 rgba_u32(float r, float g, float b, float a)
{
    return IM_COL32(
        static_cast<int>(std::clamp(r, 0.f, 1.f) * 255.f),
        static_cast<int>(std::clamp(g, 0.f, 1.f) * 255.f),
        static_cast<int>(std::clamp(b, 0.f, 1.f) * 255.f),
        static_cast<int>(std::clamp(a, 0.f, 1.f) * 255.f));
}

void draw_centered_text(ImDrawList* dl, ImFont* font, float size, ImVec2 center,
                        ImU32 color, const char* text)
{
    const ImVec2 dim = pick_font(font, size)->CalcTextSizeA(snap_px(pick_font(font, size), size), FLT_MAX, 0.f, text);
    const ImVec2 pos(center.x - dim.x * 0.5f, center.y - dim.y * 0.5f);
    dl->AddText(pick_font(font, size), snap_px(pick_font(font, size), size), {pos.x + 1.f, pos.y + 1.f}, IM_COL32(0, 0, 0, 175), text);
    dl->AddText(pick_font(font, size), snap_px(pick_font(font, size), size), pos, color, text);
}

// iso-duel-hud-native-v1 (port: app/site/local/iso-duel-hud.mjs CSS): under the score chips at
// top 100 px a column of label (12u, #cfc4ff), clock (34u) and session score (13u on #0d0b2499);
// the result banner (40u, win #a6ffcf / loss #ff8a94 / timeout #ffd77a) at 38% height.
void draw_iso_duel(ImDrawList* dl, ImFont* text_font, ImFont* med, const IngameHudData::IsoDuelHud& d,
                   float cx, float H, float u)
{
    float y = 100.f * H / 1080.f;
    const float gap = 4.f * u;
    if (!d.label.empty()) {
        const float size = 12.f * u;
        draw_centered_text(dl, med, size, {cx, y + size * .5f}, IM_COL32(0xcf, 0xc4, 0xff, 255), d.label.c_str());
        y += size + gap;
    }
    if (!d.clock.empty()) {
        const float size = 34.f * u;
        draw_centered_text(dl, med, size, {cx, y + size * .5f}, IM_COL32_WHITE, d.clock.c_str());
        y += size + gap;
    }
    {
        const float size = 13.f * u;
        const ImVec2 dim = pick_font(text_font, size)->CalcTextSizeA(snap_px(pick_font(text_font, size), size), FLT_MAX, 0.f, d.score.c_str());
        const float padx = 10.f * u, pady = 3.f * u;
        dl->AddRectFilled({cx - dim.x * .5f - padx, y}, {cx + dim.x * .5f + padx, y + dim.y + 2 * pady},
                          IM_COL32(0x0d, 0x0b, 0x24, 0x99));
        draw_centered_text(dl, text_font, size, {cx, y + pady + dim.y * .5f}, IM_COL32(0xe6, 0xe0, 0xff, 255),
                           d.score.c_str());
    }
    if (!d.banner.empty()) {
        const ImU32 color = d.banner == "win" ? IM_COL32(0xa6, 0xff, 0xcf, 255)
                          : d.banner == "loss" ? IM_COL32(0xff, 0x8a, 0x94, 255)
                                               : IM_COL32(0xff, 0xd7, 0x7a, 255);
        const float size = 40.f * u, sub = 14.f * u;
        const float top = H * .38f - (size + sub) * .5f;
        draw_centered_text(dl, med, size, {cx, top + size * .5f}, color, d.title.c_str());
        draw_centered_text(dl, text_font, sub, {cx, top + size + sub * .5f}, IM_COL32(255, 255, 255, 217),
                           d.sub.c_str());
    }
}

void draw_right_text(ImDrawList* dl, ImFont* font, float size, ImVec2 right_center,
                     ImU32 color, const char* text)
{
    const ImVec2 dim = pick_font(font, size)->CalcTextSizeA(snap_px(pick_font(font, size), size), FLT_MAX, 0.f, text);
    const ImVec2 pos(right_center.x - dim.x, right_center.y - dim.y * 0.5f);
    dl->AddText(pick_font(font, size), snap_px(pick_font(font, size), size), {pos.x + 1.f, pos.y + 1.f}, IM_COL32(0, 0, 0, 175), text);
    dl->AddText(pick_font(font, size), snap_px(pick_font(font, size), size), pos, color, text);
}

std::string upper_ascii(std::string_view text)
{
    std::string out(text);
    for (char& ch : out) {
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - ('a' - 'A'));
    }
    return out;
}

struct WeaponRowLayout {
    float top{};
    float icon_h{};
    float cy{};
    float total_h{};
};

struct WeaponColumnLayout {
    float column_alpha{1.f};
    float flash{0.f};
    float right_edge{};
    float line_x{};
    float icon_right{};
    float key_x{};
    float diamond_x{};
    std::vector<WeaponRowLayout> rows;
};

WeaponColumnLayout compute_weapon_column(const IngameHudData& data, unsigned width,
                                         unsigned height, float scale)
{
    WeaponColumnLayout out;
    const double age = std::max(0.0, data.hud_time_seconds - data.last_slot_change_seconds);
    out.flash = age < 0.28 ? static_cast<float>(1.0 - age / 0.28) : 0.f;
    if (age >= 3.6) out.column_alpha = 0.30f;
    else if (age > 3.0) out.column_alpha = 1.f - 0.70f * static_cast<float>((age - 3.0) / 0.6);

    out.right_edge = static_cast<float>(width) - 18.f * scale;
    out.diamond_x = out.right_edge - 6.f * scale;
    out.key_x = out.right_edge - 21.f * scale;
    out.line_x = out.right_edge - 34.f * scale;
    out.icon_right = out.line_x - 10.f * scale;

    const float gap = 10.f * scale;
    float total_h = 0.f;
    out.rows.reserve(data.weapons.size());
    for (std::size_t i = 0; i < data.weapons.size(); ++i) {
        const auto& w = data.weapons[i];
        const float icon_h = w.equipped ? 38.f * scale : 26.f * scale;
        const float label_h = w.equipped ? (!w.skin_name.empty() ? 28.f * scale : 16.f * scale) : 0.f;
        const float row_total = icon_h + label_h;
        out.rows.push_back({total_h, icon_h, total_h + icon_h * .5f, row_total});
        total_h += row_total + (i + 1 < data.weapons.size() ? gap : 0.f);
    }
    const float top_y = static_cast<float>(height) * 0.54f - total_h * .5f;
    for (auto& r : out.rows) {
        r.top += top_y;
        r.cy += top_y;
    }
    return out;
}

} // namespace

IngameHud::IngameHud(ID3D11Device* device, const std::filesystem::path& root)
    : device_(device), root_(root), layers_(av::FileLayers::upward(root))
{
    const auto vs = compile(sprite_shader, sizeof(sprite_shader) - 1, "vs", "vs_5_0", "hud_sprite_vs");
    const auto ps = compile(sprite_shader, sizeof(sprite_shader) - 1, "ps", "ps_5_0", "hud_sprite_ps");
    const auto mvs = compile(minimap_shader, sizeof(minimap_shader) - 1, "vs", "vs_5_0", "hud_minimap_vs");
    const auto mps = compile(minimap_shader, sizeof(minimap_shader) - 1, "ps", "ps_5_0", "hud_minimap_ps");
    require(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &sprite_vs_),
            "Create HUD sprite VS");
    require(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &sprite_ps_),
            "Create HUD sprite PS");
    require(device->CreateVertexShader(mvs->GetBufferPointer(), mvs->GetBufferSize(), nullptr, &minimap_vs_),
            "Create HUD minimap VS");
    require(device->CreatePixelShader(mps->GetBufferPointer(), mps->GetBufferSize(), nullptr, &minimap_ps_),
            "Create HUD minimap PS");

    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(SpriteConstants);
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    require(device->CreateBuffer(&cb, nullptr, &sprite_cb_), "Create HUD sprite CB");
    cb.ByteWidth = sizeof(MinimapConstants);
    require(device->CreateBuffer(&cb, nullptr, &minimap_cb_), "Create HUD minimap CB");

    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA,
        D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA,
        D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    require(device->CreateBlendState(&blend, &blend_), "Create HUD blend");

    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    require(device->CreateRasterizerState(&raster, &raster_), "Create HUD raster");

    D3D11_SAMPLER_DESC samp{};
    samp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samp.AddressU = samp.AddressV = samp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.MaxLOD = D3D11_FLOAT32_MAX;
    require(device->CreateSamplerState(&samp, &sampler_), "Create HUD sampler");

    samp.AddressU = samp.AddressV = samp.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    samp.BorderColor[0] = samp.BorderColor[1] = samp.BorderColor[2] = samp.BorderColor[3] = 0.f;
    require(device->CreateSamplerState(&samp, &minimap_sampler_), "Create HUD minimap sampler");

    IMGUI_CHECKVERSION();
    auto* previous = ImGui::GetCurrentContext();
    imgui_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(imgui_);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    io.Fonts->AddFontDefault();
    if (const auto* windows = std::getenv("WINDIR")) {
        const auto bahn = std::filesystem::path(windows) / "Fonts/bahnschrift.ttf";
        const auto arial = std::filesystem::path(windows) / "Fonts/arialbd.ttf";
        const auto font_path = std::filesystem::exists(bahn) ? bahn : arial;
        if (std::filesystem::exists(font_path)) {
            // Latin-1 plus general punctuation (web HUD em dash placeholder, en dash ranges, multiply sign).
            static constexpr ImWchar ranges[]{0x0020, 0x00FF, 0x2010, 0x2027, 0};
            // crisp-text-v1: one family baked at many sizes; every draw picks its own size.
            // web-hud-v1: the web theme sets every HUD font to Bahnschrift (--es-head).
            font_web_ = add_font_sizes(*io.Fonts, font_path, ranges);
            font_big_ = font_med_ = font_small_ = font_web_;
        }
    }
    ComPtr<ID3D11DeviceContext> ctx;
    device_->GetImmediateContext(&ctx);
    if (!ImGui_ImplDX11_Init(device_.Get(), ctx.Get())) {
        ImGui::DestroyContext(imgui_);
        ImGui::SetCurrentContext(previous);
        throw std::runtime_error("Cannot initialize HUD ImGui backend");
    }
    ImGui::SetCurrentContext(previous);

    load_sprites();
}

IngameHud::~IngameHud()
{
    if (!imgui_) {
        return;
    }
    auto* previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(imgui_);
    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext(imgui_);
    ImGui::SetCurrentContext(previous);
}

bool IngameHud::load_sprite(const std::filesystem::path& rel, Sprite& out)
{
    const auto file = layers_.resolve(rel);
    if (!file) {
        return false;
    }
    const auto bytes = av::assets::read_asset_bytes(*file);
    const auto decoded = av::assets::decode_image(bytes, file->filename().string(),
                                                  av::assets::ImageUsage::color);
    if (decoded.mips.empty()) {
        return false;
    }
    const auto& mip = decoded.mips.front();
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = mip.width;
    desc.Height = mip.height;
    desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    const D3D11_SUBRESOURCE_DATA init{mip.bytes.data(), mip.width * 4, 0};
    ComPtr<ID3D11Texture2D> tex;
    require(device_->CreateTexture2D(&desc, &init, &tex), "Create HUD sprite texture");
    require(device_->CreateShaderResourceView(tex.Get(), nullptr, &out.view), "Create HUD sprite SRV");
    out.width = mip.width;
    out.height = mip.height;
    return true;
}

void IngameHud::load_sprites()
{
    (void)load_sprite("ui/hud/ammo_icon.png", ammo_icon_);
    (void)load_sprite("ui/hud/minimap_player.png", player_arrow_);
    (void)load_sprite("ui/hud/minimap_backing.png", minimap_backing_);
    (void)load_sprite("ui/hud/frames/bottom_outline.png", bottom_outline_);
    (void)load_sprite("ui/hud/frames/bottom_separator.png", bottom_separator_);
    (void)load_sprite("ui/hud/frames/charge_ornament.png", charge_ornament_);
    (void)load_sprite("ui/hud/frames/top_ornament.png", top_ornament_);
    (void)load_sprite("ui/hud/frames/top_endpoint.png", top_endpoint_);
    (void)load_sprite("ui/hud/frames/score_backing.png", score_backing_);
    (void)load_sprite("ui/hud/frames/timer_center.png", timer_center_);
    (void)load_sprite("ui/hud/frames/armor_shield_outline.png", armor_shield_outline_);
    (void)load_sprite("ui/hud/frames/armor_shield_fill.png", armor_shield_fill_);
    (void)load_sprite("ui/hud/frames/healthbar.png", healthbar_);
    (void)load_sprite("ui/hud/frames/armor_icon.png", armor_icon_);
    static constexpr std::array<const char*, 10> portrait_names{
        "jett", "neon", "chamber", "kayo", "bot", "reyna", "iso", "raze", "cypher", "smonk"};
    for (std::size_t i = 0; i < portrait_names.size(); ++i) {
        if (!load_sprite(std::format("ui/hud/portraits/{}.png", portrait_names[i]),
                         portraits_[i]) && i >= 5) {
            (void)load_sprite(std::format("local/loading/faces/{}.png", portrait_names[i]),
                              portraits_[i]);
        }
    }
    (void)load_sprite("ui/hud/frames/weapon_ornament.png", weapon_ornament_);
    static constexpr std::array<const char*, 21> weapon_ids{
        "vandal", "phantom", "bulldog", "guardian", "warden", "classic", "shorty", "frenzy",
        "ghost", "bandit", "sheriff", "stinger", "spectre", "bucky", "judge", "marshal",
        "outlaw", "operator", "ares", "odin", "melee"};
    for (const char* wid : weapon_ids) {
        Sprite sp;
        if (load_sprite(std::format("ui/hud/weapons/{}.png", wid), sp) ||
            load_sprite(std::format("local/equipment-icons/{}.png", wid), sp)) {
            weapon_icons_.emplace(wid, std::move(sp));
        }
    }
    // buy-menu-v1: the rest of the web buy menu's pictures (Dc2Dm9E6.js equipment icons).
    static constexpr std::array<std::array<const char*, 2>, 5> buy_icons{{
        {"headhunter", "headhunter"}, {"tourdeforce", "tour-de-force"},
        {"light", "light"}, {"regen", "regen"}, {"heavy", "heavy"}}};
    for (const auto& [id, file] : buy_icons) {
        Sprite sp;
        if (load_sprite(std::format("local/equipment-icons/{}.png", file), sp)) {
            weapon_icons_.emplace(id, std::move(sp));
        }
    }
    load_buy_data();
    for (int n = 1; n <= 4; ++n) {
        for (int k = 1; k <= n; ++k) {
            (void)load_sprite(
                std::format("ui/hud/frames/charge_{}_{}.png", n, k),
                charge_segs_[n - 1][k - 1]);
        }
    }
    static constexpr std::array<const char*, 3> agents{"jett", "neon", "chamber"};
    static constexpr std::array<const char*, 4> slots{"c", "q", "e", "x"};
    for (std::size_t a = 0; a < agents.size(); ++a) {
        for (std::size_t s = 0; s < slots.size(); ++s) {
            (void)load_sprite(
                std::format("ui/hud/abilities/{}_{}.png", agents[a], slots[s]),
                ability_icons_[a][s]);
        }
    }
    // web-hud-v1: the web's own Jett icons (OkAdunfX.js JettAbilityHud x2/k2, saved as PNG).
    // Updraft and Blade Storm are SVG line drawings, drawn in draw_web().
    if (!ability_icons_[0][0].view) (void)load_sprite("local/jett-icons/cloudburst.png", ability_icons_[0][0]);
    if (!ability_icons_[0][2].view) (void)load_sprite("local/jett-icons/tailwind.png", ability_icons_[0][2]);
    // web-hud-v1: the minimap face (OkAdunfX.js aimFace: jett-head.png for Jett, the loading face
    // for everyone else) and the Neon / Chamber ability pictures (neon-hud.mjs, chamber-hud.mjs).
    (void)load_sprite("aim-ui/valorant-minimap/jett-head.png", minimap_faces_[0]);
    (void)load_sprite("local/loading/faces/neon.png", minimap_faces_[1]);
    (void)load_sprite("local/loading/faces/chamber.png", minimap_faces_[2]);
    (void)load_sprite("local/loading/faces/reyna.png", minimap_faces_[3]);
    (void)load_sprite("local/loading/faces/iso.png", minimap_faces_[4]);
    (void)load_sprite("local/loading/faces/raze.png", minimap_faces_[5]);
    (void)load_sprite("local/loading/faces/cypher.png", minimap_faces_[6]);
    if (!load_sprite("local/loading/faces/omen.png", minimap_faces_[7])) {
        (void)load_sprite("local/loading/faces/smonk.png", minimap_faces_[7]);
    }
    static constexpr std::array<const char*, 31> kFaceNames{
        "jett", "neon", "chamber", "reyna", "iso", "raze", "cypher", "omen",
        "sage", "sova", "phoenix", "viper", "brimstone", "kayo", "killjoy",
        "breach", "skye", "yoru", "astra", "fade", "harbor", "gekko",
        "deadlock", "clove", "vyse", "tejo", "waylay",
        "soldier", "michelle", "xbot", "robomech"
    };
    for (const char* name : kFaceNames) {
        Sprite sp;
        if (load_sprite(std::format("local/loading/faces/{}.png", name), sp)) {
            agent_faces_.emplace(name, std::move(sp));
        }
    }
    if (const auto it = agent_faces_.find("omen"); it != agent_faces_.end()) {
        agent_faces_.try_emplace("smonk", it->second);
    }
    if (!ability_icons_[1][2].view) (void)load_sprite("local/neon-icons/sprint.png", ability_icons_[1][2]);
    if (!ability_icons_[2][1].view) (void)load_sprite("local/chamber-icons/headhunter.png", ability_icons_[2][1]);
    if (!ability_icons_[2][3].view) (void)load_sprite("local/chamber-icons/tourdeforce.png", ability_icons_[2][3]);
    // agent-kits-v1: Reyna icons (reyna-hud.mjs).
    if (!ability_icons_[3][1].view) (void)load_sprite("local/reyna-icons/devour.png", ability_icons_[3][1]);
    if (!ability_icons_[3][2].view) (void)load_sprite("local/reyna-icons/dismiss.png", ability_icons_[3][2]);
    // agent-kits-v1: Iso icon (iso-hud.mjs).
    if (!ability_icons_[4][2].view) (void)load_sprite("local/iso-icons/double-tap.png", ability_icons_[4][2]);
    // agent-kits-v1: Raze icons (raze-icons/).
    if (!ability_icons_[5][1].view) (void)load_sprite("local/raze-icons/satchel.png", ability_icons_[5][1]);
    if (!ability_icons_[5][3].view) (void)load_sprite("local/raze-icons/showstopper.png", ability_icons_[5][3]);
    if (!ability_icons_[6][0].view) (void)load_sprite("ui/hud/abilities/cypher/trapwire.png", ability_icons_[6][0]);
    if (!ability_icons_[6][1].view) (void)load_sprite("ui/hud/abilities/cypher/cyber-cage.png", ability_icons_[6][1]);
    if (!ability_icons_[6][2].view) (void)load_sprite("ui/hud/abilities/cypher/spycam.png", ability_icons_[6][2]);
}

const IngameHud::Sprite* IngameHud::face_for_look(std::string_view look) const
{
    if (look.empty()) return nullptr;
    if (const auto it = agent_faces_.find(std::string(look)); it != agent_faces_.end() && it->second.view) {
        return &it->second;
    }
    if (const auto it = agent_faces_.find("jett"); it != agent_faces_.end() && it->second.view) {
        return &it->second;
    }
    return nullptr;
}

void IngameHud::set_map(std::string_view map_id)
{
    if (loaded_map_ == map_id) {
        return;
    }
    loaded_map_ = std::string(map_id);
    map_srv_.Reset();
    has_map_ = false;
    if (map_id.empty() || map_id == "range") {
        return;
    }
    const auto pack_path = find_map_pack(root_, map_id);
    if (pack_path.empty()) {
        return;
    }
    try {
        const auto pack = av::assets::read_pack(pack_path);
        for (const auto& image : pack.images) {
            if (!image.name.ends_with(".minimap.png") ||
                image.texture.format != av::assets::TextureFormat::rgba8 ||
                image.texture.mips.empty()) {
                continue;
            }
            const auto& mip = image.texture.mips.front();
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = mip.width;
            desc.Height = mip.height;
            desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            const D3D11_SUBRESOURCE_DATA init{mip.bytes.data(), mip.width * 4, 0};
            ComPtr<ID3D11Texture2D> tex;
            require(device_->CreateTexture2D(&desc, &init, &tex), "Create minimap texture");
            require(device_->CreateShaderResourceView(tex.Get(), nullptr, &map_srv_),
                    "Create minimap SRV");
            has_map_ = true;
            break;
        }
        for (const auto& blob : pack.blobs) {
            if (!blob.name.ends_with(".minimap.json")) {
                continue;
            }
            const std::string text(reinterpret_cast<const char*>(blob.bytes.data()),
                                   blob.bytes.size());
            const auto json = nlohmann::json::parse(text, nullptr, false);
            if (!json.is_discarded() && json.contains("transform")) {
                const auto& t = json["transform"];
                scale_u_ = t.value("scaleU", 1.0);
                offset_u_ = t.value("offsetU", 0.0);
                scale_v_ = t.value("scaleV", 1.0);
                offset_v_ = t.value("offsetV", 0.0);
            }
            break;
        }
    } catch (...) {
        map_srv_.Reset();
        has_map_ = false;
    }
}

void IngameHud::draw_sprite(ID3D11DeviceContext* ctx, const Sprite& sprite,
                            std::array<float, 4> rect_px, unsigned screen_w, unsigned screen_h,
                            std::array<float, 4> tint, float angle_rad, bool flip_x)
{
    if (!sprite.view || screen_w == 0 || screen_h == 0) {
        return;
    }
    const float w = static_cast<float>(screen_w);
    const float h = static_cast<float>(screen_h);
    const float cx = (rect_px[0] + rect_px[2] * 0.5f) / w * 2.f - 1.f;
    const float cy = 1.f - (rect_px[1] + rect_px[3] * 0.5f) / h * 2.f;
    const float hw = rect_px[2] / w;
    const float hh = rect_px[3] / h;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(ctx->Map(sprite_cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        SpriteConstants constants{};
        constants.rect = {cx, cy, hw, hh};
        constants.tint = tint;
        constants.xform = {std::cos(angle_rad), std::sin(angle_rad), flip_x ? -1.f : 1.f, 0.f};
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        ctx->Unmap(sprite_cb_.Get(), 0);
    }

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(sprite_vs_.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, sprite_cb_.GetAddressOf());
    ctx->PSSetShader(sprite_ps_.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, sprite_cb_.GetAddressOf());
    ctx->PSSetShaderResources(0, 1, sprite.view.GetAddressOf());
    ctx->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    ctx->Draw(4, 0);
}

void IngameHud::draw_minimap(ID3D11DeviceContext* ctx, unsigned width, unsigned height,
                             const IngameHudData& data, float scale)
{
    if (!has_map_ || !map_srv_) {
        return;
    }
    const float backing_r = 140.f * scale;
    const float map_r = 135.f * scale;
    const float cx_px = 12.f * scale + backing_r;
    const float cy_px = 40.f * scale + backing_r;
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);

    // FModel circular minimap backing: dark dish and crisp outer rim.
    draw_sprite(ctx, minimap_backing_,
                {cx_px - backing_r, cy_px - backing_r, backing_r * 2.f, backing_r * 2.f},
                width, height, {0.86f, 0.89f, 0.88f, 0.96f});

    const float u0 = static_cast<float>(data.player_x * scale_u_ + offset_u_);
    const float v0 = static_cast<float>(data.player_z * scale_v_ + offset_v_);
    constexpr float view_radius_meters = 90.f;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(ctx->Map(minimap_cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        MinimapConstants constants{};
        constants.rect = {cx_px / w * 2.f - 1.f, 1.f - cy_px / h * 2.f,
                          map_r * 2.f / w, map_r * 2.f / h};
        constants.player_uv = {u0, v0, std::cos(data.player_yaw), std::sin(data.player_yaw)};
        constants.scale_uv = {static_cast<float>(view_radius_meters * scale_u_),
                              static_cast<float>(view_radius_meters * scale_v_), 0.f, 0.f};
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        ctx->Unmap(minimap_cb_.Get(), 0);
    }

    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(minimap_vs_.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, minimap_cb_.GetAddressOf());
    ctx->PSSetShader(minimap_ps_.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, minimap_cb_.GetAddressOf());
    ctx->PSSetShaderResources(0, 1, map_srv_.GetAddressOf());
    ctx->PSSetSamplers(0, 1, minimap_sampler_.GetAddressOf());
    ctx->Draw(4, 0);

    // Draw player arrow pointing UP (-90 deg from right-pointing texture).
    const float arrow_sz = 18.f * scale;
    draw_sprite(ctx, player_arrow_,
                {cx_px - arrow_sz * 0.5f, cy_px - arrow_sz * 0.5f, arrow_sz, arrow_sz},
                width, height, {0.96f, 0.98f, 1.0f, 0.96f},
                -std::numbers::pi_v<float> * 0.5f);
}

void IngameHud::draw(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* target,
                     unsigned width, unsigned height, const IngameHudData& data)
{
    if (!data.active || width == 0 || height == 0) {
        return;
    }
    set_map(data.map_id);
    static const bool valorant_style = [] {
        const auto* style = std::getenv("AIMVAL_HUD_STYLE");
        return style && std::string_view(style) == "valorant";
    }();
    if (!valorant_style) {
        draw_web(ctx, target, width, height, data);
        return;
    }
    const float scale = static_cast<float>(height) / 1080.f;

    // 1. D3D11 pass: minimap dish + player arrow, ability icons, ammo icon.
    ctx->OMSetRenderTargets(1, &target, nullptr);
    const D3D11_VIEWPORT vp{0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(raster_.Get());
    const float blend_factor[4]{};
    ctx->OMSetBlendState(blend_.Get(), blend_factor, 0xFFFFFFFFu);

    draw_minimap(ctx, width, height, data, scale);

    // Ability anchors and sizes come from Widget_AbilityHUD_Default at 1920x1080.
    static const bool legacy_ability_layout = [] {
        const auto* layout = std::getenv("hud.ability_layout");
        return layout && std::string_view(layout) == "legacy";
    }();
    const auto abilities = ability_bar_layout(width, height, legacy_ability_layout);
    const float cx = static_cast<float>(width) * 0.5f;
    const float bottom = static_cast<float>(height);
    const float bar_bottom = bottom - 30.f * scale;
    const float bar_left = cx - 422.f * scale;
    const float readout_y = bottom - 58.f * scale;

    const auto find_weapon_icon = [&](std::string_view id) -> const Sprite* {
        if (const auto it = weapon_icons_.find(std::string(id)); it != weapon_icons_.end() && it->second.view) {
            return &it->second;
        }
        if (id == "headhunter") {
            if (const auto it = weapon_icons_.find("sheriff"); it != weapon_icons_.end() && it->second.view) {
                return &it->second;
            }
        } else if (id == "tourdeforce") {
            if (const auto it = weapon_icons_.find("operator"); it != weapon_icons_.end() && it->second.view) {
                return &it->second;
            }
        }
        return nullptr;
    };
    const auto wcol = !data.dead && !data.weapons.empty()
        ? compute_weapon_column(data, width, height, scale)
        : WeaponColumnLayout{};

    if (!data.dead) {
        draw_sprite(ctx, bottom_separator_,
                    {abilities.row_left, abilities.charge_top, 4.f * abilities.pitch, 1.f * scale},
                    width, height, {0.90f, 0.93f, 0.95f, 0.44f});

        // Left health outline (TX_bottomhud_outline) and right mirrored ammo outline.
        const float out_w = 206.f * scale;
        const float out_h = 56.f * scale;
        draw_sprite(ctx, bottom_outline_, {bar_left, bar_bottom - out_h, out_w, out_h},
                    width, height, {0.90f, 0.93f, 0.95f, 0.86f}, 0.f, false);
        draw_sprite(ctx, bottom_outline_, {cx + 216.f * scale, bar_bottom - out_h, out_w, out_h},
                    width, height, {0.90f, 0.93f, 0.95f, 0.86f}, 0.f, true);
    }

    // Top-center timer plate, team score boxes, team portrait bars, ornaments, and wing lines.
    const float top_y0 = 15.0f * scale;
    const float top_line_y = top_y0 + 2.2f * scale;
    const float wing_len = 445.0f * scale;
    draw_sprite(ctx, top_ornament_, {cx - 128.0f * scale, top_y0, 128.0f * scale, 128.0f * scale},
                width, height, {0.92f, 0.94f, 0.96f, 0.34f}, 0.f, false);
    draw_sprite(ctx, top_ornament_, {cx, top_y0, 128.0f * scale, 128.0f * scale},
                width, height, {0.92f, 0.94f, 0.96f, 0.34f}, 0.f, true);
    draw_sprite(ctx, bottom_separator_,
                {cx - 128.0f * scale - wing_len, top_line_y, wing_len, 1.1f * scale},
                width, height, {0.96f, 0.97f, 0.98f, 0.50f});
    draw_sprite(ctx, bottom_separator_,
                {cx + 128.0f * scale, top_line_y, wing_len, 1.1f * scale},
                width, height, {0.96f, 0.97f, 0.98f, 0.50f});
    draw_sprite(ctx, bottom_separator_,
                {cx - 573.0f * scale, top_line_y, 6.0f * scale, 2.2f * scale},
                width, height, {0.96f, 0.97f, 0.98f, 0.72f});
    draw_sprite(ctx, bottom_separator_,
                {cx + 567.0f * scale, top_line_y, 6.0f * scale, 2.2f * scale},
                width, height, {0.96f, 0.97f, 0.98f, 0.72f});

    const float timer_y = 20.0f * scale;
    const float timer_h = 44.5f * scale;
    const float bar_h = 38.0f * scale;
    const float bar_y = timer_y + (timer_h - bar_h) * 0.5f;
    draw_sprite(ctx, timer_center_, {cx - 62.0f * scale, timer_y, 124.0f * scale, timer_h},
                width, height, {0.55f, 0.57f, 0.58f, 0.55f});

    static constexpr std::array<float, 4> score_tint{0.55f, 0.58f, 0.60f, 0.35f};
    static constexpr std::array<float, 4> ally_tint{0.337f, 0.910f, 0.722f, 0.38f};
    static constexpr std::array<float, 4> enemy_tint{1.0f, 0.275f, 0.333f, 0.38f};
    if (data.show_scores) {
        draw_sprite(ctx, score_backing_, {cx - 189.0f * scale, bar_y, 88.0f * scale, bar_h},
                    width, height, score_tint, 0.f, false);
        draw_sprite(ctx, score_backing_, {cx + 101.0f * scale, bar_y, 88.0f * scale, bar_h},
                    width, height, score_tint, 0.f, true);
    }

    const float bar_inner_x = 205.0f * scale;
    const float bar_center_w = 336.0f * scale;
    const float endcap_w = 32.0f * scale;
    // Left (ally) team bar.
    draw_sprite(ctx, top_endpoint_, {cx - bar_inner_x, bar_y, endcap_w, bar_h},
                width, height, ally_tint, 0.f, true);
    draw_sprite(ctx, bottom_separator_, {cx - bar_inner_x - bar_center_w, bar_y, bar_center_w, bar_h},
                width, height, ally_tint);
    draw_sprite(ctx, top_endpoint_, {cx - bar_inner_x - bar_center_w - endcap_w, bar_y, endcap_w, bar_h},
                width, height, ally_tint, 0.f, false);
    // Right (enemy) team bar.
    draw_sprite(ctx, top_endpoint_, {cx + bar_inner_x - endcap_w, bar_y, endcap_w, bar_h},
                width, height, enemy_tint, 0.f, false);
    draw_sprite(ctx, bottom_separator_, {cx + bar_inner_x, bar_y, bar_center_w, bar_h},
                width, height, enemy_tint);
    draw_sprite(ctx, top_endpoint_, {cx + bar_inner_x + bar_center_w, bar_y, endcap_w, bar_h},
                width, height, enemy_tint, 0.f, true);

    const auto draw_team_portraits = [&](const std::vector<HudPortrait>& list, float dir) {
        const float slot_pitch = (336.0f / 5.0f) * scale;
        const float portrait_size = 34.0f * scale;
        const float status_w = 34.0f * scale;
        const float status_h = 3.5f * scale;
        const std::size_t count = std::min<std::size_t>(list.size(), 5);
        for (std::size_t i = 0; i < count; ++i) {
            const auto& p = list[i];
            const float slot_cx = cx + dir * (bar_inner_x + (static_cast<float>(i) + 0.5f) * slot_pitch);
            const auto idx = static_cast<int>(p.kind);
            if (idx >= 1 && static_cast<std::size_t>(idx) <= portraits_.size()) {
                const std::array<float, 4> ptint = p.alive
                    ? std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}
                    : std::array<float, 4>{0.42f, 0.44f, 0.48f, 0.55f};
                draw_sprite(ctx, portraits_[static_cast<std::size_t>(idx - 1)],
                            {slot_cx - portrait_size * 0.5f, bar_y + 1.0f * scale, portrait_size, portrait_size},
                            width, height, ptint);
            }
            const std::array<float, 4> stint = p.alive
                ? std::array<float, 4>{0.96f, 0.98f, 1.0f, 0.95f}
                : std::array<float, 4>{0.18f, 0.20f, 0.24f, 0.55f};
            draw_sprite(ctx, healthbar_,
                        {slot_cx - status_w * 0.5f, bar_y + bar_h - 2.5f * scale, status_w, status_h},
                        width, height, stint);
        }
    };
    draw_team_portraits(data.ally_portraits, -1.0f);
    draw_team_portraits(data.enemy_portraits, 1.0f);

    if (!data.dead) {
        int agent_idx = -1;
        if (data.agent == av::sim::AgentId::jett) agent_idx = 0;
        else if (data.agent == av::sim::AgentId::neon) agent_idx = 1;
        else if (data.agent == av::sim::AgentId::chamber) agent_idx = 2;
        else if (data.agent == av::sim::AgentId::reyna) agent_idx = 3;
        else if (data.agent == av::sim::AgentId::iso) agent_idx = 4;
        else if (data.agent == av::sim::AgentId::raze) agent_idx = 5;
        else if (data.agent == av::sim::AgentId::cypher) agent_idx = 6;

        for (int i = 0; i < 4; ++i) {
            const auto& slot = data.abilities[i];
            const float slot_cx = abilities.slot_cx(i);

            if (i < 3) {
                const float separator_width = legacy_ability_layout
                    ? abilities.slot - abilities.charge_width + 2.f * scale
                    : abilities.pitch - abilities.slot;
                draw_sprite(ctx, bottom_separator_,
                            {slot_cx + abilities.slot * .5f - (legacy_ability_layout ? scale : 0.f),
                             abilities.charge_top, separator_width, scale},
                            width, height, {0.90f, 0.93f, 0.95f, 0.64f});
            }

            if (agent_idx >= 0) {
                const float icon_sz = abilities.icon_size;
                std::array<float, 4> tint{0.62f, 0.66f, 0.70f, 0.38f};
                if (slot.active || slot.primed) {
                    tint = {0.34f, 0.94f, 0.72f, 1.0f};
                } else if (slot.available && slot.charges > 0) {
                    tint = {0.96f, 0.97f, 0.98f, 0.96f};
                }
                draw_sprite(ctx, ability_icons_[agent_idx][i],
                            {slot_cx - icon_sz * 0.5f, abilities.icon_cy - icon_sz * 0.5f, icon_sz, icon_sz},
                            width, height, tint);
            }

            // The ultimate pips occupy the charge ornament in the new layout.
            const float ornament_width = legacy_ability_layout ? abilities.charge_width : abilities.slot;
            draw_sprite(ctx, charge_ornament_,
                        {slot_cx - ornament_width * .5f, abilities.charge_top,
                         ornament_width, abilities.charge_height},
                        width, height, {0.88f, 0.91f, 0.94f, slot.available ? 0.60f : 0.30f});
            if (!legacy_ability_layout && i == 3 && slot.max_charges > 1) {
                continue;
            }

            const int segs = std::clamp(i == 3 ? 1 : slot.max_charges, 1, 4);
            for (int s = 0; s < segs; ++s) {
                const bool filled = slot.available && !slot.locked &&
                                    (i == 3 ? slot.charges > 0 : s < slot.charges);
                std::array<float, 4> scol{0.62f, 0.66f, 0.70f, 0.30f};
                if (slot.active || slot.primed) {
                    scol = {0.34f, 0.94f, 0.72f, 0.96f};
                } else if (filled) {
                    scol = {0.94f, 0.96f, 0.98f, 0.92f};
                }
                draw_sprite(ctx, charge_segs_[segs - 1][s],
                            {slot_cx - abilities.charge_width * .5f, abilities.charge_top,
                             abilities.charge_width, abilities.charge_height},
                            width, height, scol);
            }
        }

        if (!data.is_melee) {
            draw_sprite(ctx, ammo_icon_,
                        {cx + 366.f * scale, readout_y - 12.f * scale,
                         24.f * scale, 24.f * scale},
                        width, height, {0.92f, 0.94f, 0.97f, 0.92f});
        }
        if (data.health || data.armor) {
            const float shield_sz = 42.f * scale;
            const std::array<float, 4> shield_rect{
                cx - 400.f * scale - shield_sz * .5f,
                readout_y - shield_sz * .5f,
                shield_sz,
                shield_sz};
            const int armor_val = data.armor.value_or(0);
            const auto type = data.armor ? data.armor_type : IngameHudData::ArmorType::none;
            const bool has_shield_sprites = armor_shield_outline_.view && armor_shield_fill_.view;
            if (has_shield_sprites) {
                std::array<float, 4> fill_col{0.925f, 0.914f, 0.886f, 0.0f};
                std::array<float, 4> stroke_col{0.925f, 0.914f, 0.886f, 0.25f};
                if (type == IngameHudData::ArmorType::heavy) {
                    if (armor_val > 0) {
                        // ArmorHUDElement_CharacterHUD_Standard: DefenderFillColor (7F2F8871) & DefenderStrokeColor (22FFC5).
                        fill_col = {0.184f, 0.533f, 0.443f, 0.50f};
                        stroke_col = {0.133f, 1.000f, 0.773f, 1.00f};
                    } else {
                        // MI_UI_Temp_FillableArmor: Destroyed_Fill_Color & Destroyed_Outline_Color.
                        fill_col = {0.925f, 0.914f, 0.886f, 0.30f};
                        stroke_col = {0.925f, 0.914f, 0.886f, 0.394f};
                    }
                } else if (type == IngameHudData::ArmorType::light) {
                    if (armor_val > 0) {
                        fill_col = {0.925f, 0.914f, 0.886f, 0.22f};
                        stroke_col = {0.925f, 0.914f, 0.886f, 0.92f};
                    } else {
                        fill_col = {0.925f, 0.914f, 0.886f, 0.30f};
                        stroke_col = {0.925f, 0.914f, 0.886f, 0.394f};
                    }
                }
                if (fill_col[3] > 0.0f) {
                    draw_sprite(ctx, armor_shield_fill_, shield_rect, width, height, fill_col);
                }
                draw_sprite(ctx, armor_shield_outline_, shield_rect, width, height, stroke_col);
            } else if (data.armor) {
                const std::array<float, 4> fallback_col =
                    type == IngameHudData::ArmorType::heavy && armor_val > 0
                        ? std::array<float, 4>{0.133f, 1.000f, 0.773f, 0.92f}
                        : std::array<float, 4>{0.94f, 0.96f, 0.98f, 0.88f};
                draw_sprite(ctx, armor_icon_,
                            {cx - 417.f * scale, readout_y - 17.f * scale,
                             34.f * scale, 34.f * scale},
                            width, height, fallback_col);
            }
        }

        // Right-edge weapon inventory column.
        for (std::size_t i = 0; i < data.weapons.size(); ++i) {
            const auto& slot = data.weapons[i];
            const auto& row = wcol.rows[i];
            const float row_alpha = (slot.equipped ? 1.0f : 0.45f) * wcol.column_alpha;
            if (weapon_ornament_.view) {
                const float orn_w = 14.f * scale;
                const float orn_h = std::max(row.icon_h, 30.f * scale);
                draw_sprite(ctx, weapon_ornament_,
                            {wcol.line_x - orn_w * .5f, row.cy - orn_h * .5f, orn_w, orn_h},
                            width, height, {1.f, 1.f, 1.f, row_alpha});
            }
            if (const auto* icon = find_weapon_icon(slot.weapon_id)) {
                const float aspect = icon->height > 0
                    ? static_cast<float>(icon->width) / static_cast<float>(icon->height)
                    : 3.66f;
                const float max_w = slot.equipped ? 150.f * scale : 104.f * scale;
                const float icon_w = std::min(max_w, row.icon_h * aspect);
                const float icon_h = icon_w / aspect;
                draw_sprite(ctx, *icon,
                            {wcol.icon_right - icon_w, row.cy - icon_h * .5f, icon_w, icon_h},
                            width, height, {1.f, 1.f, 1.f, row_alpha});
            }
        }
    }

    // 2. ImGui DrawList pass: crisp chamfered frames, pips, markers, and Bahnschrift readouts.
    auto* previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(imgui_);
    auto& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
    io.DeltaTime = 1.f / 60.f;
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();

    auto* dl = ImGui::GetForegroundDrawList();
    // screen-fx-v1: 2D ability screen effects first, so the HUD sits over them.
    if (!data.dead) {
        draw_ability_screen_fx(dl, static_cast<float>(width), static_cast<float>(height),
                               data.screen_fx);
    }
    auto* f_big = font_big_ ? font_big_ : ImGui::GetFont();
    auto* f_med = font_med_ ? font_med_ : ImGui::GetFont();
    auto* f_small = font_small_ ? font_small_ : ImGui::GetFont();
    draw_shot_error(*dl, f_small, data, static_cast<float>(width), scale);
    draw_angle_aids(*dl, data, {width * .5f, height * .5f}, scale);

    // Minimap enemy dots.
    if (has_map_) {
        const float radius_px = 135.f * scale;
        const float mm_cx = 12.f * scale + 140.f * scale;
        const float mm_cy = 40.f * scale + 140.f * scale;
        dl->AddCircle({mm_cx, mm_cy}, 140.f * scale, IM_COL32(224, 230, 234, 120), 96, 1.4f * scale);
        constexpr float view_radius_meters = 90.f;
        const float cos_y = std::cos(data.player_yaw);
        const float sin_y = std::sin(data.player_yaw);
        for (const auto& p : data.pulses) {
            const float dx = p.x - data.player_x;
            const float dz = p.z - data.player_z;
            const float right_m = dx * cos_y - dz * sin_y;
            const float fwd_m = -dx * sin_y - dz * cos_y;
            float nx = right_m / view_radius_meters;
            float ny = -fwd_m / view_radius_meters;
            const float len = std::hypot(nx, ny);
            if (len > 0.92f && len > 1e-4f) {
                nx = nx / len * 0.92f;
                ny = ny / len * 0.92f;
            }
            const ImVec2 pt(mm_cx + nx * radius_px, mm_cy + ny * radius_px);
            const float phase = std::fmod(std::max(0.f, p.age_seconds), 1.0f);
            const float fade = 1.0f - phase;
            const auto alpha = static_cast<int>(std::clamp(fade * 200.f, 0.f, 255.f));
            const ImU32 col = p.enemy ? IM_COL32(255, 70, 85, alpha) : IM_COL32(86, 232, 184, alpha);
            if (p.radius_meters > 0.f) {
                const float area_px = (p.radius_meters / view_radius_meters) * radius_px;
                dl->AddCircleFilled(pt, area_px, IM_COL32(255, 70, 85, 36), 32);
                dl->AddCircle(pt, area_px * (0.65f + 0.5f * phase), col, 32, 1.5f * scale);
            } else {
                dl->AddCircle(pt, (4.f + 12.f * phase) * scale, col, 24, 1.6f * scale);
            }
        }
        for (const auto& m : data.markers) {
            const float dx = m.x - data.player_x;
            const float dz = m.z - data.player_z;
            const float right_m = dx * cos_y - dz * sin_y;
            const float fwd_m = -dx * sin_y - dz * cos_y;
            float nx = right_m / view_radius_meters;
            float ny = -fwd_m / view_radius_meters;
            const float len = std::hypot(nx, ny);
            const bool clamped = len > 0.92f;
            if (clamped && len > 1e-4f) {
                nx = nx / len * 0.92f;
                ny = ny / len * 0.92f;
            }
            const ImVec2 pt(mm_cx + nx * radius_px, mm_cy + ny * radius_px);
            const bool numbered = m.order > 0;
            // port: app/site/next/js/OkAdunfX.js:950 (f() circular minimap bot order dots) @91eb5be
            const float r_dot = (numbered ? (clamped ? 5.8f : 6.8f) : (clamped ? 3.8f : 4.5f)) * scale;
            const ImU32 col = m.enemy ? IM_COL32(255, 70, 85, 240) : IM_COL32(86, 232, 184, 240);
            dl->AddCircleFilled(pt, r_dot + 1.2f * scale, IM_COL32(10, 12, 16, 200), 16);
            dl->AddCircleFilled(pt, r_dot, col, 16);
            if (numbered) {
                const auto label = std::format("{}", m.order);
                draw_centered_text(dl, f_small, 9.5f * scale, pt,
                                   IM_COL32(255, 255, 255, 255), label.c_str());
            }
        }
    }

    // Top-center timer and score readouts, 22/28 pt in the UMG reference.
    const float top_center_y = 42.25f * scale;
    const int total_sec = std::max(0, static_cast<int>(std::floor(data.timer_seconds)));
    const auto timer_str = std::format("{}:{:02d}", total_sec / 60, total_sec % 60);
    draw_centered_text(dl, f_med, 28.f * scale, {cx, top_center_y}, IM_COL32(250, 251, 252, 250),
                       timer_str.c_str());

    if (data.iso_duel) draw_iso_duel(dl, f_small, f_med, *data.iso_duel, cx, static_cast<float>(height), scale);
    if (data.waves) {
        const auto text = wave_hud_text(*data.waves);
        const bool done = data.waves->phase == av::sim::DrillWaves::Phase::done;
        const bool gap = data.waves->phase == av::sim::DrillWaves::Phase::gap;
        const float top = 100.f * scale, half = 70.f * scale;
        dl->AddRectFilled({cx - half, top}, {cx + half, top + 65.f * scale}, IM_COL32(9, 11, 15, 209));
        dl->AddRectFilled({cx - half, top}, {cx + half, top + 3.f * scale},
            done ? IM_COL32(93, 252, 176, 255) : gap ? IM_COL32(255, 255, 255, 128) : IM_COL32(255, 70, 85, 255));
        draw_centered_text(dl, f_small, 12.f * scale, {cx, top + 17.f * scale},
                           gap ? IM_COL32(255, 255, 255, 255) : IM_COL32(152, 161, 169, 255), text.label.c_str());
        draw_centered_text(dl, f_med, 26.f * scale, {cx, top + 43.f * scale},
                           done ? IM_COL32(93, 252, 176, 255) : IM_COL32(255, 255, 255, gap ? 179 : 255), text.value.c_str());
        if (!text.sub.empty()) draw_centered_text(dl, f_small, 11.f * scale,
            {cx, top + 76.f * scale}, IM_COL32(214, 217, 223, 255), text.sub.c_str());
    }

    if (data.show_scores) {
        const auto left_str = std::format("{}", data.left_score);
        draw_centered_text(dl, f_med, 22.f * scale, {cx - 145.0f * scale, top_center_y},
                           IM_COL32(246, 248, 250, 245), left_str.c_str());
        const auto right_str = std::format("{}", data.right_score);
        draw_centered_text(dl, f_med, 22.f * scale, {cx + 145.0f * scale, top_center_y},
                           IM_COL32(246, 248, 250, 245), right_str.c_str());
    }

    // hud-parity-v1: web al-vitals-arc. viewBox 200 with a radius-70 arc spanning
    // +-25 deg at the top, stroke 5, round caps, #ff4655, rotated by the hit yaw.
    // Its on-screen size comes from the missing web stylesheet; the radius keeps the
    // old native 91 px (1080p) until a web screenshot gives the real size.
    if (!data.dead && data.damage_arc_yaw && data.damage_arc_opacity > 0.f) {
        const ImVec2 center{static_cast<float>(width) * .5f, static_cast<float>(height) * .5f};
        const float radius = 91.f * scale;
        const float stroke = radius * 5.f / 70.f;
        constexpr float half_arc = 0.4363323f; // asin(29.6 / 70)
        const float mid = -1.5707963f + *data.damage_arc_yaw;
        const auto alpha = static_cast<int>(std::clamp(data.damage_arc_opacity, 0.f, 1.f) * 255.f);
        const ImU32 col = IM_COL32(255, 70, 85, alpha);
        // Round caps approximated by stretching the arc half a stroke at each end
        // (overlapping cap circles would show as darker spots while it fades).
        const float cap = stroke * .5f / radius;
        dl->PathArcTo(center, radius, mid - half_arc - cap, mid + half_arc + cap, 24);
        dl->PathStroke(col, 0, stroke);
    }

    if (!data.dead) {
        // Bottom readouts: health right edge, armor shield left, ammo right edge.
        if (data.health) {
            const auto hp_str = std::format("{}", std::max(0, *data.health));
            draw_right_text(dl, f_big, 36.f * scale, {cx - 320.f * scale, readout_y},
                            // Web VitalsReadout g2 = 30.
                            *data.health <= 30 ? IM_COL32(255, 86, 98, 255) : IM_COL32(246, 248, 250, 250),
                            hp_str.c_str());
        }
        if (data.health || data.armor) {
            const int armor_val = data.armor.value_or(0);
            const auto ar_str = std::format("{}", armor_val);
            const ImU32 ar_col = data.armor && armor_val > 0
                ? IM_COL32(236, 240, 244, 245)
                : IM_COL32(236, 233, 226, 110);
            draw_centered_text(dl, f_small, 14.f * scale,
                               {cx - 400.f * scale, readout_y - 2.f * scale},
                               ar_col, ar_str.c_str());
        }

        // Ability key labels and ult points.
        for (int i = 0; i < 4; ++i) {
            const auto& slot = data.abilities[i];
            const float slot_cx = abilities.slot_cx(i);

            if (i == 3 && slot.max_charges > 1) {
                const int count = std::min(slot.max_charges, 8);
                const float pip_step = 8.5f * scale;
                const float pip_x0 = slot_cx - (count - 1) * pip_step * 0.5f;
                const float pip_y = abilities.pip_cy;
                const float pr = 2.6f * scale;
                for (int p = 0; p < count; ++p) {
                    const float px = pip_x0 + p * pip_step;
                    const bool lit = slot.available && !slot.locked && p < slot.charges;
                    const ImU32 pcol = slot.active ? IM_COL32(86, 232, 184, 245)
                                     : lit ? IM_COL32(236, 242, 246, 235)
                                           : IM_COL32(120, 128, 138, 90);
                    const ImVec2 d[4] = {{px, pip_y - pr}, {px + pr, pip_y}, {px, pip_y + pr}, {px - pr, pip_y}};
                    dl->AddConvexPolyFilled(d, 4, pcol);
                }
            }

            draw_centered_text(dl, f_small, 10.f * scale,
                               {slot_cx, abilities.key_cy},
                               slot.available ? IM_COL32(230, 236, 242, 230) : IM_COL32(160, 168, 178, 120),
                               slot.key.c_str());
        }

        // Right ammo readout.
        if (data.is_melee) {
            draw_centered_text(dl, f_med, 28.f * scale,
                               {cx + 374.f * scale, readout_y},
                               IM_COL32(220, 226, 232, 210), "--");
        } else {
            const auto mag_str = std::format("{}", std::max(0, data.magazine));
            // Web AmmoReadout l2: low when the magazine is at or below a quarter.
            const int low_at = data.magazine_size > 0
                ? static_cast<int>(std::ceil(data.magazine_size * 0.25)) : 5;
            draw_right_text(dl, f_big, 36.f * scale,
                            {cx + 361.f * scale, readout_y},
                            data.magazine <= low_at ? IM_COL32(255, 198, 72, 255) : IM_COL32(246, 248, 250, 250),
                            mag_str.c_str());
            const auto res_str = std::format("{}", std::max(0, data.reserve));
            draw_right_text(dl, f_small, 16.f * scale,
                            {cx + 416.f * scale, readout_y},
                            IM_COL32(220, 226, 234, 220), res_str.c_str());
            // hud-parity-v1: web "Reloading" label + al-ammo-bar scaled by reload progress.
            if (data.reload_progress >= 0.f) {
                draw_right_text(dl, f_small, 13.f * scale,
                                {cx + 416.f * scale, readout_y - 30.f * scale},
                                IM_COL32(246, 248, 250, 235), "Reloading");
                const float bar_l = cx + 300.f * scale, bar_r = cx + 416.f * scale;
                const float bar_y = readout_y + 22.f * scale, bar_h = 3.f * scale;
                dl->AddRectFilled({bar_l, bar_y}, {bar_r, bar_y + bar_h}, IM_COL32(236, 240, 244, 60));
                dl->AddRectFilled({bar_l, bar_y},
                                  {bar_l + (bar_r - bar_l) * std::clamp(data.reload_progress, 0.f, 1.f),
                                   bar_y + bar_h},
                                  IM_COL32(246, 248, 250, 235));
            }
        }

        // Right-edge weapon inventory column text, ornament fallback, keybind and diamond.
        for (std::size_t i = 0; i < data.weapons.size(); ++i) {
            const auto& slot = data.weapons[i];
            const auto& row = wcol.rows[i];
            const float row_alpha = (slot.equipped ? 1.0f : 0.45f) * wcol.column_alpha;
            if (slot.equipped && wcol.flash > 0.f) {
                const int wash_a = static_cast<int>(36.f * wcol.flash * wcol.column_alpha);
                dl->AddRectFilled({wcol.icon_right - 154.f * scale, row.top - 2.f * scale},
                                  {wcol.right_edge, row.top + row.total_h + 2.f * scale},
                                  IM_COL32(255, 255, 255, wash_a), 2.f * scale);
            }
            if (!weapon_ornament_.view) {
                const int line_a = static_cast<int>(190.f * row_alpha);
                dl->AddLine({wcol.line_x, row.cy - row.icon_h * .45f},
                            {wcol.line_x, row.cy + row.icon_h * .45f},
                            IM_COL32(240, 244, 248, line_a), 1.5f * scale);
            }
            const auto* icon = find_weapon_icon(slot.weapon_id);
            const auto name_upper = upper_ascii(
                slot.display_name.empty() ? slot.weapon_id : slot.display_name);
            if (!icon) {
                const int text_a = static_cast<int>(235.f * row_alpha);
                draw_right_text(dl, f_med, (slot.equipped ? 16.f : 12.f) * scale,
                                {wcol.icon_right, row.cy},
                                IM_COL32(248, 250, 252, text_a), name_upper.c_str());
            }
            if (!slot.keybind.empty()) {
                const int key_a = static_cast<int>(235.f * row_alpha);
                draw_centered_text(dl, f_small, (slot.equipped ? 14.f : 12.f) * scale,
                                   {wcol.key_x, row.cy},
                                   IM_COL32(246, 248, 250, key_a), slot.keybind.c_str());
            }
            const float dr = (slot.equipped ? 4.4f : 3.0f) * scale;
            const int d_a = static_cast<int>((slot.equipped ? 230.f : 185.f) * row_alpha);
            const ImVec2 diamond[4]{
                {wcol.diamond_x, row.cy - dr},
                {wcol.diamond_x + dr, row.cy},
                {wcol.diamond_x, row.cy + dr},
                {wcol.diamond_x - dr, row.cy},
            };
            dl->AddConvexPolyFilled(diamond, 4, IM_COL32(248, 250, 252, d_a));

            if (slot.equipped) {
                const int name_a = static_cast<int>(235.f * wcol.column_alpha);
                if (icon) {
                    draw_right_text(dl, f_med, 13.f * scale,
                                    {wcol.icon_right, row.top + row.icon_h + 7.f * scale},
                                    IM_COL32(250, 252, 255, name_a), name_upper.c_str());
                }
                if (!slot.skin_name.empty()) {
                    const auto skin_upper = upper_ascii(slot.skin_name);
                    const int skin_a = static_cast<int>(170.f * wcol.column_alpha);
                    draw_right_text(dl, f_small, 10.f * scale,
                                    {wcol.icon_right, row.top + row.icon_h + 21.f * scale},
                                    IM_COL32(226, 232, 238, skin_a), skin_upper.c_str());
                }
            }
        }
    }

    if (data.buy_menu) draw_buy_menu(dl, static_cast<float>(width), static_cast<float>(height), *data.buy_menu);
    if (data.mp_pause_menu) draw_mp_pause_menu(dl, static_cast<float>(width), static_cast<float>(height), *data.mp_pause_menu);
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ImGui::SetCurrentContext(previous);
}

// ---------------------------------------------------------------------------------------------
// web-hud-v1: the web round's HUD, 1:1 from its stylesheet (team/web-hud-css.txt):
// base/next/css/MomentFinale.*.css + TrainLayer.*.css + app/theme-esports.css, and the
// minimap/chip code in OkAdunfX.js. CSS px are device px; --u = clamp(.6px, .052vw, 1.5px),
// --m = 1.29 --u. Every HUD font is Bahnschrift (theme --es-head).
// ---------------------------------------------------------------------------------------------
namespace {

// Byte length of the UTF-8 sequence at s[i] (1 for a stray byte), so letter-spaced text
// steps whole code points instead of drawing each byte as '?'.
constexpr std::size_t utf8_len(std::string_view s, std::size_t i) noexcept
{
    const auto lead = static_cast<unsigned char>(s[i]);
    const std::size_t n = lead < 0x80 ? 1
        : (lead >> 5) == 0x6 ? 2
        : (lead >> 4) == 0xE ? 3
        : (lead >> 3) == 0x1E ? 4 : 1;
    return std::min(n, s.size() - i);
}

struct WebText {
    ImDrawList* dl;
    ImFont* font;

    [[nodiscard]] float width(float size, std::string_view s, float spacing = 0.f, bool bold = false) const
    {
        if (s.empty()) return 0.f;
        auto* f = pick_font(font, size, bold);
        const float px = snap_px(f, size);
        if (spacing == 0.f) {
            const std::string t(s);
            return f->CalcTextSizeA(px, FLT_MAX, 0.f, t.c_str()).x;
        }
        float w = 0.f;
        for (std::size_t i = 0; i < s.size();) {
            const std::size_t n = utf8_len(s, i);
            const std::string one(s.substr(i, n));
            w += f->CalcTextSizeA(px, FLT_MAX, 0.f, one.c_str()).x + spacing;
            i += n;
        }
        return w - spacing;
    }
    // Top of the text box. crisp-text-v2: CSS weights >= 600 use the FreeType bold bake, text
    // draws at its bake size on whole pixels; the faux-bold second pass is only the stb fallback.
    void draw(float size, ImVec2 at, ImU32 color, std::string_view s, float spacing = 0.f,
              bool bold = false, int shadow_alpha = 0) const
    {
        auto* f = pick_font(font, size, bold);
        const float px = snap_px(f, size);
        const bool faux = bold && !has_bold_bake(font);
        const auto run = [&](ImVec2 p, ImU32 c) {
            p = {std::round(p.x), std::round(p.y)};
            if (spacing == 0.f) {
                const std::string t(s);
                dl->AddText(f, px, p, c, t.c_str());
                if (faux) dl->AddText(f, px, {p.x + 1.f, p.y}, c, t.c_str());
                return;
            }
            float x = p.x;
            for (std::size_t i = 0; i < s.size();) {
                const std::size_t n = utf8_len(s, i);
                const std::string one(s.substr(i, n));
                dl->AddText(f, px, {std::round(x), p.y}, c, one.c_str());
                if (faux) dl->AddText(f, px, {std::round(x) + 1.f, p.y}, c, one.c_str());
                x += f->CalcTextSizeA(px, FLT_MAX, 0.f, one.c_str()).x + spacing;
                i += n;
            }
        };
        if (shadow_alpha > 0) run({at.x, at.y + 1.f}, IM_COL32(0, 0, 0, shadow_alpha));
        run(at, color);
    }
    // Baseline offset from the box top for this size.
    [[nodiscard]] float ascent(float size) const { return font->Ascent * size / font->FontSize; }
};

ImU32 web_rgba(int r, int g, int b, float a)
{
    return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.f, 1.f) * 255.f + .5f));
}

ImTextureID tex_id(const Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view)
{
    return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(view.Get()));
}

struct WebMapView {
    bool centered{};
    float pu{}, pv{}, c{1.f}, s{0.f}, sx{1.f}, sy{1.f};
};

// Mirrors OkAdunfX.js v(): not centred = the whole map at 80% inside the ring (north up);
// centred = player in the middle at o0 (1.5) x zoom CSS px per metre, rotating if asked.
WebMapView web_map_view(const IngameHudData& d, double su, double ou, double sv, double ov,
                        float radius_px)
{
    WebMapView v;
    v.centered = d.web_minimap.centered;
    const float yaw = v.centered && d.web_minimap.rotates ? d.player_yaw : 0.f;
    v.c = std::cos(yaw);
    v.s = std::sin(yaw);
    if (v.centered) {
        v.pu = static_cast<float>(d.player_x * su + ou);
        v.pv = static_cast<float>(d.player_z * sv + ov);
        const double px_per_metre = 1.5 * std::clamp(d.web_minimap.zoom, 1.0, 5.0);
        v.sx = static_cast<float>(radius_px / px_per_metre * su);
        v.sy = static_cast<float>(radius_px / px_per_metre * sv);
    } else {
        v.pu = v.pv = .5f;
        v.sx = v.sy = .5f / .8f;
    }
    return v;
}

} // namespace

void IngameHud::draw_web_minimap_image(ID3D11DeviceContext* ctx, unsigned width, unsigned height,
                                       const IngameHudData& data, float left, float top, float size)
{
    if (!has_map_ || !map_srv_) return;
    const float radius = size * .5f;
    const float cx_px = left + radius, cy_px = top + radius;
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    const auto view = web_map_view(data, scale_u_, offset_u_, scale_v_, offset_v_, radius);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(ctx->Map(minimap_cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        MinimapConstants constants{};
        constants.rect = {cx_px / w * 2.f - 1.f, 1.f - cy_px / h * 2.f, radius * 2.f / w, radius * 2.f / h};
        constants.player_uv = {view.pu, view.pv, view.c, view.s};
        constants.scale_uv = {view.sx, view.sy, 1.f,
                              view.centered ? std::max(0.f, radius - 2.f) / radius : 0.f};
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        ctx->Unmap(minimap_cb_.Get(), 0);
    }
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(minimap_vs_.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, minimap_cb_.GetAddressOf());
    ctx->PSSetShader(minimap_ps_.Get(), nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, minimap_cb_.GetAddressOf());
    ctx->PSSetShaderResources(0, 1, map_srv_.GetAddressOf());
    ctx->PSSetSamplers(0, 1, minimap_sampler_.GetAddressOf());
    ctx->Draw(4, 0);
}

void IngameHud::draw_web(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* target,
                         unsigned width, unsigned height, const IngameHudData& data)
{
    const float W = static_cast<float>(width), H = static_cast<float>(height);
    const float u = std::clamp(W * .00052f, .6f, 1.5f); // --u
    const float m = 1.29f * u;                          // --m
    const float cx = W * .5f;
    const float scale = H / 1080.f; // Only for the native-only extras (shot graph, aids, waves).

    // 1. D3D pass: the minimap picture.
    ctx->OMSetRenderTargets(1, &target, nullptr);
    const D3D11_VIEWPORT vp{0.f, 0.f, W, H, 0.f, 1.f};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(raster_.Get());
    const float blend_factor[4]{};
    ctx->OMSetBlendState(blend_.Get(), blend_factor, 0xFFFFFFFFu);
    // .al-minimap: top 30px, left 16px (theme), size = minimapSize CSS px.
    const float mm_size = static_cast<float>(std::clamp(data.web_minimap.size, 140, 320));
    const float mm_left = 16.f, mm_top = 30.f;
    if (!data.blinded) draw_web_minimap_image(ctx, width, height, data, mm_left, mm_top, mm_size);

    // 2. ImGui pass.
    auto* previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(imgui_);
    auto& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(W, H);
    io.DeltaTime = 1.f / 60.f;
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    auto* dl = ImGui::GetForegroundDrawList();
    // screen-fx-v1: 2D ability screen effects first, so the HUD sits over them.
    if (!data.dead) {
        draw_ability_screen_fx(dl, W, H, data.screen_fx);
    }
    auto* f_small = font_small_ ? font_small_ : ImGui::GetFont();
    auto* f_med = font_med_ ? font_med_ : ImGui::GetFont();
    const WebText text{dl, font_web_ ? font_web_ : (font_big_ ? font_big_ : ImGui::GetFont())};

    draw_shot_error(*dl, f_small, data, W, scale);
    draw_angle_aids(*dl, data, {cx, H * .5f}, scale);

    // --- Minimap ring, player face, bot dots (OkAdunfX.js v(), p(), aim-minimap-ring).
    // The web hides the whole minimap while you are flashed (v-show !blinded).
    if (!data.blinded) {
        const float radius = mm_size * .5f;
        const ImVec2 mc{mm_left + radius, mm_top + radius};
        dl->AddCircle(mc, std::max(0.f, radius - 1.5f), web_rgba(255, 255, 255, .38f), 96, 1.f);
        if (has_map_) {
            const auto view = web_map_view(data, scale_u_, offset_u_, scale_v_, offset_v_, radius);
            const auto to_screen = [&](float x, float z) {
                const float uu = static_cast<float>(x * scale_u_ + offset_u_);
                const float vv = static_cast<float>(z * scale_v_ + offset_v_);
                const float wx = (uu - view.pu) / view.sx, wz = (vv - view.pv) / view.sy;
                const float lx = wx * view.c - wz * view.s, ly = wx * view.s + wz * view.c;
                return ImVec2{mc.x + lx * radius, mc.y + ly * radius};
            };
            const float clamp_r = (radius - 2.f) * .92f;
            const auto clamp_dot = [&](ImVec2 p, bool& clamped) {
                clamped = false;
                if (!view.centered) return p;
                const float dx = p.x - mc.x, dy = p.y - mc.y, len = std::hypot(dx, dy);
                if (len > clamp_r && len > 1e-4f) {
                    clamped = true;
                    return ImVec2{mc.x + dx / len * clamp_r, mc.y + dy / len * clamp_r};
                }
                return p;
            };
            // Player: dark disc + agent face, 1.3px ring #d9f8f4, #85eee8 facing tick.
            const ImVec2 me = to_screen(data.player_x, data.player_z);
            const ImVec2 ahead = to_screen(data.player_x - std::sin(data.player_yaw) * 5.f,
                                           data.player_z - std::cos(data.player_yaw) * 5.f);
            const float facing = std::atan2(ahead.x - me.x, -(ahead.y - me.y));
            constexpr float face_r = 8.1f; // max(6, min(9, 9 * .9))
            const float fc = std::cos(facing), fs = std::sin(facing);
            const auto rot = [&](float x, float y) { return ImVec2{me.x + x * fc - y * fs, me.y + x * fs + y * fc}; };
            if (data.web_minimap.vision_cones) {
                const float cone_r = (view.centered ? 38.f : 36.f) * (mm_size / 190.f);
                const float aim_angle = facing - std::numbers::pi_v<float> * 0.5f;
                dl->PathLineTo(me);
                dl->PathArcTo(me, cone_r,
                              aim_angle - std::numbers::pi_v<float> * 0.1f,
                              aim_angle + std::numbers::pi_v<float> * 0.1f, 16);
                dl->PathFillConvex(web_rgba(129, 237, 224, .16f));
            }
            dl->AddTriangleFilled(rot(0.f, -face_r - 5.f), rot(3.3f, -face_r - 1.f), rot(-3.3f, -face_r - 1.f),
                                  IM_COL32(0x85, 0xee, 0xe8, 255));
            dl->AddCircleFilled(me, face_r, IM_COL32(0x17, 0x32, 0x3a, 255), 24);
            // OkAdunfX.js aimFace(): jett-head.png for Jett, /local/loading/faces/<agent>.png else.
            const int face_index = data.agent == av::sim::AgentId::neon ? 1
                : data.agent == av::sim::AgentId::chamber ? 2
                : data.agent == av::sim::AgentId::reyna ? 3
                : data.agent == av::sim::AgentId::iso ? 4
                : data.agent == av::sim::AgentId::raze ? 5
                : data.agent == av::sim::AgentId::cypher ? 6
                : data.agent == av::sim::AgentId::smonk ? 7 : 0;
            const Sprite* face = &minimap_faces_[static_cast<std::size_t>(face_index)];
            if (av::sim::is_no_kit_agent(data.agent) && data.agent != av::sim::AgentId::smonk) {
                if (const auto* custom_face = face_for_look(av::sim::agent_name(data.agent))) {
                    face = custom_face;
                }
            }
            const auto kind = portrait_for_agent(data.agent == av::sim::AgentId::none
                                                     ? av::sim::AgentId::jett : data.agent);
            const std::size_t p_idx = static_cast<std::size_t>(std::max(1, static_cast<int>(kind)) - 1);
            if (!face->view && p_idx < portraits_.size() && portraits_[p_idx].view) face = &portraits_[p_idx];
            if (face->view) {
                dl->AddImageRounded(tex_id(face->view), {me.x - face_r, me.y - face_r},
                                    {me.x + face_r, me.y + face_r}, {0, 0}, {1, 1},
                                    IM_COL32_WHITE, face_r);
            }
            dl->AddCircle(me, face_r, IM_COL32(0xd9, 0xf8, 0xf4, 255), 24, 1.3f);

            for (const auto& p : data.pulses) {
                bool clamped = false;
                const ImVec2 pt = clamp_dot(to_screen(p.x, p.z), clamped);
                const float phase = std::fmod(std::max(0.f, p.age_seconds), 1.0f);
                const auto alpha = static_cast<int>(std::clamp((1.f - phase) * 200.f, 0.f, 255.f));
                const ImU32 col = p.enemy ? IM_COL32(255, 70, 85, alpha) : IM_COL32(86, 232, 184, alpha);
                dl->AddCircle(pt, 4.f + 12.f * phase, col, 24, 1.6f);
            }
            for (const auto& mk : data.markers) {
                bool clamped = false;
                const ImVec2 pt = clamp_dot(to_screen(mk.x, mk.z), clamped);
                const bool numbered = mk.order > 0;
                // port: app/site/next/js/OkAdunfX.js:950 (f() circular minimap bot order dots) @91eb5be
                const float r_dot = numbered ? (clamped ? 5.8f : 6.8f) : (clamped ? 3.8f : 4.5f);
                const ImU32 col = mk.enemy ? IM_COL32(255, 70, 85, 240) : IM_COL32(86, 232, 184, 240);
                dl->AddCircleFilled(pt, r_dot + 1.2f, IM_COL32(10, 12, 16, 200), 16);
                dl->AddCircleFilled(pt, r_dot, col, 16);
                if (numbered) {
                    const auto label = std::format("{}", mk.order);
                    draw_centered_text(dl, f_small, 9.5f, pt, IM_COL32(255, 255, 255, 255), label.c_str());
                }
            }
            // Match bombsite labels (A / B / C) + Dropped / Planted Spike marker directly on minimap
            if (data.match.active && !data.match.is_mp && (data.match.mode == 0 || data.match.mode == 3)) {
                const auto draw_mm_site = [&](const av::sim::Vec3& sp_pos, const char* letter) {
                    const ImVec2 p = to_screen(static_cast<float>(sp_pos.x), static_cast<float>(sp_pos.z));
                    const float dx = p.x - mc.x, dy = p.y - mc.y;
                    if (std::hypot(dx, dy) <= radius * 0.94f) {
                        draw_centered_text(dl, f_med, 12.f, p, IM_COL32(255, 232, 130, 225), letter);
                    }
                };
                draw_mm_site(data.match.site_a, "A");
                draw_mm_site(data.match.site_b, "B");
                if (data.match.has_site_c) draw_mm_site(data.match.site_c, "C");

                if (data.match.spike_planted || data.match.spike_dropped) {
                    bool clamped = false;
                    const ImVec2 sp_pt = clamp_dot(
                        to_screen(static_cast<float>(data.match.spike_pos.x),
                                  static_cast<float>(data.match.spike_pos.z)), clamped);
                    if (data.match.spike_planted) {
                        const float ph = std::fmod(static_cast<float>(ImGui::GetTime()) * 1.8f, 1.0f);
                        dl->AddCircle(sp_pt, 5.f + 10.f * ph,
                                      IM_COL32(255, 70, 85, static_cast<int>((1.f - ph) * 230.f)), 24, 1.8f);
                        dl->AddQuadFilled({sp_pt.x, sp_pt.y - 5.5f}, {sp_pt.x + 5.5f, sp_pt.y},
                                          {sp_pt.x, sp_pt.y + 5.5f}, {sp_pt.x - 5.5f, sp_pt.y},
                                          IM_COL32(255, 68, 78, 255));
                        dl->AddQuad({sp_pt.x, sp_pt.y - 5.5f}, {sp_pt.x + 5.5f, sp_pt.y},
                                    {sp_pt.x, sp_pt.y + 5.5f}, {sp_pt.x - 5.5f, sp_pt.y},
                                    IM_COL32(255, 255, 255, 220), 1.0f);
                    } else {
                        dl->AddQuadFilled({sp_pt.x, sp_pt.y - 5.f}, {sp_pt.x + 5.f, sp_pt.y},
                                          {sp_pt.x, sp_pt.y + 5.f}, {sp_pt.x - 5.f, sp_pt.y},
                                          IM_COL32(255, 212, 65, 255));
                    }
                }
            }
        }
    }

    // --- Arena hint cleanly anchored at bottom-left below health/shield rail.
    if (!data.arena_tag.empty()) {
        constexpr float tag_px = 10.5f;
        const std::string tag = upper_ascii(data.arena_tag);
        text.draw(tag_px, {28.f, H - 18.f - tag_px}, web_rgba(255, 255, 255, .56f), tag,
                  tag_px * .10f, true, 120);
    }

    // --- Rope prompt (player-ropes-v1): centred under the crosshair, dark pill.
    if (!data.rope_hint.empty()) {
        constexpr float px = 13.f;
        const float w = text.width(px, data.rope_hint);
        const ImVec2 at{std::floor((W - w) * .5f), std::floor(H * .5f + 64.f)};
        dl->AddRectFilled({at.x - 12.f, at.y - 7.f}, {at.x + w + 12.f, at.y + px + 7.f},
                          web_rgba(0, 0, 0, .55f), 4.f);
        text.draw(px, at, web_rgba(255, 255, 255, .92f), data.rope_hint, 0.f, true, 120);
    }

    // --- Replay bar (replay-controls-v1, esports theme): .al-hud-chip panel (rgba(9,11,15,.82), 3px
    // --es-red top, square), slanted (--es-slant) REPLAY tag / buttons / speed chips, uppercase muted
    // labels, bold white values. Layout from ReplayBarLayout (also the click test).
    if (data.replay) {
        const auto& rp = *data.replay;
        const auto lay = ReplayBarLayout::at(W, H);
        const ImU32 red = IM_COL32(0xff, 0x46, 0x55, 255), red_wash = IM_COL32(0xff, 0x46, 0x55, 36);
        const ImU32 raised = IM_COL32(0x17, 0x1b, 0x23, 235), line = IM_COL32(0x27, 0x2d, 0x39, 255);
        const ImU32 muted = IM_COL32(0x9a, 0xa1, 0xae, 255), dim = IM_COL32(0x6b, 0x72, 0x80, 255);
        const ImU32 soft = IM_COL32(0xd6, 0xd9, 0xdf, 255), gold = IM_COL32(0xff, 0xd2, 0x3f, 255);
        const auto slant = [&](const float* b, float off, ImU32 fill, ImU32 edge) {
            const ImVec2 a{b[0] + off, b[1]}, c{b[2], b[1]}, d{b[2] - off, b[3]}, e{b[0], b[3]};
            if (fill) dl->AddQuadFilled(a, c, d, e, fill);
            if (edge) dl->AddQuad(a, c, d, e, edge, 1.f);
        };
        const auto clock = [](float s) {
            const int t = std::max(0, static_cast<int>(s));
            return std::format("{}:{:02d}", t / 60, t % 60);
        };
        constexpr float label_px = 10.f, label_sp = label_px * .06f;
        // Panel.
        dl->AddRectFilled({lay.panel[0], lay.panel[1]}, {lay.panel[2], lay.panel[3]}, web_rgba(9, 11, 15, .82f));
        dl->AddRectFilled({lay.panel[0], lay.panel[1]}, {lay.panel[2], lay.panel[1] + 3.f}, red);
        // Top row: slanted REPLAY tag, WATCHING + player, speed chips.
        constexpr float tag_px = 12.f;
        const std::string tag = rp.paused ? "REPLAY  \xc2\xb7  PAUSED" : "REPLAY";
        const float tag_w = text.width(tag_px, tag, tag_px * .1f, true);
        const float x0 = lay.play_box[0];
        const float tag_box[4]{x0, lay.top_y - 2.f, x0 + tag_w + 26.f, lay.top_y + 20.f};
        slant(tag_box, 6.f, red, 0);
        text.draw(tag_px, {x0 + 13.f, lay.top_y + 3.f}, IM_COL32_WHITE, tag, tag_px * .1f, true);
        float nx = tag_box[2] + 14.f;
        text.draw(label_px, {nx, lay.top_y + 5.f}, muted, "WATCHING", label_sp);
        nx += text.width(label_px, "WATCHING", label_sp) + 8.f;
        if (!rp.name.empty()) text.draw(14.f, {nx, lay.top_y + 2.f}, IM_COL32_WHITE, rp.name, 0.f, true);
        {
            const float lx = lay.speed_box[0][0] - text.width(label_px, "SPEED", label_sp) - 10.f;
            text.draw(label_px, {lx, lay.top_y + 5.f}, muted, "SPEED", label_sp);
        }
        for (int i = 0; i < 5; ++i) {
            const auto* b = lay.speed_box[i];
            const float sp = ReplayBarLayout::speeds[static_cast<std::size_t>(i)];
            const bool on = std::abs(sp - rp.speed) < 1e-3f, hot = rp.hover == ReplayBarLayout::speed0 + i;
            slant(b, 5.f, on ? red : hot ? red_wash : raised, on ? 0 : hot ? red : line);
            const std::string label = sp == .25f ? "0.25X" : sp == .5f ? "0.5X" : std::format("{}X", static_cast<int>(sp));
            const float lw = text.width(11.f, label, 0.f, true);
            text.draw(11.f, {std::floor((b[0] + b[2] - lw) * .5f), b[1] + 5.f}, on || hot ? IM_COL32_WHITE : soft,
                      label, 0.f, true);
        }
        // Play / pause: slanted, red outline; red fill on hover.
        {
            const auto* b = lay.play_box;
            const bool hot = rp.hover == ReplayBarLayout::play;
            slant(b, 5.f, hot ? red : red_wash, red);
            const float cx = (b[0] + b[2]) * .5f, cy = (b[1] + b[3]) * .5f;
            if (rp.paused) {
                dl->AddTriangleFilled({cx - 4.f, cy - 6.f}, {cx - 4.f, cy + 6.f}, {cx + 6.f, cy}, IM_COL32_WHITE);
            } else {
                dl->AddRectFilled({cx - 5.f, cy - 6.f}, {cx - 2.f, cy + 6.f}, IM_COL32_WHITE);
                dl->AddRectFilled({cx + 2.f, cy - 6.f}, {cx + 5.f, cy + 6.f}, IM_COL32_WHITE);
            }
        }
        // Timeline: square track (--es-line), red progress, gold kill ticks, a red playhead bar.
        const float lx0 = lay.line_x0, lx1 = lay.line_x1, ly = lay.line_y, lw = lx1 - lx0;
        const float done = rp.duration > 0 ? std::clamp(rp.seconds / rp.duration, 0.f, 1.f) : 0.f;
        const bool line_hot = rp.hover == ReplayBarLayout::timeline || rp.scrub;
        const float th = line_hot ? 3.f : 2.f;
        dl->AddRectFilled({lx0, ly - th}, {lx1, ly + th}, line);
        dl->AddRectFilled({lx0, ly - th}, {lx0 + lw * done, ly + th}, red);
        for (const float k : rp.kills) {
            if (rp.duration <= 0) break;
            const float x = std::floor(lx0 + lw * std::clamp(k / rp.duration, 0.f, 1.f));
            dl->AddRectFilled({x - 1.f, ly - 6.f}, {x + 1.f, ly + 6.f}, gold);
        }
        {
            const float px = std::floor(lx0 + lw * done);
            dl->AddRectFilled({px - 2.f, ly - 9.f}, {px + 2.f, ly + 9.f}, IM_COL32_WHITE);
            dl->AddRectFilled({px - 2.f, ly - 9.f}, {px + 2.f, ly - 6.f}, red);
        }
        if (rp.scrub && rp.duration > 0) {
            const float sx = std::floor(lx0 + lw * std::clamp(*rp.scrub / rp.duration, 0.f, 1.f));
            dl->AddRectFilled({sx - 1.f, ly - 9.f}, {sx + 1.f, ly + 9.f}, soft);
            const std::string at = clock(*rp.scrub);
            const float aw = text.width(12.f, at, 0.f, true);
            const ImVec2 b0{sx - aw * .5f - 9.f, ly - 38.f}, b1{sx + aw * .5f + 9.f, ly - 15.f};
            dl->AddRectFilled(b0, b1, web_rgba(9, 11, 15, .92f));
            dl->AddRectFilled(b0, {b1.x, b0.y + 2.f}, red);
            text.draw(12.f, {std::floor(sx - aw * .5f), ly - 33.f}, IM_COL32_WHITE, at, 0.f, true);
        }
        // Time: bold value, muted total.
        {
            const std::string now = clock(rp.seconds), total = " / " + clock(rp.duration);
            const float tx = lx1 + 16.f;
            text.draw(15.f, {tx, ly - 9.f}, IM_COL32_WHITE, now, 0.f, true);
            text.draw(12.f, {tx + text.width(15.f, now, 0.f, true) + 2.f, ly - 6.f}, muted, total);
        }
        // Key hints: uppercase, dim, spaced.
        const std::string keys = "SPACE PAUSE   \xc2\xb7   LEFT / RIGHT 5 S   \xc2\xb7   UP / DOWN SPEED   \xc2\xb7   0-9 JUMP   \xc2\xb7   CLICK OR DRAG THE BAR   \xc2\xb7   ESC MENU";
        const float keys_w = text.width(label_px, keys, label_sp);
        text.draw(label_px, {std::floor((W - keys_w) * .5f), lay.keys_y + 2.f}, dim, keys, label_sp);
    }

    // --- Top chips (.al-hud-top / .al-hud-chip + theme): Score | Time | Hit rate.
    if (data.web_chips) {
        const auto& ch = *data.web_chips;
        const int secs = std::max(0, static_cast<int>(std::ceil(data.timer_seconds - 1e-6)));
        const std::string time = std::format("{}:{:02d}", secs / 60, secs % 60);
        std::array<std::pair<std::string, std::string>, 3> chips;
        if (ch.tracking) {
            chips = {{{"COVERAGE", std::format("{}%", ch.coverage)}, {"TIME", time},
                      {"SMOOTHNESS", std::format("{}%", ch.smoothness)}}};
        } else {
            chips = {{{"SCORE", std::format("{}", ch.score)}, {"TIME", time},
                      {"HIT RATE", ch.shots > 0
                           ? std::format("{}%", static_cast<int>(std::lround(100.0 * double(ch.hits) / double(ch.shots))))
                           : std::string("\xe2\x80\x94")}}};
        }
        constexpr float label_px = 10.f;          // readability "enhanced" (default) = 10px
        constexpr float label_lh = label_px * 1.2f;
        constexpr float value_px = 26.f * 1.15f;  // 26px x theme 1.15em
        const float label_sp = label_px * .06f;
        std::array<float, 3> widths{};
        float total = 0.f;
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const float content = std::max(text.width(label_px, chips[i].first, label_sp),
                                           text.width(value_px, chips[i].second));
            widths[i] = std::max(112.f, content + 28.f);
            total += widths[i] + (i ? 2.f : 0.f);
        }
        const float top = 24.f;
        const float chip_h = 3.f + 9.f + label_lh + 3.f + value_px * 1.05f + 10.f;
        float x = cx - total * .5f;
        for (std::size_t i = 0; i < chips.size(); ++i) {
            dl->AddRectFilled({x, top}, {x + widths[i], top + chip_h}, web_rgba(9, 11, 15, .82f));
            dl->AddRectFilled({x, top}, {x + widths[i], top + 3.f}, IM_COL32(0xff, 0x46, 0x55, 255));
            text.draw(label_px, {x + 14.f, top + 3.f + 9.f}, IM_COL32(0x9a, 0xa1, 0xae, 255),
                      chips[i].first, label_sp);
            text.draw(value_px, {x + 14.f, top + 3.f + 9.f + label_lh + 3.f + value_px * .025f},
                      IM_COL32_WHITE, chips[i].second, 0.f, true);
            x += widths[i] + 2.f;
        }
    }

    if (data.chat.open || !data.chat.messages.empty() || !data.chat.mute_notice.empty()) {
        const float cx0 = 18.f * u;
        const float cw = 370.f * u;
        const float line_h = 20.f * u;
        const float input_h = 28.f * u;
        const float bottom_y = H - 118.f * u;
        const float input_y0 = bottom_y - input_h;
        float cur_y = data.chat.open ? (input_y0 - 6.f * u) : bottom_y;

        if (!data.chat.mute_notice.empty()) {
            const float mw = std::min(cw, text.width(11.5f * u, data.chat.mute_notice) + 18.f * u);
            dl->AddRectFilled({cx0, cur_y - line_h}, {cx0 + mw, cur_y}, web_rgba(88, 22, 32, .90f), 3.f);
            dl->AddRect({cx0, cur_y - line_h}, {cx0 + mw, cur_y}, IM_COL32(255, 76, 92, 220), 3.f);
            text.draw(11.5f * u, {cx0 + 8.f * u, cur_y - line_h + 4.f * u},
                      IM_COL32(255, 190, 196, 255), data.chat.mute_notice, 0.f, true);
            cur_y -= line_h + 3.f * u;
        }

        const int show_n = std::min<int>(static_cast<int>(data.chat.messages.size()), 7);
        if (show_n > 0) {
            const float list_h = static_cast<float>(show_n) * line_h + 8.f * u;
            const float list_y0 = cur_y - list_h;
            const float bg_a = data.chat.open ? 0.78f : 0.42f;
            dl->AddRectFilled({cx0, list_y0}, {cx0 + cw, cur_y}, web_rgba(10, 14, 22, bg_a), 4.f);
            float my = cur_y - 4.f * u - line_h;
            for (int i = static_cast<int>(data.chat.messages.size()) - 1;
                 i >= static_cast<int>(data.chat.messages.size()) - show_n; --i) {
                const auto& m = data.chat.messages[static_cast<std::size_t>(i)];
                const float alpha = data.chat.open ? 1.f : std::clamp(m.alpha, 0.f, 1.f);
                const std::uint8_t a8 = static_cast<std::uint8_t>(std::lround(alpha * 255.f));
                const ImU32 scol = m.is_system ? IM_COL32(255, 196, 86, a8)
                    : m.is_self ? IM_COL32(88, 228, 206, a8)
                    : IM_COL32(138, 198, 255, a8);
                const ImU32 tcol = IM_COL32(240, 244, 250, a8);
                const std::string prefix = m.is_system ? std::string("[SYS] ") : (m.sender + ": ");
                text.draw(12.f * u, {cx0 + 8.f * u, my + 4.f * u}, scol, prefix, 0.f, true);
                const float pw = text.width(12.f * u, prefix, 0.f, true);
                text.draw(12.f * u, {cx0 + 8.f * u + pw, my + 4.f * u}, tcol, m.text, 0.f, true);
                my -= line_h;
            }
        }

        if (data.chat.open) {
            dl->AddRectFilled({cx0, input_y0}, {cx0 + cw, bottom_y}, web_rgba(12, 18, 28, .92f), 4.f);
            dl->AddRect({cx0, input_y0}, {cx0 + cw, bottom_y}, IM_COL32(79, 214, 195, 225), 4.f, 0, 1.3f);
            const std::string tag = "[ALL] ";
            text.draw(12.f * u, {cx0 + 8.f * u, input_y0 + 7.f * u}, IM_COL32(79, 214, 195, 255), tag, 0.f, true);
            const float tw = text.width(12.f * u, tag, 0.f, true);
            const bool blink = std::fmod(static_cast<float>(ImGui::GetTime()), 0.9f) < 0.45f;
            const std::string shown = data.chat.input.empty()
                ? (blink ? std::string("Type message..._") : std::string("Type message..."))
                : (data.chat.input + (blink ? "|" : ""));
            text.draw(12.f * u, {cx0 + 8.f * u + tw, input_y0 + 7.f * u},
                      data.chat.input.empty() ? IM_COL32(150, 162, 178, 190) : IM_COL32_WHITE, shown, 0.f, true);
        }
    }

    if (data.hurt_vignette > 0.005f) {
        const float hv = std::clamp(data.hurt_vignette, 0.f, 1.f);
        const ImU32 edge = web_rgba(0xff, 0x12, 0x1e, hv * 0.62f);
        const ImU32 wash = web_rgba(0xdc, 0x0a, 0x18, hv * 0.19f);
        const float pad = std::min(W, H) * 0.18f;
        dl->AddRectFilled({0, 0}, {W, H}, wash);
        dl->AddRectFilledMultiColor({0, 0}, {W, pad}, edge, edge, 0, 0);
        dl->AddRectFilledMultiColor({0, H - pad}, {W, H}, 0, 0, edge, edge);
        dl->AddRectFilledMultiColor({0, 0}, {pad, H}, edge, 0, 0, edge);
        dl->AddRectFilledMultiColor({W - pad, 0}, {W, H}, 0, edge, edge, 0);
    }

    // --- Valorant-Style Match Header (Portraits + Score + Clock) + Top-Right Kill Feed + TAB Scoreboard ---
    if (data.match.active) {
        const auto& mh = data.match;
        static constexpr std::array<const char*, 10> kRankAbbr{
            "OFF", "IRN", "BRZ", "SLV", "GLD", "PLT", "DIA", "ASC", "IMM", "RAD"
        };
        const ImU32 teal = IM_COL32(0x4f, 0xd6, 0xc3, 255);
        const ImU32 crimson = IM_COL32(0xff, 0x46, 0x55, 255);
        const ImU32 gold = IM_COL32(0xf5, 0xe0, 0x76, 255);
        const ImU32 plate_bg = web_rgba(12, 16, 24, .84f);
        const float top_y = 14.f * u;
        float bar_h = 44.f * u;
        const bool use_val_portraits = !mh.is_mp && !mh.is_idm && (mh.mode == 0 || mh.mode == 3) && !mh.roster.empty();

        if (use_val_portraits) {
            std::vector<const av::sim::BotMatchParticipant*> allies, enemies;
            for (const auto& p : mh.roster) {
                if (p.team == 0) allies.push_back(&p);
                else enemies.push_back(&p);
            }
            bar_h = 42.f * u;
            const float mid_w = 82.f * u;
            const float score_w = 48.f * u;
            const float gap_w = 4.f * u;
            const float slot_w = (allies.size() <= 5 && enemies.size() <= 5) ? 38.f * u : 31.f * u;
            const float slot_gap = 2.5f * u;
            const float l_slots_w = static_cast<float>(allies.size()) * slot_w
                + std::max(0, static_cast<int>(allies.size()) - 1) * slot_gap;
            const float r_slots_w = static_cast<float>(enemies.size()) * slot_w
                + std::max(0, static_cast<int>(enemies.size()) - 1) * slot_gap;
            const float x_mid0 = cx - mid_w * .5f;
            const float x_mid1 = cx + mid_w * .5f;
            const float x_lscore0 = x_mid0 - gap_w - score_w;
            const float x_rscore1 = x_mid1 + gap_w + score_w;
            const float x_lslot_end = x_lscore0 - gap_w;
            const float x_lslot_start = x_lslot_end - l_slots_w;
            const float x_rslot_start = x_rscore1 + gap_w;

            // Frosted left & right score chips + center clock box (Photo 3 silhouette)
            dl->AddRectFilled({x_lscore0, top_y}, {x_mid0 - gap_w, top_y + bar_h}, web_rgba(32, 92, 82, .72f), 2.f);
            dl->AddRectFilled({x_lscore0, top_y}, {x_mid0 - gap_w, top_y + 2.5f * u}, teal);
            dl->AddRectFilled({x_mid1 + gap_w, top_y}, {x_rscore1, top_y + bar_h}, web_rgba(128, 34, 44, .74f), 2.f);
            dl->AddRectFilled({x_mid1 + gap_w, top_y}, {x_rscore1, top_y + 2.5f * u}, crimson);
            dl->AddRectFilled({x_mid0, top_y}, {x_mid1, top_y + bar_h}, web_rgba(220, 228, 240, .20f), 3.f);
            dl->AddRectFilled({x_mid0 + 1.f, top_y + 1.f}, {x_mid1 - 1.f, top_y + bar_h - 1.f}, web_rgba(14, 18, 26, .74f), 3.f);
            dl->AddRect({x_mid0, top_y}, {x_mid1, top_y + bar_h},
                        mh.spike_planted ? crimson : web_rgba(255, 255, 255, .36f), 3.f, 0, 1.3f * u);

            const auto ls = std::format("{}", mh.ally_score);
            const auto rs = std::format("{}", mh.enemy_score);
            text.draw(27.f * u, {x_lscore0 + (score_w - text.width(27.f * u, ls)) * .5f, top_y + 7.f * u},
                      IM_COL32_WHITE, ls, 0.f, true, 170);
            text.draw(27.f * u, {x_mid1 + gap_w + (score_w - text.width(27.f * u, rs)) * .5f, top_y + 7.f * u},
                      IM_COL32_WHITE, rs, 0.f, true, 170);

            const auto draw_portrait_strip = [&](const std::vector<const av::sim::BotMatchParticipant*>& list,
                                                 float start_x, bool is_ally) {
                for (std::size_t idx = 0; idx < list.size(); ++idx) {
                    const auto* p = list[idx];
                    const float px0 = start_x + static_cast<float>(idx) * (slot_w + slot_gap);
                    const float px1 = px0 + slot_w;
                    const float py0 = top_y;
                    const float py1 = top_y + bar_h;
                    const ImU32 base_bg = p->alive
                        ? (is_ally ? web_rgba(44, 126, 114, .76f) : web_rgba(144, 42, 52, .76f))
                        : web_rgba(18, 22, 28, .66f);
                    dl->AddRectFilled({px0, py0}, {px1, py1}, base_bg, 2.f);
                    const bool ult_ready = p->ultMax > 0 && p->ultPoints >= p->ultMax;
                    if (p->alive && ult_ready) {
                        dl->AddRectFilledMultiColor({px0, py0}, {px1, py0 + 18.f * u},
                                                    web_rgba(245, 224, 118, .48f), web_rgba(245, 224, 118, .48f),
                                                    0, 0);
                        dl->AddRectFilled({px0, py0}, {px1, py0 + 2.f * u}, gold);
                    }
                    if (const Sprite* fsp = face_for_look(p->look)) {
                        const float pad = 2.f * u;
                        const ImU32 tint = p->alive ? (p->isLocal ? IM_COL32_WHITE : IM_COL32(238, 242, 248, 248))
                                                    : IM_COL32(120, 124, 134, 110);
                        dl->AddImage(tex_id(fsp->view), {px0 + pad, py0 + pad},
                                     {px1 - pad, py1 - pad}, {0, 0}, {1, 1}, tint);
                    }
                    if (!p->alive) {
                        const ImU32 xcol = IM_COL32(190, 200, 214, 150);
                        dl->AddLine({px0 + 8.f * u, py0 + 9.f * u}, {px1 - 8.f * u, py1 - 9.f * u}, xcol, 1.5f * u);
                        dl->AddLine({px1 - 8.f * u, py0 + 9.f * u}, {px0 + 8.f * u, py1 - 9.f * u}, xcol, 1.5f * u);
                    }
                    if (p->isLocal) {
                        dl->AddRect({px0, py0}, {px1, py1}, IM_COL32(246, 248, 252, 215), 2.f, 0, 1.4f * u);
                    }
                    // Bottom ult charge pill underneath portrait
                    const float pill_y0 = py1 + 4.f * u;
                    const float pill_y1 = pill_y0 + 5.f * u;
                    const float pill_pad = 4.f * u;
                    dl->AddRectFilled({px0 + pill_pad, pill_y0}, {px1 - pill_pad, pill_y1},
                                      ult_ready ? IM_COL32(236, 248, 244, 245) : web_rgba(32, 38, 48, .72f), 2.5f * u);
                    if (!ult_ready && p->ultMax > 0 && p->ultPoints > 0) {
                        const float frac = std::clamp(static_cast<float>(p->ultPoints) / static_cast<float>(p->ultMax), 0.f, 1.f);
                        dl->AddRectFilled({px0 + pill_pad, pill_y0},
                                          {px0 + pill_pad + ((slot_w - 2.f * pill_pad) * frac), pill_y1},
                                          is_ally ? web_rgba(120, 224, 206, .85f) : web_rgba(220, 110, 120, .82f), 2.5f * u);
                    }
                }
            };
            draw_portrait_strip(allies, x_lslot_start, true);
            draw_portrait_strip(enemies, x_rslot_start, false);
        } else {
            const float center_w = mh.is_mp ? 132.f * u : 108.f * u;
            const float wing_w = mh.is_mp ? 168.f * u : 148.f * u;
            const float x_mid0 = cx - center_w * .5f;
            const float x_mid1 = cx + center_w * .5f;
            const float x_left0 = x_mid0 - 3.f * u - wing_w;
            const float x_right1 = x_mid1 + 3.f * u + wing_w;

            dl->AddRectFilled({x_left0, top_y}, {x_mid0 - 3.f * u, top_y + bar_h}, plate_bg);
            dl->AddRectFilled({x_left0, top_y}, {x_mid0 - 3.f * u, top_y + 2.5f * u}, teal);
            dl->AddRectFilled({x_mid1 + 3.f * u, top_y}, {x_right1, top_y + bar_h}, plate_bg);
            dl->AddRectFilled({x_mid1 + 3.f * u, top_y}, {x_right1, top_y + 2.5f * u}, crimson);
            dl->AddRectFilled({x_mid0, top_y}, {x_mid1, top_y + bar_h}, web_rgba(8, 11, 18, .92f));
            dl->AddRect({x_mid0, top_y}, {x_mid1, top_y + bar_h},
                        mh.spike_planted ? crimson : web_rgba(255, 255, 255, .24f), 0.f, 0, 1.2f * u);

            const std::string l_label = mh.is_mp
                ? (mh.my_name.empty() ? std::string("YOU") : upper_ascii(mh.my_name))
                : (mh.mode == 2 ? std::string("KILLS") : std::string("YOU"));
            const std::string r_label = mh.is_mp
                ? (mh.peer_name.empty() ? std::string("PEER") : upper_ascii(mh.peer_name))
                : (mh.mode == 2 ? std::string("DEATHS") : std::string("ATTACKERS"));

            text.draw(10.f * u, {x_left0 + 12.f * u, top_y + 6.f * u}, teal, l_label, 1.0f * u, true, 120);
            const auto l_score = std::format("{}", mh.ally_score);
            text.draw(26.f * u, {x_mid0 - 16.f * u - text.width(26.f * u, l_score), top_y + 9.f * u},
                      IM_COL32_WHITE, l_score, 0.f, true, 160);
            const float r_lw = text.width(10.f * u, r_label, 1.0f * u);
            text.draw(10.f * u, {x_right1 - 12.f * u - r_lw, top_y + 6.f * u}, crimson, r_label, 1.0f * u, true, 120);
            const auto r_score = std::format("{}", mh.enemy_score);
            text.draw(26.f * u, {x_mid1 + 16.f * u, top_y + 9.f * u},
                      IM_COL32_WHITE, r_score, 0.f, true, 160);
        }

        if (mh.spike_planted) {
            const float ph = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 7.5f);
            const ImU32 glow = IM_COL32(255, static_cast<int>(65 + 90 * ph), 75, 255);
            const float dy = top_y + 13.f * u;
            dl->AddQuadFilled({cx, dy - 7.f * u}, {cx + 7.f * u, dy},
                              {cx, dy + 7.f * u}, {cx - 7.f * u, dy}, glow);
            const auto stxt = std::format("{:.1f}s", std::max(0.0, mh.spike_timer));
            const float sw = text.width(15.5f * u, stxt);
            text.draw(15.5f * u, {cx - sw * .5f, top_y + 22.f * u}, glow, stxt, 0.f, true, 160);
        } else if (mh.is_mp) {
            const std::string ctxt = mh.mp_connected
                ? std::format("{:.0f} MS", mh.rtt_ms) : std::string("WAIT");
            const float cw = text.width(16.f * u, ctxt);
            text.draw(16.f * u, {cx - cw * .5f, top_y + 14.f * u},
                      mh.mp_connected ? IM_COL32_WHITE : IM_COL32(255, 210, 95, 255), ctxt, 0.f, true);
        } else {
            const int secs = std::max(0, static_cast<int>(std::ceil(data.timer_seconds - 1e-6)));
            const std::string ttxt = std::format("{}:{:02d}", secs / 60, secs % 60);
            const float tw = text.width(23.f * u, ttxt);
            text.draw(23.f * u, {cx - tw * .5f, top_y + 9.f * u}, IM_COL32_WHITE, ttxt, 0.f, true, 160);
        }

        // Compact sub-tag directly beneath center header (when not using full portrait strip or for IDM/Rank context)
        const char* r_abbr = kRankAbbr[std::clamp(mh.is_mp ? mh.my_rank_tier : mh.rank_index, 0, 9)];
        if (mh.is_mp || mh.mode == 1 || mh.mode == 2 || mh.spike_planted) {
            const std::string sub = mh.is_mp
                ? (mh.is_idm
                    ? std::format("INFINITE DM  ·  {}/{} PLAYERS  ·  0 BOTS  ·  [{}]",
                                  std::clamp(mh.idm_players, 1, mh.idm_max_players), mh.idm_max_players, r_abbr)
                    : std::format("ONLINE  ·  [{}]", r_abbr))
                : (mh.mode == 2
                    ? std::format("FFA DEATHMATCH  ·  ALIVE {}  ·  [{}]", mh.enemies_alive + 1, r_abbr)
                    : (mh.mode == 1 ? std::format("ROAMING DM  ·  [{}]", r_abbr)
                                    : std::format("SPIKE PLANTED  ·  SITE {}", mh.active_site)));
            const float sub_w = text.width(10.5f * u, sub, 0.9f * u);
            const float sub_y = top_y + bar_h + (use_val_portraits ? 12.f * u : 3.f * u);
            dl->AddRectFilled({cx - sub_w * .5f - 10.f * u, sub_y},
                              {cx + sub_w * .5f + 10.f * u, sub_y + 18.f * u},
                              web_rgba(8, 11, 18, .76f));
            text.draw(10.5f * u, {cx - sub_w * .5f, sub_y + 3.f * u},
                      web_rgba(232, 236, 244, .88f), sub, 0.9f * u, true, 100);
        }

        // Tactical Center Banner (Valorant BUY PHASE / ROUND WON / ROUND LOST / PLANTING style like Screenshot 4)
        const auto draw_val_banner = [&](const std::string& eyebrow, const std::string& title,
                                         const std::string& footer, ImU32 bg_tint, ImU32 bar_tint, ImU32 title_col) {
            const float bw = 360.f * u;
            const float bh = 114.f * u;
            const float bx0 = cx - bw * .5f;
            const float by0 = H * 0.145f;
            const float bx1 = cx + bw * .5f;
            const float by1 = by0 + bh;
            dl->AddRectFilled({bx0, by0}, {bx1, by1}, bg_tint);
            dl->AddRect({bx0, by0}, {bx1, by1}, web_rgba(255, 255, 255, .28f), 0.f, 0, 1.f);
            // Crisp Valorant 4 corner L-brackets
            const float br = 9.f * u, bt = 2.f * u;
            const ImU32 bcol = IM_COL32(255, 255, 255, 230);
            dl->AddLine({bx0, by0}, {bx0 + br, by0}, bcol, bt);
            dl->AddLine({bx0, by0}, {bx0, by0 + br}, bcol, bt);
            dl->AddLine({bx1, by0}, {bx1 - br, by0}, bcol, bt);
            dl->AddLine({bx1, by0}, {bx1, by0 + br}, bcol, bt);
            dl->AddLine({bx0, by1}, {bx0 + br, by1}, bcol, bt);
            dl->AddLine({bx0, by1}, {bx0, by1 - br}, bcol, bt);
            dl->AddLine({bx1, by1}, {bx1 - br, by1}, bcol, bt);
            dl->AddLine({bx1, by1}, {bx1, by1 - br}, bcol, bt);

            const float ew = text.width(12.f * u, eyebrow, 2.0f * u);
            text.draw(12.f * u, {cx - ew * .5f, by0 + 11.f * u}, web_rgba(235, 240, 250, .88f), eyebrow, 2.0f * u, true, 120);

            const float tw = text.width(42.f * u, title, 1.5f * u);
            text.draw(42.f * u, {cx - tw * .5f, by0 + 29.f * u}, title_col, title, 1.5f * u, true, 180);

            const float fy0 = by1 - 28.f * u;
            dl->AddRectFilled({bx0 + 1.f, fy0}, {bx1 - 1.f, by1 - 1.f}, bar_tint);
            const float fw = text.width(12.5f * u, footer, 1.6f * u);
            text.draw(12.5f * u, {cx - fw * .5f, fy0 + 7.f * u}, IM_COL32(246, 248, 252, 245), footer, 1.6f * u, true, 120);
        };

        if (mh.is_mp && mh.local_dead) {
            draw_val_banner(
                "ELIMINATED",
                "RESPAWNING",
                std::format("BACK IN {:.1f} SECONDS", std::max(0.0, mh.respawn_remaining)),
                web_rgba(68, 22, 32, .80f), web_rgba(24, 10, 14, .82f), IM_COL32(255, 118, 132, 255));
        } else if (!mh.is_mp && mh.spectating) {
            const bool ended = (mh.round_phase == 2 || mh.round_phase == 3);
            const std::string title = ended
                ? (mh.round_phase == 2 ? "ROUND WON" : "ROUND ENDED")
                : "SPECTATING";
            const std::string spec = mh.spectating_name.empty() ? std::string("ALLY") : upper_ascii(mh.spectating_name);
            const std::string footer = ended
                ? std::format("SPECTATING {} ({} HP)  ·  NEXT IN {:.1f}S", spec, mh.spectating_hp, std::max(0.0, mh.round_end_remaining))
                : std::format("SPECTATING {} ({} HP)  ·  [LMB / SPACE] NEXT", spec, mh.spectating_hp);
            draw_val_banner(
                std::format("ROUND {}  //  ELIMINATED", mh.round_number),
                title,
                footer,
                ended ? web_rgba(88, 24, 34, .80f) : web_rgba(22, 42, 68, .78f),
                web_rgba(10, 14, 22, .84f),
                ended ? IM_COL32(255, 118, 132, 255) : IM_COL32(125, 220, 255, 255));
        } else if (mh.is_mp && mh.spawn_protect_remaining > 0.0) {
            const std::string sp_txt = std::format("SPAWN PROTECTION  ·  {:.1f}S INVULNERABLE",
                                                   std::max(0.0, mh.spawn_protect_remaining));
            const float sp_w = text.width(12.5f * u, sp_txt, 1.3f * u);
            const float sp_y = top_y + bar_h + 28.f * u;
            dl->AddRectFilled({cx - sp_w * .5f - 16.f * u, sp_y},
                              {cx + sp_w * .5f + 16.f * u, sp_y + 26.f * u},
                              web_rgba(12, 46, 56, .88f));
            dl->AddRect({cx - sp_w * .5f - 16.f * u, sp_y},
                        {cx + sp_w * .5f + 16.f * u, sp_y + 26.f * u},
                        teal, 0.f, 0, 1.2f * u);
            text.draw(12.5f * u, {cx - sp_w * .5f, sp_y + 6.f * u}, teal, sp_txt, 1.3f * u, true, 120);
        } else if (!mh.is_mp && (mh.round_phase == 2 || mh.round_phase == 3)) {
            const bool won = mh.round_phase == 2;
            const std::string title = mh.match_over
                ? (mh.match_winner == 1 ? "MATCH VICTORY" : "MATCH DEFEAT")
                : (won ? "ROUND WON" : "ROUND LOST");
            draw_val_banner(
                std::format("ROUND {}  //  {}", mh.round_number, won ? "DEFENDERS" : "ATTACKERS"),
                title,
                std::format("NEXT ROUND IN {:.1f}S", std::max(0.0, mh.round_end_remaining)),
                won ? web_rgba(24, 82, 74, .80f) : web_rgba(88, 24, 34, .80f),
                web_rgba(12, 16, 24, .78f),
                won ? IM_COL32(130, 255, 220, 255) : IM_COL32(255, 118, 132, 255));
        } else if (!mh.is_mp && mh.buy_banner_remaining > 0.0 && !mh.spike_planted) {
            draw_val_banner(
                std::format("ROUND {}  //  DEFENDERS", mh.round_number),
                "BUY PHASE",
                std::format("PRESS [{}] TO BUY", upper_ascii(mh.buy_key)),
                web_rgba(76, 86, 120, .74f),
                web_rgba(32, 38, 56, .76f),
                IM_COL32(246, 246, 244, 255));
        } else if (!mh.is_mp && mh.planting) {
            const std::string ptxt = std::format("BOT PLANTING SPIKE AT SITE {}  ·  {:.0f}%",
                                                 mh.active_site, std::clamp(mh.plant_progress, 0.0, 1.0) * 100.0);
            const float pw = text.width(13.f * u, ptxt, 1.2f * u);
            const float py = top_y + bar_h + 28.f * u;
            dl->AddRectFilled({cx - pw * .5f - 14.f * u, py}, {cx + pw * .5f + 14.f * u, py + 26.f * u},
                              web_rgba(46, 24, 8, .86f));
            dl->AddRect({cx - pw * .5f - 14.f * u, py}, {cx + pw * .5f + 14.f * u, py + 26.f * u},
                        IM_COL32(255, 192, 68, 220));
            text.draw(13.f * u, {cx - pw * .5f, py + 6.f * u}, IM_COL32(255, 208, 92, 255), ptxt, 1.2f * u, true);
        }

        // Top-Right Valorant Kill Feed Banners (latest 5 kills)
        if (!mh.kill_feed.empty()) {
            const float kf_right = W - 18.f * u;
            float kf_y = 66.f * u;
            const int total_kf = static_cast<int>(mh.kill_feed.size());
            const int start_idx = std::max(0, total_kf - 5);
            for (int idx = total_kf - 1; idx >= start_idx; --idx) {
                const auto& kf = mh.kill_feed[static_cast<std::size_t>(idx)];
                const float row_h = 28.f * u;
                const float face_s = 22.f * u;
                const float kn_w = text.width(12.f * u, kf.killerName);
                const float vn_w = text.width(12.f * u, kf.victimName);
                const float mid_icon_w = 56.f * u;
                const float row_w = std::max(210.f * u, face_s + kn_w + mid_icon_w + vn_w + face_s + 36.f * u);
                const float rx0 = kf_right - row_w;
                const float rx1 = kf_right;
                const float mid_x = rx0 + face_s + kn_w + 18.f * u + mid_icon_w * .5f;
                const ImU32 kcol_l = kf.killerTeam == 0 ? web_rgba(38, 126, 114, .84f) : web_rgba(148, 38, 50, .84f);
                const ImU32 kcol_m = web_rgba(18, 22, 30, .78f);
                const ImU32 vcol_r = kf.victimTeam == 0 ? web_rgba(38, 126, 114, .84f) : web_rgba(148, 38, 50, .84f);
                dl->AddRectFilledMultiColor({rx0, kf_y}, {mid_x, kf_y + row_h}, kcol_l, kcol_m, kcol_m, kcol_l);
                dl->AddRectFilledMultiColor({mid_x, kf_y}, {rx1, kf_y + row_h}, kcol_m, vcol_r, vcol_r, kcol_m);
                dl->AddRectFilled({rx0, kf_y}, {rx0 + 2.5f * u, kf_y + row_h}, kf.killerTeam == 0 ? teal : crimson);
                dl->AddRectFilled({rx1 - 2.5f * u, kf_y}, {rx1, kf_y + row_h}, kf.victimTeam == 0 ? teal : crimson);
                dl->AddRect({rx0, kf_y}, {rx1, kf_y + row_h}, web_rgba(255, 255, 255, .14f));

                if (const Sprite* fsp = face_for_look(kf.killerLook)) {
                    dl->AddImage(tex_id(fsp->view), {rx0 + 4.f * u, kf_y + 3.f * u},
                                 {rx0 + 4.f * u + face_s, kf_y + 3.f * u + face_s});
                }
                text.draw(12.f * u, {rx0 + face_s + 10.f * u, kf_y + 8.f * u}, IM_COL32_WHITE, kf.killerName, 0.f, true, 120);

                // Weapon silhouette + Headshot icon in center
                const float icon_h = 15.f * u;
                if (const auto wit = weapon_icons_.find(kf.weaponId); wit != weapon_icons_.end() && wit->second.view && wit->second.height > 0) {
                    const float aspect = static_cast<float>(wit->second.width) / static_cast<float>(wit->second.height);
                    const float icon_w = std::min(38.f * u, icon_h * aspect);
                    const float ix = mid_x - (kf.headshot ? 8.f * u : 0.f) - icon_w * .5f;
                    const float iy = kf_y + (row_h - icon_h) * .5f;
                    dl->AddImage(tex_id(wit->second.view), {ix, iy}, {ix + icon_w, iy + icon_h},
                                 {1, 0}, {0, 1}, IM_COL32_WHITE);
                } else {
                    const std::string wn = upper_ascii(kf.weaponId);
                    text.draw(9.5f * u, {mid_x - text.width(9.5f * u, wn) * .5f, kf_y + 9.f * u},
                              IM_COL32(225, 230, 240, 235), wn);
                }
                if (kf.headshot) {
                    const float hx = mid_x + 17.f * u, hy = kf_y + row_h * .5f;
                    dl->AddCircle(ImVec2{hx, hy}, 5.5f * u, IM_COL32(255, 206, 86, 255), 14, 1.5f * u);
                    dl->AddCircleFilled(ImVec2{hx, hy}, 2.2f * u, IM_COL32(255, 76, 86, 255), 10);
                }

                if (const Sprite* vsp = face_for_look(kf.victimLook)) {
                    dl->AddImage(tex_id(vsp->view), {rx1 - 4.f * u - face_s, kf_y + 3.f * u},
                                 {rx1 - 4.f * u, kf_y + 3.f * u + face_s});
                }
                text.draw(12.f * u, {rx1 - 10.f * u - face_s - vn_w, kf_y + 8.f * u},
                          IM_COL32(246, 236, 238, 255), kf.victimName, 0.f, true, 120);
                kf_y += row_h + 4.f * u;
            }
        }

        // TAB Hold Scoreboard (Valorant Translucent Green vs Red + Round Timeline + Weapon Silhouette)
        if (mh.show_scoreboard && !mh.roster.empty()) {
            std::vector<const av::sim::BotMatchParticipant*> sb_allies, sb_enemies;
            for (const auto& p : mh.roster) {
                if (p.team == 0) sb_allies.push_back(&p);
                else sb_enemies.push_back(&p);
            }
            const auto sort_kda = [](const av::sim::BotMatchParticipant* a, const av::sim::BotMatchParticipant* b) {
                if (a->kills != b->kills) return a->kills > b->kills;
                return a->deaths < b->deaths;
            };
            std::sort(sb_allies.begin(), sb_allies.end(), sort_kda);
            std::sort(sb_enemies.begin(), sb_enemies.end(), sort_kda);

            const float sb_w = 790.f * u;
            const float row_h = 34.f * u;
            const float div_h = 44.f * u;
            const float hdr_h = 26.f * u;
            const float total_h = hdr_h + static_cast<float>(sb_allies.size()) * row_h + div_h
                + static_cast<float>(sb_enemies.size()) * row_h + 26.f * u;
            const float sx0 = cx - sb_w * .5f;
            const float sy0 = std::max(84.f * u, (H - total_h) * .5f);
            dl->AddRectFilled({sx0 - 2.f, sy0 - 2.f}, {sx0 + sb_w + 2.f, sy0 + total_h + 2.f},
                              web_rgba(8, 12, 18, .72f), 4.f);

            const float c_name = sx0 + 48.f * u;
            const float c_ult  = sx0 + 275.f * u;
            const float c_k    = sx0 + 388.f * u;
            const float c_d    = sx0 + 422.f * u;
            const float c_a    = sx0 + 456.f * u;
            const float c_wep  = sx0 + 535.f * u;
            const float c_cred = sx0 + 640.f * u;
            const float c_ping = sx0 + 735.f * u;

            const ImU32 hdr_col = IM_COL32(214, 224, 236, 200);
            text.draw(10.5f * u, {c_name, sy0 + 7.f * u}, hdr_col, "NAME", 1.1f * u);
            text.draw(10.5f * u, {c_ult,  sy0 + 7.f * u}, hdr_col, "ULT", 1.1f * u);
            text.draw(10.5f * u, {c_k - 10.f * u, sy0 + 7.f * u}, hdr_col, "K", 1.1f * u);
            text.draw(10.5f * u, {c_d - 10.f * u, sy0 + 7.f * u}, hdr_col, "D", 1.1f * u);
            text.draw(10.5f * u, {c_a - 10.f * u, sy0 + 7.f * u}, hdr_col, "A", 1.1f * u);
            text.draw(10.5f * u, {c_wep - 18.f * u, sy0 + 7.f * u}, hdr_col, "WEAPON", 1.1f * u);
            text.draw(10.5f * u, {c_cred - 12.f * u, sy0 + 7.f * u}, hdr_col, "CREDS", 1.1f * u);
            text.draw(10.5f * u, {c_ping - 12.f * u, sy0 + 7.f * u}, hdr_col, "PING", 1.1f * u);

            float ry = sy0 + hdr_h;
            const auto draw_sb_row = [&](const av::sim::BotMatchParticipant& p, bool ally) {
                const ImU32 row_bg = p.isLocal
                    ? (ally ? web_rgba(52, 134, 114, .88f) : web_rgba(148, 48, 58, .88f))
                    : (ally ? web_rgba(28, 88, 76, p.alive ? .80f : .56f)
                            : web_rgba(108, 34, 44, p.alive ? .80f : .56f));
                dl->AddRectFilled({sx0, ry}, {sx0 + sb_w, ry + row_h - 1.5f * u}, row_bg);
                if (p.isLocal) {
                    dl->AddRect({sx0, ry}, {sx0 + sb_w, ry + row_h - 1.5f * u}, gold, 0.f, 0, 1.3f * u);
                }
                if (const Sprite* fsp = face_for_look(p.look)) {
                    const ImU32 ftint = p.alive ? IM_COL32_WHITE : IM_COL32(150, 155, 165, 130);
                    dl->AddImage(tex_id(fsp->view), {sx0 + 10.f * u, ry + 4.f * u},
                                 {sx0 + 36.f * u, ry + row_h - 5.5f * u}, {0, 0}, {1, 1}, ftint);
                }
                const ImU32 txt_col = p.alive ? IM_COL32_WHITE : IM_COL32(180, 188, 198, 165);
                text.draw(13.f * u, {c_name, ry + 10.f * u}, p.isLocal ? gold : txt_col, p.name, 0.f, true, 120);

                const bool uready = p.ultMax > 0 && p.ultPoints >= p.ultMax;
                const std::string utxt = uready ? "READY" : std::format("{} / {}", p.ultPoints, p.ultMax);
                text.draw(12.f * u, {c_ult - 4.f * u, ry + 10.5f * u}, uready ? gold : txt_col, utxt, 0.6f * u, true);

                const auto ks = std::format("{}", p.kills);
                const auto ds = std::format("{}", p.deaths);
                const auto as = std::format("{}", p.assists);
                text.draw(13.f * u, {c_k - text.width(13.f * u, ks) * .5f - 6.f * u, ry + 10.f * u}, txt_col, ks, 0.f, true);
                text.draw(13.f * u, {c_d - text.width(13.f * u, ds) * .5f - 6.f * u, ry + 10.f * u}, txt_col, ds, 0.f, true);
                text.draw(13.f * u, {c_a - text.width(13.f * u, as) * .5f - 6.f * u, ry + 10.f * u}, txt_col, as, 0.f, true);

                if (const auto wit = weapon_icons_.find(p.weapon); wit != weapon_icons_.end() && wit->second.view && wit->second.height > 0) {
                    const float ih = 18.f * u;
                    const float iw = std::min(56.f * u, ih * static_cast<float>(wit->second.width) / static_cast<float>(wit->second.height));
                    dl->AddImage(tex_id(wit->second.view), {c_wep - iw * .5f, ry + (row_h - ih) * .5f - 1.f},
                                 {c_wep + iw * .5f, ry + (row_h + ih) * .5f - 1.f},
                                 {0, 0}, {1, 1}, p.isLocal ? IM_COL32(236, 255, 160, 255) : txt_col);
                } else {
                    const std::string wn = upper_ascii(p.weapon);
                    text.draw(11.f * u, {c_wep - text.width(11.f * u, wn) * .5f, ry + 11.f * u}, txt_col, wn);
                }

                const std::string cr = std::format("$ {}", p.credits);
                text.draw(12.f * u, {c_cred - 12.f * u, ry + 10.5f * u}, txt_col, cr, 0.f, true);
                const std::string pg = std::format("{}", p.pingMs);
                text.draw(12.f * u, {c_ping - text.width(12.f * u, pg) * .5f, ry + 10.5f * u}, txt_col, pg, 0.f, true);
                ry += row_h;
            };

            for (const auto* p : sb_allies) draw_sb_row(*p, true);

            // Middle Round History Strip (Photo 2 DEF / ATK + Round markers)
            dl->AddRectFilled({sx0, ry}, {sx0 + sb_w, ry + div_h}, web_rgba(16, 20, 28, .92f));
            text.draw(11.5f * u, {sx0 + 14.f * u, ry + 7.f * u}, teal, std::format("DEF   {}", mh.ally_score), 1.f * u, true);
            text.draw(11.5f * u, {sx0 + 14.f * u, ry + 24.f * u}, crimson, std::format("ATK   {}", mh.enemy_score), 1.f * u, true);
            const float tl_x0 = sx0 + 108.f * u;
            const float tl_step = 44.f * u;
            const int show_r = std::max(9, static_cast<int>(mh.round_history.size()));
            for (int r = 0; r < show_r && tl_x0 + r * tl_step < sx0 + sb_w - 28.f * u; ++r) {
                const float rx_mid = tl_x0 + r * tl_step + 12.f * u;
                if (r < static_cast<int>(mh.round_history.size())) {
                    const auto& rh = mh.round_history[static_cast<std::size_t>(r)];
                    const bool win = (rh.winner == 1);
                    const float cy_r = win ? (ry + 12.f * u) : (ry + 30.f * u);
                    const ImU32 rc = win ? teal : crimson;
                    dl->AddQuadFilled({rx_mid, cy_r - 5.f * u}, {rx_mid + 5.f * u, cy_r},
                                      {rx_mid, cy_r + 5.f * u}, {rx_mid - 5.f * u, cy_r}, rc);
                } else {
                    dl->AddCircleFilled({rx_mid, ry + 12.f * u}, 1.8f * u, web_rgba(255, 255, 255, .28f));
                    dl->AddCircleFilled({rx_mid, ry + 30.f * u}, 1.8f * u, web_rgba(255, 255, 255, .28f));
                }
            }
            ry += div_h;

            for (const auto* p : sb_enemies) draw_sb_row(*p, false);
            dl->AddRectFilled({sx0, ry}, {sx0 + sb_w, ry + 26.f * u}, web_rgba(12, 16, 22, .92f));
            const std::string hint = "[ TAB ]  SCOREBOARD   ·   [ B ]  BUY   ·   BLUPBLUP";
            text.draw(10.5f * u, {cx - text.width(10.5f * u, hint, 1.f * u) * .5f, ry + 7.f * u},
                      web_rgba(216, 224, 236, .82f), hint, 1.f * u, true);
        }

        // Defuse progress / prompt cleanly above bottom ability bar
        if (!mh.is_mp && (mh.defusing || mh.can_defuse)) {
            const float bw2 = 270.f * u, bh2 = 28.f * u;
            const float bx2 = cx - bw2 * .5f, by2 = H * 0.69f;
            dl->AddRectFilled({bx2, by2}, {bx2 + bw2, by2 + bh2}, web_rgba(10, 14, 22, .88f));
            if (mh.defusing) {
                const float frac = static_cast<float>(std::clamp(mh.defuse_progress, 0.0, 1.0));
                dl->AddRectFilled({bx2 + 2.f, by2 + 2.f},
                                  {bx2 + 2.f + (bw2 - 4.f) * frac, by2 + bh2 - 2.f},
                                  IM_COL32(79, 214, 195, 235));
                const std::string dtxt = std::format("DEFUSING SPIKE  {:.0f}%", frac * 100.f);
                const float dw = text.width(12.5f * u, dtxt, 1.0f * u);
                text.draw(12.5f * u, {cx - dw * .5f, by2 + 7.f * u}, IM_COL32_WHITE, dtxt, 1.0f * u, true);
            } else {
                const std::string dtxt = std::format("HOLD [{}] TO DEFUSE SPIKE", mh.defuse_key);
                const float dw = text.width(12.5f * u, dtxt, 1.0f * u);
                text.draw(12.5f * u, {cx - dw * .5f, by2 + 7.f * u}, teal, dtxt, 1.0f * u, true);
            }
            dl->AddRect({bx2, by2}, {bx2 + bw2, by2 + bh2}, teal);
        }
    }

    if (data.iso_duel) draw_iso_duel(dl, f_small, f_med, *data.iso_duel, cx, H, u);
    // --- Waves panel (native wave-hud port, unchanged).
    if (data.waves) {
        const auto wt = wave_hud_text(*data.waves);
        const bool done = data.waves->phase == av::sim::DrillWaves::Phase::done;
        const bool gap = data.waves->phase == av::sim::DrillWaves::Phase::gap;
        const float top = 100.f * scale, half = 70.f * scale;
        dl->AddRectFilled({cx - half, top}, {cx + half, top + 65.f * scale}, IM_COL32(9, 11, 15, 209));
        dl->AddRectFilled({cx - half, top}, {cx + half, top + 3.f * scale},
            done ? IM_COL32(93, 252, 176, 255) : gap ? IM_COL32(255, 255, 255, 128) : IM_COL32(255, 70, 85, 255));
        draw_centered_text(dl, f_small, 12.f * scale, {cx, top + 17.f * scale},
                           gap ? IM_COL32(255, 255, 255, 255) : IM_COL32(152, 161, 169, 255), wt.label.c_str());
        draw_centered_text(dl, f_med, 26.f * scale, {cx, top + 43.f * scale},
                           done ? IM_COL32(93, 252, 176, 255) : IM_COL32(255, 255, 255, gap ? 179 : 255), wt.value.c_str());
        if (!wt.sub.empty()) draw_centered_text(dl, f_small, 11.f * scale,
            {cx, top + 76.f * scale}, IM_COL32(214, 217, 223, 255), wt.sub.c_str());
    }

    if (!data.dead) {
        // --- Damage arc (.al-vitals-arc): min(46vmin, 520px) box at screen centre, viewBox 200,
        // radius-70 arc spanning +-25 deg, stroke 5, #ff4655, rotated by the hit yaw.
        if (data.damage_arc_yaw && data.damage_arc_opacity > 0.f) {
            const float box = std::min(.46f * std::min(W, H), 520.f);
            const float radius = box * .35f, stroke = box * .025f;
            constexpr float half_arc = 0.4363323f; // asin(29.6 / 70)
            const float cap = stroke * .5f / radius; // round caps
            const float mid = -1.5707963f + *data.damage_arc_yaw;
            dl->PathArcTo({cx, H * .5f}, radius, mid - half_arc - cap, mid + half_arc + cap, 32);
            dl->PathStroke(web_rgba(0xff, 0x46, 0x55, data.damage_arc_opacity), 0, stroke);
        }

        const float panel_bottom = H - 16.f * m;
        const float panel_top = panel_bottom - 70.f * m;
        const ImU32 rail_col = web_rgba(255, 255, 255, .72f);
        const auto rail = [&](float left, std::initializer_list<ImVec2> pts) {
            std::vector<ImVec2> out;
            for (const auto& p : pts) out.push_back({left + p.x * m, panel_top + p.y * m});
            dl->AddPolyline(out.data(), static_cast<int>(out.size()), web_rgba(0, 0, 0, .35f), 0, 1.5f * m + 2.f);
            dl->AddPolyline(out.data(), static_cast<int>(out.size()), rail_col, 0, 1.5f * m);
        };

        // --- Vitals (.al-vit-panel), shown across all modes matching the ammo panel.
        if (data.health) {
            const float left = cx - 306.f * m;
            rail(left, {{0, 64}, {136, 64}, {160, 40}, {196, 40}});
            // Shield (.al-vit-shield): bottom 15, left 4, 30x34, path Qi, stroke 1.6.
            const int armor_val = std::max(0, data.armor.value_or(0));
            const bool empty = armor_val == 0;
            const float sx = left + 4.f * m, sy = panel_bottom - 15.f * m - 34.f * m;
            const auto P = [&](float x, float y) { return ImVec2{sx + x * m, sy + y * m}; };
            dl->PathLineTo(P(15, 1.5f));
            dl->PathLineTo(P(28, 6));
            dl->PathLineTo(P(28, 16));
            dl->PathBezierCubicCurveTo(P(28, 23.4f), P(22.6f, 29.2f), P(15, 32.5f));
            dl->PathBezierCubicCurveTo(P(7.4f, 29.2f), P(2, 23.4f), P(2, 16));
            dl->PathLineTo(P(2, 6));
            dl->PathStroke(empty ? web_rgba(255, 255, 255, .32f) : IM_COL32(0x4c, 0xc9, 0xf0, 220),
                           ImDrawFlags_Closed, 1.6f * m);
            const auto armor_str = std::format("{}", armor_val);
            const float armor_px = 14.f * m;
            const float aw = text.width(armor_px, armor_str);
            text.draw(armor_px, {sx + 15.f * m - aw * .5f, sy + 17.f * m + 1.5f * m - armor_px * .5f},
                      empty ? web_rgba(255, 255, 255, .45f) : IM_COL32(0xe6, 0xf7, 0xff, 240),
                      armor_str, 0.f, true, 150);
            // HP (.al-vit-hp): bottom 9, left 44, 46px/600, warn #ff6b77 at <= 30 or just hit.
            const int hp = std::max(0, *data.health);
            const bool dismiss_on = (data.agent == av::sim::AgentId::reyna && data.abilities[2].active);
            const float hp_px = 46.f * m;
            const bool warn = hp <= 30 || data.hit_flash;
            const ImU32 hp_col = dismiss_on ? IM_COL32(0xc7, 0x7d, 0xff, 255)
                : warn ? IM_COL32(0xff, 0x6b, 0x77, 255)
                : IM_COL32(0xf6, 0xf6, 0xf4, 255);
            text.draw(hp_px, {left + 44.f * m, panel_bottom - 9.f * m - hp_px},
                      hp_col, std::format("{}", hp), 0.f, true, 166);
            // Slim integrated HP bar along the bottom vitals rail matching Valorant/HUD styling.
            const float bar_x0 = left + 44.f * m;
            const float bar_x1 = left + 132.f * m;
            const float bar_y = panel_bottom - 9.f * m;
            const float bar_h = 3.2f * m;
            const float hp_frac = std::clamp(static_cast<float>(hp) / 100.f, 0.f, 1.f);
            const ImU32 fill_col = dismiss_on ? IM_COL32(0xc7, 0x7d, 0xff, 245)
                : hp > 60 ? IM_COL32(0x38, 0xbd, 0xf8, 240)
                : hp > 30 ? IM_COL32(0xf5, 0x9e, 0x0b, 245)
                : IM_COL32(0xff, 0x46, 0x55, 255);
            dl->AddRectFilled({bar_x0, bar_y}, {bar_x1, bar_y + bar_h}, web_rgba(255, 255, 255, .18f), 1.5f * m);
            if (hp_frac > 0.f) {
                dl->AddRectFilled({bar_x0, bar_y}, {bar_x0 + (bar_x1 - bar_x0) * hp_frac, bar_y + bar_h}, fill_col, 1.5f * m);
            }
        }

        // --- Ammo (.al-ammo), hidden for the knife (is-gone).
        if (!data.is_melee) {
            const float left = cx + 110.f * m;
            rail(left, {{0, 40}, {36, 40}, {60, 64}, {196, 64}});
            const bool reloading = data.reload_progress >= 0.f;
            const float row_a = reloading ? .45f : 1.f;
            const int low_at = data.magazine_size > 0
                ? static_cast<int>(std::ceil(data.magazine_size * .25)) : 0;
            const bool low = data.magazine_size > 0 && data.magazine <= low_at;
            const float mag_px = 46.f * m, res_px = 19.f * m;
            const float row_bottom = panel_bottom - 9.f * m;
            const float mag_top = row_bottom - mag_px;
            const float baseline = mag_top + text.ascent(mag_px);
            const auto mag_str = std::format("{}", std::max(0, data.magazine));
            float x = left + 68.f * m;
            text.draw(mag_px, {x, mag_top},
                      low ? web_rgba(0xff, 0x6b, 0x77, row_a) : web_rgba(0xf6, 0xf6, 0xf4, row_a),
                      mag_str, 0.f, true, static_cast<int>(166 * row_a));
            x += text.width(mag_px, mag_str) + 7.f * m;
            // Three bullet pips, 3x14, pointed tops, lifted 3px off the baseline.
            const float pip_bottom = baseline - 3.f * m;
            for (int i = 0; i < 3; ++i) {
                const float px = x + static_cast<float>(i) * 5.f * m;
                const float pw = 3.f * m, ph = 14.f * m, top = pip_bottom - ph;
                const ImVec2 pip[5]{{px + pw * .5f, top}, {px + pw, top + ph * .22f}, {px + pw, pip_bottom},
                                    {px, pip_bottom}, {px, top + ph * .22f}};
                dl->AddConvexPolyFilled(pip, 5, web_rgba(255, 255, 255, .78f * row_a));
            }
            x += 13.f * m + 7.f * m;
            text.draw(res_px, {x, baseline - text.ascent(res_px)}, web_rgba(255, 255, 255, .82f * row_a),
                      std::format("{}", std::max(0, data.reserve)), 0.f, true, static_cast<int>(153 * row_a));
            if (reloading) {
                // .al-ammo-reload-txt: bottom 58, left 68, 12px/500, opacity .9.
                const float t_px = 12.f * m;
                text.draw(t_px, {left + 68.f * m, panel_bottom - 58.f * m - t_px},
                          web_rgba(255, 255, 255, .9f), "Reloading", 0.f, false, 178);
                // .al-ammo-bar: top 63, left 60, 136x2, white with a soft glow, scaleX(progress).
                const float bl = left + 60.f * m, bt = panel_top + 63.f * m;
                const float bw = 136.f * m * std::clamp(data.reload_progress, 0.f, 1.f);
                dl->AddRectFilled({bl - 1.f, bt - 2.f}, {bl + bw + 1.f, bt + 2.f * m + 2.f}, web_rgba(255, 255, 255, .18f));
                dl->AddRectFilled({bl, bt}, {bl + bw, bt + 2.f * m}, IM_COL32_WHITE);
            }
        }

        // --- Weapon slots (.al-slots): right 30, bottom 330, rows 46 tall, gap 6.
        if (!data.weapons.empty()) {
            const float right = W - 30.f * m;
            const float row_h = 46.f * m, row_gap = 6.f * m;
            const auto n = static_cast<float>(data.weapons.size());
            float y = H - 330.f * m - (n * row_h + (n - 1.f) * row_gap);
            const ImU32 teal = IM_COL32(0x4f, 0xd6, 0xc3, 255);
            // Web order top to bottom: primary, secondary, knife (data is knife first).
            for (auto it = data.weapons.rbegin(); it != data.weapons.rend(); ++it) {
                const auto& w = *it;
                const bool on = w.equipped;
                const bool knife = w.weapon_id == "melee";
                const Sprite* icon = nullptr;
                if (const auto f = weapon_icons_.find(w.weapon_id); f != weapon_icons_.end() && f->second.view) icon = &f->second;
                else if (w.weapon_id == "headhunter") { if (const auto g = weapon_icons_.find("sheriff"); g != weapon_icons_.end()) icon = &g->second; }
                else if (w.weapon_id == "tourdeforce") { if (const auto g = weapon_icons_.find("operator"); g != weapon_icons_.end()) icon = &g->second; }
                const float ih = (knife ? 26.f : 32.f) * m;
                const float aspect = icon && icon->height ? float(icon->width) / float(icon->height) : 3.66f;
                const float iw = ih * aspect;
                const float key_px = 12.f * m;
                const std::string key = w.keybind.empty() ? std::string("-") : w.keybind;
                const float kw = std::max(20.f * m, text.width(key_px, key) + 8.f * m);
                const float row_w = 28.f * m + iw + 12.f * m + kw + 12.f * m + 3.f * m;
                const float x0 = right - row_w;
                if (on) {
                    dl->AddRectFilledMultiColor({x0, y}, {right - 3.f * m, y + row_h},
                        web_rgba(79, 214, 195, 0.f), web_rgba(79, 214, 195, .22f),
                        web_rgba(79, 214, 195, .22f), web_rgba(79, 214, 195, 0.f));
                    dl->AddRectFilled({right - 3.f * m, y}, {right, y + row_h}, teal);
                }
                if (icon) {
                    const ImVec2 a{x0 + 28.f * m, y + (row_h - ih) * .5f};
                    dl->AddImage(tex_id(icon->view), {a.x, a.y + 1.f}, {a.x + iw, a.y + ih + 1.f}, {0, 0}, {1, 1},
                                 web_rgba(0, 0, 0, on ? .55f : .25f));
                    dl->AddImage(tex_id(icon->view), a, {a.x + iw, a.y + ih}, {0, 0}, {1, 1},
                                 web_rgba(255, 255, 255, on ? 1.f : .38f));
                }
                const float kx = x0 + 28.f * m + iw + 12.f * m, ky = y + (row_h - 20.f * m) * .5f;
                dl->AddRect({kx, ky}, {kx + kw, ky + 20.f * m},
                            on ? teal : web_rgba(255, 255, 255, .3f), 2.f, 0, 1.f);
                const float tw = text.width(key_px, key);
                text.draw(key_px, {kx + (kw - tw) * .5f, ky + (20.f * m - key_px) * .5f},
                          on ? teal : web_rgba(255, 255, 255, .55f), key, 0.f, true);
                y += row_h + row_gap;
            }
        }

        // --- Ability bar: bottom 22u, slots 64u, gap 16u, 44u icons (al-jett / .nh / .chh / .rh / .ih).
        // The rows differ per agent: Jett C Q E X (OkAdunfX.js JettAbilityHud), Neon one slot
        // (E, High Gear: neon-hud.mjs), Chamber two (Q Headhunter, X Tour de Force: chamber-hud.mjs),
        // Reyna two (Q Devour, E Dismiss: reyna-hud.mjs), Iso one (E Double Tap: iso-hud.mjs),
        // Raze two (Q Blast Pack, X Showstopper: raze-kit-v1).
        int agent_idx = -1;
        if (data.agent == av::sim::AgentId::jett) agent_idx = 0;
        else if (data.agent == av::sim::AgentId::neon) agent_idx = 1;
        else if (data.agent == av::sim::AgentId::chamber) agent_idx = 2;
        else if (data.agent == av::sim::AgentId::reyna) agent_idx = 3;
        else if (data.agent == av::sim::AgentId::iso) agent_idx = 4;
        else if (data.agent == av::sim::AgentId::raze) agent_idx = 5;
        else if (data.agent == av::sim::AgentId::cypher) agent_idx = 6;
        if (agent_idx >= 0) {
            static constexpr std::array<std::array<int, 4>, 7> rows{{
                {0, 1, 2, 3}, {2, -1, -1, -1}, {1, 3, -1, -1}, {1, 2, -1, -1}, {2, -1, -1, -1}, {1, 3, -1, -1}, {0, 1, 2, -1}}};
            static constexpr std::array<int, 7> row_len{4, 1, 2, 2, 1, 2, 3};
            const int slots = row_len[static_cast<std::size_t>(agent_idx)];
            const float slot = 64.f * u, gap = 16.f * u;
            const float key_px = 15.f * u, key_h = key_px + 6.f * u;
            // .al-jett: pips then key; .chh has no pips (5u gap straight to the key).
            const float pips_h = agent_idx == 2 ? 5.f * u : 14.f * u;
            const float col_h = slot + pips_h + key_h;
            const float top = H - 22.f * u - col_h;
            const float x0 = cx - (static_cast<float>(slots) * slot +
                                   static_cast<float>(slots - 1) * gap) * .5f;
            for (int c = 0; c < slots; ++c) {
                const int i = rows[static_cast<std::size_t>(agent_idx)][static_cast<std::size_t>(c)];
                const auto& ab = data.abilities[static_cast<std::size_t>(i)];
                const float x = x0 + static_cast<float>(c) * (slot + gap);
                const bool lit_slot = ab.active || ab.primed;
                const bool empty = ab.locked || (!ab.available && ab.charges <= 0);
                // .is-active / .is-priming: Jett/Neon #d6ecff, Chamber #ffd98a, Reyna #f0c4ff, Iso #d6c8ff, Raze #ff9c40.
                const ImU32 lit = agent_idx == 2 ? IM_COL32(0xff, 0xd9, 0x8a, 255)
                    : agent_idx == 3 ? IM_COL32(0xf0, 0xc4, 0xff, 255)
                    : agent_idx == 4 ? IM_COL32(0xd6, 0xc8, 0xff, 255)
                    : agent_idx == 5 ? IM_COL32(0xff, 0x9c, 0x40, 255)
                                     : IM_COL32(0xd6, 0xec, 0xff, 255);
                if (lit_slot) {
                    dl->AddRectFilled({x - 6.f * u, top - 6.f * u}, {x + slot + 6.f * u, top + slot + 6.f * u},
                                      agent_idx == 2 ? web_rgba(0xe6, 0xb2, 0x5c, .18f)
                                          : agent_idx == 3 ? web_rgba(0xa4, 0x3f, 0xd8, .30f)
                                          : agent_idx == 4 ? web_rgba(0x5a, 0x3c, 0xff, .30f)
                                          : agent_idx == 5 ? web_rgba(0xff, 0x7a, 0x18, .25f)
                                                           : web_rgba(0x8e, 0xbc, 0xde, .18f), 4.f * u);
                }
                dl->AddRectFilled({x, top}, {x + slot, top + slot},
                                  agent_idx == 3 ? web_rgba(20, 11, 28, .58f)
                                  : agent_idx == 4 ? web_rgba(13, 11, 36, .58f)
                                  : agent_idx == 5 ? web_rgba(30, 18, 10, .58f)
                                                   : web_rgba(12, 18, 24, .58f));
                const float bw = lit_slot ? 2.f * u : std::max(1.f, u);
                dl->AddRect({x + bw * .5f, top + bw * .5f}, {x + slot - bw * .5f, top + slot - bw * .5f},
                            lit_slot ? lit
                            : agent_idx == 3 ? web_rgba(0xe3, 0xb8, 0xff, ab.available ? .69f : .25f)
                            : agent_idx == 4 ? web_rgba(0xc9, 0xb8, 0xff, ab.available ? .69f : .25f)
                            : agent_idx == 5 ? web_rgba(0xff, 0xb8, 0x6c, ab.available ? .69f : .25f)
                                             : web_rgba(255, 255, 255, .2f), 0.f, 0, bw);
                const auto& icon = ability_icons_[static_cast<std::size_t>(agent_idx)][static_cast<std::size_t>(i)];
                const float is = 44.f * u, ix = x + (slot - is) * .5f, iy = top + (slot - is) * .5f;
                const ImU32 icon_col = web_rgba(255, 255, 255,
                                                empty ? .28f : (agent_idx == 2 ? .9f : 1.f));
                if (icon.view) {
                    dl->AddImage(tex_id(icon.view), {ix, iy}, {ix + is, iy + is}, {0, 0}, {1, 1}, icon_col);
                } else if (agent_idx == 0 && (i == 1 || i == 3)) {
                    // local/jett-icons/updraft.svg and bladestorm.svg: viewBox 32, white stroke 2, round.
                    const float k = is / 32.f, sw = 2.f * k;
                    const auto P = [&](float px, float py) { return ImVec2{ix + px * k, iy + py * k}; };
                    const auto line = [&](std::initializer_list<ImVec2> pts, bool closed) {
                        std::vector<ImVec2> v;
                        for (const auto& p : pts) v.push_back(P(p.x, p.y));
                        dl->AddPolyline(v.data(), static_cast<int>(v.size()), icon_col,
                                        closed ? ImDrawFlags_Closed : 0, sw);
                        for (const auto& p : v) dl->AddCircleFilled(p, sw * .5f, icon_col, 8); // round joins
                    };
                    if (i == 1) { // Updraft: M16 27V8 m-8 8 8-8 8 8 M5 25l5-5m17 5-5-5
                        line({{16, 27}, {16, 8}}, false);
                        line({{8, 16}, {16, 8}, {24, 16}}, false);
                        line({{5, 25}, {10, 20}}, false);
                        line({{27, 25}, {22, 20}}, false);
                    } else { // Blade Storm: m16 3 3 13-3 6-3-6Z m-11 7 7 9v7l-5-5Z m22 0-7 9v7l5-5Z M12 29l4-3 4 3
                        line({{16, 3}, {19, 16}, {16, 22}, {13, 16}}, true);
                        line({{5, 10}, {12, 19}, {12, 26}, {7, 21}}, true);
                        line({{27, 10}, {20, 19}, {20, 26}, {25, 21}}, true);
                        line({{12, 29}, {16, 26}, {20, 29}}, false);
                    }
                } else if (agent_idx == 1) {
                    // neon-hud.mjs PLACEHOLDER (no /local/neon-icons/sprint.png): the same
                    // white stroke-2 lightning polygon on a 32 viewBox.
                    const float k = is / 32.f, sw = 2.f * k;
                    const auto P = [&](float px, float py) { return ImVec2{ix + px * k, iy + py * k}; };
                    std::vector<ImVec2> bolt{P(18, 3), P(8, 18), P(15, 18), P(13, 29), P(24, 13), P(17, 13)};
                    dl->AddPolyline(bolt.data(), static_cast<int>(bolt.size()), icon_col,
                                    ImDrawFlags_Closed, sw);
                    for (const auto& p : bolt) dl->AddCircleFilled(p, sw * .5f, icon_col, 8);
                }
                // .al-jett-ring / .nh-ring: 72u box, 3u thick, conic fill of --p turns from the top.
                if (ab.progress >= 0.f) {
                    const float rr = slot * .5f + u; // between the 72u box and its 3u inset
                    const float start = -1.5707963f;
                    dl->PathArcTo({x + slot * .5f, top + slot * .5f}, rr, start,
                                  start + std::clamp(ab.progress, 0.f, 1.f) * 6.2831853f, 48);
                    dl->PathStroke(ab.progress_warn ? IM_COL32(0xff, 0xb3, 0x5c, 255)
                                                    : IM_COL32(0xd6, 0xec, 0xff, 255), 0, 3.f * u);
                }
                // Pips: one bar per charge, white when held (Updraft/Blade Storm pips are 8u wide);
                // Neon's single pip dims while sliding. Chamber has none (.chh). Reyna Dismiss (i==2) has none.
                float py = top + slot + 5.f * u;
                if (agent_idx != 2) {
                    if (agent_idx == 3 && i == 2) {
                        py += 4.f * u + 5.f * u;
                    } else {
                        const int count = std::clamp(ab.max_charges, 1, 8);
                        const float pw = (agent_idx == 0 && (i == 1 || i == 3) ? 8.f : 12.f) * u, pg = 4.f * u;
                        const float px0 = x + (slot - (count * pw + (count - 1) * pg)) * .5f;
                        for (int p = 0; p < count; ++p) {
                            const bool on = p < ab.charges && !ab.locked && !(agent_idx == 1 && ab.primed);
                            dl->AddRectFilled({px0 + p * (pw + pg), py}, {px0 + p * (pw + pg) + pw, py + 4.f * u},
                                              on ? IM_COL32_WHITE : web_rgba(255, 255, 255, .22f));
                        }
                        py += 4.f * u + 5.f * u;
                    }
                }
                // Reyna Dismiss / Raze Ult countdown badge (.rh-num).
                const float badge_sec = (agent_idx == 3 && i == 2) ? data.reyna_dismiss_seconds
                    : (agent_idx == 5 && i == 3) ? data.raze_ult_seconds
                    : (agent_idx == 6 && i == 2) ? data.cypher_cam_cooldown : 0.f;
                if (badge_sec > 0.f) {
                    const auto num_txt = std::format("{:.1f}", badge_sec);
                    const float np = 3.f * u, nh = 18.f * u;
                    const float nw = std::max(nh, text.width(14.f * u, num_txt) + np * 2.f);
                    dl->AddRectFilled({x + slot + u - nw, top + slot + u - nh},
                                      {x + slot + u, top + slot + u},
                                      agent_idx == 5 ? IM_COL32(0xc4, 0x55, 0x10, 255)
                                                     : IM_COL32(0x6d, 0x2a, 0x94, 255));
                    text.draw(14.f * u, {x + slot + u - nw + np, top + slot + u - nh + 2.f * u},
                              IM_COL32_WHITE, num_txt, 0.f, false);
                }
                // Key (.al-jett-key / .nh-key / .chh-key / .rh-key): padding 3u 7u, 15u/600.
                const float kw = text.width(key_px, ab.key) + 14.f * u;
                const float kx = x + (slot - kw) * .5f;
                dl->AddRectFilled({kx, py}, {kx + kw, py + key_h},
                                  agent_idx == 3 ? web_rgba(20, 11, 28, .62f) : web_rgba(12, 18, 24, .62f));
                text.draw(key_px, {kx + 7.f * u, py + 3.f * u}, IM_COL32_WHITE, ab.key, 0.f, true);
            }
            if (agent_idx == 3 && data.reyna_orbs > 0) {
                const auto orb_txt = std::format("{} SOUL ORB{} \xC2\xB7 {:.1f}s",
                    data.reyna_orbs, data.reyna_orbs == 1 ? "" : "S", data.reyna_soonest_orb);
                const float ow = text.width(13.f * u, orb_txt);
                text.draw(13.f * u, {cx - ow * .5f, top - 24.f * u},
                          IM_COL32(0xec, 0xc4, 0xff, 255), orb_txt, 0.f, true);
            }
            if (agent_idx == 6 && data.cypher_cam_possessed) {
                const ImU32 cyan = IM_COL32(92, 224, 255, 200);
                const float mx = W * 0.10f, my = H * 0.11f, br = 36.f * u, bt = 2.f * u;
                dl->AddLine({mx, my}, {mx + br, my}, cyan, bt);
                dl->AddLine({mx, my}, {mx, my + br}, cyan, bt);
                dl->AddLine({W - mx, my}, {W - mx - br, my}, cyan, bt);
                dl->AddLine({W - mx, my}, {W - mx, my + br}, cyan, bt);
                dl->AddLine({mx, H - my}, {mx + br, H - my}, cyan, bt);
                dl->AddLine({mx, H - my}, {mx, H - my - br}, cyan, bt);
                dl->AddLine({W - mx, H - my}, {W - mx - br, H - my}, cyan, bt);
                dl->AddLine({W - mx, H - my}, {W - mx, H - my - br}, cyan, bt);
                const auto dart_txt = data.cypher_dart_cooldown > 0.f
                    ? std::format("SPYCAM  |  DART {:.1f}s  |  [E] EXIT", data.cypher_dart_cooldown)
                    : std::string("SPYCAM  |  LMB DART READY  |  [E] EXIT");
                const float dw = text.width(14.f * u, dart_txt);
                text.draw(14.f * u, {cx - dw * .5f, top - 28.f * u}, cyan, dart_txt, 0.f, true);
            }
            if (agent_idx == 4 && data.iso_focus_seconds > 0.f) {
                // iso-hud.mjs .ih-bar: 250u x 25u at centre +1.5u, +164u, fill #22ffc5 or #c1baff.
                const float bw = 250.f * u, bh = 25.f * u, pad = 7.f * u;
                const float bx = cx + 1.5f * u - bw * .5f, by = H * .5f + 164.f * u;
                dl->AddRectFilled({bx, by}, {bx + bw, by + bh}, web_rgba(0x5e, 0x5e, 0x5e, .25f));
                dl->AddRect({bx, by}, {bx + bw, by + bh}, web_rgba(255, 255, 255, .35f));
                dl->AddRectFilled({bx + pad, by + pad}, {bx + bw - pad, by + bh - pad},
                                  web_rgba(255, 255, 255, .20f));
                const float p = std::clamp(data.iso_focus_seconds / std::max(1.f, data.iso_focus_total), 0.f, 1.f);
                const ImU32 fill_col = data.iso_shield ? IM_COL32(0xc1, 0xba, 0xff, 255)
                                                       : IM_COL32(0x22, 0xff, 0xc5, 255);
                dl->AddRectFilled({bx + pad, by + pad},
                                  {bx + pad + (bw - pad * 2.f) * p, by + bh - pad}, fill_col);
                const float nw = text.width(10.7f * u, "DOUBLE TAP");
                text.draw(10.7f * u, {bx + (bw - nw) * .5f, by + bh + 5.f * u},
                          IM_COL32_WHITE, "DOUBLE TAP", 0.f, true);
            }
        }
    }

    if (data.spray_wheel.open) draw_spray_wheel(dl, W, H, data.spray_wheel);
    if (data.buy_menu) draw_buy_menu(dl, W, H, *data.buy_menu);
    if (data.mp_pause_menu) draw_mp_pause_menu(dl, W, H, *data.mp_pause_menu);
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ImGui::SetCurrentContext(previous);
}

// ---------------------------------------------------------------------------------------------
// buy-menu-v1: the web BuyMenu (OkAdunfX.js sx) on a 1116x677 stage, in the esports shop look
// (original/app/theme-esports.css buy-menu-v1 over base/next/css/MomentFinale.*.css .al-buy-*).
// Not ported: the 7px backdrop blur behind the panel, and the per-drill "carry" note.
// ---------------------------------------------------------------------------------------------
namespace {

constexpr float buy_stage_w = 1116.f, buy_stage_h = 677.f;

struct BuyColumn {
    float x, w;
};
struct BuyGroup {
    const char* title;
    std::vector<std::string_view> items;
};

// Dc2Dm9E6.js zi: columns, groups and order.
const std::array<std::vector<BuyGroup>, 5>& buy_columns()
{
    static const std::array<std::vector<BuyGroup>, 5> columns{{
        {{"Sidearms", {"classic", "shorty", "frenzy", "ghost", "bandit", "sheriff", "headhunter"}}},
        {{"SMGs", {"stinger", "spectre"}}, {"Shotguns", {"bucky", "judge"}}},
        {{"Rifles", {"bulldog", "guardian", "warden", "phantom", "vandal"}}},
        {{"Snipers", {"marshal", "outlaw", "operator", "tourdeforce"}}, {"Machine guns", {"ares", "odin"}}},
        {{"Armor", {"light", "regen", "heavy"}}, {"Abilities", {"skill_q", "skill_e", "skill_x"}}},
    }};
    return columns;
}
constexpr std::array<BuyColumn, 5> buy_column_rects{{{20, 136}, {174, 200}, {379, 225}, {609, 205}, {832, 122}}};
constexpr float buy_top = 37, buy_bottom = 630, buy_gap = 6;
constexpr float buy_upper_end = 335, buy_lower_start = 373, buy_lower_head = 345;
constexpr float buy_detail_x = 966, buy_detail_y = 37, buy_detail_w = 144, buy_detail_h = 593;

bool buy_is_skill(std::string_view id) { return id == "skill_q" || id == "skill_e" || id == "skill_x" || id == "skill_all"; }
bool buy_is_gear(std::string_view id) { return id == "light" || id == "regen" || id == "heavy" || buy_is_skill(id); }

std::string_view buy_name(std::string_view id)
{
    static const std::unordered_map<std::string_view, std::string_view> names{
        {"classic", "Classic"}, {"shorty", "Shorty"}, {"frenzy", "Frenzy"}, {"ghost", "Ghost"},
        {"sheriff", "Sheriff"}, {"headhunter", "Headhunter"}, {"stinger", "Stinger"},
        {"spectre", "Spectre"}, {"bucky", "Bucky"}, {"judge", "Judge"}, {"bulldog", "Bulldog"},
        {"guardian", "Guardian"}, {"warden", "Warden"}, {"bandit", "Bandit"},
        {"phantom", "Phantom"}, {"vandal", "Vandal"}, {"marshal", "Marshal"},
        {"outlaw", "Outlaw"}, {"tourdeforce", "Tour de Force"}, {"operator", "Operator"},
        {"ares", "Ares"}, {"odin", "Odin"}, {"light", "Light armor"},
        {"regen", "Regen armor"}, {"heavy", "Heavy armor"},
        {"skill_q", "Q Skill"}, {"skill_e", "E Signature"}, {"skill_x", "X Ultimate"}, {"skill_all", "All Skills"}};
    const auto it = names.find(id);
    return it == names.end() ? id : it->second;
}

std::string_view buy_category(std::string_view id)
{
    for (const auto& column : buy_columns()) {
        for (const auto& group : column) {
            if (std::ranges::find(group.items, id) != group.items.end()) return group.title;
        }
    }
    return "Rifles";
}

std::string upper(std::string_view s)
{
    std::string out(s);
    for (auto& ch : out) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return out;
}

// Mp: integers as they are, else two decimals at most.
std::string buy_number(double v)
{
    if (v == std::floor(v)) return std::format("{}", static_cast<long long>(v));
    auto text = std::format("{:.2f}", std::round(v * 100) / 100);
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
}

// Greedy word wrap at a pixel width.
std::vector<std::string> buy_wrap(const WebText& text, float size, std::string_view s, float width,
                                  float spacing = 0.f)
{
    std::vector<std::string> lines;
    std::string line;
    std::size_t at = 0;
    while (at < s.size()) {
        const auto next = s.find(' ', at);
        const auto word = s.substr(at, next == s.npos ? s.npos : next - at);
        const auto trial = line.empty() ? std::string(word) : line + " " + std::string(word);
        if (!line.empty() && text.width(size, trial, spacing) > width) {
            lines.push_back(line);
            line = std::string(word);
        } else {
            line = trial;
        }
        if (next == s.npos) break;
        at = next + 1;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

} // namespace

const IngameHud::Sprite* IngameHud::spray_sprite_for(std::string_view raw_id)
{
    std::string id;
    for (unsigned char ch : raw_id) {
        if (std::isalnum(ch) || ch == '-' || ch == '_') id.push_back(static_cast<char>(std::tolower(ch)));
    }
    if (id.empty()) id = "cheatglobal";
    if (const auto it = spray_sprites_.find(id); it != spray_sprites_.end()) {
        return it->second.view ? &it->second : nullptr;
    }
    Sprite sp{};
    const auto png = std::filesystem::path("aim-sprays/memes") / (id + ".png");
    const auto jpg = std::filesystem::path("aim-sprays/memes") / (id + ".jpg");
    if (!load_sprite(png, sp)) (void)load_sprite(jpg, sp);
    auto [it, _] = spray_sprites_.emplace(id, std::move(sp));
    return it->second.view ? &it->second : nullptr;
}

void IngameHud::draw_spray_wheel(ImDrawList* dl, float width, float height, const IngameHudData::HudSprayWheel& wheel)
{
    if (!dl || width <= 1.f || height <= 1.f) return;
    const float u = height / 1080.f;
    const float cx = width * 0.5f;
    const float cy = height * 0.5f;
    const float inner_r = 44.f * u;
    const float outer_r = 168.f * u;
    const std::array<float, 4> angles{
        -std::numbers::pi_v<float> * 0.5f,
        0.f,
        std::numbers::pi_v<float> * 0.5f,
        std::numbers::pi_v<float>
    };
    const float half_span = std::numbers::pi_v<float> * 0.25f;
    dl->AddCircleFilled({cx, cy}, outer_r + 6.f * u, IM_COL32(8, 12, 18, 195), 48);
    dl->AddCircle({cx, cy}, outer_r + 6.f * u, IM_COL32(148, 163, 184, 95), 48, std::max(1.2f, 1.5f * u));

    for (int i = 0; i < 4; ++i) {
        const bool sel = (wheel.selected_slot == i);
        const float a0 = angles[static_cast<std::size_t>(i)] - half_span + 0.03f;
        const float a1 = angles[static_cast<std::size_t>(i)] + half_span - 0.03f;
        constexpr int kSteps = 14;
        std::vector<ImVec2> poly;
        poly.reserve(kSteps * 2 + 2);
        for (int s = 0; s <= kSteps; ++s) {
            const float a = a0 + (a1 - a0) * (static_cast<float>(s) / static_cast<float>(kSteps));
            poly.push_back({cx + std::cos(a) * outer_r, cy + std::sin(a) * outer_r});
        }
        for (int s = kSteps; s >= 0; --s) {
            const float a = a0 + (a1 - a0) * (static_cast<float>(s) / static_cast<float>(kSteps));
            poly.push_back({cx + std::cos(a) * inner_r, cy + std::sin(a) * inner_r});
        }
        dl->AddConvexPolyFilled(poly.data(), static_cast<int>(poly.size()),
                                sel ? IM_COL32(14, 116, 178, 190) : IM_COL32(18, 25, 38, 185));
        dl->AddPolyline(poly.data(), static_cast<int>(poly.size()),
                        sel ? IM_COL32(56, 189, 248, 250) : IM_COL32(71, 85, 105, 120),
                        ImDrawFlags_Closed, sel ? 2.2f * u : 1.2f * u);

        const float mid_a = angles[static_cast<std::size_t>(i)];
        const float icon_r = (inner_r + outer_r) * 0.5f;
        const float ix = cx + std::cos(mid_a) * icon_r;
        const float iy = cy + std::sin(mid_a) * icon_r;
        const float sz = (sel ? 62.f : 54.f) * u;
        if (const auto* sp = spray_sprite_for(wheel.slot_ids[static_cast<std::size_t>(i)])) {
            dl->AddImage(reinterpret_cast<ImTextureID>(sp->view.Get()),
                         {ix - sz * 0.5f, iy - sz * 0.5f},
                         {ix + sz * 0.5f, iy + sz * 0.5f});
        }
    }
    dl->AddCircleFilled({cx, cy}, inner_r - 3.f * u, IM_COL32(10, 15, 24, 235), 32);
    dl->AddCircle({cx, cy}, inner_r - 3.f * u, IM_COL32(56, 189, 248, 160), 32, 1.5f * u);
    const float px = cx + std::clamp(wheel.cursor_x, -1.f, 1.f) * (inner_r * 0.65f);
    const float py = cy + std::clamp(wheel.cursor_y, -1.f, 1.f) * (inner_r * 0.65f);
    dl->AddCircleFilled({px, py}, 5.f * u, IM_COL32(56, 189, 248, 240), 16);

    ImFont* font = font_med_ ? font_med_ : (font_small_ ? font_small_ : ImGui::GetFont());
    if (font) {
        const auto& active_id = wheel.slot_ids[static_cast<std::size_t>(std::clamp(wheel.selected_slot, 0, 3))];
        const float fs = 14.f * u;
        const ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.f, active_id.c_str());
        dl->AddText(font, fs, {cx - sz.x * 0.5f + 1.f, cy + outer_r + 14.f * u + 1.f},
                    IM_COL32(0, 0, 0, 210), active_id.c_str());
        dl->AddText(font, fs, {cx - sz.x * 0.5f, cy + outer_r + 14.f * u},
                    IM_COL32(224, 242, 254, 255), active_id.c_str());
    }
}

const std::vector<BuyMenuTile>& buy_menu_tiles()
{
    static const std::vector<BuyMenuTile> tiles = [] {
        std::vector<BuyMenuTile> out;
        const auto place = [&](const std::vector<std::string_view>& items, BuyColumn column,
                               float top, float bottom) {
            const float n = static_cast<float>(items.size());
            const float h = (bottom - top - buy_gap * (n - 1)) / n;
            for (std::size_t k = 0; k < items.size(); ++k) {
                out.push_back({items[k], buy_is_gear(items[k]), column.x,
                               top + static_cast<float>(k) * (h + buy_gap), column.w, h});
            }
        };
        for (std::size_t c = 0; c < buy_columns().size(); ++c) {
            const auto& groups = buy_columns()[c];
            if (groups.size() == 1) {
                place(groups[0].items, buy_column_rects[c], buy_top, buy_bottom);
            } else {
                place(groups[0].items, buy_column_rects[c], buy_top, buy_upper_end);
                place(groups[1].items, buy_column_rects[c], buy_lower_start, buy_bottom);
            }
        }
        return out;
    }();
    return tiles;
}

// OkAdunfX.js sx P(): z = fit, scale = min(z, max(z * .75, .85)); the stage is centered.
BuyMenuStage buy_menu_stage(unsigned width, unsigned height)
{
    const float W = static_cast<float>(width), H = static_cast<float>(height);
    const float z = std::min(W / buy_stage_w, H / buy_stage_h);
    const float scale = z > 0.f ? std::min(z, std::max(z * .75f, .85f)) : 1.f;
    return {W * .5f - buy_stage_w * scale * .5f, H * .5f - buy_stage_h * scale * .5f, scale};
}

std::string_view buy_menu_hit(unsigned width, unsigned height, float x, float y)
{
    const auto stage = buy_menu_stage(width, height);
    const float sx = (x - stage.left) / stage.scale, sy = (y - stage.top) / stage.scale;
    for (const auto& tile : buy_menu_tiles()) {
        if (sx >= tile.x && sx < tile.x + tile.w && sy >= tile.y && sy < tile.y + tile.h) return tile.id;
    }
    return {};
}

void IngameHud::load_buy_data()
{
    try {
        const auto doc = av::read_json(root_ / "data/rulesets/upstream-weapons.json");
        for (const auto& weapon : doc.at("weapons")) {
            if (!weapon.value("canFire", false)) continue;
            BuyStats stats;
            stats.name = weapon.value("label", std::string());
            stats.rate = weapon.value("fireRatePerSecond", 0.0);
            stats.magazine = weapon.value("magazineSize", 0);
            stats.pellets = std::max(1, weapon.value("pelletsPerShot", 1));
            stats.reload = weapon.value("reloadSeconds", 0.0);
            stats.run = weapon.value("baseRunSpeedMetersPerSecond", 0.0);
            for (const auto& band : weapon.value("damageByDistance", nlohmann::json::array())) {
                stats.ranges.push_back({band.value("startMeters", 0.0), band.value("endMeters", 0.0),
                                        band.value("head", 0.0), band.value("body", 0.0),
                                        band.value("legs", 0.0)});
            }
            buy_stats_.emplace(weapon.at("id").get<std::string>(), std::move(stats));
        }
        const auto drills = av::read_json(root_ / "data/rulesets/upstream-drills.json");
        for (const auto& [kind, row] : drills.at("combat").at("armor").items()) {
            const auto v = row.get<std::array<double, 3>>();
            buy_armor_[kind] = {v[0], v[1], v[2]};
        }
    } catch (const std::exception&) {
        // Without the tables the menu still draws its tiles; the details panel stays short.
    }
}

void IngameHud::draw_buy_menu(ImDrawList* dl, float W, float H, const BuyMenuHud& menu)
{
    const WebText text{dl, font_web_ ? font_web_ : (font_big_ ? font_big_ : ImGui::GetFont())};
    const auto stage = buy_menu_stage(static_cast<unsigned>(W), static_cast<unsigned>(H));
    const float k = stage.scale;
    const auto P = [&](float x, float y) { return ImVec2{stage.left + x * k, stage.top + y * k}; };
    const ImU32 c_text = web_rgba(236, 232, 225, 1.f);
    const ImU32 c_dim = web_rgba(236, 232, 225, .55f);
    const ImU32 c_line = web_rgba(255, 255, 255, .07f);
    const ImU32 c_own = web_rgba(34, 255, 196, 1.f);
    const ImU32 c_red = web_rgba(255, 70, 85, 1.f);
    // Text drawn at stage px (x, y = top of the CSS line box with line height lh).
    const auto put = [&](float size, float x, float y, float lh, ImU32 color, std::string_view s,
                         float spacing_em = 0.f, bool bold = false) {
        const float px = size * k;
        text.draw(px, P(x, y + (lh - size) * .5f), color, s, spacing_em * px, bold);
    };
    const auto width_of = [&](float size, std::string_view s, float spacing_em = 0.f) {
        const float px = size * k;
        return text.width(px, s, spacing_em * px) / k;
    };
    const auto inset = [&](float x, float y, float w, float h, ImU32 color) {
        dl->AddRect(P(x + .5f, y + .5f), P(x + w - .5f, y + h - .5f), color, 0.f, 0, std::max(1.f, k));
    };
    const auto icon = [&](std::string_view id, float x, float y, float w, float h, float alpha) {
        const auto it = weapon_icons_.find(std::string(id));
        if (it == weapon_icons_.end() || !it->second.view || !it->second.width || !it->second.height) return;
        const float aspect = static_cast<float>(it->second.width) / static_cast<float>(it->second.height);
        float iw = w, ih = w / aspect;
        if (ih > h) { ih = h; iw = h * aspect; }
        const float ix = x + (w - iw) * .5f, iy = y + (h - ih) * .5f;
        dl->AddImage(tex_id(it->second.view), P(ix, iy), P(ix + iw, iy + ih), {0, 0}, {1, 1},
                     web_rgba(255, 255, 255, alpha));
    };
    const auto owned = [&](std::string_view id) {
        if (id == "skill_q") return menu.has_skill_q;
        if (id == "skill_e") return menu.has_skill_e;
        if (id == "skill_x") return menu.has_skill_x;
        return buy_is_gear(id) ? menu.armor == id : menu.weapon == id;
    };
    const auto original = [&](std::string_view id) {
        return buy_is_gear(id) ? menu.original_armor == id : menu.original_gun == id;
    };

    // .al-buy: full-window dim (esports rgba(8,11,15,.8)).
    dl->AddRectFilled({0, 0}, {W, H}, web_rgba(8, 11, 15, .8f));

    // .al-buy-head: 12px 600 upper case, .16em, dim, left + 2px, 18px line.
    const auto head = [&](std::string_view title, float x, float y) {
        put(12.f, x + 2.f, y, 18.f, c_dim, upper(title), .16f, true);
    };
    for (std::size_t c = 0; c < buy_columns().size(); ++c) {
        const auto& groups = buy_columns()[c];
        for (std::size_t g = 0; g < groups.size(); ++g) {
            head(groups[g].title, buy_column_rects[c].x, g == 0 ? 6.f : buy_lower_head);
        }
    }
    head("Details", buy_detail_x, 6.f);

    // Tiles.
    for (const auto& tile : buy_menu_tiles()) {
        const bool is_owned = owned(tile.id);
        const bool hover = menu.hovered == tile.id;
        if (is_owned) {
            dl->AddRectFilledMultiColor(P(tile.x, tile.y), P(tile.x + tile.w, tile.y + tile.h),
                                        web_rgba(34, 255, 196, .2f), web_rgba(34, 255, 196, .2f),
                                        web_rgba(34, 255, 196, .06f), web_rgba(34, 255, 196, .06f));
            inset(tile.x, tile.y, tile.w, tile.h, web_rgba(34, 255, 196, .7f));
        } else if (hover) {
            dl->AddRectFilled(P(tile.x, tile.y), P(tile.x + tile.w, tile.y + tile.h), web_rgba(236, 232, 225, .1f));
            inset(tile.x, tile.y, tile.w, tile.h, web_rgba(236, 232, 225, .5f));
        } else {
            dl->AddRectFilled(P(tile.x, tile.y), P(tile.x + tile.w, tile.y + tile.h), web_rgba(0, 0, 0, .6f));
            inset(tile.x, tile.y, tile.w, tile.h, c_line);
        }
        // .al-buy-icon: top 18%, left 12%, 76% x 44% (gear: centered, 46% x 46%), contain.
        const float alpha = (is_owned || hover) ? 1.f : .92f;
        if (buy_is_skill(tile.id)) {
            const std::string key = tile.id == "skill_q" ? "Q" : tile.id == "skill_e" ? "E" : "X";
            const float bw = width_of(22.f, key);
            put(22.f, tile.x + (tile.w - bw) * .5f, tile.y + tile.h * .26f, 24.f,
                is_owned ? c_own : web_rgba(56, 189, 248, 1.f), key, 0.f, true);
        } else if (tile.gear) {
            const float iw = tile.w * .46f;
            icon(tile.id, tile.x + (tile.w - iw) * .5f, tile.y + tile.h * .18f, iw, tile.h * .46f, alpha);
        } else {
            icon(tile.id, tile.x + tile.w * .12f, tile.y + tile.h * .18f, tile.w * .76f, tile.h * .44f, alpha);
        }
        // .al-buy-name: left 10, bottom 8, 13px 600, .08em, upper case.
        put(13.f, tile.x + 10.f, tile.y + tile.h - 8.f - 13.f * 1.3f, 13.f * 1.3f, c_text,
            upper(buy_name(tile.id)), .08f, true);
        // Chips: top 6, left 6, gap 4; 10.5px, 16px line, padding 0 6.
        float chip_x = tile.x + 6.f;
        const float chip_y = tile.y + 6.f;
        if (is_owned) {
            const auto label = upper(buy_is_skill(tile.id) ? "Ready" : tile.gear ? "Equipped" : "In use");
            const float cw = width_of(10.5f, label, .08f) + 12.f;
            dl->AddRectFilled(P(chip_x, chip_y), P(chip_x + cw, chip_y + 16.f), c_own);
            put(10.5f, chip_x + 6.f, chip_y, 16.f, web_rgba(6, 35, 27, 1.f), label, .08f, true);
            chip_x += cw + 4.f;
        } else if (buy_is_skill(tile.id)) {
            const auto label = upper("Buy");
            const float cw = width_of(10.5f, label, .08f) + 12.f;
            dl->AddRectFilled(P(chip_x, chip_y), P(chip_x + cw, chip_y + 16.f), web_rgba(56, 189, 248, .92f));
            put(10.5f, chip_x + 6.f, chip_y, 16.f, web_rgba(6, 20, 35, 1.f), label, .08f, true);
            chip_x += cw + 4.f;
        }
        if (original(tile.id)) {
            const auto label = upper("Default");
            const float cw = width_of(10.5f, label, .08f) + 12.f;
            dl->AddRectFilled(P(chip_x, chip_y), P(chip_x + cw, chip_y + 16.f), web_rgba(0, 0, 0, .4f));
            inset(chip_x, chip_y, cw, 16.f, web_rgba(236, 232, 225, .45f));
            put(10.5f, chip_x + 6.f, chip_y, 16.f, c_text, label, .08f);
        }
    }

    // Details panel: hovered tile, else the gun in use (else Vandal).
    const std::string shown = !menu.hovered.empty() ? menu.hovered
        : buy_stats_.contains(menu.weapon) ? menu.weapon : std::string("vandal");
    const bool shown_gear = buy_is_gear(shown);
    {
        const float x0 = buy_detail_x, y0 = buy_detail_y, w = buy_detail_w, h = buy_detail_h;
        dl->AddRectFilled(P(x0, y0), P(x0 + w, y0 + h), web_rgba(0, 0, 0, .6f));
        inset(x0, y0, w, h, c_line);
        dl->AddRectFilled(P(x0, y0), P(x0 + w, y0 + 2.f), c_text);
        const float x = x0 + 14.f, inner = w - 28.f;
        float y = y0 + 16.f;
        // .al-buy-dname: 24px 700, line 1.05, .02em, upper case (wraps).
        for (const auto& line : buy_wrap(text, 24.f * k, upper(buy_name(shown)), inner * k, .02f * 24.f * k)) {
            put(24.f, x, y, 24.f * 1.05f, c_text, line, .02f, true);
            y += 24.f * 1.05f;
        }
        // .al-buy-dcat: margin 4 0 8, 11px .16em upper case dim.
        y += 4.f;
        put(11.f, x, y, 11.f * 1.4f, c_dim, upper(shown_gear ? "Armor" : buy_category(shown)), .16f);
        y += 11.f * 1.4f + 8.f;
        // .al-buy-dicon: 100% x 54px, margin 2 0 10.
        y += 2.f;
        icon(shown, x, y, inner, 54.f, .95f);
        y += 54.f + 10.f;
        // .al-buy-bar: label 11.5px dim, value 14px 600, 3px track; gap 7.
        const auto bar = [&](std::string_view label, const std::string& value, double fill) {
            const float row = 14.f * 1.3f;
            put(11.5f, x, y, row, c_dim, label);
            const float vw = width_of(14.f, value);
            put(14.f, x + inner - vw, y, row, c_text, value, 0.f, true);
            y += row + 2.f;
            dl->AddRectFilled(P(x, y), P(x + inner, y + 3.f), web_rgba(255, 255, 255, .1f));
            const float f = static_cast<float>(std::clamp(fill, 0.0, 1.0));
            dl->AddRectFilled(P(x, y), P(x + inner * f, y + 3.f), c_text);
            y += 3.f + 7.f;
        };
        const auto note = [&](const std::string& s) {
            y += 6.f;
            for (const auto& line : buy_wrap(text, 12.f * k, s, inner * k)) {
                put(12.f, x, y, 18.f, c_dim, line);
                y += 18.f;
            }
        };
        if (buy_is_skill(shown)) {
            note(shown == "skill_q" ? "Refills your agent Q tactical skill charges so you can cast immediately."
                : shown == "skill_e" ? "Refills your signature E skill charge / shield cooldown immediately."
                : "Fills Ultimate / Blade Storm / Empress / Sniper charges.");
        } else if (shown_gear) {
            if (const auto it = buy_armor_.find(shown); it != buy_armor_.end()) {
                const auto& a = it->second;
                bar("Armor Value", std::format("{} points", buy_number(a.points)), a.points / 50.0);
                bar("Damage absorbed", std::format("{}%", std::lround(a.absorb * 100)), a.absorb);
                y += 3.f;
                note(a.pool > 0
                    ? std::format("Armor takes damage first; 3 s after leaving combat it refills from a {}-point regeneration pool.",
                                  buy_number(a.pool))
                    : std::format("Armor absorbs {}% of each hit and breaks after absorbing {} points.",
                                  std::lround(a.absorb * 100), buy_number(a.points)));
            }
        } else if (const auto it = buy_stats_.find(shown); it != buy_stats_.end()) {
            const auto& g = it->second;
            const double body = g.ranges.empty() ? 0.0 : g.ranges.front()[3];
            const double body_total = body * g.pellets;
            // $p maxima: rate 16, body 150, magazine 50, run 5.74.
            bar("Fire rate", std::format("{} rounds/s", buy_number(g.rate)), g.rate / 16.0);
            bar("Body damage", g.pellets > 1 ? std::format("{}\xC3\x97{}", std::lround(body), g.pellets)
                                             : std::format("{}", std::lround(body_total)),
                body_total / 150.0);
            bar("Magazine", std::format("{} rounds", g.magazine), g.magazine / 50.0);
            bar("Run speed", std::format("{:.2f} m/s", g.run), g.run / 5.74);
            y += 3.f;
            // .al-buy-kv: Reload ... "<b>2.5</b> s".
            {
                const float row = 12.f * 1.4f;
                put(12.f, x, y, row, c_dim, "Reload");
                const auto value = buy_number(g.reload);
                const float sw = width_of(12.f, " s");
                const float vw = width_of(14.f, value);
                put(12.f, x + inner - sw, y, row, c_text, " s");
                put(14.f, x + inner - sw - vw, y, row, c_text, value, 0.f, true);
                y += row + 10.f;
            }
            // .al-buy-dmg: Distance | Head | Body | Legs.
            const std::array<float, 4> right{0.f, inner * .58f, inner * .80f, inner};
            const auto cell = [&](int col, float size, float lh, ImU32 color, const std::string& s, bool bold) {
                const float cw = width_of(size, s);
                put(size, col == 0 ? x : x + right[col] - cw, y, lh, color, s, 0.f, bold);
            };
            cell(0, 11.f, 14.3f, c_dim, "Distance", false);
            cell(1, 11.f, 14.3f, c_dim, "Head", false);
            cell(2, 11.f, 14.3f, c_dim, "Body", false);
            cell(3, 11.f, 14.3f, c_dim, "Legs", false);
            y += 14.3f + 4.f;
            for (const auto& r : g.ranges) {
                dl->AddLine(P(x, y), P(x + inner, y), c_line, std::max(1.f, k));
                y += 3.f;
                const std::string dist = std::format("{}\xE2\x80\x93{} m", buy_number(r[0]), buy_number(r[1]));
                cell(0, 11.5f, 16.8f, web_rgba(201, 207, 210, 1.f), dist, false);
                cell(1, 14.f, 16.8f, c_red, std::format("{}", std::lround(r[2])), true);
                cell(2, 14.f, 16.8f, c_text, std::format("{}", std::lround(r[3])), true);
                cell(3, 14.f, 16.8f, c_dim, std::format("{}", std::lround(r[4])), true);
                y += 16.8f + 3.f;
            }
            if (g.pellets > 1) note(std::format("Damage per pellet; {} pellets per shot", g.pellets));
        }
        // .al-buy-dfoot: pinned to the panel bottom, 1px line above, 12.5px line 1.4.
        const bool now = owned(shown);
        const std::string foot = now ? (shown_gear ? "Already equipped" : "Using this one")
                                     : (shown_gear ? "Click a slot to equip" : "Click a slot to switch");
        const auto lines = buy_wrap(text, 12.5f * k, foot, inner * k);
        const float lh = 12.5f * 1.4f;
        float fy = y0 + h - 12.f - lh * static_cast<float>(lines.size());
        dl->AddLine(P(x, fy - 10.f), P(x + inner, fy - 10.f), web_rgba(255, 255, 255, .07f), std::max(1.f, k));
        for (const auto& line : lines) {
            put(12.5f, x, fy, lh, now ? c_own : c_dim, line, 0.f, now);
            fy += lh;
        }
    }

    // .al-buy-line: top 645, left 20, right 6.
    dl->AddLine(P(20.f, 645.5f), P(buy_stage_w - 6.f, 645.5f), web_rgba(236, 232, 225, .18f), std::max(1.f, k));
    // .al-buy-foot: top 653, centered, 12px dim, 18px line; or the red notice.
    if (!menu.notice.empty()) {
        const float tw = width_of(12.f, menu.notice);
        put(12.f, (buy_stage_w - tw) * .5f, 653.f, 18.f, c_red, menu.notice, 0.f, true);
    } else {
        struct Run {
            std::string s;
            bool key;
        };
        const std::array<Run, 5> runs{{
            {"Clicking a gun equips it and resumes play; buying armor keeps the menu open; ", false},
            {menu.key_label, true},
            {" closes, ", false},
            {"Esc", true},
            {" goes back to pause", false},
        }};
        const auto run_w = [&](const Run& r) {
            return r.key ? width_of(12.f, r.s) + 10.f + 2.f + 6.f : width_of(12.f, r.s);
        };
        float total = 0.f;
        for (const auto& r : runs) total += run_w(r);
        float fx = (buy_stage_w - total) * .5f;
        for (const auto& r : runs) {
            if (r.key) {
                // kbd: padding 0 5, margin 0 3, 600 12px, 16px line, 1px border.
                const float kw = width_of(12.f, r.s) + 10.f + 2.f;
                const float kx = fx + 3.f, ky = 653.f + 1.f;
                inset(kx, ky, kw, 16.f + 2.f, web_rgba(236, 232, 225, .4f));
                put(12.f, kx + 6.f, ky + 1.f, 16.f, c_text, r.s, 0.f, true);
            } else {
                put(12.f, fx, 653.f, 18.f, c_dim, r.s);
            }
            fx += run_w(r);
        }
    }
}

namespace {
struct MpPauseLayout {
    float cx{}, y0{}, w{}, h{};
    struct Btn { float x, y, w, h; int id; };
    std::array<Btn, 12> buttons{};
    int count{};
};

MpPauseLayout mp_pause_layout(float W, float H, bool buy_allowed, bool settings_open)
{
    const float s = std::clamp(std::min(W / 1280.f, H / 720.f), 0.75f, 1.5f);
    MpPauseLayout lay;
    lay.cx = W * 0.5f;
    if (!settings_open) {
        const float w = 396.f * s;
        const float btn_w = 336.f * s;
        const float btn_h = 44.f * s;
        const float gap = 10.f * s;
        const int n = buy_allowed ? 4 : 3;
        const float h = (114.f + static_cast<float>(n) * (btn_h + gap) + 32.f) * s / s;
        lay.w = w;
        lay.h = 114.f * s + static_cast<float>(n) * (btn_h + gap) + 30.f * s;
        lay.y0 = (H - lay.h) * 0.5f;
        const float bx = lay.cx - btn_w * 0.5f;
        float by = lay.y0 + 98.f * s;
        lay.buttons[lay.count++] = {bx, by, btn_w, btn_h, 0}; by += btn_h + gap;
        if (buy_allowed) {
            lay.buttons[lay.count++] = {bx, by, btn_w, btn_h, 1}; by += btn_h + gap;
        }
        lay.buttons[lay.count++] = {bx, by, btn_w, btn_h, 2}; by += btn_h + gap;
        lay.buttons[lay.count++] = {bx, by, btn_w, btn_h, 3};
        (void)h;
    } else {
        const float w = 448.f * s;
        lay.w = w;
        lay.h = 426.f * s;
        lay.y0 = (H - lay.h) * 0.5f;
        const float x0 = lay.cx - w * 0.5f;
        const float right_x = x0 + w - 28.f * s;
        float ry = lay.y0 + 102.f * s;
        const float row_h = 38.f * s;
        const float gap = 10.f * s;
        // Row 0: Sens (- / +)
        lay.buttons[lay.count++] = {right_x - 134.f * s, ry, 34.f * s, row_h, 10};
        lay.buttons[lay.count++] = {right_x - 34.f * s, ry, 34.f * s, row_h, 11};
        ry += row_h + gap;
        // Row 1: Volume (- / +)
        lay.buttons[lay.count++] = {right_x - 134.f * s, ry, 34.f * s, row_h, 12};
        lay.buttons[lay.count++] = {right_x - 34.f * s, ry, 34.f * s, row_h, 13};
        ry += row_h + gap;
        // Row 2: Left-Handed toggle
        lay.buttons[lay.count++] = {right_x - 110.f * s, ry, 110.f * s, row_h, 14};
        ry += row_h + gap;
        // Row 3: Raw Input Buffer toggle
        lay.buttons[lay.count++] = {right_x - 110.f * s, ry, 110.f * s, row_h, 15};
        ry += row_h + gap;
        // Row 4: FPS Counter mode
        lay.buttons[lay.count++] = {right_x - 110.f * s, ry, 110.f * s, row_h, 16};
        ry += row_h + 18.f * s;
        // Back button
        lay.buttons[lay.count++] = {lay.cx - 150.f * s, ry, 300.f * s, 42.f * s, 2};
    }
    return lay;
}
} // namespace

int mp_pause_menu_hit(unsigned width, unsigned height, float x, float y, bool buy_allowed, bool settings_open)
{
    const auto lay = mp_pause_layout(static_cast<float>(width), static_cast<float>(height), buy_allowed, settings_open);
    for (int i = 0; i < lay.count; ++i) {
        const auto& b = lay.buttons[static_cast<std::size_t>(i)];
        if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h) return b.id;
    }
    return -1;
}

void IngameHud::draw_mp_pause_menu(ImDrawList* dl, float W, float H, const IngameHudData::MpPauseMenuHud& menu)
{
    const float s = std::clamp(std::min(W / 1280.f, H / 720.f), 0.75f, 1.5f);
    const auto lay = mp_pause_layout(W, H, menu.buy_allowed, menu.settings_open);
    const float x0 = lay.cx - lay.w * 0.5f;
    const float y0 = lay.y0;
    const WebText text{dl, font_web_ ? font_web_ : (font_big_ ? font_big_ : ImGui::GetFont())};

    dl->AddRectFilled({0.f, 0.f}, {W, H}, web_rgba(6, 10, 16, 0.74f));
    dl->AddRectFilled({x0, y0}, {x0 + lay.w, y0 + lay.h}, web_rgba(11, 17, 27, 0.97f), 12.f * s);
    dl->AddRect({x0, y0}, {x0 + lay.w, y0 + lay.h}, web_rgba(56, 189, 248, 0.36f), 12.f * s, 0, 1.4f * s);
    dl->AddRectFilled({x0, y0}, {x0 + lay.w, y0 + 3.f * s}, IM_COL32(56, 189, 248, 255), 12.f * s,
                      ImDrawFlags_RoundCornersTop);

    const std::string title = menu.settings_open ? "OYUN AYARLARI / SETTINGS" : "BLUPBLUP MATCH MENU";
    const float tw = text.width(18.5f * s, title, 1.f * s);
    text.draw(18.5f * s, {lay.cx - tw * 0.5f, y0 + 24.f * s}, IM_COL32(241, 245, 249, 255), title, 1.f * s, true);

    const std::string sub = upper(menu.mode_label.empty() ? "MULTIPLAYER" : menu.mode_label) +
        (menu.map_label.empty() ? std::string{} : " // " + upper(menu.map_label));
    const float sw = text.width(11.f * s, sub, 1.2f * s);
    text.draw(11.f * s, {lay.cx - sw * 0.5f, y0 + 52.f * s}, IM_COL32(125, 211, 252, 220), sub, 1.2f * s, true);
    dl->AddLine({x0 + 28.f * s, y0 + 78.f * s}, {x0 + lay.w - 28.f * s, y0 + 78.f * s},
                web_rgba(255, 255, 255, 0.08f), 1.f);

    if (!menu.settings_open) {
        for (int i = 0; i < lay.count; ++i) {
            const auto& b = lay.buttons[static_cast<std::size_t>(i)];
            const bool hov = (menu.hovered == b.id);
            const bool danger = (b.id == 3);
            const bool primary = (b.id == 0);
            ImU32 bg = danger ? (hov ? web_rgba(255, 70, 85, 0.30f) : web_rgba(255, 70, 85, 0.14f))
                : primary ? (hov ? web_rgba(56, 189, 248, 0.32f) : web_rgba(56, 189, 248, 0.18f))
                : (hov ? web_rgba(255, 255, 255, 0.14f) : web_rgba(255, 255, 255, 0.06f));
            ImU32 border = danger ? (hov ? IM_COL32(255, 92, 108, 255) : web_rgba(255, 70, 85, 0.55f))
                : primary ? (hov ? IM_COL32(125, 211, 252, 255) : web_rgba(56, 189, 248, 0.65f))
                : (hov ? web_rgba(226, 232, 240, 0.65f) : web_rgba(255, 255, 255, 0.16f));
            ImU32 fg = danger ? IM_COL32(255, 196, 200, 255) : IM_COL32(248, 250, 252, 255);
            dl->AddRectFilled({b.x, b.y}, {b.x + b.w, b.y + b.h}, bg, 6.f * s);
            dl->AddRect({b.x, b.y}, {b.x + b.w, b.y + b.h}, border, 6.f * s, 0, hov ? 1.8f * s : 1.1f * s);

            const std::string label = (b.id == 0) ? "DEVAM ET / RESUME"
                : (b.id == 1) ? "MAGAZA / BUY MENU (B)"
                : (b.id == 2) ? "AYARLAR / SETTINGS"
                : "ODADAN AYRIL / LEAVE LOBBY";
            const float lw = text.width(12.8f * s, label, 0.7f * s);
            text.draw(12.8f * s, {lay.cx - lw * 0.5f, b.y + (b.h - 12.8f * s) * 0.5f}, fg, label, 0.7f * s, true);
        }
    } else {
        const float lx = x0 + 28.f * s;
        const float rx = x0 + lay.w - 28.f * s;
        const std::array<const char*, 5> labels{
            "MOUSE SENS", "MASTER VOLUME", "LEFT HANDED", "RAW INPUT BUFFER", "FPS COUNTER"
        };
        const float row_h = 38.f * s;
        const float gap = 10.f * s;
        for (int r = 0; r < 5; ++r) {
            const float ry = y0 + 102.f * s + static_cast<float>(r) * (row_h + gap);
            dl->AddRectFilled({lx, ry}, {rx, ry + row_h}, web_rgba(255, 255, 255, 0.03f), 6.f * s);
            text.draw(12.f * s, {lx + 12.f * s, ry + (row_h - 12.f * s) * 0.5f},
                      IM_COL32(226, 232, 240, 245), labels[static_cast<std::size_t>(r)], 0.6f * s, true);
        }
        const std::string sens_val = std::format("{:.2f}", menu.sens);
        const std::string vol_val = std::format("{}%", static_cast<int>(std::lround(menu.volume * 100.0)));
        const float val_cx = rx - 67.f * s;
        text.draw(13.f * s, {val_cx - text.width(13.f * s, sens_val) * 0.5f, y0 + 102.f * s + 12.f * s},
                  IM_COL32(125, 211, 252, 255), sens_val, 0.f, true);
        text.draw(13.f * s, {val_cx - text.width(13.f * s, vol_val) * 0.5f, y0 + 150.f * s + 12.f * s},
                  IM_COL32(125, 211, 252, 255), vol_val, 0.f, true);

        for (int i = 0; i < lay.count; ++i) {
            const auto& b = lay.buttons[static_cast<std::size_t>(i)];
            const bool hov = (menu.hovered == b.id);
            const bool is_back = (b.id == 2);
            const ImU32 bg = is_back ? (hov ? web_rgba(56, 189, 248, 0.30f) : web_rgba(56, 189, 248, 0.16f))
                : (hov ? web_rgba(56, 189, 248, 0.28f) : web_rgba(255, 255, 255, 0.08f));
            const ImU32 brd = hov ? IM_COL32(125, 211, 252, 255) : web_rgba(148, 163, 184, 0.32f);
            dl->AddRectFilled({b.x, b.y}, {b.x + b.w, b.y + b.h}, bg, 6.f * s);
            dl->AddRect({b.x, b.y}, {b.x + b.w, b.y + b.h}, brd, 6.f * s, 0, hov ? 1.6f * s : 1.0f * s);
            std::string btxt;
            if (b.id == 10 || b.id == 12) btxt = "-";
            else if (b.id == 11 || b.id == 13) btxt = "+";
            else if (b.id == 14) btxt = menu.left_handed ? "ON" : "OFF";
            else if (b.id == 15) btxt = menu.raw_input ? "ON" : "OFF";
            else if (b.id == 16) btxt = menu.fps_mode == 0 ? "OFF" : (menu.fps_mode == 2 ? "DETAILS" : "ON");
            else if (b.id == 2) btxt = "GERI DON / BACK";
            const float bw = text.width(12.f * s, btxt, 0.5f * s);
            text.draw(12.f * s, {b.x + (b.w - bw) * 0.5f, b.y + (b.h - 12.f * s) * 0.5f},
                      IM_COL32(248, 250, 252, 255), btxt, 0.5f * s, true);
        }
    }

    const std::string hint = "ESC: RESUME  |  ENTER: CHAT  |  TAB: SCOREBOARD";
    const float hw = text.width(10.5f * s, hint, 0.5f * s);
    text.draw(10.5f * s, {lay.cx - hw * 0.5f, y0 + lay.h - 26.f * s}, IM_COL32(148, 163, 184, 210), hint, 0.5f * s);
}

} // namespace aimval
