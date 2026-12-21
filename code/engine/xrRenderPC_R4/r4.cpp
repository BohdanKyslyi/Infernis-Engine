#include "stdafx.h"
#include "r4.h"
#include "xrRenderCommon/fbasicvisual.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/igame_persistent.h"
#include "xrEngine/environment.h"
#include "xrRenderCommon/SkeletonCustom.h"
#include "xrRenderCommon/LightTrack.h"
#include "xrRenderCommon/dxRenderDeviceRender.h"
#include "xrRenderCommon/dxWallMarkArray.h"
#include "xrRenderCommon/dxUIShader.h"
#include "xrRenderCommon/infernis_pbr_settings.h"
#include "xrEngine/ssfx_console_vars.h"

#include "../xrRenderDX10/3DFluid/dx103DFluidManager.h"
#include "xrRenderCommon/ShaderResourceTraits.h"

#include "D3DX10Core.h"

#include <chrono> // item 9 stage B: the shader build measurement
#include <mutex>

// Edited by Ivan Danko, 2026-11-14: stage E point 4 - the shader build ahead on all cores.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - збирання шейдерів наперед на всіх ядрах.
#include "r4_shader_prebuild.h"
#include "xrCore/xrTasks.h"
// Written by Ivan Danko, 2026-12-08: the test run without a player ( bench_frame, right above CRender::OnFrame )
// Створено (Ivan Danko, 2026-12-08): тестовий прогін без гравця ( bench_frame, одразу над CRender::OnFrame )
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/IGame_Level.h"
#include <algorithm>

CRender RImplementation;

// Edited by Ivan Danko, 2026-11-14: stage E point 4 - the pre-build ( before CRender::shader_compile
// below ): started in create, its results written in OnFrame, stopped in destroy.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - попереднє збирання ( перед
// CRender::shader_compile нижче ): запускається в create, його результати записуються в OnFrame,
// зупиняється в destroy.
static void shader_prebuild_begin();
static void shader_prebuild_frame();
static void shader_prebuild_end();

//////////////////////////////////////////////////////////////////////////
class CGlow : public IRender_Glow {
public:
    bool bActive;

public:
    CGlow() : bActive(false) {}
    virtual void set_active(bool b) { bActive = b; }
    virtual bool get_active() { return bActive; }
    virtual void set_position(const Fvector& P) {}
    virtual void set_direction(const Fvector& D) {}
    virtual void set_radius(float R) {}
    virtual void set_texture(LPCSTR name) {}
    virtual void set_color(const Fcolor& C) {}
    virtual void set_color(float r, float g, float b) {}
};

// Screen Space Shaders. Monolith r4.cpp:62-67, unchanged.
bool CRender::is_sun() {
    if (o.sunstatic)
        return FALSE;
    Fcolor sun_color = ((light*)Lights.sun_adapted._get())->color;
    return (ps_r2_ls_flags.test(R2FLAG_SUN) &&
            (u_diffuse2s(sun_color.r, sun_color.g, sun_color.b) > EPS));
}

float r_dtex_range = 50.f;
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_dynamic(dxRender_Visual* pVisual, float cdist_sq) {
    int id = SE_R2_SHADOW;
    if (CRender::PHASE_NORMAL == RImplementation.phase) {
        id = ((std::sqrt(cdist_sq) - pVisual->vis.sphere.R) < r_dtex_range) ? SE_R2_NORMAL_HQ
                                                                        : SE_R2_NORMAL_LQ;
    }
    return pVisual->shader->E[id]._get();
}
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_static(dxRender_Visual* pVisual, float cdist_sq) {
    int id = SE_R2_SHADOW;
    if (CRender::PHASE_NORMAL == RImplementation.phase) {
        // Screen Space Shaders - ground relief. Ported from Monolith r4.cpp:84-99.
        //
        // Everything else keeps the stock 50 metre cut between the detailed and the plain shader.
        // The terrain does not: its relief shader is expensive, so SSFX gives it three bands and a
        // distance the player sets - ssfx_terrain_quality.x, in tens of metres, the "Ground: relief
        // distance" slider. Past 240 metres it drops to the third band.
        //
        // Deviation from the donor ( user 2026-10-23 ): in Monolith the third band starts at 240
        // metres whatever the slider says and the slider stops at 40, so the detailed ground ends at
        // 240 metres at the most - that edge is the seam the player sees in the distance. Here the
        // slider goes to 100 ( xr_ioc_cmd.cpp ) and the third band waits until the detailed one has
        // ended; up to 24 on the slider the bands are the donor's.
        //
        // Blender_BmmD raises isLandscape on element 0 when it compiled the SSFX terrain shaders,
        // so this branch is reached only when the addon is installed and the terrain module is on.
        if (pVisual->shader->E[0]->flags.isLandscape) {
            float sec_dist = std::sqrt(cdist_sq) - pVisual->vis.sphere.R;
            id = (sec_dist < ps_ssfx_terrain_quality.x * 10) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;

            // Very low shader variation
            if (sec_dist > 240 && sec_dist >= ps_ssfx_terrain_quality.x * 10)
                id = 3;
        } else {
            id = ((std::sqrt(cdist_sq) - pVisual->vis.sphere.R) < r_dtex_range) ? SE_R2_NORMAL_HQ
                                                                            : SE_R2_NORMAL_LQ;
        }
    }
    return pVisual->shader->E[id]._get();
}
static class cl_parallax : public R_constant_setup {
    virtual void setup(R_constant* C) {
        float h = ps_r2_df_parallax_h;
        RCache.set_c(C, h, -h / 2.f, 1.f / r_dtex_range, 1.f / r_dtex_range);
    }
} binder_parallax;

static class cl_LOD : public R_constant_setup {
    virtual void setup(R_constant* C) { RCache.LOD.set_LOD(C); }
} binder_LOD;

static class cl_pos_decompress_params : public R_constant_setup {
    virtual void setup(R_constant* C) {
        float VertTan = -1.0f * tanf(deg2rad(Device.fFOV / 2.0f));
        float HorzTan = -VertTan / Device.fASPECT;

        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
        RCache.set_c(C, HorzTan, VertTan, (2.0f * HorzTan) / (float)r4_scale_w(),
                     (2.0f * VertTan) / (float)r4_scale_h());
    }
} binder_pos_decompress_params;

static class cl_pos_decompress_params2 : public R_constant_setup {
    virtual void setup(R_constant* C) {
        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
        RCache.set_c(C, (float)r4_scale_w(), (float)r4_scale_h(), 1.0f / (float)r4_scale_w(),
                     1.0f / (float)r4_scale_h());
    }
} binder_pos_decompress_params2;

static class cl_ie_pbr_hud_projection_params : public R_constant_setup {
    virtual void setup(R_constant* C) {
        extern ENGINE_API float psHUD_FOV;

        const float worldVertTan = tanf(deg2rad(Device.fFOV / 2.0f));
        const float hudVertTan = tanf(deg2rad(psHUD_FOV * Device.fFOV / 2.0f));
        const float hudToWorldTan = hudVertTan / std::max(worldVertTan, EPS_S);

        RCache.set_c(C, hudToWorldTan, psHUD_FOV, IE_VIEWPORT_NEAR, 0.0f);
    }
} binder_ie_pbr_hud_projection_params;

static class cl_scope_lens_state : public R_constant_setup {
    virtual void setup(R_constant* C) {
        const float active = Device.scopeLensActive && !Device.scopeLensPass ? 1.f : 0.f;
        const float mode = active && g_pGameLevel ? (float)g_pGameLevel->ScopeLensMode() : 0.f;
        const float detector = active && g_pGameLevel && g_pGameLevel->ScopeLensHasDetector() ? 1.f : 0.f;
        static int last_logged_mode = -1;
        if (active && int(mode) != last_logged_mode) {
            Msg("* ScopeLensShader: mode=%d detector=%d", int(mode), int(detector));
            last_logged_mode = int(mode);
        }
        const float blend = active && g_pGameLevel ? g_pGameLevel->ScopeLensBlend() : 0.f;
        RCache.set_c(C, active, mode, detector, blend);
    }
} binder_scope_lens_state;

static class cl_scope_lens_glass : public R_constant_setup {
    virtual void setup(R_constant* C) {
        float params[4] = { 0.12f, 0.025f, 0.40f, 0.f };
        if (Device.scopeLensActive && !Device.scopeLensPass && g_pGameLevel)
            g_pGameLevel->ScopeLensGlass(params);
        RCache.set_c(C, params[0], params[1], params[2], params[3]);
    }
} binder_scope_lens_glass;

static class cl_scope_lens_targets : public R_constant_setup {
    virtual void setup(R_constant* C) {
        float targets[8 * 4];
        for (u32 i = 0; i < 8 * 4; ++i)
            targets[i] = -1.f;
        if (Device.scopeLensActive && !Device.scopeLensPass && g_pGameLevel &&
            g_pGameLevel->ScopeLensHasDetector())
            g_pGameLevel->ScopeLensTargets(targets, 8);
        for (u32 i = 0; i < 8; ++i)
            RCache.set_ca(C, i, targets[i * 4 + 0], targets[i * 4 + 1],
                targets[i * 4 + 2], targets[i * 4 + 3]);
    }
} binder_scope_lens_targets;

static class cl_scope_lens_size : public R_constant_setup {
    virtual void setup(R_constant* C) {
        float chromatic_pixels = 0.f;
        if (Device.scopeLensActive && !Device.scopeLensPass && pSettings &&
            pSettings->section_exist("shader_extensions")) {
            chromatic_pixels = 0.8f;
            if (pSettings->line_exist("shader_extensions", "scope_lens_chromatic_aberration"))
                chromatic_pixels = pSettings->r_float("shader_extensions", "scope_lens_chromatic_aberration");
            clamp(chromatic_pixels, 0.f, 10.f);
        }
        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
        RCache.set_c(C, (float)r4_scale_w(), (float)r4_scale_h(),
                     chromatic_pixels, 0.f);
    }
} binder_scope_lens_size;

static class cl_water_intensity : public R_constant_setup {
    virtual void setup(R_constant* C) {
        CEnvDescriptor& E = *g_pGamePersistent->Environment().CurrentEnv;
        float fValue = E.m_fWaterIntensity;
        RCache.set_c(C, fValue, fValue, fValue, 0);
    }
} binder_water_intensity;

static class cl_sun_shafts_intensity : public R_constant_setup {
    virtual void setup(R_constant* C) {
        CEnvDescriptor& E = *g_pGamePersistent->Environment().CurrentEnv;
        float fValue = E.m_fSunShaftsIntensity;
        RCache.set_c(C, fValue, fValue, fValue, 0);
    }
} binder_sun_shafts_intensity;

static class cl_alpha_ref : public R_constant_setup {
    virtual void setup(R_constant* C) { StateManager.BindAlphaRef(C); }
} binder_alpha_ref;

extern ENGINE_API BOOL r2_sun_static;
extern ENGINE_API BOOL r2_advanced_pp; //	advanced post process and effects
//////////////////////////////////////////////////////////////////////////
// Written by Ivan Danko, 2026-12-05: FPS plan step 4e - the particle worker's entries ( r4_R_render.cpp )
// Створено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - входи потоку частинок ( r4_R_render.cpp )
void r4_ps_worker_bind();
void r4_ps_worker_unbind();

// Just two static storage
void CRender::create() {
    Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 0x12345678);
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4e - the particle
    // worker's entries are set while this render lives ( r4_R_render.cpp; the donor binds its callback in the first
    // frame of its particle manager ).
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4ґ плану FPS - входи потоку
    // частинок задані, поки живе цей рендер ( r4_R_render.cpp; донор прив'язує свій виклик у першому кадрі свого
    // менеджера частинок ).
    r4_ps_worker_bind();

    m_skinning = -1;
    m_MSAASample = -1;

    // hardware
    o.smapsize = 2048;
    o.mrt = (HW.Caps.raster.dwMRT_count >= 3);
    o.mrtmixdepth = (HW.Caps.raster.b_MRT_mixdepth);

    // Check for NULL render target support
    //	DX10 disabled
    // D3DFORMAT	nullrt	= (D3DFORMAT)MAKEFOURCC('N','U','L','L');
    // o.nullrt			= HW.support	(nullrt,			D3DRTYPE_SURFACE,
    // D3DUSAGE_RENDERTARGET);
    o.nullrt = false;
    /*
    if (o.nullrt)		{
    Msg				("* NULLRT supported and used");
    };
    */
    if (o.nullrt) {
        Msg("* NULLRT supported");

        //.	    _tzset			();
        //.		??? _strdate	( date, 128 );	???
        //.		??? if (date < 22-march-07)
        if (0) {
            u32 device_id = HW.Caps.id_device;
            bool disable_nullrt = false;
            switch (device_id) {
            case 0x190:
            case 0x191:
            case 0x192:
            case 0x193:
            case 0x194:
            case 0x197:
            case 0x19D:
            case 0x19E: {
                disable_nullrt = true; // G80
                break;
            }
            case 0x400:
            case 0x401:
            case 0x402:
            case 0x403:
            case 0x404:
            case 0x405:
            case 0x40E:
            case 0x40F: {
                disable_nullrt = true; // G84
                break;
            }
            case 0x420:
            case 0x421:
            case 0x422:
            case 0x423:
            case 0x424:
            case 0x42D:
            case 0x42E:
            case 0x42F: {
                disable_nullrt = true; // G86
                break;
            }
            }
            if (disable_nullrt)
                o.nullrt = false;
        };
        if (o.nullrt)
            Msg("* ...and used");
    };

    // SMAP / DST
    o.HW_smap_FETCH4 = FALSE;
    //	DX10 disabled
    // o.HW_smap			= HW.support	(D3DFMT_D24X8,
    // D3DRTYPE_TEXTURE,D3DUSAGE_DEPTHSTENCIL);
    o.HW_smap = true;
    o.HW_smap_PCF = o.HW_smap;
    if (o.HW_smap) {
        //	For ATI it's much faster on DX10 to use D32F format
        if (HW.Caps.id_vendor == 0x1002)
            o.HW_smap_FORMAT = D3DFMT_D32F_LOCKABLE;
        else
            o.HW_smap_FORMAT = D3DFMT_D24X8;
        Msg("* HWDST/PCF supported and used");
    }

    //	DX10 disabled
    // o.fp16_filter		= HW.support	(D3DFMT_A16B16G16R16F,
    // D3DRTYPE_TEXTURE,D3DUSAGE_QUERY_FILTER);
    // o.fp16_blend		= HW.support	(D3DFMT_A16B16G16R16F,
    // D3DRTYPE_TEXTURE,D3DUSAGE_QUERY_POSTPIXELSHADER_BLENDING);
    o.fp16_filter = true;
    o.fp16_blend = true;

    // search for ATI formats
    if (!o.HW_smap && (0 == strstr(Core.Params, "-nodf24"))) {
        o.HW_smap = HW.support((D3DFORMAT)(MAKEFOURCC('D', 'F', '2', '4')), D3DRTYPE_TEXTURE,
                               D3DUSAGE_DEPTHSTENCIL);
        if (o.HW_smap) {
            o.HW_smap_FORMAT = MAKEFOURCC('D', 'F', '2', '4');
            o.HW_smap_PCF = FALSE;
            o.HW_smap_FETCH4 = TRUE;
        }
        Msg("* DF24/F4 supported and used [%X]", o.HW_smap_FORMAT);
    }

    // emulate ATI-R4xx series
    if (strstr(Core.Params, "-r4xx")) {
        o.mrtmixdepth = FALSE;
        o.HW_smap = FALSE;
        o.HW_smap_PCF = FALSE;
        o.fp16_filter = FALSE;
        o.fp16_blend = FALSE;
    }

    VERIFY2(o.mrt && (HW.Caps.raster.dwInstructions >= 256),
            "Hardware doesn't meet minimum feature-level");
    if (o.mrtmixdepth)
        o.albedo_wo = FALSE;
    else if (o.fp16_blend)
        o.albedo_wo = FALSE;
    else
        o.albedo_wo = TRUE;

    // nvstencil on NV40 and up
    o.nvstencil = FALSE;
    // if ((HW.Caps.id_vendor==0x10DE)&&(HW.Caps.id_device>=0x40))	o.nvstencil = TRUE;
    if (strstr(Core.Params, "-nonvs"))
        o.nvstencil = FALSE;

    // nv-dbt
    //	DX10 disabled
    // o.nvdbt				= HW.support	((D3DFORMAT)MAKEFOURCC('N','V','D','B'), D3DRTYPE_SURFACE,
    // 0);
    o.nvdbt = false;
    if (o.nvdbt)
        Msg("* NV-DBT supported and used");

    // options (smap-pool-size)
    if (strstr(Core.Params, "-smap1536"))
        o.smapsize = 1536;
    if (strstr(Core.Params, "-smap2048"))
        o.smapsize = 2048;
    if (strstr(Core.Params, "-smap2560"))
        o.smapsize = 2560;
    if (strstr(Core.Params, "-smap3072"))
        o.smapsize = 3072;
    if (strstr(Core.Params, "-smap4096"))
        o.smapsize = 4096;

    // gloss
    char* g = strstr(Core.Params, "-gloss ");
    o.forcegloss = g ? TRUE : FALSE;
    if (g) {
        o.forcegloss_v = float(atoi(g + xr_strlen("-gloss "))) / 255.f;
    }

    // options
    o.bug = (strstr(Core.Params, "-bug")) ? TRUE : FALSE;
    o.sunfilter = (strstr(Core.Params, "-sunfilter")) ? TRUE : FALSE;
    //.	o.sunstatic			= (strstr(Core.Params,"-sunstatic"))?	TRUE	:FALSE	;
    o.sunstatic = r2_sun_static;
    o.advancedpp = r2_advanced_pp;
    o.volumetricfog = ps_r2_ls_flags.test(R3FLAG_VOLUMETRIC_SMOKE);
    o.sjitter = (strstr(Core.Params, "-sjitter")) ? TRUE : FALSE;
    o.depth16 = (strstr(Core.Params, "-depth16")) ? TRUE : FALSE;
    o.noshadows = (strstr(Core.Params, "-noshadows")) ? TRUE : FALSE;
    o.Tshadows = (strstr(Core.Params, "-tsh")) ? TRUE : FALSE;
    o.mblur = (strstr(Core.Params, "-mblur")) ? TRUE : FALSE;
    o.distortion_enabled = (strstr(Core.Params, "-nodistort")) ? FALSE : TRUE;
    o.distortion = o.distortion_enabled;
    o.disasm = (strstr(Core.Params, "-disasm")) ? TRUE : FALSE;
    o.forceskinw = (strstr(Core.Params, "-skinw")) ? TRUE : FALSE;

    // Screen Space Shaders - the stock video options the addon rides on are the PLAYER'S.
    //
    // There was a block here that forced a combination of them at every start: r2_ssao and
    // r2_soft_water off, r2_volumetric_lights, r2_steep_parallax, r2_detail_bump,
    // r3_dynamic_wet_surfaces and r2_sun_shafts on. It was written for this port and Monolith has
    // nothing like it. Removed, because it was wrong twice over:
    //
    //   - it overwrote the player's own choice in the Video menu on every single start, in memory,
    //     after the menu had already saved the opposite to user.ltx. From the outside that reads as
    //     "the settings do not save".
    //   - r2_steep_parallax and r2_detail_bump change the NAME of the shader the renderer asks for,
    //     and the addon does not ship every variant under those names yet. The missing ones are not
    //     reported anywhere: the draw simply produces nothing, which is what tore the grass and the
    //     branches into streaks after each restart.
    //
    // The switches belong to the player until those variants exist. Anything a module truly cannot
    // run without has to be shown in the menu, not set behind the player's back.

    // Screen Space Shaders: SSS runs without the stock SSAO, anti-aliasing ( MSAA ) and
    // tessellation ( the user, 2026-10-27 ). Not behind the player's back: the video pages show
    // them grey while SSS is ticked ( ui_mm_opt_main.script, SSFXSwitch ), and the profile of the
    // game without SSS, user.ltx, keeps its own values. Set on the console values themselves - as
    // "r2_ssao_mode disabled", "r3_msaa st_opt_off" and "r4_enable_tessellation off" set them - so
    // what runs is what user_sss.ltx and the pages show. MSAA would also break the SSS shaders: they
    // read the motion vectors as a plain Texture2D.
    if (ssfx_session_enable) {
        ps_r_ssao_mode = 0;
        ps_r_ssao = 0;
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
        ps_r3_msaa = 0;
        ps_r2_ls_flags_ext.set(R2FLAGEXT_ENABLE_TESSELLATION, 0);
    }

    o.ssao_blur_on = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_BLUR) && (ps_r_ssao != 0);
    o.ssao_opt_data = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_OPT_DATA) && (ps_r_ssao != 0);
    o.ssao_half_data =
        ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HALF_DATA) && o.ssao_opt_data && (ps_r_ssao != 0);
    o.ssao_hdao = ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HDAO) && (ps_r_ssao != 0);
    o.ssao_hbao = !o.ssao_hdao && ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HBAO) && (ps_r_ssao != 0);

    //	TODO: fix hbao shader to allow to perform per-subsample effect!
    o.hbao_vectorized = false;
    if (o.ssao_hbao) {
        if (HW.Caps.id_vendor == 0x1002)
            o.hbao_vectorized = true;
        o.ssao_opt_data = true;
    }

    if (o.ssao_hdao)
        o.ssao_opt_data = false;

    o.dx10_sm4_1 = ps_r2_ls_flags.test((u32)R3FLAG_USE_DX10_1);
    o.dx10_sm4_1 = o.dx10_sm4_1 && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1);

    //	MSAA option dependencies

    o.dx10_msaa = !!ps_r3_msaa;
    o.dx10_msaa_samples = (1 << ps_r3_msaa);

    o.dx10_msaa_opt = ps_r2_ls_flags.test(R3FLAG_MSAA_OPT);
    o.dx10_msaa_opt =
        o.dx10_msaa_opt && o.dx10_msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1) ||
        o.dx10_msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0);

    // o.dx10_msaa_hybrid	= ps_r2_ls_flags.test(R3FLAG_MSAA_HYBRID);
    o.dx10_msaa_hybrid = ps_r2_ls_flags.test((u32)R3FLAG_USE_DX10_1);
    o.dx10_msaa_hybrid &=
        !o.dx10_msaa_opt && o.dx10_msaa && (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1);

    //	Allow alpha test MSAA for DX10.0

    // o.dx10_msaa_alphatest= ps_r2_ls_flags.test((u32)R3FLAG_MSAA_ALPHATEST);
    // o.dx10_msaa_alphatest= o.dx10_msaa_alphatest && o.dx10_msaa;

    // o.dx10_msaa_alphatest_atoc= (o.dx10_msaa_alphatest && !o.dx10_msaa_opt &&
    // !o.dx10_msaa_hybrid);

    o.dx10_msaa_alphatest = 0;
    if (o.dx10_msaa) {
        if (o.dx10_msaa_opt || o.dx10_msaa_hybrid) {
            if (ps_r3_msaa_atest == 1)
                o.dx10_msaa_alphatest = MSAA_ATEST_DX10_1_ATOC;
            else if (ps_r3_msaa_atest == 2)
                o.dx10_msaa_alphatest = MSAA_ATEST_DX10_1_NATIVE;
        } else {
            if (ps_r3_msaa_atest)
                o.dx10_msaa_alphatest = MSAA_ATEST_DX10_0_ATOC;
        }
    }

    o.dx10_gbuffer_opt = ps_r2_ls_flags.test(R3FLAG_GBUFFER_OPT);

    o.dx10_minmax_sm = ps_r3_minmax_sm;
    o.dx10_minmax_sm_screenarea_threshold = 1600 * 1200;

    o.dx11_enable_tessellation = HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0 &&
                                 ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION);

    if (o.dx10_minmax_sm == MMSM_AUTODETECT) {
        o.dx10_minmax_sm = MMSM_OFF;

        //	AMD device
        if (HW.Caps.id_vendor == 0x1002) {
            if (ps_r_sun_quality >= 3)
                o.dx10_minmax_sm = MMSM_AUTO;
            else if (ps_r_sun_shafts >= 2) {
                o.dx10_minmax_sm = MMSM_AUTODETECT;
                //	Check resolution in runtime in use_minmax_sm_this_frame
                o.dx10_minmax_sm_screenarea_threshold = 1600 * 1200;
            }
        }

        //	NVidia boards
        if (HW.Caps.id_vendor == 0x10DE) {
            if ((ps_r_sun_shafts >= 2)) {
                o.dx10_minmax_sm = MMSM_AUTODETECT;
                //	Check resolution in runtime in use_minmax_sm_this_frame
                o.dx10_minmax_sm_screenarea_threshold = 1280 * 1024;
            }
        }
    }

    // Screen Space Shaders - each module stays off unless its shader is actually installed
    string_path ssfx_fn;
    o.ssfx_core = FS.exist(ssfx_fn, "$game_shaders$", "r3\\screenspace_common", ".h") ? 1 : 0;
    o.ssfx_rain = FS.exist(ssfx_fn, "$game_shaders$", "r3\\effects_rain_splash", ".ps") ? 1 : 0;
    o.ssfx_blood = FS.exist(ssfx_fn, "$game_shaders$", "r3\\effects_wallmark_blood", ".ps") ? 1 : 0;
    o.ssfx_branches =
        FS.exist(ssfx_fn, "$game_shaders$", "r3\\deffer_tree_branch_aref_bump-hq", ".ps") ? 1 : 0;
    o.ssfx_hud_raindrops =
        FS.exist(ssfx_fn, "$game_shaders$", "r3\\deffer_base_hud_bump", ".ps") ? 1 : 0;
    o.ssfx_ssr = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_ssr", ".ps") ? 1 : 0;
    o.ssfx_terrain =
        FS.exist(ssfx_fn, "$game_shaders$", "r3\\deffer_terrain_high_flat_d", ".ps") ? 1 : 0;
    o.ssfx_volumetric =
        FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_volumetric_blur", ".ps") ? 1 : 0;
    o.ssfx_water = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_water", ".ps") ? 1 : 0;
    o.ssfx_ao = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_ao", ".ps") ? 1 : 0;
    o.ssfx_il = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_il", ".ps") ? 1 : 0;
    o.ssfx_sss = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_sss", ".ps") ? 1 : 0;
    o.ssfx_bloom = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_bloom", ".ps") ? 1 : 0;
    o.ssfx_taa = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_taa", ".ps") ? 1 : 0;
    o.ssfx_fog = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_fog_scattering", ".ps") ? 1 : 0;
    o.ssfx_motionblur =
        FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_motion_blur", ".ps") ? 1 : 0;
    o.ssfx_motionvectors =
        FS.exist(ssfx_fn, "$game_shaders$", "r3\\screenspace_mvectors", ".h") ? 1 : 0;
    o.ssfx_glass = FS.exist(ssfx_fn, "$game_shaders$", "r3\\ssfx_glass", ".ps") ? 1 : 0;

    // ... and only while SSS is switched on ( ssfx_enable as the game started with it, see
    // ssfx_console_vars.h ). The shaders are installed either way: every gamedata file SSS changes
    // holds both versions, and with the modules off here every shader compiles the game's own -
    // IE_SSFX_ENABLED, which picks the SSS version, follows ssfx_core ( shader_compile ).
    if (!ssfx_session_enable) {
        o.ssfx_core = 0;
        o.ssfx_rain = 0;
        o.ssfx_blood = 0;
        o.ssfx_branches = 0;
        o.ssfx_hud_raindrops = 0;
        o.ssfx_ssr = 0;
        o.ssfx_terrain = 0;
        o.ssfx_volumetric = 0;
        o.ssfx_water = 0;
        o.ssfx_ao = 0;
        o.ssfx_il = 0;
        o.ssfx_sss = 0;
        o.ssfx_bloom = 0;
        o.ssfx_taa = 0;
        o.ssfx_fog = 0;
        o.ssfx_motionblur = 0;
        o.ssfx_motionvectors = 0;
        o.ssfx_glass = 0;

        // The sun cascade sizes were set before this switch was known - by the constructor and by
        // the ssfx_shadow_cascades line of user.ltx, both through init_cacades(). With SSS off that
        // function keeps the game's own sizes; build them again now that it can tell.
        init_cacades();
    }

    // Screen Space Shaders exist only for the packed G-buffer. Monolith removed the unpacked path
    // outright - its whole source tree and both of its shader trees contain no gbuffer_opt and no
    // GBUFFER_OPTIMIZATION at all - which is why its gbuffer_stage.h declares
    // gbuffer_load_data( tc, pos2d, iSample ) unconditionally. This engine still carries the old
    // r3_gbuffer_opt switch, and with it off the donor's own rain_patch_normal.ps, combine_1.ps and
    // ssao_calc.ps find no such overload. A failed shader compile is CHECK_OR_EXIT, so that is not a
    // dimmer picture, it is the game closing. The switch stays for a build without the addon.
    if (o.ssfx_core && !o.dx10_gbuffer_opt) {
        o.dx10_gbuffer_opt = 1;
        Msg("~ r3_gbuffer_opt forced on: Screen Space Shaders require the packed G-buffer");
    }

    Msg("- SSS SWITCHED ON %i ( ssfx_enable )", ssfx_session_enable);
    Msg("- SSS CORE INSTALLED %i", o.ssfx_core);
    Msg("- SSS HUD SHADER INSTALLED %i", o.ssfx_hud_raindrops);
    Msg("- SSS MOTION VECTORS SHADER INSTALLED %i", o.ssfx_motionvectors);
    Msg("- SSS RAIN SHADER INSTALLED %i", o.ssfx_rain);
    Msg("- SSS BLOOD SHADER INSTALLED %i", o.ssfx_blood);
    Msg("- SSS BRANCHES SHADER INSTALLED %i", o.ssfx_branches);
    Msg("- SSS SSR SHADER INSTALLED %i", o.ssfx_ssr);
    Msg("- SSS TERRAIN SHADER INSTALLED %i", o.ssfx_terrain);
    Msg("- SSS VOLUMETRIC SHADER INSTALLED %i", o.ssfx_volumetric);
    Msg("- SSS WATER SHADER INSTALLED %i", o.ssfx_water);
    Msg("- SSS AO SHADER INSTALLED %i", o.ssfx_ao);
    Msg("- SSS IL SHADER INSTALLED %i", o.ssfx_il);
    Msg("- SSS SSS SHADER INSTALLED %i", o.ssfx_sss);
    Msg("- SSS BLOOM SHADER INSTALLED %i", o.ssfx_bloom);
    Msg("- SSS FOG SHADER INSTALLED %i", o.ssfx_fog);
    Msg("- SSS GLASS SHADER INSTALLED %i", o.ssfx_glass);
    Msg("- SSS MOTION BLUR SHADER INSTALLED %i", o.ssfx_motionblur);
    Msg("- SSS TAA SHADER INSTALLED %i", o.ssfx_taa);

    // constants
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup("parallax", &binder_parallax);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup("water_intensity",
                                                                      &binder_water_intensity);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup("sun_shafts_intensity",
                                                                      &binder_sun_shafts_intensity);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup("m_AlphaRef",
                                                                      &binder_alpha_ref);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "pos_decompression_params", &binder_pos_decompress_params);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "pos_decompression_params2", &binder_pos_decompress_params2);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "ie_pbr_hud_projection_params", &binder_ie_pbr_hud_projection_params);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "scope_lens_state", &binder_scope_lens_state);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "scope_lens_glass", &binder_scope_lens_glass);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "scope_lens_size", &binder_scope_lens_size);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(
        "scope_lens_targets", &binder_scope_lens_targets);
    dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup("triLOD", &binder_LOD);

    c_lmaterial = "L_material";
    c_sbase = "s_base";

    m_bMakeAsyncSS = false;

    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the shaders start building ahead on the
    // worker threads before the first one is asked for ( CRenderTarget below asks for many ).
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - шейдери починають збиратися наперед на
    // робочих потоках ще до першого запиту ( CRenderTarget нижче запитує багато шейдерів ).
    shader_prebuild_begin();

    Target = xr_new<CRenderTarget>(); // Main target

    Models = xr_new<CModelPool>();
    PSLibrary.OnCreate();
    HWOCC.occq_create(occq_size);

    rmNormal();
    marker = 0;
    D3D_QUERY_DESC qdesc;
    qdesc.MiscFlags = 0;
    qdesc.Query = D3D_QUERY_EVENT;
    std::memset(q_sync_point, 0, sizeof(q_sync_point));
    // R_CHK
    // (HW.pDevice->CreateQuery(&qdesc,&q_sync_point[0]));  R_CHK
    // (HW.pDevice->CreateQuery(&qdesc,&q_sync_point[1])); 	Prevent error on first get data
    // q_sync_point[0]->End();
    // q_sync_point[1]->End();
    // R_CHK
    // (HW.pDevice->CreateQuery(D3DQUERYTYPE_EVENT,&q_sync_point[0]));  R_CHK
    // (HW.pDevice->CreateQuery(D3DQUERYTYPE_EVENT,&q_sync_point[1]));
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        R_CHK(HW.pDevice->CreateQuery(&qdesc, &q_sync_point[i]));
    HW.pContext->End(q_sync_point[0]);

    xrRender_apply_tf();
    ::PortalTraverser.initialize();
    FluidManager.Initialize(70, 70, 70);
    //	FluidManager.Initialize( 100, 100, 100 );
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the render size ( r4_scale.h ): the 3D fluids are drawn before the upscaler
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір рендера ( r4_scale.h ): 3D-рідини малюються до апскейлера
    FluidManager.SetScreenSize(r4_scale_render_w(), r4_scale_render_h());
}

// Item 9 stage B ( multithreading ): how long building the shaders takes, measured before stage E
// changes anything about it. Every shader the game asks for ( shader_compile below ) is either read
// from the cache ( userdata\shaders_cache ) or compiled with D3DCompile and written there. Counted:
// how many of each and the time they take, the time inside D3DCompile alone, the failures, and the
// ten slowest compiles. Into the log when the renderer goes ( leaving the game ) and by the console
// command "r__shader_build_stats" ( xrRender_console.cpp ). Our own design, the donor has none.
namespace {
using shader_build_clock = std::chrono::steady_clock;

struct shader_build_slow {
    string128 name; // e.g. deffer_base_bump.ps
    double ms;      // inside D3DCompile
};

struct shader_build_data {
    u32 cached = 0, compiled = 0, failed = 0;
    double cached_ms = 0, compiled_ms = 0, compile_ms = 0;
    shader_build_slow slowest[10]; // slowest first
    u32 slowest_count = 0;
    // Edited by Ivan Danko, 2026-11-14: stage E point 3 - shader texts hashed ( texts, text_ms ) and
    // shaders taken from the cache by their text instead of compiled ( by_text ).
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - для скількох текстів шейдерів обчислено
    // хеш ( texts, text_ms ) і скільки шейдерів узято з кешу за текстом замість збирання ( by_text ).
    u32 texts = 0, by_text = 0;
    double text_ms = 0;
    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - shaders taken from the pre-build.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - шейдери, узяті з попереднього збирання.
    u32 prebuilt = 0;
    double prebuilt_ms = 0;
};
shader_build_data shader_build;
std::mutex shader_build_lock; // only the thread that builds shaders writes, but that may change

double shader_build_ms(const shader_build_clock::time_point& from) {
    return std::chrono::duration<double, std::milli>(shader_build_clock::now() - from).count();
}

// One shader: from the cache, or compiled ( compile_ms: the time inside D3DCompile ); total_ms is
// all of shader_compile for it.
void shader_build_note(LPCSTR name, LPCSTR target, bool cached, bool ok, double compile_ms,
                       double total_ms) {
    std::lock_guard<std::mutex> lock(shader_build_lock);
    shader_build_data& s = shader_build;
    if (cached) {
        s.cached++;
        s.cached_ms += total_ms;
        return;
    }
    if (!ok) {
        s.failed++;
        return;
    }
    s.compiled++;
    s.compiled_ms += total_ms;
    if (compile_ms < 0)
        return;
    s.compile_ms += compile_ms;
    u32 at = s.slowest_count;
    while (at && s.slowest[at - 1].ms < compile_ms)
        --at;
    if (at >= 10)
        return;
    for (u32 i = (s.slowest_count < 10 ? s.slowest_count : 9); i > at; --i)
        s.slowest[i] = s.slowest[i - 1];
    xr_sprintf(s.slowest[at].name, "%s.%.2s", name, target);
    s.slowest[at].ms = compile_ms;
    if (s.slowest_count < 10)
        s.slowest_count++;
}

// Edited by Ivan Danko, 2026-11-14: stage E point 3 - one shader text hashed ( ms: the time of its
// preprocessing ), and one shader taken from the cache by its text instead of compiled.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - обчислено хеш тексту одного шейдера ( ms: час
// його препроцесування ) і один шейдер узято з кешу за текстом замість збирання.
void shader_build_note_text(double ms) {
    std::lock_guard<std::mutex> lock(shader_build_lock);
    shader_build.texts++;
    shader_build.text_ms += ms;
}

void shader_build_note_by_text() {
    std::lock_guard<std::mutex> lock(shader_build_lock);
    shader_build.by_text++;
}

// Edited by Ivan Danko, 2026-11-14: stage E point 4 - one shader taken from the pre-build ( ms: all
// of shader_compile for it ).
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - один шейдер узято з попереднього збирання
// ( ms: увесь shader_compile для нього ).
void shader_build_note_prebuilt(double ms) {
    std::lock_guard<std::mutex> lock(shader_build_lock);
    shader_build.prebuilt++;
    shader_build.prebuilt_ms += ms;
}
} // namespace

void shader_build_stats_print() {
    std::lock_guard<std::mutex> lock(shader_build_lock);
    const shader_build_data& s = shader_build;
    Msg("* Shader build: %u compiled in %.2f s ( inside D3DCompile %.2f s ), %u read from the "
        "cache in %.2f s, %u failed",
        s.compiled, s.compiled_ms / 1000.0, s.compile_ms / 1000.0, s.cached, s.cached_ms / 1000.0,
        s.failed);
    // Edited by Ivan Danko, 2026-11-14: stage E point 3 - the second line of the measurement.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - другий рядок вимірювання.
    Msg("* Shader build: %u shader texts hashed in %.2f s, %u shaders taken from the cache by "
        "their text instead of compiled",
        s.texts, s.text_ms / 1000.0, s.by_text);
    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the third line of the measurement and the
    // lines of the pre-build itself.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - третій рядок вимірювання та рядки самого
    // попереднього збирання.
    Msg("* Shader build: %u shaders taken from the pre-build in %.2f s ( built ahead on the worker "
        "threads )",
        s.prebuilt, s.prebuilt_ms / 1000.0);
    shader_prebuild::print_stats();
    for (u32 i = 0; i < s.slowest_count; ++i)
        Msg("* Shader build: slowest %u - %s, %.1f ms", i + 1, s.slowest[i].name, s.slowest[i].ms);
}

// Item 9 stage E ( multithreading plan: the shader build ). Two changes, both as the donor does
// them ( Monolith MT: r4.cpp shader_compile, xrCore\ShaderSourceCRC.cpp ), our own code:
//
// 1. Shaders are compiled by d3dcompiler_47.dll, about three times faster than the
//    d3dcompiler_43.dll the engine links ( the 273 shaders of a full cache with SSS: 47 s ->
//    14-15 s ). Only the compile call changes. Reading a compiled shader back stays on _43
//    ( D3DReflect, D3DGetInputSignatureBlob, D3DDisassemble in create_shader ): _47 refuses the
//    June 2010 interface id the engine passes to D3DReflect, and _43 reads the code of _47 exactly
//    as its own ( checked on all 273 ). The donor links _47 outright, which needs the newer SDK
//    headers; here it is loaded at run time - the game's bin first, then Windows - and when it is
//    missing ( an old Windows 7 ) the linked _43 compiles, as before.
//
// 2. Each file of the generated cache ( userdata\shaders_cache ) starts with a CRC of the shader's
//    source and of every file it includes, so a changed shader or include is compiled again by
//    itself. Before, the cache key held only the defines, and a stale file had to be deleted by
//    hand. Unlike the donor, each include is read and summed once per renderer, not again for
//    every shader that includes it ( 370 files instead of about 25 000 reads for the 273 ).
//
// 3. Edited by Ivan Danko, 2026-11-14 ( stage E point 3 ): a settings change builds only the
//    shaders whose text it changes. A cache file named by the defines ( the settings key above )
//    now holds a link: the source CRC, a hash of the shader's preprocessed text ( with the entry,
//    the target, the flags and the compiler ) and the compiler's id. The code itself sits in a
//    file named by that hash ( x<hash> in the shader's cache folder ), shared by every settings
//    key that gives the same text. A start with nothing changed reads link -> code, as before,
//    without preprocessing. After a changed setting or source the shader is preprocessed ( about
//    1 ms ) and its code is taken by its text when it is there: only the shaders whose text
//    really changed are compiled. A cache file of the old layout is read once more and turned
//    into link + code. The compile call is the same, so the code is the same byte for byte. Our
//    own design, the donor keys the cache by the defines as before.
//    Змінено (Ivan Danko, 2026-11-14) ( етап E пункт 3 ): зміна налаштувань збирає лише ті
//    шейдери, текст яких вона змінює. Файл кешу з назвою за значеннями макросів ( ключ
//    налаштувань вище ) тепер містить посилання: CRC джерела, хеш препроцесованого тексту
//    шейдера ( разом із точкою входу, ціллю компіляції, прапорцями та компілятором ) та
//    ідентифікатор компілятора. Сам код лежить у файлі з назвою за цим хешем ( x<хеш> у теці
//    кешу шейдера ), спільному для всіх ключів налаштувань із тим самим текстом. Запуск без змін
//    читає посилання -> код, як і раніше, без препроцесування. Після зміни налаштування чи
//    джерела шейдер препроцесується ( близько 1 мс ), а код береться за текстом, якщо він уже є:
//    збираються лише шейдери, текст яких справді змінився. Файл кешу старого формату читається
//    ще раз і перетворюється на посилання + код. Виклик компілятора той самий, тому код
//    однаковий до байта. Наша власна розробка, донор і далі будує ключ кешу за макросами.
//
// 4. Edited by Ivan Danko, 2026-11-14 ( stage E point 4 ): the shaders are built ahead on all
//    cores ( r4_shader_prebuild.h, the block before shader_compile ). At renderer start every
//    request the game can make with the current settings - each source of the shader folder, a
//    vertex shader with every skinning - is checked against its cache file; the missing ones are
//    preprocessed and compiled on the background worker threads while the game goes on loading,
//    and shader_compile takes them from there. Our own design, the donor builds its shaders one
//    by one when the game asks for them.
//    Змінено (Ivan Danko, 2026-11-14) ( етап E пункт 4 ): шейдери збираються наперед на всіх
//    ядрах ( r4_shader_prebuild.h, блок перед shader_compile ). Під час запуску рендера кожен
//    запит, який гра може зробити з поточними налаштуваннями - кожне джерело теки шейдерів,
//    вершинний шейдер з кожним скінінгом, - перевіряється за своїм файлом кешу; відсутні
//    препроцесуються й збираються на фонових робочих потоках, поки гра далі завантажується, а
//    shader_compile бере їх звідти. Наша власна розробка, донор збирає шейдери по одному, коли їх
//    запитує гра.
//
// Edited by Ivan Danko, 2026-11-14: stage E point 4 - all of this runs on the main thread, except
// the compiler and the text hash, which the pre-build's worker threads call too once they are set
// up here.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - усе це працює на головному потоці, крім
// компілятора та хешу тексту, які після налаштування тут викликають і робочі потоки попереднього
// збирання.
namespace {
pD3DCompile shader_compile_fn = nullptr;

// Edited by Ivan Danko, 2026-11-14: stage E point 3 - D3DPreprocess of the same compiler DLL and
// an id of that DLL ( its name, size and file time ) for the text hash. The compiler is now set up
// by shader_compiler_init; its log line is still written only when a shader is compiled.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - D3DPreprocess тієї самої DLL компілятора та
// ідентифікатор цієї DLL ( назва, розмір і час файлу ) для хешу тексту. Компілятор тепер налаштовує
// shader_compiler_init; його рядок у журналі, як і раніше, пишеться лише тоді, коли збирається шейдер.
typedef HRESULT(WINAPI* shader_preprocess_t)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*,
                                             ID3DInclude*, ID3DBlob**, ID3DBlob**);
shader_preprocess_t shader_preprocess_fn = nullptr;
u64 shader_compiler_hash = 0;
string_path shader_compiler_name = "";
bool shader_compiler_ready = false;
bool shader_compiler_logged = false;

u64 const shader_hash_start = 14695981039346656037ull; // FNV-1a, 64 bit

u64 shader_hash(const void* data, size_t size, u64 hash) {
    const u8* p = (const u8*)data;
    for (size_t i = 0; i < size; ++i) {
        hash ^= p[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

// Another compiler ( another version in bin or in Windows ) gives other code, so its file is part
// of the hash.
// Інший компілятор ( інша версія в bin чи у Windows ) дає інший код, тому його файл входить у хеш.
u64 shader_module_hash(HMODULE module, LPCSTR which) {
    u64 hash = shader_hash(which, xr_strlen(which), shader_hash_start);
    string_path path = "";
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (module && GetModuleFileNameA(module, path, sizeof(path)) &&
        GetFileAttributesExA(path, GetFileExInfoStandard, &data)) {
        hash = shader_hash(&data.nFileSizeHigh, sizeof(data.nFileSizeHigh), hash);
        hash = shader_hash(&data.nFileSizeLow, sizeof(data.nFileSizeLow), hash);
        hash = shader_hash(&data.ftLastWriteTime, sizeof(data.ftLastWriteTime), hash);
    }
    return hash;
}

void shader_compiler_init() {
    if (shader_compiler_ready)
        return;
    shader_compiler_ready = true;
    HMODULE const dll = LoadLibraryA("d3dcompiler_47.dll"); // kept loaded, like a linked one
    if (dll) {
        shader_compile_fn = (pD3DCompile)GetProcAddress(dll, "D3DCompile");
        shader_preprocess_fn = (shader_preprocess_t)GetProcAddress(dll, "D3DPreprocess");
    }
    if (shader_compile_fn && shader_preprocess_fn) {
        GetModuleFileNameA(dll, shader_compiler_name, sizeof(shader_compiler_name));
        shader_compiler_hash = shader_module_hash(dll, "47");
    } else {
        shader_compile_fn = &D3DCompile;
        shader_preprocess_fn = &D3DPreprocess;
        xr_strcpy(shader_compiler_name, "d3dcompiler_43.dll ( d3dcompiler_47.dll not found )");
        shader_compiler_hash = shader_module_hash(LoadLibraryA("d3dcompiler_43.dll"), "43");
    }
}

pD3DCompile shader_compiler() {
    shader_compiler_init();
    if (!shader_compiler_logged) {
        shader_compiler_logged = true;
        Msg("* Shader compiler: %s", shader_compiler_name);
    }
    return shader_compile_fn;
}

shader_preprocess_t shader_preprocessor() {
    shader_compiler_init();
    return shader_preprocess_fn;
}

u64 shader_compiler_id() {
    shader_compiler_init();
    return shader_compiler_hash;
}

// Include name ( lower case, as written between the quotes ) -> CRC of the file and its includes.
xr_map<xr_string, u32> shader_include_crcs;
// Edited by Ivan Danko, 2026-11-14: stage E point 4 - while it is set ( the pre-build at renderer
// start ), the text of each include read is kept here too, for the worker threads.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - поки покажчик задано ( попереднє збирання під
// час запуску рендера ), текст кожного прочитаного включеного файлу теж зберігається тут для
// робочих потоків.
xr_map<xr_string, xr_string>* shader_include_texts = nullptr;

u32 shader_text_crc(const char* text, u32 size, u32 depth);

u32 shader_include_crc(const xr_string& include_name, u32 depth) {
    auto const found = shader_include_crcs.find(include_name);
    if (found != shader_include_crcs.end())
        return found->second;
    shader_include_crcs[include_name] = 0; // a file that includes itself back adds nothing
    // the two places the includer of the compiler looks in, in its order ( class includer below )
    string_path pname;
    strconcat(sizeof(pname), pname, ::Render->getShaderPath(), include_name.c_str());
    IReader* R = FS.r_open("$game_shaders$", pname);
    if (!R)
        R = FS.r_open("$game_shaders$", include_name.c_str());
    u32 crc = 0;
    if (R) {
        // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the text for the pre-build's workers.
        // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - текст для робочих потоків
        // попереднього збирання.
        if (shader_include_texts)
            (*shader_include_texts)[include_name].assign((const char*)R->pointer(),
                                                          (size_t)R->length());
        crc = shader_text_crc((const char*)R->pointer(), (u32)R->length(), depth + 1);
        FS.r_close(R);
    } else
        Msg("~ Shader source CRC: can't find include '%s', skipping it for cache validation",
            include_name.c_str());
    shader_include_crcs[include_name] = crc;
    return crc;
}

// The text itself, then the CRC of each included file in the order the lines name them. As the
// donor, every line that starts with '#' and holds "#include" counts, inside an #if or not: a
// header behind a switched-off #if that changes costs a needless rebuild at worst, never a stale
// shader.
u32 shader_text_crc(const char* text, u32 size, u32 depth) {
    u32 crc = crc32(text, size);
    if (depth > 32) // deeper than any real chain; only a broken tree gets here
        return crc;
    const char* p = text;
    const char* const end = text + size;
    while (p < end) {
        const char* line = p;
        while (p < end && *p != '\r' && *p != '\n')
            ++p;
        const char* const line_end = p;
        while (p < end && (*p == '\r' || *p == '\n'))
            ++p;
        while (line < line_end && (*line == ' ' || *line == '\t'))
            ++line;
        if (line == line_end || *line != '#')
            continue;
        const xr_string s(line, line_end);
        if (s.find("#include") == xr_string::npos)
            continue;
        size_t const q1 = s.find('"');
        if (q1 == xr_string::npos)
            continue;
        size_t const q2 = s.find('"', q1 + 1);
        if (q2 == xr_string::npos || q2 == q1 + 1)
            continue;
        xr_string include_name = s.substr(q1 + 1, q2 - q1 - 1);
        for (char& c : include_name)
            if (c >= 'A' && c <= 'Z')
                c = char(c - 'A' + 'a');
        u32 const include_crc = shader_include_crc(include_name, depth);
        crc = crc32(&include_crc, (u32)sizeof(include_crc), crc);
    }
    return crc;
}

// For a shader source handed to shader_compile.
u32 shader_source_crc(const void* source, u32 size) {
    return shader_text_crc((const char*)source, size, 0);
}

void shader_source_crcs_reset() { shader_include_crcs.clear(); }
} // namespace

// Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - the particle vertex buffer
// ( xrRenderCommon\ParticleEffect.cpp ) goes before the resources it depends on: at the renderer's end
// and at a device reset; a new one is made when it is needed.
// Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - буфер вершин частинок
// ( xrRenderCommon\ParticleEffect.cpp ) звільняється раніше за ресурси, від яких він залежить: на
// завершенні рендера й під час скидання пристрою; новий створюється, коли він потрібен.
// Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
// Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
void r4_ps_geom_release();

// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR frame hook-up ( r4_fsr3_frame.h ):
// OnFrame decides each frame; the session and its textures go before the render targets and the device.
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - підключення FSR до кадру ( r4_fsr3_frame.h ):
// OnFrame вирішує кожен кадр; сесія і її текстури звільняються раніше за цілі рендера і пристрій.
void r4_fsr3_frame_begin();
void r4_fsr3_frame_release();

void CRender::destroy() {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4e - the particle
    // worker is done and its entries go first ( r4_R_render.cpp; the donor clears its callback when the device
    // goes, device.cpp ).
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4ґ плану FPS - потік частинок
    // закінчує, а його входи йдуть першими ( r4_R_render.cpp; донор очищає свій виклик, коли йде пристрій,
    // device.cpp ).
    r4_ps_worker_unbind();
    // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - the particle vertex buffer goes
    // first ( r4_ps_geom_release above ).
    // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - буфер вершин частинок
    // звільняється першим ( r4_ps_geom_release вище ).
    // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
    // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
    r4_ps_geom_release();
    // Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR session and its textures go too.
    // Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - сесія FSR і її текстури теж звільняються.
    r4_fsr3_frame_release();
    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the pre-build stops ( what is built goes
    // into the cache ) before the measurement goes into the log.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - попереднє збирання зупиняється ( зібране
    // записується в кеш ) до того, як вимірювання потрапляє в журнал.
    shader_prebuild_end();
    shader_build_stats_print(); // item 9 stage B: the shader build measurement into the log
    shader_source_crcs_reset(); // item 9 stage E: a new renderer reads the includes again
    m_bMakeAsyncSS = false;
    FluidManager.Destroy();
    ::PortalTraverser.destroy();
    //_RELEASE					(q_sync_point[1]);
    //_RELEASE					(q_sync_point[0]);
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        _RELEASE(q_sync_point[i]);

    HWOCC.occq_destroy();
    xr_delete(Models);
    xr_delete(Target);
    PSLibrary.OnDestroy();
    Device.seqFrame.Remove(this);
    r_dsgraph_destroy();
}

void CRender::reset_begin() {
    // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - the particle vertex buffer goes
    // first ( r4_ps_geom_release above CRender::destroy ).
    // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - буфер вершин частинок
    // звільняється першим ( r4_ps_geom_release над CRender::destroy ).
    // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
    // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
    r4_ps_geom_release();
    // Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR session and its textures go too
    // ( the render targets are created again in reset_end, the session in the next frame ).
    // Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - сесія FSR і її текстури теж звільняються
    // ( цілі рендера створюються знову в reset_end, сесія - у наступному кадрі ).
    r4_fsr3_frame_release();

    // Update incremental shadowmap-visibility solver
    // BUG-ID: 10646
    {
        u32 it = 0;
        for (it = 0; it < Lights_LastFrame.size(); it++) {
            if (0 == Lights_LastFrame[it])
                continue;
            try {
                Lights_LastFrame[it]->svis.resetoccq();
            } catch (...) {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }
        }
        Lights_LastFrame.clear();
    }

    xr_delete(Target);
    HWOCC.occq_destroy();
    //_RELEASE					(q_sync_point[1]);
    //_RELEASE					(q_sync_point[0]);
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        _RELEASE(q_sync_point[i]);
}

void CRender::reset_end() {
    D3D_QUERY_DESC qdesc;
    qdesc.MiscFlags = 0;
    qdesc.Query = D3D_QUERY_EVENT;
    // R_CHK
    // (HW.pDevice->CreateQuery(&qdesc,&q_sync_point[0]));  R_CHK
    // (HW.pDevice->CreateQuery(&qdesc,&q_sync_point[1]));
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        R_CHK(HW.pDevice->CreateQuery(&qdesc, &q_sync_point[i]));
    //	Prevent error on first get data
    HW.pContext->End(q_sync_point[0]);
    // q_sync_point[1]->End();
    // R_CHK
    // (HW.pDevice->CreateQuery(D3DQUERYTYPE_EVENT,&q_sync_point[0]));  R_CHK
    // (HW.pDevice->CreateQuery(D3DQUERYTYPE_EVENT,&q_sync_point[1]));
    HWOCC.occq_create(occq_size);

    Target = xr_new<CRenderTarget>();

    xrRender_apply_tf();
    // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the render size ( r4_scale.h ): the 3D fluids are drawn before the upscaler
    // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір рендера ( r4_scale.h ): 3D-рідини малюються до апскейлера
    FluidManager.SetScreenSize(r4_scale_render_w(), r4_scale_render_h());

    // Set this flag true to skip the first render frame,
    // that some data is not ready in the first frame (for example device camera position)
    m_bFirstFrameAfterReset = true;
}
/*
void CRender::OnFrame()
{
        Models->DeleteQueue			();
        if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_CALC))	{
                Device.seqParallel.insert	(Device.seqParallel.begin(),
                        fastdelegate::FastDelegate0<>(&HOM,&CHOM::MT_RENDER));
        }
}*/
// Written by Ivan Danko, 2026-12-08: the test run without a player ( his «Я разрешаю тебе запускать игру и проводить
// тест самому, пока меня нет» 2026-12-08 ). The key "-bench_script <file>" on the command line: <file> in userdata
// ( $app_data_root$ ) holds lines "<seconds> <console command>"; each command runs <seconds> after the first frame of
// the level, in the order of the times; a negative time runs at the first frame of the game, before the level loads
// ( e.g. "-1 keypress_on_start 0" ). A line "@<seconds> <console command>" runs <seconds> after the first frame of the
// game, with a level or without it ( e.g. the load of a save from the main menu ). A line that starts with ';' or '#'
// is a comment. Each command goes into the log as "* [BENCH] <seconds> s: <command>" ( "@<seconds>" for an "@" line ).
// The file brings back what it changes and ends with "quit". Without the key nothing happens.
// Edited by Ivan Danko, 2026-12-08: the "@" lines - the first run fell, because "-start" on the command line turns the
// main menu on over the level that loads ( GamePersistent.cpp start_logo_intro, its "else" ), and the menu draws the
// level before it is ready; an "@" line loads the save from the main menu, as the game's own menu does. Both clocks
// count only the time with the game window active ( Device.b_is_Active ): without the window the game stands on a
// pause ( CGamePersistent::OnAppDeactivate ), and Device.dwTimeContinual goes back when the window comes back
// ( device.cpp OnWM_Activate ). Each change of the window's state goes into the log.
// Створено (Ivan Danko, 2026-12-08): тестовий прогін без гравця ( його «Я разрешаю тебе запускать игру и проводить
// тест самому, пока меня нет» 2026-12-08 ). Ключ "-bench_script <файл>" у командному рядку: <файл> в userdata
// ( $app_data_root$ ) містить рядки "<секунди> <команда консолі>"; кожна команда виконується через <секунди> після
// першого кадру рівня, у порядку часу; від'ємний час - у перший кадр гри, до завантаження рівня ( наприклад
// "-1 keypress_on_start 0" ). Рядок "@<секунди> <команда консолі>" виконується через <секунди> після першого кадру
// гри, з рівнем або без нього ( наприклад завантаження збереження з головного меню ). Рядок, що починається з ';' або
// '#', - коментар. Кожна команда йде в журнал як "* [BENCH] <секунди> s: <команда>" ( "@<секунди>" для рядка "@" ).
// Файл повертає те, що змінює, і закінчується "quit". Без ключа нічого не відбувається.
// Змінено (Ivan Danko, 2026-12-08): рядки "@" - перший прогін упав, бо "-start" у командному рядку вмикає головне
// меню над рівнем, що завантажується ( GamePersistent.cpp start_logo_intro, його "else" ), і меню малює рівень до його
// готовності; рядок "@" завантажує збереження з головного меню, як це робить власне меню гри. Обидва годинники
// лічать лише час з активним вікном гри ( Device.b_is_Active ): без вікна гра стоїть на паузі
// ( CGamePersistent::OnAppDeactivate ), а Device.dwTimeContinual іде назад, коли вікно повертається
// ( device.cpp OnWM_Activate ). Кожна зміна стану вікна йде в журнал.
namespace {
struct bench_line {
    float t;
    xr_string cmd;
};
struct bench_state {
    bool read = false;           // the command line was looked at / командний рядок переглянуто
    xr_vector<bench_line> lines; // the level's lines, by time / рядки рівня, за часом
    u32 next = 0;                // the next line to run / наступний рядок
    xr_vector<bench_line> game;  // the "@" lines, by time / рядки "@", за часом
    u32 game_next = 0;           // the next "@" line / наступний рядок "@"
    bool level_in = false;       // the level's clock goes / годинник рівня йде
    u32 last = 0;                // Device.dwTimeContinual of the frame before / попереднього кадру
    double game_ms = 0;          // active time from the game's first frame / активний час від першого кадру гри
    double level_ms = 0;         // active time from the level's first frame / активний час від першого кадру рівня
    int active = -1;             // the window's state in the log; -1 = not yet / стан вікна в журналі; -1 = ще ні
};
bench_state g_bench;

void bench_run(const bench_line& l, bool game) {
    Msg("* [BENCH] %s%.1f s: %s", game ? "@" : "", l.t, l.cmd.c_str());
    Console->Execute(l.cmd.c_str());
}

void bench_read() {
    g_bench.read = true;
    g_bench.last = Device.dwTimeContinual;
    LPCSTR key = strstr(Core.Params, "-bench_script ");
    if (!key)
        return;
    string_path name = {};
    if (sscanf_s(key + xr_strlen("-bench_script "), "%511s", name, u32(sizeof(name))) != 1 || !name[0])
        return;
    string_path full;
    FS.update_path(full, "$app_data_root$", name);
    FILE* f = nullptr;
    if (fopen_s(&f, full, "rb") || !f) {
        Msg("! [BENCH] the file '%s' is not there: no test run", full);
        return;
    }
    string4096 line;
    while (fgets(line, sizeof(line), f)) {
        char* s = line;
        while (*s == ' ' || *s == '\t')
            ++s;
        for (char* e = s + xr_strlen(s); e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n');
             --e)
            e[-1] = 0;
        if (!*s || *s == ';' || *s == '#')
            continue;
        const bool game = *s == '@';
        const char* c = game ? s + 1 : s;
        float t = 0;
        int at = 0;
        if (sscanf_s(c, "%f %n", &t, &at) != 1 || !at || !c[at] || (game && t < 0)) {
            Msg("! [BENCH] a line without a time and a command: %s", s);
            continue;
        }
        (game ? g_bench.game : g_bench.lines).push_back({t, xr_string(c + at)});
    }
    fclose(f);
    const auto by_time = [](const bench_line& a, const bench_line& b) { return a.t < b.t; };
    std::stable_sort(g_bench.lines.begin(), g_bench.lines.end(), by_time);
    std::stable_sort(g_bench.game.begin(), g_bench.game.end(), by_time);
    Msg("* [BENCH] %u commands from '%s'", u32(g_bench.lines.size() + g_bench.game.size()), full);
    while (g_bench.next < g_bench.lines.size() && g_bench.lines[g_bench.next].t < 0)
        bench_run(g_bench.lines[g_bench.next++], false);
}

// CRender::OnFrame: the commands whose time has come / команди, чий час настав
void bench_frame() {
    if (!g_bench.read)
        bench_read();
    if (g_bench.next >= g_bench.lines.size() && g_bench.game_next >= g_bench.game.size())
        return;
    // this frame's time counts only with the game window active / час цього кадру лічиться лише з активним вікном гри
    const u32 now = Device.dwTimeContinual;
    const s32 step = s32(now - g_bench.last);
    g_bench.last = now;
    const int active = Device.b_is_Active ? 1 : 0;
    if (active != g_bench.active) {
        g_bench.active = active;
        Msg("* [BENCH] the game window is %s", active ? "active: the clocks go" : "not active: the clocks stand");
    }
    const double ms = active && step > 0 ? double(step) : 0.0;
    g_bench.game_ms += ms;
    while (g_bench.game_next < g_bench.game.size() &&
           double(g_bench.game[g_bench.game_next].t) * 1000.0 <= g_bench.game_ms)
        bench_run(g_bench.game[g_bench.game_next++], true);
    if (!g_bench.level_in) {
        if (!g_pGameLevel || !g_pGameLevel->bReady || Device.dwPrecacheFrame)
            return;
        g_bench.level_in = true;
        Msg("* [BENCH] the level is in: the clock starts");
    } else
        g_bench.level_ms += ms;
    while (g_bench.next < g_bench.lines.size() && double(g_bench.lines[g_bench.next].t) * 1000.0 <= g_bench.level_ms)
        bench_run(g_bench.lines[g_bench.next++], false);
}
} // namespace

void CRender::OnFrame() {
    // Written by Ivan Danko, 2026-12-08: the test run without a player ( bench_frame above )
    // Створено (Ivan Danko, 2026-12-08): тестовий прогін без гравця ( bench_frame вище )
    bench_frame();
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4c - first delete the
    // deferred delete queue, as the donor does at the start of the frame ( device.cpp ModelDefferClear ).
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4в плану FPS - спочатку видалити
    // чергу відкладеного видалення, як це робить донор на початку кадру ( device.cpp ModelDefferClear ).
    Models->DeleteQueuedDeffer();
    Models->DeleteQueue();
    if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_CALC)) {
        // MT-details (@front)
        Device.seqParallel.insert(Device.seqParallel.begin(),
                                  fastdelegate::FastDelegate0<>(Details, &CDetailManager::MT_CALC));

        // MT-HOM (@front)
        Device.seqParallel.insert(Device.seqParallel.begin(),
                                  fastdelegate::FastDelegate0<>(&HOM, &CHOM::MT_RENDER));
    }

    // SSFX interactive grass: advance the bender animations once per frame. Donor r4.cpp:677-678.
    if (Details)
        g_pGamePersistent->GrassBendersUpdateAnimations();

    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - pre-built shaders the game did not take go
    // into the cache, a little each frame.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - попередньо зібрані шейдери, яких гра не
    // взяла, записуються в кеш потроху щокадру.
    shader_prebuild_frame();

    // Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR decision for this frame: on or
    // off, the session, the sub-pixel shift of the frame ( r4_fsr3_frame.h ).
    // Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - рішення FSR для цього кадру: увімкнено
    // чи ні, сесія, субпіксельний зсув кадру ( r4_fsr3_frame.h ).
    r4_fsr3_frame_begin();
}

// Implementation
IRender_ObjectSpecific* CRender::ros_create(IRenderable* parent) { return xr_new<CROS_impl>(); }
void CRender::ros_destroy(IRender_ObjectSpecific*& p) { xr_delete(p); }
IRenderVisual* CRender::model_Create(LPCSTR name, IReader* data) {
    return Models->Create(name, data);
}
IRenderVisual* CRender::model_CreateChild(LPCSTR name, IReader* data) {
    return Models->CreateChild(name, data);
}
IRenderVisual* CRender::model_Duplicate(IRenderVisual* V) {
    return Models->Instance_Duplicate((dxRender_Visual*)V);
}
void CRender::model_Delete(IRenderVisual*& V, BOOL bDiscard) {
    dxRender_Visual* pVisual = (dxRender_Visual*)V;
    Models->Delete(pVisual, bDiscard);
    V = 0;
}
// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4c - the donor's
// model_Delete_Deffered ( r4.cpp ).
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4в плану FPS -
// model_Delete_Deffered донора ( r4.cpp ).
void CRender::model_Delete_Deffered(IRenderVisual*& V) {
    dxRender_Visual* pVisual = (dxRender_Visual*)V;
    Models->DeleteDeffered(pVisual);
    V = 0;
}
IRender_DetailModel* CRender::model_CreateDM(IReader* F) {
    CDetail* D = xr_new<CDetail>();
    D->Load(F);
    return D;
}
void CRender::model_Delete(IRender_DetailModel*& F) {
    if (F) {
        CDetail* D = (CDetail*)F;
        D->Unload();
        xr_delete(D);
        F = NULL;
    }
}
IRenderVisual* CRender::model_CreatePE(LPCSTR name) {
    PS::CPEDef* SE = PSLibrary.FindPED(name);
    R_ASSERT3(SE, "Particle effect doesn't exist", name);
    return Models->CreatePE(SE);
}
IRenderVisual* CRender::model_CreateParticles(LPCSTR name) {
    PS::CPEDef* SE = PSLibrary.FindPED(name);
    if (SE)
        return Models->CreatePE(SE);
    else {
        PS::CPGDef* SG = PSLibrary.FindPGD(name);
        R_ASSERT3(SG, "Particle effect or group doesn't exist", name);
        return Models->CreatePG(SG);
    }
}
void CRender::models_Prefetch() { Models->Prefetch(); }
void CRender::models_Clear(BOOL b_complete) { Models->ClearPool(b_complete); }

ref_shader CRender::getShader(int id) {
    VERIFY(id < int(Shaders.size()));
    return Shaders[id];
}
IRender_Portal* CRender::getPortal(int id) {
    VERIFY(id < int(Portals.size()));
    return Portals[id];
}
IRender_Sector* CRender::getSector(int id) {
    VERIFY(id < int(Sectors.size()));
    return Sectors[id];
}
IRender_Sector* CRender::getSectorActive() { return pLastSector; }
IRenderVisual* CRender::getVisual(int id) {
    VERIFY(id < int(Visuals.size()));
    return Visuals[id];
}
D3DVERTEXELEMENT9* CRender::getVB_Format(int id, BOOL _alt) {
    if (_alt) {
        VERIFY(id < int(xDC.size()));
        return xDC[id].begin();
    } else {
        VERIFY(id < int(nDC.size()));
        return nDC[id].begin();
    }
}
ID3DVertexBuffer* CRender::getVB(int id, BOOL _alt) {
    if (_alt) {
        VERIFY(id < int(xVB.size()));
        return xVB[id];
    } else {
        VERIFY(id < int(nVB.size()));
        return nVB[id];
    }
}
ID3DIndexBuffer* CRender::getIB(int id, BOOL _alt) {
    if (_alt) {
        VERIFY(id < int(xIB.size()));
        return xIB[id];
    } else {
        VERIFY(id < int(nIB.size()));
        return nIB[id];
    }
}
FSlideWindowItem* CRender::getSWI(int id) {
    VERIFY(id < int(SWIs.size()));
    return &SWIs[id];
}
IRender_Target* CRender::getTarget() { return Target; }

IRender_Light* CRender::light_create() { return Lights.Create(); }
IRender_Glow* CRender::glow_create() { return xr_new<CGlow>(); }

void CRender::flush() { r_dsgraph_render_graph(0); }

BOOL CRender::occ_visible(vis_data& P) { return HOM.visible(P); }
BOOL CRender::occ_visible(sPoly& P) { return HOM.visible(P); }
BOOL CRender::occ_visible(Fbox& P) { return HOM.visible(P); }

// Edited by Ivan Danko, 2026-12-09: ruler 2-3 ( culling stage 2c ) - the time of add_Visual while a search's split
// window is open ( r4_frame_parts.h; "cpu_frame_stats 1" only ): the part of an object's own call that the render does
// Змінено (Ivan Danko, 2026-12-09): замір 2-3 ( етап 2c відсікання ) - час add_Visual, поки вікно поділу пошуку
// відкрите ( r4_frame_parts.h; лише "cpu_frame_stats 1" ): частина власного виклику об'єкта, яку робить рендер
#include "r4_frame_parts.h"
#include "xrEngine/fmesh.h"
// Edited by Ivan Danko, 2026-12-09: ruler 2-4 - add_Visual's time by the visual's kind too ( skeletons, particles )
// Змінено (Ivan Danko, 2026-12-09): замір 2-4 - час add_Visual також за видом візуала ( скелети, частинки )
void CRender::add_Visual(IRenderVisual* V) {
    const r4_vis_addv_timer r4_addv_timer;
    const u32 r4_type = ((dxRender_Visual*)V)->Type;
    const r4_vis_kind_timer r4_kind_timer(r4_type == MT_SKELETON_ANIM || r4_type == MT_SKELETON_RIGID ? 1u
                                          : r4_type == MT_PARTICLE_GROUP || r4_type == MT_PARTICLE_EFFECT ? 2u
                                                                                                         : 0u);
    add_leafs_Dynamic((dxRender_Visual*)V);
}
void CRender::add_Geometry(IRenderVisual* V) { add_Static((dxRender_Visual*)V, View->getMask()); }
void CRender::add_StaticWallmark(ref_shader& S, const Fvector& P, float s, CDB::TRI* T,
                                 Fvector* verts) {
    if (T->suppress_wm)
        return;
    VERIFY2(xr::valid(P) && xr::valid(s) && T && verts && (s > EPS_L), "Invalid static wallmark params");
    Wallmarks->AddStaticWallmark(T, verts, P, &*S, s);
}

void CRender::add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T,
                                 Fvector* V) {
    dxWallMarkArray* pWMA = (dxWallMarkArray*)pArray;
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_StaticWallmark(*pShader, P, s, T, V);
}

void CRender::add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T,
                                 Fvector* V) {
    dxUIShader* pShader = (dxUIShader*)&*S;
    add_StaticWallmark(pShader->hShader, P, s, T, V);
}

void CRender::clear_static_wallmarks() { Wallmarks->clear(); }

void CRender::add_SkeletonWallmark(intrusive_ptr<CSkeletonWallmark> wm) {
    Wallmarks->AddSkeletonWallmark(wm);
}
void CRender::add_SkeletonWallmark(const Fmatrix* xf, CKinematics* obj, ref_shader& sh,
                                   const Fvector& start, const Fvector& dir, float size) {
    Wallmarks->AddSkeletonWallmark(xf, obj, sh, start, dir, size);
}
void CRender::add_SkeletonWallmark(const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray,
                                   const Fvector& start, const Fvector& dir, float size) {
    dxWallMarkArray* pWMA = (dxWallMarkArray*)pArray;
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_SkeletonWallmark(xf, (CKinematics*)obj, *pShader, start, dir, size);
}
void CRender::add_Occluder(Fbox2& bb_screenspace) { HOM.occlude(bb_screenspace); }
void CRender::set_Object(IRenderable* O) { val_pObject = O; }
void CRender::rmNear() {
    IRender_Target* T = getTarget();
    D3D_VIEWPORT VP = { 0, 0, (float)T->get_width(), (float)T->get_height(), 0, 0.02f };

    HW.pContext->RSSetViewports(1, &VP);
    // CHK_DX				(HW.pDevice->SetViewport(&VP));
}
void CRender::rmFar() {
    IRender_Target* T = getTarget();
    D3D_VIEWPORT VP = { 0, 0, (float)T->get_width(), (float)T->get_height(), 0.99999f, 1.f };

    HW.pContext->RSSetViewports(1, &VP);
    // CHK_DX				(HW.pDevice->SetViewport(&VP));
}
void CRender::rmNormal() {
    IRender_Target* T = getTarget();
    D3D_VIEWPORT VP = { 0, 0, (float)T->get_width(), (float)T->get_height(), 0, 1.f };

    HW.pContext->RSSetViewports(1, &VP);
    // CHK_DX				(HW.pDevice->SetViewport(&VP));
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CRender::CRender() : m_bFirstFrameAfterReset(false) { init_cacades(); }

CRender::~CRender() {}

#include "xrEngine/GameFont.h"
void CRender::Statistics(CGameFont* _F) {
    CGameFont& F = *_F;
    F.OutNext(" **** LT:%2d,LV:%2d **** ", stats.l_total, stats.l_visible);
    stats.l_visible = 0;
    F.OutNext("    S(%2d)   | (%2d)NS   ", stats.l_shadowed, stats.l_unshadowed);
    F.OutNext("smap use[%2d], merge[%2d], finalclip[%2d]", stats.s_used,
              stats.s_merged - stats.s_used, stats.s_finalclip);
    stats.s_used = 0;
    stats.s_merged = 0;
    stats.s_finalclip = 0;
    F.OutSkip();
    F.OutNext(" **** Occ-Q(%03.1f) **** ",
              100.f * f32(stats.o_culled) / f32(stats.o_queries ? stats.o_queries : 1));
    F.OutNext(" total  : %2d", stats.o_queries);
    stats.o_queries = 0;
    F.OutNext(" culled : %2d", stats.o_culled);
    stats.o_culled = 0;
    F.OutSkip();
    u32 ict = stats.ic_total + stats.ic_culled;
    F.OutNext(" **** iCULL(%03.1f) **** ", 100.f * f32(stats.ic_culled) / f32(ict ? ict : 1));
    F.OutNext(" visible: %2d", stats.ic_total);
    stats.ic_total = 0;
    F.OutNext(" culled : %2d", stats.ic_culled);
    stats.ic_culled = 0;
#ifdef DEBUG
    HOM.stats();
#endif
}

/*
extern "C"
{
LPCSTR WINAPI	D3DXGetPixelShaderProfile	(LPDIRECT3DDEVICE9  pDevice);
LPCSTR WINAPI	D3DXGetVertexShaderProfile	(LPDIRECT3DDEVICE9	pDevice);
};
*/

void CRender::addShaderOption(const char* name, const char* value) {
    D3D_SHADER_MACRO macro = { name, value };
    m_ShaderOptions.push_back(macro);
}

template <typename T>
static HRESULT create_shader(LPCSTR const pTarget, DWORD const* buffer, u32 const buffer_size,
                             LPCSTR const file_name, T*& result, bool const disasm) {
    result->sh = ShaderTypeTraits<T>::CreateHWShader(buffer, buffer_size);

    ID3DShaderReflection* pReflection = 0;

    HRESULT const _hr =
        D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);
    if (SUCCEEDED(_hr) && pReflection) {
        // Parse constant table data
        result->constants.parse(pReflection, ShaderTypeTraits<T>::GetShaderDest());

        _RELEASE(pReflection);
    } else {
        Msg("! D3DReflectShader %s hr == 0x%08x", file_name, _hr);
    }

    return _hr;
}

static HRESULT create_shader(LPCSTR const pTarget, DWORD const* buffer, u32 const buffer_size,
                             LPCSTR const file_name, void*& result, bool const disasm) {
    HRESULT _result = E_FAIL;
    if (pTarget[0] == 'p') {
        SPS* sps_result = (SPS*)result;
#ifdef USE_DX11
        _result = HW.pDevice->CreatePixelShader(buffer, buffer_size, 0, &sps_result->ps);
#else  // #ifdef USE_DX11
        _result = HW.pDevice->CreatePixelShader(buffer, buffer_size, &sps_result->ps);
#endif // #ifdef USE_DX11
        if (!SUCCEEDED(_result)) {
            Log("! PS: ", file_name);
            Msg("! CreatePixelShader hr == 0x%08x", _result);
            return E_FAIL;
        }

        ID3DShaderReflection* pReflection = 0;

#ifdef USE_DX11
        _result = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);
#else
        _result = D3D10ReflectShader(buffer, buffer_size, &pReflection);
#endif

        //	Parse constant, texture, sampler binding
        //	Store input signature blob
        if (SUCCEEDED(_result) && pReflection) {
            //	Let constant table parse it's data
            sps_result->constants.parse(pReflection, RC_dest_pixel);

            _RELEASE(pReflection);
        } else {
            Log("! PS: ", file_name);
            Msg("! D3DReflectShader hr == 0x%08x", _result);
        }
    } else if (pTarget[0] == 'v') {
        SVS* svs_result = (SVS*)result;
#ifdef USE_DX11
        _result = HW.pDevice->CreateVertexShader(buffer, buffer_size, 0, &svs_result->vs);
#else  // #ifdef USE_DX11
        _result = HW.pDevice->CreateVertexShader(buffer, buffer_size, &svs_result->vs);
#endif // #ifdef USE_DX11

        if (!SUCCEEDED(_result)) {
            Log("! VS: ", file_name);
            Msg("! CreatePixelShader hr == 0x%08x", _result);
            return E_FAIL;
        }

        ID3DShaderReflection* pReflection = 0;
#ifdef USE_DX11
        _result = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);
#else
        _result = D3D10ReflectShader(buffer, buffer_size, &pReflection);
#endif

        //	Parse constant, texture, sampler binding
        //	Store input signature blob
        if (SUCCEEDED(_result) && pReflection) {
            //	TODO: DX10: share the same input signatures

            //	Store input signature (need only for VS)
            // CHK_DX( D3DxxGetInputSignatureBlob(pShaderBuf->GetBufferPointer(),
            // pShaderBuf->GetBufferSize(), &_vs->signature) );
            ID3DBlob* pSignatureBlob;
            CHK_DX(D3DGetInputSignatureBlob(buffer, buffer_size, &pSignatureBlob));
            VERIFY(pSignatureBlob);

            svs_result->signature =
                dxRenderDeviceRender::Instance().Resources->_CreateInputSignature(pSignatureBlob);

            _RELEASE(pSignatureBlob);

            //	Let constant table parse it's data
            svs_result->constants.parse(pReflection, RC_dest_vertex);

            _RELEASE(pReflection);
        } else {
            Log("! VS: ", file_name);
            Msg("! D3DXFindShaderComment hr == 0x%08x", _result);
        }
    } else if (pTarget[0] == 'g') {
        SGS* sgs_result = (SGS*)result;
#ifdef USE_DX11
        _result = HW.pDevice->CreateGeometryShader(buffer, buffer_size, 0, &sgs_result->gs);
#else  // #ifdef USE_DX11
        _result = HW.pDevice->CreateGeometryShader(buffer, buffer_size, &sgs_result->gs);
#endif // #ifdef USE_DX11
        if (!SUCCEEDED(_result)) {
            Log("! GS: ", file_name);
            Msg("! CreateGeometryShaderhr == 0x%08x", _result);
            return E_FAIL;
        }

        ID3DShaderReflection* pReflection = 0;

#ifdef USE_DX11
        _result = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);
#else
        _result = D3D10ReflectShader(buffer, buffer_size, &pReflection);
#endif

        //	Parse constant, texture, sampler binding
        //	Store input signature blob
        if (SUCCEEDED(_result) && pReflection) {
            //	Let constant table parse it's data
            sgs_result->constants.parse(pReflection, RC_dest_geometry);

            _RELEASE(pReflection);
        } else {
            Log("! PS: ", file_name);
            Msg("! D3DReflectShader hr == 0x%08x", _result);
        }
    }
    //	else if (pTarget[0] == 'c') {
    //		SCS* scs_result = (SCS*)result;
    //#ifdef USE_DX11
    //		_result			= HW.pDevice->CreateComputeShader(buffer, buffer_size, 0,
    //&scs_result->sh); #else // #ifdef USE_DX11 		_result			=
    //HW.pDevice->CreateComputeShader(buffer, buffer_size, &scs_result->sh); #endif // #ifdef
    //USE_DX11 		if ( !SUCCEEDED(_result) ) {
    //			Log			("! CS: ", file_name);
    //			Msg			("! CreateComputeShaderhr == 0x%08x", _result);
    //			return		E_FAIL;
    //		}
    //
    //		ID3DShaderReflection *pReflection = 0;
    //
    //#ifdef USE_DX11
    //		_result			= D3DReflect( buffer, buffer_size, IID_ID3DShaderReflection,
    //(void**)&pReflection); #else
    //		_result			= D3D10ReflectShader( buffer, buffer_size, &pReflection);
    //#endif
    //
    //		//	Parse constant, texture, sampler binding
    //		//	Store input signature blob
    //		if (SUCCEEDED(_result) && pReflection)
    //		{
    //			//	Let constant table parse it's data
    //			scs_result->constants.parse(pReflection,RC_dest_pixel);
    //
    //			_RELEASE(pReflection);
    //		}
    //		else
    //		{
    //			Log	("! PS: ", file_name);
    //			Msg	("! D3DReflectShader hr == 0x%08x", _result);
    //		}
    //	}
    else if (pTarget[0] == 'c') {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SCS*&)result, disasm);
    } else if (pTarget[0] == 'h') {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SHS*&)result, disasm);
    } else if (pTarget[0] == 'd') {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SDS*&)result, disasm);
    } else {
        NODEFAULT;
    }

    if (disasm) {
        ID3DBlob* disasm = 0;
        D3DDisassemble(buffer, buffer_size, FALSE, 0, &disasm);
        // D3DXDisassembleShader		(LPDWORD(code->GetBufferPointer()), FALSE, 0, &disasm
        // );
        string_path dname;
        strconcat(sizeof(dname), dname, "disasm\\", file_name,
                  ('v' == pTarget[0]) ? ".vs" : ('p' == pTarget[0]) ? ".ps" : ".gs");
        IWriter* W = FS.w_open("$logs$", dname);
        W->w(disasm->GetBufferPointer(), (u32)disasm->GetBufferSize());
        FS.w_close(W);
        _RELEASE(disasm);
    }

    return _result;
}

//--------------------------------------------------------------------------------------------------------------
class includer : public ID3DInclude {
public:
    HRESULT __stdcall Open(D3D10_INCLUDE_TYPE IncludeType, LPCSTR pFileName, LPCVOID pParentData,
                           LPCVOID* ppData, UINT* pBytes) {
        string_path pname;
        strconcat(sizeof(pname), pname, ::Render->getShaderPath(), pFileName);
        IReader* R = FS.r_open("$game_shaders$", pname);
        if (0 == R) {
            // possibly in shared directory or somewhere else - open directly
            R = FS.r_open("$game_shaders$", pFileName);
            if (0 == R)
                return E_FAIL;
        }

        // duplicate and zero-terminate
        u32 size = R->length();
        u8* data = xr_alloc<u8>(size + 1);
        std::memcpy(data, R->pointer(), size);
        data[size] = 0;
        FS.r_close(R);

        *ppData = data;
        *pBytes = size;
        return D3D_OK;
    }
    HRESULT __stdcall Close(LPCVOID pData) {
        xr_free(pData);
        return D3D_OK;
    }
};

static inline bool match_shader_id(LPCSTR const debug_shader_id, LPCSTR const full_shader_id,
                                   FS_FileSet const& file_set, string_path& result);

// Edited by Ivan Danko, 2026-11-14: stage E point 3 - the cache by the shader's text ( see the
// comment before shader_compiler ). The link file ( named by the settings key ) is 24 bytes:
// [ source CRC ][ 'LNK1' ][ text hash ][ compiler id ]. The code file ( x<text hash> ) is
// [ 'CNT1' ][ text hash ][ code CRC ][ code ].
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - кеш за текстом шейдера ( див. коментар перед
// shader_compiler ). Файл-посилання ( назва за ключем налаштувань ) має 24 байти:
// [ CRC джерела ][ 'LNK1' ][ хеш тексту ][ ідентифікатор компілятора ]. Файл коду
// ( x<хеш тексту> ): [ 'CNT1' ][ хеш тексту ][ CRC коду ][ код ].
static u32 const shader_link_tag = 0x314b4e4c;    // "LNK1"
static u32 const shader_content_tag = 0x31544e43; // "CNT1"
static u32 const shader_link_size = 24;

// Edited by Ivan Danko, 2026-11-14: stage E point 4 - the text hash on its own, for shader_text_hash
// below and for the pre-build's worker threads ( the same bytes, so the same hash ).
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - хеш тексту окремою функцією, для
// shader_text_hash нижче та для робочих потоків попереднього збирання ( ті самі байти, тож той
// самий хеш ).
static u64 shader_text_hash_of(const void* text, size_t size, LPCSTR entry, LPCSTR target,
                               DWORD flags, u64 compiler) {
    u64 hash = shader_hash(text, size, shader_hash_start);
    hash = shader_hash(entry, xr_strlen(entry) + 1, hash);
    hash = shader_hash(target, xr_strlen(target) + 1, hash);
    hash = shader_hash(&flags, sizeof(flags), hash);
    return shader_hash(&compiler, sizeof(compiler), hash);
}

// The hash of what the compiler gets: the preprocessed text ( the same includer and defines as the
// compile ), the entry, the target, the flags and the compiler. False when the text can't be
// preprocessed ( the compile below then fails too and says why ).
// Хеш того, що отримує компілятор: препроцесований текст ( той самий includer і ті самі макроси,
// що й при збиранні ), точка входу, ціль, прапорці та компілятор. false, коли текст не вдається
// препроцесувати ( тоді збирання нижче теж не вдасться і скаже чому ).
static bool shader_text_hash(DWORD const* pSrcData, UINT SrcDataLen,
                             D3D_SHADER_MACRO const* defines, LPCSTR pFunctionName,
                             LPCSTR pTarget, DWORD Flags, u64& result) {
    const shader_build_clock::time_point start = shader_build_clock::now();
    includer Includer;
    ID3DBlob* text = nullptr;
    ID3DBlob* errors = nullptr;
    HRESULT const hr =
        shader_preprocessor()(pSrcData, SrcDataLen, "", defines, &Includer, &text, &errors);
    bool const ok = SUCCEEDED(hr) && text;
    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the hash by shader_text_hash_of above ( the
    // same bytes ), which the pre-build's worker threads use as well.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - хеш через shader_text_hash_of вище ( ті самі
    // байти ), який використовують і робочі потоки попереднього збирання.
    if (ok)
        result = shader_text_hash_of(text->GetBufferPointer(), text->GetBufferSize(), pFunctionName,
                                     pTarget, Flags, shader_compiler_id());
    _RELEASE(text);
    _RELEASE(errors);
    shader_build_note_text(shader_build_ms(start));
    return ok;
}

static void shader_content_name(string_path& result, LPCSTR name, LPCSTR extension, u64 hash) {
    string_path file;
    xr_sprintf(file, "shaders_cache\\r4\\%s.%s\\x%016llx", name, extension, hash);
    FS.update_path(result, "$app_data_root$", file);
}

static void shader_content_write(LPCSTR content_name, u64 hash, u32 crc, const void* code,
                                 u32 size) {
    IWriter* file = FS.w_open(content_name);
    if (!file)
        return;
    file->w_u32(shader_content_tag);
    file->w_u64(hash);
    file->w_u32(crc);
    file->w(code, size);
    FS.w_close(file);
}

static void shader_link_write(LPCSTR file_name, u32 source_crc, u64 hash) {
    IWriter* file = FS.w_open(file_name);
    if (!file)
        return;
    file->w_u32(source_crc);
    file->w_u32(shader_link_tag);
    file->w_u64(hash);
    file->w_u64(shader_compiler_id());
    FS.w_close(file);
}

// Edited by Ivan Danko, 2026-11-14: stage E point 4 - the shader build ahead on all cores
// ( r4_shader_prebuild.h ). The requests come from shader_compile itself ( its branch for
// shader_capture ), the results go into the cache of point 3. Besides the link ( LNK1 ), a
// request's cache file can now hold one of two marks of the same 24 bytes, which shader_compile
// does not take for a link: PRE1 - the request's code is in the cache under its text ( a result
// the game did not ask for ), FAL1 - the compiler refused the request. With either of them the
// next start does not build the request again; the game's own link replaces both.
// Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - збирання шейдерів наперед на всіх ядрах
// ( r4_shader_prebuild.h ). Запити дає сам shader_compile ( його гілка для shader_capture ),
// результати йдуть у кеш пункту 3. Крім посилання ( LNK1 ), файл кешу запиту тепер може містити
// одну з двох позначок тих самих 24 байтів, яку shader_compile не вважає посиланням: PRE1 - код
// запиту є в кеші за його текстом ( результат, якого гра не запитувала ), FAL1 - компілятор
// відхилив запит. З будь-якою з них наступний запуск не збирає запит знову; власне посилання гри
// замінює обидві.
extern int ps_r__shader_prebuild; // xrRender_console.cpp, "r__shader_prebuild"

static u32 const shader_prebuilt_tag = 0x31455250; // "PRE1"
static u32 const shader_failed_tag = 0x314c4146;   // "FAL1"

namespace {
// What shader_compile does for one request, copied out by its branch for shader_capture.
// Що shader_compile робить для одного запиту; це копіює його гілка для shader_capture.
struct shader_request {
    xr_vector<shader_prebuild::define> defines;
    xr_string key, entry, target, link;
    DWORD flags = 0;
    bool generated_cache = false, scope_lens = false;
};
shader_request* shader_capture = nullptr;
} // namespace

// The tag of a request's cache file ( LNK1, PRE1 or FAL1 ) when it has 24 bytes written for this
// source and this compiler; 0 otherwise.
// Тег файлу кешу запиту ( LNK1, PRE1 або FAL1 ), коли файл має 24 байти, записані для цього
// джерела й цього компілятора; інакше 0.
static u32 shader_cache_tag(LPCSTR file_name, u32 source_crc) {
    if (!FS.exist(file_name))
        return 0;
    IReader* file = FS.r_open(file_name);
    if (!file)
        return 0;
    u32 tag = 0;
    if (file->length() == shader_link_size) {
        u32 const saved_source_crc = file->r_u32();
        u32 const saved_tag = file->r_u32();
        file->r_u64(); // the text hash
        u64 const saved_compiler = file->r_u64();
        if (saved_source_crc == source_crc && saved_compiler == shader_compiler_id())
            tag = saved_tag;
    }
    FS.r_close(file);
    return tag;
}

// A mark ( PRE1, FAL1 ) in the layout of the link.
// Позначка ( PRE1, FAL1 ) у форматі посилання.
static void shader_mark_write(LPCSTR file_name, u32 source_crc, u32 tag, u64 hash) {
    IWriter* file = FS.w_open(file_name);
    if (!file)
        return;
    file->w_u32(source_crc);
    file->w_u32(tag);
    file->w_u64(hash);
    file->w_u64(shader_compiler_id());
    FS.w_close(file);
}

// The entry and the target the resource manager gives a source ( dx10ResourceManager_Resources.cpp:
// _CreateVS, _CreatePS, _CreateGS ).
// Точка входу й ціль, які менеджер ресурсів дає джерелу ( dx10ResourceManager_Resources.cpp:
// _CreateVS, _CreatePS, _CreateGS ).
static void shader_prebuild_entry(LPCSTR ext, LPCSTR data, LPCSTR& entry, LPCSTR& target) {
    entry = "main";
    if ('v' == ext[0]) {
        target = HW.Caps.geometry_major >= 2 ? "vs_2_0" : "vs_1_1";
        if (strstr(data, "main_vs_1_1")) {
            target = "vs_1_1";
            entry = "main_vs_1_1";
        }
        if (strstr(data, "main_vs_2_0")) {
            target = "vs_2_0";
            entry = "main_vs_2_0";
        }
    } else if ('p' == ext[0]) {
        target = "ps_2_0";
        if (strstr(data, "main_ps_1_1")) {
            target = "ps_1_1";
            entry = "main_ps_1_1";
        }
        if (strstr(data, "main_ps_1_2")) {
            target = "ps_1_2";
            entry = "main_ps_1_2";
        }
        if (strstr(data, "main_ps_1_3")) {
            target = "ps_1_3";
            entry = "main_ps_1_3";
        }
        if (strstr(data, "main_ps_1_4")) {
            target = "ps_1_4";
            entry = "main_ps_1_4";
        }
        if (strstr(data, "main_ps_2_0")) {
            target = "ps_2_0";
            entry = "main_ps_2_0";
        }
    } else
        target = "gs_4_0";
}

// At renderer start: every request the game can make with the current settings - each .vs, .ps
// and .gs of the shader folder, a vertex shader as plain and with skinning 0..4, as _CreateVS asks
// for them - is worked out by shader_compile ( shader_capture ) and its cache file is checked; the
// requests without a valid one go to the worker threads. The sources are read here, and their
// includes with them ( shader_include_texts ), so the workers read no file.
// Під час запуску рендера: кожен запит, який гра може зробити з поточними налаштуваннями - кожен
// .vs, .ps і .gs теки шейдерів, вершинний шейдер без скінінгу та зі скінінгом 0..4, як їх запитує
// _CreateVS, - визначає shader_compile ( shader_capture ), і перевіряється його файл кешу; запити
// без чинного файлу йдуть робочим потокам. Джерела читаються тут, а з ними й їхні включені файли
// ( shader_include_texts ), тож робочі потоки не читають файлів.
static void shader_prebuild_begin() {
    if (!ps_r__shader_prebuild) {
        shader_prebuild::note("* Shader prebuild: off ( r__shader_prebuild 0 )");
        return;
    }
    if (xrTasks::Slots() <= 1) {
        shader_prebuild::note(
            "* Shader prebuild: off ( no worker threads: cpu_tasks 0 or one CPU )");
        return;
    }
    const shader_build_clock::time_point begin = shader_build_clock::now();

    // the sources of the shader folder; addon files are in the index under the game's paths
    // джерела теки шейдерів; файли аддонів є в індексі під шляхами гри
    string_path folder;
    FS.update_path(folder, "$game_shaders$", RImplementation.getShaderPath());
    FS_FileSet files;
    FS.file_list(files, folder, FS_ListFiles | FS_RootOnly, "*.vs,*.ps,*.gs");

    shader_source_crcs_reset(); // every include is read again, and its text kept
    xr_map<xr_string, xr_string> includes;
    shader_include_texts = &includes;

    xr_vector<shader_prebuild::job*> jobs;
    u32 checked = 0, in_cache = 0, failing = 0, requests = 0;
    s32 const skinning = RImplementation.m_skinning;
    shader_request request;
    for (const FS_File& found : files) {
        LPCSTR const file = found.name.c_str();
        LPCSTR const dot = strrchr(file, '.');
        if (!dot || dot == file || xr_strlen(dot) != 3)
            continue;
        xr_string const stem(file, dot);
        LPCSTR const ext = dot + 1;

        // the source as the resource manager reads it
        // джерело так, як його читає менеджер ресурсів
        string_path source_name;
        strconcat(sizeof(source_name), source_name, RImplementation.getShaderPath(), stem.c_str(),
                  dot);
        FS.update_path(source_name, "$game_shaders$", source_name);
        IReader* R = FS.r_open(source_name);
        if (!R)
            continue;
        xr_string const source((const char*)R->pointer(), (size_t)R->length());
        FS.r_close(R);
        LPCSTR entry = "main";
        LPCSTR target = "";
        shader_prebuild_entry(ext, source.c_str(), entry, target);
        u32 const source_crc = shader_source_crc(source.data(), (u32)source.size());

        shader_prebuild::job* todo = nullptr;
        int const last_skinning = 'v' == ext[0] ? 4 : -1;
        for (int k = -1; k <= last_skinning; ++k) {
            string_path request_name;
            if (k < 0)
                xr_strcpy(request_name, stem.c_str());
            else
                xr_sprintf(request_name, "%s_%d", stem.c_str(), k);
            RImplementation.shader_option_skinning(k);
            void* nothing = nullptr;
            shader_capture = &request;
            RImplementation.shader_compile(request_name, (DWORD const*)source.data(),
                                           (UINT)source.size(), entry, target,
                                           D3D10_SHADER_PACK_MATRIX_ROW_MAJOR, nothing);
            shader_capture = nullptr;
            ++checked;
            // built by shader_compile alone, as before
            // збирає лише shader_compile, як і раніше
            if (!request.generated_cache || request.scope_lens)
                break;
            u32 const tag = shader_cache_tag(request.link.c_str(), source_crc);
            if (shader_link_tag == tag || shader_prebuilt_tag == tag) {
                ++in_cache;
                continue;
            }
            if (shader_failed_tag == tag) {
                ++failing;
                continue;
            }
            if (!todo) {
                todo = xr_new<shader_prebuild::job>();
                todo->ext = ext;
                todo->source = source;
                todo->source_crc = source_crc;
            }
            shader_prebuild::variant* const v = xr_new<shader_prebuild::variant>();
            v->request = request_name;
            v->link = request.link;
            v->key = request.key;
            v->defines = request.defines;
            v->entry = request.entry;
            v->target = request.target;
            v->flags = request.flags;
            todo->variants.push_back(v);
            ++requests;
        }
        if (todo)
            jobs.push_back(todo);
    }
    RImplementation.shader_option_skinning(skinning);
    shader_include_texts = nullptr;
    double const check_s = shader_build_ms(begin) / 1000.0;

    string512 line;
    if (jobs.empty()) {
        xr_sprintf(line,
                   "* Shader prebuild: %u shader requests of %u sources checked in %.2f s: %u in "
                   "the cache, %u refused by the compiler before, nothing to build",
                   checked, (u32)files.size(), check_s, in_cache, failing);
        shader_prebuild::note(line);
        return;
    }

    // the code files of the cache ( x<text hash> in each shader's folder ), for the workers
    // файли коду в кеші ( x<хеш тексту> у теці кожного шейдера ), для робочих потоків
    xr_set<xr_string> contents;
    {
        string_path cache;
        FS.update_path(cache, "$app_data_root$", "shaders_cache\\r4\\");
        FS_FileSet cached;
        FS.file_list(cached, cache, FS_ListFiles, "*\\x*");
        for (const FS_File& found : cached) {
            LPCSTR const slash = strrchr(found.name.c_str(), '\\');
            if (slash && 'x' == slash[1] && 17 == xr_strlen(slash + 1))
                contents.insert(found.name);
        }
    }

    // set up here, on the main thread / налаштовуються тут, на головному потоці
    shader_prebuild::tools with;
    with.compile = shader_compiler();
    with.preprocess = shader_preprocessor();
    with.text_hash = &shader_text_hash_of;
    with.compiler = shader_compiler_id();
    u32 const sources = (u32)jobs.size();
    shader_prebuild::start(jobs, includes, contents, with);
    xr_sprintf(line,
               "* Shader prebuild: %u shader requests of %u sources checked in %.2f s: %u in the "
               "cache, %u refused by the compiler before, %u to build ahead ( %u sources ) on the "
               "worker threads",
               checked, (u32)files.size(), check_s, in_cache, failing, requests, sources);
    shader_prebuild::note(line);
}

// The results the game did not take go into the cache: the code under its text and the mark PRE1
// in the request's cache file, or FAL1 for a request the compiler refused. A valid link of the
// game is never replaced. budget_ms: the time for one call, below 0 for all of them.
// Результати, яких гра не взяла, записуються в кеш: код за його текстом і позначка PRE1 у файлі
// кешу запиту, або FAL1 для запиту, який відхилив компілятор. Чинне посилання гри ніколи не
// замінюється. budget_ms: час на один виклик, менше за 0 - для всіх.
static void shader_prebuild_write(double budget_ms) {
    const shader_build_clock::time_point start = shader_build_clock::now();
    const shader_prebuild::job* j = nullptr;
    const shader_prebuild::variant* v = nullptr;
    while (shader_prebuild::next_extra(j, v)) {
        LPCSTR const link = v->link.c_str();
        if (shader_link_tag != shader_cache_tag(link, j->source_crc)) {
            if (shader_prebuild::kind_failed == v->kind)
                shader_mark_write(link, j->source_crc, shader_failed_tag, 0);
            else {
                string_path content;
                shader_content_name(content, v->request.c_str(), j->ext.c_str(), v->hash);
                if (shader_prebuild::kind_code == v->kind && !FS.exist(content)) {
                    const xr_string& code = j->codes[v->code];
                    shader_content_write(content, v->hash, crc32(code.data(), (u32)code.size()),
                                         code.data(), (u32)code.size());
                }
                if (FS.exist(content))
                    shader_mark_write(link, j->source_crc, shader_prebuilt_tag, v->hash);
            }
        }
        if (budget_ms >= 0 && shader_build_ms(start) >= budget_ms)
            break;
    }
}

// Each frame while the pre-build runs: its results into the cache ( about 2 ms ), and its end with
// the log lines once all is done.
// Щокадру, поки працює попереднє збирання: його результати в кеш ( близько 2 мс ) і завершення з
// рядками в журналі, коли все готово.
static void shader_prebuild_frame() {
    if (!shader_prebuild::running())
        return;
    shader_prebuild_write(2.0);
    if (shader_prebuild::finished()) {
        shader_prebuild::end();
        shader_prebuild::print_result();
    }
}

// The renderer goes: the workers stop after the shader each is building, what is ready goes into
// the cache.
// Рендер закривається: робочі потоки зупиняються після шейдера, який кожен збирає, готове
// записується в кеш.
static void shader_prebuild_end() {
    if (!shader_prebuild::running())
        return;
    shader_prebuild::cancel();
    shader_prebuild_write(-1.0);
    shader_prebuild::end();
}

HRESULT CRender::shader_compile(LPCSTR name, DWORD const* pSrcData, UINT SrcDataLen,
                                LPCSTR pFunctionName, LPCSTR pTarget, DWORD Flags, void*& result) {
    // item 9 stage B: the shader build measurement ( shader_build_note at the end )
    const shader_build_clock::time_point build_start = shader_build_clock::now();
    // Written by Ivan Danko, 2026-12-09: ruler N-0 - a shader made ( from the cache or compiled ) as a frame part
    // ( "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-09): замір N-0 - створений шейдер ( з кешу або скомпільований ) як частина кадру
    // ( лише "cpu_frame_stats 1" )
    const frame_part_scope fp_shader(FP_LOAD_SHADER);
    D3D_SHADER_MACRO defines[128];
    int def_it = 0;
    char c_smapsize[32];
    char c_sun_shafts[32];
    char c_ssao[32];
    char c_sun_quality[32];
    char c_infernis_pbr[2];
    char c_infernis_sslr[2];
    // Screen Space Shaders preprocessor values
    char c_ssfx_sss_dir_quality[32];
    char c_ssfx_sss_omni_quality[32];
    char c_ssfx_terrain_pom_refine[32];
    char c_ssfx_pom_refine[32];
    char c_ssfx_il[32];
    char c_ssfx_ao[32];
    char c_ssfx_water[32];
    char c_ssfx_water_parallax[32];
    char c_ssr_quality[32];
    char c_rain_quality[32];
    char c_inter_grass[32];
    char c_ssfx_es_burley[2];
    char c_ssfx_es_ggx[2];

    char sh_name[MAX_PATH] = "";

    for (u32 i = 0; i < m_ShaderOptions.size(); ++i) {
        defines[def_it++] = m_ShaderOptions[i];
    }

    u32 len = xr_strlen(sh_name);

    const bool infernisPbrEnabled = infernis_pbr_rendering_enabled();
    const u32 infernisSslrMode = infernis_pbr_sslr_mode();
    c_infernis_pbr[0] = infernisPbrEnabled ? '1' : '0';
    c_infernis_pbr[1] = 0;
    c_infernis_sslr[0] = '0' + char(infernisSslrMode);
    c_infernis_sslr[1] = 0;

    defines[def_it++] = { "IE_PBR_RENDERING_ENABLED", c_infernis_pbr };
    defines[def_it++] = { "IE_PBR_SSLR_MODE", c_infernis_sslr };
    sh_name[len++] = c_infernis_pbr[0];
    sh_name[len++] = c_infernis_sslr[0];
    // options
    {
        xr_sprintf(c_smapsize, "%04d", u32(o.smapsize));
        defines[def_it].Name = "SMAP_size";
        defines[def_it].Definition = c_smapsize;
        def_it++;
        VERIFY(xr_strlen(c_smapsize) == 4);
        xr_strcat(sh_name, c_smapsize);
        len += 4;
    }

    if (o.fp16_filter) {
        defines[def_it].Name = "FP16_FILTER";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.fp16_filter);
    ++len;

    if (o.fp16_blend) {
        defines[def_it].Name = "FP16_BLEND";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.fp16_blend);
    ++len;

    if (o.HW_smap) {
        defines[def_it].Name = "USE_HWSMAP";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.HW_smap);
    ++len;

    if (o.HW_smap_PCF) {
        defines[def_it].Name = "USE_HWSMAP_PCF";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.HW_smap_PCF);
    ++len;

    if (o.HW_smap_FETCH4) {
        defines[def_it].Name = "USE_FETCH4";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.HW_smap_FETCH4);
    ++len;

    if (o.sjitter) {
        defines[def_it].Name = "USE_SJITTER";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.sjitter);
    ++len;

    if (HW.Caps.raster_major >= 3) {
        defines[def_it].Name = "USE_BRANCHING";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(HW.Caps.raster_major >= 3);
    ++len;

    if (HW.Caps.geometry.bVTF) {
        defines[def_it].Name = "USE_VTF";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(HW.Caps.geometry.bVTF);
    ++len;

    if (o.Tshadows) {
        defines[def_it].Name = "USE_TSHADOWS";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.Tshadows);
    ++len;

    if (o.mblur) {
        defines[def_it].Name = "USE_MBLUR";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.mblur);
    ++len;

    if (o.sunfilter) {
        defines[def_it].Name = "USE_SUNFILTER";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.sunfilter);
    ++len;

    if (o.sunstatic) {
        defines[def_it].Name = "USE_R2_STATIC_SUN";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.sunstatic);
    ++len;

    if (o.forceskinw) {
        defines[def_it].Name = "SKIN_COLOR";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.forceskinw);
    ++len;

    if (o.ssao_blur_on) {
        defines[def_it].Name = "USE_SSAO_BLUR";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.ssao_blur_on);
    ++len;

    if (o.ssao_hdao) {
        defines[def_it].Name = "HDAO";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0' + char(o.ssao_hbao);
        ++len;
        sh_name[len] = '0' + char(o.ssao_half_data);
        ++len;
        if (o.ssao_hbao) {
            defines[def_it].Name = "SSAO_OPT_DATA";
            if (o.ssao_half_data) {
                defines[def_it].Definition = "2";
            } else {
                defines[def_it].Definition = "1";
            }
            def_it++;

            if (o.hbao_vectorized) {
                defines[def_it].Name = "VECTORIZED_CODE";
                defines[def_it].Definition = "1";
                def_it++;
            }

            defines[def_it].Name = "USE_HBAO";
            defines[def_it].Definition = "1";
            def_it++;
        }
    }

    if (o.dx10_msaa) {
        static char def[256];
        // if( m_MSAASample < 0 )
        //{
        def[0] = '0';
        //	sh_name[len]='0'; ++len;
        //}
        // else
        //{
        //	def[0]= '0' + char(m_MSAASample);
        //	sh_name[len]='0' + char(m_MSAASample); ++len;
        //}
        def[1] = 0;
        defines[def_it].Name = "ISAMPLE";
        defines[def_it].Definition = def;
        def_it++;
        sh_name[len] = '0';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    // skinning
    if (m_skinning < 0) {
        defines[def_it].Name = "SKIN_NONE";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (0 == m_skinning) {
        defines[def_it].Name = "SKIN_0";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(0 == m_skinning);
    ++len;

    if (1 == m_skinning) {
        defines[def_it].Name = "SKIN_1";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(1 == m_skinning);
    ++len;

    if (2 == m_skinning) {
        defines[def_it].Name = "SKIN_2";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(2 == m_skinning);
    ++len;

    if (3 == m_skinning) {
        defines[def_it].Name = "SKIN_3";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(3 == m_skinning);
    ++len;

    if (4 == m_skinning) {
        defines[def_it].Name = "SKIN_4";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(4 == m_skinning);
    ++len;

    //	Igor: need restart options
    if (RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_SOFT_WATER)) {
        defines[def_it].Name = "USE_SOFT_WATER";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES)) {
        defines[def_it].Name = "USE_SOFT_PARTICLES";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_DOF)) {
        defines[def_it].Name = "USE_DOF";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (RImplementation.o.advancedpp && ps_r_sun_shafts) {
        xr_sprintf(c_sun_shafts, "%d", ps_r_sun_shafts);
        defines[def_it].Name = "SUN_SHAFTS_QUALITY";
        defines[def_it].Definition = c_sun_shafts;
        def_it++;
        sh_name[len] = '0' + char(ps_r_sun_shafts);
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (RImplementation.o.advancedpp && ps_r_ssao) {
        xr_sprintf(c_ssao, "%d", ps_r_ssao);
        defines[def_it].Name = "SSAO_QUALITY";
        defines[def_it].Definition = c_ssao;
        def_it++;
        sh_name[len] = '0' + char(ps_r_ssao);
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (RImplementation.o.advancedpp && ps_r_sun_quality) {
        xr_sprintf(c_sun_quality, "%d", ps_r_sun_quality);
        defines[def_it].Name = "SUN_QUALITY";
        defines[def_it].Definition = c_sun_quality;
        def_it++;
        sh_name[len] = '0' + char(ps_r_sun_quality);
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX)) {
        defines[def_it].Name = "ALLOW_STEEPPARALLAX";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
    } else {
        sh_name[len] = '0';
        ++len;
    }

    if (o.dx10_gbuffer_opt) {
        defines[def_it].Name = "GBUFFER_OPTIMIZATION";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.dx10_gbuffer_opt);
    ++len;

    // R_ASSERT						( !o.dx10_sm4_1 );
    if (o.dx10_sm4_1) {
        defines[def_it].Name = "SM_4_1";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + 0 * char(o.dx10_sm4_1);
    ++len;

    R_ASSERT(HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0);
    if (HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0) {
        defines[def_it].Name = "SM_5";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0);
    ++len;

    if (o.dx10_minmax_sm) {
        defines[def_it].Name = "USE_MINMAX_SM";
        defines[def_it].Definition = "1";
        def_it++;
    }
    sh_name[len] = '0' + char(o.dx10_minmax_sm != 0);
    ++len;

    // Be carefull!!!!! this should be at the end to correctly generate
    // compiled shader name;
    // add a #define for DX10_1 MSAA support
    if (o.dx10_msaa) {
        defines[def_it].Name = "USE_MSAA";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;

        static char samples[2];

        defines[def_it].Name = "MSAA_SAMPLES";
        samples[0] = char(o.dx10_msaa_samples) + '0';
        samples[1] = 0;
        defines[def_it].Definition = samples;
        def_it++;
        sh_name[len] = '0' + char(o.dx10_msaa_samples);
        ++len;

        if (o.dx10_msaa_opt) {
            defines[def_it].Name = "MSAA_OPTIMIZATION";
            defines[def_it].Definition = "1";
            def_it++;
        }
        sh_name[len] = '0' + char(o.dx10_msaa_opt);
        ++len;

        switch (o.dx10_msaa_alphatest) {
        case MSAA_ATEST_DX10_0_ATOC:
            defines[def_it].Name = "MSAA_ALPHATEST_DX10_0_ATOC";
            defines[def_it].Definition = "1";
            def_it++;
            sh_name[len] = '1';
            ++len;
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
            break;
        case MSAA_ATEST_DX10_1_ATOC:
            defines[def_it].Name = "MSAA_ALPHATEST_DX10_1_ATOC";
            defines[def_it].Definition = "1";
            def_it++;
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '1';
            ++len;
            sh_name[len] = '0';
            ++len;
            break;
        case MSAA_ATEST_DX10_1_NATIVE:
            defines[def_it].Name = "MSAA_ALPHATEST_DX10_1";
            defines[def_it].Definition = "1";
            def_it++;
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '1';
            ++len;
            break;
        default:
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
        }
    } else {
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0';
        ++len;
        sh_name[len] = '0';
        ++len;
    }

    // Screen Space Shaders ( Monolith )
    //
    // sh_name is the key the compiled shaders are cached under, so every entry below writes a
    // fixed number of characters. Values that can have two digits always take two characters in
    // the key, while the define gets the plain number: HLSL reads a leading zero as an octal
    // literal. Module switches ( SSFX_AO, SSFX_SSR, SSFX_WIND, ... ) are not set here: every
    // installed module defines its own in its check_screenspace_*.h, as in Monolith.
    {
        // Every gamedata file SSS changes holds both versions under the one name: the SSS one
        // where IE_SSFX_ENABLED is defined, the game's own otherwise. The shader cache keys a
        // compiled shader by its name and this string only - never by its source. Without this
        // char, "SSS on" and "SSS off" would build identical keys from different sources, and one
        // would load the other's cached bytecode.
        sh_name[len] = '0' + char(o.ssfx_core);
        ++len;
        if (o.ssfx_core) {
            defines[def_it].Name = "IE_SSFX_ENABLED";
            defines[def_it].Definition = "1";
            def_it++;
        }

        if (ps_ssfx_rain_1.w > 0) {
            xr_sprintf(c_rain_quality, "%d", u8(ps_ssfx_rain_1.w));
            defines[def_it].Name = "SSFX_RAIN_QUALITY";
            defines[def_it].Definition = c_rain_quality;
            def_it++;
            sh_name[len] = '1';
            ++len;
            xr_strcat(sh_name, c_rain_quality);
            len += xr_strlen(c_rain_quality);
        } else {
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
        }

        if (ps_ssfx_grass_interactive.y > 0) {
            const u8 inter_grass = u8(ps_ssfx_grass_interactive.y);
            xr_sprintf(c_inter_grass, "%d", inter_grass);
            defines[def_it].Name = "SSFX_INT_GRASS";
            defines[def_it].Definition = c_inter_grass;
            def_it++;
            sh_name[len] = '1';
            ++len;
            sh_name[len] = '0' + char(inter_grass / 10);
            ++len;
            sh_name[len] = '0' + char(inter_grass % 10);
            ++len;
        } else {
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
            sh_name[len] = '0';
            ++len;
        }

        xr_sprintf(c_ssr_quality, "%d", u8(std::min(std::max(ps_ssfx_ssr_quality, 0), 5)));
        defines[def_it].Name = "SSFX_SSR_QUALITY";
        defines[def_it].Definition = c_ssr_quality;
        def_it++;
        xr_strcat(sh_name, c_ssr_quality);
        len += xr_strlen(c_ssr_quality);

        xr_sprintf(c_ssfx_water, "%d",
                   u8(std::min(std::max(ps_ssfx_water_quality.x, 0.0f), 4.0f)));
        defines[def_it].Name = "SSFX_WATER_QUALITY";
        defines[def_it].Definition = c_ssfx_water;
        def_it++;
        xr_strcat(sh_name, c_ssfx_water);
        len += xr_strlen(c_ssfx_water);

        xr_sprintf(c_ssfx_water_parallax, "%d",
                   u8(std::min(std::max(ps_ssfx_water_quality.y, 0.0f), 3.0f)));
        defines[def_it].Name = "SSFX_WATER_PARALLAX";
        defines[def_it].Definition = c_ssfx_water_parallax;
        def_it++;
        xr_strcat(sh_name, c_ssfx_water_parallax);
        len += xr_strlen(c_ssfx_water_parallax);

        const u8 il_quality = u8(std::min(std::max(ps_ssfx_il_quality, 0), 64));
        xr_sprintf(c_ssfx_il, "%d", il_quality);
        defines[def_it].Name = "SSFX_IL_QUALITY";
        defines[def_it].Definition = c_ssfx_il;
        def_it++;
        sh_name[len] = '0' + char(il_quality / 10);
        ++len;
        sh_name[len] = '0' + char(il_quality % 10);
        ++len;

        xr_sprintf(c_ssfx_ao, "%d", u8(std::min(std::max(ps_ssfx_ao_quality, 2), 8)));
        defines[def_it].Name = "SSFX_AO_QUALITY";
        defines[def_it].Definition = c_ssfx_ao;
        def_it++;
        xr_strcat(sh_name, c_ssfx_ao);
        len += xr_strlen(c_ssfx_ao);

        xr_sprintf(c_ssfx_pom_refine, "%d", u8(std::min(std::max(ps_ssfx_pom_refine, 0), 1)));
        defines[def_it].Name = "SSFX_POM_REFINE";
        defines[def_it].Definition = c_ssfx_pom_refine;
        def_it++;
        xr_strcat(sh_name, c_ssfx_pom_refine);
        len += xr_strlen(c_ssfx_pom_refine);

        xr_sprintf(c_ssfx_terrain_pom_refine, "%d",
                   u8(std::min(std::max(ps_ssfx_terrain_pom_refine, 0), 1)));
        defines[def_it].Name = "SSFX_TERRA_POM_REFINE";
        defines[def_it].Definition = c_ssfx_terrain_pom_refine;
        def_it++;
        xr_strcat(sh_name, c_ssfx_terrain_pom_refine);
        len += xr_strlen(c_ssfx_terrain_pom_refine);

        const u8 sss_dir_quality = u8(std::min(std::max((int)ps_ssfx_sss_quality.x, 1), 24));
        xr_sprintf(c_ssfx_sss_dir_quality, "%d", sss_dir_quality);
        defines[def_it].Name = "SSFX_SSS_DIR_QUALITY";
        defines[def_it].Definition = c_ssfx_sss_dir_quality;
        def_it++;
        sh_name[len] = '0' + char(sss_dir_quality / 10);
        ++len;
        sh_name[len] = '0' + char(sss_dir_quality % 10);
        ++len;

        const u8 sss_omni_quality = u8(std::min(std::max((int)ps_ssfx_sss_quality.y, 1), 12));
        xr_sprintf(c_ssfx_sss_omni_quality, "%d", sss_omni_quality);
        defines[def_it].Name = "SSFX_SSS_OMNI_QUALITY";
        defines[def_it].Definition = c_ssfx_sss_omni_quality;
        def_it++;
        sh_name[len] = '0' + char(sss_omni_quality / 10);
        ++len;
        sh_name[len] = '0' + char(sss_omni_quality % 10);
        ++len;

        // SSFX_BEEFS_NVG is deliberately never defined here. Monolith has no such switch: the
        // Beefs NVGs patch defines it in its own check_screenspace_NVG.h, exactly like every other
        // SSFX module switch. The patch is not part of this port, so the #ifdef SSFX_BEEFS_NVG
        // blocks in combine_1 / combine_2 / pp_blur simply never compile.

        // The pseudo-PBR module's two compiled-in switches ( pbr_settings.h: USE_BURLEY_DIFFUSE,
        // USE_GGX_SPECULAR ), from ssfx_es_burley / ssfx_es_ggx. One char each in the key, so the
        // two choices never share a cached shader. Shaders are compiled when they are created,
        // so a change shows after a restart.
        c_ssfx_es_burley[0] = ps_ssfx_es_burley ? '1' : '0';
        c_ssfx_es_burley[1] = 0;
        defines[def_it].Name = "SSFX_ES_BURLEY";
        defines[def_it].Definition = c_ssfx_es_burley;
        def_it++;
        sh_name[len] = c_ssfx_es_burley[0];
        ++len;

        c_ssfx_es_ggx[0] = ps_ssfx_es_ggx ? '1' : '0';
        c_ssfx_es_ggx[1] = 0;
        defines[def_it].Name = "SSFX_ES_GGX";
        defines[def_it].Definition = c_ssfx_es_ggx;
        def_it++;
        sh_name[len] = c_ssfx_es_ggx[0];
        ++len;

        defines[def_it].Name = "SSFX_MODEXE";
        defines[def_it].Definition = "1";
        def_it++;
        sh_name[len] = '1';
        ++len;
    }

    sh_name[len] = 0;

    // finish
    defines[def_it].Name = 0;
    defines[def_it].Definition = 0;
    def_it++;

    //
    if (0 == xr_strcmp(pFunctionName, "main")) {
        if ('v' == pTarget[0]) {
            if (HW.FeatureLevel == D3D_FEATURE_LEVEL_10_0)
                pTarget = "vs_4_0";
            else if (HW.FeatureLevel == D3D_FEATURE_LEVEL_10_1)
                pTarget = "vs_4_1";
            else if (HW.FeatureLevel == D3D_FEATURE_LEVEL_11_0)
                pTarget = "vs_5_0";
        } else if ('p' == pTarget[0]) {
            if (HW.FeatureLevel == D3D_FEATURE_LEVEL_10_0)
                pTarget = "ps_4_0";
            else if (HW.FeatureLevel == D3D_FEATURE_LEVEL_10_1)
                pTarget = "ps_4_1";
            else if (HW.FeatureLevel == D3D_FEATURE_LEVEL_11_0)
                pTarget = "ps_5_0";
        } else if ('g' == pTarget[0]) {
            if (HW.FeatureLevel == D3D_FEATURE_LEVEL_10_0)
                pTarget = "gs_4_0";
            else if (HW.FeatureLevel == D3D_FEATURE_LEVEL_10_1)
                pTarget = "gs_4_1";
            else if (HW.FeatureLevel == D3D_FEATURE_LEVEL_11_0)
                pTarget = "gs_5_0";
        } else if ('c' == pTarget[0]) {
            if (HW.FeatureLevel == D3D_FEATURE_LEVEL_11_0)
                pTarget = "cs_5_0";
        }
    }

    HRESULT _result = E_FAIL;
    // DX10 appends skinning/MSAA indices (e.g. model_scope_lense_0).
    // Both stages must be refreshed when their source or vertex layout changes.
    const LPCSTR lens_shader_name = "model_scope_lense";
    const u32 lens_shader_name_len = xr_strlen(lens_shader_name);
    const bool scope_lens_shader = ('p' == pTarget[0] || 'v' == pTarget[0]) &&
        0 == strncmp(name, lens_shader_name, lens_shader_name_len) &&
        (name[lens_shader_name_len] == 0 ||
         (name[lens_shader_name_len] == '_' &&
          name[lens_shader_name_len + 1] >= '0' && name[lens_shader_name_len + 1] <= '7' &&
          name[lens_shader_name_len + 2] == 0));
    bool loaded_from_cache = false;
    double build_compile_ms = -1.0; // item 9 stage B: the time inside D3DCompile

    string_path folder_name, folder;
    xr_strcpy(folder, "r3\\objects\\r4\\");
    xr_strcat(folder, name);
    xr_strcat(folder, ".");

    char extension[3];
    strncpy_s(extension, pTarget, 2);
    xr_strcat(folder, extension);

    FS.update_path(folder_name, "$game_shaders$", folder);
    xr_strcat(folder_name, "\\");

    m_file_set.clear();
    FS.file_list(m_file_set, folder_name, FS_ListFiles | FS_RootOnly, "*");

    string_path temp_file_name, file_name;
    // item 9 stage E: only the generated cache ( userdata ) keeps the source CRC; match_shader_id
    // never finds a shipped shader ( its #if 1 ), so this is always the generated cache
    bool const generated_cache = !match_shader_id(name, sh_name, m_file_set, temp_file_name);
    if (generated_cache) {
        string_path file;
        xr_strcpy(file, "shaders_cache\\r4\\");
        xr_strcat(file, name);
        xr_strcat(file, ".");
        xr_strcat(file, extension);
        xr_strcat(file, "\\");
        xr_strcat(file, sh_name);
        // The lens shaders are updated alongside gameplay features. Their old
        // cached bytecode can be valid while ignoring new scope_lens_state modes.
        // Keep its cache key tied to the source without invalidating other shaders.
        if (scope_lens_shader) {
            string16 source_crc;
            xr_sprintf(source_crc, "_%08x", crc32(pSrcData, SrcDataLen));
            xr_strcat(file, source_crc);
        }
        FS.update_path(file_name, "$app_data_root$", file);
    } else {
        xr_strcpy(file_name, folder_name);
        xr_strcat(file_name, temp_file_name);
    }

    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the pre-build asks what this function would
    // do for a request ( shader_prebuild_begin above ): its defines, entry, target, flags and cache
    // file are copied out, and nothing is read, built or written.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - попереднє збирання питає, що ця функція
    // зробила б для запиту ( shader_prebuild_begin вище ): копіюються її макроси, точка входу,
    // ціль, прапорці та файл кешу, і нічого не читається, не збирається й не записується.
    if (shader_capture) {
        shader_capture->defines.clear();
        for (const D3D_SHADER_MACRO* d = defines; d->Name; ++d) {
            shader_prebuild::define copy;
            copy.name = d->Name;
            copy.null_value = !d->Definition;
            if (d->Definition)
                copy.value = d->Definition;
            shader_capture->defines.push_back(copy);
        }
        shader_capture->key = sh_name;
        shader_capture->entry = pFunctionName;
        shader_capture->target = pTarget;
        shader_capture->flags = Flags;
        shader_capture->link = file_name;
        shader_capture->generated_cache = generated_cache;
        shader_capture->scope_lens = scope_lens_shader;
        return S_FALSE;
    }

    // item 9 stage E: a generated cache file is [ source CRC ][ code CRC ][ code ], as the donor's.
    // A file of the old layout [ code CRC ][ code ] fails the source test and is built once again.
    u32 const source_crc = generated_cache ? shader_source_crc(pSrcData, SrcDataLen) : 0;
    // Edited by Ivan Danko, 2026-11-14: stage E point 3 - the generated cache file is now a link to
    // the code by the shader's text ( shader_text_hash above ). A link that matches the source and
    // the compiler gives the text hash without preprocessing; the code is read by it below. A file
    // of the stage E layout is still read, and its code is kept by its text as well.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - згенерований файл кешу тепер посилання на
    // код за текстом шейдера ( shader_text_hash вище ). Посилання, що збігається з джерелом і
    // компілятором, дає хеш тексту без препроцесування; код за ним читається нижче. Файл формату
    // етапу E і далі читається, а його код теж зберігається за текстом.
    u64 text_hash = 0;
    bool text_known = false;
    bool link_ok = false;
    string_path content_name = "";

    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - the shader built ahead on a worker thread
    // ( r4_shader_prebuild.h ), taken only when every input of the compile is the same: its code,
    // or its text hash when its code is in the cache already ( read by it below ). A request the
    // pre-build has not started yet is built here, as before.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - шейдер, зібраний наперед на робочому
    // потоці ( r4_shader_prebuild.h ), береться лише тоді, коли всі вхідні дані збирання ті самі:
    // його код або хеш його тексту, коли код уже є в кеші ( читається за ним нижче ). Запит, якого
    // попереднє збирання ще не почало, збирається тут, як і раніше.
    bool prebuilt = false;
    if (generated_cache && !scope_lens_shader) {
        shader_prebuild::result pre;
        if (shader_prebuild::take(extension, sh_name, name, pSrcData, SrcDataLen, defines,
                                  pFunctionName, pTarget, Flags, pre)) {
            text_hash = pre.hash;
            text_known = true;
            if (pre.code) {
                shader_content_name(content_name, name, extension, text_hash);
                if (!FS.exist(content_name))
                    shader_content_write(content_name, text_hash, crc32(pre.code, pre.size),
                                         pre.code, pre.size);
                _result = create_shader(pTarget, (DWORD const*)pre.code, pre.size, file_name,
                                        result, o.disasm);
                prebuilt = SUCCEEDED(_result);
            }
        }
    }

    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - not when the pre-build gave the text hash.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - не тоді, коли хеш тексту дало попереднє
    // збирання.
    if (FAILED(_result) && !text_known && FS.exist(file_name)) {
        IReader* file = FS.r_open(file_name);
        if (generated_cache) {
            if (file->length() == shader_link_size) {
                u32 const saved_source_crc = file->r_u32();
                u32 const tag = file->r_u32();
                u64 const saved_text_hash = file->r_u64();
                u64 const saved_compiler = file->r_u64();
                if (tag == shader_link_tag) {
                    if (saved_source_crc == source_crc && saved_compiler == shader_compiler_id()) {
                        text_hash = saved_text_hash;
                        text_known = link_ok = true;
                    } else if (saved_source_crc != source_crc)
                        Msg("~ Shader cache source CRC mismatch for '%s.%s': cached=0x%08x "
                            "current=0x%08x, checking the text",
                            name, extension, saved_source_crc, source_crc);
                }
            } else if (file->length() > 8) {
                u32 const saved_source_crc = file->r_u32();
                if (saved_source_crc == source_crc) {
                    u32 const crc = file->r_u32();
                    u32 const real_crc = crc32(file->pointer(), file->elapsed());
                    if (real_crc == crc) {
                        _result = create_shader(pTarget, (DWORD*)file->pointer(), file->elapsed(),
                                                file_name, result, o.disasm);
                        loaded_from_cache = SUCCEEDED(_result);
                        // the code of a stage E file is kept by its text too ( the link replaces
                        // this file below )
                        // код файлу етапу E теж зберігається за текстом ( посилання замінить цей
                        // файл нижче )
                        if (loaded_from_cache &&
                            shader_text_hash(pSrcData, SrcDataLen, defines, pFunctionName, pTarget,
                                             Flags, text_hash)) {
                            text_known = true;
                            shader_content_name(content_name, name, extension, text_hash);
                            if (!FS.exist(content_name))
                                shader_content_write(content_name, text_hash, crc,
                                                     file->pointer(), file->elapsed());
                        }
                    }
                } else
                    Msg("~ Shader cache source CRC mismatch for '%s.%s': cached=0x%08x "
                        "current=0x%08x, checking the text",
                        name, extension, saved_source_crc, source_crc);
            }
        } else if (file->length() > 4) {
            u32 crc = 0;
            crc = file->r_u32();

            u32 const real_crc = crc32(file->pointer(), file->elapsed());

            if (real_crc == crc) {
                _result = create_shader(pTarget, (DWORD*)file->pointer(), file->elapsed(),
                                        file_name, result, o.disasm);
                loaded_from_cache = SUCCEEDED(_result);
            }
        }
        file->close();
    }

    // Edited by Ivan Danko, 2026-11-14: stage E point 3 - the code by the shader's text: after a
    // settings change only a shader whose text changed is compiled below.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - код за текстом шейдера: після зміни
    // налаштувань нижче збирається лише шейдер, текст якого змінився.
    if (generated_cache && FAILED(_result)) {
        if (!text_known)
            text_known = shader_text_hash(pSrcData, SrcDataLen, defines, pFunctionName, pTarget,
                                          Flags, text_hash);
        if (text_known) {
            shader_content_name(content_name, name, extension, text_hash);
            if (FS.exist(content_name)) {
                IReader* content = FS.r_open(content_name);
                if (content) {
                    if (content->length() > 16 && content->r_u32() == shader_content_tag &&
                        content->r_u64() == text_hash) {
                        u32 const crc = content->r_u32();
                        if (crc32(content->pointer(), content->elapsed()) == crc) {
                            _result = create_shader(pTarget, (DWORD*)content->pointer(),
                                                    content->elapsed(), file_name, result,
                                                    o.disasm);
                            loaded_from_cache = SUCCEEDED(_result);
                            if (loaded_from_cache && !link_ok)
                                shader_build_note_by_text();
                        }
                    }
                    content->close();
                }
            }
        }
    }

    if (FAILED(_result)) {
        includer Includer;
        LPD3DBLOB pShaderBuf = NULL;
        LPD3DBLOB pErrorBuf = NULL;
        // item 9 stage B: the shader build measurement
        const shader_build_clock::time_point compile_start = shader_build_clock::now();
        // item 9 stage E: d3dcompiler_47 when it is there ( shader_compiler )
        _result = shader_compiler()(pSrcData, SrcDataLen,
                             "", // NULL, //LPCSTR pFileName,	//	NVPerfHUD bug workaround.
                             defines, &Includer, pFunctionName, pTarget, Flags, 0, &pShaderBuf,
                             &pErrorBuf);
        build_compile_ms = shader_build_ms(compile_start); // item 9 stage B

        if (SUCCEEDED(_result)) {
            // boost::crc_32_type		processor;
            // processor.process_block	( pShaderBuf->GetBufferPointer(),
            // ((char*)pShaderBuf->GetBufferPointer()) + pShaderBuf->GetBufferSize() );
            u32 const crc = crc32(pShaderBuf->GetBufferPointer(), pShaderBuf->GetBufferSize());

            // Edited by Ivan Danko, 2026-11-14: stage E point 3 - the code goes into the file named
            // by its text ( the link to it is written below ); without a text hash, as before.
            // Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - код іде у файл з назвою за його
            // текстом ( посилання на нього записується нижче ); без хешу тексту - як і раніше.
            if (generated_cache && text_known)
                shader_content_write(content_name, text_hash, crc, pShaderBuf->GetBufferPointer(),
                                     (u32)pShaderBuf->GetBufferSize());
            else {
                IWriter* file = FS.w_open(file_name);
                if (generated_cache) // item 9 stage E: the source CRC first
                    file->w_u32(source_crc);
                file->w_u32(crc);
                file->w(pShaderBuf->GetBufferPointer(), (u32)pShaderBuf->GetBufferSize());
                FS.w_close(file);
            }

            _result = create_shader(pTarget, (DWORD*)pShaderBuf->GetBufferPointer(),
                                    (u32)pShaderBuf->GetBufferSize(), file_name, result, o.disasm);
        } else {
            //			Msg						( "! shader compilation failed"
            //);
            Log("! ", file_name);
            if (pErrorBuf)
                Log("! error: ", (LPCSTR)pErrorBuf->GetBufferPointer());
            else
                Msg("Can't compile shader hr=0x%08x", _result);
        }
        // item 9 stage E: the compiler's buffers go back here; the original engine kept them until
        // the game closed. Nothing needs them any more: the code is in the cache file and in the
        // shader ( create_shader copies it, as for the cache path above, whose buffer file->close()
        // frees right after ), the error text is in the log.
        _RELEASE(pShaderBuf);
        _RELEASE(pErrorBuf);
    }

    // Edited by Ivan Danko, 2026-11-14: stage E point 3 - the link file ( named by the settings key )
    // points to the code by its text; written when it was missing, stale or of the old layout.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 3 - файл-посилання ( назва за ключем
    // налаштувань ) вказує на код за текстом; записується, коли його не було, коли він застарів
    // або мав старий формат.
    if (generated_cache && text_known && !link_ok && SUCCEEDED(_result))
        shader_link_write(file_name, source_crc, text_hash);

    if (scope_lens_shader && SUCCEEDED(_result))
        Msg("* ScopeLens%s: %s source_crc=%08x file=%s", pTarget[0] == 'v' ? "VS" : "PS",
            loaded_from_cache ? "cached" : "compiled", crc32(pSrcData, SrcDataLen), file_name);

    // item 9 stage B: the shader build measurement
    // Edited by Ivan Danko, 2026-11-14: stage E point 4 - a pre-built shader counts on its own line.
    // Змінено (Ivan Danko, 2026-11-14): етап E пункт 4 - попередньо зібраний шейдер рахується
    // окремим рядком.
    if (prebuilt)
        shader_build_note_prebuilt(shader_build_ms(build_start));
    else
        shader_build_note(name, pTarget, loaded_from_cache, SUCCEEDED(_result), build_compile_ms,
                          shader_build_ms(build_start));

    return _result;
}

static inline bool match_shader(LPCSTR const debug_shader_id, LPCSTR const full_shader_id,
                                LPCSTR const mask, size_t const mask_length) {
    u32 const full_shader_id_length = xr_strlen(full_shader_id);
    R_ASSERT2(
        full_shader_id_length == mask_length,
        make_string("bad cache for shader %s, [%s], [%s]", debug_shader_id, mask, full_shader_id));
    char const* i = full_shader_id;
    char const* const e = full_shader_id + full_shader_id_length;
    char const* j = mask;
    for (; i != e; ++i, ++j) {
        if (*i == *j)
            continue;

        if (*j == '_')
            continue;

        return false;
    }

    return true;
}

static inline bool match_shader_id(LPCSTR const debug_shader_id, LPCSTR const full_shader_id,
                                   FS_FileSet const& file_set, string_path& result) {
#if 1
	strcpy_s					( result, "" );
	return						false;
#else // #if 1
#ifdef DEBUG
    LPCSTR temp = "";
    bool found = false;
    FS_FileSet::const_iterator i = file_set.begin();
    FS_FileSet::const_iterator const e = file_set.end();
    for (; i != e; ++i) {
        if (match_shader(debug_shader_id, full_shader_id, (*i).name.c_str(), (*i).name.size())) {
            VERIFY(!found);
            found = true;
            temp = (*i).name.c_str();
        }
    }

    xr_strcpy(result, temp);
    return found;
#else  // #ifdef DEBUG
    FS_FileSet::const_iterator i = file_set.begin();
    FS_FileSet::const_iterator const e = file_set.end();
    for (; i != e; ++i) {
        if (match_shader(debug_shader_id, full_shader_id, (*i).name.c_str(), (*i).name.size())) {
            xr_strcpy(result, (*i).name.c_str());
            return true;
        }
    }

    return false;
#endif // #ifdef DEBUG
#endif // #if 1
}
