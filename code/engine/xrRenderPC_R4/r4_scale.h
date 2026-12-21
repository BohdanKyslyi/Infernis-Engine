// Written by Ivan Danko, 2026-12-09: FSR step, stage 2 ( KB fsr_stage2.md ) - the two sizes of the R4 frame, one
// layer for FSR and DLSS. The render size = the size of the scene before the upscaler; the display size = the size of
// the swap chain and of every pass after the upscaler. In CRender::Render(), from r4_scale_render_begin() to the
// upscale point ( r4_scale_upscale_done(), CRenderTarget::phase_combine ), the frame phase is "render"; at every other
// moment it is "display". Every size of the frame code and of the shader binders ( screen_res, pos_decompression_params,
// pos_decompression_params2, scope_lens_size ) is the size of the phase. Stage 2, part 2-1: no upscaler reduces the
// render size yet, so both sizes are the screen size ( Device.dwWidth / Device.dwHeight ) and every value is the one
// the engine used before this layer. All functions run on the render thread.
// Створено (Ivan Danko, 2026-12-09): етап FSR, крок 2 ( база знань fsr_stage2.md ) - два розміри кадру R4, один шар
// для FSR і DLSS. Розмір рендера = розмір сцени до апскейлера; розмір виводу = розмір swap chain і кожного проходу
// після апскейлера. У CRender::Render(), від r4_scale_render_begin() до точки апскейлу ( r4_scale_upscale_done(),
// CRenderTarget::phase_combine ), фаза кадру - "рендер"; у кожну іншу мить - "вивід". Кожен розмір коду кадру та
// прив'язок шейдерів ( screen_res, pos_decompression_params, pos_decompression_params2, scope_lens_size ) - розмір
// фази. Крок 2, частина 2-1: жоден апскейлер ще не зменшує розмір рендера, тож обидва розміри - розмір екрана
// ( Device.dwWidth / Device.dwHeight ), і кожне значення - те, що рушій брав до цього шару. Усі функції працюють у
// потоці рендера.
#pragma once

// The render size: the scene before the upscaler.
// Розмір рендера: сцена до апскейлера.
u32 r4_scale_render_w();
u32 r4_scale_render_h();

// The display size: the swap chain, every pass after the upscaler, the interface.
// Розмір виводу: swap chain, кожен прохід після апскейлера, інтерфейс.
u32 r4_scale_display_w();
u32 r4_scale_display_h();

// The size of the current frame phase: the render size from r4_scale_render_begin() to r4_scale_upscale_done(), the
// display size at every other moment.
// Розмір поточної фази кадру: розмір рендера від r4_scale_render_begin() до r4_scale_upscale_done(), розмір виводу в
// кожну іншу мить.
u32 r4_scale_w();
u32 r4_scale_h();

// CRender::Render(), after its early returns ( menu, no level, the first frame after a reset ): phase = render. Each
// Render() call does it: the 3D scope lens pass and the main pass.
// CRender::Render(), після його ранніх виходів ( меню, немає рівня, перший кадр після скидання ): фаза = рендер. Так
// робить кожен виклик Render(): прохід лінзи 3D-прицілу і основний прохід.
void r4_scale_render_begin();

// The upscale point ( CRenderTarget::phase_combine, after FSR ) and the end of CRender::Render(): phase = display.
// Точка апскейлу ( CRenderTarget::phase_combine, після FSR ) і кінець CRender::Render(): фаза = вивід.
void r4_scale_upscale_done();
