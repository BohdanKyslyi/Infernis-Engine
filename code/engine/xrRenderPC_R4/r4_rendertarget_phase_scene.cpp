#include "stdafx.h"

// startup
void CRenderTarget::phase_scene_prepare() {
    PIX_EVENT(phase_scene_prepare);
    // Clear depth & stencil
    // u_setrt	( Device.dwWidth,Device.dwHeight,HW.pBaseRT,NULL,NULL,HW.pBaseZB );
    // CHK_DX	( HW.pDevice->Clear	( 0L, NULL, D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL, 0x0, 1.0f, 0L)
    // ); 	Igor: soft particles

    CEnvDescriptor& E = *g_pGamePersistent->Environment().CurrentEnv;
    float fValue = E.m_fSunShaftsIntensity;
    //	TODO: add multiplication by sun color here
    // if (fValue<0.0001) FlagSunShafts = 0;

    //	TODO: DX10: Check if complete clear of _ALL_ rendertargets will increase
    //	FPS. Make check for SLI configuration.
    if (RImplementation.o.advancedpp &&
        (ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES | R2FLAG_DOF) ||
         ((ps_r_sun_shafts > 0) && (fValue >= 0.0001)) || (ps_r_ssao > 0))) {
        //	TODO: DX10: Check if we need to set RT here.
        if (!RImplementation.o.dx10_msaa)
            // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
            // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
            u_setrt(r4_scale_w(), r4_scale_h(), rt_Position->pRT, NULL, NULL, HW.pBaseZB);
        else
            u_setrt(r4_scale_w(), r4_scale_h(), rt_Position->pRT, NULL, NULL,
                    rt_MSAADepth->pZRT);

        // CHK_DX	( HW.pDevice->Clear	( 0L, NULL,
        // D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL, 0x0, 1.0f, 0L) );
        FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        HW.pContext->ClearRenderTargetView(rt_Position->pRT, ColorRGBA);
        // HW.pContext->ClearRenderTargetView(rt_Normal->pRT, ColorRGBA);
        // HW.pContext->ClearRenderTargetView(rt_Color->pRT, ColorRGBA);
        if (!RImplementation.o.dx10_msaa)
            HW.pContext->ClearDepthStencilView(HW.pBaseZB, D3D_CLEAR_DEPTH | D3D_CLEAR_STENCIL,
                                               1.0f, 0);
        else {
            HW.pContext->ClearRenderTargetView(rt_Color->pRT, ColorRGBA);
            HW.pContext->ClearRenderTargetView(rt_Accumulator->pRT, ColorRGBA);
            HW.pContext->ClearDepthStencilView(rt_MSAADepth->pZRT,
                                               D3D_CLEAR_DEPTH | D3D_CLEAR_STENCIL, 1.0f, 0);
            HW.pContext->ClearDepthStencilView(HW.pBaseZB, D3D_CLEAR_DEPTH | D3D_CLEAR_STENCIL,
                                               1.0f, 0);
        }
    } else {
        //	TODO: DX10: Check if we need to set RT here.
        if (!RImplementation.o.dx10_msaa) {
            u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, NULL, NULL, HW.pBaseZB);
            // CHK_DX	( HW.pDevice->Clear	( 0L, NULL, D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL, 0x0, 1.0f,
            // 0L) );
            HW.pContext->ClearDepthStencilView(HW.pBaseZB, D3D_CLEAR_DEPTH | D3D_CLEAR_STENCIL,
                                               1.0f, 0);
        } else {
            u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, NULL, NULL, rt_MSAADepth->pZRT);
            // CHK_DX	( HW.pDevice->Clear	( 0L, NULL, D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL, 0x0, 1.0f,
            // 0L) );
            HW.pContext->ClearDepthStencilView(rt_MSAADepth->pZRT,
                                               D3D_CLEAR_DEPTH | D3D_CLEAR_STENCIL, 1.0f, 0);
        }
    }

    //	Igor: for volumetric lights
    m_bHasActiveVolumetric = false;
    // Screen Space Shaders: spot/omni volumetrics have their own buffer and their own flag
    m_bHasActiveVolumetric_spot = false;
    //	Clear later if try to draw volumetric
}

// begin
void CRenderTarget::phase_scene_begin() {
    ID3DDepthStencilView* pZB = HW.pBaseZB;

    if (RImplementation.o.dx10_msaa)
        pZB = rt_MSAADepth->pZRT;

    // Targets, use accumulator for temporary storage
    // SSFX: the 4th RT ( slot 3 ) is the motion vectors buffer, NULL when the module is not installed
    if (!RImplementation.o.dx10_gbuffer_opt) {
        if (RImplementation.o.albedo_wo)
            u_setrt(rt_Position, rt_Normal, rt_Accumulator, rt_ssfx_motion_vectors, pZB);
        else
            u_setrt(rt_Position, rt_Normal, rt_Color, rt_ssfx_motion_vectors, pZB);
    } else {
        if (RImplementation.o.albedo_wo)
            u_setrt(rt_Position, rt_Accumulator, 0, rt_ssfx_motion_vectors, pZB);
        else
            u_setrt(rt_Position, rt_Color, 0, rt_ssfx_motion_vectors, pZB);
        // else								u_setrt		(rt_Position,	rt_Color,
        // rt_Normal,		pZB);
    }

    // Stencil - write 0x1 at pixel pos
    RCache.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP,
                       D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);

    // Misc		- draw only front-faces
    //	TODO: DX10: siable two-sided stencil here
    // CHK_DX(HW.pDevice->SetRenderState	( D3DRS_TWOSIDEDSTENCILMODE,FALSE
    // ));
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable();
}

void CRenderTarget::disable_aniso() {
    // Disable ANISO
    //	TODO: DX10: disable aniso here
    // for (u32 i=0; i<HW.Caps.raster.dwStages; i++)
    //	CHK_DX(HW.pDevice->SetSamplerState( i, D3DSAMP_MAXANISOTROPY, 1	));
}

// end
void CRenderTarget::phase_scene_end() {
    disable_aniso();

    RCache.set_RT(NULL, 3); // Always reset the 4th RT ( Motion Vectors )

    if (!RImplementation.o.albedo_wo)
        return;

    // transfer from "rt_Accumulator" into "rt_Color"
    if (!RImplementation.o.dx10_msaa)
        u_setrt(rt_Color, 0, 0, HW.pBaseZB);
    else
        u_setrt(rt_Color, 0, 0, rt_MSAADepth->pZRT);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    if (RImplementation.o.nvstencil)
        u_stencil_optimize(CRenderTarget::SO_Combine);
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    RCache.set_ColorWriteEnable();

    // common calc for quad-rendering
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
    // «м≥нено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розм≥р фази кадру ( r4_scale.h )
    float _w = float(r4_scale_w());
    float _h = float(r4_scale_h());
    Fvector2 p0, p1;
    p0.set(.5f / _w, .5f / _h);
    p1.set((_w + .5f) / _w, (_h + .5f) / _h);
    float d_Z = EPS_S, d_W = 1.f;

    // Fill vertex buffer
    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(EPS, float(_h + EPS), d_Z, d_W, C, p0.x, p1.y);
    pv++;
    pv->set(EPS, EPS, d_Z, d_W, C, p0.x, p0.y);
    pv++;
    pv->set(float(_w + EPS), float(_h + EPS), d_Z, d_W, C, p1.x, p1.y);
    pv++;
    pv->set(float(_w + EPS), EPS, d_Z, d_W, C, p1.x, p0.y);
    pv++;
    RCache.Vertex.Unlock(4, g_combine->vb_stride);

    // if (stencil>=1 && aref_pass)	stencil = light_id
    RCache.set_Element(s_accum_mask->E[SE_MASK_ALBEDO]); // masker
    RCache.set_Geometry(g_combine);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}
