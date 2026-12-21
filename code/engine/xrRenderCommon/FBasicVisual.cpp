// dxRender_Visual.cpp: implementation of the dxRender_Visual class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include <cstring>

#ifndef _EDITOR
#include "xrEngine/render.h"
#endif // #ifndef _EDITOR

#include "fbasicvisual.h"
#include "xrEngine/fmesh.h"
#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-10: Crowd F-2 - a particle effect loaded from a model file notes its shader
// ( r4_ps_smap_capable_note, ParticleEffect.cpp; dxRender_Visual::Load below )
// Створено (Ivan Danko, 2026-12-10): Crowd F-2 - ефект частинок, завантажений з файлу моделі, позначає свій шейдер
// ( r4_ps_smap_capable_note, ParticleEffect.cpp; dxRender_Visual::Load нижче )
void r4_ps_smap_capable_note(Shader* sh);
#endif

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

IRender_Mesh::~IRender_Mesh() {
    _RELEASE(p_rm_Vertices);
    _RELEASE(p_rm_Indices);
}

dxRender_Visual::dxRender_Visual() {
    Type = 0;
    shader = 0;
    vis.clear();
}

dxRender_Visual::~dxRender_Visual() {}

void dxRender_Visual::Release() {}

// CStatTimer						tscreate;

void dxRender_Visual::Load(const char* N, IReader* data, u32) {
#ifdef DEBUG
    dbg_name = N;
#endif

    // header
    VERIFY(data);
    ogf_header hdr;
    if (data->r_chunk_safe(OGF_HEADER, &hdr, sizeof(hdr))) {
        R_ASSERT2(hdr.format_version == xrOGF_FormatVersion, "Invalid visual version");
        Type = hdr.type;
        // if (hdr.shader_id)	shader	= ::Render->getShader	(hdr.shader_id);
        if (hdr.shader_id)
            shader = ::RImplementation.getShader(hdr.shader_id);
        vis.box.set(hdr.bb.min, hdr.bb.max);
        vis.sphere.set(hdr.bs.c, hdr.bs.r);
    } else {
        FATAL("Invalid visual");
    }

    // Shader
    if (data->find_chunk(OGF_TEXTURE)) {
        string256 fnT, fnS;
        data->r_stringZ(fnT, sizeof(fnT));
        data->r_stringZ(fnS, sizeof(fnS));
#ifndef _EDITOR
        const auto texture_is = [&](LPCSTR name) { return _stricmp(fnT, name) == 0; };
        if (texture_is("wpn\\wpn_gauss_condition")) {
            hudDisplayLayer = HudDisplayLayer::Indicators;
            xr_strcpy(fnS, "models\\gauss_display_condition");
        } else if (texture_is("wpn\\wpn_gauss_mui")) {
            hudDisplayLayer = HudDisplayLayer::Indicators;
            xr_strcpy(fnS, "models\\gauss_display_atlas");
        } else if (texture_is("wpn\\wpn_gauss_digits") ||
                   texture_is("wpn\\wpn_gauss_digits_points")) {
            hudDisplayLayer = HudDisplayLayer::Indicators;
            xr_strcpy(fnS, "models\\gauss_display_detail");
        } else if (_stricmp(fnS, "models\\energy_gauss") == 0 ||
                   texture_is("wpn\\wpn_gauss_energy")) {
            hudDisplayLayer = HudDisplayLayer::Indicators;
            xr_strcpy(fnS, "models\\energy_gauss");
        } else if (std::strstr(N, "wpn_gauss") && _stricmp(fnS, "models\\compscreen") == 0) {
            hudDisplayLayer = HudDisplayLayer::Background;
#if RENDER != R_R1
            xr_strcpy(fnS, "models\\gauss_display_background");
#endif
        }
#endif
        shader.create(fnS, fnT);
    }
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-10: Crowd F-2 - a particle effect of a model file got its shader above
    // ( r4_ps_smap_capable_note, ParticleEffect.cpp; the effects of the particle library: CParticleEffect::Compile )
    // Створено (Ivan Danko, 2026-12-10): Crowd F-2 - ефект частинок з файлу моделі отримав свій шейдер вище
    // ( r4_ps_smap_capable_note, ParticleEffect.cpp; ефекти бібліотеки частинок: CParticleEffect::Compile )
    if (Type == MT_PARTICLE_EFFECT)
        r4_ps_smap_capable_note(shader._get());
#endif

// desc
#ifdef _EDITOR
    if (data->find_chunk(OGF_S_DESC))
        desc.Load(*data);
#endif
}

#define PCOPY(a) a = pFrom->a
void dxRender_Visual::Copy(dxRender_Visual* pFrom) {
    PCOPY(Type);
    PCOPY(shader);
    PCOPY(hudDisplayLayer);
    PCOPY(vis);
#ifdef _EDITOR
    PCOPY(desc);
#endif
#ifdef DEBUG
    PCOPY(dbg_name);
#endif
}
