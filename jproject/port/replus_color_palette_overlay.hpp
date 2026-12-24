// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "imgui/imgui_layer.h"
#include "imgui/imgui_texture.h"
#include "replus_color_palette_assets.hpp"
#include "replus_color_palette_ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace JStarsColorPaletteUi {

class Overlay final : public ImGui::Layer {
    ImGui::RefCountedTexture panel_;
    ImGui::RefCountedTexture arrow_;
    bool loading_{};
    View popup_;
    bool was_open_{};
    float slide_frame_{};

    struct SlideKey {
        float x;
        float opacity;
    };
    // The stock Skill window's fl_in_right track. fl_out_right reverses it.
    static constexpr std::array slide_keys{
        SlideKey{20, 0}, SlideKey{12.8f, 92}, SlideKey{7.2f, 164},
        SlideKey{3.2f, 215}, SlideKey{0.8f, 246}, SlideKey{0, 256},
    };

    static void Label(ImDrawList& draw, ImVec2 at, float size, const char* text, int alpha = 255) {
        const float stroke = size / 15;
        auto* font = ImGui::GetFont();
        for (const auto offset : {ImVec2{-stroke, 0}, ImVec2{stroke, 0},
                                  ImVec2{0, -stroke}, ImVec2{0, stroke}}) {
            draw.AddText(font, size, {at.x + offset.x, at.y + offset.y}, IM_COL32(10, 9, 8, alpha), text);
        }
        draw.AddText(font, size, at, IM_COL32(245, 244, 240, alpha), text);
    }

public:
    void Draw() override {
        if (!JStarsColorPalette::enabled) return;
        if (!loading_) {
            panel_ = ImGui::RefCountedTexture::DecodePngTexture(std::move(JStarsColorPalette::art.panel));
            arrow_ = ImGui::RefCountedTexture::DecodePngTexture(std::move(JStarsColorPalette::art.arrow));
            loading_ = true;
        }
        const bool ready = panel_ && arrow_;
        art_ready.store(ready, std::memory_order_release);
        if (!ready) return;
        const auto view = Display();
        if (!view.available) {
            was_open_ = false;
            slide_frame_ = 0;
            return;
        }

        const auto& viewport = *ImGui::GetMainViewport();
        const float scale = std::min(viewport.Size.x / 1280, viewport.Size.y / 720);
        const ImVec2 origin{viewport.Pos.x + (viewport.Size.x - 1280 * scale) / 2,
                            viewport.Pos.y + (viewport.Size.y - 720 * scale) / 2};
        const auto at = [&](float x, float y) -> ImVec2 {
            return {origin.x + x * scale, origin.y + y * scale};
        };
        auto& draw = *ImGui::GetForegroundDrawList();

        if (view.open) popup_ = view;
        if (view.open == was_open_) {
            const float advance = ImGui::GetIO().DeltaTime * 30.0f;
            slide_frame_ = std::clamp(slide_frame_ + (view.open ? advance : -advance),
                                      0.0f, float(slide_keys.size() - 1));
        }
        was_open_ = view.open;
        if (slide_frame_ == 0) return;

        const auto key = std::min(size_t(slide_frame_), slide_keys.size() - 2);
        const auto weight = slide_frame_ - float(key);
        const auto x_offset = std::lerp(slide_keys[key].x, slide_keys[key + 1].x, weight);
        const auto opacity = std::lerp(slide_keys[key].opacity, slide_keys[key + 1].opacity, weight) / 256;
        const int alpha = int(opacity * 255 + 0.5f);
        const auto tint = IM_COL32(255, 255, 255, alpha);
        const auto panel_at = [&](float x, float y) { return at(x + x_offset, y); };
        draw.AddRectFilled(at(620, 135), at(1150, 605), IM_COL32(0, 0, 0, int(opacity * 125)));
        draw.AddImage(panel_.GetTexture().im_id, panel_at(739, 251), panel_at(1029, 491),
                      {0, 0}, {1, 1}, tint);

        const int count = JStarsColorPalette::Count(popup_.character);
        if (!count) return;
        if (count > 1) {
            const auto texture = arrow_.GetTexture().im_id;
            draw.AddImage(texture, panel_at(750, 375), panel_at(768, 396), {1, 0}, {0, 1}, tint);
            draw.AddImage(texture, panel_at(1000, 375), panel_at(1018, 396), {0, 0}, {1, 1}, tint);
        }

        const auto colors = JStarsColorPalette::Swatches(popup_.character, popup_.preset);
        for (size_t index = 0; index < colors.size(); ++index) {
            const auto rgba = JStarsColorPalette::DisplaySwatch(colors[index]);
            const float x = 789 + 48 * index;
            const auto top = panel_at(x, 362);
            const auto bottom = panel_at(x + 46, 408);
            draw.AddRectFilled(top, bottom, IM_COL32(rgba >> 24, (rgba >> 16) & 255,
                                                    (rgba >> 8) & 255, int((rgba & 255) * opacity)));
            draw.AddRect(top, bottom, IM_COL32(14, 11, 8, alpha), 0, std::max(1.0f, scale));
        }
        if (popup_.save_failed) Label(draw, panel_at(806, 432), 14 * scale, "Could not save palette", alpha);
    }
};

} // namespace JStarsColorPaletteUi
