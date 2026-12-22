#include "stdafx.h"
#pragma hdrstop

#include "xrRender_console.h"
#include "dxRenderDeviceRender.h"

u32 ps_Preset = 2;
xr_token qpreset_token[] = { { "Minimum", 0 }, { "Low", 1 },     { "Default", 2 },
                             { "High", 3 },    { "Extreme", 4 }, { 0, 0 } };

// NOT STOCK: starts switched off ( stock value 2, hdao ). The standard settings of this build
// keep the stock ambient occlusion off, because the Screen Space Shaders set brings its own. A
// profile whose user.ltx already holds r2_ssao_mode is not affected.
u32 ps_r_ssao_mode = 0;
xr_token qssao_mode_token[] = {
    { "disabled", 0 }, { "default", 1 }, { "hdao", 2 }, { "hbao", 3 }, { 0, 0 }
};

u32 ps_r_sun_shafts = 2;
xr_token qsun_shafts_token[] = {
    { "st_opt_off", 0 }, { "st_opt_low", 1 }, { "st_opt_medium", 2 }, { "st_opt_high", 3 }, { 0, 0 }
};

// Monolith xrRender_console.cpp:36-43, table and default both. screen_space is the donor's own
// default and the OGSE phase that draws it is installed now
// ( r4_rendertarget_phase_sunshafts.cpp ), so there is nothing left to hold it back.
//   r2_sunshafts_mode off           - no sun shafts at all
//   r2_sunshafts_mode volumetric    - the shafts this engine drew before, accum_direct_volumetric
//   r2_sunshafts_mode screen_space  - the OGSE screen-space ones ( default, as in Monolith )
//   r2_sunshafts_mode combined      - both
u32 ps_sunshafts_mode = R2SS_SCREEN_SPACE;
xr_token sunshafts_mode_token[] = {
    { "off", 0 }, { "volumetric", 1 }, { "screen_space", 2 }, { "combined", 3 }, { 0, 0 }
};

float ps_r2_ss_sunshafts_length = 1.f;
float ps_r2_ss_sunshafts_radius = 1.f;

// NOT STOCK: starts switched off ( stock value 3, high ), for the same reason as ps_r_ssao_mode.
u32 ps_r_ssao = 0;
xr_token qssao_token[] = { { "st_opt_off", 0 },
                           { "st_opt_low", 1 },
                           { "st_opt_medium", 2 },
                           { "st_opt_high", 3 },
#if defined(USE_DX10) || defined(USE_DX11)
                           { "st_opt_ultra", 4 },
#endif
                           { 0, 0 } };

u32 ps_r_sun_quality = 1; //	=	0;
xr_token qsun_quality_token[] = { { "st_opt_low", 0 },
                                  { "st_opt_medium", 1 },
                                  { "st_opt_high", 2 },
#if defined(USE_DX10) || defined(USE_DX11)
                                  { "st_opt_ultra", 3 },
                                  { "st_opt_extreme", 4 },
#endif //	USE_DX10
                                  { 0, 0 } };

u32 ps_r3_msaa = 0; //	=	0;
xr_token qmsaa_token[] = { { "st_opt_off", 0 },
                           { "2x", 1 },
                           { "4x", 2 },
                           //	{ "8x",							3
                           //},
                           { 0, 0 } };

u32 ps_r3_msaa_atest = 0; //	=	0;
xr_token qmsaa__atest_token[] = { { "st_opt_off", 0 },
                                  { "st_opt_atest_msaa_dx10_0", 1 },
                                  { "st_opt_atest_msaa_dx10_1", 2 },
                                  { 0, 0 } };

u32 ps_r3_minmax_sm = 3; //	=	0;
xr_token qminmax_sm_token[] = {
    { "off", 0 }, { "on", 1 }, { "auto", 2 }, { "autodetect", 3 }, { 0, 0 }
};

//	“Off”
//	“DX10.0 style [Standard]”
//	“DX10.1 style [Higher quality]”

// Common
extern int psSkeletonUpdate;
extern float r__dtex_range;

// int		ps_r__Supersample			= 1		;
int ps_r__LightSleepFrames = 10;

float ps_r__Detail_l_ambient = 0.9f;
float ps_r__Detail_l_aniso = 0.25f;
float ps_r__Detail_density = 0.3f;
// Screen Space Shaders. Grass height, Monolith xrRender_console.cpp:500 ( ps_current_detail_height ).
// Call of Pripyat has no such variable at all. The donor keeps two of them and only
// ps_current_detail_height is ever read by the decompressor, so that is the one ported here.
float ps_r__Detail_height = 1.0f;
// Screen Space Shaders. Grass draw distance in metres, read in DetailManager.cpp::UpdateVisibleM.
// The grass cache is sized at compile time ( dm_size in DetailManager.h, 152 m ), so this only
// shortens the radius the cache already holds and is clamped to dm_fade there. Starts at the full
// radius, because stock Call of Pripyat's 48 m is what made grass look like it ended in front of
// the actor.
float ps_r__Detail_radius = 152.0f;
float ps_r__Detail_rainbow_hemi = 0.75f;
#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-06: FPS plan step 8c "far grass thinning" ( our own culling design; the idea of
// Pixar's "Stochastic Simplification of Aggregate Detail", 2007: far elements are dropped at random and the kept
// ones are adjusted to keep the overall look ). Read in DetailManager.cpp::UpdateVisibleM.
// r__detail_far_start: the distance in metres where the thinning starts. r__detail_far_density: the share of the
// blades kept at the edge of the grass radius ( 1 = no thinning, the grass as before ). r__detail_far_comp: how
// much the kept far blades grow in width to cover the gaps ( 0 = not at all, 1 = the whole covered area kept );
// their height stays.
// Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS "проріджування далекої трави" ( наша власна система
// відсікання; ідея статті Pixar "Stochastic Simplification of Aggregate Detail", 2007: далекі елементи зникають
// випадково, а ті, що лишилися, підлаштовуються, щоб загальний вигляд не змінився ). Читається в
// DetailManager.cpp::UpdateVisibleM. r__detail_far_start: відстань у метрах, де починається проріджування.
// r__detail_far_density: частка травинок, що лишається на краю радіуса трави ( 1 = без проріджування, трава як
// раніше ). r__detail_far_comp: наскільки далекі травинки, що лишилися, ширшають, щоб закрити проміжки ( 0 = ніяк,
// 1 = уся площа покриття зберігається ); їхня висота не змінюється.
float ps_r__detail_far_start = 40.0f;
float ps_r__detail_far_density = 0.3f;
float ps_r__detail_far_comp = 1.0f;
// Written by Ivan Danko, 2026-12-06: FPS plan step 8b "grass in the shadow passes" ( our own culling design ). Read in
// DetailManager.cpp::UpdateVisibleM. 1 = a shadow pass ( a sun cascade, a lamp ) takes only the grass lists that can
// reach its shadow; 0 = every list of the main view, as before.
// Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS "трава в проходах тіней" ( наша власна система відсікання ).
// Читається в DetailManager.cpp::UpdateVisibleM. 1 = прохід тіні ( каскад сонця, лампа ) бере лише списки трави, що
// можуть потрапити в його тінь; 0 = усі списки основного виду, як раніше.
int ps_r__detail_shadow_cull = 1;
// Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" ( our own design;
// xrRenderPC_R4\r4_grass_gpu.cpp ). r__grass_gpu: 1 = the blades of the grass cache live in GPU memory, compute
// shaders cut them for every pass ( the main view, the 3D scope lens, the sun cascades, the lamps ) with the formulas
// of the old code, and the grass is drawn with indirect draws; 0 = the old way. It is read at the level load: 0 there
// keeps the old way until the next level load; after a load with 1 both values work at once. r__grass_gpu_hiz: 1 = the
// main view also drops the slots hidden by the depth of this very frame ( a Hi-Z pyramid ); 0 = only the views and the
// grass radius.
// Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" ( наша власна система;
// xrRenderPC_R4\r4_grass_gpu.cpp ). r__grass_gpu: 1 = травинки кешу трави живуть у пам'яті GPU, обчислювальні
// шейдери відсікають їх для кожного проходу ( основний вид, лінза 3D-прицілу, каскади сонця, лампи ) за формулами
// старого коду, а трава малюється непрямими викликами; 0 = старий шлях. Читається під час завантаження рівня: 0 там
// лишає старий шлях до наступного завантаження; після завантаження з 1 обидва значення діють одразу.
// r__grass_gpu_hiz: 1 = основний вид ще відкидає комірки, затулені глибиною саме цього кадру ( піраміда Hi-Z );
// 0 = лише види й радіус трави.
int ps_r__grass_gpu = 1;
int ps_r__grass_gpu_hiz = 1;
// Written by Ivan Danko, 2026-12-08: a measurement switch for the main view's grass draws ( r4_grass_gpu.cpp gpu_Dump;
// not saved, CCC_GrassGpuProbe below ): 0 = the normal draws; 1 = the draws with the shadow twins = the depth and the
// alpha test only, no colour ( the cost of a depth pre-pass ); 2 = the draws with a scissor of 1 x 1 pixel = no pixels
// ( the cost of the geometry only ). With 1 or 2 the grass looks wrong: only for a test run.
// Створено (Ivan Danko, 2026-12-08): перемикач заміру для малювання трави основного виду ( r4_grass_gpu.cpp gpu_Dump;
// не зберігається, CCC_GrassGpuProbe нижче ): 0 = звичайне малювання; 1 = малювання тіньовими двійниками = лише
// глибина й альфа-тест, без кольору ( ціна попереднього проходу глибини ); 2 = малювання з ножицями 1 x 1 піксель =
// без пікселів ( ціна лише геометрії ). З 1 або 2 трава виглядає неправильно: лише для тестового прогону.
// Edited by Ivan Danko, 2026-12-08: 3 = the draws with the depth test off ( r4_grass_gpu.cpp gpu_Dump ): every
// fragment of the grass runs the pixel shader - their count against "0" shows how many fragments the depth test
// throws away now ( the room for a near-to-far order ). The grass and the light look wrong with 3: only for a test run.
// Змінено (Ivan Danko, 2026-12-08): 3 = малювання без тесту глибини ( r4_grass_gpu.cpp gpu_Dump ): кожен фрагмент
// трави запускає піксельний шейдер - їх число проти "0" показує, скільки фрагментів тест глибини відкидає зараз
// ( запас для порядку від ближніх до дальніх ). З 3 трава й світло виглядають неправильно: лише для тестового прогону.
int ps_r__grass_gpu_probe = 0;
#endif

// Screen Space Shaders. The second word of render flags, declared in xrEngine/defines.h and
// defined here exactly as the donor does it - Monolith xrRender_console.cpp:481. Every bit starts
// clear, so nothing changes until a command or the settings menu sets one.
Flags32 psDeviceFlags2 = { 0 };

float ps_r__Tree_w_rot = 10.0f;
float ps_r__Tree_w_speed = 1.00f;
float ps_r__Tree_w_amp = 0.005f;
Fvector ps_r__Tree_Wave = { .1f, .01f, .11f };
float ps_r__Tree_SBC = 1.5f; // scale bias correct

float ps_r__WallmarkTTL = 50.f;
float ps_r__WallmarkSHIFT = 0.0001f;
float ps_r__WallmarkSHIFT_V = 0.0001f;

float ps_r__GLOD_ssa_start = 256.f;
float ps_r__GLOD_ssa_end = 64.f;
float ps_r__LOD = 0.75f;
//. float		ps_r__LOD_Power				=  1.5f	;
float ps_r__ssaDISCARD = 3.5f;  // RO
float ps_r__ssaDONTSORT = 32.f; // RO
float ps_r__ssaHZBvsTEX = 96.f; // RO

int ps_r__tf_Anisotropic = 8;

// R1
float ps_r1_ssaLOD_A = 64.f;
float ps_r1_ssaLOD_B = 48.f;
float ps_r1_tf_Mipbias = 0.0f;
Flags32 ps_r1_flags = { R1FLAG_DLIGHTS }; // r1-only
float ps_r1_lmodel_lerp = 0.1f;
float ps_r1_dlights_clip = 40.f;
float ps_r1_pps_u = 0.f;
float ps_r1_pps_v = 0.f;

// R1-specific
int ps_r1_GlowsPerFrame = 16;     // r1-only
float ps_r1_fog_luminance = 1.1f; // r1-only
int ps_r1_SoftwareSkinning = 0;   // r1-only

// R2
float ps_r2_ssaLOD_A = 64.f;
float ps_r2_ssaLOD_B = 48.f;
float ps_r2_tf_Mipbias = 0.0f;

// R2-specific
Flags32 ps_r2_ls_flags = { R2FLAG_SUN
                           //| R2FLAG_SUN_IGNORE_PORTALS
                           | R2FLAG_EXP_DONT_TEST_UNSHADOWED | R2FLAG_USE_NVSTENCIL |
                           R2FLAG_EXP_SPLIT_SCENE | R2FLAG_EXP_MT_CALC | R3FLAG_DYN_WET_SURF |
                           R3FLAG_VOLUMETRIC_SMOKE
                           //| R3FLAG_MSAA
                           //| R3FLAG_MSAA_OPT
                           | R3FLAG_GBUFFER_OPT | R2FLAG_DETAIL_BUMP | R2FLAG_DOF |
                           R2FLAG_SOFT_PARTICLES | R2FLAG_SOFT_WATER | R2FLAG_STEEP_PARALLAX |
                           R2FLAG_SUN_FOCUS | R2FLAG_SUN_TSM | R2FLAG_TONEMAP |
                           R2FLAG_VOLUMETRIC_LIGHTS }; // r2-only

// NOT STOCK: tessellation starts switched off ( stock has R2FLAGEXT_ENABLE_TESSELLATION in this
// list ), the same standard settings as the ambient occlusion above. A profile whose user.ltx
// already holds r4_enable_tessellation is not affected.
Flags32 ps_r2_ls_flags_ext = {
    /*R2FLAGEXT_SSAO_OPT_DATA |*/ R2FLAGEXT_SSAO_HALF_DATA /*| R2FLAGEXT_ENABLE_TESSELLATION*/
};

float ps_r2_df_parallax_h = 0.02f;
float ps_r2_df_parallax_range = 75.f;
float ps_r2_tonemap_middlegray = 1.f;        // r2-only
float ps_r2_tonemap_adaptation = 1.f;        // r2-only
float ps_r2_tonemap_low_lum = 0.0001f;       // r2-only
float ps_r2_tonemap_amount = 0.7f;           // r2-only
float ps_r2_ls_bloom_kernel_g = 3.f;         // r2-only
float ps_r2_ls_bloom_kernel_b = .7f;         // r2-only
float ps_r2_ls_bloom_speed = 100.f;          // r2-only
float ps_r2_ls_bloom_kernel_scale = .7f;     // r2-only	// gauss
float ps_r2_ls_dsm_kernel = .7f;             // r2-only
float ps_r2_ls_psm_kernel = .7f;             // r2-only
float ps_r2_ls_ssm_kernel = .7f;             // r2-only
float ps_r2_ls_bloom_threshold = .00001f;    // r2-only
Fvector ps_r2_aa_barier = { .8f, .1f, 0 };   // r2-only
Fvector ps_r2_aa_weight = { .25f, .25f, 0 }; // r2-only
float ps_r2_aa_kernel = .5f;                 // r2-only
float ps_r2_mblur = .0f;                     // .5f
int ps_r2_GI_depth = 1;                      // 1..5
int ps_r2_GI_photons = 16;                   // 8..64
float ps_r2_GI_clip = EPS_L;                 // EPS
float ps_r2_GI_refl = .9f;                   // .9f
float ps_r2_ls_depth_scale = 1.00001f;       // 1.00001f
float ps_r2_ls_depth_bias = -0.0003f;        // -0.0001f
float ps_r2_ls_squality = 1.0f;              // 1.00f
float ps_r2_sun_tsm_projection = 0.3f;       // 0.18f
float ps_r2_sun_tsm_bias = -0.01f;           //
float ps_r2_sun_near = 20.f;                 // 12.0f

extern float OLES_SUN_LIMIT_27_01_07; //	actually sun_far

float ps_r2_sun_near_border = 0.75f;        // 1.0f
float ps_r2_sun_depth_far_scale = 1.00000f; // 1.00001f
float ps_r2_sun_depth_far_bias = -0.00002f; // -0.0000f
float ps_r2_sun_depth_near_scale = 1.0000f; // 1.00001f
float ps_r2_sun_depth_near_bias = 0.00001f; // -0.00005f
float ps_r2_sun_lumscale = 1.0f;            // 1.0f
float ps_r2_sun_lumscale_hemi = 1.0f;       // 1.0f
float ps_r2_sun_lumscale_amb = 1.0f;
float ps_r2_gmaterial = 2.2f; //
float ps_r2_zfill = 0.25f;    // .1f

float ps_r2_dhemi_sky_scale = 0.08f; // 1.5f
float ps_r2_dhemi_light_scale = 0.2f;
float ps_r2_dhemi_light_flow = 0.1f;
int ps_r2_dhemi_count = 5; // 5
int ps_r2_wait_sleep = 0;

float ps_r2_lt_smooth = 1.f;    // 1.f
float ps_r2_slight_fade = 0.5f; // 1.f

//	x - min (0), y - focus (1.4), z - max (100)
Fvector3 ps_r2_dof = Fvector3().set(-1.25f, 1.4f, 600.f);
float ps_r2_dof_sky = 30;           //	distance to sky
float ps_r2_dof_kernel_size = 5.0f; //	7.0f

float ps_r3_dyn_wet_surf_near = 10.f; // 10.0f
float ps_r3_dyn_wet_surf_far = 30.f;  // 30.0f
int ps_r3_dyn_wet_surf_sm_res = 256;  // 256

float ps_r2_rain_drops_intensity = 0.00025f;
float ps_r2_rain_drops_speed = 1.25f;

Flags32 ps_r2_rain_drops_flags = { R2FLAG_RAIN_DROPS | R2FLAG_RAIN_DROPS_CONTROL };

//- Mad Max
float ps_r2_gloss_factor = 4.0f;
//- Mad Max

// Minimum-gloss floor for the legacy gloss method ( ssfx_gloss_method 0 ).
// Ported from Monolith xrRender_console.cpp:514.
float ps_r2_gloss_min = 0.0f;

// Screen Space Shaders
// The ps_ssfx_* variables are NOT defined here. Parts of them are read by xrEngine itself
// (Environment wind animation and wetness), and this file is compiled separately into every
// renderer DLL. They live in xrEngine/xr_ioc_cmd.cpp as ENGINE_API instead, so there is a single
// shared instance.

#ifndef _EDITOR
#include "xrEngine/xr_ioconsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrEngine/ssfx_console_vars.h"

#if defined(USE_DX10) || defined(USE_DX11)
#include "../xrRenderDX10/StateManager/dx10SamplerStateCache.h"
#endif //	USE_DX10

//-----------------------------------------------------------------------
class CCC_tf_Aniso : public CCC_Integer {
public:
    void apply() {
        if (0 == HW.pDevice)
            return;
        int val = *value;
        clamp(val, 1, 16);
#if defined(USE_DX10) || defined(USE_DX11)
        SSManager.SetMaxAnisotropy(val);
#else  //	USE_DX10
        for (u32 i = 0; i < HW.Caps.raster.dwStages; i++)
            CHK_DX(HW.pDevice->SetSamplerState(i, D3DSAMP_MAXANISOTROPY, val));
#endif //	USE_DX10
    }
    CCC_tf_Aniso(LPCSTR N, int* v) : CCC_Integer(N, v, 1, 16){};
    virtual void Execute(LPCSTR args) {
        CCC_Integer::Execute(args);
        apply();
    }
    virtual void Status(TStatus& S) {
        CCC_Integer::Status(S);
        apply();
    }
};
class CCC_tf_MipBias : public CCC_Float {
public:
    void apply() {
        if (0 == HW.pDevice)
            return;

#if defined(USE_DX10) || defined(USE_DX11)
//	TODO: DX10: Implement mip bias control
// VERIFY(!"apply not implmemented.");
#else  //	USE_DX10
        for (u32 i = 0; i < HW.Caps.raster.dwStages; i++)
            CHK_DX(HW.pDevice->SetSamplerState(i, D3DSAMP_MIPMAPLODBIAS, *((LPDWORD)value)));
#endif //	USE_DX10
    }

    CCC_tf_MipBias(LPCSTR N, float* v) : CCC_Float(N, v, -0.5f, +0.5f){};
    virtual void Execute(LPCSTR args) {
        CCC_Float::Execute(args);
        apply();
    }
    virtual void Status(TStatus& S) {
        CCC_Float::Status(S);
        apply();
    }
};
class CCC_R2GM : public CCC_Float {
public:
    CCC_R2GM(LPCSTR N, float* v) : CCC_Float(N, v, 0.f, 4.f) { *v = 0; };
    virtual void Execute(LPCSTR args) {
        if (0 == xr_strcmp(args, "on")) {
            ps_r2_ls_flags.set(R2FLAG_GLOBALMATERIAL, TRUE);
        } else if (0 == xr_strcmp(args, "off")) {
            ps_r2_ls_flags.set(R2FLAG_GLOBALMATERIAL, FALSE);
        } else {
            CCC_Float::Execute(args);
            if (ps_r2_ls_flags.test(R2FLAG_GLOBALMATERIAL)) {
                static LPCSTR name[4] = { "oren", "blin", "phong", "metal" };
                float mid = *value;
                int m0 = iFloor(mid) % 4;
                int m1 = (m0 + 1) % 4;
                float frc = mid - float(iFloor(mid));
                Msg("* material set to [%s]-[%s], with lerp of [%f]", name[m0], name[m1], frc);
            }
        }
    }
};
class CCC_Screenshot : public IConsole_Command {
public:
    CCC_Screenshot(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args) {
        string_path name;
        name[0] = 0;
        sscanf(args, "%s", name);
        LPCSTR image = xr_strlen(name) ? name : 0;
        ::Render->Screenshot(IRender_interface::SM_NORMAL, image);
    }
};

class CCC_RestoreQuadIBData : public IConsole_Command {
public:
    CCC_RestoreQuadIBData(LPCSTR N) : IConsole_Command(N){};
    virtual void Execute(LPCSTR args) { RCache.RestoreQuadIBData(); }
};

class CCC_ModelPoolStat : public IConsole_Command {
public:
    CCC_ModelPoolStat(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args) { RImplementation.Models->dump(); }
};

class CCC_SSAO_Mode : public CCC_Token {
public:
    CCC_SSAO_Mode(LPCSTR N, u32* V, xr_token* T) : CCC_Token(N, V, T){};

    virtual void Execute(LPCSTR args) {
        CCC_Token::Execute(args);

        switch (*value) {
        case 0: {
            ps_r_ssao = 0;
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
            break;
        }
        case 1: {
            if (ps_r_ssao == 0) {
                ps_r_ssao = 1;
            }
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HALF_DATA, 0);
            break;
        }
        case 2: {
            if (ps_r_ssao == 0) {
                ps_r_ssao = 1;
            }
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 0);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 1);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_OPT_DATA, 0);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HALF_DATA, 0);
            break;
        }
        case 3: {
            if (ps_r_ssao == 0) {
                ps_r_ssao = 1;
            }
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, 1);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, 0);
            ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_OPT_DATA, 1);
            break;
        }
        }
    }
};

//-----------------------------------------------------------------------
class CCC_Preset : public CCC_Token {
public:
    CCC_Preset(LPCSTR N, u32* V, xr_token* T) : CCC_Token(N, V, T){};

    virtual void Execute(LPCSTR args) {
        CCC_Token::Execute(args);
        string_path _cfg;
        string_path cmd;

        switch (*value) {
        case 0:
            xr_strcpy(_cfg, "rspec_minimum.ltx");
            break;
        case 1:
            xr_strcpy(_cfg, "rspec_low.ltx");
            break;
        case 2:
            xr_strcpy(_cfg, "rspec_default.ltx");
            break;
        case 3:
            xr_strcpy(_cfg, "rspec_high.ltx");
            break;
        case 4:
            xr_strcpy(_cfg, "rspec_extreme.ltx");
            break;
        }
        FS.update_path(_cfg, "$game_config$", _cfg);
        strconcat(sizeof(cmd), cmd, "cfg_load", " ", _cfg);
        Console->Execute(cmd);
    }
};

class CCC_memory_stats : public IConsole_Command {
protected:
public:
    CCC_memory_stats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };

    virtual void Execute(LPCSTR args) {
        u32 m_base = 0;
        u32 c_base = 0;
        u32 m_lmaps = 0;
        u32 c_lmaps = 0;

        dxRenderDeviceRender::Instance().ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

        Msg("memory usage  mb \t \t video    \t managed      \t system \n");

        float vb_video = (float)HW.stats_manager
                             .memory_usage_summary[enum_stats_buffer_type_vertex][D3DPOOL_DEFAULT] /
                         1024 / 1024;
        float vb_managed =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_vertex][D3DPOOL_MANAGED] /
            1024 / 1024;
        float vb_system =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_vertex][D3DPOOL_SYSTEMMEM] /
            1024 / 1024;
        Msg("vertex buffer      \t \t %f \t %f \t %f ", vb_video, vb_managed, vb_system);

        float ib_video = (float)HW.stats_manager
                             .memory_usage_summary[enum_stats_buffer_type_index][D3DPOOL_DEFAULT] /
                         1024 / 1024;
        float ib_managed =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_index][D3DPOOL_MANAGED] /
            1024 / 1024;
        float ib_system =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_index][D3DPOOL_SYSTEMMEM] /
            1024 / 1024;
        Msg("index buffer      \t \t %f \t %f \t %f ", ib_video, ib_managed, ib_system);

        float textures_managed = (float)(m_base + m_lmaps) / 1024 / 1024;
        Msg("textures          \t \t %f \t %f \t %f ", 0.f, textures_managed, 0.f);

        float rt_video =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_rtarget][D3DPOOL_DEFAULT] /
            1024 / 1024;
        float rt_managed =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_rtarget][D3DPOOL_MANAGED] /
            1024 / 1024;
        float rt_system =
            (float)HW.stats_manager
                .memory_usage_summary[enum_stats_buffer_type_rtarget][D3DPOOL_SYSTEMMEM] /
            1024 / 1024;
        Msg("R-Targets         \t \t %f \t %f \t %f ", rt_video, rt_managed, rt_system);

        Msg("\nTotal             \t \t %f \t %f \t %f ", vb_video + ib_video + rt_video,
            textures_managed + vb_managed + ib_managed + rt_managed,
            vb_system + ib_system + rt_system);
    }
};

#if RENDER == R_R4
// Item 9 stage B ( multithreading ): the shader build measurement into the log - how many shaders
// came from the cache, how many were compiled and how long it took ( xrRenderPC_R4\r4.cpp ).
void shader_build_stats_print();

class CCC_ShaderBuildStats : public IConsole_Command {
public:
    CCC_ShaderBuildStats(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(LPCSTR args) { shader_build_stats_print(); }
};

// Item 9 stage D ( multithreading ): textures on all cores at level load ( ResourceManager.cpp,
// CResourceManager::DeferredUpload ); 0 = one by one, as before.
int ps_r__mt_textures = 1;
// Edited by Ivan Danko, 2026-11-14: item 9 stage E point 4 ( multithreading ): the shaders built
// ahead on all cores at renderer start ( xrRenderPC_R4\r4_shader_prebuild.h ); 0 = only when the
// game asks for them, as before.
// Змінено (Ivan Danko, 2026-11-14): пункт 9 етап E пункт 4 ( багатопотоковість ): шейдери
// збираються наперед на всіх ядрах під час запуску рендера ( xrRenderPC_R4\r4_shader_prebuild.h );
// 0 = лише тоді, коли їх запитує гра, як і раніше.
int ps_r__shader_prebuild = 1;
// Written by Ivan Danko, 2026-11-15: FPS fix step 1 "do not draw what cannot be seen"
// ( xrRenderPC_R4\r4_R_render.cpp, r__dsgraph_build.cpp ). r__far_cull: far small objects are not
// drawn when their diameter on the screen ( measured on a 1080-pixel-high screen with the view's
// own zoom - the 3D scope lens has its own ) is under the limit: 0 = off, as before; 1 = soft
// ( objects 2 px, particles 3 px ); 2 = stronger ( 4 px / 6 px ). Characters and monsters, trees,
// LODs and glowing static meshes always stay. r__occlusion_ext: the frame's occlusion test ( HOM )
// also for the 3D scope lens view and for the transparent pass ( particles ); 0 = as before.
// Створено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS "не малювати те, чого не видно"
// ( xrRenderPC_R4\r4_R_render.cpp, r__dsgraph_build.cpp ). r__far_cull: дрібні далекі об'єкти не
// малюються, коли їхній діаметр на екрані ( міряється на екрані висотою 1080 пікселів зі
// збільшенням цього виду - лінза 3D-прицілу має своє ) менший за межу: 0 = вимкнено, як раніше;
// 1 = м'яко ( об'єкти 2 пікс., частинки 3 пікс. ); 2 = сильніше ( 4 / 6 пікс. ). Персонажі й
// монстри, дерева, LOD і статичні сітки, що світяться, лишаються завжди. r__occlusion_ext:
// перевірка перекриття кадру ( HOM ) також для виду лінзи 3D-прицілу і для проходу прозорого
// ( частинки ); 0 = як раніше.
// Edited by Ivan Danko, 2026-12-11: the default is 2 ( was 0 ). His order 2026-12-10 05:35: every new FPS function is
// on by default, also in a new or a deleted profile; the night plan 2026-12-11 step 2.4.
// Змінено (Ivan Danko, 2026-12-11): типове значення 2 ( було 0 ). Його наказ 2026-12-10 05:35: кожна нова функція FPS
// типово увімкнена, також у новому або видаленому профілі; крок 2.4 нічного плану 2026-12-11.
int ps_r__far_cull = 2;
int ps_r__occlusion_ext = 1;
// Written by Ivan Danko, 2026-12-06: the culling system, stage 1 ( xrRenderPC_R4\r4_R_render.cpp,
// r__dsgraph_build.cpp ). r__transparent_static: how the transparent pass finds the level's static meshes it draws
// ( glass, water, the distortion ): 1 = it walks only the branches of the static tree that hold such a mesh ( they
// are marked once per level ) - the same meshes through fewer nodes; 0 = the whole tree, as before; 2 = the whole
// tree, and "cpu_frame_stats 1" counts the meshes found in a branch without the mark ( must be 0 ).
// Створено (Ivan Danko, 2026-12-06): система відсікання, етап 1 ( xrRenderPC_R4\r4_R_render.cpp,
// r__dsgraph_build.cpp ). r__transparent_static: як прохід прозорого знаходить статичні сітки рівня, які він малює
// ( скло, вода, спотворення ): 1 = він обходить лише ті гілки статичного дерева, де є така сітка ( вони позначаються
// один раз на рівень ) - ті самі сітки через менше вузлів; 0 = усе дерево, як раніше; 2 = усе дерево, і
// "cpu_frame_stats 1" рахує сітки, знайдені в гілці без позначки ( має бути 0 ).
int ps_r__transparent_static = 1;
// Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( xrRenderPC_R4\r4.h, r4_R_render.cpp
// r4_os_static, r__dsgraph_build.cpp r4_os_walk ). r__one_search: the deferred pass's static walk of the main view
// ( and of the 3D scope lens view ): 0 = on the main thread, as before; 1 = the branches of the tree on the task
// workers, then the main thread inserts what they found in the old order ( the same picture ).
// r__one_search_depth: the level of the tree whose branches go to the workers ( 1 = the root's children ).
// Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( xrRenderPC_R4\r4.h, r4_R_render.cpp
// r4_os_static, r__dsgraph_build.cpp r4_os_walk ). r__one_search: статичний обхід відкладеного проходу основного
// виду ( і виду лінзи 3D-прицілу ): 0 = у головному потоці, як раніше; 1 = гілки дерева на робочих потоках,
// потім головний потік вставляє знайдене в старому порядку ( та сама картинка ). r__one_search_depth: рівень
// дерева, гілки якого йдуть на робочі потоки ( 1 = діти кореня ).
// Edited by Ivan Danko, 2026-12-11: the default is 1 ( was 0 ). His order 2026-12-10 05:35: every new FPS function is
// on by default, also in a new or a deleted profile; the night plan 2026-12-11 step 2.4.
// Змінено (Ivan Danko, 2026-12-11): типове значення 1 ( було 0 ). Його наказ 2026-12-10 05:35: кожна нова функція FPS
// типово увімкнена, також у новому або видаленому профілі; крок 2.4 нічного плану 2026-12-11.
int ps_r__one_search = 1;
int ps_r__one_search_depth = 3;
// Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - the depth cut of the lamps' volumetric light
// ( xrRenderPC_R4\r4_rendertarget_phase_ssfx.cpp ssfx_volumetric_depth_fill, r4_rendertarget_accum_spot.cpp
// accum_volumetric ). r__vol_depth_cut: 1 = a 1/8 depth buffer made from the scene depth drops, before the pixel
// shader, only the slice points that the shader itself adds as 0 ( behind the scene ) - the same picture; 0 = no
// depth buffer, as before; 2 = the test: only the dropped points are drawn, and the log line
// "* Volumetric cut test" must show 0 values that are not 0.
// Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - зріз глибиною об'ємного світла ламп
// ( xrRenderPC_R4\r4_rendertarget_phase_ssfx.cpp ssfx_volumetric_depth_fill, r4_rendertarget_accum_spot.cpp
// accum_volumetric ). r__vol_depth_cut: 1 = буфер глибини 1/8 з глибини сцени відкидає до піксельного шейдера
// лише точки зрізів, які шейдер сам додає як 0 ( за сценою ) - та сама картинка; 0 = без буфера глибини, як
// раніше; 2 = перевірка: малюються лише відкинуті точки, і рядок журналу "* Volumetric cut test" має показати
// 0 ненульових значень.
int ps_r__vol_depth_cut = 1;
// Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 ( xrRenderPC_R4\r4_rendertarget_accum_spot.cpp
// accum_spot, lamp_shadow_cut_test; shader accum_base.ps ). r__lamp_shadow_cut: 1 = the light of a shadowed lamp
// skips its shadow filter where the lamp adds exactly 0 whatever the filter gives ( light 0, lamp texture 0 or SSS
// value 0 ) - the same picture; 0 = the filter on every pixel, as before; 2 = the test: every 30th frame one lamp is
// drawn with 1 and with 0 into a test target, and the results are compared bit for bit ( the log line
// "* Lamp shadow cut test" must show different: 0 ). Only with SSS and r2_sun_quality above low; else no effect.
// Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 ( xrRenderPC_R4\r4_rendertarget_accum_spot.cpp
// accum_spot, lamp_shadow_cut_test; шейдер accum_base.ps ). r__lamp_shadow_cut: 1 = світло лампи з тінню
// пропускає свій фільтр тіні там, де лампа додає рівно 0 за будь-якого результату фільтра ( світло 0, текстура
// лампи 0 або значення SSS 0 ) - та сама картинка; 0 = фільтр на кожному пікселі, як раніше; 2 = перевірка: кожен
// 30-й кадр одна лампа малюється з 1 і з 0 у пробний буфер, і результати порівнюються побітно ( рядок журналу
// "* Lamp shadow cut test" має показати different: 0 ). Лише з SSS і r2_sun_quality вище за низьку; інакше без дії.
int ps_r__lamp_shadow_cut = 1;
#ifndef R__LAMP_SHADOW_CUT_MAX
#define R__LAMP_SHADOW_CUT_MAX 2
#endif
// Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 ( r4_rendertarget_phase_smap_S.cpp smap_pair_swap, KB
// gpu_frame.md "Item B" ). r__smap_pair: 1 = the lamps' shadow atlases go in turn between two depth textures ( one
// shadow map more in video memory, the same picture ), 0 = one texture as before, 2 = TEST: as 1 + the check of the
// atlas's shader view after its lamps ( the log line "* Smap pair test" ).
// Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 ( r4_rendertarget_phase_smap_S.cpp smap_pair_swap, база
// gpu_frame.md "Item B" ). r__smap_pair: 1 = атласи тіней ламп по черзі між двома текстурами глибини ( на одну карту
// тіней більше у відеопам'яті, та сама картинка ), 0 = одна текстура, як раніше, 2 = ПЕРЕВІРКА: як 1 + перевірка
// вигляду атласу для шейдера після його ламп ( рядок журналу "* Smap pair test" ).
int ps_r__smap_pair = 1;
// Written by Ivan Danko, 2026-12-11: the shot shadow cut ( xrRenderCommon\Light_DB.cpp shot_cut_end; his "Да, делай"
// 2026-12-11 ). r__shot_shadow_cut: 1 = of the weapon shot lights only the r__shot_shadow_near nearest to the camera
// cast a shadow, the others light without it ( the 3D scope lens view keeps them all ); 0 = all cast it, as before.
// r__shot_shadow_near: how many keep the shadow ( 0..8; the player's own shot is nearly always the nearest ).
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів ( xrRenderCommon\Light_DB.cpp shot_cut_end ).
// r__shot_shadow_cut: 1 = зі світел пострілів тінь мають лише r__shot_shadow_near найближчих до камери, інші світять
// без неї ( вигляд 3D-прицілу лишає всі ); 0 = тінь мають усі, як раніше. r__shot_shadow_near: скільки лишають тінь
// ( 0..8; власний постріл гравця майже завжди найближчий ).
// Edited by Ivan Danko, 2026-12-11: on by default again - the stall of runs 67-71 ( ~23 ms in the shadow maps of a
// kept shot light in its last frame ) is fixed by fix 3 ( r2_R_lights.cpp r4_lamp_no_reach; run 72; KB log.md );
// "r__shot_shadow_cut 0" turns it off
// Змінено (Ivan Danko, 2026-12-11): знову типово увімкнено - затримку прогонів 67-71 виправлено ( виправлення 3,
// прогін 72 ); "r__shot_shadow_cut 0" вимикає
int ps_r__shot_shadow_cut = 1;
int ps_r__shot_shadow_near = 2;
// Written by Ivan Danko, 2026-12-09: culling stage 2b-1 ( "r__lamp_lists", xrRenderPC_R4\r4_lamp_lists.h ): 0 = the lamps'
// object lists as before, 1 = found by a task worker, 2 = the test ( as 0 + the compare with the worker's lists )
// Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання ( "r__lamp_lists", xrRenderPC_R4\r4_lamp_lists.h ): 0 = списки об'єктів
// ламп, як раніше, 1 = їх знаходить робочий потік, 2 = перевірка ( як 0 + порівняння зі списками робочого потоку )
int ps_r__lamp_lists = 1;
// Written by Ivan Danko, 2026-12-09: culling stage 2b-2 ( "r__lamp_static", xrRenderPC_R4\r4_lamp_lists.h ): 0 = the shadowed
// lamps' sectors, portals and static walk as before, 1 = made by a task worker, 2 = the test ( as 0 + the compare )
// Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання ( "r__lamp_static", xrRenderPC_R4\r4_lamp_lists.h ): 0 = сектори, портали й
// обхід статики ламп з тінню, як раніше, 1 = їх робить робочий потік, 2 = перевірка ( як 0 + порівняння )
int ps_r__lamp_static = 1;
// Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( "r__caster_ruler", xrRenderPC_R4\r4_caster_cut.h ): 1 = while
// "cpu_frame_stats 1", every visual of a shadowed lamp's search in the main view is tested: can its shadow reach the
// view? The log line "* Caster cut ( stage 4 ruler )" counts them every 5 s; nothing is skipped ( the same picture ).
// 0 = off.
// Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( "r__caster_ruler", xrRenderPC_R4\r4_caster_cut.h ): 1 =
// поки "cpu_frame_stats 1", кожен візуал пошуку лампи з тінню в головному виді перевіряється: чи може його тінь
// дістати вид? Рядок журналу "* Caster cut ( stage 4 ruler )" рахує їх кожні 5 с; нічого не пропускається ( та сама
// картинка ). 0 = вимкнено.
int ps_r__caster_ruler = 0;
// Written by Ivan Danko, 2026-12-15: culling step 2.2 "r__caster_cut" ( xrRenderPC_R4\r4_caster_cut.h ): 1 = a visual
// of a shadowed lamp's search in the main view whose shadow cannot reach the view ( the test of ruler 4-0 ) is not
// put into the lamp's shadow map; 0 = the old way. KB culling_system.md "Stage 4 design".
// Створено (Ivan Danko, 2026-12-15): крок 2.2 відсікання "r__caster_cut" ( xrRenderPC_R4\r4_caster_cut.h ):
// 1 = візуал пошуку лампи з тінню в головному виді, чия тінь не може дістати вид ( перевірка заміру 4-0 ), не йде
// до карти тіні лампи; 0 = по-старому. База знань culling_system.md "Stage 4 design".
int ps_r__caster_cut = 0;
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( "r__occ_ruler", xrRenderPC_R4\r4_occ_ruler.h ): 1 = while
// "cpu_frame_stats 1" and the grass on the GPU with its Hi-Z, the main view's opaque visuals are tested against this
// frame's depth ( the game shader occ_ruler.cs ); the log line "* Occlusion ruler ( stage 5, 8d-0 )" counts the hidden
// ones every 5 s; nothing is skipped ( the same picture ). 0 = off.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( "r__occ_ruler", xrRenderPC_R4\r4_occ_ruler.h ): 1 = поки
// "cpu_frame_stats 1" і трава на GPU з її Hi-Z, непрозорі візуали головного виду перевіряються проти глибини цього
// кадру ( шейдер гри occ_ruler.cs ); рядок журналу "* Occlusion ruler ( stage 5, 8d-0 )" рахує сховані кожні 5 с;
// нічого не пропускається ( та сама картинка ). 0 = вимкнено.
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( xrRenderPC_R4\r4_occ_fine_ruler.cpp ): 2 = 1 + two finer CPU
// occlusion buffers drawn after HOM's own on its thread ( (a) level.hom, (a)+(b) + level.cform closer than 300 m ); the
// log lines "* Occlusion ruler 8d-2a" count every 5 s the visuals each buffer hides against this frame's depth ( caught
// / false ) and the buffers' time. Only counted ( the same picture ); slow while on.
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( xrRenderPC_R4\r4_occ_fine_ruler.cpp ): 2 = 1 + два дрібніші буфери
// затуляння на CPU, намальовані після власного буфера HOM у його потоці ( (a) level.hom, (a)+(b) + level.cform ближче
// 300 м ); рядки журналу "* Occlusion ruler 8d-2a" кожні 5 с рахують візуали, які ховає кожен буфер, проти глибини
// цього кадру ( впіймано / хибно ), і час буферів. Лише підрахунок ( та сама картинка ); повільно, поки ввімкнено.
int ps_r__occ_ruler = 0;
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( "r__occ_fine", xrRenderPC_R4\r4_occ_ruler.h ): the
// main view's occlusion test of its visuals ( HOM.cpp CHOM::visible( vis_data& ) / visible_worker ): 0 = the stock
// 64 x 64 HOM buffer, as before; 1 = the finer CPU buffer (a) of the ruler 8d-2a ( the same level.hom triangles, 256
// cells across, rounded outward ), made on the HOM thread every frame, with the stock delay after "visible"; 2 = the
// same, "visible" re-tested 2 frames later. "cpu_frame_stats 1" adds the line "* Occlusion 8d-3" every 5 s.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( "r__occ_fine", xrRenderPC_R4\r4_occ_ruler.h ): перевірка
// затуляння візуалів основного виду ( HOM.cpp CHOM::visible( vis_data& ) / visible_worker ): 0 = стоковий буфер HOM
// 64 x 64, як раніше; 1 = дрібніший буфер CPU (a) заміру 8d-2a ( ті самі трикутники level.hom, 256 клітинок упоперек,
// заокруглення назовні ), що робиться в потоці HOM щокадру, зі стоковою затримкою після "видно"; 2 = те саме, "видно"
// перевіряється знову через 2 кадри. "cpu_frame_stats 1" додає рядок "* Occlusion 8d-3" кожні 5 с.
// Edited by Ivan Danko, 2026-12-11: the default is 1 ( was 0 ). His order 2026-12-10 05:35: every new FPS function is
// on by default, also in a new or a deleted profile; the night plan 2026-12-11 step 2.4.
// Змінено (Ivan Danko, 2026-12-11): типове значення 1 ( було 0 ). Його наказ 2026-12-10 05:35: кожна нова функція FPS
// типово увімкнена, також у новому або видаленому профілі; крок 2.4 нічного плану 2026-12-11.
int ps_r__occ_fine = 1;
// Written by Ivan Danko, 2026-12-10: FPS plan step 2b part B ( back; xrRenderCommon\ParticleEffect.cpp, r4_ps_geom_* ):
// "mt_particles_geom 1" = the vertices of the transparent pass's sprite particle effects are built once a frame, all
// at once on all cores, into one vertex buffer, and every draw of the frame ( the 3D scope lens, the main view, the
// heat haze ) takes them from there; "mt_particles_geom 0" = each draw builds them again, as before. The same
// picture. "cpu_frame_stats 1" adds the line "* Particles part B" every 5 s. It was in xrEngine until step 4f.
// Створено (Ivan Danko, 2026-12-10): крок 2б плану FPS, частина B ( повернута; xrRenderCommon\ParticleEffect.cpp,
// r4_ps_geom_* ): "mt_particles_geom 1" = вершини ефектів-спрайтів проходу прозорого будуються раз на кадр, усі
// разом на всіх ядрах, в один буфер вершин, і кожне малювання кадру ( лінза 3D-прицілу, основний вид, марево ) бере
// їх звідти; "mt_particles_geom 0" = кожне малювання будує їх знову, як раніше. Та сама картинка.
// "cpu_frame_stats 1" додає рядок "* Particles part B" кожні 5 с. До кроку 4д команда була в xrEngine.
int ps_mt_particles_geom = 1;
// Written by Ivan Danko, 2026-12-10: Crowd F-2 ( plan step 3c, the FPS with many NPC; r__dsgraph_build.cpp,
// r4_smap_ps_skip ): "r__smap_ps_skip 1" = a shadow map's search without its second priority ( without "-tsh", and
// the rain's search ) skips the particle effects and groups at their entry, before the group lock, while no
// particle effect got a shader such a search could take ( r4_ps_smap_capable, ParticleEffect.cpp ): the
// same lists, the same picture; "r__smap_ps_skip 0" = each one is walked and rejected, as before.
// "cpu_frame_stats 1": the field "skipped early" in the line "* Particles in shadow views ( Crowd C-4 )".
// Створено (Ivan Danko, 2026-12-10): Crowd F-2 ( крок 3в плану, FPS з багатьма NPC; r__dsgraph_build.cpp,
// r4_smap_ps_skip ): "r__smap_ps_skip 1" = пошук карти тіні без другого пріоритету ( без "-tsh", а також пошук
// дощу ) пропускає ефекти й групи частинок на їхньому вході, до замка групи, поки жоден ефект частинок не отримав
// шейдера, який такий пошук міг би взяти ( r4_ps_smap_capable, ParticleEffect.cpp ): ті самі списки, та
// сама картинка; "r__smap_ps_skip 0" = кожен обходиться й відкидається, як раніше. "cpu_frame_stats 1": поле
// "skipped early" у рядку "* Particles in shadow views ( Crowd C-4 )".
int ps_r__smap_ps_skip = 1;
// Written by Ivan Danko, 2026-12-11: step 2.3 part 2 - the deferred pass's search skips the particle effects and
// groups at their entry while no particle shader can be drawn in that pass ( r__dsgraph_build.cpp, r4_smap_ps_skip;
// 1 = on, 0 = the old way ). "cpu_frame_stats 1": "deferred search skipped early" in the step 2.3 line.
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 2 - пошук проходу deferred пропускає ефекти й групи частинок
// на вході, поки жоден шейдер частинок не може малюватися в цьому проході ( r__dsgraph_build.cpp, r4_smap_ps_skip;
// 1 = увімкн., 0 = по-старому ). "cpu_frame_stats 1": "deferred search skipped early" у рядку кроку 2.3.
int ps_r__deferred_ps_skip = 1;
// Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search", part 1 - the transparent pass's particle effects go into
// its lists on a task worker ( xrRenderPC_R4\r4_R_render.cpp, r4_mts_*; 1 = on, 0 = the old way ). "cpu_frame_stats 1":
// the "Search 2.1" line after the particle lines.
// Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search", частина 1 - ефекти частинок прозорого проходу
// потрапляють у його списки на робочому потоці задач ( xrRenderPC_R4\r4_R_render.cpp, r4_mts_*; 1 = увімкн.,
// 0 = по-старому ). "cpu_frame_stats 1": рядок "Search 2.1" після рядків частинок.
int ps_r__mt_search = 0;
// Written by Ivan Danko, 2026-12-15: step 2.1 part 2 "r__forward_list" - the transparent pass of a view takes the
// object list its deferred pass made this frame instead of making it again ( xrRenderPC_R4\r4_R_render.cpp, r4_fl_*;
// 1 = on, 0 = the old way, 2 = test: the query as before + the compare ). "cpu_frame_stats 1": the "Search 2.1 part 2"
// line after the "Search 2.1" line.
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 "r__forward_list" - прозорий прохід виду бере список
// об'єктів, який його відкладений прохід зробив у цьому кадрі, а не робить його знову ( xrRenderPC_R4\r4_R_render.cpp,
// r4_fl_*; 1 = увімкн., 0 = по-старому, 2 = тест: запит як раніше + порівняння ). "cpu_frame_stats 1": рядок
// "Search 2.1 part 2" після рядка "Search 2.1".
int ps_r__forward_list = 0;
// Written by Ivan Danko, 2026-12-15: step 2.1 part 3 "r__sun_early" - the sun cascades' searches are made by task
// workers before the cascades ( xrRenderPC_R4\r2_R_lights.cpp + r2_R_sun.cpp, r4_sun_*; 1 = on, 0 = the old way,
// 2 = test: the search as before + the compare ). "cpu_frame_stats 1": the "Sun early" line after the "Lamp static"
// line.
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 "r__sun_early" - пошуки каскадів сонця роблять робочі
// потоки до каскадів ( xrRenderPC_R4\r2_R_lights.cpp + r2_R_sun.cpp, r4_sun_*; 1 = увімкн., 0 = по-старому, 2 = тест:
// пошук як раніше + порівняння ). "cpu_frame_stats 1": рядок "Sun early" після рядка "Lamp static".
int ps_r__sun_early = 0;
// Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - the particle sprites of one list of the transparent pass's level
// graph whose vertices lie one after another are drawn with one call ( ParticleEffect.cpp, r4_ps_merge_*; 1 = on,
// 0 = the old way ). "cpu_frame_stats 1": "merged" in the step 2.3 graph line.
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - спрайти частинок одного списку графа рівня проходу
// прозорого, чиї вершини лежать одна за одною, малюються одним викликом ( ParticleEffect.cpp, r4_ps_merge_*;
// 1 = увімкн., 0 = по-старому ). "cpu_frame_stats 1": "merged" у рядку графа кроку 2.3.
int ps_r__ps_merge = 1;
// Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the bones of the deferred pass's skeletons on the task
// workers ( r4_R_render.cpp, the bones phase; SkeletonRigid.cpp: each skeleton has its own lock; 1 = on, 0 = the old
// way ). "cpu_frame_stats 1": the two "Bones phase" lines after the "One search" line.
// Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - кістки скелетів відкладеного проходу на робочих потоках
// задач ( r4_R_render.cpp, фаза кісток; SkeletonRigid.cpp: кожен скелет має власний замок; 1 = увімкн.,
// 0 = по-старому ). "cpu_frame_stats 1": два рядки "Bones phase" після рядка "One search".
// Edited by Ivan Danko, 2026-12-15: step 1.3 - on by default ( the owner's decision: an optimization; the main
// thread -0.21 ms in the fight A/B of runs 81 + 82 )
// Змінено (Ivan Danko, 2026-12-15): крок 1.3 - типово ввімкнено ( рішення власника: оптимізація; основний потік
// -0,21 мс в A/B бою прогонів 81 + 82 )
// Edited by Ivan Danko, 2026-12-16: step 1.3 - "r__mt_bones 2" = 1 + the bones phase of the shadowed lamps
// ( xrRenderPC_R4\r2_R_lights.cpp r4_lamp_bones, r4_R_render.cpp r4_mtb_lamps_run: the skeletons of their lamp lists
// get their bones on the task workers before the lamps' searches ). "cpu_frame_stats 1": the two "Bones phase,
// shadowed lamps" lines after the "Bones phase" lines.
// Змінено (Ivan Danko, 2026-12-16): крок 1.3 - "r__mt_bones 2" = 1 + фаза кісток ламп з тінню
// ( xrRenderPC_R4\r2_R_lights.cpp r4_lamp_bones, r4_R_render.cpp r4_mtb_lamps_run: скелети їхніх списків ламп
// отримують кістки на робочих потоках задач до пошуків ламп ). "cpu_frame_stats 1": два рядки "Bones phase,
// shadowed lamps" після рядків "Bones phase".
// Edited by Ivan Danko, 2026-12-16 ( later ): "r__mt_bones 2" also runs the bones phase of each sun cascade's search
// ( xrRenderPC_R4\r2_R_sun.cpp r4_mtb_sun_mark, r4_R_render.cpp r4_mtb_sub_phase, r__dsgraph_render.cpp: the
// skeletons of the objects the search draws, after its object list ). "cpu_frame_stats 1": the two "Bones phase, sun
// cascades" lines after the lamps' lines.
// Змінено (Ivan Danko, 2026-12-16, пізніше): "r__mt_bones 2" також виконує фазу кісток пошуку кожного каскаду сонця
// ( xrRenderPC_R4\r2_R_sun.cpp r4_mtb_sun_mark, r4_R_render.cpp r4_mtb_sub_phase, r__dsgraph_render.cpp: скелети
// об'єктів, які малює пошук, після його списку об'єктів ). "cpu_frame_stats 1": два рядки "Bones phase, sun
// cascades" після рядків ламп.
int ps_r__mt_bones = 1;
// Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - the sorts of the level graph's draw lists on the task
// workers ( xrRenderCommon\r__dsgraph_render.cpp, r4_srt_*; 0 = the old way, 1 = on, 2 = the test: the old sorts
// compared with the workers' order, the draw order stays the old one ). "cpu_frame_stats 1": the "Sort G" lines after
// the step 2.1 lines.
// Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - сортування списків малювання графа рівня на робочих
// потоках задач ( xrRenderCommon\r__dsgraph_render.cpp, r4_srt_*; 0 = по-старому, 1 = увімкн., 2 = тест: старі
// сортування, звірені з порядком робочих потоків, порядок малювання лишається старим ). "cpu_frame_stats 1": рядки
// "Sort G" після рядків кроку 2.1.
int ps_r__mt_sort = 0;
// Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - the particle update coefficient of Anomaly
// (Monolith xrRender_console.cpp ps_particle_update_coeff, console particle_update_mod 0.04 .. 10): the
// update step of every effect is multiplied by it (ParticleEffectDef.cpp GetUStep / GetFStep), the
// turbulence strength too (xrParticles); 1 = 33 ms (30 updates a second), 0.5 = 60, 2 = 15.
// Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - коефіцієнт оновлення частинок з Anomaly
// (Monolith xrRender_console.cpp ps_particle_update_coeff, консоль particle_update_mod 0.04 .. 10): на
// нього множиться крок оновлення кожного ефекту (ParticleEffectDef.cpp GetUStep / GetFStep) і сила
// завихрень (xrParticles); 1 = 33 мс (30 оновлень на секунду), 0.5 = 60, 2 = 15.
float ps_particle_update_coeff = 1.f;

// Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - the console commands part_export / part_import of
// Anomaly (Monolith xr_ioc_cmd.cpp CCC_PART_Export / CCC_PART_Import + r4.cpp ExportParticles /
// ImportParticles). Adapted: the DX11 renderer registers them here, not the engine through two new
// IRender functions (that would change the interface of every renderer). part_export reloads the
// particle library and writes every effect and group as loose .pe / .pg files into gamedata\particles
// (the folder is emptied first); part_import reads the loose files and writes gamedata\particles.xr.
// Both reload the particle library: main menu only - effects alive in a level would keep pointers to
// freed descriptions (the same in Anomaly).
// Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - консольні команди part_export / part_import
// з Anomaly (Monolith xr_ioc_cmd.cpp CCC_PART_Export / CCC_PART_Import + r4.cpp ExportParticles /
// ImportParticles). Адаптовано: їх реєструє тут рендер DX11, а не рушій через дві нові функції IRender
// (це змінило б інтерфейс усіх рендерів). part_export перезавантажує бібліотеку частинок і записує
// кожен ефект і групу окремими файлами .pe / .pg у gamedata\particles (тека спершу очищається);
// part_import читає окремі файли і записує gamedata\particles.xr. Обидві перезавантажують бібліотеку
// частинок: лише в головному меню - ефекти, живі на рівні, тримали б вказівники на звільнені описи
// (так само в Anomaly).
class CCC_PART_Export : public IConsole_Command {
public:
    CCC_PART_Export(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };

    virtual void Execute(LPCSTR args) {
        Msg("Exporting particles...");
        Msg("Export particles with R4");
        RImplementation.PSLibrary.Reload();
        RImplementation.PSLibrary.Save2();
    }
};

class CCC_PART_Import : public IConsole_Command {
public:
    CCC_PART_Import(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };

    virtual void Execute(LPCSTR args) {
        Msg("Importing particles...");
        Msg("Import particles with R4");
        RImplementation.PSLibrary.OnDestroy();
        RImplementation.PSLibrary.Load2();
        RImplementation.PSLibrary.Save();
        RImplementation.PSLibrary.Reload();
    }
};

// Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR settings ( xrRenderPC_R4\r4_fsr3_frame.cpp ).
// r__upscaler: 0 = off, as before; 1 = AMD FSR 3.1 ( stage 1: Native AA at the output size, with Screen
// Space Shaders only ). r__fsr_sharpness: the FSR sharpening ( RCAS ) 0-1, 0 = off, AMD default 0.8.
// r__fsr_jitter: the sub-pixel shift of the frame, 1 = on ( FSR needs it ), 0 = off ( a test ).
// r__fsr_lanczos: the AMD Lanczos table, 0 = auto ( AMD cards ), 1 = on, 2 = off. r__fsr_debug: 0 = off,
// 1 = the AMD debug picture on the screen, 2 = AMD checks the frame values and writes warnings to the log.
// The 5 AMD tuning values ( ffx_fsr3upscaler.h, AMD defaults and ranges ): r__fsr_velocity_factor 1.0
// ( 0-1 ), r__fsr_reactive_scale 1.0 ( 0 and up, here 0-10 ), r__fsr_shading_scale 1.0 ( 0 and up,
// here 0-10 ), r__fsr_accumulation 0.333 ( 0-1 ), r__fsr_min_disocclusion -0.333 ( -1..1 ).
// Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - налаштування FSR ( xrRenderPC_R4\r4_fsr3_frame.cpp ).
// r__upscaler: 0 = вимкнено, як раніше; 1 = AMD FSR 3.1 ( крок 1: Native AA у розмірі виводу, лише зі
// Screen Space Shaders ). r__fsr_sharpness: різкість FSR ( RCAS ) 0-1, 0 = вимкнено, типово в AMD 0.8.
// r__fsr_jitter: субпіксельний зсув кадру, 1 = увімкнено ( він потрібен FSR ), 0 = вимкнено ( перевірка ).
// r__fsr_lanczos: таблиця Ланцоша AMD, 0 = автоматично ( відеокарти AMD ), 1 = увімкнено, 2 = вимкнено.
// r__fsr_debug: 0 = вимкнено, 1 = налагоджувальне зображення AMD на екрані, 2 = AMD перевіряє значення
// кадру і пише попередження в журнал. 5 значень налаштування AMD ( ffx_fsr3upscaler.h, типові значення і
// межі AMD ): r__fsr_velocity_factor 1.0 ( 0-1 ), r__fsr_reactive_scale 1.0 ( від 0, тут 0-10 ),
// r__fsr_shading_scale 1.0 ( від 0, тут 0-10 ), r__fsr_accumulation 0.333 ( 0-1 ),
// r__fsr_min_disocclusion -0.333 ( -1..1 ).
int ps_r__upscaler = 0;
float ps_r__fsr_sharpness = 0.8f;
int ps_r__fsr_jitter = 1;
int ps_r__fsr_lanczos = 0;
int ps_r__fsr_debug = 0;
float ps_r__fsr_tuning[5] = {1.0f, 1.0f, 1.0f, 0.333f, -0.333f};
// Written by Ivan Danko, 2026-12-03: the Enhanced Shaders tonemap with a console switch ( decided
// 2026-12-02: both looks in the game, the console picks one ). ssfx_es_tonemap: 0 = the game's own
// tonemap, as before; 1 = the tonemap, the bloom add and the exposure measurement of
// Enhanced Shaders ( the default ). Screen Space Shaders only: the shaders read it as the constant ssfx_es_tonemap
// ( Blender_Recorder_StandartBinding.cpp; gamedata\shaders\r3\common_functions.h ).
// Створено (Ivan Danko, 2026-12-03): тонмапінг Enhanced Shaders з перемикачем у консолі ( рішення
// 2026-12-02: обидва вигляди в грі, консоль обирає один ). ssfx_es_tonemap: 0 = власний тонмапінг гри,
// як раніше; 1 = тонмапінг, додавання блуму і вимірювання експозиції Enhanced Shaders ( типово ). Лише
// зі Screen Space Shaders: шейдери читають його як константу ssfx_es_tonemap
// ( Blender_Recorder_StandartBinding.cpp; gamedata\shaders\r3\common_functions.h ).
// Edited by Ivan Danko, 2026-12-03: the default is 1, chosen after the in-game comparison ( in the
// test the Enhanced Shaders look was better, and with 0 the water flickered ).
// Змінено (Ivan Danko, 2026-12-03): типове значення 1, обране після порівняння в грі ( у перевірці
// вигляд Enhanced Shaders був кращим, а з 0 вода мерехтіла ).
int ps_ssfx_es_tonemap = 1;

// Written by Ivan Danko, 2026-12-08: r__grass_gpu_probe ( ps_r__grass_gpu_probe above ) is not saved: a test run
// switches it, the profile never keeps it ( as cpu_frame_stats, xr_ioc_cmd.cpp CCC_CpuFrameStats )
// Створено (Ivan Danko, 2026-12-08): r__grass_gpu_probe ( ps_r__grass_gpu_probe вище ) не зберігається: його
// перемикає тестовий прогін, профіль ніколи його не тримає ( як cpu_frame_stats, xr_ioc_cmd.cpp CCC_CpuFrameStats )
class CCC_GrassGpuProbe : public CCC_Integer {
public:
    // Edited by Ivan Danko, 2026-12-08: the range 0..3 ( 3 = the draws without the depth test, see the variable )
    // Змінено (Ivan Danko, 2026-12-08): діапазон 0..3 ( 3 = малювання без тесту глибини, див. змінну )
    CCC_GrassGpuProbe(LPCSTR N, int* V) : CCC_Integer(N, V, 0, 3){};
    virtual void Save(IWriter*) {}
};

// Written by Ivan Danko, 2026-12-10: r__detail_density ( the grass density: a smaller value is denser grass ). A value
// out of the bounds ( an older profile, the presets before 2026-12-10 with 0.12 ) becomes the nearest bound; CCC_Float
// refuses it, and the density then stays at the code default 0.3. A text that is not a number is refused as before.
// Написано (Ivan Danko, 2026-12-10): r__detail_density ( густота трави: менше значення - густіша трава ). Значення поза
// межами ( старий профіль, пресети до 2026-12-10 з 0.12 ) стає найближчою межею; CCC_Float його відкидає, і густота
// тоді лишається типовою з коду, 0.3. Текст, що не є числом, відкидається, як і раніше.
class CCC_DetailDensity : public CCC_Float {
public:
    CCC_DetailDensity(LPCSTR N, float* V, float _min, float _max) : CCC_Float(N, V, _min, _max){};
    virtual void Execute(LPCSTR args) {
        char* end = nullptr;
        const float v = float(strtod(args, &end));
        if (end == args) {
            InvalidSyntax();
            return;
        }
        // NaN fails both tests and becomes min / NaN не проходить обидві перевірки і стає min
        *value = v > min ? (v < max ? v : max) : min;
    }
};

// Written by Ivan Danko, 2026-12-11: a test switch that a profile never keeps ( as r__grass_gpu_probe above ). His
// order 2026-12-10 05:35: the test rulers out of the profile. r__caster_ruler and r__occ_ruler use it. An old profile
// line is still read once at the start; the next exit does not write it again ( CCC_SaveCFG writes the profile anew ).
// Створено (Ivan Danko, 2026-12-11): тестовий перемикач, якого профіль ніколи не тримає ( як r__grass_gpu_probe вище ).
// Його наказ 2026-12-10 05:35: тестові заміри не в профілі. Його беруть r__caster_ruler і r__occ_ruler. Старий рядок
// профілю ще читається один раз при старті; наступний вихід його вже не пише ( CCC_SaveCFG пише профіль заново ).
class CCC_RulerInteger : public CCC_Integer {
public:
    CCC_RulerInteger(LPCSTR N, int* V, int _min, int _max) : CCC_Integer(N, V, _min, _max){};
    virtual void Save(IWriter*) {}
};
#endif // RENDER == R_R4

#if RENDER != R_R1
#include "r__pixel_calculator.h"
class CCC_BuildSSA : public IConsole_Command {
public:
    CCC_BuildSSA(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args) {
#if !defined(USE_DX10) && !defined(USE_DX11)
        //	TODO: DX10: Implement pixel calculator
        r_pixel_calculator c;
        c.run();
#endif //	USE_DX10
    }
};
#endif

class CCC_DofFar : public CCC_Float {
public:
    CCC_DofFar(LPCSTR N, float* V, float _min = 0.0f, float _max = 10000.0f)
        : CCC_Float(N, V, _min, _max) {}

    virtual void Execute(LPCSTR args) {
        float v = float(atof(args));

        if (v < ps_r2_dof.y + 0.1f) {
            char pBuf[256];
            _snprintf(pBuf, sizeof(pBuf) / sizeof(pBuf[0]),
                      "float value greater or equal to r2_dof_focus+0.1");
            Msg("~ Invalid syntax in call to '%s'", cName);
            Msg("~ Valid arguments: %s", pBuf);
            Console->Execute("r2_dof_focus");
        } else {
            CCC_Float::Execute(args);
            if (g_pGamePersistent)
                g_pGamePersistent->SetBaseDof(ps_r2_dof);
        }
    }

    //	CCC_Dof should save all data as well as load from config
    virtual void Save(IWriter* F) { ; }
};

class CCC_DofNear : public CCC_Float {
public:
    CCC_DofNear(LPCSTR N, float* V, float _min = 0.0f, float _max = 10000.0f)
        : CCC_Float(N, V, _min, _max) {}

    virtual void Execute(LPCSTR args) {
        float v = float(atof(args));

        if (v > ps_r2_dof.y - 0.1f) {
            char pBuf[256];
            _snprintf(pBuf, sizeof(pBuf) / sizeof(pBuf[0]),
                      "float value less or equal to r2_dof_focus-0.1");
            Msg("~ Invalid syntax in call to '%s'", cName);
            Msg("~ Valid arguments: %s", pBuf);
            Console->Execute("r2_dof_focus");
        } else {
            CCC_Float::Execute(args);
            if (g_pGamePersistent)
                g_pGamePersistent->SetBaseDof(ps_r2_dof);
        }
    }

    //	CCC_Dof should save all data as well as load from config
    virtual void Save(IWriter* F) { ; }
};

class CCC_DofFocus : public CCC_Float {
public:
    CCC_DofFocus(LPCSTR N, float* V, float _min = 0.0f, float _max = 10000.0f)
        : CCC_Float(N, V, _min, _max) {}

    virtual void Execute(LPCSTR args) {
        float v = float(atof(args));

        if (v > ps_r2_dof.z - 0.1f) {
            char pBuf[256];
            _snprintf(pBuf, sizeof(pBuf) / sizeof(pBuf[0]),
                      "float value less or equal to r2_dof_far-0.1");
            Msg("~ Invalid syntax in call to '%s'", cName);
            Msg("~ Valid arguments: %s", pBuf);
            Console->Execute("r2_dof_far");
        } else if (v < ps_r2_dof.x + 0.1f) {
            char pBuf[256];
            _snprintf(pBuf, sizeof(pBuf) / sizeof(pBuf[0]),
                      "float value greater or equal to r2_dof_far-0.1");
            Msg("~ Invalid syntax in call to '%s'", cName);
            Msg("~ Valid arguments: %s", pBuf);
            Console->Execute("r2_dof_near");
        } else {
            CCC_Float::Execute(args);
            if (g_pGamePersistent)
                g_pGamePersistent->SetBaseDof(ps_r2_dof);
        }
    }

    //	CCC_Dof should save all data as well as load from config
    virtual void Save(IWriter* F) { ; }
};

class CCC_Dof : public CCC_Vector3 {
public:
    CCC_Dof(LPCSTR N, Fvector* V, const Fvector _min, const Fvector _max)
        : CCC_Vector3(N, V, _min, _max) {
        ;
    }

    virtual void Execute(LPCSTR args) {
        Fvector v;
        if (3 != sscanf(args, "%f,%f,%f", &v.x, &v.y, &v.z))
            InvalidSyntax();
        else if ((v.x > v.y - 0.1f) || (v.z < v.y + 0.1f)) {
            InvalidSyntax();
            Msg("x <= y - 0.1");
            Msg("y <= z - 0.1");
        } else {
            CCC_Vector3::Execute(args);
            if (g_pGamePersistent)
                g_pGamePersistent->SetBaseDof(ps_r2_dof);
        }
    }
    virtual void Status(TStatus& S) { xr_sprintf(S, "%f,%f,%f", value->x, value->y, value->z); }
    virtual void Info(TInfo& I) {
        xr_sprintf(I, "vector3 in range [%f,%f,%f]-[%f,%f,%f]", min.x, min.y, min.z, max.x, max.y,
                   max.z);
    }
};

class CCC_DumpResources : public IConsole_Command {
public:
    CCC_DumpResources(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args) {
        RImplementation.Models->dump();
        dxRenderDeviceRender::Instance().Resources->Dump(false);
    }
};

//	Allow real-time fog config reload
#if (RENDER == R_R3) || (RENDER == R_R4)
#ifdef DEBUG

#include "../xrRenderDX10/3DFluid/dx103DFluidManager.h"

class CCC_Fog_Reload : public IConsole_Command {
public:
    CCC_Fog_Reload(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
    virtual void Execute(LPCSTR args) { FluidManager.UpdateProfiles(); }
};
#endif //	DEBUG
#endif //	(RENDER == R_R3) || (RENDER == R_R4)

class CCC_ssfx_cascades : public CCC_Vector3 {
public:
    void apply() {
#if defined(USE_DX10) || defined(USE_DX11)
        RImplementation.init_cacades();
#endif
    }

    CCC_ssfx_cascades(LPCSTR N, Fvector3* V, const Fvector3 _min, const Fvector3 _max)
        : CCC_Vector3(N, V, _min, _max){};

    virtual void Execute(LPCSTR args) {
        CCC_Vector3::Execute(args);
        apply();
    }

    virtual void Status(TStatus& S) {
        CCC_Vector3::Status(S);
        apply();
    }
};

// One sun cascade size for the SSFX settings page. ssfx_shadow_cascades carries the three of them
// at once; the page has a slider for each, and the cascades have to be rebuilt after any of them
// moves, exactly as after the whole command.
class CCC_ssfx_ui_cascade : public CCC_Float {
public:
    CCC_ssfx_ui_cascade(LPCSTR N, float* V, float _min, float _max)
        : CCC_Float(N, V, _min, _max){};

    virtual void Execute(LPCSTR args) {
        CCC_Float::Execute(args);
#if defined(USE_DX10) || defined(USE_DX11)
        RImplementation.init_cacades();
#endif
    }
};

// The rain cover map's resolution as the author lists it: his entry N stands for 2^( N + 6 ).
static xr_token tok_wet_cover_res[] = {
    { "ui_mcm_lst_ssfx_cover_64", 64 },
    { "ui_mcm_lst_ssfx_cover_128", 128 },
    { "ui_mcm_lst_ssfx_cover_256", 256 },
    { "ui_mcm_lst_ssfx_cover_512", 512 },
    { "ui_mcm_lst_ssfx_cover_1024", 1024 },
    { "ui_mcm_lst_ssfx_cover_2048", 2048 },
    { 0, 0 },
};

//-----------------------------------------------------------------------
void xrRender_initconsole() {
    CMD3(CCC_Preset, "_preset", &ps_Preset, qpreset_token);

    CMD4(CCC_Integer, "rs_skeleton_update", &psSkeletonUpdate, 2, 128);
#ifdef DEBUG
    CMD1(CCC_DumpResources, "dump_resources");
#endif //	 DEBUG

    CMD4(CCC_Float, "r__dtex_range", &r__dtex_range, 5, 175);

    // Common
    CMD1(CCC_Screenshot, "screenshot");
#if RENDER == R_R4
    // Item 9 stage B ( multithreading ): the shader build measurement
    CMD1(CCC_ShaderBuildStats, "r__shader_build_stats");
    // Item 9 stage D ( multithreading ): textures on all cores at level load ( 0 = one by one )
    CMD4(CCC_Integer, "r__mt_textures", &ps_r__mt_textures, 0, 1);
    // Edited by Ivan Danko, 2026-11-14: item 9 stage E point 4 - the shaders built ahead on all
    // cores ( 0 = only when the game asks for them )
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 етап E пункт 4 - шейдери збираються наперед на всіх
    // ядрах ( 0 = лише тоді, коли їх запитує гра )
    CMD4(CCC_Integer, "r__shader_prebuild", &ps_r__shader_prebuild, 0, 1);
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - far small objects not drawn ( 0 off,
    // 1 soft, 2 stronger ) and the frame's occlusion test for the 3D scope lens view and the
    // transparent pass ( 0 = as before )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - дрібні далекі об'єкти не
    // малюються ( 0 вимк., 1 м'яко, 2 сильніше ) і перевірка перекриття кадру для виду лінзи
    // 3D-прицілу та проходу прозорого ( 0 = як раніше )
    CMD4(CCC_Integer, "r__far_cull", &ps_r__far_cull, 0, 2);
    CMD4(CCC_Integer, "r__occlusion_ext", &ps_r__occlusion_ext, 0, 1);
    // Written by Ivan Danko, 2026-12-06: the culling system, stage 1 - the transparent pass's static walk ( 1 = only
    // the marked branches; 0 = the whole tree, as before; 2 = the whole tree with the check )
    // Створено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - статичний обхід проходу прозорого ( 1 = лише
    // позначені гілки; 0 = усе дерево, як раніше; 2 = усе дерево з перевіркою )
    CMD4(CCC_Integer, "r__transparent_static", &ps_r__transparent_static, 0, 2);
    // Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 - the static walk on the task workers ( 0 =
    // on the main thread, as before ) and the level its branches are cut at
    // Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 - статичний обхід на робочих потоках
    // ( 0 = у головному потоці, як раніше ) і рівень, на якому ріжуться його гілки
    CMD4(CCC_Integer, "r__one_search", &ps_r__one_search, 0, 1);
    CMD4(CCC_Integer, "r__one_search_depth", &ps_r__one_search_depth, 1, 8);
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 - the depth cut of the lamps' volumetric light
    // ( 1 = on; 0 = off, as before; 2 = the test, see above )
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 - зріз глибиною об'ємного світла ламп ( 1 = увімк.;
    // 0 = вимк., як раніше; 2 = перевірка, див. вище )
    CMD4(CCC_Integer, "r__vol_depth_cut", &ps_r__vol_depth_cut, 0, 2);
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 ( ps_r__lamp_shadow_cut above; 1 = on, 0 = off as
    // before, 2 = the test )
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 ( ps_r__lamp_shadow_cut вище; 1 = увімк., 0 = вимк., як
    // раніше, 2 = перевірка )
    CMD4(CCC_Integer, "r__lamp_shadow_cut", &ps_r__lamp_shadow_cut, 0, R__LAMP_SHADOW_CUT_MAX);
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 ( ps_r__smap_pair above )
    // Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 ( ps_r__smap_pair вище )
    CMD4(CCC_Integer, "r__smap_pair", &ps_r__smap_pair, 0, 2);
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut ( ps_r__shot_shadow_cut above; 1 = on, 0 = as before )
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів ( ps_r__shot_shadow_cut вище; 1 = увімк., 0 = як
    // раніше )
    CMD4(CCC_Integer, "r__shot_shadow_cut", &ps_r__shot_shadow_cut, 0, 1);
    CMD4(CCC_Integer, "r__shot_shadow_near", &ps_r__shot_shadow_near, 0, 8);
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - the lamps' object lists on a task worker
    // Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - списки об'єктів ламп на робочому потоці
    CMD4(CCC_Integer, "r__lamp_lists", &ps_r__lamp_lists, 0, 2);
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-2 - the lamps' portals and static walk on a task worker
    // Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання - портали й обхід статики ламп на робочому потоці
    CMD4(CCC_Integer, "r__lamp_static", &ps_r__lamp_static, 0, 2);
    // Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( ps_r__caster_ruler above; 0 = off, 1 = counted )
    // Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( ps_r__caster_ruler вище; 0 = вимк., 1 = підрахунок )
    // Edited by Ivan Danko, 2026-12-11: a test switch, the profile never keeps it ( CCC_RulerInteger above; was
    // CCC_Integer )
    // Змінено (Ivan Danko, 2026-12-11): тестовий перемикач, профіль його не тримає ( CCC_RulerInteger вище;
    // було CCC_Integer )
    CMD4(CCC_RulerInteger, "r__caster_ruler", &ps_r__caster_ruler, 0, 1);
    // Written by Ivan Danko, 2026-12-15: culling step 2.2 ( ps_r__caster_cut above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-15): крок 2.2 відсікання ( ps_r__caster_cut вище; 1 = увімкн., 0 = по-старому )
    CMD4(CCC_Integer, "r__caster_cut", &ps_r__caster_cut, 0, 1);
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( ps_r__occ_ruler above; 0 = off, 1 = counted )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( ps_r__occ_ruler вище; 0 = вимк., 1 = підрахунок )
    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( ps_r__occ_ruler above ): 2 = + the CPU buffers 8d-2a ( was 0..1 )
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( ps_r__occ_ruler вище ): 2 = + буфери CPU 8d-2a ( було 0..1 )
    // Edited by Ivan Danko, 2026-12-11: a test switch, the profile never keeps it ( CCC_RulerInteger above; was
    // CCC_Integer )
    // Змінено (Ivan Danko, 2026-12-11): тестовий перемикач, профіль його не тримає ( CCC_RulerInteger вище;
    // було CCC_Integer )
    CMD4(CCC_RulerInteger, "r__occ_ruler", &ps_r__occ_ruler, 0, 2);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( ps_r__occ_fine above; 0 = the stock test )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( ps_r__occ_fine вище; 0 = стокова перевірка )
    CMD4(CCC_Integer, "r__occ_fine", &ps_r__occ_fine, 0, 2);
    // Written by Ivan Danko, 2026-12-10: FPS plan step 2b part B ( ps_mt_particles_geom above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-10): крок 2б плану FPS, частина B ( ps_mt_particles_geom вище; 1 = увімкн., 0 = по-старому )
    CMD4(CCC_Integer, "mt_particles_geom", &ps_mt_particles_geom, 0, 1);
    // Written by Ivan Danko, 2026-12-10: Crowd F-2 ( ps_r__smap_ps_skip above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-10): Crowd F-2 ( ps_r__smap_ps_skip вище; 1 = увімкн., 0 = по-старому )
    CMD4(CCC_Integer, "r__smap_ps_skip", &ps_r__smap_ps_skip, 0, 1);
    // Written by Ivan Danko, 2026-12-11: step 2.3 part 2 ( ps_r__deferred_ps_skip above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 2 ( ps_r__deferred_ps_skip вище; 1 = увімкн.,
    // 0 = по-старому )
    CMD4(CCC_Integer, "r__deferred_ps_skip", &ps_r__deferred_ps_skip, 0, 1);
    // Written by Ivan Danko, 2026-12-11: step 2.1 part 1 ( ps_r__mt_search above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-11): крок 2.1, частина 1 ( ps_r__mt_search вище; 1 = увімкн., 0 = по-старому )
    CMD4(CCC_Integer, "r__mt_search", &ps_r__mt_search, 0, 1);
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 2 ( ps_r__forward_list above; 1 = on, 0 = the old way,
    // 2 = test )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 ( ps_r__forward_list вище; 1 = увімкн., 0 = по-старому,
    // 2 = тест )
    CMD4(CCC_Integer, "r__forward_list", &ps_r__forward_list, 0, 2);
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 ( ps_r__sun_early above; 1 = on, 0 = the old way, 2 = test )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 ( ps_r__sun_early вище; 1 = увімкн., 0 = по-старому,
    // 2 = тест )
    CMD4(CCC_Integer, "r__sun_early", &ps_r__sun_early, 0, 2);
    // Written by Ivan Danko, 2026-12-11: step 2.3 part 1 ( ps_r__ps_merge above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 ( ps_r__ps_merge вище; 1 = увімкн., 0 = по-старому )
    CMD4(CCC_Integer, "r__ps_merge", &ps_r__ps_merge, 0, 1);
    // Written by Ivan Danko, 2026-12-11: step 1.3 ( ps_r__mt_bones above; 1 = on, 0 = the old way )
    // Створено (Ivan Danko, 2026-12-11): крок 1.3 ( ps_r__mt_bones вище; 1 = увімкн., 0 = по-старому )
    // Edited by Ivan Danko, 2026-12-16: step 1.3 - 2 = 1 + the shadowed lamps ( ps_r__mt_bones above )
    // Змінено (Ivan Danko, 2026-12-16): крок 1.3 - 2 = 1 + лампи з тінню ( ps_r__mt_bones вище )
    // Edited by Ivan Danko, 2026-12-16 ( later ): 2 = 1 + the shadowed lamps + the sun cascades
    // Змінено (Ivan Danko, 2026-12-16, пізніше): 2 = 1 + лампи з тінню + каскади сонця
    CMD4(CCC_Integer, "r__mt_bones", &ps_r__mt_bones, 0, 2);
    // Written by Ivan Danko, 2026-12-15: stage G ( ps_r__mt_sort above; 0 = the old way, 1 = on, 2 = the test )
    // Створено (Ivan Danko, 2026-12-15): етап G ( ps_r__mt_sort вище; 0 = по-старому, 1 = увімкн., 2 = тест )
    CMD4(CCC_Integer, "r__mt_sort", &ps_r__mt_sort, 0, 2);
    // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - the particle update coefficient and the
    // particle export / import of Anomaly (see above)
    // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - коефіцієнт оновлення частинок і
    // експорт / імпорт частинок з Anomaly (див. вище)
    CMD4(CCC_Float, "particle_update_mod", &ps_particle_update_coeff, 0.04f, 10.f);
    CMD1(CCC_PART_Export, "part_export");
    CMD1(CCC_PART_Import, "part_import");
    // Written by Ivan Danko, 2026-12-02: FSR step, stage 1 - the FSR settings ( see above )
    // Створено (Ivan Danko, 2026-12-02): етап FSR, крок 1 - налаштування FSR ( див. вище )
    CMD4(CCC_Integer, "r__upscaler", &ps_r__upscaler, 0, 1);
    CMD4(CCC_Float, "r__fsr_sharpness", &ps_r__fsr_sharpness, 0.f, 1.f);
    CMD4(CCC_Integer, "r__fsr_jitter", &ps_r__fsr_jitter, 0, 1);
    CMD4(CCC_Integer, "r__fsr_lanczos", &ps_r__fsr_lanczos, 0, 2);
    CMD4(CCC_Integer, "r__fsr_debug", &ps_r__fsr_debug, 0, 2);
    CMD4(CCC_Float, "r__fsr_velocity_factor", &ps_r__fsr_tuning[0], 0.f, 1.f);
    CMD4(CCC_Float, "r__fsr_reactive_scale", &ps_r__fsr_tuning[1], 0.f, 10.f);
    CMD4(CCC_Float, "r__fsr_shading_scale", &ps_r__fsr_tuning[2], 0.f, 10.f);
    CMD4(CCC_Float, "r__fsr_accumulation", &ps_r__fsr_tuning[3], 0.f, 1.f);
    CMD4(CCC_Float, "r__fsr_min_disocclusion", &ps_r__fsr_tuning[4], -1.f, 1.f);
    // Written by Ivan Danko, 2026-12-03: the Enhanced Shaders tonemap switch ( see above )
    // Створено (Ivan Danko, 2026-12-03): перемикач тонмапінгу Enhanced Shaders ( див. вище )
    CMD4(CCC_Integer, "ssfx_es_tonemap", &ps_ssfx_es_tonemap, 0, 1);
#endif

    //	Igor: just to test bug with rain/particles corruption
    CMD1(CCC_RestoreQuadIBData, "r_restore_quad_ib_data");
#ifdef DEBUG
#if RENDER != R_R1
    CMD1(CCC_BuildSSA, "build_ssa");
#endif
    CMD4(CCC_Integer, "r__lsleep_frames", &ps_r__LightSleepFrames, 4, 30);
    CMD4(CCC_Float, "r__ssa_glod_start", &ps_r__GLOD_ssa_start, 128, 512);
    CMD4(CCC_Float, "r__ssa_glod_end", &ps_r__GLOD_ssa_end, 16, 96);
    CMD4(CCC_Float, "r__wallmark_shift_pp", &ps_r__WallmarkSHIFT, 0.0f, 1.f);
    CMD4(CCC_Float, "r__wallmark_shift_v", &ps_r__WallmarkSHIFT_V, 0.0f, 1.f);
    CMD1(CCC_ModelPoolStat, "stat_models");
#endif // DEBUG
    CMD4(CCC_Float, "r__wallmark_ttl", &ps_r__WallmarkTTL, 1.0f, 5.f * 60.f);

    CMD4(CCC_Integer, "r__supersample", &ps_r__Supersample, 1, 8);

    Fvector tw_min, tw_max;

    CMD4(CCC_Float, "r__geometry_lod", &ps_r__LOD, 0.1f, 1.2f);
    //.	CMD4(CCC_Float,		"r__geometry_lod_pow",	&ps_r__LOD_Power,			0,		2
    //);

    //.	CMD4(CCC_Float,		"r__detail_density",	&ps_r__Detail_density,		.05f,	0.99f
    //);
    // Grass density. Monolith xrRender_console.cpp:1267 registers this over 0.04 .. 1.0; Infernis
    // clamped it to 0.2 .. 0.6, so two thirds of the donor's travel was unreachable and the slider
    // could neither thin the grass out nor fill a field. The bounds below are the donor's own.
    // The default stays 0.3 rather than the donor's 0.6: the grass radius here is 152 m instead of
    // the donor's 48 m, so doubling the density would triple the blade count over ten times the
    // area on a profile that never touched the slider. Anyone who wants 0.6 can reach it now.
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-10: the densest value is 0.18 ( was 0.04, the donor's ). His stress test 2026-12-10
    // ( 0.04, 250 m, Zaton ) put 20.8 M blades into the cache: 2042 MB, the grass drawn the old way, 9 FPS. His words:
    // "поставь в игре ограничение травы по густоте на 0,18 максимум, это играбельно и густота хорошая". The sliders
    // take the bounds from here; CCC_DetailDensity ( above ) turns a smaller value into 0.18
    // Змінено (Ivan Danko, 2026-12-10): найгустіше значення 0.18 ( було 0.04, як у донора ). Його стрес-тест 2026-12-10
    // ( 0.04, 250 м, Затон ) поклав у кеш 20,8 млн травинок: 2042 МБ, трава старим шляхом, 9 FPS. Його слова - вище.
    // Повзунки беруть межі звідси; CCC_DetailDensity ( вище ) робить менше значення рівним 0.18
    CMD4(CCC_DetailDensity, "r__detail_density", &ps_r__Detail_density, 0.18f, 1.0f);
#else
    // The other renderers: the game's own range, Infernis xrRender_console.cpp:637.
    CMD4(CCC_Float, "r__detail_density", &ps_r__Detail_density, .2f, 0.6f);
#endif

    // Screen Space Shaders. Grass height, Monolith xrRender_console.cpp:1269. Same bounds and
    // default as the donor. Like r__detail_density above it writes the variable the decompressor
    // reads, so a new value lands on every slot unpacked after the command, without a map reload.
    CMD4(CCC_Float, "r__detail_height", &ps_r__Detail_height, 0.5f, 2.0f);

    // Screen Space Shaders. Grass draw distance. Monolith exposes this as r__detail_radius and
    // rebuilds the whole grass cache for it; here the cache is a fixed 152 m and this shortens it,
    // which is the same thing to the player and needs no map reload. Upper bound is the cache.
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-07: the grass draw distance up to 250 m ( his request ): the R4 grass cache holds
    // 252 m now ( dm_size 126, DetailManager.h ); the default stays 152 m ( ps_r__Detail_radius above )
    // Змінено (Ivan Danko, 2026-12-07): дальність промальовування трави до 250 м ( на його прохання ): кеш трави R4
    // тепер тримає 252 м ( dm_size 126, DetailManager.h ); типове значення лишається 152 м ( ps_r__Detail_radius вище )
    CMD4(CCC_Float, "r__detail_radius", &ps_r__Detail_radius, 8.0f, 250.0f);
#else
    CMD4(CCC_Float, "r__detail_radius", &ps_r__Detail_radius, 8.0f, 152.0f);
#endif

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8c - the far grass thinning ( ps_r__detail_far_* above )
    // Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - проріджування далекої трави ( ps_r__detail_far_* вище )
    CMD4(CCC_Float, "r__detail_far_start", &ps_r__detail_far_start, 0.0f, 152.0f);
    CMD4(CCC_Float, "r__detail_far_density", &ps_r__detail_far_density, 0.1f, 1.0f);
    CMD4(CCC_Float, "r__detail_far_comp", &ps_r__detail_far_comp, 0.0f, 1.0f);
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b - the grass in the shadow passes ( ps_r__detail_shadow_cull above )
    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - трава в проходах тіней ( ps_r__detail_shadow_cull вище )
    CMD4(CCC_Integer, "r__detail_shadow_cull", &ps_r__detail_shadow_cull, 0, 1);
    // Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" ( ps_r__grass_gpu* above )
    // Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" ( ps_r__grass_gpu* вище )
    CMD4(CCC_Integer, "r__grass_gpu", &ps_r__grass_gpu, 0, 1);
    CMD4(CCC_Integer, "r__grass_gpu_hiz", &ps_r__grass_gpu_hiz, 0, 1);
    // Written by Ivan Danko, 2026-12-08: the measurement switch of the grass draws ( ps_r__grass_gpu_probe above )
    // Створено (Ivan Danko, 2026-12-08): перемикач заміру малювання трави ( ps_r__grass_gpu_probe вище )
    CMD2(CCC_GrassGpuProbe, "r__grass_gpu_probe", &ps_r__grass_gpu_probe);
#endif

    // Screen Space Shaders. Monolith xrRender_console.cpp:1712-1713. The first switches grass
    // casting shadows on, the second stops a blade shrinking as it fades out in the distance.
    CMD3(CCC_Mask, "r__enable_grass_shadow", &psDeviceFlags2, rsGrassShadow);
    CMD3(CCC_Mask, "r__no_scale_on_fade", &psDeviceFlags2, rsNoScale);

	CMD4(CCC_Float, "r__d_tree_w_amp", &ps_r__Tree_w_amp, .001f, 1.f);
    CMD4(CCC_Float, "r__d_tree_w_rot", &ps_r__Tree_w_rot, .01f, 100.f);
    CMD4(CCC_Float, "r__d_tree_w_speed", &ps_r__Tree_w_speed, 1.0f, 10.f);
	tw_min.set(EPS, EPS, EPS);
    tw_max.set(2, 2, 2);
    CMD4(CCC_Vector3, "r__d_tree_wave", &ps_r__Tree_Wave, tw_min, tw_max);

#ifdef DEBUG
    CMD4(CCC_Float, "r__detail_l_ambient", &ps_r__Detail_l_ambient, .5f, .95f);
    CMD4(CCC_Float, "r__detail_l_aniso", &ps_r__Detail_l_aniso, .1f, .5f);

#endif // DEBUG

    CMD2(CCC_tf_Aniso, "r__tf_aniso", &ps_r__tf_Anisotropic); //	{1..16}

    // R1
    CMD4(CCC_Float, "r1_ssa_lod_a", &ps_r1_ssaLOD_A, 16, 96);
    CMD4(CCC_Float, "r1_ssa_lod_b", &ps_r1_ssaLOD_B, 16, 64);
    CMD4(CCC_Float, "r1_lmodel_lerp", &ps_r1_lmodel_lerp, 0, 0.333f);
    CMD2(CCC_tf_MipBias, "r1_tf_mipbias", &ps_r1_tf_Mipbias); //	{-3 +3}
    CMD3(CCC_Mask, "r1_dlights", &ps_r1_flags, R1FLAG_DLIGHTS);
    CMD4(CCC_Float, "r1_dlights_clip", &ps_r1_dlights_clip, 10.f, 150.f);
    CMD4(CCC_Float, "r1_pps_u", &ps_r1_pps_u, -1.f, +1.f);
    CMD4(CCC_Float, "r1_pps_v", &ps_r1_pps_v, -1.f, +1.f);

    // R1-specific
    CMD4(CCC_Integer, "r1_glows_per_frame", &ps_r1_GlowsPerFrame, 2, 32);
    CMD3(CCC_Mask, "r1_detail_textures", &ps_r2_ls_flags, R1FLAG_DETAIL_TEXTURES);

    CMD4(CCC_Float, "r1_fog_luminance", &ps_r1_fog_luminance, 0.2f, 5.f);

    // Software Skinning
    // 0 - disabled (renderer can override)
    // 1 - enabled
    // 2 - forced hardware skinning (renderer can not override)
    CMD4(CCC_Integer, "r1_software_skinning", &ps_r1_SoftwareSkinning, 0, 2);

    // R2
    CMD4(CCC_Float, "r2_ssa_lod_a", &ps_r2_ssaLOD_A, 16, 96);
    CMD4(CCC_Float, "r2_ssa_lod_b", &ps_r2_ssaLOD_B, 32, 64);
    CMD2(CCC_tf_MipBias, "r2_tf_mipbias", &ps_r2_tf_Mipbias);

    // R2-specific
    CMD2(CCC_R2GM, "r2em", &ps_r2_gmaterial);
    CMD3(CCC_Mask, "r2_tonemap", &ps_r2_ls_flags, R2FLAG_TONEMAP);
    CMD4(CCC_Float, "r2_tonemap_middlegray", &ps_r2_tonemap_middlegray, 0.0f, 2.0f);
    CMD4(CCC_Float, "r2_tonemap_adaptation", &ps_r2_tonemap_adaptation, 0.01f, 10.0f);
    CMD4(CCC_Float, "r2_tonemap_lowlum", &ps_r2_tonemap_low_lum, 0.0001f, 1.0f);
    CMD4(CCC_Float, "r2_tonemap_amount", &ps_r2_tonemap_amount, 0.0000f, 1.0f);
    CMD4(CCC_Float, "r2_ls_bloom_kernel_scale", &ps_r2_ls_bloom_kernel_scale, 0.5f, 2.f);
    CMD4(CCC_Float, "r2_ls_bloom_kernel_g", &ps_r2_ls_bloom_kernel_g, 1.f, 7.f);
    CMD4(CCC_Float, "r2_ls_bloom_kernel_b", &ps_r2_ls_bloom_kernel_b, 0.01f, 1.f);
    CMD4(CCC_Float, "r2_ls_bloom_threshold", &ps_r2_ls_bloom_threshold, 0.f, 1.f);
    CMD4(CCC_Float, "r2_ls_bloom_speed", &ps_r2_ls_bloom_speed, 0.f, 100.f);
    CMD3(CCC_Mask, "r2_ls_bloom_fast", &ps_r2_ls_flags, R2FLAG_FASTBLOOM);
    CMD4(CCC_Float, "r2_ls_dsm_kernel", &ps_r2_ls_dsm_kernel, .1f, 3.f);
    CMD4(CCC_Float, "r2_ls_psm_kernel", &ps_r2_ls_psm_kernel, .1f, 3.f);
    CMD4(CCC_Float, "r2_ls_ssm_kernel", &ps_r2_ls_ssm_kernel, .1f, 3.f);
    // Screen Space Shaders: the upper limit is the donor's 3, not stock CoP's 1. The author's
    // "shadow LOD quality" slider runs 0.5 .. 3 and with the old limit everything above 1 was
    // refused by the console. The value is only a multiplier in Light_Render_Direct_ComputeXFS
    // and the resulting size is clamped to ssfx_shadows there, same as in the donor.
#if RENDER == R_R4
    CMD4(CCC_Float, "r2_ls_squality", &ps_r2_ls_squality, .5f, 3.f);
#else
    // The other renderers: the game's own range, Infernis xrRender_console.cpp:697.
    CMD4(CCC_Float, "r2_ls_squality", &ps_r2_ls_squality, .5f, 1.f);
#endif

#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-06: DX11 has no z-prefill ( always off, r4_R_render.cpp ), so "r2_zfill" and
    // "r2_zfill_depth" are not registered: an old line of a settings file only gets "! Unknown command" in the log
    // ( XR_IOConsole.cpp ).
    // Змінено (Ivan Danko, 2026-12-06): у DX11 немає попереднього заповнення глибини ( завжди вимкнене,
    // r4_R_render.cpp ), тому "r2_zfill" і "r2_zfill_depth" не реєструються: старий рядок файлу налаштувань лише
    // дає в журналі "! Unknown command" ( XR_IOConsole.cpp ).
#else
    CMD3(CCC_Mask, "r2_zfill", &ps_r2_ls_flags, R2FLAG_ZFILL);
    CMD4(CCC_Float, "r2_zfill_depth", &ps_r2_zfill, .001f, .5f);
#endif
    CMD3(CCC_Mask, "r2_allow_r1_lights", &ps_r2_ls_flags, R2FLAG_R1LIGHTS);

    //- Mad Max
    CMD4(CCC_Float, "r2_gloss_factor", &ps_r2_gloss_factor, .0f, 10.f);
    // Ported from Monolith xrRender_console.cpp:1343, same range.
    CMD4(CCC_Float, "r2_gloss_min", &ps_r2_gloss_min, .001f, 1.0f);
//- Mad Max

#ifdef DEBUG
    CMD3(CCC_Mask, "r2_use_nvdbt", &ps_r2_ls_flags, R2FLAG_USE_NVDBT);
    CMD3(CCC_Mask, "r2_mt", &ps_r2_ls_flags, R2FLAG_EXP_MT_CALC);
#endif // DEBUG

    CMD3(CCC_Mask, "r2_sun", &ps_r2_ls_flags, R2FLAG_SUN);
    CMD3(CCC_Mask, "r2_sun_details", &ps_r2_ls_flags, R2FLAG_SUN_DETAILS);
    CMD3(CCC_Mask, "r2_sun_focus", &ps_r2_ls_flags, R2FLAG_SUN_FOCUS);
    //	CMD3(CCC_Mask,		"r2_sun_static",		&ps_r2_ls_flags,
    //R2FLAG_SUN_STATIC); 	CMD3(CCC_Mask,		"r2_exp_splitscene",	&ps_r2_ls_flags,
    //R2FLAG_EXP_SPLIT_SCENE); 	CMD3(CCC_Mask,		"r2_exp_donttest_uns",	&ps_r2_ls_flags,
    //R2FLAG_EXP_DONT_TEST_UNSHADOWED);
    CMD3(CCC_Mask, "r2_exp_donttest_shad", &ps_r2_ls_flags, R2FLAG_EXP_DONT_TEST_SHADOWED);

    CMD3(CCC_Mask, "r2_sun_tsm", &ps_r2_ls_flags, R2FLAG_SUN_TSM);
    CMD4(CCC_Float, "r2_sun_tsm_proj", &ps_r2_sun_tsm_projection, .001f, 0.8f);
    CMD4(CCC_Float, "r2_sun_tsm_bias", &ps_r2_sun_tsm_bias, -0.5, +0.5);
    CMD4(CCC_Float, "r2_sun_near", &ps_r2_sun_near, 1.f, 50.f);
#if RENDER != R_R1
    CMD4(CCC_Float, "r2_sun_far", &OLES_SUN_LIMIT_27_01_07, 51.f, 180.f);
#endif
    CMD4(CCC_Float, "r2_sun_near_border", &ps_r2_sun_near_border, .5f, 1.0f);
    CMD4(CCC_Float, "r2_sun_depth_far_scale", &ps_r2_sun_depth_far_scale, 0.5, 1.5);
    CMD4(CCC_Float, "r2_sun_depth_far_bias", &ps_r2_sun_depth_far_bias, -0.5, +0.5);
    CMD4(CCC_Float, "r2_sun_depth_near_scale", &ps_r2_sun_depth_near_scale, 0.5, 1.5);
    CMD4(CCC_Float, "r2_sun_depth_near_bias", &ps_r2_sun_depth_near_bias, -0.5, +0.5);
    CMD4(CCC_Float, "r2_sun_lumscale", &ps_r2_sun_lumscale, -1.0, +3.0);
    CMD4(CCC_Float, "r2_sun_lumscale_hemi", &ps_r2_sun_lumscale_hemi, 0.0, +3.0);
    CMD4(CCC_Float, "r2_sun_lumscale_amb", &ps_r2_sun_lumscale_amb, 0.0, +3.0);

    CMD3(CCC_Mask, "r2_aa", &ps_r2_ls_flags, R2FLAG_AA);
    CMD4(CCC_Float, "r2_aa_kernel", &ps_r2_aa_kernel, 0.3f, 0.7f);
    CMD4(CCC_Float, "r2_mblur", &ps_r2_mblur, 0.0f, 1.0f);

    CMD3(CCC_Mask, "r2_gi", &ps_r2_ls_flags, R2FLAG_GI);
    CMD4(CCC_Float, "r2_gi_clip", &ps_r2_GI_clip, EPS, 0.1f);
    CMD4(CCC_Integer, "r2_gi_depth", &ps_r2_GI_depth, 1, 5);
    CMD4(CCC_Integer, "r2_gi_photons", &ps_r2_GI_photons, 8, 256);
    CMD4(CCC_Float, "r2_gi_refl", &ps_r2_GI_refl, EPS_L, 0.99f);

    CMD4(CCC_Integer, "r2_wait_sleep", &ps_r2_wait_sleep, 0, 1);

#ifndef MASTER_GOLD
    CMD4(CCC_Integer, "r2_dhemi_count", &ps_r2_dhemi_count, 4, 25);
    CMD4(CCC_Float, "r2_dhemi_sky_scale", &ps_r2_dhemi_sky_scale, 0.0f, 100.f);
    CMD4(CCC_Float, "r2_dhemi_light_scale", &ps_r2_dhemi_light_scale, 0, 100.f);
    CMD4(CCC_Float, "r2_dhemi_light_flow", &ps_r2_dhemi_light_flow, 0, 1.f);
    CMD4(CCC_Float, "r2_dhemi_smooth", &ps_r2_lt_smooth, 0.f, 10.f);
    CMD3(CCC_Mask, "rs_hom_depth_draw", &ps_r2_ls_flags_ext, R_FLAGEXT_HOM_DEPTH_DRAW);
    CMD3(CCC_Mask, "r2_shadow_cascede_zcul", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_ZCULLING);
    CMD3(CCC_Mask, "r2_shadow_cascede_old", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_OLD);

#endif // DEBUG

    CMD4(CCC_Float, "r2_ls_depth_scale", &ps_r2_ls_depth_scale, 0.5, 1.5);
    CMD4(CCC_Float, "r2_ls_depth_bias", &ps_r2_ls_depth_bias, -0.5, +0.5);

    CMD4(CCC_Float, "r2_parallax_h", &ps_r2_df_parallax_h, .0f, .5f);
    //	CMD4(CCC_Float,		"r2_parallax_range",	&ps_r2_df_parallax_range,	5.0f,	175.0f
    //);

    CMD4(CCC_Float, "r2_slight_fade", &ps_r2_slight_fade, .2f, 1.f);

    tw_min.set(0, 0, 0);
    tw_max.set(1, 1, 1);
    CMD4(CCC_Vector3, "r2_aa_break", &ps_r2_aa_barier, tw_min, tw_max);

    tw_min.set(0, 0, 0);
    tw_max.set(1, 1, 1);
    CMD4(CCC_Vector3, "r2_aa_weight", &ps_r2_aa_weight, tw_min, tw_max);

    //	Igor: Depth of field
    tw_min.set(-10000, -10000, 0);
    tw_max.set(10000, 10000, 10000);
    CMD4(CCC_Dof, "r2_dof", &ps_r2_dof, tw_min, tw_max);
    CMD4(CCC_DofNear, "r2_dof_near", &ps_r2_dof.x, tw_min.x, tw_max.x);
    CMD4(CCC_DofFocus, "r2_dof_focus", &ps_r2_dof.y, tw_min.y, tw_max.y);
    CMD4(CCC_DofFar, "r2_dof_far", &ps_r2_dof.z, tw_min.z, tw_max.z);

    CMD4(CCC_Float, "r2_dof_kernel", &ps_r2_dof_kernel_size, .0f, 10.f);
    CMD4(CCC_Float, "r2_dof_sky", &ps_r2_dof_sky, -10000.f, 10000.f);
    CMD3(CCC_Mask, "r2_dof_enable", &ps_r2_ls_flags, R2FLAG_DOF);

    //	float		ps_r2_dof_near			= 0.f;					//
    //0.f 	float		ps_r2_dof_focus			= 1.4f;
    //// 1.4f

    CMD3(CCC_Mask, "r2_volumetric_lights", &ps_r2_ls_flags, R2FLAG_VOLUMETRIC_LIGHTS);
    //	CMD3(CCC_Mask,		"r2_sun_shafts",				&ps_r2_ls_flags,
    //R2FLAG_SUN_SHAFTS);
    CMD3(CCC_Token, "r2_sun_shafts", &ps_r_sun_shafts, qsun_shafts_token);
    CMD3(CCC_Token, "r2_sunshafts_mode", &ps_sunshafts_mode, sunshafts_mode_token);
    CMD4(CCC_Float, "r2_ss_sunshafts_length", &ps_r2_ss_sunshafts_length, .2f, 1.5f);
    CMD4(CCC_Float, "r2_ss_sunshafts_radius", &ps_r2_ss_sunshafts_radius, .5f, 2.f);
    CMD3(CCC_SSAO_Mode, "r2_ssao_mode", &ps_r_ssao_mode, qssao_mode_token);
    CMD3(CCC_Token, "r2_ssao", &ps_r_ssao, qssao_token);
    CMD3(CCC_Mask, "r2_ssao_blur", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_BLUR); // Need restart
    CMD3(CCC_Mask, "r2_ssao_opt_data", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_OPT_DATA); // Need
                                                                                      // restart
    CMD3(CCC_Mask, "r2_ssao_half_data", &ps_r2_ls_flags_ext,
         R2FLAGEXT_SSAO_HALF_DATA);                                           // Need restart
    CMD3(CCC_Mask, "r2_ssao_hbao", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_HBAO); // Need restart
    CMD3(CCC_Mask, "r2_ssao_hdao", &ps_r2_ls_flags_ext, R2FLAGEXT_SSAO_HDAO); // Need restart
    CMD3(CCC_Mask, "r4_enable_tessellation", &ps_r2_ls_flags_ext,
         R2FLAGEXT_ENABLE_TESSELLATION);                                      // Need restart
    CMD3(CCC_Mask, "r4_wireframe", &ps_r2_ls_flags_ext, R2FLAGEXT_WIREFRAME); // Need restart
    CMD3(CCC_Mask, "r2_steep_parallax", &ps_r2_ls_flags, R2FLAG_STEEP_PARALLAX);
    CMD3(CCC_Mask, "r2_detail_bump", &ps_r2_ls_flags, R2FLAG_DETAIL_BUMP);
    CMD3(CCC_Mask, "r2_raindrops", &ps_r2_rain_drops_flags, R2FLAG_RAIN_DROPS);
    CMD3(CCC_Mask, "r2_rain_drops_control", &ps_r2_rain_drops_flags, R2FLAG_RAIN_DROPS_CONTROL);
    CMD4(CCC_Float, "r2_rain_drops_intensity", &ps_r2_rain_drops_intensity, 0.f, 1.f);
    CMD4(CCC_Float, "r2_rain_drops_speed", &ps_r2_rain_drops_speed, 0.8f, 5.f);

    CMD3(CCC_Token, "r2_sun_quality", &ps_r_sun_quality, qsun_quality_token);

    //	Igor: need restart
    CMD3(CCC_Mask, "r2_soft_water", &ps_r2_ls_flags, R2FLAG_SOFT_WATER);
    CMD3(CCC_Mask, "r2_soft_particles", &ps_r2_ls_flags, R2FLAG_SOFT_PARTICLES);

    // CMD3(CCC_Mask,		"r3_msaa",						&ps_r2_ls_flags,
    // R3FLAG_MSAA);
    CMD3(CCC_Token, "r3_msaa", &ps_r3_msaa, qmsaa_token);
    // CMD3(CCC_Mask,		"r3_msaa_hybrid",				&ps_r2_ls_flags,
    // R3FLAG_MSAA_HYBRID);  CMD3(CCC_Mask,		"r3_msaa_opt",
    // &ps_r2_ls_flags,			R3FLAG_MSAA_OPT);
    CMD3(CCC_Mask, "r3_gbuffer_opt", &ps_r2_ls_flags, R3FLAG_GBUFFER_OPT);
    CMD3(CCC_Mask, "r3_use_dx10_1", &ps_r2_ls_flags, (u32)R3FLAG_USE_DX10_1);
    // CMD3(CCC_Mask,		"r3_msaa_alphatest",			&ps_r2_ls_flags,
    // (u32)R3FLAG_MSAA_ALPHATEST);
    CMD3(CCC_Token, "r3_msaa_alphatest", &ps_r3_msaa_atest, qmsaa__atest_token);
    CMD3(CCC_Token, "r3_minmax_sm", &ps_r3_minmax_sm, qminmax_sm_token);

//	Allow real-time fog config reload
#if (RENDER == R_R3) || (RENDER == R_R4)
#ifdef DEBUG
    CMD1(CCC_Fog_Reload, "r3_fog_reload");
#endif //	DEBUG
#endif //	(RENDER == R_R3) || (RENDER == R_R4)

    CMD3(CCC_Mask, "r3_dynamic_wet_surfaces", &ps_r2_ls_flags, R3FLAG_DYN_WET_SURF);
    CMD4(CCC_Float, "r3_dynamic_wet_surfaces_near", &ps_r3_dyn_wet_surf_near, 10, 70);
    CMD4(CCC_Float, "r3_dynamic_wet_surfaces_far", &ps_r3_dyn_wet_surf_far, 30, 100);
    CMD4(CCC_Integer, "r3_dynamic_wet_surfaces_sm_res", &ps_r3_dyn_wet_surf_sm_res, 64, 2048);

    CMD3(CCC_Mask, "r3_volumetric_smoke", &ps_r2_ls_flags, R3FLAG_VOLUMETRIC_SMOKE);
    CMD1(CCC_memory_stats, "render_memory_stats");

    //	CMD3(CCC_Mask,		"r2_sun_ignore_portals",		&ps_r2_ls_flags,
    //R2FLAG_SUN_IGNORE_PORTALS);

    // Screen Space Shaders commands are registered by xrEngine, next to their definitions. This one
    // lives here because it has to re-init the sun cascades.
    CMD4(CCC_ssfx_cascades, "ssfx_shadow_cascades", &ps_ssfx_shadow_cascades,
         Fvector3().set(1.0f, 1.0f, 1.0f), Fvector3().set(300, 300, 300));

    // Screen Space Shaders: the settings-page controls whose variables live in this module. What
    // these commands are, and the rest of them, is in xrEngine\xr_ioc_cmd.cpp.

    // --- shadows - ssfx_shadows_mcm.script
#if RENDER == R_R4
    CMD4(CCC_Float, "ssfx_ui_shw_lod_quality", &ps_r2_ls_squality, 0.5f, 3.0f); // lod_quality
#else
    // The other renderers: it writes r2_ls_squality, so the game's range of that, as above.
    CMD4(CCC_Float, "ssfx_ui_shw_lod_quality", &ps_r2_ls_squality, 0.5f, 1.0f); // lod_quality
#endif

    // --- shw_cascades - ssfx_shadow_cascades_mcm.script
    // size_1 ( range limited: ssfx_shadow_cascades.script:47-51 )
    CMD4(CCC_ssfx_ui_cascade, "ssfx_ui_cas_size_1", &ps_ssfx_shadow_cascades.x, 10.0f, 30.0f);
    // size_2 ( range limited: ssfx_shadow_cascades.script:53-57 )
    CMD4(CCC_ssfx_ui_cascade, "ssfx_ui_cas_size_2", &ps_ssfx_shadow_cascades.y, 40.0f, 110.0f);
    // size_3 ( range limited: ssfx_shadow_cascades.script:59-63 )
    CMD4(CCC_ssfx_ui_cascade, "ssfx_ui_cas_size_3", &ps_ssfx_shadow_cascades.z, 120.0f, 300.0f);

    // --- ssfx_wet_surf - ssfx_wetness_mcm.script
    // cover_res ( list ids run through 'pow(2, X + 6)' )
    CMD3(CCC_ssfx_ui_list_i, "ssfx_ui_wet_cover_res", &ps_r3_dyn_wet_surf_sm_res,
         tok_wet_cover_res);
    // cover_distance
    CMD4(CCC_Float, "ssfx_ui_wet_cover_distance", &ps_r3_dyn_wet_surf_far, 30.0f, 100.0f);
}

void xrRender_apply_tf() {
    Console->Execute("r__tf_aniso");
#if RENDER == R_R1
    Console->Execute("r1_tf_mipbias");
#else
    Console->Execute("r2_tf_mipbias");
#endif
}

#endif
