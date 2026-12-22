#pragma once

#include "xrRenderCommon/ColorMapManager.h"

class light;
class light_Package; // Screen Space Shaders: phase_ssfx_sss_ext takes it by reference

//#define DU_SPHERE_NUMVERTEX 92
//#define DU_SPHERE_NUMFACES	180
//#define DU_CONE_NUMVERTEX	18
//#define DU_CONE_NUMFACES	32
//	no less than 2
#define VOLUMETRIC_SLICES 100

class CRenderTarget : public IRender_Target {
private:
    u32 dwWidth;
    u32 dwHeight;
    u32 dwAccumulatorClearMark;

public:
    enum eStencilOptimizeMode {
        SO_Light = 0, //	Default
        SO_Combine,   //	Default
    };

    u32 dwLightMarkerID;
    //
    IBlender* b_occq;
    IBlender* b_accum_mask;
    IBlender* b_accum_direct;
    IBlender* b_accum_point;
    IBlender* b_accum_spot;
    IBlender* b_accum_reflected;
    IBlender* b_bloom;
    IBlender* b_luminance;
    IBlender* b_combine;
    IBlender* b_postprocess_msaa;
    IBlender* b_bloom_msaa;
    IBlender* b_combine_msaa[8];
    IBlender* b_accum_mask_msaa[8];
    IBlender* b_accum_spot_msaa[8];
    IBlender* b_accum_direct_msaa[8];
    IBlender* b_accum_direct_volumetric_msaa[8];
    IBlender* b_accum_direct_volumetric_sun_msaa[8];
    IBlender* b_accum_volumetric_msaa[8];
    IBlender* b_accum_point_msaa[8];
    IBlender* b_accum_reflected_msaa[8];
    IBlender* b_ssao;
    IBlender* b_ssao_msaa[8];

    // OGSE screen-space sun shafts
    IBlender* b_sunshafts;

    // compute shader for hdao
    IBlender* b_hdao_cs;
    IBlender* b_hdao_msaa_cs;

    // Screen Space Shaders
    IBlender* b_ssfx_ssr;
    IBlender* b_ssfx_volumetric_blur;
    IBlender* b_ssfx_ao;
    IBlender* b_ssfx_sss;
    IBlender* b_ssfx_sss_ext;
    IBlender* b_ssfx_rain;
    IBlender* b_ssfx_water_blur;
    IBlender* b_ssfx_motion_blur;
    IBlender* b_ssfx_fog_scattering;
    IBlender* b_ssfx_taa;
    IBlender* b_ssfx_bloom;
    IBlender* b_ssfx_bloom_lens;
    IBlender* b_ssfx_bloom_downsample;
    IBlender* b_ssfx_bloom_upsample;
    IBlender* b_blur; // Monolith's blur chain: feeds the SSFX bloom and depth of field
    IBlender* b_dof;  // depth of field, runs the SSFX depth_of_field.ps

#ifdef DEBUG
    struct dbg_line_t {
        Fvector P0, P1;
        u32 color;
    };
    xr_vector<std::pair<Fsphere, Fcolor>> dbg_spheres;
    xr_vector<dbg_line_t> dbg_lines;
    xr_vector<Fplane> dbg_planes;
#endif

    // MRT-path
    ref_rt rt_Depth;       // Z-buffer like - initial depth
    ref_rt rt_MSAADepth;   // z-buffer for MSAA deferred shading
    ref_rt rt_Generic_0_r; // MRT generic 0
    ref_rt rt_Generic_1_r; // MRT generic 1
    ref_rt rt_Generic;
    ref_rt rt_Position; // 64bit,	fat	(x,y,z,?)				(eye-space)
    ref_rt rt_Normal;   // 64bit,	fat	(x,y,z,hemi)			(eye-space)
    ref_rt rt_Color;    // 64/32bit,fat	(r,g,b,specular-gloss)	(or decompressed MET-8-8-8-8)

    //
    ref_rt rt_Accumulator;      // 64bit		(r,g,b,specular)
    ref_rt rt_Accumulator_temp; // only for HW which doesn't feature fp16 blend
    ref_rt
        rt_Generic_0; // 32bit		(r,g,b,a)				// post-process,
                      // intermidiate results, etc.
    ref_rt
        rt_Generic_1; // 32bit		(r,g,b,a)				// post-process,
                      // intermidiate results, etc.
    ref_rt rt_ScopeLens; // separate world view copied before drawing the main HUD
    STextureList m_scopeLensEmptyTextures; // destroyed with the target, before the resource manager
    void CaptureScopeLens();
    //	Igor: for volumetric lights
    ref_rt
        rt_Generic_2; // 32bit		(r,g,b,a)				// post-process,
                      // intermidiate results, etc.
    ref_rt rt_Bloom_1; // 32bit, dim/4	(r,g,b,?)
    ref_rt rt_Bloom_2; // 32bit, dim/4	(r,g,b,?)
    ref_rt rt_LUM_64;  // 64bit, 64x64,	log-average in all components
    ref_rt rt_LUM_8;   // 64bit, 8x8,		log-average in all components

    ref_rt rt_LUM_pool[CHWCaps::MAX_GPUS * 2]; // 1xfp32,1x1,		exp-result -> scaler
    ref_texture t_LUM_src;                     // source
    ref_texture t_LUM_dest;                    // destination & usage for current frame

    // env
    ref_texture t_envmap_0; // env-0
    ref_texture t_envmap_1; // env-1

    // smap
    ref_rt rt_smap_surf;         // 32bit,		color
    ref_rt rt_smap_depth;        // 24(32) bit,	depth
    ref_rt rt_smap_depth_minmax; //	is used for min/max sm
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 ( "r__smap_pair" ) - the second lamp shadow atlas
    // ( made at the first smap_pair_swap )
    // Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 ( "r__smap_pair" ) - другий атлас тіней ламп
    // ( створюється при першому smap_pair_swap )
    ref_rt rt_smap_depth2;
                                 //	TODO: DX10: CHeck if we need old-style SMAP
                                 //	IDirect3DSurface9*			rt_smap_ZB;		//

    // Screen Space Shaders
    ref_rt rt_Generic_temp; // scene copy handed to the SSR pass
    ref_rt rt_ssfx;
    ref_rt rt_ssfx_temp;
    ref_rt rt_ssfx_temp2;
    ref_rt rt_ssfx_temp3;
    ref_rt rt_ssfx_accum;
    ref_rt rt_ssfx_ao;
    ref_rt rt_ssfx_il;
    ref_rt rt_ssfx_prevPos;
    ref_rt rt_ssfx_water_waves;
    ref_rt rt_ssfx_bloom1;
    ref_rt rt_ssfx_bloom_emissive;
    ref_rt rt_ssfx_bloom_lens;
    ref_rt rt_ssfx_bloom_tmp2;
    ref_rt rt_ssfx_bloom_tmp4;
    ref_rt rt_ssfx_bloom_tmp8;
    ref_rt rt_ssfx_bloom_tmp16;
    ref_rt rt_ssfx_bloom_tmp32;
    ref_rt rt_ssfx_bloom_tmp64;
    ref_rt rt_ssfx_bloom_tmp32_2;
    ref_rt rt_ssfx_bloom_tmp16_2;
    ref_rt rt_ssfx_bloom_tmp8_2;
    ref_rt rt_ssfx_bloom_tmp4_2;
    ref_rt rt_ssfx_motion_vectors; // xy velocity, z HUD mask, w TAA/flora mask

    ref_rt rt_ssfx_ssr;            // SSR accumulator, read back as the previous frame
    ref_rt rt_ssfx_water;          // water accumulator
    ref_rt rt_ssfx_sss;            // sun shadow occlusion
    ref_rt rt_ssfx_sss_ext;        // omni/spot shadow occlusion, slots 0..3
    ref_rt rt_ssfx_sss_ext2;       // omni/spot shadow occlusion, slots 4..7
    ref_rt rt_ssfx_sss_tmp;        // SSS scratch
    ref_rt rt_ssfx_rain;           // rain refraction buffer
    ref_rt rt_ssfx_volumetric;     // volumetric light, spot/omni
    ref_rt rt_ssfx_volumetric_tmp; // volumetric blur scratch
    ref_rt rt_ssfx_taa;            // TAA motion vectors
    ref_rt rt_ssfx_prev_frame;     // TAA history

    // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 ( "r__vol_depth_cut", r4_rendertarget_phase_ssfx.cpp
    // ssfx_volumetric_depth_fill ) - the 1/8 depth buffer of the lamps' volumetric light ( only with the SSS
    // volumetric and without MSAA ); ssfx_vol_cut = the mode the fill of this view chose ( 0 = no depth buffer );
    // the rest = the test of mode 2 ( a CPU copy of rt_ssfx_volumetric and its counters )
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 ( "r__vol_depth_cut", r4_rendertarget_phase_ssfx.cpp
    // ssfx_volumetric_depth_fill ) - буфер глибини 1/8 об'ємного світла ламп ( лише з об'ємним світлом SSS і без
    // MSAA ); ssfx_vol_cut = режим, який вибрало заповнення цього виду ( 0 = без буфера глибини ); решта =
    // перевірка режиму 2 ( копія rt_ssfx_volumetric для процесора і її лічильники )
    ref_rt rt_ssfx_volumetric_depth;
    int ssfx_vol_cut = 0;
    ID3DTexture2D* ssfx_vol_test_copy = nullptr;
    u32 ssfx_vol_test_frame = 0, ssfx_vol_test_reads = 0, ssfx_vol_test_values = 0;
    u32 ssfx_vol_test_bad = 0, ssfx_vol_test_inf = 0;
    float ssfx_vol_test_max = 0.0f;

    // Written by Ivan Danko, 2026-12-08: the sleep of the SSS lamp passes ( phase_ssfx_sss_ext ) - frames in a row
    // with all 4 slots of a set empty ( [0] = slots 0-3, [1] = slots 4-7 ), and "rt_ssfx_sss_tmp holds the cleared
    // 1". A new CRenderTarget ( device reset ) starts from zero, so the passes run until a set is idle again
    // Створено (Ivan Danko, 2026-12-08): сон проходів ламп SSS ( phase_ssfx_sss_ext ) - кадри поспіль, у яких усі
    // 4 слоти набору порожні ( [0] = слоти 0-3, [1] = слоти 4-7 ), і "rt_ssfx_sss_tmp містить очищену 1". Новий
    // CRenderTarget ( скидання пристрою ) починає з нуля, тож проходи працюють, доки набір знову не простоїть ліміт
    u32 ssfx_sss_ext_idle_frames[2] = { 0, 0 };
    bool ssfx_sss_ext_tmp_is_one = false;

    // Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 ( "r__lamp_shadow_cut",
    // r4_rendertarget_accum_spot.cpp lamp_shadow_cut_test ) - the test of mode 2: a target of the accumulator's size,
    // its view, its 3 CPU copies ( mode 1, mode 0, the test map ) and the counters; made only in mode 2
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 ( "r__lamp_shadow_cut",
    // r4_rendertarget_accum_spot.cpp lamp_shadow_cut_test ) - перевірка режиму 2: буфер розміру накопичувача, його
    // вигляд, 3 його копії для процесора ( режим 1, режим 0, карта перевірки ) і лічильники; створюються лише в
    // режимі 2
    ID3DTexture2D* lsc_test_rt = nullptr;
    ID3DRenderTargetView* lsc_test_rtv = nullptr;
    ID3DTexture2D* lsc_test_copy[3] = { nullptr, nullptr, nullptr };
    u32 lsc_test_frame = 0, lsc_test_lamp = 0, lsc_test_turn = 0, lsc_test_runs = 0;
    bool lsc_test_done = false;
    u64 lsc_test_pixels = 0, lsc_test_skipped = 0, lsc_test_diff = 0;

    // Blur chain. phase_blur fills all six every frame; the SSFX bloom and depth of field read
    // blur_2, and the SSFX fog scattering renders its own blur into blur_4 and blur_2 before that.
    ref_rt rt_blur_h_2, rt_blur_2;
    ref_rt rt_blur_h_4, rt_blur_4;
    ref_rt rt_blur_h_8, rt_blur_8;

    ref_rt rt_dof; // depth of field scratch

    ref_shader s_ssfx_water;
    ref_shader s_ssfx_water_blur;
    ref_shader s_ssfx_water_ssr;
    ref_shader s_ssfx_ao;

    //	Reprojection matrices for the temporal AO/IL accumulators
    Fmatrix Matrix_previous, Matrix_current;
    Fvector3 Position_previous;

    //	Igor: for async screenshots
    ID3DTexture2D* t_ss_async; // 32bit		(r,g,b,a) is situated in the system memory

    // Textures
    ID3DTexture3D* t_material_surf;
    ref_texture t_material;

    ID3DTexture2D* t_noise_surf[TEX_jitter_count];
    ref_texture t_noise[TEX_jitter_count];
    ID3DTexture2D* t_noise_surf_mipped;
    ref_texture t_noise_mipped;

private:
    // OCCq

    ref_shader s_occq;

    // SSAO
    ref_rt rt_ssao_temp;
    ref_rt rt_half_depth;
    ref_shader s_ssao;
    ref_shader s_ssao_msaa[8];
    ref_shader s_hdao_cs;
    ref_shader s_hdao_cs_msaa;

    // OGSE screen-space sun shafts. Created next to rt_Generic_2, under advancedpp.
    ref_rt rt_sunshafts_0; // ss0
    ref_rt rt_sunshafts_1; // ss1
    ref_shader s_sunshafts;

    // Accum
    ref_shader s_accum_mask;
    ref_shader s_accum_direct;
    ref_shader s_accum_direct_volumetric;
    ref_shader s_accum_direct_volumetric_minmax;
    ref_shader s_accum_point;
    ref_shader s_accum_spot;
    ref_shader s_accum_reflected;
    ref_shader s_accum_volume;

    //	generate min/max
    ref_shader s_create_minmax_sm;

    //	DX10 Rain
    ref_shader s_rain;

    ref_shader s_rain_msaa[8]; // up to 8 shaders for DX10.0 support
    ref_shader s_accum_direct_volumetric_msaa[8];
    ref_shader s_accum_mask_msaa[8];
    ref_shader s_accum_direct_msaa[8];
    ref_shader s_mark_msaa_edges;
    ref_shader s_accum_point_msaa[8];
    ref_shader s_accum_spot_msaa[8];
    ref_shader s_accum_reflected_msaa[8];
    ref_shader s_accum_volume_msaa[8];

    // Screen Space Shaders
    ref_shader s_ssfx_ssr;
    ref_shader s_ssfx_volumetric_blur;
    ref_shader s_ssfx_sss;
    ref_shader s_ssfx_sss_ext;
    ref_shader s_ssfx_rain;
    ref_shader s_ssfx_motion_blur;
    ref_shader s_ssfx_fog_scattering;
    ref_shader s_ssfx_taa;
    ref_shader s_ssfx_bloom;
    ref_shader s_ssfx_bloom_lens;
    ref_shader s_ssfx_bloom_downsample;
    ref_shader s_ssfx_bloom_upsample;
    ref_shader s_blur;
    ref_shader s_dof;

    ref_geom g_accum_point;
    ref_geom g_accum_spot;
    ref_geom g_accum_omnipart;
    ref_geom g_accum_volumetric;

    ID3DVertexBuffer* g_accum_point_vb;
    ID3DIndexBuffer* g_accum_point_ib;

    ID3DVertexBuffer* g_accum_omnip_vb;
    ID3DIndexBuffer* g_accum_omnip_ib;

    ID3DVertexBuffer* g_accum_spot_vb;
    ID3DIndexBuffer* g_accum_spot_ib;

    ID3DVertexBuffer* g_accum_volumetric_vb;
    ID3DIndexBuffer* g_accum_volumetric_ib;

    // Bloom
    ref_geom g_bloom_build;
    ref_geom g_bloom_filter;
    ref_shader s_bloom_dbg_1;
    ref_shader s_bloom_dbg_2;
    ref_shader s_bloom;
    ref_shader s_bloom_msaa;
    float f_bloom_factor;

    // Luminance
    ref_shader s_luminance;
    float f_luminance_adapt;

    // Combine
    ref_geom g_combine;
    ref_geom g_combine_VP; // xy=p,zw=tc
    ref_geom g_combine_2UV;
    ref_geom g_combine_cuboid;
    ref_geom g_aa_blur;
    ref_geom g_aa_AA;
    ref_shader s_combine_dbg_0;
    ref_shader s_combine_dbg_1;
    ref_shader s_combine_dbg_Accumulator;
    ref_shader s_combine;
    ref_shader s_combine_msaa[8];
    ref_shader s_combine_volumetric;
    ref_geom g_rain_drops;
    ref_shader s_rain_drops;

public:
    ref_shader s_postprocess;
    ref_shader s_postprocess_msaa;
    ref_geom g_postprocess;
    ref_shader s_menu;
    ref_geom g_menu;

private:
    float im_noise_time;
    u32 im_noise_shift_w;
    u32 im_noise_shift_h;

    float param_blur;
    float param_gray;
    float param_duality_h;
    float param_duality_v;
    float param_noise;
    float param_noise_scale;
    float param_noise_fps;
    u32 param_color_base;
    u32 param_color_gray;
    Fvector param_color_add;

    //	Color mapping
    float param_color_map_influence;
    float param_color_map_interpolate;
    ColorMapManager color_map_manager;

    //	Igor: used for volumetric lights
    bool m_bHasActiveVolumetric;
    // Screen Space Shaders: spot/omni volumetrics go to their own buffer and are cleared separately
    bool m_bHasActiveVolumetric_spot;

public:
    CRenderTarget();
    ~CRenderTarget();
    void accum_point_geom_create();
    void accum_point_geom_destroy();
    void accum_omnip_geom_create();
    void accum_omnip_geom_destroy();
    void accum_spot_geom_create();
    void accum_spot_geom_destroy();
    //	Igor: used for volumetric lights
    void accum_volumetric_geom_create();
    void accum_volumetric_geom_destroy();

    void u_stencil_optimize(eStencilOptimizeMode eSOM = SO_Light);
    void u_compute_texgen_screen(Fmatrix& dest);
    void u_compute_texgen_jitter(Fmatrix& dest);
    void u_setrt(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, const ref_rt& _4,
                 ID3DDepthStencilView* zb);
    void u_setrt(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, ID3DDepthStencilView* zb);
    void u_setrt(const ref_rt& _1, const ref_rt& _2, ID3DDepthStencilView* zb);
    void u_setrt(u32 W, u32 H, ID3DRenderTargetView* _1, ID3DRenderTargetView* _2,
                 ID3DRenderTargetView* _3, ID3DDepthStencilView* zb);
    void u_calc_tc_noise(Fvector2& p0, Fvector2& p1);
    void u_calc_tc_duality_ss(Fvector2& r0, Fvector2& r1, Fvector2& l0, Fvector2& l1);
    BOOL u_need_PP();
    bool u_need_CM();
    BOOL u_DBT_enable(float zMin, float zMax);
    void u_DBT_disable();

    void phase_scene_prepare();
    void phase_scene_begin();
    void phase_scene_end();
    void phase_occq();
    void phase_ssao();
    void phase_hdao();
    void phase_sunshafts();
    void phase_downsamp();
    void phase_wallmarks();
    void phase_smap_direct(light* L, u32 sub_phase);
    void phase_smap_direct_tsh(light* L, u32 sub_phase);
    void phase_smap_spot_clear();
    void phase_smap_spot(light* L);
    void phase_smap_spot_tsh(light* L);
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 - rt_smap_depth and rt_smap_depth2 swap their textures
    // Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 - rt_smap_depth і rt_smap_depth2 обмінюються текстурами
    void smap_pair_swap();
    void phase_accumulator();
    void phase_vol_accumulator();
    void PhaseRainDrops();
    void shadow_direct(light* L, u32 dls_phase);

    // Screen Space Shaders
    void set_viewport_size(ID3DDeviceContext* dev, float w, float h);
    void phase_ssfx_ssr();
    void phase_ssfx_volumetric_blur();
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design V1 ( "r__vol_depth_cut" ) - the fill of the 1/8 depth
    // buffer before a view's first lamp volumetric, and the test of mode 2 before the blur
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема V1 ( "r__vol_depth_cut" ) - заповнення буфера глибини 1/8
    // перед першим об'ємним світлом лампи у виді, і перевірка режиму 2 перед розмиттям
    void ssfx_volumetric_depth_fill();
    void ssfx_volumetric_depth_test();
    void phase_ssfx_water_blur();
    void phase_ssfx_water_waves();
    void phase_ssfx_sss();
    void phase_ssfx_sss_ext(light_Package& LP);
    void phase_ssfx_fog_scattering();
    void phase_ssfx_motion_blur();
    void phase_ssfx_taa();
    void phase_ssfx_ao();
    void phase_ssfx_il();
    void phase_ssfx_rain();
    void phase_ssfx_bloom();
    void phase_blur();
    void phase_dof();

    //	Generates min/max sm
    void create_minmax_SM();

    void phase_rain();
    void draw_rain(light& RainSetup);

    void mark_msaa_edges();

    bool need_to_render_sunshafts();
    bool use_minmax_sm_this_frame();

    BOOL enable_scissor(light* L); // true if intersects near plane
    void enable_dbt_bounds(light* L);

    void disable_aniso();

    void draw_volume(light* L);
    void accum_direct(u32 sub_phase);
    void accum_direct_cascade(u32 sub_phase, Fmatrix& xform, Fmatrix& xform_prev, float fBias);
    void accum_direct_f(u32 sub_phase);
    void accum_direct_lum();
    void accum_direct_blend();
    void accum_direct_volumetric(u32 sub_phase, const u32 Offset, const Fmatrix& mShadow);
    void accum_point(light* L);
    void accum_spot(light* L);
    // Written by Ivan Danko, 2026-12-09: the GPU plan, design S1 - the test of "r__lamp_shadow_cut 2"
    // Створено (Ivan Danko, 2026-12-09): план GPU, схема S1 - перевірка "r__lamp_shadow_cut 2"
    void lamp_shadow_cut_test(light* L);
    void accum_reflected(light* L);
    //	Igor: for volumetric lights
    void accum_volumetric(light* L);
    void phase_bloom();
    void phase_luminance();
    void phase_combine();
    void phase_combine_volumetric();
    void phase_pp();

    virtual void set_blur(float f) { param_blur = f; }
    virtual void set_gray(float f) { param_gray = f; }
    virtual void set_duality_h(float f) { param_duality_h = xr::abs(f); }
    virtual void set_duality_v(float f) { param_duality_v = xr::abs(f); }
    virtual void set_noise(float f) { param_noise = f; }
    virtual void set_noise_scale(float f) { param_noise_scale = f; }
    virtual void set_noise_fps(float f) { param_noise_fps = xr::abs(f) + EPS_S; }
    virtual void set_color_base(u32 f) { param_color_base = f; }
    virtual void set_color_gray(u32 f) { param_color_gray = f; }
    virtual void set_color_add(const Fvector& f) { param_color_add = f; }

    virtual u32 get_width() { return dwWidth; }
    virtual u32 get_height() { return dwHeight; }

    virtual void set_cm_imfluence(float f) { param_color_map_influence = f; }
    virtual void set_cm_interpolate(float f) { param_color_map_interpolate = f; }
    virtual void set_cm_textures(const shared_str& tex0, const shared_str& tex1) {
        color_map_manager.SetTextures(tex0, tex1);
    }

    //	Need to reset stencil only when marker overflows.
    //	Don't clear when render for the first time
    void reset_light_marker(bool bResetStencil = false);
    void increment_light_marker();

    void DoAsyncScreenshot();

#ifdef DEBUG
    IC void dbg_addline(Fvector& P0, Fvector& P1, u32 c) {
        dbg_lines.push_back(dbg_line_t());
        dbg_lines.back().P0 = P0;
        dbg_lines.back().P1 = P1;
        dbg_lines.back().color = c;
    }
    IC void dbg_addplane(Fplane& P0, u32 c) { dbg_planes.push_back(P0); }
#else
    IC void dbg_addline(Fvector& P0, Fvector& P1, u32 c) {}
    IC void dbg_addplane(Fplane& P0, u32 c) {}
#endif
};
