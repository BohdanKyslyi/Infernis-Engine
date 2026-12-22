// Written by Ivan Danko, 2026-12-09: FSR step, stage 2 - the two sizes of the R4 frame ( r4_scale.h ).
// Створено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - два розміри кадру R4 ( r4_scale.h ).
#include "stdafx.h"

#include "r4_scale.h"

namespace {
// True from r4_scale_render_begin() to r4_scale_upscale_done().
// True від r4_scale_render_begin() до r4_scale_upscale_done().
bool render_phase = false;
} // namespace

// Part 2-1: the render size is the screen size ( no upscaler reduces it yet ).
// Частина 2-1: розмір рендера - розмір екрана ( жоден апскейлер його ще не зменшує ).
u32 r4_scale_render_w() { return Device.dwWidth; }
u32 r4_scale_render_h() { return Device.dwHeight; }

u32 r4_scale_display_w() { return Device.dwWidth; }
u32 r4_scale_display_h() { return Device.dwHeight; }

u32 r4_scale_w() { return render_phase ? r4_scale_render_w() : r4_scale_display_w(); }
u32 r4_scale_h() { return render_phase ? r4_scale_render_h() : r4_scale_display_h(); }

void r4_scale_render_begin() { render_phase = true; }
void r4_scale_upscale_done() { render_phase = false; }
