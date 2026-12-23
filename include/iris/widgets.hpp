/*
    Copyright (C) 2012-2026 Twilight Finland 3D Oy Ltd. All rights reserved.
*/
#pragma once

#include <iris/canvas.hpp>
#include <mango/filesystem/path.hpp>
#include <mango/vulkan/font.hpp>
#include <string_view>

namespace iris
{
    using Color = math::float32x4;

    struct Palette
    {
        bool hdr = false;
        Color ink { 0.008f, 0.007f, 0.014f, 1 };
        // SDR UI values are authored for the renderer's Reinhard resolve.
        Color white = hdr ? Color(0.82f, 0.82f, 0.90f, 1) : Color(1.6f, 1.6f, 1.75f, 1);
        Color muted { 0.51f, 0.52f, 0.70f, 1 };
        Color yellow = hdr ? Color(1.0f, 0.81f, 0.005f, 1) : Color(5.0f, 2.8f, 0.005f, 1);
        Color panel { 0.041f, 0.038f, 0.059f, 1 };
        Color idle { 0.093f, 0.088f, 0.127f, 1 };
        Color hover { 0.18f, 0.17f, 0.25f, 1 };
        Color quiet { 0.23f, 0.22f, 0.30f, 1 };
        Color mint = hdr ? Color(0.39f, 0.78f, 0.51f, 1) : Color(0.58f, 2.45f, 0.96f, 1);
        Color lavender = hdr ? Color(0.56f, 0.50f, 0.83f, 1) : Color(1.12f, 0.94f, 3.2f, 1);
        Color disabledField = lavender * 0.22f + panel * 0.78f;
    };

    // Keep one scrollbar per scrollable region. Layout and input use the
    // same units as the content (rows, logical units or pixels).
    struct Scrollbar
    {
        enum class Event { Press, Move, Release };

        Rect track {};
        Rect thumb {};
        int grab = 0;
        bool held = false;

        double offset = 0;
        double limit = 0;

        bool hot(int x, int y) const;
        bool input(Event event, int x, int y);
        void place(Rect area, double value, double visible, double maximum, int minThumb);

        // Low-level normalized interface.
        void place(Rect area, float position, float portion, int minThumb);
        bool press(int x, int y, float& position);
        bool drag(int x, int y, float& position);
        void release();
    };

    class Widgets : private NonCopyable
    {
    public:
        Canvas canvas;
        Palette colors;

        Widgets(Device device, const filesystem::Path& data, std::string_view font,
                std::span<const char* const> icons = {});
        void begin(VkCommandBuffer cmd, VkExtent2D size, VkImageView scene, VkImageView camera,
                   float scale, bool hdr, int x, int y);
        vulkan::RenderTarget& end(VkCommandBuffer cmd, VkExtent2D size, u32 frameIndex);

        int px(int units) const;
        bool hot(Rect r) const { return r.contains(mouseX, mouseY); }
        void label(int x, int center, std::string_view value, Color color,
                   int points = 13, bool centered = false);
        void caption(Rect r, std::string_view value, Color color, int points = 13);
        void button(Rect r, std::string_view name, bool active, bool enabled = true, int points = 13);
        void toggle(Rect r, std::string_view name, bool checked);
        void number(Rect r, float value, bool enabled);
        int numberStep(Rect r, int x) const;
        void scrollbar(const Scrollbar& bar);
        void scrollbar(Scrollbar& bar, Rect track, double offset, double visible, double limit);

    private:
        vulkan::FontRenderer text;
        vulkan::Font font;
        float dpi = 1;
        int mouseX = -1;
        int mouseY = -1;
    };
}
