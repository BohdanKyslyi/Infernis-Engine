#include "stdafx.h"

#include "xrRenderCommon/light.h"
#include "xrRenderCommon/Light_Package.h"
// Written by Ivan Danko, 2026-12-08: r4_gpu_sub_mark - the GPU sub-parts of the passes below ( a measurement )
// Створено (Ivan Danko, 2026-12-08): r4_gpu_sub_mark - під-ділянки GPU проходів нижче ( замір )
#include "r4_frame_parts.h"

#include <algorithm>

// Screen Space Shaders render passes, ported from Monolith:
//   Layers\xrRender\rendertarget_phase_blur.cpp   - SSR, volumetric blur, water, SSS, fog, motion,
//                                                   and phase_blur itself ( end of this file )
//   Layers\xrRender\rendertarget_phase_dof.cpp    - depth of field ( end of this file )
//   Layers\xrRender\rendertarget_phase_smaa.cpp   - TAA
//   Layers\xrRenderPC_R4\r4_rendertarget_phase_ssao.cpp  - AO and indirect light
//   Layers\xrRenderPC_R4\r4_rendertarget_phase_rain.cpp  - rain refraction
//   Layers\xrRenderPC_R4\r4_rendertarget_phase_bloom.cpp - bloom
// They are kept together in one file so that Infernis's own SSAO, rain and bloom passes stay
// untouched. phase_blur and phase_dof are Monolith's own passes rather than SSFX ones, but SSFX
// depends on both: phase_blur fills rt_blur_2 for the SSFX bloom and depth of field, and
// phase_dof is the pass that runs the SSFX depth_of_field.ps. Monolith's phase_smaa is not SSFX
// and is not here.

// Edited by Ivan Danko, 2026-12-03: every CopyResource in this file takes rt->pSurface instead of
// rt->pTexture->surface_get(). surface_get() adds a reference to the texture ( dx10SH_Texture.cpp ),
// and nothing released it, so each copy left two extra references each time it ran. rt->pSurface is
// the same texture ( dx10SH_RT.cpp: pTexture->surface_set(pSurface) ) without the extra reference.
// Змінено (Ivan Danko, 2026-12-03): кожен CopyResource у цьому файлі бере rt->pSurface замість
// rt->pTexture->surface_get(). surface_get() додає посилання на текстуру ( dx10SH_Texture.cpp ), і ніхто
// його не звільняв, тож кожне копіювання щоразу залишало два зайві посилання. rt->pSurface - та сама
// текстура ( dx10SH_RT.cpp: pTexture->surface_set(pSurface) ) без зайвого посилання.

// --------------------------------------------------------------------------------------------
// SSS light slots
//
// Monolith keeps the slot table and its release callback inside phase_ssfx_sss_ext as a function
// static plus a lambda. A captureless lambda decays to a __cdecl function pointer, and
// FastDelegate1::bind wants __stdcall, which does not compile on a 32 bit build - so the same two
// objects live at file scope here, with the callback declared __stdcall. Behaviour is unchanged.
static light* ssfx_sss_light_slot[8] = {};

static void xr_stdcall ssfx_sss_on_light_destroy(light* l) {
    for (int i = 0; i < 8; i++) {
        if (ssfx_sss_light_slot[i] == l)
            ssfx_sss_light_slot[i] = nullptr;
    }
}

IC bool ssfx_sort_lights(light* i, light* j) {
    return (i->distance < j->distance && i->sss_priority < j->sss_priority);
}

// --------------------------------------------------------------------------------------------
// Screen space reflections
void CRenderTarget::phase_ssfx_ssr() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    float ScaleFactor = std::min(std::max(ps_ssfx_ssr.x, 1.0f), 2.0f);

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    // GLOSS /////////////////////////////////////////////////////////////////
    u_setrt(rt_ssfx_temp3, 0, 0, HW.pBaseZB);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_ssr->E[5]);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    // Written by Ivan Danko, 2026-12-08: a measurement - the gloss pass of the reflections ends here
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчується прохід блиску відображень
    r4_gpu_sub_mark("SSS SSR, gloss");

    p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);

    float scale_X = w / ScaleFactor;
    float scale_Y = h / ScaleFactor;

    // SSR ///////////////////////////////////////////////////////////////////
    u_setrt(rt_ssfx, 0, 0, HW.pBaseZB);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    if (ScaleFactor > 1.0f)
        set_viewport_size(HW.pContext, scale_X, scale_Y);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_ssr->E[0]);
    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);
    RCache.set_c("cam_pos", ::Random.randF(-1.0, 1.0), ::Random.randF(-1.0, 1.0), 0.0f, 0.0f);

    RCache.set_c("ssr_setup", ps_ssfx_ssr);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // COPY SSR RESULT ( ACC ) ///////////////////////////////////////////////
    HW.pContext->CopyResource(rt_ssfx_ssr->pSurface, rt_ssfx->pSurface);
    // Written by Ivan Danko, 2026-12-08: a measurement - the rays of the reflections + their copy end here
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються промені відображень + їх копія
    r4_gpu_sub_mark("SSS SSR, rays");

    {
        // BLUR PHASE 1 //////////////////////////////////////////////////////
        u_setrt(rt_ssfx_temp, 0, 0, HW.pBaseZB);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_ssr->E[1]);
        RCache.set_c("blur_params", 1.0, 0.0, scale_X, scale_Y);
        RCache.set_c("ssr_setup", ps_ssfx_ssr);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

        // BLUR PHASE 2 //////////////////////////////////////////////////////
        u_setrt(rt_ssfx_temp2, 0, 0, HW.pBaseZB);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_ssr->E[2]);
        RCache.set_c("blur_params", 0.0, 1.0, w, h);
        RCache.set_c("ssr_setup", ps_ssfx_ssr);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
    // Written by Ivan Danko, 2026-12-08: a measurement - the two blur passes end here; the mark "SSS SSR"
    // ( r4_rendertarget_phase_combine.cpp ) then holds the combine alone
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються два проходи розмиття; позначка "SSS SSR"
    // ( r4_rendertarget_phase_combine.cpp ) тоді містить лише зведення
    r4_gpu_sub_mark("SSS SSR, blur");

    // COMBINE ///////////////////////////////////////////////////////////////
    if (ScaleFactor > 1.0f)
        set_viewport_size(HW.pContext, w, h);

    p1.set(1.0f, 1.0f);

    if (!RImplementation.o.dx10_msaa)
        u_setrt(rt_Generic_0, nullptr, nullptr, nullptr);
    else
        u_setrt(rt_Generic_0_r, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_ssr->E[3]);
    RCache.set_c("ssr_setup", ps_ssfx_ssr);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

// --------------------------------------------------------------------------------------------
// Volumetric light blur
void CRenderTarget::phase_ssfx_volumetric_blur() {
    // rt_Generic_2 holds whatever was left there if no volumetric was written, so clear it.
    if (!m_bHasActiveVolumetric) {
        FLOAT ColorRGBA[4] = { 0.0, 0.0, 0.0, 0.0 };
        HW.pContext->ClearRenderTargetView(rt_Generic_2->pRT, ColorRGBA);
    }

    if (!m_bHasActiveVolumetric_spot) {
        FLOAT ColorRGBA[4] = { 0.0, 0.0, 0.0, 0.0 };
        HW.pContext->ClearRenderTargetView(rt_ssfx_volumetric->pRT, ColorRGBA);
        return;
    }

    // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - the test of "r__vol_depth_cut 2": the lamps'
    // volumetric buffer before the blur holds only the points the cut drops, so every value must be 0
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - перевірка "r__vol_depth_cut 2": буфер об'ємного
    // світла ламп перед розмиттям містить лише точки, які відкидає зріз, тож кожне значення має бути 0
    if (ssfx_vol_cut == 2)
        ssfx_volumetric_depth_test();

    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    FVF::TL* pv;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    // Volumetric always at 1/8 res
    set_viewport_size(HW.pContext, w / 8, h / 8);

    ref_rt* rt_VolBlur[2] = { &rt_ssfx_volumetric_tmp, &rt_ssfx_volumetric };
    int pixelsize[4] = { 0, 1, 1, 2 }; // half pixel + pixelsize
    float pixelscale[4] = { 2.0f, 0.5f, 2.0f, 0.5f };

    // BLUR //////////////////////////////////////////////////////////////////
    for (int b = 0; b < 4; b++) {
        u_setrt(*rt_VolBlur[b % 2], 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
        pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
        pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
        pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_volumetric_blur->E[b % 2]);
        RCache.set_c("blur_setup", w / 8, h / 8, (float)pixelsize[b], pixelscale[b]);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    set_viewport_size(HW.pContext, w, h);

    // COMBINE ///////////////////////////////////////////////////////////////
    u_setrt(rt_ssfx_accum, 0, 0, NULL);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_volumetric_blur->E[5]);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    HW.pContext->CopyResource(rt_Generic_2->pSurface,
                              rt_ssfx_accum->pSurface);
}

// --------------------------------------------------------------------------------------------
// Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - the depth cut of the lamps' volumetric light
// ( "r__vol_depth_cut", KB gpu_frame.md "Design V1" ). accum_volumetric.ps adds exactly 0 for a slice point behind
// the scene: occ *= _depth < Postc.z ? 0 : 1, with _depth = s_position.z at the point's screen texel and
// Postc.z = z * m_P._33 + m_P._43 ( z = the point's view depth ). The fill writes, for each 1/8 pixel, the hardware
// depth of a view depth a little beyond that compare for every s_position texel the shader can read there ( 2 x 2,
// shader ssfx_volumetric_depth.ps ); the volumetric draws test against it ( LESSEQUAL ), so the GPU drops, before
// the pixel shader, only points that add 0: the additive sum, and the picture, stay the same bit for bit. Sky in a
// texel = depth 1 ( no cut ). Mode 2 ( GREATER ) draws only the dropped points; the test counts what they added.
// Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - зріз глибиною об'ємного світла ламп
// ( "r__vol_depth_cut", база gpu_frame.md "Design V1" ). accum_volumetric.ps додає рівно 0 для точки зрізу за
// сценою: occ *= _depth < Postc.z ? 0 : 1, де _depth = s_position.z у текселі точки на екрані, а
// Postc.z = z * m_P._33 + m_P._43 ( z = глибина точки у виді ). Заповнення пише для кожного пікселя 1/8 апаратну
// глибину глибини виду трохи далі за це порівняння для кожного текселя s_position, який шейдер може там прочитати
// ( 2 x 2, шейдер ssfx_volumetric_depth.ps ); проходи об'ємного світла перевіряють глибину проти неї ( LESSEQUAL ),
// тож GPU до піксельного шейдера відкидає лише точки, що додають 0: сума ( додавання ) і картинка ті самі побітно.
// Небо в текселі = глибина 1 ( без зрізу ). Режим 2 ( GREATER ) малює лише відкинуті точки; перевірка рахує, що
// вони додали.
extern int ps_r__vol_depth_cut;

void CRenderTarget::ssfx_volumetric_depth_fill() {
    ssfx_vol_cut = 0;
    if (ps_r__vol_depth_cut <= 0 || RImplementation.o.dx10_msaa || !rt_ssfx_volumetric_depth ||
        !s_ssfx_volumetric_blur || !s_ssfx_volumetric_blur->E[4])
        return;

    // Only the usual perspective ( z does not depend on x, y; w = the view depth ), else no cut
    // Лише звичайна перспектива ( z не залежить від x, y; w = глибина виду ), інакше без зрізу
    const Fmatrix& P = Device.mProject;
    if (P._13 != 0.0f || P._23 != 0.0f || P._14 != 0.0f || P._24 != 0.0f || P._34 != 1.0f || P._44 != 0.0f ||
        P._33 <= 0.0f)
        return;

    u32 Offset = 0;
    const u32 C = color_rgba(0, 0, 0, 255);
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    const float w = float(r4_scale_w());
    const float h = float(r4_scale_h());

    HW.pContext->ClearDepthStencilView(rt_ssfx_volumetric_depth->pZRT, D3D_CLEAR_DEPTH | D3D_CLEAR_STENCIL, 1.0f, 0);
    u_setrt(rt_ssfx_volumetric_depth->dwWidth, rt_ssfx_volumetric_depth->dwHeight, NULL, NULL, NULL,
            rt_ssfx_volumetric_depth->pZRT);
    RCache.set_RT(NULL, 3);
    set_viewport_size(HW.pContext, w / 8, h / 8);

    // The full-screen quad of phase_ssfx_volumetric_blur / Повноекранний чотирикутник phase_ssfx_volumetric_blur
    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // After set_Element ( its state would undo these ): no stencil, no scissor, depth on ( element 4: ALWAYS, write )
    // Після set_Element ( його стан скасував би це ): без трафарету, без ножиць, глибина ввімк. ( елемент 4: ALWAYS,
    // запис )
    RCache.set_Element(s_ssfx_volumetric_blur->E[4]);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);
    RCache.set_Scissor(0);
    RCache.set_Z(TRUE);
    RCache.set_c("vol_depth_setup", w / 8, h / 8, P._33, P._43);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    ssfx_vol_cut = ps_r__vol_depth_cut;
}

// Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - the size of a 16 bit float, for the test below
// Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - величина 16-бітного дійсного числа, для перевірки нижче
static float ssfx_vol_half_abs(u16 v) {
    const u32 e = (v >> 10) & 0x1Fu;
    const u32 m = v & 0x3FFu;
    if (!e)
        return float(m) * (1.0f / 16777216.0f); // subnormal: m * 2^-24
    const u32 bits = ((e + 112u) << 23) | (m << 13); // exponent e - 15 + 127
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - the test of "r__vol_depth_cut 2". The lamps'
// volumetric buffer then holds only what the dropped points added; every 30th call it is copied to a CPU copy and
// every 16 bit value is checked: not 0 ( not +0 / -0 ) = a dropped point that was not 0. Every 10 reads one log
// line; it must show 0 and 0. Only for the test: the read waits for the GPU.
// Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - перевірка "r__vol_depth_cut 2". Буфер об'ємного світла
// ламп тоді містить лише те, що додали відкинуті точки; кожен 30-й виклик він копіюється в копію для процесора, і
// кожне 16-бітне значення перевіряється: не 0 ( не +0 / -0 ) = відкинута точка, яка не була 0. Кожні 10 читань -
// рядок журналу; він має показати 0 і 0. Лише для перевірки: читання чекає на GPU.
void CRenderTarget::ssfx_volumetric_depth_test() {
    if (++ssfx_vol_test_frame % 30)
        return;

    D3D_TEXTURE2D_DESC desc;
    rt_ssfx_volumetric->pSurface->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || desc.SampleDesc.Count != 1)
        return;

    if (ssfx_vol_test_copy) {
        D3D_TEXTURE2D_DESC have;
        ssfx_vol_test_copy->GetDesc(&have);
        if (have.Width != desc.Width || have.Height != desc.Height)
            _RELEASE(ssfx_vol_test_copy);
    }
    if (!ssfx_vol_test_copy) {
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Usage = D3D_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        if (FAILED(HW.pDevice->CreateTexture2D(&desc, 0, &ssfx_vol_test_copy))) {
            ssfx_vol_test_copy = nullptr;
            return;
        }
    }

    HW.pContext->CopyResource(ssfx_vol_test_copy, rt_ssfx_volumetric->pSurface);
    D3D_MAPPED_TEXTURE2D map;
    if (FAILED(HW.pContext->Map(ssfx_vol_test_copy, 0, D3D_MAP_READ, 0, &map)))
        return;
    for (u32 y = 0; y < desc.Height; y++) {
        const u16* row = (const u16*)((const u8*)map.pData + y * map.RowPitch);
        for (u32 x = 0; x < desc.Width * 4; x++) {
            const u16 v = row[x];
            if (!(v & 0x7FFF))
                continue;
            ssfx_vol_test_bad++;
            if ((v & 0x7C00) == 0x7C00)
                ssfx_vol_test_inf++;
            else
                ssfx_vol_test_max = std::max(ssfx_vol_test_max, ssfx_vol_half_abs(v));
        }
    }
    HW.pContext->Unmap(ssfx_vol_test_copy, 0);
    ssfx_vol_test_values += desc.Width * desc.Height * 4;

    if (++ssfx_vol_test_reads % 10 == 0)
        Msg("* Volumetric cut test ( r__vol_depth_cut 2 ): %u reads, %u values, not 0: %u ( inf / nan %u ), "
            "the largest %g - must be 0, 0",
            ssfx_vol_test_reads, ssfx_vol_test_values, ssfx_vol_test_bad, ssfx_vol_test_inf, ssfx_vol_test_max);
}

// --------------------------------------------------------------------------------------------
// Water blur
void CRenderTarget::phase_ssfx_water_blur() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(0.5f, 0.5f);

    set_viewport_size(HW.pContext, w / 2, h / 2);

    if (ps_ssfx_water.y > 0) {
        // BLUR PHASE 1 //////////////////////////////////////////////////////
        u_setrt(rt_ssfx_temp2, 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_water_blur->E[0]);
        RCache.set_c("blur_setup", 1, 0, 0, 2.0f / ps_ssfx_water.x);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

        // BLUR PHASE 2 //////////////////////////////////////////////////////
        u_setrt(rt_ssfx_temp, 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_water_blur->E[1]);
        RCache.set_c("blur_setup", 0, 1, 0, 1.0f);

        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    } else {
        HW.pContext->CopyResource(rt_ssfx_temp2->pSurface,
                                  rt_ssfx_temp->pSurface);

        u_setrt(rt_ssfx_temp, 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_water_blur->E[2]);
        RCache.set_c("blur_setup", 0, 0, 0, 2.0f / ps_ssfx_water.x);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    set_viewport_size(HW.pContext, w, h);
    p1.set(1.0f, 1.0f);
}

// --------------------------------------------------------------------------------------------
// Water waves height map
void CRenderTarget::phase_ssfx_water_waves() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    u32 w = r4_scale_w();
    u32 h = r4_scale_h();

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    set_viewport_size(HW.pContext, 512, 512);

    u_setrt(rt_ssfx_water_waves, 0, 0, NULL);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_water_blur->E[5]);
    // NOT AS IN MONOLITH: the same minimum wind as the water surface itself (see water_node).
    RCache.set_c("wind_setup", g_pGamePersistent->Environment().wind_anim.w,
                 std::max(g_pGamePersistent->Environment().CurrentEnv->wind_velocity,
                          ps_ssfx_wind_trees.w * 1000),
                 0, 0);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    set_viewport_size(HW.pContext, float(w), float(h));
}

// --------------------------------------------------------------------------------------------
// Sun shadow occlusion
void CRenderTarget::phase_ssfx_sss() {
    u32 Offset = 0;
    u32 C = color_rgba(255, 255, 255, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    u_setrt(rt_ssfx, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_sss->E[0]);

    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);
    RCache.set_c("ssfx_sss", ps_ssfx_sss);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    // Written by Ivan Danko, 2026-12-08: a measurement - the rays of the sun contact shadows end here; the mark
    // "SSS contact shadows, sun" ( r4_R_render.cpp ) then holds the two blur passes + the copy
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються промені контактних тіней сонця; позначка
    // "SSS contact shadows, sun" ( r4_R_render.cpp ) тоді містить два проходи розмиття + копію
    r4_gpu_sub_mark("SSS sun, rays");

    // BLUR
    u_setrt(rt_ssfx_temp, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_sss->E[1]);

    RCache.set_c("blur_setup", 0, 1, 0, 0);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // BLUR
    u_setrt(rt_ssfx_temp2, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_sss->E[2]);

    RCache.set_c("blur_setup", 1, 0, 2, 0);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    HW.pContext->CopyResource(rt_ssfx_sss->pSurface,
                              rt_ssfx_temp2->pSurface);
}

// --------------------------------------------------------------------------------------------
// Omni / spot shadow occlusion. Up to 8 lights are tracked in fixed slots.
// Written by Ivan Danko, 2026-12-08: a set of 4 SSS lamp slots ( 0-3 / 4-7 ) that stays empty for this many frames
// in a row sleeps ( phase_ssfx_sss_ext below ). 120 frames: by then the stock history of an empty slot is as close
// to 1 as its 8-bit step lets it get ( about 16/255 ), so the cleared 1 is what the pass itself would hold.
// Створено (Ivan Danko, 2026-12-08): набір із 4 слотів ламп SSS ( 0-3 / 4-7 ), порожній стільки кадрів поспіль,
// засинає ( phase_ssfx_sss_ext нижче ). 120 кадрів: за цей час історія порожнього слота в оригіналі вже
// наблизилась до 1 настільки, наскільки дозволяє 8-бітний крок ( приблизно 16/255 ), тож очищена 1 - це те, що
// тримав би сам прохід.
static constexpr u32 ssfx_sss_ext_idle_limit = 120;

void CRenderTarget::phase_ssfx_sss_ext(light_Package& LP) {
    static shared_str strLights("lights_data");
    static u32 sss_currentframe;

    void* LightData;

    u32 Offset = 0;
    u32 C = color_rgba(255, 255, 255, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    u_setrt(rt_ssfx_sss_tmp, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_sss_ext->E[0]);

    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);
    RCache.set_c("ssfx_sss", ps_ssfx_sss);
    RCache.set_c("id_offset", 0);

    Fvector4* Lights_Array;
    {
        RCache.get_ConstantDirect(strLights, 4 * sizeof(Fvector4) * 2, 0, 0, &LightData);
        Lights_Array = (Fvector4*)LightData;
    }

    VERIFY(Lights_Array);

    if (Lights_Array) {
        for (int slot = 0; slot < 8; slot++)
            Lights_Array[slot].set(0, 0, 0, 0);

        xr_vector<light*> LightsSort;
        bool CheckPackage = true;

        if (Device.dwFrame > sss_currentframe) {
            sss_currentframe = Device.dwFrame + 2;

            xr_vector<light*>& source = LP.v_shadowed;
            for (u32 it = 0; it < source.size(); it++) {
                light* L = source[it];

                if (L->omnipart_num == 0 && L->range > 1.5f) {
                    if (L->distance < 800 && L->flags.bActive) {
                        L->distance_lpos = Device.vCameraPosition.distance_to(L->position);

                        if (L->distance_lpos <= L->range)
                            L->sss_priority = 0;
                        else
                            L->sss_priority = 1;

                        LightsSort.push_back(L);
                    }
                }

                // Refresh hierarchy
                if (L->sss_refresh) {
                    L->sss_refresh = false;
                    int done = 0;

                    for (u32 lit = 0; lit < source.size(); lit++) {
                        light* L2 = source[lit];
                        if (L2->omipart_parent == L->omipart_parent) {
                            L2->sss_id = L->sss_id;
                            done++;
                            if (done >= 6)
                                break; // Update done.
                        }
                    }
                }
            }

            // Sort Distance
            std::sort(LightsSort.begin(), LightsSort.end(), ssfx_sort_lights);

            for (u32 x = 0; x < LightsSort.size(); x++) {
                light* L = LightsSort[x];

                bool Add = true;
                int FreeSlot = -1;

                for (int slot = 0; slot < 8; slot++) {
                    if (ssfx_sss_light_slot[slot]) {
                        if (ssfx_sss_light_slot[slot] == L) {
                            Add = false;
                            break;
                        }
                    } else
                        FreeSlot = slot;
                }

                if (Add && FreeSlot > -1) {
                    ssfx_sss_light_slot[FreeSlot] = L;

                    L->sss_id = FreeSlot;
                    L->sss_on_light_destroy.bind(ssfx_sss_on_light_destroy);

                    if (L->flags.type == IRender_Light::OMNIPART)
                        L->sss_refresh = true;
                }
            }
        } else {
            // Don't check the sorted package when the frame is skipped
            CheckPackage = false;
        }

        for (int slot = 0; slot < 8; slot++) {
            if (ssfx_sss_light_slot[slot]) {
                // Check if the light still exists in the sorted Light Package
                bool Remove = true;

                if (CheckPackage) {
                    for (u32 x = 0; x < LightsSort.size(); x++) {
                        light* L = LightsSort[x];

                        if (L == ssfx_sss_light_slot[slot])
                            Remove = false;
                    }
                } else {
                    // The distance calc was skipped, check here instead
                    ssfx_sss_light_slot[slot]->distance_lpos =
                        Device.vCameraPosition.distance_to(ssfx_sss_light_slot[slot]->position);
                    Remove = false;
                }

                float Dist = ssfx_sss_light_slot[slot]->distance_lpos;

                if (Dist > (ssfx_sss_light_slot[slot]->range * 2.0f))
                    Remove = true;

                // Remove Light
                if (!ssfx_sss_light_slot[slot]->flags.bActive || Remove) {
                    if (ssfx_sss_light_slot[slot]->flags.type == IRender_Light::OMNIPART)
                        ssfx_sss_light_slot[slot]->sss_refresh = true;

                    ssfx_sss_light_slot[slot]->sss_id = -1;
                    ssfx_sss_light_slot[slot]->sss_on_light_destroy.clear();
                    ssfx_sss_light_slot[slot] = NULL;
                } else {
                    // Update Light
                    Fvector L_pos;

                    Device.mView.transform_tiny(L_pos, ssfx_sss_light_slot[slot]->position);

                    // Distance atte ( MaxAtte when the light range is bigger than the sort range )
                    float MaxAtte =
                        1.0f - (clampr((ssfx_sss_light_slot[slot]->distance - 780) / -100, 0.f, 1.f));
                    float Atte =
                        1.0f - (clampr((Dist - ssfx_sss_light_slot[slot]->range * 1.9f) /
                                           -(ssfx_sss_light_slot[slot]->range / 2.0f),
                                       0.f, 1.f));

                    // ( Reminder ) The value is inverted ( 1.0 = Fadeout ~ 0.0 = Full Visible )
                    Lights_Array[slot].set(L_pos.x, L_pos.y, L_pos.z, std::max(MaxAtte, Atte));
                }
            }
        }
    }

    // Written by Ivan Danko, 2026-12-08: a set of 4 lamp slots ( [0] = 0-3, [1] = 4-7 ) that stays empty for
    // ssfx_sss_ext_idle_limit frames in a row sleeps: its pass and its copy are skipped. An empty slot holds the lamp
    // position ( 0, 0, 0 ) = the camera, so its ray runs along the view ray into the same pixel and ssfx_sss_ext.ps
    // writes 1 ( no shadow ); the history moves to it by at least 3 % a frame. On the last idle frame the history is
    // cleared once to exactly 1 ( the stock 8-bit history can stall about 16/255 short of it ). Only a lamp whose
    // sss_id is in the set reads it ( accum_base.ps ); a lamp that gets a slot above wakes the set in the same frame.
    // The constants and the slot table above stay as they were ( E[1] uses the light data written through E[0] ).
    // Створено (Ivan Danko, 2026-12-08): набір із 4 слотів ламп ( [0] = 0-3, [1] = 4-7 ), порожній
    // ssfx_sss_ext_idle_limit кадрів поспіль, засинає: його прохід і копія пропускаються. Порожній слот має позицію
    // лампи ( 0, 0, 0 ) = камера, тому його промінь іде вздовж променя погляду в той самий піксель, і
    // ssfx_sss_ext.ps пише 1 ( тіні немає ); історія наближається до неї щонайменше на 3 % за кадр. На останньому
    // кадрі простою історія один раз очищується точно до 1 ( 8-бітна історія оригіналу може застрягти приблизно за
    // 16/255 до неї ). Її читає лише лампа, чий sss_id у цьому наборі ( accum_base.ps ); лампа, що отримала слот
    // вище, будить набір у тому самому кадрі. Константи й таблиця слотів вище лишаються як були ( E[1] бере дані
    // світла, записані через E[0] ).
    bool sss_set_sleep[2];
    for (int sss_set = 0; sss_set < 2; sss_set++) {
        bool set_empty = true;
        for (int slot = sss_set * 4; slot < sss_set * 4 + 4; slot++)
            if (ssfx_sss_light_slot[slot])
                set_empty = false;

        if (!set_empty)
            ssfx_sss_ext_idle_frames[sss_set] = 0;
        else if (ssfx_sss_ext_idle_frames[sss_set] < ssfx_sss_ext_idle_limit) {
            ssfx_sss_ext_idle_frames[sss_set]++;
            if (ssfx_sss_ext_idle_frames[sss_set] == ssfx_sss_ext_idle_limit) {
                FLOAT ColorRGBA[4] = { 1, 1, 1, 1 };
                HW.pContext->ClearRenderTargetView(sss_set == 0 ? rt_ssfx_sss_ext->pRT : rt_ssfx_sss_ext2->pRT,
                                                   ColorRGBA);
            }
        }
        sss_set_sleep[sss_set] = ssfx_sss_ext_idle_frames[sss_set] == ssfx_sss_ext_idle_limit;
    }

    RCache.set_Geometry(g_combine);
    if (!sss_set_sleep[0]) {
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

        HW.pContext->CopyResource(rt_ssfx_sss_ext->pSurface,
                                  rt_ssfx_sss_tmp->pSurface);
    }
    // Written by Ivan Danko, 2026-12-08: a measurement - the lamp slots 0-3 ( pass 1 + its copy ) end here
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються слоти ламп 0-3 ( прохід 1 + його копія )
    r4_gpu_sub_mark("SSS lamps, slots 0-3");

    // SSS Ext 2 -------------------------------------------------------------

    u_setrt(rt_ssfx_sss_tmp, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_sss_ext->E[1]);

    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);
    RCache.set_c("id_offset", 1);
    RCache.get_ConstantDirect(strLights, 4 * sizeof(Fvector4) * 2, 0, 0, &LightData);

    RCache.set_Geometry(g_combine);
    // Written by Ivan Danko, 2026-12-08: slots 4-7 asleep = no pass and no copy ( the sleep above )
    // Створено (Ivan Danko, 2026-12-08): слоти 4-7 сплять = ні проходу, ні копії ( сон вище )
    if (!sss_set_sleep[1]) {
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

        HW.pContext->CopyResource(rt_ssfx_sss_ext2->pSurface,
                                  rt_ssfx_sss_tmp->pSurface);
    }
    // Written by Ivan Danko, 2026-12-08: a measurement - the lamp slots 4-7 ( pass 2 + its copy ) end here; the
    // mark "SSS contact shadows, lights" ( r4_R_render.cpp ) then holds the combine alone
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються слоти ламп 4-7 ( прохід 2 + його копія );
    // позначка "SSS contact shadows, lights" ( r4_R_render.cpp ) тоді містить лише зведення
    r4_gpu_sub_mark("SSS lamps, slots 4-7");

    // Combine ---------------------------------------------------------------

    u_setrt(rt_ssfx_sss_tmp, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_sss_ext->E[2]);

    RCache.set_Geometry(g_combine);
    // Written by Ivan Danko, 2026-12-08: both sets asleep = the combine is skipped too; rt_ssfx_sss_tmp ( read by
    // the lamps ) is cleared once to 1 = what the combine of two histories of 1 gives. A new CRenderTarget ( device
    // reset ) starts with the flag off
    // Створено (Ivan Danko, 2026-12-08): обидва набори сплять = об'єднання теж пропускається; rt_ssfx_sss_tmp
    // ( його читають лампи ) один раз очищується до 1 = те, що дає об'єднання двох історій зі значенням 1. Новий
    // CRenderTarget ( скидання пристрою ) починає з вимкненим прапорцем
    if (!sss_set_sleep[0] || !sss_set_sleep[1]) {
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
        ssfx_sss_ext_tmp_is_one = false;
    } else if (!ssfx_sss_ext_tmp_is_one) {
        FLOAT ColorRGBA[4] = { 1, 1, 1, 1 };
        HW.pContext->ClearRenderTargetView(rt_ssfx_sss_tmp->pRT, ColorRGBA);
        ssfx_sss_ext_tmp_is_one = true;
    }
}

// --------------------------------------------------------------------------------------------
// Fog scattering
void CRenderTarget::phase_ssfx_fog_scattering() {
    u32 Offset = 0;
    Fvector2 p0, p1;

    u32 C = color_rgba(255, 255, 255, 255);
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    FVF::TL* pv;

    ref_rt* rt_Blur[2] = { &rt_blur_4, &rt_blur_2 };

    for (int blurp = 0; blurp < 2; blurp++) {
        int SampleScale = 1 << (2 - blurp); // 0 = 4 -> 1 = 2

        set_viewport_size(HW.pContext, w / SampleScale, h / SampleScale);

        u_setrt(*rt_Blur[blurp], 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
        pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
        pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
        pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_fog_scattering->E[2 + blurp]);
        RCache.set_c("blur_setup", w / SampleScale, h / SampleScale, 0, 0);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    set_viewport_size(HW.pContext, w, h);

    ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : rt_Color;

    // Fog Scattering
    u_setrt(dest_rt, nullptr, nullptr, nullptr);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_fog_scattering->E[0]);
    RCache.set_c("ssfx_scattering_setup", ps_ssfx_fog_scattering, 0, 0, 0);

    RCache.set_Geometry(g_combine);

    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    HW.pContext->CopyResource(rt_Generic_0->pSurface,
                              dest_rt->pSurface);
}

// --------------------------------------------------------------------------------------------
// Motion blur
void CRenderTarget::phase_ssfx_motion_blur() {
    u32 Offset = 0;
    Fvector2 p0, p1;

    u32 C = color_rgba(255, 255, 255, 255);
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : rt_Color;

    u_setrt(dest_rt, nullptr, nullptr, nullptr);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_motion_blur->E[0]);

    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    HW.pContext->CopyResource(rt_Generic_0->pSurface,
                              dest_rt->pSurface);
}

// --------------------------------------------------------------------------------------------
// Temporal anti aliasing
void CRenderTarget::phase_ssfx_taa() {
    u32 Offset = 0;
    Fvector2 p0, p1;

    u32 C = color_rgba(255, 255, 255, 255);
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());
    float d_Z = EPS_S;
    float d_W = 1.f;

    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    // Temp motion vectors
    u_setrt(rt_ssfx_accum, nullptr, nullptr, nullptr);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_taa->E[0]);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    HW.pContext->CopyResource(rt_ssfx_taa->pSurface,
                              rt_ssfx_accum->pSurface);

    // TAA
    ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : rt_Color;

    u_setrt(dest_rt, nullptr, nullptr, nullptr);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_taa->E[1]);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // Accumulate
    HW.pContext->CopyResource(rt_ssfx_prev_frame->pSurface,
                              dest_rt->pSurface);

    // Sharpening phase
    u_setrt(rt_Generic_0, nullptr, nullptr, nullptr);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_taa->E[2]);

    RCache.set_c("taa_setup", ps_ssfx_taa);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

// --------------------------------------------------------------------------------------------
// Ambient occlusion
void CRenderTarget::phase_ssfx_ao() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    float ScaleFactor = std::min(std::max(ps_ssfx_ao.x, 1.0f), 8.0f);

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);

    float scale_X = w / ScaleFactor;
    float scale_Y = h / ScaleFactor;

    // AO ////////////////////////////////////////////////////////////////////
    u_setrt(rt_ssfx_temp, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    set_viewport_size(HW.pContext, scale_X, scale_Y);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_ao->E[0]);
    RCache.set_c("ao_setup", ps_ssfx_ao);

    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);

    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // Save AO frame
    HW.pContext->CopyResource(rt_ssfx_ao->pSurface,
                              rt_ssfx_temp->pSurface);
    // Written by Ivan Danko, 2026-12-08: a measurement - the occlusion pass + its copy end here; the mark "SSS AO"
    // ( r4_rendertarget_phase_combine.cpp ) then holds the four blur passes
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються прохід затінення + його копія; позначка "SSS AO"
    // ( r4_rendertarget_phase_combine.cpp ) тоді містить чотири проходи розмиття
    r4_gpu_sub_mark("SSS AO, occlusion");

    p1.set(1.0f, 1.0f);
    set_viewport_size(HW.pContext, w, h);

    // Four blur passes, ping-ponging between temp3 and temp
    ref_rt* rt_Blur[4] = { &rt_ssfx_temp3, &rt_ssfx_temp, &rt_ssfx_temp3, &rt_ssfx_temp };
    const int blur_element[4] = { 1, 2, 1, 2 };
    const float blur_step[4] = { 0.25f, 0.5f, 0.75f, 1.0f };

    for (int b = 0; b < 4; b++) {
        u_setrt(*rt_Blur[b], 0, 0, 0);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_ao->E[blur_element[b]]);
        // The first pass carries the AO scale in x, the rest use 1
        RCache.set_c("blur_setup", b == 0 ? ps_ssfx_ao.x : 1.0f, blur_step[b], scale_X, scale_Y);
        RCache.set_c("ao_setup", ps_ssfx_ao);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    set_viewport_size(HW.pContext, w, h);
}

// --------------------------------------------------------------------------------------------
// Indirect light
void CRenderTarget::phase_ssfx_il() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    float ScaleFactor = std::min(std::max(ps_ssfx_il.x, 1.0f), 8.0f);

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);

    float scale_X = w / ScaleFactor;
    float scale_Y = h / ScaleFactor;

    // IL ////////////////////////////////////////////////////////////////////
    u_setrt(rt_ssfx_temp2, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    set_viewport_size(HW.pContext, scale_X, scale_Y);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_ao->E[3]);
    RCache.set_c("ao_setup", ps_ssfx_il);
    RCache.set_c("m_current", Matrix_current);
    RCache.set_c("m_previous", Matrix_previous);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // Save IL frame
    HW.pContext->CopyResource(rt_ssfx_il->pSurface,
                              rt_ssfx_temp2->pSurface);
    // Written by Ivan Danko, 2026-12-08: a measurement - the indirect light pass + its copy end here; the mark
    // "SSS IL" ( r4_rendertarget_phase_combine.cpp ) then holds the four blur passes
    // Створено (Ivan Danko, 2026-12-08): замір - тут закінчуються прохід непрямого світла + його копія;
    // позначка "SSS IL" ( r4_rendertarget_phase_combine.cpp ) тоді містить чотири проходи розмиття
    r4_gpu_sub_mark("SSS IL, light");

    // Four blur passes, ping-ponging between temp3 and temp2
    ref_rt* rt_Blur[4] = { &rt_ssfx_temp3, &rt_ssfx_temp2, &rt_ssfx_temp3, &rt_ssfx_temp2 };
    const int blur_element[4] = { 4, 5, 4, 5 };
    const float blur_step[4] = { 0.25f, 0.5f, 0.75f, 1.0f };

    for (int b = 0; b < 4; b++) {
        u_setrt(*rt_Blur[b], 0, 0, 0);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
        pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
        pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
        pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_ao->E[blur_element[b]]);
        RCache.set_c("blur_setup", 1, blur_step[b], scale_X, scale_Y);
        RCache.set_c("ao_setup", ps_ssfx_il);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    set_viewport_size(HW.pContext, w, h);
}

// --------------------------------------------------------------------------------------------
// Rain refraction buffer
void CRenderTarget::phase_ssfx_rain() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    set_viewport_size(HW.pContext, w / 8.0f, h / 8.0f);

    u_setrt(rt_ssfx_rain, 0, 0, NULL);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(!RImplementation.o.dx10_msaa ? s_ssfx_rain->E[0] : s_ssfx_rain->E[1]);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    set_viewport_size(HW.pContext, w, h);
}

// --------------------------------------------------------------------------------------------
// Bloom
void CRenderTarget::phase_ssfx_bloom() {
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 0);

    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    // BLOOM BUILD ///////////////////////////////////////////////////////////
    // Half resolution is the max size for everything
    set_viewport_size(HW.pContext, w / 2.0f, h / 2.0f);

    u_setrt(rt_ssfx_bloom1, 0, 0, NULL);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_bloom->E[0]);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // BLOOM LENS ////////////////////////////////////////////////////////////
    if (ps_r2_mask_control.x > 0) {
        set_viewport_size(HW.pContext, w / 4.0f, h / 4.0f);

        u_setrt(rt_ssfx_bloom_tmp4, 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
        pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
        pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
        pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_bloom_lens->E[0]);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

        // Lens 2 Phase blur
        ref_rt* rt_LensBlur[2] = { &rt_ssfx_bloom_tmp4_2, &rt_ssfx_bloom_lens };

        for (int lensblur = 0; lensblur < 2; lensblur++) {
            u_setrt(*rt_LensBlur[lensblur], 0, 0, NULL);
            RCache.set_CullMode(CULL_NONE);
            RCache.set_Stencil(FALSE);

            pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
            pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
            pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
            pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
            pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
            RCache.Vertex.Unlock(4, g_combine->vb_stride);

            RCache.set_Element(s_ssfx_bloom_lens->E[1 + lensblur]);
            RCache.set_c("blur_setup", w / 4, h / 4, 0, 2.0f + (3.0f * lensblur));
            RCache.set_Geometry(g_combine);
            RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
        }
    }

    int SampleScale = 0;

    ref_rt* rt_Down[6] = { &rt_ssfx_bloom_tmp2,  &rt_ssfx_bloom_tmp4,  &rt_ssfx_bloom_tmp8,
                           &rt_ssfx_bloom_tmp16, &rt_ssfx_bloom_tmp32, &rt_ssfx_bloom_tmp64 };

    // BLOOM DOWNSAMPLE //////////////////////////////////////////////////////
    for (int downsample = 0; downsample < 6; downsample++) {
        SampleScale = 1 << (downsample + 1);

        set_viewport_size(HW.pContext, w / SampleScale, h / SampleScale);

        u_setrt(*rt_Down[downsample], 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
        pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
        pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
        pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_bloom_downsample->E[downsample]);
        RCache.set_c("blur_setup", w / SampleScale, h / SampleScale, 0, ps_ssfx_bloom_2.x);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    // Ends with `rt_ssfx_bloom_tmp2`
    ref_rt* rt_Up[5] = { &rt_ssfx_bloom_tmp32_2, &rt_ssfx_bloom_tmp16_2, &rt_ssfx_bloom_tmp8_2,
                         &rt_ssfx_bloom_tmp4_2, &rt_ssfx_bloom_tmp2 };

    // BLOOM UPSAMPLE ////////////////////////////////////////////////////////
    for (int upsample = 0; upsample < 5; upsample++) {
        SampleScale = 1 << (5 - upsample);

        set_viewport_size(HW.pContext, w / SampleScale, h / SampleScale);

        u_setrt(*rt_Up[upsample], 0, 0, NULL);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);

        pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
        pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
        pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
        pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        RCache.set_Element(s_ssfx_bloom_upsample->E[upsample]);
        RCache.set_c("blur_setup", w / SampleScale, h / SampleScale, 0, ps_ssfx_bloom_2.x);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }

    // BLOOM COMBINE /////////////////////////////////////////////////////////
    u_setrt(rt_ssfx_bloom1, 0, 0, NULL);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
    pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
    pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
    pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_ssfx_bloom->E[1]);
    RCache.set_c("mask_control", ps_r2_mask_control.x, ps_r2_mask_control.y, ps_r2_mask_control.z,
                 ps_r2_mask_control.w);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // Restore Viewport
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    set_viewport_size(HW.pContext, float(r4_scale_w()), float(r4_scale_h()));
}

// --------------------------------------------------------------------------------------------
// Blur chain
//
// Monolith Layers\xrRender\rendertarget_phase_blur.cpp:9-184, the DX10 / DX11 side of each #if.
// Six passes of pp_blur.ps: horizontal then vertical at 1/2, 1/4 and 1/8 of the screen. Each quad
// is drawn at the size of its target while the viewport stays at full size, so it covers the
// whole of the smaller target. That is the donor's own way, and it needs the viewport at full
// size on entry, which every pass that runs before this one leaves behind.
void CRenderTarget::phase_blur() {
    // Get common data
    u32 Offset = 0;
    float d_Z = EPS_S;
    float d_W = 1.0f;
    u32 C = color_rgba(0, 0, 0, 255);

    // Full resolution
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    ///////////////////////////////////////////////////////////////////////////////////
    ////Horizontal blur
    ///////////////////////////////////////////////////////////////////////////////////
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    w = float(r4_scale_w()) * 0.5f;
    h = float(r4_scale_h()) * 0.5f;

    u_setrt(rt_blur_h_2, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Draw COLOR
    RCache.set_Element(s_blur->E[0]);
    RCache.set_c("blur_params", 1.0, 0.0, w, h);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ///////////////////////////////////////////////////////////////////////////////////
    ////Final blur
    ///////////////////////////////////////////////////////////////////////////////////
    u_setrt(rt_blur_2, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Draw COLOR
    RCache.set_Element(s_blur->E[1]);
    RCache.set_c("blur_params", 0.0, 1.0, w, h);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ///////////////////////////////////////////////////////////////////////////////////
    ////Horizontal blur / Half res
    ///////////////////////////////////////////////////////////////////////////////////
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    w = float(r4_scale_w()) * 0.25f;
    h = float(r4_scale_h()) * 0.25f;

    u_setrt(rt_blur_h_4, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Draw COLOR
    RCache.set_Element(s_blur->E[2]);
    RCache.set_c("blur_params", 1.0, 0.0, w, h);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ///////////////////////////////////////////////////////////////////////////////////
    ////Final blur
    ///////////////////////////////////////////////////////////////////////////////////
    u_setrt(rt_blur_4, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Draw COLOR
    RCache.set_Element(s_blur->E[3]);
    RCache.set_c("blur_params", 0.0, 1.0, w, h);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ///////////////////////////////////////////////////////////////////////////////////
    ////Horizontal blur
    ///////////////////////////////////////////////////////////////////////////////////
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    w = float(r4_scale_w()) * 0.125f;
    h = float(r4_scale_h()) * 0.125f;

    u_setrt(rt_blur_h_8, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Draw COLOR
    RCache.set_Element(s_blur->E[4]);
    RCache.set_c("blur_params", 1.0, 0.0, w, h);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ///////////////////////////////////////////////////////////////////////////////////
    ////Final blur
    ///////////////////////////////////////////////////////////////////////////////////
    u_setrt(rt_blur_8, 0, 0, 0);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Draw COLOR
    RCache.set_Element(s_blur->E[5]);
    RCache.set_c("blur_params", 0.0, 1.0, w, h);
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ///////////////////////////////////////////////////////////////////////////////////
}

// --------------------------------------------------------------------------------------------
// Depth of field
//
// Monolith Layers\xrRender\rendertarget_phase_dof.cpp, the DX10 / DX11 side of each #if.
// Element 0 runs depth_of_field.ps into rt_dof; element 1 copies rt_dof through rt_Color ( or
// rt_Generic under MSAA ) back into the scene. dof_params and dof_kernel are sent the way the
// donor sends them, but the SSFX depth_of_field.ps does not read them: it is driven by
// ssfx_wpn_dof_1 and ssfx_wpn_dof_2.
void CRenderTarget::phase_dof() {
    // Constants
    u32 Offset = 0;
    u32 C = color_rgba(0, 0, 0, 255);

    float d_Z = EPS_S;
    float d_W = 1.0f;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    float w = float(r4_scale_w());
    float h = float(r4_scale_h());

    Fvector2 p0, p1;
    p0.set(0.0f, 0.0f);
    p1.set(1.0f, 1.0f);

    // DoF vectors
    Fvector2 vDofKernel;
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
    vDofKernel.set(0.5f / r4_scale_w(), 0.5f / r4_scale_h());
    vDofKernel.mul(ps_r2_dof_kernel_size);
    Fvector3 dof;
    g_pGamePersistent->GetCurrentDof(dof);

    // Set MSAA/NonMSAA rendertarget
    u_setrt(rt_dof, 0, 0, HW.pBaseZB);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Set pass
    RCache.set_Element(s_dof->E[0]);

    // Set paramterers
    // RCache.set_c("taa_params", ps_taa_params.x, ps_taa_params.y, 0, 0);
    RCache.set_c("dof_params", dof.x, dof.y, dof.z, ps_r2_dof_sky);
    RCache.set_c("dof_kernel", vDofKernel.x, vDofKernel.y, ps_r2_dof_kernel_size, 0);

    // Set geometry
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : rt_Color;
    u_setrt(dest_rt, nullptr, nullptr, nullptr);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    // Fill vertex buffer
    pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
    pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
    pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
    pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // Set pass
    RCache.set_Element(s_dof->E[1]);

    // Set geometry
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // Resolve RT
    HW.pContext->CopyResource(rt_Generic_0->pSurface,
                              dest_rt->pSurface);
}
