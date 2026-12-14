#pragma once

// The colours the shared windows (WindowLayer.h) draw with. Each plugin is its own binary, so each has its own palette: the defaults are
// Trado's theme (Source/Theme.h, so Trado sets nothing); Casal sets its own at start (casal/src/CasalEditor.cpp). Message thread only.
#include <juce_graphics/juce_graphics.h>

namespace trado::ui
{
struct Palette
{
    juce::Colour background { 0xff17171b }, panel { 0xff24242b }, panelRaised { 0xff2f2f38 }, text { 0xffe6e6ea }, textDim { 0xff8d8d98 },
                 accent { 0xffe8a33d };
};

inline Palette& palette()
{
    static Palette p;
    return p;
}
} // namespace trado::ui
