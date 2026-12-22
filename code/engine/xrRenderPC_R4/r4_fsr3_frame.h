// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR frame hook-up of the R4 renderer
// ( Native AA: render size = output size, Screen Space Shaders on ). The engine calls these 4
// functions; the FSR session itself is r4_fsr3.h. Console ( xrRenderCommon\xrRender_console.cpp ):
// r__upscaler, r__fsr_sharpness, r__fsr_jitter, r__fsr_lanczos, r__fsr_debug and AMD's 5 tuning
// values. All functions run on the render thread.
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - підключення FSR до кадру рендера R4
// ( Native AA: розмір рендера = розмір виводу, Screen Space Shaders увімкнено ). Рушій викликає ці
// 4 функції; сама сесія FSR - r4_fsr3.h. Консоль ( xrRenderCommon\xrRender_console.cpp ):
// r__upscaler, r__fsr_sharpness, r__fsr_jitter, r__fsr_lanczos, r__fsr_debug і 5 значень
// налаштування AMD. Усі функції працюють у потоці рендера.
#pragma once

class CRenderTarget;

// CRender::OnFrame, once per frame before the frame is drawn: decides whether FSR runs in this
// frame, creates or releases the session and our 2 textures, gives AMD the tuning values and picks
// the sub-pixel shift of this frame ( AMD's Halton sequence, 8 phases for Native AA ).
// CRender::OnFrame, один раз за кадр до його малювання: вирішує, чи працює FSR у цьому кадрі,
// створює або звільняє сесію і наші 2 текстури, передає AMD значення налаштування і вибирає
// субпіксельний зсув цього кадру ( послідовність Halton від AMD, 8 фаз для Native AA ).
void r4_fsr3_frame_begin();

// CRenderTarget::phase_combine, after the scene and the transparent objects, before phase_bloom:
// FSR reads rt_Generic_0, a copy of the depth buffer and the SSS motion vectors, and its result is
// copied back into rt_Generic_0. True = rt_Generic_0 holds the FSR frame ( the SSS TAA is then
// skipped ). False = the frame stays as it is. After this call nothing in the frame is shifted.
// CRenderTarget::phase_combine, після сцени і прозорих об'єктів, до phase_bloom: FSR читає
// rt_Generic_0, копію буфера глибини і вектори руху SSS, а його результат копіюється назад у
// rt_Generic_0. True = rt_Generic_0 містить кадр FSR ( тоді TAA SSS пропускається ). False = кадр
// лишається як є. Після цього виклику ніщо в кадрі не зсувається.
bool r4_fsr3_frame_run(CRenderTarget& target);

// The binder of ssfx_jitter ( xrRenderCommon\Blender_Recorder_StandartBinding.cpp ): true while the
// FSR shift of this frame applies ( never in the 3D scope lens pass, never after r4_fsr3_frame_run );
// clip_x, clip_y = the shift in clip space, the vertex shader multiplies it by w
// ( screenspace_mvectors.h, ssfx_taa_jitter ).
// Прив'язка ssfx_jitter ( xrRenderCommon\Blender_Recorder_StandartBinding.cpp ): true, поки діє
// зсув FSR цього кадру ( ніколи в проході лінзи 3D-прицілу, ніколи після r4_fsr3_frame_run );
// clip_x, clip_y = зсув у просторі відсікання, вершинний шейдер множить його на w
// ( screenspace_mvectors.h, ssfx_taa_jitter ).
bool r4_fsr3_frame_jitter(float* clip_x, float* clip_y);

// CRender::destroy and CRender::reset_begin: the session and our textures are released before the
// engine destroys its render targets or the device. The next frame creates them again while FSR is on.
// CRender::destroy і CRender::reset_begin: сесія і наші текстури звільняються до того, як рушій
// знищить свої цілі рендера або пристрій. Наступний кадр створює їх знову, поки FSR увімкнено.
void r4_fsr3_frame_release();
