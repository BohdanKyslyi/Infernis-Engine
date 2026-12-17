#include "stdafx.h"
#include "xrRenderCommon/du_cone.h"

// Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 - the switch "r__lamp_shadow_cut"
// ( xrRender_console.cpp )
// Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 - перемикач "r__lamp_shadow_cut" ( xrRender_console.cpp )
extern int ps_r__lamp_shadow_cut;

// extern Fvector du_cone_vertices[DU_CONE_NUMVERTEX];

void CRenderTarget::accum_spot(light* L) {
    phase_accumulator();
    RImplementation.stats.l_visible++;

    // *** assume accumulator already setup ***
    // *****************************	Mask by stencil *************************************
    ref_shader shader;
    ref_shader* shader_msaa;
    if (IRender_Light::OMNIPART == L->flags.type) {
        shader = L->s_point;
        shader_msaa = L->s_point_msaa;
        if (!shader) {
            shader = s_accum_point;
            shader_msaa = s_accum_point_msaa;
        }
    } else {
        shader = L->s_spot;
        shader_msaa = L->s_spot_msaa;
        if (!shader) {
            shader = s_accum_spot;
            shader_msaa = s_accum_spot_msaa;
        }
    }

    BOOL bIntersect = FALSE; // enable_scissor(L);
    {
        // setup xform
        L->xform_calc();
        RCache.set_xform_world(L->m_xform);
        RCache.set_xform_view(Device.mView);
        RCache.set_xform_project(Device.mProject);
        bIntersect = enable_scissor(L);
        enable_dbt_bounds(L);

        // *** similar to "Carmack's reverse", but assumes convex, non intersecting objects,
        // *** thus can cope without stencil clear with 127 lights
        // *** in practice, 'cause we "clear" it back to 0x1 it usually allows us to > 200 lights :)
        //	Done in blender!
        // RCache.set_ColorWriteEnable		(FALSE);
        RCache.set_Element(s_accum_mask->E[SE_MASK_SPOT]); // masker

        // backfaces: if (stencil>=1 && zfail)			stencil = light_id
        RCache.set_CullMode(CULL_CW);
        if (!RImplementation.o.dx10_msaa)
            RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, dwLightMarkerID, 0x01, 0xff,
                               D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE);
        else
            RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, dwLightMarkerID, 0x01, 0x7f,
                               D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE);
        draw_volume(L);

        // frontfaces: if (stencil>=light_id && zfail)	stencil = 0x1
        RCache.set_CullMode(CULL_CCW);
        if (!RImplementation.o.dx10_msaa)
            RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0xff, D3DSTENCILOP_KEEP,
                               D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE);
        else
            RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0x7f, 0x7f, D3DSTENCILOP_KEEP,
                               D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE);
        draw_volume(L);
    }

    // nv-stencil recompression
    if (RImplementation.o.nvstencil)
        u_stencil_optimize();

    // *****************************	Minimize overdraw
    // ************************************* Select shader (front or back-faces), *** back, if
    // intersect near plane
    RCache.set_ColorWriteEnable();
    RCache.set_CullMode(CULL_CW); // back

    // 2D texgens
    Fmatrix m_Texgen;
    u_compute_texgen_screen(m_Texgen);
    Fmatrix m_Texgen_J;
    u_compute_texgen_jitter(m_Texgen_J);

    // Shadow xform (+texture adjustment matrix)
    Fmatrix m_Shadow, m_Lmap;
    {
        float smapsize = float(RImplementation.o.smapsize);
        float fTexelOffs = (.5f / smapsize);
        float view_dim = float(L->X.S.size - 2) / smapsize;
        float view_sx = float(L->X.S.posX + 1) / smapsize;
        float view_sy = float(L->X.S.posY + 1) / smapsize;
        float fRange = float(1.f) * ps_r2_ls_depth_scale;
        float fBias = ps_r2_ls_depth_bias;
        Fmatrix m_TexelAdjust = { view_dim / 2.f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  -view_dim / 2.f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  fRange,
                                  0.0f,
                                  view_dim / 2.f + view_sx + fTexelOffs,
                                  view_dim / 2.f + view_sy + fTexelOffs,
                                  fBias,
                                  1.0f };

        // compute xforms
        Fmatrix xf_world;
        xf_world.invert(Device.mView);
        Fmatrix xf_view = L->X.S.view;
        Fmatrix xf_project;
        xf_project.mul(m_TexelAdjust, L->X.S.project);
        m_Shadow.mul(xf_view, xf_world);
        m_Shadow.mulA_44(xf_project);

        // lmap
        view_dim = 1.f;
        view_sx = 0.f;
        view_sy = 0.f;
        Fmatrix m_TexelAdjust2 = { view_dim / 2.f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   -view_dim / 2.f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   fRange,
                                   0.0f,
                                   view_dim / 2.f + view_sx + fTexelOffs,
                                   view_dim / 2.f + view_sy + fTexelOffs,
                                   fBias,
                                   1.0f };

        // compute xforms
        xf_project.mul(m_TexelAdjust2, L->X.S.project);
        m_Lmap.mul(xf_view, xf_world);
        m_Lmap.mulA_44(xf_project);
    }

    // Common constants
    Fvector L_dir, L_clr, L_pos;
    float L_spec;
    L_clr.set(L->color.r, L->color.g, L->color.b);
    L_clr.mul(L->get_LOD());
    L_spec = u_diffuse2s(L_clr);
    Device.mView.transform_tiny(L_pos, L->position);
    Device.mView.transform_dir(L_dir, L->direction);
    L_dir.normalize();

    // Draw volume with projective texgen
    {
        // Select shader
        u32 _id = 0;
        if (L->flags.bShadow) {
            bool bFullSize = (L->X.S.size == RImplementation.o.smapsize);
            if (L->X.S.transluent)
                _id = SE_L_TRANSLUENT;
            else if (bFullSize)
                _id = SE_L_FULLSIZE;
            else
                _id = SE_L_NORMAL;
        } else {
            _id = SE_L_UNSHADOWED;
            m_Shadow = m_Lmap;
        }
        RCache.set_Element(shader->E[_id]);

        RCache.set_CullMode(CULL_CW); // back

        // Constants
        float att_R = L->range * .95f;
        float att_factor = 1.f / (att_R * att_R);
        RCache.set_c("Ldynamic_pos", L_pos.x, L_pos.y, L_pos.z, att_factor);
        RCache.set_c("Ldynamic_color", L_clr.x, L_clr.y, L_clr.z, L_spec);
        RCache.set_c("m_texgen", m_Texgen);
        RCache.set_c("m_texgen_J", m_Texgen_J);
        RCache.set_c("m_shadow", m_Shadow);
        RCache.set_ca("m_lmap", 0, m_Lmap._11, m_Lmap._21, m_Lmap._31, m_Lmap._41);
        RCache.set_ca("m_lmap", 1, m_Lmap._12, m_Lmap._22, m_Lmap._32, m_Lmap._42);

        // Screen Space Shaders: the light's lane in the local-light SSS target.
        // Monolith tests its second viewport here; the 3D-scope lens pass is this engine's one.
        if (!Device.scopeLensPass)
            RCache.set_c("sss_id", L->sss_id);
        else
            RCache.set_c("sss_id", -1);

        // Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 ( "r__lamp_shadow_cut" ) - the mode for the SSS
        // accum_base.ps ( constant lamp_shadow_cut; set_c skips it when the shader has none ): 0 = the shadow filter
        // on every pixel, as before; 1 = no filter where the lamp adds 0 ( the same picture; also in the test 2 )
        // Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 ( "r__lamp_shadow_cut" ) - режим для accum_base.ps
        // SSS ( константа lamp_shadow_cut; set_c пропускає її, коли шейдер її не має ): 0 = фільтр тіні на кожному
        // пікселі, як раніше; 1 = без фільтра там, де лампа додає 0 ( та сама картинка; так само в перевірці 2 )
        if (RImplementation.o.ssfx_core) {
            int lsc_mode = ps_r__lamp_shadow_cut == 0 ? 0 : 1;
            RCache.set_c("lamp_shadow_cut", lsc_mode);
        }

        // Fetch4 : enable
        //		if (RImplementation.o.HW_smap_FETCH4)	{
        //. we hacked the shader to force smap on S0
        //#			define FOURCC_GET4  MAKEFOURCC('G','E','T','4')
        //			HW.pDevice->SetSamplerState	( 0, D3DSAMP_MIPMAPLODBIAS, FOURCC_GET4
        //);
        //		}

        if (!RImplementation.o.dx10_msaa) {
            // Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 - the test of "r__lamp_shadow_cut 2"
            // ( lamp_shadow_cut_test below draws this lamp into its own target; the accumulator is not touched )
            // Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 - перевірка "r__lamp_shadow_cut 2"
            // ( lamp_shadow_cut_test нижче малює цю лампу у власний буфер; накопичувач не змінюється )
            if (ps_r__lamp_shadow_cut == 2 && RImplementation.o.ssfx_core && RImplementation.o.fp16_blend &&
                L->flags.bShadow && !Device.scopeLensPass)
                lamp_shadow_cut_test(L);
            RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, dwLightMarkerID, 0xff, 0x00);
            draw_volume(L);
        } else {
            // per pixel
            RCache.set_Element(shader->E[_id]);
            RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID, 0xff, 0x00);
            RCache.set_CullMode(D3DCULL_CW);
            draw_volume(L);
            // per sample
            if (RImplementation.o.dx10_msaa_opt) {
                RCache.set_Element(shader_msaa[0]->E[_id]);
                RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID | 0x80, 0xff, 0x00);
                RCache.set_CullMode(D3DCULL_CW);
                draw_volume(L);
            } else // checked Holger
            {
                for (u32 i = 0; i < RImplementation.o.dx10_msaa_samples; ++i) {
                    RCache.set_Element(shader_msaa[i]->E[_id]);
                    StateManager.SetSampleMask(u32(1) << i);
                    RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID | 0x80, 0xff, 0x00);
                    RCache.set_CullMode(D3DCULL_CW);
                    draw_volume(L);
                }
                StateManager.SetSampleMask(0xffffffff);
            }
            RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, dwLightMarkerID, 0xff, 0x00);
        }

        // Fetch4 : disable
        //		if (RImplementation.o.HW_smap_FETCH4)	{
        //. we hacked the shader to force smap on S0
        //#			define FOURCC_GET1  MAKEFOURCC('G','E','T','1')
        //			HW.pDevice->SetSamplerState	( 0, D3DSAMP_MIPMAPLODBIAS, FOURCC_GET1
        //);
        //		}
    }

    // blend-copy
    if (!RImplementation.o.fp16_blend) {
        if (!RImplementation.o.dx10_msaa)
            u_setrt(rt_Accumulator, NULL, NULL, HW.pBaseZB);
        else
            u_setrt(rt_Accumulator, NULL, NULL, rt_MSAADepth->pZRT);
        RCache.set_Element(s_accum_mask->E[SE_MASK_ACCUM_VOL]);
        RCache.set_c("m_texgen", m_Texgen);
        RCache.set_c("m_texgen_J", m_Texgen_J);
        if (!RImplementation.o.dx10_msaa) {
            RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID, 0xff, 0x00);
            draw_volume(L);
        } else // checked Holger
        {
            // per pixel
            RCache.set_Element(s_accum_mask->E[SE_MASK_ACCUM_VOL]);
            RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID, 0xff, 0x00);
            draw_volume(L);
            // per sample
            if (RImplementation.o.dx10_msaa_opt) {
                RCache.set_Element(s_accum_mask_msaa[0]->E[SE_MASK_ACCUM_VOL]);
                RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID | 0x80, 0xff, 0x00);
                draw_volume(L);
            } else // checked Holger
            {
                for (u32 i = 0; i < RImplementation.o.dx10_msaa_samples; ++i) {
                    RCache.set_Element(s_accum_mask_msaa[i]->E[SE_MASK_ACCUM_VOL]);
                    StateManager.SetSampleMask(u32(1) << i);
                    RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID | 0x80, 0xff, 0x00);
                    draw_volume(L);
                }
                StateManager.SetSampleMask(0xffffffff);
            }
            RCache.set_Stencil(TRUE, D3DCMP_EQUAL, dwLightMarkerID, 0xff, 0x00);
        }
    }

    RCache.set_Scissor(0);
    // CHK_DX		(HW.pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE));
    // dwLightMarkerID					+=	2;	// keep lowest bit always setted
    // up
    increment_light_marker();

    u_DBT_disable();
}

// Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 - the test of "r__lamp_shadow_cut 2" ( shader
// accum_base.ps, mode constant lamp_shadow_cut ). Every 30th frame one shadowed lamp, the next one each time, is
// drawn 3 times into a cleared target of the accumulator's size, with the state accum_spot set: mode 1 ( the skip ),
// mode 0 ( the filter everywhere ) and mode 2 ( the test map: r = no filter, g = the lamp drew the pixel ). The 3 CPU
// copies are compared: every 16 bit value of modes 1 and 0 must be the same. Every 10 tests one log line: lamp
// pixels, skipped pixels, different pixels ( must be 0 ). The accumulator and the frame are not touched; only for
// the test: the read waits for the GPU.
// Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 - перевірка "r__lamp_shadow_cut 2" ( шейдер accum_base.ps,
// константа режиму lamp_shadow_cut ). Кожен 30-й кадр одна лампа з тінню, щоразу наступна, малюється 3 рази в
// очищений буфер розміру накопичувача зі станом, який задав accum_spot: режим 1 ( пропуск ), режим 0 ( фільтр
// скрізь ) і режим 2 ( карта перевірки: r = без фільтра, g = лампа намалювала піксель ). 3 копії для процесора
// порівнюються: кожне 16-бітне значення режимів 1 і 0 має збігатися. Кожні 10 перевірок - рядок журналу: пікселі
// лампи, пропущені пікселі, різні пікселі ( має бути 0 ). Накопичувач і кадр не змінюються; лише для перевірки:
// читання чекає на GPU.
void CRenderTarget::lamp_shadow_cut_test(light* L) {
    // Only a light shader that has the cut ( r2_sun_quality above low ): else the 3 draws are the same old draw
    // Лише шейдер світла, який має пропуск ( r2_sun_quality вище за низьку ): інакше 3 малювання - те саме старе
    if (!RCache.get_c("lamp_shadow_cut"))
        return;

    // One lamp every 30th frame, the next one each time ( lamp k = the k-th call in the frame )
    // Одна лампа кожен 30-й кадр, щоразу наступна ( лампа k = k-й виклик у кадрі )
    if (Device.dwFrame != lsc_test_frame) {
        if (lsc_test_frame % 30 == 0 && !lsc_test_done)
            lsc_test_turn = 0; // that test frame had fewer lamps / у тому кадрі перевірки було менше ламп
        lsc_test_frame = Device.dwFrame;
        lsc_test_lamp = 0;
        lsc_test_done = false;
    } else
        lsc_test_lamp++;
    if (Device.dwFrame % 30 || lsc_test_lamp != lsc_test_turn)
        return;
    lsc_test_done = true;
    lsc_test_turn++;

    D3D_TEXTURE2D_DESC desc;
    rt_Accumulator->pSurface->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || desc.SampleDesc.Count != 1)
        return;

    if (lsc_test_rt) {
        D3D_TEXTURE2D_DESC have;
        lsc_test_rt->GetDesc(&have);
        if (have.Width != desc.Width || have.Height != desc.Height) {
            _RELEASE(lsc_test_rtv);
            _RELEASE(lsc_test_rt);
            for (u32 i = 0; i < 3; i++)
                _RELEASE(lsc_test_copy[i]);
        }
    }
    if (!lsc_test_rt) {
        // The target and its view, then the 3 CPU copies; nothing is kept if one of them fails
        // Буфер і його вигляд, потім 3 копії для процесора; якщо щось не створено, нічого не зберігається
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Usage = D3D_USAGE_DEFAULT;
        desc.BindFlags = D3D_BIND_RENDER_TARGET;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;
        ID3DTexture2D* test_rt = nullptr;
        ID3DRenderTargetView* test_rtv = nullptr;
        if (FAILED(HW.pDevice->CreateTexture2D(&desc, 0, &test_rt)))
            return;
        if (FAILED(HW.pDevice->CreateRenderTargetView(test_rt, 0, &test_rtv))) {
            _RELEASE(test_rt);
            return;
        }
        desc.Usage = D3D_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D_CPU_ACCESS_READ;
        ID3DTexture2D* test_copy[3] = { nullptr, nullptr, nullptr };
        for (u32 i = 0; i < 3; i++) {
            if (FAILED(HW.pDevice->CreateTexture2D(&desc, 0, &test_copy[i]))) {
                test_copy[i] = nullptr;
                for (u32 k = 0; k < i; k++)
                    _RELEASE(test_copy[k]);
                _RELEASE(test_rtv);
                _RELEASE(test_rt);
                return;
            }
        }
        lsc_test_rt = test_rt;
        lsc_test_rtv = test_rtv;
        for (u32 i = 0; i < 3; i++)
            lsc_test_copy[i] = test_copy[i];
    }

    // 3 draws with the state accum_spot set ( element, constants, stencil, scissor ): modes 1, 0, 2; then the
    // accumulator and mode 1 again for the lamp's own draw
    // 3 малювання зі станом, який задав accum_spot ( елемент, константи, трафарет, ножиці ): режими 1, 0, 2; потім
    // знову накопичувач і режим 1 для власного малювання лампи
    const FLOAT zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    const int modes[3] = { 1, 0, 2 };
    u_setrt(desc.Width, desc.Height, lsc_test_rtv, NULL, NULL, HW.pBaseZB);
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, dwLightMarkerID, 0xff, 0x00);
    for (u32 i = 0; i < 3; i++) {
        HW.pContext->ClearRenderTargetView(lsc_test_rtv, zero);
        RCache.set_c("lamp_shadow_cut", modes[i]);
        draw_volume(L);
        HW.pContext->CopyResource(lsc_test_copy[i], lsc_test_rt);
    }
    u_setrt(rt_Accumulator, NULL, NULL, HW.pBaseZB);
    RCache.set_c("lamp_shadow_cut", 1);

    // Every 16 bit value of mode 1 against mode 0; the test map: g = the lamp drew the pixel, r = no filter
    // Кожне 16-бітне значення режиму 1 проти режиму 0; карта перевірки: g = лампа намалювала піксель, r = без фільтра
    D3D_MAPPED_TEXTURE2D map[3];
    u32 mapped = 0;
    while (mapped < 3 && SUCCEEDED(HW.pContext->Map(lsc_test_copy[mapped], 0, D3D_MAP_READ, 0, &map[mapped])))
        mapped++;
    const bool counted = mapped == 3;
    if (counted) {
        u64 pixels = 0, skipped = 0, different = 0;
        for (u32 y = 0; y < desc.Height; y++) {
            const u16* cut = (const u16*)((const u8*)map[0].pData + y * map[0].RowPitch);
            const u16* full = (const u16*)((const u8*)map[1].pData + y * map[1].RowPitch);
            const u16* mark = (const u16*)((const u8*)map[2].pData + y * map[2].RowPitch);
            for (u32 x = 0; x < desc.Width * 4; x += 4) {
                if (cut[x] != full[x] || cut[x + 1] != full[x + 1] || cut[x + 2] != full[x + 2] ||
                    cut[x + 3] != full[x + 3])
                    different++;
                if (mark[x + 1] & 0x7FFF) {
                    pixels++;
                    if (mark[x] & 0x7FFF)
                        skipped++;
                }
            }
        }
        lsc_test_runs++;
        lsc_test_pixels += pixels;
        lsc_test_skipped += skipped;
        lsc_test_diff += different;
    }
    while (mapped)
        HW.pContext->Unmap(lsc_test_copy[--mapped], 0);

    if (counted && lsc_test_runs % 10 == 0)
        Msg("* Lamp shadow cut test ( r__lamp_shadow_cut 2 ): %u tests, %llu lamp pixels, %llu skipped ( %.1f %% ), "
            "different: %llu",
            lsc_test_runs, lsc_test_pixels, lsc_test_skipped,
            lsc_test_pixels ? 100.0 * double(lsc_test_skipped) / double(lsc_test_pixels) : 0.0, lsc_test_diff);
}

void CRenderTarget::accum_volumetric(light* L) {
    // Screen Space Shaders: volumetric lights fade out with distance instead of popping away.
    if (RImplementation.o.ssfx_volumetric && ps_ssfx_volumetric.x > 0) {
        const float Falloff = ps_ssfx_volumetric.y -
                              std::min(std::max((L->vis.distance - 20) * 0.01f, 0.0f), 1.0f) *
                                  ps_ssfx_volumetric.y;
        L->m_volumetric_intensity = Falloff;
        L->flags.bVolumetric = Falloff <= 0 ? false : true;
    }

    // if (L->flags.type != IRender_Light::SPOT) return;
    if (!L->flags.bVolumetric)
        return;

    if (!RImplementation.o.ssfx_volumetric) {
        phase_vol_accumulator();
    } else {
        // Screen Space Shaders: spot and omni volumetrics are accumulated into their own 1/8 res
        // buffer, which the SSFX volumetric blur then reads. Clear it on first use each frame.
        if (!m_bHasActiveVolumetric_spot) {
            m_bHasActiveVolumetric_spot = true;

            FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            HW.pContext->ClearRenderTargetView(rt_ssfx_volumetric->pRT, ColorRGBA);
            // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 ( "r__vol_depth_cut",
            // r4_rendertarget_phase_ssfx.cpp ) - the 1/8 depth of the cut, once a view, from this view's scene
            // depth and projection; it sets ssfx_vol_cut ( 0 = the old path below )
            // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 ( "r__vol_depth_cut",
            // r4_rendertarget_phase_ssfx.cpp ) - глибина зрізу 1/8, раз на вид, з глибини сцени і проєкції цього
            // виду; вона задає ssfx_vol_cut ( 0 = старий шлях нижче )
            ssfx_volumetric_depth_fill();
        }

        // Edited by Ivan Danko, 2026-12-09: the GPU plan, design V1 - with the cut on, the 1/8 depth buffer is
        // bound ( read only: see the depth test after set_Element below ); 0 = no depth buffer, as before
        // Змінено (Ivan Danko, 2026-12-09): план GPU, схема V1 - коли зріз увімкнено, прив'язується буфер глибини
        // 1/8 ( лише читання: див. перевірку глибини після set_Element нижче ); 0 = без буфера глибини, як раніше
        u_setrt(rt_ssfx_volumetric, NULL, NULL, ssfx_vol_cut ? rt_ssfx_volumetric_depth->pZRT : NULL);

        RCache.set_Stencil(FALSE);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_ColorWriteEnable();
    }

    ref_shader shader;
    ref_shader* shader_msaa;

    shader = L->s_volumetric;
    shader_msaa = L->s_volumetric_msaa;
    // Screen Space Shaders, Monolith r4_rendertarget_accum_spot.cpp: the author draws every light
    // with s_accum_volume, never with the light's own volumetric shader. Only s_accum_volume gets
    // the real shadow map assigned below; a light with its own texture (the torch) has "null"
    // there, and drawing it left the next shadowed light reading an empty shadow map.
    if (!shader || RImplementation.o.ssfx_volumetric) {
        shader = s_accum_volume;
        shader_msaa = s_accum_volume_msaa;
    }

    // *** assume accumulator setted up ***
    // *****************************	Mask by stencil *************************************
    BOOL bIntersect = FALSE; // enable_scissor(L);
    {
        // setup xform
        L->xform_calc();
        RCache.set_xform_world(L->m_xform);
        RCache.set_xform_view(Device.mView);
        RCache.set_xform_project(Device.mProject);
        bIntersect = enable_scissor(L);

        // enable_dbt_bounds				(L);
    }

    RCache.set_ColorWriteEnable();
    RCache.set_CullMode(CULL_NONE); // back

    // 2D texgens
    Fmatrix m_Texgen;
    u_compute_texgen_screen(m_Texgen);
    Fmatrix m_Texgen_J;
    u_compute_texgen_jitter(m_Texgen_J);

    // Shadow xform (+texture adjustment matrix)
    Fmatrix m_Shadow, m_Lmap;
    Fmatrix mFrustumSrc;
    CFrustum ClipFrustum;
    {
        float smapsize = float(RImplementation.o.smapsize);
        float fTexelOffs = (.5f / smapsize);
        float view_dim = float(L->X.S.size - 2) / smapsize;
        float view_sx = float(L->X.S.posX + 1) / smapsize;
        float view_sy = float(L->X.S.posY + 1) / smapsize;
        float fRange = float(1.f) * ps_r2_ls_depth_scale;
        float fBias = ps_r2_ls_depth_bias;
        Fmatrix m_TexelAdjust = { view_dim / 2.f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  -view_dim / 2.f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  0.0f,
                                  fRange,
                                  0.0f,
                                  view_dim / 2.f + view_sx + fTexelOffs,
                                  view_dim / 2.f + view_sy + fTexelOffs,
                                  fBias,
                                  1.0f };

        // compute xforms
        Fmatrix xf_world;
        xf_world.invert(Device.mView);
        Fmatrix xf_view = L->X.S.view;
        Fmatrix xf_project;
        xf_project.mul(m_TexelAdjust, L->X.S.project);
        m_Shadow.mul(xf_view, xf_world);
        m_Shadow.mulA_44(xf_project);

        // lmap
        view_dim = 1.f;
        view_sx = 0.f;
        view_sy = 0.f;
        Fmatrix m_TexelAdjust2 = { view_dim / 2.f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   -view_dim / 2.f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   0.0f,
                                   fRange,
                                   0.0f,
                                   view_dim / 2.f + view_sx + fTexelOffs,
                                   view_dim / 2.f + view_sy + fTexelOffs,
                                   fBias,
                                   1.0f };

        // compute xforms
        xf_project.mul(m_TexelAdjust2, L->X.S.project);
        m_Lmap.mul(xf_view, xf_world);
        m_Lmap.mulA_44(xf_project);

        // Compute light frustum in world space
        mFrustumSrc.mul(L->X.S.project, xf_view);
        ClipFrustum.CreateFromMatrix(mFrustumSrc, FRUSTUM_P_ALL);
        //	Adjust frustum far plane
        //	4 - far, 5 - near
        ClipFrustum.planes[4].d -=
            (ClipFrustum.planes[4].d + ClipFrustum.planes[5].d) * (1 - L->m_volumetric_distance);
    }

    //	Calculate camera space AABB
    // xform BB
    /*
    Fbox	BB;
    Fvector	rr; rr.set(L->spatial.sphere.R,L->spatial.sphere.R,L->spatial.sphere.R);
    BB.setb	(L->spatial.sphere.P, rr);

    Fbox	bbp; bbp.invalidate();
    for (u32 i=0; i<8; i++)		{
            Fvector		pt;
            BB.getpoint	(i,pt);
            //Device.mFullTransform.transform	(pt);
            Device.mFullTransform.transform	(mView);
            bbp.modify	(pt);
    }
    */

    //	Calculate camera space AABB
    //	Adjust AABB according to the adjusted distance for the light volume
    Fbox aabb;

    // float	scaledRadius = L->spatial.sphere.R * (1+L->m_volumetric_distance)*0.5f;
    float scaledRadius = L->spatial.sphere.R * L->m_volumetric_distance;
    Fvector rr = Fvector().set(scaledRadius, scaledRadius, scaledRadius);
    Fvector pt = L->spatial.sphere.P;
    pt.sub(L->position);
    pt.mul(L->m_volumetric_distance);
    pt.add(L->position);
    //	Don't adjust AABB
    // float	scaledRadius = L->spatial.sphere.R;
    // Fvector	rr = Fvector().set(scaledRadius,scaledRadius,scaledRadius);
    // Fvector pt = L->spatial.sphere.P;
    Device.mView.transform(pt);
    aabb.setb(pt, rr);
    /*
            //	Calculate presise AABB assuming we are drawing for the spot light
            {
                    aabb.invalidate();
                    Fmatrix	transform;
                    transform.mul( Device.mView, L->m_xform);
                    for (u32 i=0; i<DU_CONE_NUMVERTEX; ++i)
                    {
                            Fvector		pt = du_cone_vertices[i];
                            transform.transform(pt);
                            aabb.modify(pt);
                    }
                    

            }
    */
    // Common constants
    float fQuality;
    int iNumSlises;
    Fvector L_dir, L_clr, L_pos;
    float L_spec;
    L_clr.set(L->color.r, L->color.g, L->color.b);
    // Monolith multiplies the fog distance in before the method is chosen, so both methods use it.
    L_clr.mul(L->m_volumetric_distance);

    if (!RImplementation.o.ssfx_volumetric || ps_ssfx_volumetric.x <= 0) {
        // Stock method
        fQuality = L->m_volumetric_quality;
        iNumSlises = (int)(VOLUMETRIC_SLICES * fQuality);
        //			min 10 surfaces
        iNumSlises = std::max(10, iNumSlises);
        //	Adjust slice intensity
        fQuality = ((float)iNumSlises) / VOLUMETRIC_SLICES;
        L_clr.mul(L->m_volumetric_intensity);
        L_clr.mul(1 / fQuality);
        L_clr.mul(L->get_LOD());
    } else {
        // Screen Space Shaders method: far fewer slices, because the result is blurred afterwards.
        // A point light drawn as six faces, and the actor's own torch, would otherwise stack up to
        // six times brighter than a spot light, so their intensity is scaled down.
        float IntensityMod = 1.0f;

        fQuality = ps_ssfx_volumetric.z;
        iNumSlises = (int)(24 * fQuality);

        if (L->flags.type == IRender_Light::OMNIPART || L->sss_is_playerlight)
            IntensityMod = 0.2f;

        L_clr.mul(L->m_volumetric_intensity * IntensityMod);
        L_clr.mul(1.0f / fQuality);
        L_clr.mul(L->get_LOD());
        fQuality = ((float)iNumSlises) / 120; // Max setting ( 24 * 5 )
    }

    L_spec = u_diffuse2s(L_clr);
    Device.mView.transform_tiny(L_pos, L->position);
    Device.mView.transform_dir(L_dir, L->direction);
    L_dir.normalize();

    // Draw volume with projective texgen
    {
        /*
        // Select shader
        u32		_id					= 0;
        if (L->flags.bShadow)		{
                bool	bFullSize			= (L->X.S.size ==
        RImplementation.o.smapsize); if (L->X.S.transluent)	_id	= SE_L_TRANSLUENT; else if
        (bFullSize)	_id	= SE_L_FULLSIZE; else					_id	=
        SE_L_NORMAL; } else { _id						= SE_L_UNSHADOWED;
                m_Shadow				= m_Lmap;
        }
        RCache.set_Element			(shader->E[ _id ]	);
        */

        //	Set correct depth surface
        //	It's slow. Make this when shader is created
        {
            const char* pszSMapName = nullptr;
            BOOL b_HW_smap = RImplementation.o.HW_smap;
            BOOL b_HW_PCF = RImplementation.o.HW_smap_PCF;
            if (b_HW_smap) {
                if (b_HW_PCF)
                    pszSMapName = r2_RT_smap_depth;
                else
                    pszSMapName = r2_RT_smap_depth;
            } else
                pszSMapName = r2_RT_smap_surf;
            // s_smap
            STextureList* _T = &*s_accum_volume->E[0]->passes[0]->T;

            STextureList::iterator _it = _T->begin();
            STextureList::iterator _end = _T->end();
            for (; _it != _end; _it++) {
                std::pair<u32, ref_texture>& loader = *_it;
                u32 load_id = loader.first;
                //	Shadowmap texture always uses 0 texture unit
                if (load_id == 0) {
                    //	Assign correct texture
                    loader.second.create(pszSMapName);
                }
            }
        }

        RCache.set_Element(shader->E[0]);
        // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 ( "r__vol_depth_cut" ) - after set_Element
        // ( its state would undo these ): the depth test against the 1/8 depth of the cut, no stencil; the pass
        // itself writes no depth ( accum_volumetric.s zb(true,false) ). LESSEQUAL drops before the shader only the
        // points behind the cut - the shader adds 0 for them; mode 2 ( the test ) draws only them ( GREATER )
        // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 ( "r__vol_depth_cut" ) - після set_Element ( його
        // стан скасував би це ): перевірка глибини проти глибини зрізу 1/8, без трафарету; сам прохід глибину не
        // пише ( accum_volumetric.s zb(true,false) ). LESSEQUAL відкидає до шейдера лише точки за зрізом - для них
        // шейдер додає 0; режим 2 ( перевірка ) малює лише їх ( GREATER )
        if (ssfx_vol_cut) {
            RCache.set_Stencil(FALSE);
            RCache.set_Z(TRUE);
            RCache.set_ZFunc(ssfx_vol_cut == 2 ? D3DCMP_GREATER : D3DCMP_LESSEQUAL);
        }

        // Constants
        float att_R = L->m_volumetric_distance * L->range * .95f;
        float att_factor = 1.f / (att_R * att_R);
        RCache.set_c("Ldynamic_pos", L_pos.x, L_pos.y, L_pos.z, att_factor);
        RCache.set_c("Ldynamic_color", L_clr.x, L_clr.y, L_clr.z, L_spec);
        RCache.set_c("m_texgen", m_Texgen);
        RCache.set_c("m_texgen_J", m_Texgen_J);
        RCache.set_c("m_shadow", m_Shadow);
        RCache.set_ca("m_lmap", 0, m_Lmap._11, m_Lmap._21, m_Lmap._31, m_Lmap._41);
        RCache.set_ca("m_lmap", 1, m_Lmap._12, m_Lmap._22, m_Lmap._32, m_Lmap._42);
        RCache.set_c("vMinBounds", aabb.x1, aabb.y1, aabb.z1, 0);
        //	Increase camera-space aabb z size to compensate decrease of slices number
        RCache.set_c("vMaxBounds", aabb.x2, aabb.y2, aabb.z1 + (aabb.z2 - aabb.z1) / fQuality, 0);

        //	Set up user clip planes
        {
            static shared_str strFrustumClipPlane("FrustumClipPlane");
            //	TODO: DX10: Check if it's equivalent to the previouse code.
            // RCache.set_ClipPlanes (TRUE,ClipFrustum.planes,ClipFrustum.p_count);

            //	Transform frustum to clip space
            Fmatrix PlaneTransform;
            PlaneTransform.transpose(Device.mInvFullTransform);
            // HW.pDevice->SetRenderState(D3DRS_CLIPPLANEENABLE, 0x3F);

            for (int i = 0; i < 6; ++i) {
                Fvector4& ClipPlane = *(Fvector4*)&ClipFrustum.planes[i].n.x;
                Fvector4 TransformedPlane;
                PlaneTransform.transform(TransformedPlane, ClipPlane);
                TransformedPlane.mul(-1.0f);
                RCache.set_ca(strFrustumClipPlane, i, TransformedPlane);
                // HW.pDevice->SetClipPlane( i, &TransformedPlane.x);
            }
            /*
            for ( int i=0; i<6; ++i)
            {
                    Fvector4	TransformedPlane;
                    ClipTransform.transform(TransformedPlane, UnitClipPlanes[i]);
                    TransformedPlane.normalize_as_plane();
                    RCache.set_ca(strOOBBClipPlane, i, TransformedPlane);
            }
            */

            /*
            //	Transform frustum to clip space
            Fmatrix PlaneTransform;
            PlaneTransform.transpose(Device.mInvFullTransform);
            HW.pDevice->SetRenderState(D3DRS_CLIPPLANEENABLE, 0x3F);

            for ( int i=0; i<6; ++i)
            {
                    Fvector4	&ClipPlane = *(Fvector4*)&ClipFrustum.planes[i].n.x;
                    Fvector4	TransformedPlane;
                    PlaneTransform.transform(TransformedPlane, ClipPlane);
                    TransformedPlane.mul(-1.0f);
                    HW.pDevice->SetClipPlane( i, &TransformedPlane.x);
            }
            */
        }

        /*
        float	clip[4];
        clip[0] = 1;
        clip[1] =
        clip[2] =
        clip[3] = 0;
        HW.pDevice->SetClipPlane( 0, clip);
        */

        // Fetch4 : enable
        //		if (RImplementation.o.HW_smap_FETCH4)	{
        //. we hacked the shader to force smap on S0
        //#			define FOURCC_GET4  MAKEFOURCC('G','E','T','4')
        //			HW.pDevice->SetSamplerState	( 0, D3DSAMP_MIPMAPLODBIAS, FOURCC_GET4
        //);
        //		}

        RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                    D3DCOLORWRITEENABLE_BLUE);

        RCache.set_Geometry(g_accum_volumetric);
        //	Igor: no need to do it per sub-sample. Plain AA will go just fine.
        // Screen Space Shaders, Monolith r4_rendertarget_accum_spot.cpp: only the slices this
        // light uses are drawn. NOT AS IN MONOLITH: capped at VOLUMETRIC_SLICES, the number of
        // slices g_accum_volumetric holds (quality 5 asks for 120).
        if (RImplementation.o.ssfx_volumetric) {
            const int iDrawSlices = std::min(iNumSlises, int(VOLUMETRIC_SLICES));
            RCache.Render(D3DPT_TRIANGLELIST, 0, 0, iDrawSlices * 4, 0, iDrawSlices * 2);
        } else
            RCache.Render(D3DPT_TRIANGLELIST, 0, 0, VOLUMETRIC_SLICES * 4, 0, VOLUMETRIC_SLICES * 2);

        /*
        if( !RImplementation.o.dx10_msaa )
                RCache.Render(D3DPT_TRIANGLELIST,0,0,iNumSlises*4,0,iNumSlises*2);
        else
        {
                // per pixel
                RCache.set_Element(shader->E[0]);
                RCache.set_Stencil(TRUE,D3DCMP_EQUAL,dwLightMarkerID,0xff,0x00);
                RCache.Render(D3DPT_TRIANGLELIST,0,0,iNumSlises*4,0,iNumSlises*2);

                // per sample
                if( RImplementation.o.dx10_msaa_opt )
                {
                        // per sample
                        RCache.set_Element	(shader_msaa[0]->E[0]);
                        RCache.set_Stencil(TRUE,D3DCMP_EQUAL,dwLightMarkerID|0x80,0xff,0x00);
                        RCache.Render(D3DPT_TRIANGLELIST,0,0,iNumSlises*4,0,iNumSlises*2);
                }
                else
                {
                        for( u32 i = 0; i < RImplementation.o.dx10_msaa_samples; ++i )
                        {
                                RCache.set_Element	      (shader_msaa[i]->E[0]);
                                StateManager.SetSampleMask ( u32(1) << i );
                                RCache.set_Stencil
        (TRUE,D3DCMP_EQUAL,dwLightMarkerID|0x80,0xff,0x00);
                                RCache.Render(D3DPT_TRIANGLELIST,0,0,iNumSlises*4,0,iNumSlises*2);
                        }
                        StateManager.SetSampleMask( 0xffffffff );
                }
        }*/

        RCache.set_ColorWriteEnable();
        // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - after the test of mode 2 the depth test is
        // LESSEQUAL again, as in the pass itself
        // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - після перевірки режиму 2 перевірка глибини знову
        // LESSEQUAL, як у самому проході
        if (ssfx_vol_cut == 2)
            RCache.set_ZFunc(D3DCMP_LESSEQUAL);

        // Fetch4 : disable
        //		if (RImplementation.o.HW_smap_FETCH4)	{
        //. we hacked the shader to force smap on S0
        //#			define FOURCC_GET1  MAKEFOURCC('G','E','T','1')
        //			HW.pDevice->SetSamplerState	( 0, D3DSAMP_MIPMAPLODBIAS, FOURCC_GET1
        //);
        //		}

        //	Restore clip planes
        // HW.pDevice->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
        RCache.set_ClipPlanes(FALSE, (Fmatrix*)0, 0);
    }
    /*
            // blend-copy
            if (!RImplementation.o.fp16_blend)	{
                    u_setrt
       (rt_Accumulator,NULL,NULL,HW.pBaseZB); RCache.set_Element
       (s_accum_mask->E[SE_MASK_ACCUM_VOL]	); RCache.set_c				("m_texgen",
       m_Texgen); RCache.set_c				("m_texgen_J",		m_Texgen_J	);
                    draw_volume					(L);
            }
    */
    // CHK_DX		(HW.pDevice->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE));
    RCache.set_Scissor(0);
}