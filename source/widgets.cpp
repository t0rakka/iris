/*
    Copyright (C) 2012-2026 Twilight Finland 3D Oy Ltd. All rights reserved.
*/
#include <iris/widgets.hpp>
#include <mango/core/exception.hpp>
#include <algorithm>
#include <cmath>

namespace iris
{
    Widgets::Widgets(Device device, const filesystem::Path& data, std::string_view fontName,
                     std::span<const char* const> icons)
        : canvas(device, data, icons)
        , text(vulkan::FontRenderer::CreateInfo { device.physical, device.logical,
            device.queue, device.queueFamily, &device.allocator })
        , font(text.load(data, std::string(fontName)))
    {
        if (!font)
            MANGO_EXCEPTION("[ui] Cannot load {}", fontName);
    }

    void Widgets::begin(VkCommandBuffer cmd, VkExtent2D size, VkImageView scene, VkImageView camera,
                        float scale, bool hdr, int x, int y)
    {
        if (canvas.begin(cmd, size, scene, camera))
        {
            text.resize(size);
            text.bindTarget(canvas.target().view(), false);
        }
        text.beginFrame();
        dpi = scale;
        colors = Palette { hdr };
        mouseX = x;
        mouseY = y;
    }

    vulkan::RenderTarget& Widgets::end(VkCommandBuffer cmd, VkExtent2D size, u32 frameIndex)
    {
        text.encode(cmd, { canvas.target().view(), size, frameIndex });
        return canvas.target();
    }

    int Widgets::px(int units) const
    {
        return int(std::round(units * dpi));
    }

    void Widgets::label(int x, int center, std::string_view value, Color color, int points, bool centered)
    {
        vulkan::TextStyle style;
        style.color = color;
        style.pixelHeight = float(px(points));
        // Linear-light blending makes partially covered dark strokes look
        // thin against a bright fill. Increase ink coverage at small sizes
        // without changing glyph advances or the weight of light labels.
        if (color.x == colors.ink.x && color.y == colors.ink.y && color.z == colors.ink.z)
        {
            float small = std::clamp((20.0f - style.pixelHeight) / 7.0f, 0.0f, 1.0f);
            style.stemDarkening = 1.0f + 2.8f * small;
        }
        style.hinting = vulkan::FontHinting::Light;
        if (centered)
            x -= int(text.textWidth(font, value, style) / 2);
        const float top = float(center) - text.lineHeight(font, style) * 0.5f;
        auto cursor = text.cursorTopLeft(font, float(x), std::round(top), style);
        text.draw(cursor, font, value, style);
    }

    void Widgets::caption(Rect r, std::string_view value, Color color, int points)
    {
        if (r.w <= 0 || r.h <= 0)
            return;
        vulkan::TextStyle style;
        style.pixelHeight = float(px(points));
        style.hinting = vulkan::FontHinting::Light;
        const int center = r.y + r.h / 2;
        if (text.textWidth(font, value, style) <= r.w)
        {
            label(r.x, center, value, color, points);
            return;
        }

        const float available = r.w - text.textWidth(font, "…", style);
        if (available < 0)
            return;
        size_t lo = 0, hi = value.size();
        while (lo < hi)
        {
            size_t mid = (lo + hi + 1) / 2;
            while (mid < value.size() && (value[mid] & 0xc0) == 0x80)
                ++mid;
            if (text.textWidth(font, value.substr(0, mid), style) <= available)
                lo = mid;
            else
            {
                hi = mid - 1;
                while (hi > lo && (value[hi] & 0xc0) == 0x80)
                    --hi;
            }
        }
        label(r.x, center, std::string(value.substr(0, lo)) + "…", color, points);
    }

    void Widgets::button(Rect r, std::string_view name, bool active, bool enabled, int points)
    {
        canvas.draw(r, active ? colors.yellow : enabled && hot(r) ? colors.hover : colors.idle, std::max(1, px(1)));
        label(r.x + r.w / 2, r.y + r.h / 2, name, active ? colors.ink : enabled ? colors.white : colors.quiet, points, true);
    }

    void Widgets::toggle(Rect r, std::string_view name, bool checked)
    {
        canvas.draw(r, hot(r) ? colors.hover : colors.idle, std::max(1, px(1)));
        canvas.draw({ r.x + px(8), r.y + px(7), px(13), px(13) }, colors.ink);
        if (checked)
            canvas.draw({ r.x + px(10), r.y + px(9), px(9), px(9) }, colors.yellow);
        label(r.x + px(30), r.y + r.h / 2, name, colors.white);
    }

    void Scrollbar::place(Rect area, float position, float portion, int minThumb)
    {
        track = area;
        portion = std::clamp(portion, 0.0f, 1.0f);
        position = std::clamp(position, 0.0f, 1.0f);
        if (area.w <= 0 || area.h <= 0 || portion >= 1.0f)
        {
            thumb = {};
            return;
        }

        const int thumbH = std::min(area.h, std::max(minThumb, int(std::lround(area.h * portion))));
        const int travel = std::max(0, area.h - thumbH);
        const int top = area.y + int(std::lround(travel * position));
        thumb = { area.x, top, area.w, thumbH };
    }

    bool Scrollbar::press(int x, int y, float& position)
    {
        if (thumb.w <= 0 || thumb.h <= 0 || !track.contains(x, y))
            return false;
        held = true;
        grab = thumb.contains(x, y) ? y - thumb.y : thumb.h / 2;
        return drag(x, y, position);
    }

    bool Scrollbar::drag(int x, int y, float& position)
    {
        if (!held || thumb.h <= 0)
            return false;
        const int travel = std::max(0, track.h - thumb.h);
        const int top = std::clamp(y - grab, track.y, track.y + travel);
        position = travel > 0 ? float(top - track.y) / float(travel) : 0.0f;
        thumb.y = top;
        return true;
    }

    void Scrollbar::release()
    {
        held = false;
        grab = 0;
    }

    void Widgets::scrollbar(const Scrollbar& bar)
    {
        if (bar.thumb.w <= 0 || bar.thumb.h <= 0)
            return;
        const bool hot = bar.held || bar.track.contains(mouseX, mouseY);
        canvas.draw(bar.track, colors.idle);
        canvas.draw(bar.thumb, hot ? colors.white : colors.muted);
    }

    int Widgets::numberStep(Rect r, int x) const
    {
        const int end = px(24);
        return x < r.x + end ? -1 : x >= r.x + r.w - end ? 1 : 0;
    }

    void Widgets::number(Rect r, float value, bool enabled)
    {
        const int mid = r.y + r.h / 2;
        const int end = px(24);
        canvas.draw(r, enabled ? colors.lavender : colors.disabledField);
        label(r.x + r.w / 2, mid, fmt::format("{:.5g}", value), enabled ? colors.ink : colors.muted, 13, true);
        button({ r.x, r.y, end, r.h }, "−", false, enabled);
        button({ r.x + r.w - end, r.y, end, r.h }, "+", false, enabled);
    }
}
