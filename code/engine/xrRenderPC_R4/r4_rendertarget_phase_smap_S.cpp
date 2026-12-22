#include "stdafx.h"

void CRenderTarget::phase_smap_spot_clear() {
    /*
    if (RImplementation.b_HW_smap)		u_setrt	(rt_smap_surf, NULL, NULL,
    rt_smap_d_depth->pRT);
    else								u_setrt	(rt_smap_surf, NULL, NULL,
    rt_smap_d_ZB);
    CHK_DX								(HW.pDevice->Clear( 0L, NULL, D3DCLEAR_ZBUFFER,
    0xffffffff,	1.0f, 0L));
    */

    HW.pContext->ClearDepthStencilView(rt_smap_depth->pZRT, D3D_CLEAR_DEPTH, 1.0f, 0L);
}

void CRenderTarget::phase_smap_spot(light* L) {
    // Targets + viewport
    //	TODO: DX10: CHeck if we don't need old-style SMAP
    if (RImplementation.o.HW_smap)
        u_setrt(rt_smap_surf, NULL, NULL, rt_smap_depth->pZRT);
    // else								u_setrt	(rt_smap_surf, NULL, NULL,
    // rt_smap_ZB);
    else
        VERIFY(!"Use HW SMap only for DX10!");
    D3D_VIEWPORT VP = {
        (float)L->X.S.posX, (float)L->X.S.posY, (float)L->X.S.size, (float)L->X.S.size, 0, 1
    };
    // CHK_DX (HW.pDevice->SetViewport(&VP));
    HW.pContext->RSSetViewports(1, &VP);

    // Misc		- draw only front-faces //back-faces
    RCache.set_CullMode(CULL_CCW);
    RCache.set_Stencil(FALSE);
// no transparency
#pragma todo("can optimize for multi-lights covering more than say 50%...")
    if (RImplementation.o.HW_smap)
        RCache.set_ColorWriteEnable(FALSE);
    // CHK_DX								(HW.pDevice->Clear( 0L, NULL, D3DCLEAR_ZBUFFER,	0xffffffff,	1.0f,
    // 0L)); 	Do it once per smap generation pass in phase_smap_spot_clear
    // HW.pContext->ClearDepthStencilView( rt_smap_depth->pZRT, D3D_CLEAR_DEPTH, 1.0f, 0L);
}

void CRenderTarget::phase_smap_spot_tsh(light* L) {
    VERIFY(!"Implement clear of the buffer for tsh!");
    VERIFY(RImplementation.o.Tshadows);
    RCache.set_ColorWriteEnable();
    if (IRender_Light::OMNIPART == L->flags.type) {
        // omni-part
        // CHK_DX							(HW.pDevice->Clear( 0L, NULL, D3DCLEAR_TARGET,
        // 0xffffffff,	1.0f, 0L));
        FLOAT ColorRGBA[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        HW.pContext->ClearRenderTargetView(RCache.get_RT(), ColorRGBA);
    } else {
        // real-spot
        // Select color-mask
        ref_shader shader = L->s_spot;
        if (!shader)
            shader = s_accum_spot;
        RCache.set_Element(shader->E[SE_L_FILL]);

        // Fill vertex buffer
        Fvector2 p0, p1;
        u32 Offset;
        u32 C = color_rgba(255, 255, 255, 255);
        float _w = float(L->X.S.size);
        float _h = float(L->X.S.size);
        float d_Z = EPS_S;
        float d_W = 1.f;
        p0.set(.5f / _w, .5f / _h);
        p1.set((_w + .5f) / _w, (_h + .5f) / _h);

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
        RCache.set_Geometry(g_combine);

        // draw
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
}

// Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 ( "r__smap_pair", KB gpu_frame.md "Item B" ). One
// lamp fills a 2048 atlas ( ssfx_shadows 1536 .. 2048 ), so each atlas was cleared and drawn while the lamps of the
// atlas before still read the SAME depth texture: the GPU had to finish those reads first. Now the atlases go in turn
// between two depth textures of the same size and format: before an atlas the pair swaps. rt_smap_depth ( the depth
// view ) and the shader texture r2_RT_smap_depth always name the same texture ( they swap together ), so every pass
// reads what it drew: the same picture, bit for bit. The second texture is made here at the first swap; while it is
// missing or differs, one atlas stays as before.
// Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 ( "r__smap_pair", база gpu_frame.md "Item B" ). Одна
// лампа заповнює атлас 2048 ( ssfx_shadows 1536 .. 2048 ), тож кожен атлас очищувався й малювався, поки лампи
// попереднього атласу ще читали ТУ САМУ текстуру глибини: GPU мусив спершу завершити ці читання. Тепер атласи йдуть
// по черзі між двома текстурами глибини одного розміру й формату: перед атласом пара обмінюється. rt_smap_depth
// ( вигляд глибини ) і текстура шейдера r2_RT_smap_depth завжди означають ту саму текстуру ( обмінюються разом ),
// тож кожен прохід читає те, що намалював: та сама картинка, біт у біт. Друга текстура створюється тут при першому
// обміні; поки її немає або вона інша, лишається один атлас, як раніше.
void CRenderTarget::smap_pair_swap() {
    if (!rt_smap_depth2)
        rt_smap_depth2.create("$user$smap_depth2", rt_smap_depth->dwWidth, rt_smap_depth->dwHeight,
                              rt_smap_depth->fmt);
    CRT* a = &*rt_smap_depth;
    CRT* b = &*rt_smap_depth2;
    if (!a->pSurface || !a->pZRT || !a->pTexture || !b->pSurface || !b->pZRT || !b->pTexture ||
        !b->pTexture->get_SRView() || b->dwWidth != a->dwWidth || b->dwHeight != a->dwHeight || b->fmt != a->fmt)
        return;
    std::swap(a->pSurface, b->pSurface);
    std::swap(a->pZRT, b->pZRT);
    a->pTexture->surface_swap(&*b->pTexture);
    RCache.texture_forget(&*a->pTexture);
    RCache.texture_forget(&*b->pTexture);
}
