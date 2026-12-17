#include "stdafx.h"
#include "xrEngine/igame_persistent.h"
#include "xrEngine/environment.h"

#include "xrRenderCommon/dxEnvironmentRender.h"
// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the render parts
// «м≥нено (Ivan Danko, 2026-11-14): пункт 9 "повний зам≥р" - частини рендеру
#include "r4_frame_parts.h"
// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR frame hook-up ( r4_fsr3_frame.h )
// —творено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - п≥дключенн€ FSR до кадру ( r4_fsr3_frame.h )
#include "r4_fsr3_frame.h"

#define STENCIL_CULL 0

void CRenderTarget::DoAsyncScreenshot() {
    //	Igor: screenshot will not have postprocess applied.
    //	TODO: fox that later
    if (RImplementation.m_bMakeAsyncSS) {
        HRESULT hr;

        //	HACK: unbind RT. CopyResourcess needs src and targetr to be unbound.
        // u_setrt				(
        // Device.dwWidth,Device.dwHeight,HW.pBaseRT,NULL,NULL,HW.pBaseZB);

        // ID3DTexture2D *pTex = 0;
        // if (RImplementation.o.dx10_msaa)
        //	pTex = rt_Generic->pSurface;
        // else
        //	pTex = rt_Color->pSurface;

        // HW.pDevice->CopyResource( t_ss_async, pTex );
        ID3DTexture2D* pBuffer;
        hr = HW.m_pSwapChain->GetBuffer(0, __uuidof(ID3D10Texture2D), (LPVOID*)&pBuffer);
        HW.pContext->CopyResource(t_ss_async, pBuffer);

        RImplementation.m_bMakeAsyncSS = false;
    }
}

float hclip(float v, float dim) { return 2.f * v / dim - 1.f; }
void CRenderTarget::phase_combine() {
    PIX_EVENT(phase_combine);

    // Screen Space Shaders: set by any pass that compares this frame's depth against the last
    // one, so the depth buffer is archived at the end of the frame only when something needs it.
    bool ssfx_PrevPos_Requiered = false;

    //	TODO: DX10: Remove half poxel offset
    bool _menu_pp = g_pGamePersistent ? g_pGamePersistent->OnRenderPPUI_query() : false;

    u32 Offset = 0;
    Fvector2 p0, p1;

    //*** exposure-pipeline
    u32 gpu_id = Device.dwFrame % HW.Caps.iGPUNum;
    {
        t_LUM_src->surface_set(rt_LUM_pool[gpu_id * 2 + 0]->pSurface);
        t_LUM_dest->surface_set(rt_LUM_pool[gpu_id * 2 + 1]->pSurface);
    }

    if (RImplementation.o.ssao_hdao && RImplementation.o.ssao_ultra) {
        if (ps_r_ssao > 0) {
            phase_hdao();
        }
    } else {
        if (RImplementation.o.ssao_opt_data) {
            phase_downsamp();
            // phase_ssao();
        } else if (RImplementation.o.ssao_blur_on)
            phase_ssao();
    }
    // Written by Ivan Danko, 2026-12-06: the new frame system, stage 1 "the measurement by group" ( r4_frame_parts.h ):
    // the screen passes of the AO+IL, combine and post parts get a GPU sub-part mark each, right after the pass, so the
    // log shows what each pass costs ( "cpu_frame_stats 1", the main view only ). A pass that does not run this frame
    // sets no mark: the next mark of its part takes the time. Only measured: the work is the same.
    // —творено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 "зам≥р за групами" ( r4_frame_parts.h ): екранн≥
    // проходи частин AO+IL, combine ≥ post отримують кожен свою м≥тку п≥дчастини GPU одразу п≥сл€ проходу, тож журнал
    // показуЇ ц≥ну кожного проходу ( "cpu_frame_stats 1", лише основний вид ). ѕрох≥д, €кий у цьому кадр≥ не йде, не
    // ставить м≥тки: його час бере наступна м≥тка його частини. Ћише зам≥р: робота та сама.
    r4_gpu_sub_mark("stock AO");

    // Save previus and current matrices
    Fvector2 m_blur_scale;
    {
        static Fmatrix m_saved_viewproj;

        if (!Device.scopeLensPass) {
            static Fvector3 saved_position;
            Position_previous.set(saved_position);
            saved_position.set(Device.vCameraPosition);

            // (new-camera) -> (world) -> (old_viewproj)
            Fmatrix m_invview;
            m_invview.invert(Device.mView);
            Matrix_previous.mul(m_saved_viewproj, m_invview);
            Matrix_current.set(Device.mProject);
            m_saved_viewproj.set(Device.mFullTransform);
        }
        float scale = Device.scopeLensPass ? 0.f : ps_r2_mblur / 2.f;
        m_blur_scale.set(scale, -scale).div(12.f);
    }

    // Screen Space Shaders: ambient occlusion and indirect light.
    // Both write their own accumulator and are skipped while the scope lens renders its own
    // view of the world, exactly as Monolith skips them on a second viewport frame.
    if (RImplementation.o.ssfx_core && !Device.scopeLensPass) {
        FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        HW.pContext->ClearRenderTargetView(rt_ssfx_temp->pRT, ColorRGBA);
        HW.pContext->ClearRenderTargetView(rt_ssfx_temp2->pRT, ColorRGBA);

        if (RImplementation.o.ssfx_ao && ps_ssfx_ao.y > 0) {
            ssfx_PrevPos_Requiered = true;
            phase_ssfx_ao();
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("SSS AO");
        }

        if (RImplementation.o.ssfx_il && ps_ssfx_il.y > 0) {
            ssfx_PrevPos_Requiered = true;
            phase_ssfx_il();
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("SSS IL");
        }
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the ambient occlusion and the
    // indirect light end here
    // «м≥нено (Ivan Danko, 2026-11-14): пункт 9 "повний зам≥р" - тут зак≥нчуютьс€ зат≥ненн€
    // навколишнього св≥тла й непр€ме св≥тло
    r4_frame_parts_mark(R4P_AO_IL);

    FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    // low/hi RTs
    if (!RImplementation.o.dx10_msaa) {
        HW.pContext->ClearRenderTargetView(rt_Generic_0->pRT, ColorRGBA);
        HW.pContext->ClearRenderTargetView(rt_Generic_1->pRT, ColorRGBA);
        u_setrt(rt_Generic_0, rt_Generic_1, 0, HW.pBaseZB);
    } else {
        HW.pContext->ClearRenderTargetView(rt_Generic_0_r->pRT, ColorRGBA);
        HW.pContext->ClearRenderTargetView(rt_Generic_1_r->pRT, ColorRGBA);
        u_setrt(rt_Generic_0_r, rt_Generic_1_r, 0, RImplementation.Target->rt_MSAADepth->pZRT);
    }
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    BOOL split_the_scene_to_minimize_wait = FALSE;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE))
        split_the_scene_to_minimize_wait = TRUE;

    // draw skybox
    if (1) {
        //	Moved to shader!
        // RCache.set_ColorWriteEnable					();
        //	Moved to shader!
        // RCache.set_Z(FALSE);
        g_pGamePersistent->Environment().RenderSky();

        //	Igor: Render clouds before compine without Z-test
        //	to avoid siluets. HOwever, it's a bit slower process.
        g_pGamePersistent->Environment().RenderClouds();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("sky + clouds");

        //	Moved to shader!
        // RCache.set_Z(TRUE);
    }

    //
    // if (RImplementation.o.bug)	{
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    if (RImplementation.o.nvstencil) {
        u_stencil_optimize(CRenderTarget::SO_Combine);
        RCache.set_ColorWriteEnable();
    }
    //}

    // Draw full-screen quad textured with our scene image
    if (!_menu_pp) {
        PIX_EVENT(combine_1);
        // Compute params
        Fmatrix m_v2w;
        m_v2w.invert(Device.mView);
        CEnvDescriptorMixer& envdesc = *g_pGamePersistent->Environment().CurrentEnv;
        const float minamb = 0.001f;
        Fvector4 ambclr = { std::max(envdesc.ambient.x * 2, minamb),
                            std::max(envdesc.ambient.y * 2, minamb),
                            std::max(envdesc.ambient.z * 2, minamb), 0 };
        ambclr.mul(ps_r2_sun_lumscale_amb);

        //.		Fvector4	envclr			= { envdesc.sky_color.x*2+EPS,
        //envdesc.sky_color.y*2+EPS,	envdesc.sky_color.z*2+EPS,	envdesc.weight
        //};
        Fvector4 envclr = { envdesc.hemi_color.x * 2 + EPS, envdesc.hemi_color.y * 2 + EPS,
                            envdesc.hemi_color.z * 2 + EPS, envdesc.weight };

        Fvector4 fogclr = { envdesc.fog_color.x, envdesc.fog_color.y, envdesc.fog_color.z, 0 };
        envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.z *= 2 * ps_r2_sun_lumscale_hemi;
        Fvector4 sunclr, sundir;

        float fSSAONoise = 2.0f;
        fSSAONoise *= tan(deg2rad(67.5f / 2.0f));
        fSSAONoise /= tan(deg2rad(Device.fFOV / 2.0f));

        float fSSAOKernelSize = 150.0f;
        fSSAOKernelSize *= tan(deg2rad(67.5f / 2.0f));
        fSSAOKernelSize /= tan(deg2rad(Device.fFOV / 2.0f));

        // sun-params
        {
            light* fuckingsun = (light*)RImplementation.Lights.sun_adapted._get();
            Fvector L_dir, L_clr;
            float L_spec;
            L_clr.set(fuckingsun->color.r, fuckingsun->color.g, fuckingsun->color.b);
            L_spec = u_diffuse2s(L_clr);
            Device.mView.transform_dir(L_dir, fuckingsun->direction);
            L_dir.normalize();

            sunclr.set(L_clr.x, L_clr.y, L_clr.z, L_spec);
            sundir.set(L_dir.x, L_dir.y, L_dir.z, 0);
        }

        /*
        // Fill VB
        //float	_w					= float(Device.dwWidth);
        //float	_h					= float(Device.dwHeight);
        //p0.set						(.5f/_w, .5f/_h);
        //p1.set						((_w+.5f)/_w, (_h+.5f)/_h );
        //p0.set						(.5f/_w, .5f/_h);
        //p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        Fvector4* pv				= (Fvector4*)	RCache.Vertex.Lock
        (4,g_combine_VP->vb_stride,Offset);
        //pv->set						(hclip(EPS,		_w),
        hclip(_h+EPS,	_h),	p0.x, p1.y);	pv++;
        //pv->set						(hclip(EPS,		_w),
        hclip(EPS,		_h),	p0.x, p0.y);	pv++;
        //pv->set						(hclip(_w+EPS,	_w),
        hclip(_h+EPS,	_h),	p1.x, p1.y);	pv++;
        //pv->set						(hclip(_w+EPS,	_w),
        hclip(EPS,		_h),	p1.x, p0.y);	pv++;
        pv->set						(-1,	1,	0, 1);	pv++;
        pv->set						(-1,	-1,	0, 0);	pv++;
        pv->set						(1,		1,	1, 1);	pv++;
        pv->set						(1,		-1,	1, 0);	pv++;
        RCache.Vertex.Unlock		(4,g_combine_VP->vb_stride);
        */

        // Fill VB
        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
        float scale_X = float(r4_scale_w()) / float(TEX_jitter);
        float scale_Y = float(r4_scale_h()) / float(TEX_jitter);

        // Fill vertex buffer
        FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
        pv++;
        pv->set(-1, -1, 0, 0, 0, 0, 0);
        pv++;
        pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
        pv++;
        pv->set(1, -1, 1, 0, 0, scale_X, 0);
        pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        dxEnvDescriptorMixerRender& envdescren =
            *(dxEnvDescriptorMixerRender*)(&*envdesc.m_pDescriptorMixer);

        // Setup textures
        ID3DBaseTexture* e0 = _menu_pp ? 0 : envdescren.sky_r_textures_env[0].second->surface_get();
        ID3DBaseTexture* e1 = _menu_pp ? 0 : envdescren.sky_r_textures_env[1].second->surface_get();
        t_envmap_0->surface_set(e0);
        _RELEASE(e0);
        t_envmap_1->surface_set(e1);
        _RELEASE(e1);

        // Draw
        RCache.set_Element(s_combine->E[0]);
        // RCache.set_Geometry			(g_combine_VP		);
        RCache.set_Geometry(g_combine);

        RCache.set_c("m_v2w", m_v2w);
        RCache.set_c("L_ambient", ambclr);

        RCache.set_c("Ldynamic_color", sunclr);
        RCache.set_c("Ldynamic_dir", sundir);

        RCache.set_c("env_color", envclr);
        RCache.set_c("fog_color", fogclr);

        RCache.set_c("ssao_noise_tile_factor", fSSAONoise);
        RCache.set_c("ssao_kernel_size", fSSAOKernelSize);

        if (!RImplementation.o.dx10_msaa)
            RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
        else {
            RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x01, 0x81, 0);
            RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            if (RImplementation.o.dx10_msaa_opt) {
                RCache.set_Element(s_combine_msaa[0]->E[0]);
                RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0);
                RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            } else {
                for (u32 i = 0; i < RImplementation.o.dx10_msaa_samples; ++i) {
                    RCache.set_Element(s_combine_msaa[i]->E[0]);
                    StateManager.SetSampleMask(u32(1) << i);
                    RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0);
                    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
                }
                StateManager.SetSampleMask(0xffffffff);
            }
            RCache.set_Stencil(FALSE, D3DCMP_EQUAL, 0x01, 0xff, 0);
        }
    }
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
    r4_gpu_sub_mark("combine 1");

    // Copy previous rt
    // Edited by Ivan Danko, 2026-12-03: rt->pSurface, not rt->pTexture->surface_get(), which adds a
    // reference that nothing released ( a leak each time this copy ran ); it is the same texture.
    // «м≥нено (Ivan Danko, 2026-12-03): rt->pSurface, а не rt->pTexture->surface_get(), що додаЇ
    // посиланн€, €ке н≥хто не зв≥льн€в ( вит≥к при кожному коп≥юванн≥ ); це та сама текстура.
    if (RImplementation.o.ssfx_core) {
        if (!RImplementation.o.dx10_msaa)
            HW.pContext->CopyResource(rt_Generic_temp->pSurface,
                                      rt_Generic_0->pSurface);
        else
            HW.pContext->CopyResource(rt_Generic_temp->pSurface,
                                      rt_Generic_0_r->pSurface);
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("scene copy");

        // Screen space reflections. Reads the scene copy made just above, and ends by writing
        // the reflections back into the generic RT the forward pass picks up next.
        if (RImplementation.o.ssfx_ssr && !Device.scopeLensPass) {
            ssfx_PrevPos_Requiered = true;
            phase_ssfx_ssr();
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("SSS SSR");
        }

        // Water reflections. The water surfaces are drawn once at reduced resolution into their
        // own buffer, blurred, and the wave height map is refreshed for the pass that follows.
        if (RImplementation.o.ssfx_water && !Device.scopeLensPass) {
            FLOAT WaterRGBA[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            HW.pContext->ClearRenderTargetView(rt_ssfx_temp->pRT, WaterRGBA);
            HW.pContext->ClearRenderTargetView(rt_ssfx_temp2->pRT, WaterRGBA);

            u_setrt(rt_ssfx_temp, 0, 0, 0);

            // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
            // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
            float w = float(r4_scale_w());
            float h = float(r4_scale_h());

            // Render Scale
            set_viewport_size(HW.pContext, w / ps_ssfx_water.x, h / ps_ssfx_water.x);

            // Render Water SSR
            RCache.set_xform_world(Fidentity);
            RImplementation.r_dsgraph_render_water_ssr();

            // Restore Viewport
            set_viewport_size(HW.pContext, w, h);

            // Save Frame
            // Edited by Ivan Danko, 2026-12-03: rt->pSurface, not rt->pTexture->surface_get(), which adds a
            // reference that nothing released ( a leak each time this copy ran ); it is the same texture.
            // «м≥нено (Ivan Danko, 2026-12-03): rt->pSurface, а не rt->pTexture->surface_get(), що додаЇ
            // посиланн€, €ке н≥хто не зв≥льн€в ( вит≥к при кожному коп≥юванн≥ ); це та сама текстура.
            HW.pContext->CopyResource(rt_ssfx_water->pSurface,
                                      rt_ssfx_temp->pSurface);

            // Water SSR Blur
            phase_ssfx_water_blur();

            // Water waves
            phase_ssfx_water_waves();
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("SSS water reflections");
        }
    }

    // Monolith r4_rendertarget_phase_combine.cpp:372-405, in the donor's order: water, then rain,
    // then the scene copy the glass refracts - all of it before the forward pass, so that glass
    // and the other see-through geometry are drawn over the rain and show it through them.
    if (!RImplementation.o.dx10_msaa)
        u_setrt(rt_Generic_0, 0, 0, HW.pBaseZB);
    else
        u_setrt(rt_Generic_0_r, 0, 0, rt_MSAADepth->pZRT);

    // Final water rendering ( All the code above can be omitted if the Water module isn't
    // installed )
    RCache.set_xform_world(Fidentity);
    RImplementation.r_dsgraph_render_water();
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
    r4_gpu_sub_mark("water");

    {
        if (RImplementation.o.ssfx_rain) {
            phase_ssfx_rain(); // Render a small color buffer to do the refraction and more
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("SSS rain");

            if (!RImplementation.o.dx10_msaa)
                u_setrt(rt_Generic_0, 0, rt_ssfx_motion_vectors, HW.pBaseZB);
            else
                u_setrt(rt_Generic_0_r, 0, rt_ssfx_motion_vectors, rt_MSAADepth->pZRT);
        }

        // With SSS off the rain keeps the game's own place, at the end of the forward pass
        // ( render_forward, r4_R_render.cpp ).
        if (RImplementation.o.ssfx_core)
            g_pGamePersistent->Environment().RenderLast(); // rain/thunder-bolts
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("rain + thunderbolts");
    }

    // Update rt_Generic_temp ( rain and water ). The buffer exists only with the core installed.
    // Edited by Ivan Danko, 2026-12-03: rt->pSurface, not rt->pTexture->surface_get(), which adds a
    // reference that nothing released ( a leak each time this copy ran ); it is the same texture.
    // «м≥нено (Ivan Danko, 2026-12-03): rt->pSurface, а не rt->pTexture->surface_get(), що додаЇ
    // посиланн€, €ке н≥хто не зв≥льн€в ( вит≥к при кожному коп≥юванн≥ ); це та сама текстура.
    if (RImplementation.o.ssfx_core && RImplementation.o.ssfx_glass) {
        if (!RImplementation.o.dx10_msaa)
            HW.pContext->CopyResource(rt_Generic_temp->pSurface,
                                      rt_Generic_0->pSurface);
        else
            HW.pContext->CopyResource(rt_Generic_temp->pSurface,
                                      rt_Generic_0_r->pSurface);
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("glass copy");
    }

    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the combine, the reflections and
    // the water end here
    // «м≥нено (Ivan Danko, 2026-11-14): пункт 9 "повний зам≥р" - тут зак≥нчуютьс€ поЇднанн€,
    // в≥дбитт€ й вода
    r4_frame_parts_mark(R4P_COMBINE);

    // Forward rendering
    {
        PIX_EVENT(Forward_rendering);
        if (!RImplementation.o.dx10_msaa)
            u_setrt(rt_Generic_0, 0, rt_ssfx_motion_vectors, HW.pBaseZB); // LDR RT
        else
            u_setrt(rt_Generic_0_r, 0, rt_ssfx_motion_vectors,
                    RImplementation.Target->rt_MSAADepth->pZRT); // LDR RT
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        //	TODO: DX10: CHeck this!
        // g_pGamePersistent->Environment().RenderClouds	();
        RImplementation.render_forward();
        if (g_pGamePersistent && !Device.scopeLensPass)
            g_pGamePersistent->OnRenderPPUI_main(); // PP-UI
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the transparent geometry ends here
    // «м≥нено (Ivan Danko, 2026-11-14): пункт 9 "повний зам≥р" - тут зак≥нчуЇтьс€ прозора
    // геометр≥€
    r4_frame_parts_mark(R4P_TRANSPARENT);

    //	Igor: for volumetric lights
    //	combine light volume here
    if (RImplementation.o.ssfx_volumetric) {
        // Screen Space Shaders give spot and omni lights their own volumetric accumulator, so the
        // combine has to run when either source produced something this frame.
        if (m_bHasActiveVolumetric || m_bHasActiveVolumetric_spot)
            phase_combine_volumetric();
    } else {
        if (m_bHasActiveVolumetric)
            phase_combine_volumetric();
    }
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
    r4_gpu_sub_mark("volumetric light");

    // Perform blooming filter and distortion if needed
    RCache.set_Stencil(FALSE);

    if (RImplementation.o.dx10_msaa) {
        // we need to resolve rt_Generic_1 into rt_Generic_1_r
        // Edited by Ivan Danko, 2026-12-03: rt->pSurface, not rt->pTexture->surface_get(), which adds a
        // reference that nothing released ( a leak each time this ran ); it is the same texture.
        // «м≥нено (Ivan Danko, 2026-12-03): rt->pSurface, а не rt->pTexture->surface_get(), що додаЇ
        // посиланн€, €ке н≥хто не зв≥льн€в ( вит≥к при кожному виконанн≥ ); це та сама текстура.
        HW.pContext->ResolveSubresource(rt_Generic_1->pSurface, 0,
                                        rt_Generic_1_r->pSurface, 0,
                                        DXGI_FORMAT_R8G8B8A8_UNORM);
        HW.pContext->ResolveSubresource(rt_Generic_0->pSurface, 0,
                                        rt_Generic_0_r->pSurface, 0,
                                        DXGI_FORMAT_R8G8B8A8_UNORM);
    }

    // Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - FSR ( console r__upscaler ) works on the
    // finished scene here, before the bloom, the screen-space stage and the final combine: every pass
    // below reads the FSR frame from rt_Generic_0. Not in the 3D scope lens pass and not under the menu.
    // —творено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - FSR ( консоль r__upscaler ) обробл€Ї
    // готову сцену тут, до блуму, екранного етапу ≥ ф≥нального поЇднанн€: кожен прох≥д нижче читаЇ
    // кадр FSR з rt_Generic_0. Ќе в проход≥ л≥нзи 3D-приц≥лу ≥ не п≥д меню.
    const bool fsr_ran = !_menu_pp && r4_fsr3_frame_run(*this);
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here ( only when FSR ran )
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU ( лише коли FSR
    // працював )
    if (fsr_ran)
        r4_gpu_sub_mark("FSR");

    // Written by Ivan Danko, 2026-12-09: FSR step, stage 2 - the upscale point: every pass below works at the
    // display size ( r4_scale.h ), in the 3D scope lens pass too ( no FSR there )
    // —творено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - точка апскейлу: кожен прох≥д нижче працюЇ з розм≥ром
    // виводу ( r4_scale.h ), ≥ в проход≥ л≥нзи 3D-приц≥лу ( там немаЇ FSR )
    r4_scale_upscale_done();

    // for msaa we need a resolved color buffer - Holger
    phase_bloom(); // HDR RT invalidated here
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
    r4_gpu_sub_mark("bloom");

    // RImplementation.rmNormal();
    // u_setrt(rt_Generic_1,0,0,HW.pBaseZB);

    // Distortion filter
    BOOL bDistort = RImplementation.o.distortion_enabled; // This can be modified
    {
        if ((0 == RImplementation.mapDistort.size()) && !_menu_pp)
            bDistort = FALSE;
        if (bDistort) {
            PIX_EVENT(render_distort_objects);
            FLOAT ColorRGBA[4] = { 127.0f / 255.0f, 127.0f / 255.0f, 0.0f, 127.0f / 255.0f };
            if (!RImplementation.o.dx10_msaa) {
                u_setrt(rt_Generic_1, 0, 0, HW.pBaseZB); // Now RT is a distortion mask
                HW.pContext->ClearRenderTargetView(rt_Generic_1->pRT, ColorRGBA);
            } else {
                u_setrt(rt_Generic_1_r, 0, 0,
                        RImplementation.Target->rt_MSAADepth->pZRT); // Now RT is a distortion mask
                HW.pContext->ClearRenderTargetView(rt_Generic_1_r->pRT, ColorRGBA);
            }
            RCache.set_CullMode(CULL_CCW);
            RCache.set_Stencil(FALSE);
            RCache.set_ColorWriteEnable();
            // CHK_DX(HW.pDevice->Clear	( 0L, NULL, D3DCLEAR_TARGET, color_rgba(127,127,0,127),
            // 1.0f, 0L));
            RImplementation.r_dsgraph_render_distort();
            if (g_pGamePersistent && !Device.scopeLensPass)
                g_pGamePersistent->OnRenderPPUI_PP(); // PP-UI
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("distortion");
        }
    }

    /*
       if( RImplementation.o.dx10_msaa )
       {
          // we need to resolve rt_Generic_1 into rt_Generic_1_r
          if( bDistort )
             HW.pDevice->ResolveSubresource( rt_Generic_1_r->pTexture->surface_get(), 0,
       rt_Generic_1->pTexture->surface_get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM );
       }
       */

    // OGSE screen-space sun shafts. Monolith r4_rendertarget_phase_combine.cpp:503-507 puts the
    // call exactly here, after the distortion mask and before the screen-space stage, because the
    // pass reads the finished scene out of the generic RT and writes it back.
    // With SSS off neither the phase nor its shaders exist ( r4_rendertarget.cpp ).
    if (!_menu_pp && RImplementation.o.ssfx_core) {
        if (ps_sunshafts_mode == R2SS_SCREEN_SPACE || ps_sunshafts_mode == R2SS_COMBINE_SUNSHAFTS)
            phase_sunshafts();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("sun shafts");
    }

    // Screen Space Shaders, screen space stage.
    // Each of these reads the finished scene out of the generic RT, renders through rt_Color (or
    // rt_Generic under MSAA) as scratch and copies the result back, so they have to sit after the
    // distortion mask and before the final combine writes that same colour buffer for real.
    if (RImplementation.o.ssfx_core) {
        RCache.set_Stencil(FALSE);

        if (RImplementation.o.ssfx_fog && ps_ssfx_fog_scattering > 0)
            phase_ssfx_fog_scattering();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("SSS fog scattering");

        // The lens projection differs from the main view used to build motion vectors.
        if (!Device.scopeLensPass && RImplementation.o.ssfx_motionblur && ps_ssfx_motionblur.y > 0)
            phase_ssfx_motion_blur();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("SSS motion blur");

        // Compute blur textures. Monolith r4_rendertarget_phase_combine.cpp:524-526 runs this on
        // every frame except second-viewport ones; the scope lens pass is this engine's
        // counterpart of those. The SSFX bloom ( s_scene ) and depth of field ( s_blur_2 ) both
        // sample rt_blur_2, and nothing else refills it once fog scattering is switched off.
        if (!Device.scopeLensPass)
            phase_blur();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("blur");

        // The bloom buffer is what the combine shader samples as s_ssfx_bloom. Clear it instead
        // of filling it while the scope lens renders, so the lens cannot inherit a bloom built
        // from the player's own view.
        if (RImplementation.o.ssfx_bloom) {
            if (!Device.scopeLensPass)
                phase_ssfx_bloom();
            else
                HW.pContext->ClearRenderTargetView(rt_ssfx_bloom1->pRT, ColorRGBA);
            // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
            // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
            r4_gpu_sub_mark("SSS bloom");
        }

        // Depth of field, Monolith r4_rendertarget_phase_combine.cpp:541-544.
        // NOT AS IN MONOLITH: the donor also runs it on second-viewport frames. Here the scope
        // lens pass skips it, because phase_blur is skipped there as well and the far blur would
        // then be taken from an rt_blur_2 that was built for another view.
        if (ps_r2_ls_flags.test(R2FLAG_DOF) && !Device.scopeLensPass)
            phase_dof();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("DOF");

        // Keep the TAA history in main-view coordinates across both passes.
        // Edited by Ivan Danko, 2026-12-02: FSR step, stage 1 - FSR replaces the SSS TAA in the frames
        // it runs in ( fsr_ran ).
        // «м≥нено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - FSR зам≥нюЇ TAA SSS у кадрах, де в≥н
        // працюЇ ( fsr_ran ).
        if (!Device.scopeLensPass && RImplementation.o.ssfx_taa && ps_ssfx_taa.x > 0 && !fsr_ran)
            phase_ssfx_taa();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("SSS TAA");

        // Edited by Ivan Danko, 2026-12-03: rt->pSurface, not rt->pTexture->surface_get(), which adds a
        // reference that nothing released ( a leak each time this copy ran ); it is the same texture.
        // «м≥нено (Ivan Danko, 2026-12-03): rt->pSurface, а не rt->pTexture->surface_get(), що додаЇ
        // посиланн€, €ке н≥хто не зв≥льн€в ( вит≥к при кожному коп≥юванн≥ ); це та сама текстура.
        if (ssfx_PrevPos_Requiered)
            HW.pContext->CopyResource(rt_ssfx_prevPos->pSurface,
                                      rt_Position->pSurface);
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("position copy");
    }

    // PP enabled ?
    //	Render to RT texture to be able to copy RT even in windowed mode.
    BOOL PP_Complex = u_need_PP() | (BOOL)RImplementation.m_bMakeAsyncSS;
    if (_menu_pp)
        PP_Complex = FALSE;

    if (!_menu_pp && !Device.scopeLensPass) {
        if (ps_r2_rain_drops_flags.test(R2FLAG_RAIN_DROPS))
            PhaseRainDrops();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("rain drops");
    }

    // HOLGER - HACK
    PP_Complex = TRUE;

    // Combine everything + perform AA
    if (RImplementation.o.dx10_msaa) {
        if (PP_Complex)
            u_setrt(rt_Generic, 0, 0, HW.pBaseZB); // LDR RT
        else
            u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, NULL, NULL, HW.pBaseZB);
    } else {
        if (PP_Complex)
            u_setrt(rt_Color, 0, 0, HW.pBaseZB); // LDR RT
        else
            u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, NULL, NULL, HW.pBaseZB);
    }
    //. u_setrt				(
    //Device.dwWidth,Device.dwHeight,HW.pBaseRT,NULL,NULL,HW.pBaseZB);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    if (1) {
        PIX_EVENT(combine_2);
        //
        struct v_aa {
            Fvector4 p;
            Fvector2 uv0;
            Fvector2 uv1;
            Fvector2 uv2;
            Fvector2 uv3;
            Fvector2 uv4;
            Fvector4 uv5;
            Fvector4 uv6;
        };

        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
        float _w = float(r4_scale_w());
        float _h = float(r4_scale_h());
        float ddw = 1.f / _w;
        float ddh = 1.f / _h;
        p0.set(.5f / _w, .5f / _h);
        p1.set((_w + .5f) / _w, (_h + .5f) / _h);

        // Fill vertex buffer
        v_aa* pv = (v_aa*)RCache.Vertex.Lock(4, g_aa_AA->vb_stride, Offset);
        pv->p.set(EPS, float(_h + EPS), EPS, 1.f);
        pv->uv0.set(p0.x, p1.y);
        pv->uv1.set(p0.x - ddw, p1.y - ddh);
        pv->uv2.set(p0.x + ddw, p1.y + ddh);
        pv->uv3.set(p0.x + ddw, p1.y - ddh);
        pv->uv4.set(p0.x - ddw, p1.y + ddh);
        pv->uv5.set(p0.x - ddw, p1.y, p1.y, p0.x + ddw);
        pv->uv6.set(p0.x, p1.y - ddh, p1.y + ddh, p0.x);
        pv++;
        pv->p.set(EPS, EPS, EPS, 1.f);
        pv->uv0.set(p0.x, p0.y);
        pv->uv1.set(p0.x - ddw, p0.y - ddh);
        pv->uv2.set(p0.x + ddw, p0.y + ddh);
        pv->uv3.set(p0.x + ddw, p0.y - ddh);
        pv->uv4.set(p0.x - ddw, p0.y + ddh);
        pv->uv5.set(p0.x - ddw, p0.y, p0.y, p0.x + ddw);
        pv->uv6.set(p0.x, p0.y - ddh, p0.y + ddh, p0.x);
        pv++;
        pv->p.set(float(_w + EPS), float(_h + EPS), EPS, 1.f);
        pv->uv0.set(p1.x, p1.y);
        pv->uv1.set(p1.x - ddw, p1.y - ddh);
        pv->uv2.set(p1.x + ddw, p1.y + ddh);
        pv->uv3.set(p1.x + ddw, p1.y - ddh);
        pv->uv4.set(p1.x - ddw, p1.y + ddh);
        pv->uv5.set(p1.x - ddw, p1.y, p1.y, p1.x + ddw);
        pv->uv6.set(p1.x, p1.y - ddh, p1.y + ddh, p1.x);
        pv++;
        pv->p.set(float(_w + EPS), EPS, EPS, 1.f);
        pv->uv0.set(p1.x, p0.y);
        pv->uv1.set(p1.x - ddw, p0.y - ddh);
        pv->uv2.set(p1.x + ddw, p0.y + ddh);
        pv->uv3.set(p1.x + ddw, p0.y - ddh);
        pv->uv4.set(p1.x - ddw, p0.y + ddh);
        pv->uv5.set(p1.x - ddw, p0.y, p0.y, p1.x + ddw);
        pv->uv6.set(p1.x, p0.y - ddh, p0.y + ddh, p1.x);
        pv++;
        RCache.Vertex.Unlock(4, g_aa_AA->vb_stride);

        //	Set up variable
        Fvector2 vDofKernel;
        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
        vDofKernel.set(0.5f / r4_scale_w(), 0.5f / r4_scale_h());
        vDofKernel.mul(ps_r2_dof_kernel_size);

        // Draw COLOR
        if (!RImplementation.o.dx10_msaa) {
            if (ps_r2_ls_flags.test(R2FLAG_AA))
                RCache.set_Element(s_combine->E[bDistort ? 3 : 1]); // look at blender_combine.cpp
            else
                RCache.set_Element(s_combine->E[bDistort ? 4 : 2]); // look at blender_combine.cpp
        } else {
            if (ps_r2_ls_flags.test(R2FLAG_AA))
                RCache.set_Element(
                    s_combine_msaa[0]->E[bDistort ? 3 : 1]); // look at blender_combine.cpp
            else
                RCache.set_Element(
                    s_combine_msaa[0]->E[bDistort ? 4 : 2]); // look at blender_combine.cpp
        }
        RCache.set_c("e_barrier", ps_r2_aa_barier.x, ps_r2_aa_barier.y, ps_r2_aa_barier.z, 0);
        RCache.set_c("e_weights", ps_r2_aa_weight.x, ps_r2_aa_weight.y, ps_r2_aa_weight.z, 0);
        RCache.set_c("e_kernel", ps_r2_aa_kernel, ps_r2_aa_kernel, ps_r2_aa_kernel, 0);
        RCache.set_c("m_current", Matrix_current);
        RCache.set_c("m_previous", Matrix_previous);
        RCache.set_c("m_blur", m_blur_scale.x, m_blur_scale.y, 0, 0);
        Fvector3 dof;
        g_pGamePersistent->GetCurrentDof(dof);
        RCache.set_c("dof_params", dof.x, dof.y, dof.z, ps_r2_dof_sky);
        //.		RCache.set_c				("dof_params",	ps_r2_dof.x,
        //ps_r2_dof.y, ps_r2_dof.z, ps_r2_dof_sky);
        RCache.set_c("dof_kernel", vDofKernel.x, vDofKernel.y, ps_r2_dof_kernel_size, 0);

        RCache.set_c("tnmp_a", ps_r2_tnmp_a);
        RCache.set_c("tnmp_b", ps_r2_tnmp_b);
        RCache.set_c("tnmp_c", ps_r2_tnmp_c);
        RCache.set_c("tnmp_d", ps_r2_tnmp_d);
        RCache.set_c("tnmp_e", ps_r2_tnmp_e);
        RCache.set_c("tnmp_f", ps_r2_tnmp_f);
        RCache.set_c("tnmp_w", ps_r2_tnmp_w);

        RCache.set_c("tnmp_exposure", ps_r2_tnmp_exposure);
        RCache.set_c("tnmp_gamma", ps_r2_tnmp_gamma);
        RCache.set_c("tnmp_onoff", ps_r2_tnmp_onoff);

        RCache.set_Geometry(g_aa_AA);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
    r4_gpu_sub_mark("combine 2");
    RCache.set_Stencil(FALSE);

    //	if FP16-BLEND !not! supported - draw flares here, overwise they are already in the bloom
    //target
    /* if (!RImplementation.o.fp16_blend)*/ g_pGamePersistent->Environment()
        .RenderFlares(); // lens-flares
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
    r4_gpu_sub_mark("lens flares");

    //	PP-if required
    // The lens image is copied from rt_Generic_0, not from the back buffer.
    // Do not run a second full-screen postprocess over the player's frame.
    if (PP_Complex && !Device.scopeLensPass) {
        PIX_EVENT(phase_pp);
        phase_pp();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("post-process");
    }

    // In an active 3D scope, the lens must be the last optical layer. The
    // final combine and postprocess read the opaque HUD's depth and normals;
    // drawing the lens before them lets the housing bleed back into its image.
    if (Device.scopeLensActive && !Device.scopeLensPass) {
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        RImplementation.r_dsgraph_render_sorted();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("3D scope lens");
    }
    if (!Device.scopeLensPass && RImplementation.mapHUDDisplay.size()) {
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        RImplementation.r_dsgraph_render_hud_display();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // «м≥нено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут зак≥нчуЇтьс€ п≥дчастина GPU
        r4_gpu_sub_mark("HUD displays");
    }

    //	Re-adapt luminance
    RCache.set_Stencil(FALSE);

    //*** exposure-pipeline-clear
    {
        if (!Device.scopeLensPass)
            std::swap(rt_LUM_pool[gpu_id * 2 + 0], rt_LUM_pool[gpu_id * 2 + 1]);
        t_LUM_src->surface_set(NULL);
        t_LUM_dest->surface_set(NULL);
    }

#ifdef DEBUG
    RCache.set_CullMode(CULL_CCW);
    static xr_vector<Fplane> saved_dbg_planes;
    if (bDebug)
        saved_dbg_planes = dbg_planes;
    else
        dbg_planes = saved_dbg_planes;
    if (1)
        for (u32 it = 0; it < dbg_planes.size(); it++) {
            Fplane& P = dbg_planes[it];
            Fvector zero;
            zero.mul(P.n, P.d);

            Fvector L_dir, L_up = P.n, L_right;
            L_dir.set(0, 0, 1);
            if (xr::abs(L_up.dotproduct(L_dir)) > .99f)
                L_dir.set(1, 0, 0);
            L_right.crossproduct(L_up, L_dir);
            L_right.normalize();
            L_dir.crossproduct(L_right, L_up);
            L_dir.normalize();

            Fvector p0, p1, p2, p3;
            float sz = 100.f;
            p0.mad(zero, L_right, sz).mad(L_dir, sz);
            p1.mad(zero, L_right, sz).mad(L_dir, -sz);
            p2.mad(zero, L_right, -sz).mad(L_dir, -sz);
            p3.mad(zero, L_right, -sz).mad(L_dir, +sz);
            RCache.dbg_DrawTRI(Fidentity, p0, p1, p2, 0xffffffff);
            RCache.dbg_DrawTRI(Fidentity, p2, p3, p0, 0xffffffff);
        }

    static xr_vector<dbg_line_t> saved_dbg_lines;
    if (bDebug)
        saved_dbg_lines = dbg_lines;
    else
        dbg_lines = saved_dbg_lines;
    if (1)
        for (u32 it = 0; it < dbg_lines.size(); it++) {
            RCache.dbg_DrawLINE(Fidentity, dbg_lines[it].P0, dbg_lines[it].P1, dbg_lines[it].color);
        }
#endif

// ********************* Debug
/*
if (0)		{
        u32		C					= color_rgba	(255,255,255,255);
        float	_w					= float(Device.dwWidth)/3;
        float	_h					= float(Device.dwHeight)/3;

        // draw light-spheres
#ifdef DEBUG
        if (0) for (u32 it=0; it<dbg_spheres.size(); it++)
        {
                Fsphere				S	= dbg_spheres[it].first;
                Fmatrix				M;
                u32				ccc		= dbg_spheres[it].second.get();
                M.scale					(S.R,S.R,S.R);
                M.translate_over		(S.P);
                RCache.dbg_DrawEllipse	(M,ccc);
                RCache.dbg_DrawAABB		(S.P,.05f,.05f,.05f,ccc);
        }
#endif
        // Draw quater-screen quad textured with our direct-shadow-map-image
        if (1)
        {
                u32							IX=0,IY=1;
                p0.set						(.5f/_w, .5f/_h);
                p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

                // Fill vertex buffer
                FVF::TL* pv					= (FVF::TL*) RCache.Vertex.Lock
(4,g_combine->vb_stride,Offset);
                pv->set						((IX+0)*_w+EPS,
(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
                pv->set						((IX+0)*_w+EPS,
(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
                pv->set						((IX+1)*_w+EPS,
(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
                pv->set						((IX+1)*_w+EPS,
(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++; RCache.Vertex.Unlock
(4,g_combine->vb_stride);

                // Draw COLOR
                RCache.set_Shader			(s_combine_dbg_0);
                RCache.set_Geometry			(g_combine);
                RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
        }

        // Draw quater-screen quad textured with our accumulator
        if (0)
        {
                u32							IX=1,IY=1;
                p0.set						(.5f/_w, .5f/_h);
                p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

                // Fill vertex buffer
                FVF::TL* pv					= (FVF::TL*) RCache.Vertex.Lock
(4,g_combine->vb_stride,Offset);
                pv->set						((IX+0)*_w+EPS,
(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
                pv->set						((IX+0)*_w+EPS,
(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
                pv->set						((IX+1)*_w+EPS,
(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
                pv->set						((IX+1)*_w+EPS,
(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++; RCache.Vertex.Unlock
(4,g_combine->vb_stride);

                // Draw COLOR
                RCache.set_Shader			(s_combine_dbg_1);
                RCache.set_Geometry			(g_combine);
                RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
        }
}
*/
#ifdef DEBUG
    dbg_spheres.clear();
    dbg_lines.clear();
    dbg_planes.clear();
#endif
}

void CRenderTarget::phase_wallmarks() {
    // Targets
    RCache.set_RT(NULL, 2);
    RCache.set_RT(NULL, 1);
    if (!RImplementation.o.dx10_msaa)
        u_setrt(rt_Color, NULL, NULL, HW.pBaseZB);
    else
        u_setrt(rt_Color, NULL, NULL, rt_MSAADepth->pZRT);
    // Stencil	- draw only where stencil >= 0x1
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00);
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                D3DCOLORWRITEENABLE_BLUE);
}

void CRenderTarget::phase_combine_volumetric() {
    PIX_EVENT(phase_combine_volumetric);
    u32 Offset = 0;
    // Fvector2	p0,p1;

    //	TODO: DX10: Remove half pixel offset here

    // u_setrt(rt_Generic_0,0,0,HW.pBaseZB );			// LDR RT
    if (!RImplementation.o.dx10_msaa)
        u_setrt(rt_Generic_0, rt_Generic_1, 0, HW.pBaseZB);
    else
        u_setrt(rt_Generic_0_r, rt_Generic_1_r, 0, RImplementation.Target->rt_MSAADepth->pZRT);
    //	Sets limits to both render targets
    RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                D3DCOLORWRITEENABLE_BLUE);
    {
        // Fill VB
        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
        float scale_X = float(r4_scale_w()) / float(TEX_jitter);
        float scale_Y = float(r4_scale_h()) / float(TEX_jitter);

        // Fill vertex buffer
        FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
        pv++;
        pv->set(-1, -1, 0, 0, 0, 0, 0);
        pv++;
        pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
        pv++;
        pv->set(1, -1, 1, 0, 0, scale_X, 0);
        pv++;
        RCache.Vertex.Unlock(4, g_combine->vb_stride);

        // Draw
        RCache.set_Element(s_combine_volumetric->E[0]);
        // RCache.set_Geometry			(g_combine_VP		);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
    RCache.set_ColorWriteEnable();
}
