#pragma once

#include "xrRenderCommon/r__dsgraph_structure.h"
#include "xrRenderCommon/r__occlusion.h"

#include "xrRenderCommon/PSLibrary.h"

#include "r2_types.h"
#include "r4_rendertarget.h"
// Written by Ivan Danko, 2026-12-09: FSR step, stage 2 - the two sizes of the frame ( render / display )
// Створено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - два розміри кадру ( рендер / вивід )
#include "r4_scale.h"

#include "xrRenderCommon/hom.h"
#include "xrRenderCommon/detailmanager.h"
#include "xrRenderCommon/modelpool.h"
#include "xrRenderCommon/wallmarksengine.h"

#include "smap_allocator.h"
#include "xrRenderCommon/light_db.h"
#include "light_render_direct.h"
#include "xrRenderCommon/LightTrack.h"
#include "xrRenderCommon/r_sun_cascades.h"

#include "xrEngine/irenderable.h"
#include "xrEngine/fmesh.h"

class dxRender_Visual;

// definition
class CRender : public R_dsgraph_structure {
public:
    enum {
        PHASE_NORMAL = 0, // E[0]
        PHASE_SMAP = 1,   // E[1]
    };

    enum {
        MSAA_ATEST_NONE = 0x0,        //	Hi bit - DX10.1 mode
        MSAA_ATEST_DX10_0_ATOC = 0x1, //	Lo bit - ATOC mode
        MSAA_ATEST_DX10_1_NATIVE = 0x2,
        MSAA_ATEST_DX10_1_ATOC = 0x3,
    };

    enum { MMSM_OFF = 0, MMSM_ON, MMSM_AUTO, MMSM_AUTODETECT };

public:
    struct _options {
        u32 bug : 1;

        u32 ssao_blur_on : 1;
        u32 ssao_opt_data : 1;
        u32 ssao_half_data : 1;
        u32 ssao_hbao : 1;
        u32 ssao_hdao : 1;
        u32 ssao_ultra : 1;
        u32 hbao_vectorized : 1;

        u32 smapsize : 16;
        u32 depth16 : 1;
        u32 mrt : 1;
        u32 mrtmixdepth : 1;
        u32 fp16_filter : 1;
        u32 fp16_blend : 1;
        u32 albedo_wo : 1; // work-around albedo on less capable HW
        u32 HW_smap : 1;
        u32 HW_smap_PCF : 1;
        u32 HW_smap_FETCH4 : 1;

        u32 HW_smap_FORMAT : 32;

        u32 nvstencil : 1;
        u32 nvdbt : 1;

        u32 nullrt : 1;

        u32 distortion : 1;
        u32 distortion_enabled : 1;
        u32 mblur : 1;

        u32 sunfilter : 1;
        u32 sunstatic : 1;
        u32 sjitter : 1;
        u32 noshadows : 1;
        u32 Tshadows : 1; // transluent shadows
        u32 disasm : 1;
        u32 advancedpp : 1; //	advanced post process (DOF, SSAO, volumetrics, etc.)
        u32 volumetricfog : 1;

        u32 dx10_msaa : 1;           //	DX10.0 path
        u32 dx10_msaa_hybrid : 1;    //	DX10.0 main path with DX10.1 A-test msaa allowed
        u32 dx10_msaa_opt : 1;       //	DX10.1 path
        u32 dx10_gbuffer_opt : 1;    //
        u32 dx10_sm4_1 : 1;          //	DX10.1 path
        u32 dx10_msaa_alphatest : 2; //	A-test mode
        u32 dx10_msaa_samples : 4;

        u32 dx10_minmax_sm : 2;
        u32 dx10_minmax_sm_screenarea_threshold;

        u32 dx11_enable_tessellation : 1;

        u32 forcegloss : 1;
        u32 forceskinw : 1;
        float forcegloss_v;

        // Screen Space Shaders - detected at startup from the installed shader set
        u32 ssfx_core : 1;
        u32 ssfx_branches : 1;
        u32 ssfx_blood : 1;
        u32 ssfx_rain : 1;
        u32 ssfx_hud_raindrops : 1;
        u32 ssfx_ssr : 1;
        u32 ssfx_terrain : 1;
        u32 ssfx_volumetric : 1;
        u32 ssfx_ao : 1;
        u32 ssfx_il : 1;
        u32 ssfx_bloom : 1;
        u32 ssfx_taa : 1;
        u32 ssfx_motionvectors : 1;
        u32 ssfx_water : 1;
        u32 ssfx_sss : 1;
        u32 ssfx_fog : 1;
        u32 ssfx_motionblur : 1;
        u32 ssfx_glass : 1;
    } o;
    struct _stats {
        u32 l_total, l_visible;
        u32 l_shadowed, l_unshadowed;
        s32 s_used, s_merged, s_finalclip;
        u32 o_queries, o_culled;
        u32 ic_total, ic_culled;
    } stats;

public:
    // Screen Space Shaders. Monolith r4.h:151 / r4.cpp:62-67. True while the sun is actually
    // lighting the scene, which the grass uses to decide whether its visibility list is still
    // needed for a shadow pass.
    bool is_sun();

    // Sector detection and visibility
    CSector* pLastSector;
    Fvector vLastCameraPos;
    u32 uLastLTRACK;
    xr_vector<IRender_Portal*> Portals;
    xr_vector<IRender_Sector*> Sectors;
    xrXRC Sectors_xrc;
    CDB::MODEL* rmPortals;
    CHOM HOM;
    R_occlusion HWOCC;

    // Global vertex-buffer container
    xr_vector<FSlideWindowItem> SWIs;
    xr_vector<ref_shader> Shaders;
    typedef svector<D3DVERTEXELEMENT9, MAXD3DDECLLENGTH + 1> VertexDeclarator;
    xr_vector<VertexDeclarator> nDC, xDC;
    xr_vector<ID3DVertexBuffer*> nVB, xVB;
    xr_vector<ID3DIndexBuffer*> nIB, xIB;
    xr_vector<dxRender_Visual*> Visuals;
    CPSLibrary PSLibrary;

    CDetailManager* Details;
    CModelPool* Models;
    CWallmarksEngine* Wallmarks;

    CRenderTarget* Target; // Render-target

    CLight_DB Lights;
    CLight_Compute_XFORM_and_VIS LR;
    xr_vector<light*> Lights_LastFrame;
    SMAP_Allocator LP_smap_pool;
    light_Package LP_normal;
    light_Package LP_pending;

    xr_vector<Fbox3, render_alloc<Fbox3>> main_coarse_structure;

    shared_str c_sbase;
    shared_str c_lmaterial;
    float o_hemi;
    float o_hemi_cube[CROS_impl::NUM_FACES];
    float o_sun;
    ID3DQuery* q_sync_point[CHWCaps::MAX_GPUS];
    u32 q_sync_count;

    bool m_bMakeAsyncSS;
    bool m_bFirstFrameAfterReset; // Determines weather the frame is the first after resetting
                                  // device.
    bool m_bScopeLensRendered = false;
    xr_vector<sun::cascade> m_sun_cascades;

private:
    // Loading / Unloading
    void LoadBuffers(CStreamReader* fs, BOOL _alternative);
    void LoadVisuals(IReader* fs);
    void LoadLights(IReader* fs);
    void LoadPortals(IReader* fs);
    void LoadSectors(IReader* fs);
    void LoadSWIs(CStreamReader* fs);
    void Load3DFluid();

    BOOL add_Dynamic(dxRender_Visual* pVisual, u32 planes); // normal processing
    void add_Static(dxRender_Visual* pVisual, u32 planes);
    void add_leafs_Dynamic(dxRender_Visual* pVisual); // if detected node's full visibility
    void add_leafs_Static(dxRender_Visual* pVisual);  // if detected node's full visibility
    // Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( "r__one_search", xrRender_console.cpp ) -
    // the deferred pass's static walk of the main view ( and of the 3D scope lens view ) on the task workers. The
    // main thread walks the top of each one-frustum sector's tree and cuts the branches at the level
    // "r__one_search_depth" into units; the workers walk the units ( ParallelFor ) and write down what the old walk
    // would do, in its order ( r4_os_act ); then the main thread does it in that order: the inserts, the LOD list,
    // and add_Static / add_leafs_Static for the skeletons and the particle groups ( their own work stays on the main
    // thread ). A sector with 2+ frusta is walked the old way, in its place. The same inserts in the same order =
    // the same picture. r4_R_render.cpp r4_os_static, r__dsgraph_build.cpp r4_os_walk.
    // Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( "r__one_search", xrRender_console.cpp ) -
    // статичний обхід відкладеного проходу основного виду ( і виду лінзи 3D-прицілу ) на робочих потоках. Головний
    // потік обходить верх дерева кожного сектора з одним фрустумом і ріже гілки на рівні "r__one_search_depth" на
    // частини; робочі потоки обходять частини ( ParallelFor ) і записують, що зробив би старий обхід, у його
    // порядку ( r4_os_act ); потім головний потік робить це в тому самому порядку: вставки, список LOD, і add_Static
    // / add_leafs_Static для скелетів і груп частинок ( їхня власна робота лишається в головному потоці ). Сектор
    // із 2+ фрустумами обходиться по-старому, на своєму місці. Ті самі вставки в тому самому порядку = та сама
    // картинка.
    enum r4_os_kind : u32 {
        R4OS_LEAF, R4OS_LOD, R4OS_MAIN_STATIC, R4OS_MAIN_LEAFS, R4OS_UNIT, R4OS_FRUSTUM, R4OS_OLD
    };
    struct r4_os_act {
        void* p;      // the visual; the frustum for R4OS_FRUSTUM
        float D, ssa; // R4OS_LOD: its key and value in mapLOD
        u32 kind, n;  // r4_os_kind; the planes ( R4OS_MAIN_STATIC ) or the unit ( R4OS_UNIT )
    };
    struct r4_os_unit { // a branch a worker walks
        dxRender_Visual* v = nullptr;
        CFrustum* f = nullptr;
        u32 planes = 0;
        bool leafs = false, lens = false;
        xr_vector<r4_os_act> acts;
    };
    xr_vector<r4_os_act> r4_os_top;    // the main thread's part, in walk order
    xr_vector<r4_os_unit> r4_os_units; // the units ( grows, never shrinks )
    u32 r4_os_count = 0;               // the units of this search
    void r4_os_walk(dxRender_Visual* V, u32 planes, CFrustum* f, bool lens, xr_vector<r4_os_act>& out, int split);
    void r4_os_walk_leafs(dxRender_Visual* V, bool lens, xr_vector<r4_os_act>& out, int split);
    void r4_os_unit_add(dxRender_Visual* V, u32 planes, CFrustum* f, bool lens, bool leafs,
                        xr_vector<r4_os_act>& out);
    void r4_os_replay(const xr_vector<r4_os_act>& acts);
    void r4_os_static();
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-2 ( "r__lamp_static", r4_lamp_lists.h, r2_R_lights.cpp ) - a shadowed lamp's
    // traversal and static walk made by the task worker: r4_ls_view keeps the result ( the sectors in the order of the
    // first visit, the frusta in the order they were added and their sectors, the portals gone through, the walk written
    // down as r4_os_act ), r4_ls_walk_view writes the walk ( a worker ), r4_ls_replay does it in the lamp's search ( the
    // main thread ), r4_ls_diff and r4_ls_check are the test "r__lamp_static 2". r4_ls_cam: the camera and the SSA
    // limits the walk reads ( CalcSSA ), copied when the job was handed out.
    // Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання ( "r__lamp_static", r4_lamp_lists.h, r2_R_lights.cpp ) - прохід секторів і
    // обхід статики лампи з тінню, зроблені робочим потоком: r4_ls_view тримає результат ( сектори в порядку першого
    // відвідування, піраміди в порядку додавання та їхні сектори, пройдені портали, обхід, записаний як r4_os_act ),
    // r4_ls_walk_view записує обхід ( робочий потік ), r4_ls_replay виконує його в пошуку лампи ( головний потік ),
    // r4_ls_diff і r4_ls_check - перевірка "r__lamp_static 2". r4_ls_cam: камера й межі SSA, які читає обхід
    // ( CalcSSA ), скопійовані, коли задачу видали.
public:
    struct r4_ls_cam {
        Fvector pos;
        float lod_a = 0.f, discard = 0.f; // r_ssaLOD_A, r_ssaDISCARD
    };
    struct r4_ls_view {
        xr_vector<IRender_Sector*> sectors; // PortalTraverser.r_sectors
        xr_vector<CFrustum> frusta;         // the sectors' r_frustums, in the order they were added
        xr_vector<u32> owner;               // per frustum: its sector in "sectors"
        xr_vector<IRender_Portal*> passed;  // the portals gone through ( CPortal::marker )
        xr_vector<r4_os_act> acts;          // the walk ( R4OS_FRUSTUM before each sector frustum's part )
    };
    void r4_ls_walk_view(r4_ls_view& v, const r4_ls_cam& cam);
    void r4_ls_replay(const r4_ls_view& v) { r4_os_replay(v.acts); }
    u32 r4_ls_diff(const r4_ls_view& w, const r4_ls_cam& cam, r4_ls_view& tmp); // 0 the same, 1 portals, 2 walk
    u32 r4_ls_check(const r4_ls_view& w, u32 calls, bool counted, u32 lods);     // 0 the same, 3 leaf, 4 counts
    u32 r4_ls_lods() { return mapLOD.size(); }                                   // the test: the LOD list's size

private:
    void r4_ls_walk(dxRender_Visual* V, u32 planes, CFrustum* f, const r4_ls_cam& cam, xr_vector<r4_os_act>& out);
    void r4_ls_walk_leafs(dxRender_Visual* V, const r4_ls_cam& cam, xr_vector<r4_os_act>& out);

public:
    IRender_Sector* rimp_detectSector(Fvector& P, Fvector& D);
    void render_main(Fmatrix& mCombined, bool _fportals);
    void render_forward();
    void render_smap_direct(Fmatrix& mCombined);
    void render_indirect(light* L);
    void render_lights(light_Package& LP);
    void render_sun();
    void render_sun_near();
    void render_sun_filtered();
    void render_menu();
    void render_rain();

    void render_sun_cascade(u32 cascade_ind);
    void init_cacades();
    void render_sun_cascades();

public:
    ShaderElement* rimp_select_sh_static(dxRender_Visual* pVisual, float cdist_sq);
    ShaderElement* rimp_select_sh_dynamic(dxRender_Visual* pVisual, float cdist_sq);
    D3DVERTEXELEMENT9* getVB_Format(int id, BOOL _alt = FALSE);
    ID3DVertexBuffer* getVB(int id, BOOL _alt = FALSE);
    ID3DIndexBuffer* getIB(int id, BOOL _alt = FALSE);
    FSlideWindowItem* getSWI(int id);
    IRender_Portal* getPortal(int id);
    IRender_Sector* getSectorActive();
    IRenderVisual* model_CreatePE(LPCSTR name);
    IRender_Sector* detectSector(const Fvector& P, Fvector& D);
    int translateSector(IRender_Sector* pSector);

    // HW-occlusion culling
    IC u32 occq_begin(u32& ID) { return HWOCC.occq_begin(ID); }
    IC void occq_end(u32& ID) { HWOCC.occq_end(ID); }
    IC R_occlusion::occq_result occq_get(u32& ID) { return HWOCC.occq_get(ID); }

    ICF void apply_object(IRenderable* O) {
        if (0 == O)
            return;
        if (0 == O->renderable_ROS())
            return;
        CROS_impl& LT = *((CROS_impl*)O->renderable_ROS());
        LT.update_smooth(O);
        o_hemi = 0.75f * LT.get_hemi();
        // o_hemi						= 0.5f*LT.get_hemi			()
        // ;
        o_sun = 0.75f * LT.get_sun();
        std::memcpy(o_hemi_cube, LT.get_hemi_cube(), CROS_impl::NUM_FACES * sizeof(float));
    }
    IC void apply_lmaterial() {
        R_constant* C = &*RCache.get_c(c_sbase); // get sampler
        if (0 == C)
            return;
        VERIFY(RC_dest_sampler == C->destination);
        VERIFY(RC_dx10texture == C->type);
        CTexture* T = RCache.get_ActiveTexture(u32(C->samp.index));
        VERIFY(T);
        float mtl = T->m_material;
#ifdef DEBUG
        if (ps_r2_ls_flags.test(R2FLAG_GLOBALMATERIAL))
            mtl = ps_r2_gmaterial;
#endif
        RCache.hemi.set_material(o_hemi, o_sun, 0, (mtl + .5f) / 4.f);
        RCache.hemi.set_pos_faces(o_hemi_cube[CROS_impl::CUBE_FACE_POS_X],
                                  o_hemi_cube[CROS_impl::CUBE_FACE_POS_Y],
                                  o_hemi_cube[CROS_impl::CUBE_FACE_POS_Z]);
        RCache.hemi.set_neg_faces(o_hemi_cube[CROS_impl::CUBE_FACE_NEG_X],
                                  o_hemi_cube[CROS_impl::CUBE_FACE_NEG_Y],
                                  o_hemi_cube[CROS_impl::CUBE_FACE_NEG_Z]);
    }

public:
    // feature level
    virtual GenerationLevel get_generation() { return IRender_interface::GENERATION_R2; }

    virtual bool is_sun_static() { return o.sunstatic; }
    virtual DWORD get_dx_level() {
        return HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_1 ? 0x000A0001 : 0x000A0000;
    }

    // Loading / Unloading
    virtual void create();
    virtual void destroy();
    virtual void reset_begin();
    virtual void reset_end();

    virtual void level_Load(IReader*);
    virtual void level_Unload();

    ID3DBaseTexture* texture_load(LPCSTR fname, u32& msize, bool bStaging = false);
    virtual HRESULT shader_compile(LPCSTR name, DWORD const* pSrcData, UINT SrcDataLen,
                                   LPCSTR pFunctionName, LPCSTR pTarget, DWORD Flags,
                                   void*& result);

    // Information
    virtual void Statistics(CGameFont* F);
    virtual LPCSTR getShaderPath() { return "r3\\"; }
    virtual ref_shader getShader(int id);
    virtual IRender_Sector* getSector(int id);
    virtual IRenderVisual* getVisual(int id);
    virtual IRender_Sector* detectSector(const Fvector& P);
    virtual IRender_Target* getTarget();

    // Main
    virtual void flush();
    virtual void set_Object(IRenderable* O);
    virtual void add_Occluder(Fbox2& bb_screenspace); // mask screen region as oclluded
    virtual void add_Visual(IRenderVisual* V); // add visual leaf	(no culling performed at
                                               // all)
    virtual void add_Geometry(IRenderVisual* V); // add visual(s)	(all culling performed)

    // wallmarks
    virtual void add_StaticWallmark(ref_shader& S, const Fvector& P, float s, CDB::TRI* T,
                                    Fvector* V);
    virtual void add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T,
                                    Fvector* V);
    virtual void add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T,
                                    Fvector* V);
    virtual void clear_static_wallmarks();
    virtual void add_SkeletonWallmark(intrusive_ptr<CSkeletonWallmark> wm);
    virtual void add_SkeletonWallmark(const Fmatrix* xf, CKinematics* obj, ref_shader& sh,
                                      const Fvector& start, const Fvector& dir, float size);
    virtual void add_SkeletonWallmark(const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray,
                                      const Fvector& start, const Fvector& dir, float size);

    //
    virtual IBlender* blender_create(CLASS_ID cls);
    virtual void blender_destroy(IBlender*&);

    //
    virtual IRender_ObjectSpecific* ros_create(IRenderable* parent);
    virtual void ros_destroy(IRender_ObjectSpecific*&);

    // Lighting
    virtual IRender_Light* light_create();
    virtual IRender_Glow* glow_create();

    // Models
    virtual IRenderVisual* model_CreateParticles(LPCSTR name);
    bool model_HasParticles(LPCSTR name) override {
        return PSLibrary.FindPED(name) || PSLibrary.FindPGD(name);
    }
    virtual IRender_DetailModel* model_CreateDM(IReader* F);
    virtual IRenderVisual* model_Create(LPCSTR name, IReader* data = 0);
    virtual IRenderVisual* model_CreateChild(LPCSTR name, IReader* data);
    virtual IRenderVisual* model_Duplicate(IRenderVisual* V);
    virtual void model_Delete(IRenderVisual*& V, BOOL bDiscard);
    virtual void model_Delete(IRender_DetailModel*& F);
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4c - the donor's
    // model_Delete_Deffered: delete a visual later, through the deferred delete queue of CModelPool. Not virtual here,
    // so xrEngine and R1-R3 stay as they are.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4в плану FPS -
    // model_Delete_Deffered донора: видалити візуал пізніше, через чергу відкладеного видалення CModelPool. Тут функція
    // не віртуальна, тому xrEngine і R1-R3 лишаються як є.
    void model_Delete_Deffered(IRenderVisual*& V);
    virtual void model_Logging(BOOL bEnable) { Models->Logging(bEnable); }
    virtual void models_Prefetch();
    virtual void models_Clear(BOOL b_complete);

    // Occlusion culling
    virtual BOOL occ_visible(vis_data& V);
    virtual BOOL occ_visible(Fbox& B);
    virtual BOOL occ_visible(sPoly& P);

    // Main
    virtual void Calculate();
    virtual void Render();
    bool CaptureScopeLens() override;
    virtual void Screenshot(ScreenshotMode mode = SM_NORMAL, LPCSTR name = 0);
    virtual void Screenshot(ScreenshotMode mode, CMemoryWriter& memory_writer);
    virtual void ScreenshotAsyncBegin();
    virtual void ScreenshotAsyncEnd(CMemoryWriter& memory_writer);
    virtual void OnFrame();

    // Render mode
    virtual void rmNear();
    virtual void rmFar();
    virtual void rmNormal();
    virtual u32 active_phase() override { return phase; } // Monolith (Swartz): actor shadow

    // Constructor/destructor/loader
    CRender();
    virtual ~CRender();

    void addShaderOption(const char* name, const char* value);
    void clearAllShaderOptions() { m_ShaderOptions.clear(); }

private:
    xr_vector<D3D_SHADER_MACRO> m_ShaderOptions;

protected:
    virtual void ScreenshotImpl(ScreenshotMode mode, LPCSTR name, CMemoryWriter* memory_writer);

private:
    FS_FileSet m_file_set;
};

extern CRender RImplementation;
