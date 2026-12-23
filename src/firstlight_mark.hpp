#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

namespace ui {
// FirstLight sunrise. The arc, rising sun and three reflections share the
// same geometry in the window, the empty preview and all Windows icons.
inline void mark(Gdiplus::Graphics& g, float x, float y, float width,
                 Gdiplus::ARGB ink, Gdiplus::ARGB accent) {
    using namespace Gdiplus;
    const auto state = g.Save();
    g.TranslateTransform(x, y);
    g.ScaleTransform(width / 100.f, width / 100.f);
    Pen orbit(Color(ink), 11.f);
    SolidBrush light{Color(accent)}, horizon{Color(ink)};
    g.DrawArc(&orbit, -35.f, -35.f, 70.f, 70.f, 196.f, 148.f);
    g.FillEllipse(&light, -11.f, -24.f, 22.f, 22.f);
    g.FillRectangle(&horizon, -50, 5, 100, 10);
    g.FillRectangle(&horizon, -33, 22, 66, 9);
    g.FillRectangle(&horizon, -15, 38, 30, 8);
    g.Restore(state);
}
}
