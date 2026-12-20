/*
    Copyright (C) 2012-2026 Twilight Finland 3D Oy Ltd. All rights reserved.
*/
#pragma once

#include <algorithm>

namespace iris
{
    struct Rect
    {
        int x, y, w, h;

        Rect fit(int width, int height) const
        {
            if (w <= 0 || h <= 0 || width <= 0 || height <= 0)
                return {};
            const float scale = std::min(float(w) / width, float(h) / height);
            const int fw = int(width * scale + 0.5f);
            const int fh = int(height * scale + 0.5f);
            return { x + (w - fw) / 2, y + (h - fh) / 2, fw, fh };
        }

        bool contains(int px, int py) const
        {
            return px >= x && px < x + w && py >= y && py < y + h;
        }
    };
}
