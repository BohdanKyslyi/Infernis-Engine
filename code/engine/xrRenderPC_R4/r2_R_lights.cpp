#include "stdafx.h"
// Edited by Ivan Danko, 2026-12-03: plan step 3.1 "visibility measurement" ( r4_frame_parts.h )
// Змінено (Ivan Danko, 2026-12-03): крок 3.1 плану "замір видимості" ( r4_frame_parts.h )
#include "r4_frame_parts.h"
// Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - the lamps' object lists on a task worker ( r4_lamp_lists.h )
// Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - списки об'єктів ламп на робочому потоці ( r4_lamp_lists.h )
#include "r4_lamp_lists.h"
#include "xrCore/xrTasks.h"
// Written by Ivan Danko, 2026-12-09: culling stage 2b-2 - the lamps' static walk on a task worker ( CRender::r4_ls_walk )
// Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання - обхід статики ламп на робочому потоці ( CRender::r4_ls_walk )
#include "xrEngine/fmesh.h"
#include "xrRenderCommon/FHierrarhyVisual.h"
// Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( r4_caster_cut.h )
// Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( r4_caster_cut.h )
#include "r4_caster_cut.h"
#include "xrEngine/ssfx_console_vars.h"
#include "xrRenderCommon/FLOD.h"

// Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 ( "r__smap_pair", r4_rendertarget_phase_smap_S.cpp
// smap_pair_swap, KB gpu_frame.md "Item B" ) - the switch and its test "r__smap_pair 2": after the lamps of an atlas
// every stage that holds the shadow atlas texture must hold the view of the texture this atlas drew into.
// Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 ( "r__smap_pair", r4_rendertarget_phase_smap_S.cpp
// smap_pair_swap, база gpu_frame.md "Item B" ) - перемикач і його перевірка "r__smap_pair 2": після ламп атласу
// кожна стадія, що тримає текстуру атласу тіней, має тримати вигляд тієї текстури, у яку цей атлас малював.
extern int ps_r__smap_pair;
static u32 smap_pair_checks = 0, smap_pair_unbound = 0, smap_pair_wrong = 0, smap_pair_frame = 0;
static void smap_pair_check(CRenderTarget* target) {
    if (ps_r__smap_pair != 2)
        return;
    CTexture* atlas = &*target->rt_smap_depth->pTexture;
    bool found = false;
    for (u32 s = 0; s < CBackend::mtMaxPixelShaderTextures; ++s) {
        if (RCache.get_ActiveTexture(s) != atlas)
            continue;
        found = true;
        ID3D11ShaderResourceView* bound = nullptr;
        HW.pContext->PSGetShaderResources(s, 1, &bound);
        ++smap_pair_checks;
        if (bound != atlas->get_SRView())
            ++smap_pair_wrong;
        _RELEASE(bound);
    }
    if (!found)
        ++smap_pair_unbound;
    if (Device.dwFrame - smap_pair_frame >= 300) {
        smap_pair_frame = Device.dwFrame;
        Msg("* Smap pair test ( r__smap_pair 2 ): %u checks, the atlas in no stage %u, a wrong view %u",
            smap_pair_checks, smap_pair_unbound, smap_pair_wrong);
    }
}

IC bool pred_area(light* _1, light* _2) {
    u32 a0 = _1->X.S.size;
    u32 a1 = _2->X.S.size;
    return a0 > a1; // reverse -> descending
}

// Screen Space Shaders. Monolith r2_R_lights.cpp:10-26, unchanged. Decides whether this lamp is
// worth drawing grass into: only at the highest grass-shadow setting, only within
// ssfx_grass_shadows.z metres of the camera, and only when the lamp is actually on screen.
bool check_grass_shadow(light* L, CFrustum VB) {
    // With SSS switched off ( ssfx_session_enable ) never: Infernis draws no grass into the
    // shadow map of a lamp.
    if (!ssfx_session_enable)
        return false;

    // Grass shadows are allowed?
    if (ps_ssfx_grass_shadows.x < 3 || !psDeviceFlags2.test(rsGrassShadow))
        return false;

    // Inside the range?
    if (L->vis.distance > ps_ssfx_grass_shadows.z)
        return false;

    // Is in view? L->vis.visible?
    u32 mask = 0xff;
    if (!VB.testSphere(L->position, L->range * 0.6f, mask))
        return false;

    return true;
}

// Written by Ivan Danko, 2026-12-08: plan step 3 "the lamps on the GPU", the measurement ( "cpu_frame_stats 1",
// r4_frame_parts.h ). The lamp's visibility as before; when its test was issued this frame, the read of the test
// waits for the GPU ( r__occlusion.cpp occq_get ): that time and the read go to R4V_LAMPS_WAIT. The GPU sub-parts
// of render_lights: "lamp shadows, clear" ( an atlas ), "lamp shadows, objects", "lamp shadows, transparent
// objects", "lamp light, no shadows", "lamp light, shadows", "lamp volumetric light" ( r4_R_render.cpp adds "lamp
// volumetric blur" ); the grass marks its own work in a lamp's shadow map ( r4_grass_gpu.cpp ). Only measured: the
// work is the same.
// Створено (Ivan Danko, 2026-12-08): крок плану 3 "лампи на відеокарті", замір ( "cpu_frame_stats 1",
// r4_frame_parts.h ). Видимість лампи як раніше; коли її тест поставлено в цьому кадрі, читання тесту чекає на
// відеокарту ( r__occlusion.cpp occq_get ): цей час і читання йдуть у R4V_LAMPS_WAIT. Ділянки GPU в render_lights:
// очищення атласу, об'єкти й прозорі об'єкти в картах тіней, світло ламп без тіні й з тінню, об'ємне світло
// ( r4_R_render.cpp додає розмиття об'ємного світла ); трава мітить свою роботу в карті тіні лампи
// ( r4_grass_gpu.cpp ). Лише замір: робота та сама.
static bool r4_lamp_visible(light* L) {
    const u64 start = L->vis.pending ? r4_vis_now() : 0;
    const bool visible = L->visible_in_current_view();
    r4_vis_add(R4V_LAMPS_WAIT, start, 1);
    return visible;
}

// a count of the lamps' measurement ( nothing while "cpu_frame_stats" is off )
// кількість заміру ламп ( нічого, поки "cpu_frame_stats" вимкнено )
static void r4_lamp_count(u32 part, u32 count) { r4_vis_add(part, r4_vis_now(), count); }

// Written by Ivan Danko, 2026-12-09: culling stage 2b-1 ( "r__lamp_lists", r4_lamp_lists.h ). The main thread copies, per lamp, the
// values compute_xf_spot builds the shadow frustum from; the task worker builds the matrix by the same steps
// ( Light_Render_Direct_ComputeXFS.cpp:5-28, 107, 121-126 ) and queries the spatial base ( its lock makes the query safe
// on any thread ). The main thread reads the lists only after the join.
// Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання ( "r__lamp_lists", r4_lamp_lists.h ). Головний потік копіює для кожної лампи
// значення, з яких compute_xf_spot будує піраміду тіні; робочий потік будує матрицю тими самими кроками
// ( Light_Render_Direct_ComputeXFS.cpp:5-28, 107, 121-126 ) і робить запит до просторової бази ( її замок робить запит
// безпечним з будь-якого потоку ). Головний потік читає списки лише після очікування задачі.
// Written by Ivan Danko, 2026-12-09: culling stage 2b-2 ( "r__lamp_static", r4_lamp_lists.h ): the same task also goes through each
// lamp's sectors and portals ( r4_ls_traverse = CSector::traverse with the options 0 of r_dsgraph_render_subspace; the
// result stays here, not in the shared CSector / CPortal / PortalTraverser state ) and walks its static trees
// ( CRender::r4_ls_walk = add_Static / add_leafs_Static of the lamps' phase, written down as r4_os_act ). The lamp's
// search puts that result into the state its traversal fills ( r4_lamp_static_install ) and replays the walk. Only when
// every input is the same bit for bit: the matrix and the position, the start sector, the camera and the SSA limits,
// and the bDualRender flags the lamp's traversal reads ( the job copies the portals that have it when it is handed out;
// at the lamp's search every such portal its traversal met must still have it - between the frame's searches flags
// only go from TRUE to FALSE: in R4 only CRender::Calculate sets TRUE, before the frame's searches, and a traversal
// that goes through a portal sets it FALSE - the subspace's _precise_portals is not used ).
// Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання ( "r__lamp_static", r4_lamp_lists.h ): та сама задача також проходить сектори
// й портали кожної лампи ( r4_ls_traverse = CSector::traverse з опціями 0 з r_dsgraph_render_subspace; результат
// лишається тут, а не в спільному стані CSector / CPortal / PortalTraverser ) і обходить її статичні дерева
// ( CRender::r4_ls_walk = add_Static / add_leafs_Static фази ламп, записані як r4_os_act ). Пошук лампи кладе цей
// результат у стан, який заповнює її прохід ( r4_lamp_static_install ), і повторює обхід. Лише коли кожен вхід той
// самий біт у біт: матриця й позиція, початковий сектор, камера й межі SSA, і прапорці bDualRender, які читає прохід
// лампи ( задача копіює портали, що мають його, коли її видають; під час пошуку лампи кожен такий портал, який зустрів
// її прохід, мусить мати його й далі - між пошуками кадру прапорці змінюються лише з TRUE на FALSE: у R4 лише
// CRender::Calculate ставить TRUE, до пошуків кадру, а прохід через портал ставить FALSE - _precise_portals не
// вживається ).
extern int ps_r__lamp_lists;
extern int ps_r__lamp_static;
// Written by Ivan Danko, 2026-12-15: step 2.1 part 3 ( xrRenderCommon\xrRender_console.cpp )
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 ( xrRenderCommon\xrRender_console.cpp )
extern int ps_r__sun_early;
// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" ( xrRenderCommon\xrRender_console.cpp ) - the bones
// phase of the shadowed lamps ( r4_R_render.cpp: r4_mtb_lamps_run, r4_mtb_lamps_mark; r4_lamp_bones below )
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" ( xrRenderCommon\xrRender_console.cpp ) - фаза
// кісток ламп з тінню ( r4_R_render.cpp: r4_mtb_lamps_run, r4_mtb_lamps_mark; r4_lamp_bones нижче )
extern int ps_r__mt_bones;
void r4_mtb_lamps_run(const xr_vector<IRenderable*>& cand);
void r4_mtb_lamps_mark(bool on);
extern float r_ssaDISCARD;
extern float r_ssaLOD_A;
namespace {
struct r4_ll_lamp {
    light* L = nullptr;              // the key ( the worker never reads the lamp )
    Fvector position, direction, right;
    float cone = 0.f, range = 0.f;
    bool omni_shift = false;         // the SSS omni part's wider frustum ( compute_xf_spot )
    IRender_Sector* start = nullptr; // stage 2b-2: the lamp's sector ( where its traversal starts )
    Fmatrix combine;                 // built by the worker
    xr_vector<ISpatial*> list;       // found by the worker
    bool list_ok = false;            // the list can be taken ( once )
    bool ls_ok = false;              // stage 2b-2: the traversal + walk can be used ( once )
    CRender::r4_ls_view view;        // stage 2b-2: the lamp's sectors, frusta, portals and walk
    xr_vector<CPortal*> dual;        // fix 2: the portals with bDualRender ( the copy ) its traversal met
};
xrTasks::Group r4_ll_group;
xr_vector<r4_ll_lamp> r4_ll_lamps;     // the first r4_ll_count, sorted by the lamp
u32 r4_ll_count = 0;                   // the lamps of this view
int r4_ll_lists = 0;                   // "r__lamp_lists" when the job was handed out
int r4_ls_mode = 0;                    // stage 2b-2: "r__lamp_static" when the job was handed out
CRender::r4_ls_cam r4_ls_cam_post;     // stage 2b-2: the camera and the SSA limits when the job was handed out
xr_vector<CPortal*> r4_ls_dual_snap;   // fix 2: the portals with bDualRender when the job was handed out ( sorted )
bool r4_ls_frame_ok = false;           // stage 2b-2: the same camera and SSA limits at the join
bool r4_ll_posted = false;             // the task is handed out and not joined yet
bool r4_ll_ready = false;              // joined: this view's results can be taken
r4_ll_lamp* r4_ll_armed = nullptr;     // the lamp whose search comes next
r4_ll_lamp* r4_ls_installed = nullptr; // stage 2b-2: the lamp whose traversal was put in ( its walk comes next )
CRender::r4_ls_view r4_ls_tmp;         // stage 2b-2: the test's scratch ( the main thread )
r4_ll_lamp* r4_ls_check_lamp = nullptr; // stage 2b-2, the test: the lamp whose old static walk is checked next
u32 r4_ls_check_calls = 0;             // the test: r4_vis_split_n before that walk
u32 r4_ls_check_lods = 0;              // the test: mapLOD's size before that walk
bool r4_ls_check_counted = false;      // the test: the split window counts the insert calls ( measured )
bool r4_ll_measure = false;            // this view is measured ( "cpu_frame_stats 1", the main view )
u64 r4_ll_task_ticks = 0;              // measured: the task's matrices + lists ( read after the join )
u64 r4_ls_task_ticks = 0;              // measured: the task's traversals + walks ( read after the join )
// the 5 s window ( the main view, "cpu_frame_stats 1" )
u64 r4_ll_win_task = 0, r4_ll_win_wait = 0, r4_ls_win_task = 0;
u32 r4_ll_win_lamps = 0, r4_ll_win_taken = 0, r4_ll_win_changed = 0, r4_ll_win_missing = 0;
u32 r4_ll_win_compared = 0, r4_ll_win_different = 0;
u32 r4_ls_win_installed = 0, r4_ls_win_acts = 0, r4_ls_win_moved = 0, r4_ls_win_frames_out = 0;
u32 r4_ls_win_compared = 0, r4_ls_win_diff_portals = 0, r4_ls_win_diff_walk = 0;
u32 r4_ls_win_checked = 0, r4_ls_win_diff_leaf = 0, r4_ls_win_diff_count = 0;
u32 r4_ls_win_dual = 0, r4_ls_win_dual_join = 0; // fix 1: lamps left out by bDualRender; such portals at the join

bool r4_ll_less(const r4_ll_lamp& a, light* key) { return std::less<light*>()(a.L, key); }

bool r4_same_bits(const void* a, const void* b, size_t n) { return memcmp(a, b, n) == 0; }

// stage 2b-2: the lamp's own traversal - CSector::traverse ( r__sector.cpp ) with the options 0 of
// r_dsgraph_render_subspace ( no SSA, no scissor, no HOM ): the same tests in the same order; the sectors ( in the order
// of the first visit ), the frusta ( in the order they are added ) and the portals gone through stay in the view
struct r4_ls_ctx {
    Fvector vBase;
    Fmatrix mXFORM;
    CSector* start;
    CRender::r4_ls_view* v;
    const xr_vector<CPortal*>* snap; // fix 2: r4_ls_dual_snap
    xr_vector<CPortal*>* dual;       // fix 2: the lamp's r4_ll_lamp::dual
};

void r4_ls_traverse(CSector* S, CFrustum& F, r4_ls_ctx& c) {
    CRender::r4_ls_view& v = *c.v;
    // Register traversal process
    u32 si = 0;
    while (si < v.sectors.size() && v.sectors[si] != S)
        ++si;
    if (si == v.sectors.size())
        v.sectors.push_back(S);
    v.frusta.push_back(F);
    v.owner.push_back(si);

    // Search visible portals and go through them
    sPoly P_src, P_dst;
    const xr_vector<CPortal*>& portals = S->r4_portals();
    for (u32 I = 0; I < portals.size(); I++) {
        CPortal* PORTAL = portals[I];
        if (std::find(v.passed.begin(), v.passed.end(), PORTAL) != v.passed.end())
            continue; // PORTAL->marker == PortalTraverser.i_marker

        // Select sector (allow intersecting portals to be finely classified)
        // Edited by Ivan Danko, 2026-12-09 ( stage 2b-2, run 34 ): bDualRender as it was when the job
        // was handed out ( r4_ls_dual_snap ); the lamp's search checks those portals still have it ( r4_ls_dual_same )
        // Змінено (Ivan Danko, 2026-12-09) ( етап 2b-2, прогін 34 ): bDualRender такий, яким він був,
        // коли задачу видали ( r4_ls_dual_snap ); пошук лампи перевіряє, що ці портали мають його й далі
        // ( r4_ls_dual_same )
        CSector* pSector;
        if (std::binary_search(c.snap->begin(), c.snap->end(), PORTAL, std::less<CPortal*>())) {
            c.dual->push_back(PORTAL);
            pSector = PORTAL->getSector(S);
        } else {
            pSector = PORTAL->getSectorBack(c.vBase);
            if (pSector == S)
                continue;
            if (pSector == c.start)
                continue;
        }

        // Early-out sphere
        if (!F.testSphere_dirty(PORTAL->S.P, PORTAL->S.R))
            continue;

        // Clip by frustum
        svector<Fvector, 8>& POLY = PORTAL->getPoly();
        P_src.assign(&*POLY.begin(), POLY.size());
        P_dst.clear();
        sPoly* P = F.ClipPoly(P_src, P_dst);
        if (0 == P)
            continue;

        // the options 0: the scissor of the parent, no HOM
        // Create _new_ frustum and recurse
        CFrustum Clip;
        Clip.CreateFromPortal(P, PORTAL->P.n, c.vBase, c.mXFORM);
        v.passed.push_back(PORTAL);
        r4_ls_traverse(pSector, Clip, c);
    }
}

// the task ( a worker; on the main thread when no worker takes it )
void r4_ll_task() {
    u64 ticks_lists = 0, ticks_static = 0;
    for (u32 i = 0; i < r4_ll_count; ++i) {
        r4_ll_lamp& l = r4_ll_lamps[i];
        const u64 t0 = r4_ll_measure ? frame_part_now() : 0;
        // CLight_Compute_XFORM_and_VIS::compute_xf_spot, the same steps
        Fvector L_dir, L_up, L_right;
        L_dir.set(l.direction);
        L_dir.normalize();
        if (l.right.square_magnitude() > EPS) {
            L_right.set(l.right);
            L_right.normalize();
            L_up.crossproduct(L_dir, L_right);
            L_up.normalize();
            L_right.crossproduct(L_up, L_dir);
            L_right.normalize();
        } else {
            L_up.set(0, 1, 0);
            if (xr::abs(L_up.dotproduct(L_dir)) > .99f)
                L_up.set(0, 0, 1);
            L_right.crossproduct(L_up, L_dir);
            L_right.normalize();
            L_up.crossproduct(L_dir, L_right);
            L_up.normalize();
        }
        Fmatrix view, project;
        view.build_camera_dir(l.position, L_dir, L_up);
        float tan_shift = deg2rad(5.f);
        if (l.omni_shift)
            tan_shift = 0.3f;
        project.build_projection(std::min(l.cone + tan_shift, PI * 0.98f), 1.f, SMAP_near_plane, l.range + EPS_S);
        l.combine.mul(project, view);
        // r_dsgraph_render_subspace: the frustum from the matrix, then the query
        CFrustum frustum;
        frustum.CreateFromMatrix(l.combine, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
        if (r4_ll_lists) {
            g_SpatialSpace->q_frustum(l.list, ISpatial_DB::O_ORDERED, STYPE_RENDERABLE, frustum);
            l.list_ok = true;
        }
        const u64 t1 = r4_ll_measure ? frame_part_now() : 0;
        // stage 2b-2: the traversal from the lamp's sector with that frustum, then the walk of its sectors
        if (r4_ls_mode && l.start) {
            CRender::r4_ls_view& v = l.view;
            v.sectors.clear();
            v.frusta.clear();
            v.owner.clear();
            v.passed.clear();
            v.acts.clear();
            r4_ls_ctx c;
            c.vBase = l.position;
            c.mXFORM = l.combine;
            c.start = (CSector*)l.start;
            c.v = &v;
            l.dual.clear();
            c.snap = &r4_ls_dual_snap;
            c.dual = &l.dual;
            r4_ls_traverse(c.start, frustum, c);
            RImplementation.r4_ls_walk_view(v, r4_ls_cam_post);
            l.ls_ok = true;
        }
        if (r4_ll_measure) {
            const u64 t2 = frame_part_now();
            ticks_lists += t1 - t0;
            ticks_static += t2 - t1;
        }
    }
    r4_ll_task_ticks = ticks_lists;
    r4_ls_task_ticks = ticks_static;
}

// the main thread waits for the task ( nothing when it is joined or was not handed out )
void r4_ll_join() {
    if (!r4_ll_posted)
        return;
    const u64 start = r4_ll_measure ? frame_part_now() : 0;
    xrTasks::Wait(r4_ll_group);
    if (start) {
        r4_ll_win_wait += frame_part_now() - start;
        r4_ll_win_task += r4_ll_task_ticks;
        r4_ls_win_task += r4_ls_task_ticks;
        r4_ll_win_lamps += r4_ll_count;
    }
    r4_ll_posted = false;
    r4_ll_ready = true;
    // stage 2b-2: the frame's inputs of the walk as the lamps' searches see them ( they all come after this )
    r4_ls_frame_ok = false;
    if (r4_ls_mode) {
        r4_ls_frame_ok = r4_same_bits(&r4_ls_cam_post.pos, &Device.vCameraPosition, sizeof(Fvector)) &&
                         r4_same_bits(&r4_ls_cam_post.lod_a, &r_ssaLOD_A, sizeof(float)) &&
                         r4_same_bits(&r4_ls_cam_post.discard, &r_ssaDISCARD, sizeof(float));
        if (!r4_ls_frame_ok && r4_ll_measure)
            ++r4_ls_win_frames_out;
        // Edited by Ivan Danko, 2026-12-09 ( stage 2b-2, run 33 ): the portals with bDualRender are
        // checked per lamp ( fix 2: r4_ls_dual_snap at the post, r4_ls_dual_same at the search ); here they are
        // only counted for the print
        // Змінено (Ivan Danko, 2026-12-09) ( етап 2b-2, прогін 33 ): портали з bDualRender перевіряються
        // для кожної лампи ( виправлення 2: r4_ls_dual_snap під час видачі, r4_ls_dual_same під час пошуку ); тут їх
        // лише лічать для друку
        if (r4_ll_measure)
            for (IRender_Portal* p : RImplementation.Portals)
                if (((CPortal*)p)->bDualRender)
                    ++r4_ls_win_dual_join;
    }
}

// Edited by Ivan Danko, 2026-12-09 ( stage 2b-2, run 34 ): 17.8 of 39.4 lamps a frame met a portal
// with bDualRender ( about 100 portals keep it, as no traversal goes through them ). The worker's traversal reads
// bDualRender from the copy made when the job was handed out ( r4_ls_dual_snap ) and takes the old dual path for such a
// portal; at the lamp's search each such portal its traversal met must still have the flag ( a portal without it
// cannot get it between the frame's searches ) - then the old traversal reads the same flags and makes the same choices
// Змінено (Ivan Danko, 2026-12-09) ( етап 2b-2, прогін 34 ): 17,8 з 39,4 ламп за кадр зустрічали
// портал з bDualRender ( близько 100 порталів тримають його, бо жоден прохід не проходить через них ). Прохід робочого
// потоку читає bDualRender з копії, зробленої, коли задачу видали ( r4_ls_dual_snap ), і для такого порталу йде старим
// подвійним шляхом; під час пошуку лампи кожен такий портал, який зустрів її прохід, мусить мати прапорець і далі
// ( портал без нього не може отримати його між пошуками кадру ) - тоді старий прохід читає ті самі прапорці й робить
// ті самі вибори
bool r4_ls_dual_same(const r4_ll_lamp& l) {
    for (const CPortal* P : l.dual)
        if (!P->bDualRender)
            return false;
    return true;
}
// stage 2b-2: the frusta compared bit for bit ( the planes in use only )
bool r4_ls_same(const CFrustum& a, const CFrustum& b) {
    return a.p_count == b.p_count && memcmp(a.planes, b.planes, sizeof(a.planes[0]) * size_t(a.p_count)) == 0;
}
} // namespace

// Written by Ivan Danko, 2026-12-11: the shot shadow cut, fix 3 - a shadowed lamp whose range does not pass the shadow
// map's near plane ( SMAP_near_plane, 0.1 m ). compute_xf_spot builds its projection with far = range + EPS_S < near:
// the far plane then keeps only z < far out, and the search's frustum ( no near plane, r_dsgraph_render_subspace )
// has no far limit - the level in the lamp's direction. Runs 67-71: a weapon flash in its last frame ( range ~0.05,
// colour ~0 ) cost up to 3 ms of search and 7 ms of drawing a face, ~20 ms a frame. The correct frustum ( near to
// range ) is empty: no shadow casters, and the lamp lights at most a 10 cm sphere. It is dropped.
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів, виправлення 3 - лампа з тінню, чий радіус не сягає
// ближньої площини карти тіні ( 0,1 м ). Її піраміда тіні не має далекої межі, і пошук бере рівень у напрямку
// лампи. Прогони 67-71: спалах зброї в останньому кадрі коштував до 3 мс пошуку і 7 мс малювання на грань, ~20 мс на
// кадр. Правильна піраміда порожня: тіней немає, а лампа світить не далі 10 см. Її прибрано.
bool r4_lamp_no_reach(const light* L) {
    return L->range + EPS_S <= SMAP_near_plane;
}

// Written by Ivan Danko, 2026-12-15: step 2.1 part 3 ( "r__sun_early", r4_lamp_lists.h ). The main thread copies the
// inputs of the sun cascades' cull values after the scene ( r4_sun_post, from r4_lamp_lists_post ); one task per
// cascade builds that cascade's values ( r2_R_sun.cpp r4_sun_job_values ), queries the spatial base with its frustum,
// goes through its sectors and portals ( r4_ls_traverse ) and walks its static trees ( r4_ls_walk_view ), as the lamps'
// task does. The cascade's search ( render_sun_cascade ) waits only for its own task ( r4_sun_arm ) and takes the
// result through the lamps' hooks ( r__dsgraph_render.cpp ) when the sector, the frustum, the matrix and the position
// are the same bit for bit; the static part also needs the same camera and SSA limits and the bDualRender flags its
// traversal met ( stage 2b-2 above ). Run 64: the 3 cascades' portals 0.02 + object lists 0.07 + static walks 0.21 ms
// a frame on the main thread ( KB raw\2026-12-11_0742_bench_run64_npc_acidic_r14.log ).
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 ( "r__sun_early", r4_lamp_lists.h ). Головний потік копіює
// входи значень відсікання каскадів сонця після сцени ( r4_sun_post, з r4_lamp_lists_post ); одна задача на каскад
// будує значення цього каскаду ( r2_R_sun.cpp r4_sun_job_values ), робить запит до просторової бази з його пірамідою,
// проходить його сектори й портали ( r4_ls_traverse ) і обходить його статичні дерева ( r4_ls_walk_view ), як задача
// ламп. Пошук каскаду ( render_sun_cascade ) чекає лише на свою задачу ( r4_sun_arm ) і бере результат через гачки
// ламп ( r__dsgraph_render.cpp ), коли сектор, піраміда, матриця й позиція ті самі біт у біт; статична частина ще
// потребує тієї самої камери й меж SSA та прапорців bDualRender, які зустрів її прохід ( етап 2b-2 вище ). Прогін 64:
// портали 3 каскадів 0,02 + списки об'єктів 0,07 + обходи статики 0,21 мс за кадр на головному потоці.
namespace {
struct r4_sun_cascade {
    xrTasks::Group group;      // this cascade's task
    r4_sun_out cull;           // built by the worker
    xr_vector<ISpatial*> list; // found by the worker
    CRender::r4_ls_view view;  // the sectors, frusta, portals and walk
    xr_vector<CPortal*> dual;  // the portals with bDualRender ( the copy ) its traversal met
    u64 ticks = 0;             // measured: the task ( read after the join )
    bool posted = false;       // the task is handed out and not joined yet
    bool ready = false;        // joined: the result can be armed ( once )
    bool list_ok = false;      // the list can be taken ( once )
    bool ls_ok = false;        // the traversal + walk can be used ( once )
    bool frame_ok = false;     // the same camera and SSA limits at the arm
};
r4_sun_cascade r4_sun_casc[R4_SUN_MAX];
r4_sun_in r4_sun_input;                     // copied when the job was handed out
u32 r4_sun_count = 0;                       // the cascades handed out
int r4_sun_mode = 0;                        // "r__sun_early" when the job was handed out
CRender::r4_ls_cam r4_sun_cam;              // the camera and the SSA limits when the job was handed out
xr_vector<CPortal*> r4_sun_dual_snap;       // the portals with bDualRender when the job was handed out ( sorted )
bool r4_sun_measure = false;                // this view is measured ( "cpu_frame_stats 1", the main view )
r4_sun_cascade* r4_sun_armed = nullptr;     // the cascade whose search runs now
r4_sun_cascade* r4_sun_installed = nullptr; // its traversal was put in ( its walk comes next )
r4_sun_cascade* r4_sun_check = nullptr;     // the test: its old static walk is checked next
CRender::r4_ls_view r4_sun_tmp;             // the test's scratch ( the main thread )
u32 r4_sun_check_calls = 0;                 // the test: r4_vis_split_n before that walk
u32 r4_sun_check_lods = 0;                  // the test: mapLOD's size before that walk
bool r4_sun_check_counted = false;          // the test: the split window counts the insert calls ( measured )
// the 5 s window ( the main view, "cpu_frame_stats 1" )
u64 r4_sun_win_task = 0, r4_sun_win_wait = 0;
u32 r4_sun_win_jobs = 0, r4_sun_win_given = 0, r4_sun_win_armed = 0, r4_sun_win_changed = 0;
u32 r4_sun_win_frames_out = 0, r4_sun_win_lists = 0, r4_sun_win_installed = 0, r4_sun_win_acts = 0;
u32 r4_sun_win_dual = 0, r4_sun_win_list_compared = 0, r4_sun_win_list_different = 0;
u32 r4_sun_win_compared = 0, r4_sun_win_diff_portals = 0, r4_sun_win_diff_walk = 0;
u32 r4_sun_win_checked = 0, r4_sun_win_diff_leaf = 0, r4_sun_win_diff_count = 0;

// the task of cascade i ( a worker; on the main thread when no worker takes it )
void r4_sun_task(u32 i) {
    r4_sun_cascade& c = r4_sun_casc[i];
    const u64 t0 = r4_sun_measure ? frame_part_now() : 0;
    r4_sun_job_values(r4_sun_input, i, c.cull);
    // r_dsgraph_render_subspace: the query with the cascade's frustum
    g_SpatialSpace->q_frustum(c.list, ISpatial_DB::O_ORDERED, STYPE_RENDERABLE, c.cull.frustum);
    c.list_ok = true;
    // the traversal from the cascade's sector with that frustum, then the walk of its sectors
    if (c.cull.sector) {
        CRender::r4_ls_view& v = c.view;
        v.sectors.clear();
        v.frusta.clear();
        v.owner.clear();
        v.passed.clear();
        v.acts.clear();
        r4_ls_ctx x;
        x.vBase = c.cull.cop;
        x.mXFORM = c.cull.xform;
        x.start = (CSector*)c.cull.sector;
        x.v = &v;
        c.dual.clear();
        x.snap = &r4_sun_dual_snap;
        x.dual = &c.dual;
        CFrustum F = c.cull.frustum;
        r4_ls_traverse(x.start, F, x);
        RImplementation.r4_ls_walk_view(v, r4_sun_cam);
        c.ls_ok = true;
    }
    if (t0)
        c.ticks = frame_part_now() - t0;
}

// the main thread waits for a cascade's task ( nothing when it is joined or was not handed out )
void r4_sun_join(r4_sun_cascade& c) {
    if (!c.posted)
        return;
    const u64 start = r4_sun_measure ? frame_part_now() : 0;
    xrTasks::Wait(c.group);
    c.posted = false;
    c.ready = true;
    if (start) {
        r4_sun_win_wait += frame_part_now() - start;
        r4_sun_win_task += c.ticks;
    }
}

// the portals with bDualRender ( the copy ) the cascade's traversal met must still have it ( stage 2b-2, fix 2 )
bool r4_sun_dual_same(const r4_sun_cascade& c) {
    for (const CPortal* P : c.dual)
        if (!P->bDualRender)
            return false;
    return true;
}

// after the scene ( r4_lamp_lists_post ): the cascades' tasks
void r4_sun_post() {
    // one CPU for the tasks: the tasks would run here at once = the same work earlier
    if (ps_r__sun_early == 0 || xrTasks::Slots() <= 1 || !r4_sun_job_in(r4_sun_input))
        return;
    r4_sun_mode = ps_r__sun_early;
    r4_sun_cam.pos = Device.vCameraPosition;
    r4_sun_cam.lod_a = r_ssaLOD_A;
    r4_sun_cam.discard = r_ssaDISCARD;
    r4_sun_dual_snap.clear();
    for (IRender_Portal* p : RImplementation.Portals)
        if (((CPortal*)p)->bDualRender)
            r4_sun_dual_snap.push_back((CPortal*)p);
    std::sort(r4_sun_dual_snap.begin(), r4_sun_dual_snap.end(), std::less<CPortal*>());
    r4_sun_measure = r4_vis_now() != 0 && !Device.scopeLensPass;
    r4_sun_count = r4_sun_input.count;
    for (u32 i = 0; i < r4_sun_count; ++i) {
        r4_sun_cascade& c = r4_sun_casc[i];
        c.ready = c.list_ok = c.ls_ok = false;
        c.ticks = 0;
        c.posted = true;
        xrTasks::Run(c.group, [i] { r4_sun_task(i); }, xrTasks::Priority::Frame);
    }
    if (r4_sun_measure) {
        ++r4_sun_win_jobs;
        r4_sun_win_given += r4_sun_count;
    }
}

// the last view's tasks are joined ( r4_lamp_lists_end )
void r4_sun_end() {
    r4_sun_armed = r4_sun_installed = r4_sun_check = nullptr;
    for (u32 i = 0; i < r4_sun_count; ++i) {
        r4_sun_cascade& c = r4_sun_casc[i];
        if (c.posted) {
            xrTasks::Wait(c.group);
            c.posted = false;
        }
        c.ready = false;
    }
    r4_sun_count = 0;
}

// the lamps' hooks during a cascade's search ( r4_sun_armed ): the lamps' steps with the cascade's result
bool r4_sun_list_take(xr_vector<ISpatial*>& out, const CFrustum& view) {
    r4_sun_cascade* c = r4_sun_armed;
    if (!c->list_ok)
        return false;
    c->list_ok = false; // once
    if (r4_sun_mode == 2) {
        // the test: the query as before ( the picture of mode 0 ), compared with the worker's list
        g_SpatialSpace->q_frustum(out, ISpatial_DB::O_ORDERED, STYPE_RENDERABLE, view);
        if (r4_sun_measure) {
            ++r4_sun_win_list_compared;
            if (out != c->list)
                ++r4_sun_win_list_different;
        }
        return true;
    }
    out.swap(c->list);
    if (r4_sun_measure)
        ++r4_sun_win_lists;
    return true;
}

// the worker's traversal put into the state CPortalTraverser::traverse fills with the options 0 ( the lamps' install )
bool r4_sun_static_install(IRender_Sector* sector, Fvector& cop, Fmatrix& xform) {
    r4_sun_cascade* c = r4_sun_armed;
    if (!c->ls_ok || r4_sun_mode != 1 || !c->frame_ok)
        return false;
    c->ls_ok = false; // once
    if (sector != c->cull.sector || !r4_same_bits(&cop, &c->cull.cop, sizeof(Fvector)) ||
        !r4_same_bits(&xform, &c->cull.xform, sizeof(Fmatrix)))
        return false;
    if (!r4_sun_dual_same(*c)) { // a portal the worker met with bDualRender lost it: the old traversal
        if (r4_sun_measure)
            ++r4_sun_win_dual;
        return false;
    }
    const CRender::r4_ls_view& v = c->view;
    Fmatrix m_viewport_01 = {
        1.f / 2.f, 0.0f, 0.0f, 0.0f, 0.0f, -1.f / 2.f,        0.0f,
        0.0f,      0.0f, 0.0f, 1.0f, 0.0f, 1.f / 2.f + 0 + 0, 1.f / 2.f + 0 + 0,
        0.0f,      1.0f
    };
    CPortalTraverser& T = PortalTraverser;
    T.i_marker++;
    T.i_options = 0;
    T.i_vBase = cop;
    T.i_mXFORM = xform;
    T.i_mXFORM_01.mul(m_viewport_01, xform);
    T.i_start = (CSector*)sector;
    T.r_sectors.clear();
    for (IRender_Sector* s : v.sectors) {
        CSector* S = (CSector*)s;
        S->r_marker = T.i_marker;
        T.r_sectors.push_back(s);
        S->r_frustums.clear();
        S->r_scissors.clear();
    }
    _scissor scissor;
    scissor.set(0, 0, 1, 1);
    scissor.depth = 0;
    for (u32 k = 0; k < v.frusta.size(); ++k) {
        CSector* S = (CSector*)v.sectors[v.owner[k]];
        S->r_frustums.push_back(v.frusta[k]);
        S->r_scissors.push_back(scissor);
    }
    for (IRender_Portal* p : v.passed) {
        CPortal* P = (CPortal*)p;
        P->marker = T.i_marker;
        P->bDualRender = FALSE;
    }
    r4_sun_installed = c;
    if (r4_sun_measure) {
        ++r4_sun_win_installed;
        r4_sun_win_acts += u32(v.acts.size());
    }
    return true;
}

void r4_sun_static_replay() {
    r4_sun_cascade* c = r4_sun_installed;
    r4_sun_installed = nullptr;
    if (c)
        RImplementation.r4_ls_replay(c->view);
}

// "r__sun_early 2": the search's own traversal ( as before ) and the walk of its result compared with the worker's
void r4_sun_static_test(IRender_Sector* sector, Fvector& cop) {
    r4_sun_cascade* c = r4_sun_armed;
    if (!c->ls_ok || r4_sun_mode != 2 || !c->frame_ok)
        return;
    c->ls_ok = false; // once
    if (sector != c->cull.sector || !r4_same_bits(&cop, &c->cull.cop, sizeof(Fvector)))
        return;
    if (!r4_sun_dual_same(*c)) { // a portal the worker met with bDualRender lost it: not compared
        if (r4_sun_measure)
            ++r4_sun_win_dual;
        return;
    }
    const u32 diff = RImplementation.r4_ls_diff(c->view, r4_sun_cam, r4_sun_tmp);
    if (diff == 0) { // the same traversal: the old static walk below is checked against the worker's walk after it
        r4_sun_check = c;
        r4_sun_check_calls = r4_vis_split_n;
        r4_sun_check_lods = RImplementation.r4_ls_lods();
        r4_sun_check_counted = r4_vis_split_on;
    }
    if (r4_sun_measure) {
        ++r4_sun_win_compared;
        if (diff == 1)
            ++r4_sun_win_diff_portals;
        else if (diff == 2)
            ++r4_sun_win_diff_walk;
    }
}

// "r__sun_early 2", after the search's own static walk ( as before ) - that walk against the worker's
void r4_sun_static_after() {
    r4_sun_cascade* c = r4_sun_check;
    r4_sun_check = nullptr;
    if (!c)
        return;
    const bool counted = r4_sun_check_counted && r4_vis_split_on;
    const u32 res = RImplementation.r4_ls_check(c->view, r4_vis_split_n - r4_sun_check_calls, counted,
                                                RImplementation.r4_ls_lods() - r4_sun_check_lods);
    if (r4_sun_measure) {
        ++r4_sun_win_checked;
        if (res == 3)
            ++r4_sun_win_diff_leaf;
        else if (res == 4)
            ++r4_sun_win_diff_count;
    }
}

// the 5 s line ( r4_lamp_lists_print )
void r4_sun_print(double f, double ms) {
    Msg("* Sun early ( step 2.1 part 3 ): r__sun_early %d | jobs %.2f a frame, cascades given %.1f a frame, the "
        "workers' tasks %.3f ms a frame, the main thread's wait %.3f ms a frame | taken %.1f a frame, values changed "
        "%.1f a frame, frames left out %u | lists taken %.1f a frame, traversals put in %.1f a frame, %.0f walk steps "
        "a frame, a portal with bDualRender lost %.1f a frame | test: lists compared %u, different %u; traversals "
        "compared %u, different portals %u, different walk %u; old walk checked %u, leaf not given %u, counts "
        "differ %u",
        ps_r__sun_early, r4_sun_win_jobs / f, r4_sun_win_given / f, r4_sun_win_task * ms / f, r4_sun_win_wait * ms / f,
        r4_sun_win_armed / f, r4_sun_win_changed / f, r4_sun_win_frames_out, r4_sun_win_lists / f,
        r4_sun_win_installed / f, r4_sun_win_acts / f, r4_sun_win_dual / f, r4_sun_win_list_compared,
        r4_sun_win_list_different, r4_sun_win_compared, r4_sun_win_diff_portals, r4_sun_win_diff_walk,
        r4_sun_win_checked, r4_sun_win_diff_leaf, r4_sun_win_diff_count);
    r4_sun_win_task = r4_sun_win_wait = 0;
    r4_sun_win_jobs = r4_sun_win_given = r4_sun_win_armed = r4_sun_win_changed = 0;
    r4_sun_win_frames_out = r4_sun_win_lists = r4_sun_win_installed = r4_sun_win_acts = 0;
    r4_sun_win_dual = r4_sun_win_list_compared = r4_sun_win_list_different = 0;
    r4_sun_win_compared = r4_sun_win_diff_portals = r4_sun_win_diff_walk = 0;
    r4_sun_win_checked = r4_sun_win_diff_leaf = r4_sun_win_diff_count = 0;
}
} // namespace

// before a cascade's search ( render_sun_cascade ): its task is joined; its result is used only when the values the
// main thread built are the worker's, bit for bit
void r4_sun_arm(u32 cascade, IRender_Sector* sector, const CFrustum& frustum, const Fmatrix& xform,
                const Fvector& cop) {
    r4_sun_armed = r4_sun_installed = r4_sun_check = nullptr;
    if (cascade >= r4_sun_count) // no job for this view ( "r__sun_early 0", no sun cascades at the post )
        return;
    r4_sun_cascade& c = r4_sun_casc[cascade];
    r4_sun_join(c);
    if (!c.ready)
        return;
    c.ready = false; // once
    if (c.cull.sector != sector || !r4_same_bits(&c.cull.cop, &cop, sizeof(Fvector)) ||
        !r4_same_bits(&c.cull.xform, &xform, sizeof(Fmatrix)) || !r4_ls_same(c.cull.frustum, frustum)) {
        if (r4_sun_measure)
            ++r4_sun_win_changed;
        return;
    }
    // the inputs of the worker's walk as this search sees them ( CalcSSA )
    c.frame_ok = r4_same_bits(&r4_sun_cam.pos, &Device.vCameraPosition, sizeof(Fvector)) &&
                 r4_same_bits(&r4_sun_cam.lod_a, &r_ssaLOD_A, sizeof(float)) &&
                 r4_same_bits(&r4_sun_cam.discard, &r_ssaDISCARD, sizeof(float));
    if (r4_sun_measure) {
        ++r4_sun_win_armed;
        if (!c.frame_ok)
            ++r4_sun_win_frames_out;
    }
    r4_sun_armed = &c;
}

void r4_sun_disarm() {
    r4_sun_armed = r4_sun_installed = r4_sun_check = nullptr;
}

void r4_lamp_lists_post(const xr_vector<light*>& lamps) {
    r4_lamp_lists_end(); // the last view's task ( none: nothing to wait for )
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - the sun cascades' tasks ( before the lamps' task: the sun
    // comes first )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - задачі каскадів сонця ( перед задачею ламп: сонце
    // раніше )
    r4_sun_post();
    // one CPU for the tasks: the task would run here at once = the same work earlier, for the hidden lamps too
    if ((ps_r__lamp_lists == 0 && ps_r__lamp_static == 0) || lamps.empty() || xrTasks::Slots() <= 1)
        return;
    // Edited by Ivan Danko, 2026-12-11: fix 3 - a lamp render_lights drops ( r4_lamp_no_reach ) gets no task
    // Змінено (Ivan Danko, 2026-12-11): виправлення 3 - лампа, яку render_lights прибирає, не отримує завдання
    if (r4_ll_lamps.size() < lamps.size())
        r4_ll_lamps.resize(lamps.size());
    u32 n = 0;
    for (light* L : lamps) {
        if (r4_lamp_no_reach(L))
            continue;
        r4_ll_lamp& l = r4_ll_lamps[n++];
        l.L = L;
        l.position = L->position;
        l.direction = L->direction;
        l.right = L->right;
        l.cone = L->cone;
        l.range = L->range;
        l.omni_shift = RImplementation.o.ssfx_core && L->flags.type == IRender_Light::OMNIPART;
        l.start = L->spatial.sector;
        l.list_ok = false;
        l.ls_ok = false;
    }
    std::sort(r4_ll_lamps.begin(), r4_ll_lamps.begin() + n,
              [](const r4_ll_lamp& a, const r4_ll_lamp& b) { return std::less<light*>()(a.L, b.L); });
    r4_ll_count = n;
    r4_ll_lists = ps_r__lamp_lists;
    r4_ls_mode = ps_r__lamp_static;
    r4_ls_cam_post.pos = Device.vCameraPosition;
    r4_ls_cam_post.lod_a = r_ssaLOD_A;
    r4_ls_cam_post.discard = r_ssaDISCARD;
    r4_ls_dual_snap.clear(); // fix 2: the portals with bDualRender now, for the worker's traversals
    if (r4_ls_mode)
        for (IRender_Portal* p : RImplementation.Portals)
            if (((CPortal*)p)->bDualRender)
                r4_ls_dual_snap.push_back((CPortal*)p);
    std::sort(r4_ls_dual_snap.begin(), r4_ls_dual_snap.end(), std::less<CPortal*>());
    r4_ll_measure = r4_vis_now() != 0 && !Device.scopeLensPass;
    r4_ll_task_ticks = 0;
    r4_ls_task_ticks = 0;
    r4_ll_posted = true;
    xrTasks::Run(r4_ll_group, &r4_ll_task, xrTasks::Priority::Frame);
}

void r4_lamp_lists_end() {
    r4_ll_armed = nullptr;
    r4_ls_installed = nullptr;
    r4_ls_check_lamp = nullptr;
    r4_ll_join();
    r4_ll_ready = false;
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - the sun cascades' tasks are joined too
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - задачі каскадів сонця теж дочекано
    r4_sun_end();
}

void r4_lamp_list_arm(light* L) {
    r4_ll_armed = nullptr;
    r4_ls_installed = nullptr;
    r4_ls_check_lamp = nullptr;
    r4_ll_join(); // the first lamp of the view waits for the task
    if (!r4_ll_ready)
        return;
    const auto end = r4_ll_lamps.begin() + r4_ll_count;
    const auto it = std::lower_bound(r4_ll_lamps.begin(), end, L, r4_ll_less);
    if (it == end || it->L != L) { // not given to the worker ( a lamp tested this frame )
        if (r4_ll_measure)
            ++r4_ll_win_missing;
        return;
    }
    if (memcmp(&it->combine, &L->X.S.combine, sizeof(Fmatrix)) != 0) { // the lamp moved: the search as before
        if (r4_ll_measure)
            ++r4_ll_win_changed;
        return;
    }
    r4_ll_armed = &*it;
}

void r4_lamp_list_disarm() {
    r4_ll_armed = nullptr;
    r4_ls_installed = nullptr;
    r4_ls_check_lamp = nullptr;
}

// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the candidates of the shadowed lamps' bones phase
// ( r4_mtb_lamps_run, r4_R_render.cpp ): the objects of this frame's lamp lists ( the task worker's, read before any
// search takes its list ), in a sector the lamp's own traversal reaches when the task made it ( stage 2b-2 ), each
// object once. Nothing without the lists ( "r__lamp_lists 0" ) or with one task slot
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - кандидати фази кісток ламп з тінню
// ( r4_mtb_lamps_run, r4_R_render.cpp ): об'єкти списків ламп цього кадру ( від робочого потоку, прочитані до того,
// як будь-який пошук візьме свій список ), у секторі, до якого доходить власний прохід лампи, коли задача його
// зробила ( етап 2b-2 ), кожен об'єкт один раз. Нічого без списків ( "r__lamp_lists 0" ) або з одним слотом задач
static xr_vector<IRenderable*> r4_mtl_cand;
static void r4_lamp_bones(const xr_vector<light*>& lamps) {
    if (ps_r__mt_bones < 2 || lamps.empty() || xrTasks::Slots() <= 1)
        return;
    r4_ll_join(); // the task's lists ( else the first lamp's search waits for them )
    if (!r4_ll_ready || !r4_ll_lists)
        return;
    r4_mtl_cand.clear();
    const auto end = r4_ll_lamps.begin() + r4_ll_count;
    for (light* L : lamps) {
        const auto it = std::lower_bound(r4_ll_lamps.begin(), end, L, r4_ll_less);
        if (it == end || it->L != L || !it->list_ok)
            continue;
        const xr_vector<IRender_Sector*>& reach = it->view.sectors;
        for (ISpatial* s : it->list) {
            IRender_Sector* sector = s->spatial.sector;
            if (!sector)
                continue; // the search leaves it out too
            if (it->ls_ok && std::find(reach.begin(), reach.end(), sector) == reach.end())
                continue; // a sector the lamp's traversal does not reach
            if (IRenderable* r = s->dcast_Renderable())
                r4_mtl_cand.push_back(r);
        }
    }
    std::sort(r4_mtl_cand.begin(), r4_mtl_cand.end(), std::less<IRenderable*>());
    r4_mtl_cand.erase(std::unique(r4_mtl_cand.begin(), r4_mtl_cand.end()), r4_mtl_cand.end());
    r4_mtb_lamps_run(r4_mtl_cand);
}

bool r4_lamp_list_take(xr_vector<ISpatial*>& out, const CFrustum& view) {
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - a sun cascade's search ( r4_sun_arm )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - пошук каскаду сонця ( r4_sun_arm )
    if (r4_sun_armed)
        return r4_sun_list_take(out, view);
    r4_ll_lamp* l = r4_ll_armed;
    if (!l || !l->list_ok)
        return false;
    l->list_ok = false; // once
    if (r4_ll_lists == 2) {
        // the test: the query as before ( the picture of mode 0 ), compared with the worker's list
        g_SpatialSpace->q_frustum(out, ISpatial_DB::O_ORDERED, STYPE_RENDERABLE, view);
        if (r4_ll_measure) {
            ++r4_ll_win_compared;
            if (out != l->list)
                ++r4_ll_win_different;
        }
        return true;
    }
    out.swap(l->list);
    if (r4_ll_measure)
        ++r4_ll_win_taken;
    return true;
}

// stage 2b-2: the worker's traversal put into the state CPortalTraverser::traverse ( r__sector_traversal.cpp ) fills
// with the options 0: the same inputs, the same sectors in the same order, their frusta, the markers of the passed portals
bool r4_lamp_static_install(IRender_Sector* sector, Fvector& cop, Fmatrix& xform) {
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - a sun cascade's search ( r4_sun_arm )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - пошук каскаду сонця ( r4_sun_arm )
    if (r4_sun_armed)
        return r4_sun_static_install(sector, cop, xform);
    r4_ll_lamp* l = r4_ll_armed;
    if (!l || !l->ls_ok || r4_ls_mode != 1 || !r4_ls_frame_ok)
        return false;
    l->ls_ok = false; // once
    if (sector != l->start || !r4_same_bits(&cop, &l->position, sizeof(Fvector))) {
        if (r4_ll_measure)
            ++r4_ls_win_moved;
        return false;
    }
    if (!r4_ls_dual_same(*l)) { // fix 2: a portal the worker met with bDualRender lost it: the old traversal
        if (r4_ll_measure)
            ++r4_ls_win_dual;
        return false;
    }
    const CRender::r4_ls_view& v = l->view;
    Fmatrix m_viewport_01 = {
        1.f / 2.f, 0.0f, 0.0f, 0.0f, 0.0f, -1.f / 2.f,        0.0f,
        0.0f,      0.0f, 0.0f, 1.0f, 0.0f, 1.f / 2.f + 0 + 0, 1.f / 2.f + 0 + 0,
        0.0f,      1.0f
    };
    CPortalTraverser& T = PortalTraverser;
    T.i_marker++;
    T.i_options = 0;
    T.i_vBase = cop;
    T.i_mXFORM = xform;
    T.i_mXFORM_01.mul(m_viewport_01, xform);
    T.i_start = (CSector*)sector;
    T.r_sectors.clear();
    for (IRender_Sector* s : v.sectors) {
        CSector* S = (CSector*)s;
        S->r_marker = T.i_marker;
        T.r_sectors.push_back(s);
        S->r_frustums.clear();
        S->r_scissors.clear();
    }
    _scissor scissor;
    scissor.set(0, 0, 1, 1);
    scissor.depth = 0;
    for (u32 k = 0; k < v.frusta.size(); ++k) {
        CSector* S = (CSector*)v.sectors[v.owner[k]];
        S->r_frustums.push_back(v.frusta[k]);
        S->r_scissors.push_back(scissor);
    }
    for (IRender_Portal* p : v.passed) {
        CPortal* P = (CPortal*)p;
        P->marker = T.i_marker;
        P->bDualRender = FALSE;
    }
    r4_ls_installed = l;
    if (r4_ll_measure) {
        ++r4_ls_win_installed;
        r4_ls_win_acts += u32(v.acts.size());
    }
    return true;
}

void r4_lamp_static_replay() {
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - a sun cascade's search ( r4_sun_arm )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - пошук каскаду сонця ( r4_sun_arm )
    if (r4_sun_armed) {
        r4_sun_static_replay();
        return;
    }
    r4_ll_lamp* l = r4_ls_installed;
    r4_ls_installed = nullptr;
    if (l)
        RImplementation.r4_ls_replay(l->view);
}

// stage 2b-2, "r__lamp_static 2": the search's own traversal ( as before ) and the walk of its result compared with the
// worker's ( counted )
void r4_lamp_static_test(IRender_Sector* sector, Fvector& cop) {
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - a sun cascade's search ( r4_sun_arm )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - пошук каскаду сонця ( r4_sun_arm )
    if (r4_sun_armed) {
        r4_sun_static_test(sector, cop);
        return;
    }
    r4_ll_lamp* l = r4_ll_armed;
    if (!l || !l->ls_ok || r4_ls_mode != 2 || !r4_ls_frame_ok)
        return;
    l->ls_ok = false; // once
    if (sector != l->start || !r4_same_bits(&cop, &l->position, sizeof(Fvector)))
        return;
    if (!r4_ls_dual_same(*l)) { // fix 2: a portal the worker met with bDualRender lost it: not compared
        if (r4_ll_measure)
            ++r4_ls_win_dual;
        return;
    }
    const u32 diff = RImplementation.r4_ls_diff(l->view, r4_ls_cam_post, r4_ls_tmp);
    if (diff == 0) { // the same traversal: the old static walk below is checked against the worker's walk after it
        r4_ls_check_lamp = l;
        r4_ls_check_calls = r4_vis_split_n;
        r4_ls_check_lods = RImplementation.r4_ls_lods();
        r4_ls_check_counted = r4_vis_split_on;
    }
    if (r4_ll_measure) {
        ++r4_ls_win_compared;
        if (diff == 1)
            ++r4_ls_win_diff_portals;
        else if (diff == 2)
            ++r4_ls_win_diff_walk;
    }
}

// stage 2b-2, "r__lamp_static 2": after the search's own static walk ( as before ) - that walk against the worker's
void r4_lamp_static_after() {
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - a sun cascade's search ( r4_sun_arm )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - пошук каскаду сонця ( r4_sun_arm )
    if (r4_sun_armed) {
        r4_sun_static_after();
        return;
    }
    r4_ll_lamp* l = r4_ls_check_lamp;
    r4_ls_check_lamp = nullptr;
    if (!l)
        return;
    const bool counted = r4_ls_check_counted && r4_vis_split_on;
    const u32 res = RImplementation.r4_ls_check(l->view, r4_vis_split_n - r4_ls_check_calls, counted,
                                                RImplementation.r4_ls_lods() - r4_ls_check_lods);
    if (r4_ll_measure) {
        ++r4_ls_win_checked;
        if (res == 3)
            ++r4_ls_win_diff_leaf;
        else if (res == 4)
            ++r4_ls_win_diff_count;
    }
}

// stage 2b-2: r4_os_walk / r4_os_walk_leafs ( r__dsgraph_build.cpp ) for a shadowed lamp - the lamps' phase PHASE_SMAP
// ( the LOD's children are always walked ), no occlusion test ( HOM.Disable() before the lamps: CHOM::visible returns
// TRUE and writes nothing ), CalcSSA with the camera copied when the job was handed out. It reads the static trees only.
void CRender::r4_ls_walk(dxRender_Visual* V, u32 planes, CFrustum* f, const r4_ls_cam& cam,
                         xr_vector<r4_os_act>& out) {
    switch (V->Type) {
    case MT_PARTICLE_GROUP:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_MAIN_STATIC, planes});
        return;
    }
    vis_data& vis = V->vis;
    const EFC_Visible VIS = f->testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
    if (fcvNone == VIS)
        return;
    switch (V->Type) {
    case MT_HIERRARHY:
        for (dxRender_Visual* child : ((FHierrarhyVisual*)V)->children) {
            if (fcvPartial == VIS)
                r4_ls_walk(child, planes, f, cam, out);
            else
                r4_ls_walk_leafs(child, cam, out);
        }
        break;
    case MT_LOD: {
        FLOD* pV = (FLOD*)V;
        // CalcSSA ( r__dsgraph_build.cpp )
        float R = pV->vis.sphere.R + 0;
        float D = cam.pos.distance_to_sqr(pV->vis.sphere.P) + EPS;
        float ssa = R / D;
        ssa *= pV->lod_factor;
        if (ssa < cam.lod_a) {
            if (ssa < cam.discard)
                return;
            out.push_back(r4_os_act{V, D, ssa, R4OS_LOD, 0});
        }
        // ssa > r_ssaLOD_B || phase == PHASE_SMAP: the lamps search in PHASE_SMAP
        for (dxRender_Visual* child : pV->children)
            r4_ls_walk_leafs(child, cam, out);
    } break;
    default: // MT_TREE_ST, MT_TREE_PM and the other meshes: r_dsgraph_insert_static
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_LEAF, 0});
        break;
    }
}

void CRender::r4_ls_walk_leafs(dxRender_Visual* V, const r4_ls_cam& cam, xr_vector<r4_os_act>& out) {
    switch (V->Type) {
    case MT_PARTICLE_GROUP:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_MAIN_LEAFS, 0});
        return;
    }
    switch (V->Type) {
    case MT_HIERRARHY:
        for (dxRender_Visual* child : ((FHierrarhyVisual*)V)->children)
            r4_ls_walk_leafs(child, cam, out);
        break;
    case MT_LOD: {
        FLOD* pV = (FLOD*)V;
        // CalcSSA ( r__dsgraph_build.cpp )
        float R = pV->vis.sphere.R + 0;
        float D = cam.pos.distance_to_sqr(pV->vis.sphere.P) + EPS;
        float ssa = R / D;
        ssa *= pV->lod_factor;
        if (ssa < cam.lod_a) {
            if (ssa < cam.discard)
                return;
            out.push_back(r4_os_act{V, D, ssa, R4OS_LOD, 0});
        }
        // ssa > r_ssaLOD_B || phase == PHASE_SMAP: the lamps search in PHASE_SMAP
        for (dxRender_Visual* child : pV->children)
            r4_ls_walk_leafs(child, cam, out);
    } break;
    default: // MT_TREE_ST, MT_TREE_PM and the other meshes: r_dsgraph_insert_static
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_LEAF, 0});
        break;
    }
}

// the static loop of r_dsgraph_render_subspace: per sector in its order, per its frustum in order: set_Frustum +
// add_Geometry ( = add_Static( root, frustum.getMask() ) ), written down
void CRender::r4_ls_walk_view(r4_ls_view& v, const r4_ls_cam& cam) {
    for (u32 s = 0; s < v.sectors.size(); ++s) {
        dxRender_Visual* root = ((CSector*)v.sectors[s])->root();
        for (u32 k = 0; k < v.frusta.size(); ++k) {
            if (v.owner[k] != s)
                continue;
            CFrustum* f = &v.frusta[k];
            v.acts.push_back(r4_os_act{f, 0.f, 0.f, R4OS_FRUSTUM, 0});
            r4_ls_walk(root, f->getMask(), f, cam, v.acts);
        }
    }
}

// "r__lamp_static 2": the search's traversal ( PortalTraverser now ) against the worker's: 1 = the sectors or the
// frusta differ, 2 = the walk of the search's traversal differs from the worker's walk, 0 = the same
u32 CRender::r4_ls_diff(const r4_ls_view& w, const r4_ls_cam& cam, r4_ls_view& tmp) {
    tmp.sectors.clear();
    tmp.frusta.clear();
    tmp.owner.clear();
    tmp.passed.clear();
    tmp.acts.clear();
    for (u32 s = 0; s < PortalTraverser.r_sectors.size(); ++s) {
        CSector* S = (CSector*)PortalTraverser.r_sectors[s];
        tmp.sectors.push_back(S);
        for (const CFrustum& f : S->r_frustums) {
            tmp.frusta.push_back(f);
            tmp.owner.push_back(s);
        }
    }
    if (tmp.sectors != w.sectors)
        return 1;
    for (u32 s = 0; s < w.sectors.size(); ++s) { // per sector, its frusta in order
        u32 a = 0, b = 0;
        for (;;) {
            while (a < w.frusta.size() && w.owner[a] != s)
                ++a;
            while (b < tmp.frusta.size() && tmp.owner[b] != s)
                ++b;
            const bool end_a = a == w.frusta.size(), end_b = b == tmp.frusta.size();
            if (end_a || end_b) {
                if (end_a != end_b)
                    return 1;
                break;
            }
            if (!r4_ls_same(w.frusta[a], tmp.frusta[b]))
                return 1;
            ++a;
            ++b;
        }
    }
    r4_ls_walk_view(tmp, cam);
    if (tmp.acts.size() != w.acts.size())
        return 2;
    for (u32 i = 0; i < w.acts.size(); ++i) {
        const r4_os_act& x = w.acts[i];
        const r4_os_act& y = tmp.acts[i];
        if (x.kind != y.kind || x.n != y.n)
            return 2;
        if (x.kind == R4OS_FRUSTUM) {
            if (!r4_ls_same(*(const CFrustum*)x.p, *(const CFrustum*)y.p))
                return 2;
        } else if (x.p != y.p || !r4_same_bits(&x.D, &y.D, sizeof(float)) ||
                   !r4_same_bits(&x.ssa, &y.ssa, sizeof(float)))
            return 2;
    }
    return 0;
}

// "r__lamp_static 2", after the old static walk ( r_dsgraph_render_subspace ): every leaf the worker wrote down was
// given to r_dsgraph_insert_static in that walk ( its vis.marker is this search's marker ), and - when the walk has no
// skeleton or particle group ( their add_Static adds inserts and LOD entries of their own ) - the old walk made as many
// insert calls ( counted only in a measured window ) and LOD entries as the worker wrote down. 0 = the same, 3 = a leaf
// not given, 4 = the counts differ
u32 CRender::r4_ls_check(const r4_ls_view& w, u32 calls, bool counted, u32 lods) {
    u32 leafs = 0, lod_acts = 0;
    bool mains = false;
    for (const r4_os_act& a : w.acts) {
        if (a.kind == R4OS_LEAF) {
            ++leafs;
            if (((dxRender_Visual*)a.p)->vis.marker != RImplementation.marker)
                return 3;
        } else if (a.kind == R4OS_LOD)
            ++lod_acts;
        else if (a.kind == R4OS_MAIN_STATIC || a.kind == R4OS_MAIN_LEAFS)
            mains = true;
    }
    if (!mains && (lods != lod_acts || (counted && calls != leafs)))
        return 4;
    return 0;
}

void r4_lamp_lists_print(double frames) {
    const double f = frames > 0 ? frames : 1.0;
    const double ms = 1000.0 / double(CPU::qpc_freq);
    Msg("* Lamp lists ( stage 2b-1 ): r__lamp_lists %d | lamps given to the worker %.1f a frame, its task %.2f ms a "
        "frame, the main thread's wait %.3f ms a frame | lists taken %.1f, matrix changed %.1f, not given %.1f a frame "
        "| test: compared %u, different %u",
        ps_r__lamp_lists, r4_ll_win_lamps / f, r4_ll_win_task * ms / f, r4_ll_win_wait * ms / f, r4_ll_win_taken / f,
        r4_ll_win_changed / f, r4_ll_win_missing / f, r4_ll_win_compared, r4_ll_win_different);
    Msg("* Lamp static ( stage 2b-2 ): r__lamp_static %d | the worker's portals + walks %.2f ms a frame | put in %.1f a "
        "frame, %.0f walk steps a frame, sector or position changed %.1f a frame, frames left out %u, a portal with "
        "bDualRender lost on the lamp's way %.1f a frame ( portals with it at the join %.1f a frame ) | test: compared "
        "%u, different portals %u, different walk %u; old walk checked %u, leaf not given %u, counts differ %u",
        ps_r__lamp_static, r4_ls_win_task * ms / f, r4_ls_win_installed / f, r4_ls_win_acts / f, r4_ls_win_moved / f,
        r4_ls_win_frames_out, r4_ls_win_dual / f, r4_ls_win_dual_join / f, r4_ls_win_compared, r4_ls_win_diff_portals,
        r4_ls_win_diff_walk, r4_ls_win_checked,
        r4_ls_win_diff_leaf, r4_ls_win_diff_count);
    r4_ll_win_task = r4_ll_win_wait = r4_ls_win_task = 0;
    r4_ll_win_lamps = r4_ll_win_taken = r4_ll_win_changed = r4_ll_win_missing = 0;
    r4_ll_win_compared = r4_ll_win_different = 0;
    r4_ls_win_installed = r4_ls_win_acts = r4_ls_win_moved = r4_ls_win_frames_out = 0;
    r4_ls_win_compared = r4_ls_win_diff_portals = r4_ls_win_diff_walk = 0;
    r4_ls_win_checked = r4_ls_win_diff_leaf = r4_ls_win_diff_count = 0;
    r4_ls_win_dual = r4_ls_win_dual_join = 0;
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 3 - the "Sun early" line
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 - рядок "Sun early"
    r4_sun_print(f, ms);
}

// Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( r4_caster_cut.h; KB culling_system.md "Stage 4
// design" ): the lamp's numbers for the test, the test itself and the window's counts.
// Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( r4_caster_cut.h; база знань culling_system.md
// "Stage 4 design" ): числа лампи для перевірки, сама перевірка і лічильники вікна.
bool r4_caster_armed = false;
dxRender_Visual* r4_caster_parent = nullptr;

namespace {
struct r4_caster_lamp {
    Fvector p;      // the lamp
    Fvector cam;    // the camera
    Fplane side[4]; // the camera's side planes ( outward ), moved out by the shadow lookup offset
    u32 sides;
    float delta;    // 16 shadow map texels as an angle, rad
    float f;        // cos delta - T sin delta ( T = tanHalf x sqrt 2 ), not below 0
    float far_r;    // the far corner of the lamp's shadow view, m
};
r4_caster_lamp r4_cc;
u64 r4_cc_lamps = 0, r4_cc_lamps_all = 0;          // lamps; of them every visual cut-able
u64 r4_cc_items[2] = {0, 0}, r4_cc_cut[2] = {0, 0}; // [0] static, [1] dynamic
u64 r4_cc_tris = 0, r4_cc_tris_cut = 0;            // triangles
u64 r4_cc_time = 0;                                // the test's time, QPC ticks
u32 r4_cc_lamp_items = 0, r4_cc_lamp_cut = 0;      // the lamp in its search
// Written by Ivan Danko, 2026-12-15: culling step 2.2 - what the armed search does: counts ( the ruler ) and / or cuts
// Створено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - що робить увімкнений пошук: рахує ( замір ) і / або зрізає
bool r4_cc_count = false;  // "r__caster_ruler 1" + "cpu_frame_stats 1"
bool r4_cc_cut_on = false; // "r__caster_cut 1"

// true = the shadow of the sphere ( c, r ) cannot reach the visible part of the main view
// true = тінь сфери ( c, r ) не може дістати видиму частину головного виду
bool r4_caster_out(const Fvector& c, float r) {
    Fvector u;
    u.sub(c, r4_cc.p);
    const float D = u.magnitude();
    if (D <= r + 0.05f)
        return false; // the lamp inside the sphere
    const float th = std::asin(std::min(r / D, 1.f)) + r4_cc.delta;
    if (th >= deg2rad(80.f))
        return false; // too wide
    u.div(D);
    const float tan_th = std::tan(th);
    const float a0 = (D - r) * r4_cc.f * std::cos(th);
    const float a1 = std::max(a0, r4_cc.far_r);
    Fvector c0, c1;
    c0.mad(r4_cc.p, u, a0);
    c1.mad(r4_cc.p, u, a1);
    const float r0 = a0 * tan_th, r1 = a1 * tan_th;
    bool out = false;
    for (u32 i = 0; i < r4_cc.sides && !out; ++i)
        out = r4_cc.side[i].classify(c0) > r0 && r4_cc.side[i].classify(c1) > r1;
    if (!out)
        return false;
    // the region must stay farther than 2 m from the camera ( the HUD's points, the actor's own body )
    Fvector w;
    w.sub(r4_cc.cam, c0);
    const float t = std::min(std::max(w.dotproduct(u), 0.f), a1 - a0);
    Fvector q;
    q.mad(c0, u, t);
    const float keep = r1 + 2.f;
    return q.distance_to_sqr(r4_cc.cam) > keep * keep;
}

// Edited by Ivan Danko, 2026-12-15: culling step 2.2 - returns true when the cut is on and the visual is cut-able
// ( its insert is skipped ); counts only for the ruler
// Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - повертає true, коли зріз увімкнено і візуал можна
// відсікти ( його вставка пропускається ); рахує лише для заміру
bool r4_caster_count(dxRender_Visual* V, const Fvector& c, float r, u32 kind) {
    if (!r4_cc_count)
        return r4_cc_cut_on && r4_caster_out(c, r);
    const u64 t0 = CPU::QPC();
    const bool cut = r4_caster_out(c, r);
    r4_cc_time += CPU::QPC() - t0;
    const IRender_Mesh* M = dynamic_cast<const IRender_Mesh*>(V);
    const u64 tris = M ? M->dwPrimitives : 0;
    ++r4_cc_items[kind];
    r4_cc_tris += tris;
    ++r4_cc_lamp_items;
    if (cut) {
        ++r4_cc_cut[kind];
        r4_cc_tris_cut += tris;
        ++r4_cc_lamp_cut;
    }
    return cut && r4_cc_cut_on;
}
} // namespace

void r4_caster_arm(light* L) {
    r4_caster_armed = false;
    r4_caster_parent = nullptr;
    // Edited by Ivan Danko, 2026-12-15: culling step 2.2 - armed for the ruler ( "r__caster_ruler 1" +
    // "cpu_frame_stats 1" ) and / or for the cut ( "r__caster_cut 1" ); never in the 3D scope lens view
    // Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - вмикається для заміру ( "r__caster_ruler 1" +
    // "cpu_frame_stats 1" ) і / або для зрізу ( "r__caster_cut 1" ); ніколи у виді лінзи 3D-прицілу
    r4_cc_count = ps_r__caster_ruler == 1 && ps_cpu_frame_stats;
    r4_cc_cut_on = ps_r__caster_cut == 1;
    if ((!r4_cc_count && !r4_cc_cut_on) || Device.scopeLensPass)
        return;
    const float size = float(L->X.S.size);
    const float h = L->X.S.project._22;
    if (size < 1.f || h <= EPS_S)
        return;
    const float tan_half = 1.f / h;
    r4_cc.p = L->position;
    r4_cc.cam = Device.vCameraPosition;
    r4_cc.delta = 16.f * 2.f * tan_half / size;
    r4_cc.f = std::max(0.f, std::cos(r4_cc.delta) - tan_half * 1.41421356f * std::sin(r4_cc.delta));
    r4_cc.far_r = (L->range + EPS_S) * std::sqrt(1.f + 2.f * tan_half * tan_half);
    // the lookup offset of the SSS lamp shader ( accum_base.ps: 0.015 + 0.025 + ssfx_shadow_bias.x ) + 0.1 m
    // зсув читання тіні шейдера лампи SSS ( accum_base.ps: 0.015 + 0.025 + ssfx_shadow_bias.x ) + 0,1 м
    // Edited by Ivan Danko, 2026-12-15: culling step 2.2 - SSS off ( ssfx_session_enable 0 ): the game's lamp shader
    // reads at P + N x 0.015 ( accum_base.ps after its #else ) and filters within 5 texels ( shadow.h: shadow_hw,
    // shadowtest 2.7 x the jitter, shadow_pcss; + the hardware PCF ), inside 0.14 m and the 16 texels here;
    // ssfx_shadow_bias is an SSS value
    // Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - SSS вимкнено ( ssfx_session_enable 0 ): шейдер лампи
    // гри читає в P + N x 0.015 ( accum_base.ps після його #else ) і фільтрує в межах 5 текселів ( shadow.h:
    // shadow_hw, shadowtest 2.7 x jitter, shadow_pcss; + апаратний PCF ), це в межах 0,14 м і 16 текселів тут;
    // ssfx_shadow_bias - значення SSS
    const float m = 0.04f + (ssfx_session_enable ? ps_ssfx_shadow_bias.x : 0.f) + 0.1f;
    CFrustum F;
    Fmatrix M = Device.mFullTransform;
    F.CreateFromMatrix(M, FRUSTUM_P_LRTB);
    r4_cc.sides = 0;
    for (int i = 0; i < F.p_count && r4_cc.sides < 4; ++i) {
        r4_cc.side[r4_cc.sides].n = F.planes[i].n;
        r4_cc.side[r4_cc.sides].d = F.planes[i].d - m;
        ++r4_cc.sides;
    }
    r4_cc_lamp_items = r4_cc_lamp_cut = 0;
    r4_caster_armed = true;
}

void r4_caster_disarm() {
    if (!r4_caster_armed)
        return;
    r4_caster_armed = false;
    r4_caster_parent = nullptr;
    // Edited by Ivan Danko, 2026-12-15: culling step 2.2 - the lamps are counted for the ruler only
    // Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - лампи рахуються лише для заміру
    if (r4_cc_count) {
        ++r4_cc_lamps;
        if (r4_cc_lamp_items && r4_cc_lamp_cut == r4_cc_lamp_items)
            ++r4_cc_lamps_all;
    }
}

// Edited by Ivan Danko, 2026-12-15: culling step 2.2 - r4_caster_static / r4_caster_dynamic return the cut
// ( r4_caster_count )
// Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - r4_caster_static / r4_caster_dynamic повертають зріз
// ( r4_caster_count )
bool r4_caster_static(dxRender_Visual* V) {
    return r4_caster_count(V, V->vis.sphere.P, V->vis.sphere.R + 0.05f, 0);
}

bool r4_caster_dynamic(dxRender_Visual* V, const Fvector& center, const Fmatrix* xf) {
    float s = 1.f;
    if (xf)
        s = std::sqrt(std::max(xf->i.square_magnitude(), std::max(xf->j.square_magnitude(), xf->k.square_magnitude())));
    if (r4_caster_parent && xf) {
        Fvector c;
        xf->transform_tiny(c, r4_caster_parent->vis.sphere.P);
        return r4_caster_count(V, c, r4_caster_parent->vis.sphere.R * s * 1.25f + 0.25f, 1);
    }
    return r4_caster_count(V, center, V->vis.sphere.R * s + 0.05f, 1);
}

void r4_caster_ruler_print(double frames) {
    if (ps_r__caster_ruler == 1) {
        const double f = frames > 0 ? frames : 1.0;
        const double ms = 1000.0 / double(CPU::qpc_freq);
        const double items = double(r4_cc_items[0] + r4_cc_items[1]);
        const double cut = double(r4_cc_cut[0] + r4_cc_cut[1]);
        Msg("* Caster cut ( stage 4 ruler ): lamps %.1f a frame, of them every visual cut-able %.1f | visuals %.1f a "
            "frame ( static %.1f | dynamic %.1f ), cut-able %.1f ( static %.1f | dynamic %.1f ) = %.1f %% | triangles "
            "%.0f a frame, cut-able %.0f = %.1f %% | the test %.3f ms a frame ( its 2 clock reads included )",
            r4_cc_lamps / f, r4_cc_lamps_all / f, items / f, r4_cc_items[0] / f, r4_cc_items[1] / f, cut / f,
            r4_cc_cut[0] / f, r4_cc_cut[1] / f, items > 0 ? 100.0 * cut / items : 0.0, r4_cc_tris / f,
            r4_cc_tris_cut / f, r4_cc_tris ? 100.0 * double(r4_cc_tris_cut) / double(r4_cc_tris) : 0.0,
            r4_cc_time * ms / f);
    }
    r4_cc_lamps = r4_cc_lamps_all = r4_cc_tris = r4_cc_tris_cut = r4_cc_time = 0;
    r4_cc_items[0] = r4_cc_items[1] = r4_cc_cut[0] = r4_cc_cut[1] = 0;
}

// Written by Ivan Danko, 2026-12-10: Crowd ruler C-3 ( plan step 3c; r4_frame_parts.h ) - the 5 s
// window of the shadowed lamps by kind and by shape ( "cpu_frame_stats 1" only, the main thread,
// not the 3D scope lens view; counted, nothing changed ). The kind: a level lamp ( Light_DB:
// flags.bStatic; a point light's face gets it from its light in light::export_ ), a lamp on for
// less than 1 s, a lamp on for 1 s or more ( light::r4_on_time, light::set_active ). The shape: a
// spot, or one of the six faces of a point light.
// Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-3 ( крок 3в плану; r4_frame_parts.h ) -
// вікно 5 с ламп з тінню за видом і за формою ( лише "cpu_frame_stats 1", головний потік, не вид
// 3D-приціла; лічиться, нічого не змінюється ). Вид: лампа рівня ( Light_DB: flags.bStatic; грань
// точкового світла бере його від свого світла в light::export_ ), лампа, увімкнена менше 1 с,
// лампа, увімкнена 1 с і довше ( light::r4_on_time, light::set_active ). Форма: прожектор або
// одна з шести граней точкового світла.
namespace {
struct r4_lk_cell {
    double searched = 0; // lamps whose shadow search ran
    double drawn = 0;    // of them: drawn into a shadow map
    double ticks = 0;    // their search + drawing time
};
r4_lk_cell r4_lk_win[3][2]; // [ level, on < 1 s, on >= 1 s ][ spot, point light face ]
} // namespace

void r4_lamp_kind_add(light* L, u64 ticks, bool drawn) {
    const bool face = L->flags.type == IRender_Light::OMNIPART;
    const bool level = face ? L->r4_level : L->flags.bStatic != 0;
    const u32 kind = level ? 0 : (Device.dwTimeGlobal - L->r4_on_time < 1000 ? 1 : 2);
    r4_lk_cell& c = r4_lk_win[kind][face ? 1 : 0];
    c.searched += 1;
    if (drawn)
        c.drawn += 1;
    c.ticks += double(ticks);
}

// Written by Ivan Danko, 2026-12-11: the shot shadow cut - its counters ( xrRenderCommon\Light_DB.cpp ) share the
// C-3 window: emptied and printed with it
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - його лічильники ( xrRenderCommon\Light_DB.cpp ) ділять
// вікно C-3: порожніють і друкуються разом з ним
extern u32 r4_shot_seen, r4_shot_kept, r4_shot_lost, r4_shot_faded, r4_shot_late;
extern int ps_r__shot_shadow_cut, ps_r__shot_shadow_near;

void r4_lamp_kind_reset() {
    for (auto& row : r4_lk_win)
        for (auto& c : row)
            c = r4_lk_cell();
    r4_shot_seen = r4_shot_kept = r4_shot_lost = r4_shot_faded = r4_shot_late = 0;
}

void r4_lamp_kind_print(double frames) {
    const double f = frames > 0 ? frames : 1.0;
    const double ms = 1000.0 / double(CPU::qpc_freq);
    const auto& w = r4_lk_win;
    Msg("* Lamps by kind ( Crowd C-3 ) [a frame, avg: searched ( drawn ) ms]: level - spots %.1f ( "
        "%.1f ) %.2f, point faces %.1f ( %.1f ) %.2f | on < 1 s ( shots, explosions ) - spots %.1f ( "
        "%.1f ) %.2f, point faces %.1f ( %.1f ) %.2f | on >= 1 s ( torches, fires ) - spots %.1f ( "
        "%.1f ) %.2f, point faces %.1f ( %.1f ) %.2f",
        w[0][0].searched / f, w[0][0].drawn / f, w[0][0].ticks * ms / f, w[0][1].searched / f,
        w[0][1].drawn / f, w[0][1].ticks * ms / f, w[1][0].searched / f, w[1][0].drawn / f,
        w[1][0].ticks * ms / f, w[1][1].searched / f, w[1][1].drawn / f, w[1][1].ticks * ms / f,
        w[2][0].searched / f, w[2][0].drawn / f, w[2][0].ticks * ms / f, w[2][1].searched / f,
        w[2][1].drawn / f, w[2][1].ticks * ms / f);
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut - its line ( the main view; in mode 0 nothing is cut )
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - його рядок ( основний вигляд; у режимі 0 зрізу немає )
    // Edited by Ivan Danko, 2026-12-11: fixes 1 + 2 ( review ) - of the cut ones: faded out ( not drawn ); added
    // after the lamps ( the transparent pass's walk: not drawn in that frame, as before )
    // Змінено (Ivan Danko, 2026-12-11): виправлення 1 + 2 ( перевірка ) - зі зрізаних: згаслі ( не малюються );
    // додані після ламп ( обхід прозорого проходу: у тому кадрі не малюються, як раніше )
    Msg("* Shot shadows ( r__shot_shadow_cut %d, r__shot_shadow_near %d ) [a frame, avg]: weapon shot lights with a "
        "shadow %.2f, kept it %.2f, lost it %.2f ( faded out, not drawn %.2f ) | added after the lamps ( not drawn "
        "in that frame, as before ) %.2f",
        ps_r__shot_shadow_cut, ps_r__shot_shadow_near, r4_shot_seen / f, r4_shot_kept / f, r4_shot_lost / f,
        r4_shot_faded / f, r4_shot_late / f);
    r4_lamp_kind_reset();
}

// Written by Ivan Danko, 2026-12-11: the shot shadow cut, the stall finder ( a temporary ruler ). Runs 67-69: with
// "r__shot_shadow_cut 1" only, some frames spend ~23 ms of the CPU in render_lights( LP_normal ) ( "* Lamps, main
// view": "not tested this frame" worst ), the GPU "lights" part then ~27 ms; the reads of the lamps' tests stay
// ~0.02 ms. This call's blocks are timed; a call of >= 10 ms ( "cpu_frame_stats 1", the main view ) goes to the log
// as one "~ Lamps stall" line. Only measured: the work is the same.
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів, пошук затримки ( тимчасова лінійка ). Прогони 67-69:
// лише в "r__shot_shadow_cut 1" деякі кадри витрачають ~23 мс CPU в render_lights( LP_normal ), GPU "lights" тоді
// ~27 мс; читання тестів ламп ~0,02 мс. Блоки цього виклику заміряні; виклик >= 10 мс ( "cpu_frame_stats 1",
// основний вигляд ) іде в лог одним рядком "~ Lamps stall". Лише замір: робота та сама.
namespace {
struct r4_lstall {
    u64 start = 0, mark = 0; // the call's start, the last block's end ( QPC ticks; 0 = not measured )
    double block[9] = {};    // ms by block, in the order of the print
    u32 atlases = 0, points = 0, cut = 0, cut_in = 0; // atlases; point lights taken, of them cut ( camera inside )
    double cut_ms = 0, pt_max = 0;                     // the cut point lights' time; the slowest point light
    // Edited by Ivan Danko, 2026-12-11: ruler 2 - the atlases' swap + clear; each shadowed lamp's steps
    // Змінено (Ivan Danko, 2026-12-11): лінійка 2 - заміна + очищення атласів; кроки кожної лампи з тінню
    double clear_ms = 0;
    struct lamp {
        double search, draw, graph, end; // ms: the search, the drawing ( of it render_graph(0) ), svis.end + rest
        u32 size, face;                  // its shadow map's size; its face ( OMNIPART ), 9 = not a face
        float range, dist;               // its range; the camera's distance to it
        bool shot, drawn;                // switched on < 1 s ago ( a shot, an explosion ); casters were drawn
    } lamps[24];
    u32 lamp_n = 0;
    float pt_range = 0, pt_dist = 0;
    bool pt_cut = false;
};

double r4_ls_ms(u64 ticks) {
    static const double freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return double(f.QuadPart);
    }();
    return double(ticks) * 1000.0 / freq;
}

// the block b ends here
void r4_ls_block(r4_lstall& s, u32 b) {
    if (!s.start)
        return;
    const u64 now = frame_part_now();
    s.block[b] += r4_ls_ms(now - s.mark);
    s.mark = now;
}

// a point light taken ( its test and its light ), timed from "from"
void r4_ls_point(r4_lstall& s, light* L, u64 from) {
    const double ms = r4_ls_ms(frame_part_now() - from);
    const float dist = Device.vCameraPosition.distance_to(L->position);
    ++s.points;
    if (L->r4_shot_cut) {
        ++s.cut;
        s.cut_ms += ms;
        if (dist < L->range)
            ++s.cut_in;
    }
    if (ms > s.pt_max) {
        s.pt_max = ms;
        s.pt_range = L->range;
        s.pt_dist = dist;
        s.pt_cut = L->r4_shot_cut;
    }
}

// Written by Ivan Danko, 2026-12-11: ruler 2 - one shadowed lamp's steps ( t0 its start, t1 the search's end, t2 / t3
// around render_graph(0), 0 when nothing was drawn, t4 the drawing's end )
// Створено (Ivan Danko, 2026-12-11): лінійка 2 - кроки однієї лампи з тінню ( t0 початок, t1 кінець пошуку, t2 / t3
// навколо render_graph(0), 0 коли нічого не малювалось, t4 кінець малювання )
void r4_ls_lamp(r4_lstall& s, light* L, u64 t0, u64 t1, u64 t2, u64 t3, u64 t4, bool drawn) {
    if (!t0 || s.lamp_n >= 24)
        return;
    r4_lstall::lamp& l = s.lamps[s.lamp_n++];
    l.search = r4_ls_ms(t1 - t0);
    l.draw = r4_ls_ms(t4 - t1);
    l.graph = t3 > t2 && t2 ? r4_ls_ms(t3 - t2) : 0.0;
    l.end = r4_ls_ms(frame_part_now() - t4);
    l.size = L->X.S.size;
    l.face = L->flags.type == IRender_Light::OMNIPART ? u32(L->omnipart_num) : 9;
    l.range = L->range;
    l.dist = Device.vCameraPosition.distance_to(L->position);
    l.shot = Device.dwTimeGlobal - L->r4_on_time < 1000;
    l.drawn = drawn;
}

// the call ends: >= 10 ms -> one log line
void r4_ls_print(const r4_lstall& s, u32 shadowed, bool normal) {
    if (!s.start)
        return;
    const double total = r4_ls_ms(frame_part_now() - s.start);
    if (total < 10.0)
        return;
    Msg("~ Lamps stall %.1f ms ( %s, r__shot_shadow_cut %d ): tests + matrices %.2f | packing %.2f | shadow maps "
        "%.2f | accumulator switch %.2f | point in the loop %.2f | spot in the loop %.2f | shadowed lights + "
        "volumetric %.2f | points left %.2f | spots left %.2f || atlases %u, shadowed %u, point lights %u, of them "
        "cut %u ( camera inside %u ) %.2f ms | slowest point light %.2f ms ( %s, range %.1f, distance %.1f )",
        total, normal ? "not tested this frame" : "tested this frame", ps_r__shot_shadow_cut, s.block[0],
        s.block[1], s.block[2], s.block[3], s.block[4], s.block[5], s.block[6], s.block[7], s.block[8], s.atlases,
        shadowed, s.points, s.cut, s.cut_in, s.cut_ms, s.pt_max, s.pt_cut ? "a cut shot light" : "not cut",
        s.pt_range, s.pt_dist);
    // Edited by Ivan Danko, 2026-12-11: ruler 2 - the second line: the lamps, the slowest first
    // Змінено (Ivan Danko, 2026-12-11): лінійка 2 - другий рядок: лампи, найповільніші першими
    u32 order[24];
    for (u32 i = 0; i < s.lamp_n; ++i)
        order[i] = i;
    std::sort(order, order + s.lamp_n, [&s](u32 a, u32 b) {
        const r4_lstall::lamp &x = s.lamps[a], &y = s.lamps[b];
        return x.search + x.draw + x.end > y.search + y.draw + y.end;
    });
    char line[1536];
    int pos = std::snprintf(line, sizeof(line),
                            "~ Lamps stall, shadowed lamps ( the slowest first ): the atlases' swap + clear %.2f ms, "
                            "lamps %u |", s.clear_ms, s.lamp_n);
    for (u32 k = 0; k < s.lamp_n && k < 8 && pos > 0 && pos < int(sizeof(line)); ++k) {
        const r4_lstall::lamp& l = s.lamps[order[k]];
        pos += std::snprintf(line + pos, sizeof(line) - size_t(pos),
                             " %s face %u size %u R %.1f d %.1f: search %.2f, drawing %.2f ( graph %.2f ), end "
                             "%.2f%s |", l.shot ? "shot" : "lamp", l.face, l.size, l.range, l.dist, l.search, l.draw,
                             l.graph, l.end, l.drawn ? "" : ", nothing drawn");
    }
    Msg("%s", line);
}
} // namespace

void CRender::render_lights(light_Package& LP) {
    // Written by Ivan Danko, 2026-12-11: the stall finder ( above ) - this call's blocks
    // Створено (Ivan Danko, 2026-12-11): пошук затримки ( вище ) - блоки цього виклику
    r4_lstall r4_ls;
    if (ps_cpu_frame_stats && !Device.scopeLensPass)
        r4_ls.start = r4_ls.mark = frame_part_now();
    const u32 r4_ls_shadowed = u32(LP.v_shadowed.size());
    //////////////////////////////////////////////////////////////////////////
    // Refactor order based on ability to pack shadow-maps
    // 1. calculate area + sort in descending order
    // const	u16		smap_unassigned		= u16(-1);
    {
        xr_vector<light*>& source = LP.v_shadowed;
        for (u32 it = 0; it < source.size(); it++) {
            light* L = source[it];
            // Edited by Ivan Danko, 2026-12-08: the lamps' measurement, the test read timed ( r4_lamp_visible )
            // Змінено (Ivan Danko, 2026-12-08): замір ламп, читання тесту з часом ( r4_lamp_visible )
            // Edited by Ivan Danko, 2026-12-11: fix 3 - a lamp whose range does not pass the shadow map's near plane
            // is dropped ( r4_lamp_no_reach ); its test is still read first
            // Змінено (Ivan Danko, 2026-12-11): виправлення 3 - лампу, чий радіус не сягає ближньої площини карти
            // тіні, прибрано; її перевірку все одно спершу прочитано
            if (!r4_lamp_visible(L) || r4_lamp_no_reach(L)) {
                source.erase(source.begin() + it);
                it--;
            } else {
                LR.compute_xf_spot(L);
            }
        }
    }

    r4_ls_block(r4_ls, 0); // stall finder: tests + matrices
    // 2. refactor - infact we could go from the backside and sort in ascending order
    {
        xr_vector<light*>& source = LP.v_shadowed;
        xr_vector<light*> refactored;
        refactored.reserve(source.size());
        u32 total = source.size();

        for (u16 smap_ID = 0; refactored.size() != total; smap_ID++) {
            LP_smap_pool.initialize(RImplementation.o.smapsize);
            std::sort(source.begin(), source.end(), pred_area);
            for (u32 test = 0; test < source.size(); test++) {
                light* L = source[test];
                SMAP_Rect R;
                if (LP_smap_pool.push(R, L->X.S.size)) {
                    // OK
                    L->X.S.posX = R.min.x;
                    L->X.S.posY = R.min.y;
                    L->vis.smap_ID = smap_ID;
                    refactored.push_back(L);
                    source.erase(source.begin() + test);
                    test--;
                }
            }
        }

        // save (lights are popped from back)
        std::reverse(refactored.begin(), refactored.end());
        LP.v_shadowed = refactored;
    }

    r4_ls_block(r4_ls, 1); // stall finder: packing
    PIX_EVENT(SHADOWED_LIGHTS);

    //////////////////////////////////////////////////////////////////////////
    // sort lights by importance???
    // while (has_any_lights_that_cast_shadows) {
    //		if (has_point_shadowed)		->	generate point shadowmap
    //		if (has_spot_shadowed)		->	generate spot shadowmap
    //		switch-to-accumulator
    //		if (has_point_unshadowed)	-> 	accum point unshadowed
    //		if (has_spot_unshadowed)	-> 	accum spot unshadowed
    //		if (was_point_shadowed)		->	accum point shadowed
    //		if (was_spot_shadowed)		->	accum spot shadowed
    //	}
    //	if (left_some_lights_that_doesn't cast shadows)
    //		accumulate them
    // Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the bones phase of these lamps' skeletons,
    // before their searches ( r4_lamp_bones above )
    // Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - фаза кісток скелетів цих ламп, перед їхніми
    // пошуками ( r4_lamp_bones вище )
    r4_lamp_bones(LP.v_shadowed);
    HOM.Disable();
    while (LP.v_shadowed.size()) {
        // if (has_spot_shadowed)
        xr_vector<light*> L_spot_s;
        stats.s_used++;
        if (r4_ls.start)
            ++r4_ls.atlases; // stall finder
        // Written by Ivan Danko, 2026-12-08: the lamps' measurement - one more shadow map atlas
        // Створено (Ivan Danko, 2026-12-08): замір ламп - ще один атлас карт тіней
        r4_lamp_count(R4V_LAMPS_ATLAS, 1);

        // Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 ( "r__smap_pair" ) - this atlas takes the other
        // depth texture of the pair: its clear and its casters need not wait for the reads of the atlas before
        // Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 ( "r__smap_pair" ) - цей атлас бере іншу текстуру
        // глибини з пари: його очищення і його тіні не чекають читань попереднього атласу
        const u64 r4_ls_cl = r4_ls.start ? frame_part_now() : 0; // stall finder, ruler 2: the swap + clear
        if (ps_r__smap_pair > 0)
            Target->smap_pair_swap();
        // generate spot shadowmap
        Target->phase_smap_spot_clear();
        if (r4_ls_cl)
            r4_ls.clear_ms += r4_ls_ms(frame_part_now() - r4_ls_cl);
        // Written by Ivan Danko, 2026-12-08: the lamps' measurement - a GPU sub-part ends here: the atlas's clear
        // Створено (Ivan Danko, 2026-12-08): замір ламп - тут закінчується ділянка GPU: очищення атласу
        r4_gpu_sub_mark("lamp shadows, clear");
        xr_vector<light*>& source = LP.v_shadowed;
        light* L = source.back();
        u16 sid = L->vis.smap_ID;
        while (true) {
            if (source.empty())
                break;
            L = source.back();
            if (L->vis.smap_ID != sid)
                break;
            source.pop_back();
            const u64 r4_ls_t0 = r4_ls.start ? frame_part_now() : 0; // stall finder, ruler 2: this lamp
            // Edited by Ivan Danko, 2026-11-14: the 3D scope lens pass does not put the lamp into
            // this list: it issues no shadow test (light_smapvis.cpp), and the list keeps the main
            // view's lamps, whose tests the main view's next pass reads.
            // Змінено (Ivan Danko, 2026-11-14): прохід 3D-лінзи не кладе ліхтар у цей список:
            // він перевірки тіні не робить (light_smapvis.cpp), а список зберігає ліхтарі
            // основного кадру, чиї перевірки читає наступний прохід основного кадру.
            if (!Device.scopeLensPass)
                Lights_LastFrame.push_back(L);

            // render
            phase = PHASE_SMAP;
            if (RImplementation.o.Tshadows)
                r_pmask(true, true);
            else
                r_pmask(true, false);
            L->svis.begin();
            PIX_EVENT(SHADOWED_LIGHTS_RENDER_SUBSPACE);
            // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - this lamp's search, measured
            // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - пошук цієї лампи, заміряний
            // Written by Ivan Danko, 2026-12-08: ruler 2-0 - this search's static meshes and their inserts, then the
            // CPU time of this lamp's drawing ( r4_frame_parts.h )
            // Створено (Ivan Danko, 2026-12-08): замір 2-0 - статичні меші цього пошуку та їхні вставки, потім
            // час CPU малювання цієї лампи ( r4_frame_parts.h )
            r4_vis_split_begin();
            const u64 vis_start = r4_vis_now();
            // Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - this lamp's object list from the task worker, when it has the
            // same matrix ( r4_lamp_lists.h ); the search below takes it instead of its query
            // Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - список об'єктів цієї лампи від робочого потоку, коли в нього та
            // сама матриця ( r4_lamp_lists.h ); пошук нижче бере його замість свого запиту
            // Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 - this lamp's visuals are tested in its search
            // ( r4_caster_cut.h; "r__caster_ruler 1" only, counted, nothing skipped )
            // Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 - візуали цієї лампи перевіряються в її пошуку
            // ( r4_caster_cut.h; лише "r__caster_ruler 1", підрахунок, нічого не пропускається )
            r4_caster_arm(L);
            r4_lamp_list_arm(L);
            // Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - this search marks the skeletons it asks
            // for and counts its calls ( r4_mtb_lamps_mark, r4_R_render.cpp )
            // Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - цей пошук позначає скелети, кістки
            // яких він просить, і лічить свої виклики ( r4_mtb_lamps_mark, r4_R_render.cpp )
            r4_mtb_lamps_mark(true);
            r_dsgraph_render_subspace(L->spatial.sector, L->X.S.combine, L->position, TRUE);
            r4_mtb_lamps_mark(false);
            r4_lamp_list_disarm();
            r4_caster_disarm();
            r4_vis_add(R4V_LAMPS, vis_start, 1);
            r4_vis_split_end(R4V_LAMPS_INS, R4V_LAMPS_STATIC);
            const u64 draw_start = r4_vis_now();
            const u64 r4_ls_t1 = r4_ls_t0 ? frame_part_now() : 0; // ruler 2: the search's end
            u64 r4_ls_t2 = 0, r4_ls_t3 = 0;                         // ruler 2: around render_graph(0)
            bool bNormal = mapNormalPasses[0][0].size() || mapMatrixPasses[0][0].size();
            bool bSpecial =
                mapNormalPasses[1][0].size() || mapMatrixPasses[1][0].size() || mapSorted.size();
            // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - this lamp's shadow
            // map: drawn, with the transparent shadow pass, that pass only for the strict-sorted list
            // ( r4_ps_smap_view, ParticleEffect.cpp; "cpu_frame_stats 1" only )
            // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - карта тіні цієї
            // лампи: намальована, з прозорим проходом тіні, цей прохід лише для строго
            // відсортованого списку ( r4_ps_smap_view, ParticleEffect.cpp; лише "cpu_frame_stats 1" )
            if (ps_cpu_frame_stats)
                r4_ps_smap_view(true, bNormal || bSpecial, bSpecial,
                                bSpecial && !(mapNormalPasses[1][0].size() || mapMatrixPasses[1][0].size()));
            if (bNormal || bSpecial) {
                stats.s_merged++;
                // Written by Ivan Danko, 2026-12-08: the lamps' measurement - a lamp drawn into the atlas, its texels
                // Створено (Ivan Danko, 2026-12-08): замір ламп - лампа, намальована в атлас, її текселі
                r4_lamp_count(R4V_LAMPS_SMAP, 1);
                r4_lamp_count(R4V_LAMPS_TEXELS, L->X.S.size * L->X.S.size);
                L_spot_s.push_back(L);
                Target->phase_smap_spot(L);
                RCache.set_xform_world(Fidentity);
                RCache.set_xform_view(L->X.S.view);
                RCache.set_xform_project(L->X.S.project);
                r4_ls_t2 = r4_ls_t0 ? frame_part_now() : 0;
                r_dsgraph_render_graph(0);
                r4_ls_t3 = r4_ls_t2 ? frame_part_now() : 0;
                // Screen Space Shaders. Monolith r2_R_lights.cpp:169-177. Grass goes into this
                // lamp's shadow map, faded around the lamp itself rather than around the camera -
                // that is what fade_distance = -1 means to the detail manager.
                if (Details) {
                    if (check_grass_shadow(L, ViewBase)) {
                        // Written by Ivan Danko, 2026-12-08: the lamps' measurement - the objects end here, the
                        // grass marks its own work ( r4_grass_gpu.cpp )
                        // Створено (Ivan Danko, 2026-12-08): замір ламп - тут закінчуються об'єкти, трава мітить
                        // свою роботу ( r4_grass_gpu.cpp )
                        r4_gpu_sub_mark("lamp shadows, objects");
                        Details->fade_distance = -1; // Use light position to calc "fade"
                        Details->light_position.set(L->position);
                        Details->Render();
                    }
                }
                L->X.S.transluent = FALSE;
                if (bSpecial) {
                    L->X.S.transluent = TRUE;
                    // Written by Ivan Danko, 2026-12-08: the lamps' measurement - the objects end before the
                    // transparent ones, these end after their drawing
                    // Створено (Ivan Danko, 2026-12-08): замір ламп - об'єкти закінчуються перед прозорими, а
                    // прозорі - після свого малювання
                    r4_gpu_sub_mark("lamp shadows, objects");
                    Target->phase_smap_spot_tsh(L);
                    PIX_EVENT(SHADOWED_LIGHTS_RENDER_GRAPH);
                    r_dsgraph_render_graph(1); // normal level, secondary priority
                    PIX_EVENT(SHADOWED_LIGHTS_RENDER_SORTED);
                    r_dsgraph_render_sorted(); // strict-sorted geoms
                    r4_gpu_sub_mark("lamp shadows, transparent objects");
                }
            } else {
                stats.s_finalclip++;
            }
            // Written by Ivan Danko, 2026-12-08: ruler 2-0 - this lamp's drawing ends here
            // Створено (Ivan Danko, 2026-12-08): замір 2-0 - тут закінчується малювання цієї лампи
            const u64 r4_ls_t4 = r4_ls_t0 ? frame_part_now() : 0; // ruler 2: the drawing's end
            r4_vis_add(R4V_LAMPS_DRAW, draw_start, 1);
            // Written by Ivan Danko, 2026-12-10: Crowd ruler C-3 ( plan step 3c ) - this lamp's search
            // + drawing, by its kind ( r4_lamp_kind_add above; "cpu_frame_stats 1" only: without it
            // vis_start is 0 )
            // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-3 ( крок 3в плану ) - пошук + малювання
            // цієї лампи, за її видом ( r4_lamp_kind_add вище; лише "cpu_frame_stats 1": без нього
            // vis_start = 0 )
            if (vis_start && !Device.scopeLensPass)
                r4_lamp_kind_add(L, frame_part_now() - vis_start, bNormal || bSpecial);
            L->svis.end();
            r_pmask(true, false);
            r4_ls_lamp(r4_ls, L, r4_ls_t0, r4_ls_t1, r4_ls_t2, r4_ls_t3, r4_ls_t4, bNormal || bSpecial);
        }

        // Written by Ivan Danko, 2026-12-08: the lamps' measurement - the objects of this atlas end here ( the ones
        // after the last mark above )
        // Створено (Ivan Danko, 2026-12-08): замір ламп - тут закінчуються об'єкти цього атласу ( ті, що після
        // останньої мітки вище )
        r4_gpu_sub_mark("lamp shadows, objects");
        PIX_EVENT(UNSHADOWED_LIGHTS);

        r4_ls_block(r4_ls, 2); // stall finder: shadow maps
        //		switch-to-accumulator
        Target->phase_accumulator();
        HOM.Disable();
        r4_ls_block(r4_ls, 3); // stall finder: accumulator switch

        PIX_EVENT(POINT_LIGHTS);

        //		if (has_point_unshadowed)	-> 	accum point unshadowed
        if (!LP.v_point.empty()) {
            light* L = LP.v_point.back();
            LP.v_point.pop_back();
            const u64 r4_ls_pt = r4_ls.start ? frame_part_now() : 0; // stall finder
            // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - the test read timed, the lamp counted, a GPU
            // sub-part ends after its light
            // Змінено (Ivan Danko, 2026-12-08): замір ламп - читання тесту з часом, лампа злічена, ділянка GPU
            // закінчується після її світла
            if (r4_lamp_visible(L)) {
                Target->accum_point(L);
                render_indirect(L);
                r4_lamp_count(R4V_LAMPS_LIT, 1);
                r4_gpu_sub_mark("lamp light, no shadows");
            }
            if (r4_ls_pt)
                r4_ls_point(r4_ls, L, r4_ls_pt); // stall finder
        }
        r4_ls_block(r4_ls, 4); // stall finder: point in the loop

        PIX_EVENT(SPOT_LIGHTS);

        //		if (has_spot_unshadowed)	-> 	accum spot unshadowed
        if (!LP.v_spot.empty()) {
            light* L = LP.v_spot.back();
            LP.v_spot.pop_back();
            // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - as for the point lamp above
            // Змінено (Ivan Danko, 2026-12-08): замір ламп - як для точкової лампи вище
            if (r4_lamp_visible(L)) {
                LR.compute_xf_spot(L);
                Target->accum_spot(L);
                render_indirect(L);
                r4_lamp_count(R4V_LAMPS_LIT, 1);
                r4_gpu_sub_mark("lamp light, no shadows");
            }
        }

        r4_ls_block(r4_ls, 5); // stall finder: spot in the loop
        PIX_EVENT(SPOT_LIGHTS_ACCUM_VOLUMETRIC);

        //		if (was_spot_shadowed)		->	accum spot shadowed
        if (!L_spot_s.empty()) {
            PIX_EVENT(ACCUM_SPOT);
            if (RImplementation.o.ssfx_volumetric) {
                // Screen Space Shaders, Monolith r2_R_lights.cpp: each light's fog is drawn right
                // after its lighting into the 1/8 resolution rt_ssfx_volumetric. u_setrt() does not
                // set the viewport, so it is set to that size here and restored afterwards; with
                // the full screen viewport only the top left corner of the fog reached the buffer.
                PIX_EVENT(ACCUM_VOLUMETRIC);
                for (u32 it = 0; it < L_spot_s.size(); it++) {
                    Target->accum_spot(L_spot_s[it]);
                    render_indirect(L_spot_s[it]);
                    // Written by Ivan Danko, 2026-12-08: the lamps' measurement - a GPU sub-part ends after the light
                    // Створено (Ivan Danko, 2026-12-08): замір ламп - ділянка GPU закінчується після світла
                    r4_gpu_sub_mark("lamp light, shadows");

                    if (RImplementation.o.advancedpp &&
                        ps_r2_ls_flags.is(R2FLAG_VOLUMETRIC_LIGHTS)) {
                        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
                        // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
                        const float w = float(r4_scale_w());
                        const float h = float(r4_scale_h());

                        Target->set_viewport_size(HW.pContext, w / 8, h / 8);
                        Target->accum_volumetric(L_spot_s[it]);
                        Target->set_viewport_size(HW.pContext, w, h);
                        // Written by Ivan Danko, 2026-12-08: the lamps' measurement - accum_volumetric drew when
                        // the flag stayed on; then a GPU sub-part ends here
                        // Створено (Ivan Danko, 2026-12-08): замір ламп - accum_volumetric малював, коли прапорець
                        // лишився ввімкненим; тоді тут закінчується ділянка GPU
                        if (L_spot_s[it]->flags.bVolumetric) {
                            r4_lamp_count(R4V_LAMPS_VOLUME, 1);
                            r4_gpu_sub_mark("lamp volumetric light");
                        }
                    }
                }
            } else {
                for (u32 it = 0; it < L_spot_s.size(); it++) {
                    Target->accum_spot(L_spot_s[it]);
                    render_indirect(L_spot_s[it]);
                }
                // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - a GPU sub-part after the lights, the
                // volumetric draws counted ( braces added ), a GPU sub-part after them
                // Змінено (Ivan Danko, 2026-12-08): замір ламп - ділянка GPU після світла, малювання об'ємного
                // світла злічені ( додано дужки ), ділянка GPU після них
                r4_gpu_sub_mark("lamp light, shadows");

                PIX_EVENT(ACCUM_VOLUMETRIC);
                if (RImplementation.o.advancedpp && ps_r2_ls_flags.is(R2FLAG_VOLUMETRIC_LIGHTS)) {
                    for (u32 it = 0; it < L_spot_s.size(); it++) {
                        Target->accum_volumetric(L_spot_s[it]);
                        if (L_spot_s[it]->flags.bVolumetric)
                            r4_lamp_count(R4V_LAMPS_VOLUME, 1);
                    }
                    r4_gpu_sub_mark("lamp volumetric light");
                }
            }

            L_spot_s.clear();
            // Written by Ivan Danko, 2026-12-09: the GPU plan, design S4 - the test "r__smap_pair 2" ( smap_pair_check above )
            // Створено (Ivan Danko, 2026-12-09): план GPU, проєкт S4 - перевірка "r__smap_pair 2" ( smap_pair_check вище )
            smap_pair_check(Target);
        }
        r4_ls_block(r4_ls, 6); // stall finder: shadowed lights + volumetric
    }

    PIX_EVENT(POINT_LIGHTS_ACCUM);
    // Point lighting (unshadowed, if left)
    if (!LP.v_point.empty()) {
        xr_vector<light*>& Lvec = LP.v_point;
        for (u32 pid = 0; pid < Lvec.size(); pid++) {
            // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - the test read timed, the lamp counted; a GPU
            // sub-part ends after the loop
            // Змінено (Ivan Danko, 2026-12-08): замір ламп - читання тесту з часом, лампа злічена; ділянка GPU
            // закінчується після циклу
            const u64 r4_ls_pt = r4_ls.start ? frame_part_now() : 0; // stall finder
            if (r4_lamp_visible(Lvec[pid])) {
                render_indirect(Lvec[pid]);
                Target->accum_point(Lvec[pid]);
                r4_lamp_count(R4V_LAMPS_LIT, 1);
            }
            if (r4_ls_pt)
                r4_ls_point(r4_ls, Lvec[pid], r4_ls_pt);
        }
        r4_gpu_sub_mark("lamp light, no shadows");
        Lvec.clear();
    }

    r4_ls_block(r4_ls, 7); // stall finder: points left
    PIX_EVENT(SPOT_LIGHTS_ACCUM);
    // Spot lighting (unshadowed, if left)
    if (!LP.v_spot.empty()) {
        xr_vector<light*>& Lvec = LP.v_spot;
        for (u32 pid = 0; pid < Lvec.size(); pid++) {
            // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - as for the point lamps above
            // Змінено (Ivan Danko, 2026-12-08): замір ламп - як для точкових ламп вище
            if (r4_lamp_visible(Lvec[pid])) {
                LR.compute_xf_spot(Lvec[pid]);
                render_indirect(Lvec[pid]);
                Target->accum_spot(Lvec[pid]);
                r4_lamp_count(R4V_LAMPS_LIT, 1);
            }
        }
        r4_gpu_sub_mark("lamp light, no shadows");
        Lvec.clear();
    }
    r4_ls_block(r4_ls, 8); // stall finder: spots left
    r4_ls_print(r4_ls, r4_ls_shadowed, &LP == &LP_normal);
}

void CRender::render_indirect(light* L) {
    if (!ps_r2_ls_flags.test(R2FLAG_GI))
        return;

    light LIGEN;
    LIGEN.set_type(IRender_Light::REFLECTED);
    LIGEN.set_shadow(false);
    LIGEN.set_cone(PI_DIV_2 * 2.f);

    xr_vector<light_indirect>& Lvec = L->indirect;
    if (Lvec.empty())
        return;
    float LE = L->color.intensity();
    for (u32 it = 0; it < Lvec.size(); it++) {
        light_indirect& LI = Lvec[it];

        // energy and color
        float LIE = LE * LI.E;
        if (LIE < ps_r2_GI_clip)
            continue;
        Fvector T;
        T.set(L->color.r, L->color.g, L->color.b).mul(LI.E);
        LIGEN.set_color(T.x, T.y, T.z);

        // geometric
        Fvector L_up, L_right;
        L_up.set(0, 1, 0);
        if (xr::abs(L_up.dotproduct(LI.D)) > .99f)
            L_up.set(0, 0, 1);
        L_right.crossproduct(L_up, LI.D).normalize();
        LIGEN.spatial.sector = LI.S;
        LIGEN.set_position(LI.P);
        LIGEN.set_rotation(LI.D, L_right);

        // range
        // dist^2 / range^2 = A - has infinity number of solutions
        // approximate energy by linear fallof Emax / (1 + x) = Emin
        float Emax = LIE;
        float Emin = 1.f / 255.f;
        float x = (Emax - Emin) / Emin;
        if (x < 0.1f)
            continue;
        LIGEN.set_range(x);

        Target->accum_reflected(&LIGEN);
    }
}
