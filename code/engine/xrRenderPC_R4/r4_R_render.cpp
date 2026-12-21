#include "stdafx.h"
#include "xrEngine/igame_persistent.h"
#include "xrRenderCommon/FBasicVisual.h"
#include "xrEngine/customhud.h"
#include "xrEngine/xr_object.h"

#include "xrRenderCommon/QueryHelper.h"
// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the render parts
// Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини рендеру
#include "r4_frame_parts.h"
// Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - the lamps' object lists on a task worker
// Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - списки об'єктів ламп на робочому потоці
#include "r4_lamp_lists.h"
// Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( r4_caster_cut.h )
// Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( r4_caster_cut.h )
#include "r4_caster_cut.h"
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( r4_occ_ruler.h )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( r4_occ_ruler.h )
#include "r4_occ_ruler.h"
// Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the visual types ( MT_* )
// Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - типи візуалів ( MT_* )
#include "xrEngine/fmesh.h"
// Edited by Ivan Danko, 2026-11-17: FPS plan step 2b; edited by Ivan Danko, 2026-12-05: FPS plan step 4e - the
// particle worker ( r4_ps_worker_* below )
// Змінено (Ivan Danko, 2026-11-17): крок 2б плану FPS; змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - потік
// частинок ( r4_ps_worker_* нижче )
#include "xrRenderCommon/ParticleEffect.h"
#include "xrRenderCommon/ParticleGroup.h"
#include "xrEngine/PS_instance.h"
#include "xrEngine/frame_parts.h"
#include "xrCore/xrTasks.h"
// Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the skeletons of the bones phase ( CKinematics,
// IKinematicsAnimated )
// Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - скелети фази кісток ( CKinematics,
// IKinematicsAnimated )
#include "xrRenderCommon/SkeletonCustom.h"
#include "xrRender/KinematicsAnimated.h"

// Written by Ivan Danko, 2026-12-10: FPS plan step 2b part B ( back; xrRenderCommon\ParticleEffect.cpp, r4_ps_geom_* ):
// the transparent pass's walk opens the queue of the particle vertex buffer ( render_forward, after the wait for the
// particle worker ); the measurement line follows the particle lines ( r4_vis_view_end )
// Створено (Ivan Danko, 2026-12-10): крок 2б плану FPS, частина B ( повернута; xrRenderCommon\ParticleEffect.cpp,
// r4_ps_geom_* ): обхід проходу прозорого відкриває чергу буфера вершин частинок ( render_forward, після очікування
// потоку частинок ); рядок заміру йде за рядками частинок ( r4_vis_view_end )
extern bool r4_ps_geom_pass;
void r4_ps_geom_frame_end();
void r4_ps_geom_print();
void r4_ps_geom_reset();

// Written by Ivan Danko, 2026-11-15: FPS fix step 1 "do not draw what cannot be seen" ( "r__far_cull",
// "r__occlusion_ext", xrRender_console.cpp ). Far small: an object whose diameter on the screen
// ( measured on a 1080-pixel-high screen with this view's zoom - the 3D scope lens has its own ) is
// under the limit is neither drawn nor updated in this view; characters and monsters always stay;
// the objects the game would drop anyway at its own size limit are dropped before their update
// now. Static meshes: r__dsgraph_build.cpp. Occlusion test: the 3D scope lens view uses the main
// view's buffer of this frame, the main view after the lens gets its test back ( it stayed off
// while aiming ), the transparent pass ( particles ) skips what this frame's test found hidden.
// "cpu_frame_stats 1" prints what was cut.
// Створено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS "не малювати те, чого не видно"
// ( "r__far_cull", "r__occlusion_ext", xrRender_console.cpp ). Дрібне далеке: об'єкт, діаметр
// якого на екрані ( міряється на екрані висотою 1080 пікселів зі збільшенням цього виду - лінза
// 3D-прицілу має своє ) менший за межу, у цьому виді не малюється й не оновлюється; персонажі й
// монстри лишаються завжди; об'єкти, які гра й так відкинула б за своєю межею розміру, тепер
// відкидаються до оновлення. Статичні сітки: r__dsgraph_build.cpp. Перевірка перекриття: вид
// лінзи 3D-прицілу використовує буфер основного виду цього кадру, основний вид після лінзи
// отримує свою перевірку назад ( під час прицілювання вона лишалася вимкненою ), прохід
// прозорого ( частинки ) пропускає те, що перевірка цього кадру визнала прихованим.
// "cpu_frame_stats 1" пише, скільки відкинуто.
extern int ps_r__far_cull;
extern int ps_r__occlusion_ext;
extern ENGINE_API int ps_cpu_frame_stats;
extern float r_ssaDISCARD;
float r4_far_cut_static_k = 0.f;           // r__dsgraph_build.cpp
int r4_far_cut_count_view = -1;            // r__dsgraph_build.cpp
u32 r4_far_cut_static_count[2] = { 0, 0 }; // r__dsgraph_build.cpp
// Written by Ivan Danko, 2026-12-06: the culling system, stage 1 ( "r__transparent_static", r__dsgraph_build.cpp ):
// the mode of the transparent pass's static walk ( render_main sets it for its static loop only ) and the counts
// "cpu_frame_stats 1" prints ( vis_cut_view_end )
// Створено (Ivan Danko, 2026-12-06): система відсікання, етап 1 ( "r__transparent_static", r__dsgraph_build.cpp ):
// режим статичного обходу проходу прозорого ( render_main задає його лише для свого циклу статичних сіток ) і
// лічильники, які друкує "cpu_frame_stats 1" ( vis_cut_view_end )
extern int ps_r__transparent_static;
int r4_tp_mode = -1;                   // r__dsgraph_build.cpp
u32 r4_tp_count[2][2] = {};            // r__dsgraph_build.cpp: [view][0 inserts, 1 of them without the mark]
bool r4_tp_branch(dxRender_Visual* V); // r__dsgraph_build.cpp
// Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( "r__one_search", r4.h ): the switches and the
// units the print shows ( "cpu_frame_stats 1", every 5 s )
// Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( "r__one_search", r4.h ): перемикачі та
// частини, які показує друк ( "cpu_frame_stats 1", кожні 5 с )
extern int ps_r__one_search;
extern int ps_r__one_search_depth;
static u64 r4_os_units_sum = 0; // the units of the searches since the last print
static u32 r4_os_searches = 0;  // the searches since the last print

// Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" ( SkeletonRigid.cpp ) - the bones phase of the deferred
// pass ( render_main below ). The pass first only tests its objects and keeps the visible ones in their order. The
// main thread updates the animations of their skeletons ( the game's animation callbacks stay on it ), the task
// workers calculate the bones, the main thread calls the visual callbacks the workers left ( IK, attachments, script
// actions ); then the kept objects are drawn in the same order. These skeletons stay with the drawing on the main
// thread: one drawn by its LOD, the view entity, one the drawing did not ask for in the last frame ( the drawing
// decides: a new object, a hidden or HUD item, an invisible monster ), one with this frame's bones ready, one with an
// update-tracks callback or with a physics bone callback ( ODE and the spatial database ), a single one. The ruler
// window: two lines after the "One search" line every 5 seconds ( "cpu_frame_stats 1", only when the split pass ran )
// Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" ( SkeletonRigid.cpp ) - фаза кісток відкладеного
// проходу ( render_main нижче ). Прохід спершу лише перевіряє свої об'єкти й зберігає видимі в їхньому порядку.
// Основний потік оновлює анімації їхніх скелетів ( зворотні виклики анімацій гри лишаються на ньому ), робочі потоки
// задач рахують кістки, основний потік викликає візуальні зворотні виклики, які залишили робочі потоки ( IK,
// приєднані предмети, дії скриптів ); потім збережені об'єкти малюються в тому самому порядку. Ці скелети лишаються
// малюванню на основному потоці: той, що малюється своїм LOD, сутність виду, той, чиї кістки малювання не просило в
// минулому кадрі ( вирішує малювання: новий об'єкт, схований предмет або предмет HUD, невидимий монстр ), той, чиї
// кістки цього кадру готові, той, що має зворотний виклик оновлення доріжок або фізичний зворотний виклик кістки
// ( ODE і просторова база ), єдиний. Вікно заміру: два рядки після рядка "One search" кожні 5 секунд
// ( "cpu_frame_stats 1", лише коли прохід з поділом працював )
extern int ps_r__mt_bones;
extern float r_ssaLOD_A;
void r4_mtb_set_replay(bool on, bool count);                  // SkeletonRigid.cpp
void r4_mtb_take_counts(u32& ready, u32& calc, u32& skipped); // SkeletonRigid.cpp

namespace {
struct r4_mtb_window {
    u32 frames = 0, last_frame = 0, passes = 0, phases = 0, skipped = 0;
    u64 prep = 0, phase = 0, worst = 0, finish = 0, work = 0;
    double kept = 0, skel = 0, workers = 0, alone = 0, lod = 0, view = 0, fresh = 0, ready = 0, tracks = 0;
    double phys = 0, draw_ready = 0, draw_calc = 0;
};
r4_mtb_window r4_mtb_win;
xr_vector<IRenderable*> r4_mtb_list; // the objects the split pass keeps, in its order
xr_vector<CKinematics*> r4_mtb_skel; // the skeletons of the phase
std::atomic<u64> r4_mtb_work(0);     // the phase's CalculateBones time on all threads ( "cpu_frame_stats 1" )

// a physics bone callback ( CPHElement::BonesCallBack can move ODE bodies and the shell in the spatial database )
bool r4_mtb_physics(CKinematics* K) {
    for (u16 i = 0, n = K->LL_BoneCount(); i < n; ++i) {
        CBoneInstance& B = K->LL_GetBoneInstance(i);
        if (B.callback() && B.callback_type() == bctPhysics)
            return true;
    }
    return false;
}

// the bones phase: the main thread, between the tests and the drawing of the split pass
void r4_mtb_run(IRenderable* view) {
    const bool stats = ps_cpu_frame_stats != 0;
    const u64 t0 = stats ? frame_part_now() : 0;
    u32 skel = 0, lod = 0, viewn = 0, fresh = 0, ready = 0, tracks = 0, phys = 0;
    r4_mtb_skel.clear();
    for (IRenderable* r : r4_mtb_list) {
        dxRender_Visual* V = (dxRender_Visual*)r->renderable.visual;
        if (!V || (V->Type != MT_SKELETON_ANIM && V->Type != MT_SKELETON_RIGID))
            continue;
        CKinematics* K = (CKinematics*)V;
        ++skel;
        if (K->m_lod) {
            // the LOD test of add_leafs_Dynamic ( r__dsgraph_build.cpp ), with the object's own matrix
            Fvector p;
            r->renderable.xform.transform_tiny(p, K->vis.sphere.P);
            if (K->vis.sphere.R / 2.f / (Device.vCameraPosition.distance_to_sqr(p) + EPS) < r_ssaLOD_A) {
                ++lod;
                continue;
            }
        }
        if (r == view) {
            ++viewn;
            continue;
        }
        if (Device.dwFrame - K->r4_mtb_seen > 1) {
            ++fresh;
            continue; // the drawing did not ask for these bones in the last frame: it decides now
        }
        if (K->r4_mtb_ready_now()) {
            ++ready;
            continue;
        }
        IKinematicsAnimated* A = K->dcast_PKinematicsAnimated();
        if (A && A->GetUpdateTracksCalback()) {
            ++tracks;
            continue;
        }
        if (r4_mtb_physics(K)) {
            ++phys;
            continue;
        }
        r4_mtb_skel.push_back(K);
    }
    const u32 n = u32(r4_mtb_skel.size());
    const u64 ts = stats ? frame_part_now() : 0;
    u64 t1 = ts, t2 = ts, t3 = ts;
    if (n > 1) {
        for (CKinematics* K : r4_mtb_skel)
            K->r4_mtb_prepare();
        t1 = stats ? frame_part_now() : 0;
        const u32 pieces = 2 * xrTasks::Slots();
        xrTasks::ParallelFor(n, (n + pieces - 1) / pieces, [stats](u32 b, u32 e) {
            for (u32 i = b; i < e; ++i) {
                const u64 t = stats ? frame_part_now() : 0;
                r4_mtb_skel[i]->r4_mtb_calc();
                if (t)
                    r4_mtb_work.fetch_add(frame_part_now() - t, std::memory_order_relaxed);
            }
        });
        t2 = stats ? frame_part_now() : 0;
        for (CKinematics* K : r4_mtb_skel)
            K->r4_mtb_finish();
        t3 = stats ? frame_part_now() : 0;
    }
    r4_mtb_set_replay(true, stats);
    r4_mtb_window& w = r4_mtb_win;
    if (!stats) {
        w = r4_mtb_window();
        r4_mtb_work.store(0, std::memory_order_relaxed);
        return;
    }
    if (w.last_frame != Device.dwFrame) {
        w.last_frame = Device.dwFrame;
        ++w.frames;
    }
    ++w.passes;
    w.kept += double(r4_mtb_list.size());
    w.skel += skel;
    w.lod += lod;
    w.view += viewn;
    w.fresh += fresh;
    w.ready += ready;
    w.tracks += tracks;
    w.phys += phys;
    w.prep += t1 - t0;
    if (n > 1) {
        ++w.phases;
        w.workers += n;
        w.phase += t2 - t1;
        w.worst = std::max(w.worst, t2 - t1);
        w.finish += t3 - t2;
    } else
        w.alone += n;
    w.work += r4_mtb_work.exchange(0, std::memory_order_relaxed);
}

// after the drawing of the kept objects: the main thread's calls in it
void r4_mtb_replay_end() {
    r4_mtb_set_replay(false, false);
    u32 ready = 0, calc = 0, skipped = 0;
    r4_mtb_take_counts(ready, calc, skipped);
    if (!ps_cpu_frame_stats)
        return;
    r4_mtb_win.draw_ready += ready;
    r4_mtb_win.draw_calc += calc;
    r4_mtb_win.skipped += skipped;
}

// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the window of the shadowed lamps' bones phase
// ( r4_mtb_lamps_run, r4_mtb_lamps_mark below; "cpu_frame_stats 1" ): two lines after the "Bones phase" lines
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - вікно фази кісток ламп з тінню ( r4_mtb_lamps_run,
// r4_mtb_lamps_mark нижче; "cpu_frame_stats 1" ): два рядки після рядків "Bones phase"
struct r4_mtl_window {
    u32 frames = 0, last_frame = 0, calls = 0, phases = 0, skipped = 0;
    u64 prep = 0, phase = 0, worst = 0, finish = 0, work = 0;
    double cand = 0, skel = 0, workers = 0, alone = 0, lod = 0, view = 0, fresh = 0, ready = 0, tracks = 0;
    double phys = 0, draw_ready = 0, draw_calc = 0;
};
r4_mtl_window r4_mtl_win;
bool r4_mtl_marking = false; // a lamp's search marks the skeletons and counts its calls now ( r4_mtb_lamps_mark )
// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the same window for the sun cascades' phases
// ( r4_mtb_sub_phase, r4_mtb_sun_mark below ) and their candidates
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - те саме вікно для фаз каскадів сонця
// ( r4_mtb_sub_phase, r4_mtb_sun_mark нижче ) і їхні кандидати
r4_mtl_window r4_mtsun_win;
bool r4_mtsun_marking = false;         // a sun cascade's search marks the skeletons and counts its calls now
xr_vector<IRenderable*> r4_mtsun_cand; // the candidates of a sun cascade's phase ( r4_mtb_sub_phase )

// the two lines of a shadow view's window ( after the lines of r4_mtb_print ), then a new window
// Edited by Ivan Danko, 2026-12-16: the window, the view's name and the name of its candidates are given ( the
// shadowed lamps, the sun cascades )
// Змінено (Ivan Danko, 2026-12-16): вікно, назва виду і назва його кандидатів задаються ( лампи з тінню, каскади
// сонця )
void r4_mtl_print_view(r4_mtl_window& w, const char* name, const char* found) {
    if (!w.frames) {
        w = r4_mtl_window();
        return;
    }
    const double f = double(w.frames), ms = 1000.0 / double(CPU::qpc_freq);
    Msg("* Bones phase, %s ( step 1.3 ): r__mt_bones %d | a frame: phase calls %.2f, phases %.2f, %s %.1f, "
        "skeletons %.1f = on the workers %.1f + with the searches: single %.1f, LOD %.1f, view entity %.1f, not "
        "asked in the last frame %.1f, ready %.1f, tracks callback %.1f, physics bones %.1f",
        name, ps_r__mt_bones, w.calls / f, w.phases / f, found, w.cand / f, w.skel / f, w.workers / f, w.alone / f,
        w.lod / f, w.view / f, w.fresh / f, w.ready / f, w.tracks / f, w.phys / f);
    Msg("* Bones phase, %s [a frame, avg ms]: main thread: selection + animations %.3f, phase wall %.3f ( worst "
        "%.3f ), visual callbacks %.3f | bone work on all threads %.3f | the searches' calls: ready %.1f, calculated "
        "%.1f | skipped on a busy lock %u in the window",
        name, w.prep * ms / f, w.phase * ms / f, w.worst * ms, w.finish * ms / f, w.work * ms / f, w.draw_ready / f,
        w.draw_calc / f, w.skipped);
    w = r4_mtl_window();
}

// the shadowed lamps' two lines, then the sun cascades' two lines
void r4_mtl_print() {
    r4_mtl_print_view(r4_mtl_win, "shadowed lamps", "objects in the lamp lists");
    r4_mtl_print_view(r4_mtsun_win, "sun cascades", "objects the searches draw");
}

// the two lines of the window ( r4v_print ), then a new window
void r4_mtb_print() {
    r4_mtb_window& w = r4_mtb_win;
    if (!w.passes) {
        w = r4_mtb_window();
        r4_mtl_print(); // Edited by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the lamps' lines
        return;
    }
    const double f = double(w.frames), ms = 1000.0 / double(CPU::qpc_freq);
    Msg("* Bones phase ( step 1.3 ): r__mt_bones %d, task slots %u | a frame: split passes %.2f, phases %.2f, kept "
        "objects %.1f, skeletons %.1f = on the workers %.1f + with the drawing: single %.1f, LOD %.1f, view entity "
        "%.1f, not asked in the last frame %.1f, ready %.1f, tracks callback %.1f, physics bones %.1f",
        ps_r__mt_bones, xrTasks::Slots(), w.passes / f, w.phases / f, w.kept / f, w.skel / f, w.workers / f,
        w.alone / f, w.lod / f, w.view / f, w.fresh / f, w.ready / f, w.tracks / f, w.phys / f);
    Msg("* Bones phase ( step 1.3 ) [a frame, avg ms]: main thread: selection + animations %.3f, phase wall %.3f "
        "( worst %.3f ), visual callbacks %.3f | bone work on all threads %.3f | the drawing's calls: ready %.1f, "
        "calculated %.1f | skipped on a busy lock %u in the window",
        w.prep * ms / f, w.phase * ms / f, w.worst * ms, w.finish * ms / f, w.work * ms / f, w.draw_ready / f,
        w.draw_calc / f, w.skipped);
    w = r4_mtb_window();
    // Edited by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the lamps' lines ( r4_mtl_print above )
    // Змінено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - рядки ламп ( r4_mtl_print вище )
    r4_mtl_print();
}
} // namespace

// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" ( xrRender_console.cpp ) - the bones phase of the
// shadowed lamps ( r2_R_lights.cpp: render_lights calls it before the searches of its lamps; the candidates = the
// objects of this frame's lamp lists, each once ). The skeletons are taken by the rules of r4_mtb_run and get their
// bones by its steps ( the main thread updates the animations, the task workers calculate the bones, the main thread
// calls the visual callbacks ); the lamps' searches then find these bones ready. A lamp's search marks the skeletons
// whose bones it asks for ( r4_mtb_seen ) and counts its calls ( r4_mtb_lamps_mark ): the next frame's phases take them
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" ( xrRender_console.cpp ) - фаза кісток ламп з тінню
// ( r2_R_lights.cpp: render_lights викликає її перед пошуками своїх ламп; кандидати = об'єкти списків ламп цього
// кадру, кожен один раз ). Скелети беруться за правилами r4_mtb_run і отримують кістки його кроками ( основний потік
// оновлює анімації, робочі потоки задач рахують кістки, основний потік викликає візуальні зворотні виклики ); пошуки
// ламп потім знаходять ці кістки готовими. Пошук лампи позначає скелети, кістки яких він просить ( r4_mtb_seen ), і
// лічить свої виклики ( r4_mtb_lamps_mark ): фази наступного кадру беруть їх
namespace {
// Edited by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" - the body of the lamps' phase ( r4_mtb_lamps_run below )
// for any shadow view: the candidates' phase, its numbers into the view's window w ( the lamps' r4_mtl_win, the sun
// cascades' r4_mtsun_win )
// Змінено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" - тіло фази ламп ( r4_mtb_lamps_run нижче ) для
// будь-якого виду тіні: фаза кандидатів, її числа у вікно виду w ( r4_mtl_win ламп, r4_mtsun_win каскадів сонця )
void r4_mtb_view_run(const xr_vector<IRenderable*>& cand, r4_mtl_window& w) {
    const bool stats = ps_cpu_frame_stats != 0;
    const u64 t0 = stats ? frame_part_now() : 0;
    CObject* r4_view_obj = g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
    IRenderable* view = r4_view_obj ? r4_view_obj->dcast_Renderable() : nullptr;
    u32 skel = 0, lod = 0, viewn = 0, fresh = 0, ready = 0, tracks = 0, phys = 0;
    r4_mtb_skel.clear();
    for (IRenderable* r : cand) {
        dxRender_Visual* V = (dxRender_Visual*)r->renderable.visual;
        if (!V || (V->Type != MT_SKELETON_ANIM && V->Type != MT_SKELETON_RIGID))
            continue;
        CKinematics* K = (CKinematics*)V;
        ++skel;
        if (K->m_lod) {
            // the LOD test of add_leafs_Dynamic ( r__dsgraph_build.cpp ), with the object's own matrix
            Fvector p;
            r->renderable.xform.transform_tiny(p, K->vis.sphere.P);
            if (K->vis.sphere.R / 2.f / (Device.vCameraPosition.distance_to_sqr(p) + EPS) < r_ssaLOD_A) {
                ++lod;
                continue;
            }
        }
        if (r == view) {
            ++viewn;
            continue;
        }
        if (Device.dwFrame - K->r4_mtb_seen > 1) {
            ++fresh;
            continue; // no search or drawing asked for these bones in the last frame: the search decides now
        }
        if (K->r4_mtb_ready_now()) {
            ++ready;
            continue; // the main view, the sun or an earlier lamps' phase calculated them in this frame
        }
        IKinematicsAnimated* A = K->dcast_PKinematicsAnimated();
        if (A && A->GetUpdateTracksCalback()) {
            ++tracks;
            continue;
        }
        if (r4_mtb_physics(K)) {
            ++phys;
            continue;
        }
        r4_mtb_skel.push_back(K);
    }
    const u32 n = u32(r4_mtb_skel.size());
    const u64 ts = stats ? frame_part_now() : 0;
    u64 t1 = ts, t2 = ts, t3 = ts;
    if (n > 1) {
        for (CKinematics* K : r4_mtb_skel)
            K->r4_mtb_prepare();
        t1 = stats ? frame_part_now() : 0;
        const u32 pieces = 2 * xrTasks::Slots();
        xrTasks::ParallelFor(n, (n + pieces - 1) / pieces, [stats](u32 b, u32 e) {
            for (u32 i = b; i < e; ++i) {
                const u64 t = stats ? frame_part_now() : 0;
                r4_mtb_skel[i]->r4_mtb_calc();
                if (t)
                    r4_mtb_work.fetch_add(frame_part_now() - t, std::memory_order_relaxed);
            }
        });
        t2 = stats ? frame_part_now() : 0;
        for (CKinematics* K : r4_mtb_skel)
            K->r4_mtb_finish();
        t3 = stats ? frame_part_now() : 0;
    }
    if (!stats) {
        w = r4_mtl_window();
        r4_mtb_work.store(0, std::memory_order_relaxed);
        return;
    }
    if (w.last_frame != Device.dwFrame) {
        w.last_frame = Device.dwFrame;
        ++w.frames;
    }
    ++w.calls;
    w.cand += double(cand.size());
    w.skel += skel;
    w.lod += lod;
    w.view += viewn;
    w.fresh += fresh;
    w.ready += ready;
    w.tracks += tracks;
    w.phys += phys;
    w.prep += t1 - t0;
    if (n > 1) {
        ++w.phases;
        w.workers += n;
        w.phase += t2 - t1;
        w.worst = std::max(w.worst, t2 - t1);
        w.finish += t3 - t2;
    } else
        w.alone += n;
    w.work += r4_mtb_work.exchange(0, std::memory_order_relaxed);
}

// a shadow view's search: true before it - with "r__mt_bones 2" and more than one task slot the search marks the
// skeletons it asks for and counts its calls; false after it - the counts go to the view's window w
// Edited by Ivan Danko, 2026-12-16: the body of r4_mtb_lamps_mark ( below ) for any shadow view ( its window and its
// flag given )
// Змінено (Ivan Danko, 2026-12-16): тіло r4_mtb_lamps_mark ( нижче ) для будь-якого виду тіні ( його вікно і його
// прапорець задаються )
void r4_mtb_view_mark(bool on, r4_mtl_window& w, bool& marking) {
    if (on) {
        marking = ps_r__mt_bones >= 2 && xrTasks::Slots() > 1;
        if (marking)
            r4_mtb_set_replay(true, ps_cpu_frame_stats != 0);
        return;
    }
    if (!marking)
        return;
    marking = false;
    r4_mtb_set_replay(false, false);
    u32 ready = 0, calc = 0, skipped = 0;
    r4_mtb_take_counts(ready, calc, skipped);
    if (!ps_cpu_frame_stats)
        return;
    if (w.last_frame != Device.dwFrame) {
        w.last_frame = Device.dwFrame;
        ++w.frames;
    }
    w.draw_ready += ready;
    w.draw_calc += calc;
    w.skipped += skipped;
}
} // namespace

// the shadowed lamps ( r2_R_lights.cpp: r4_lamp_bones before the lamps' searches, the marks around each search ): the
// phase and the marks with the lamps' window
void r4_mtb_lamps_run(const xr_vector<IRenderable*>& cand) {
    r4_mtb_view_run(cand, r4_mtl_win);
}

void r4_mtb_lamps_mark(bool on) {
    r4_mtb_view_mark(on, r4_mtl_win, r4_mtl_marking);
}

// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" ( xrRender_console.cpp, r4_lamp_lists.h ) - the bones
// phase of the sun cascades. render_sun_cascade ( r2_R_sun.cpp ) marks each cascade's search ( r4_mtb_sun_mark ); the
// search ( r_dsgraph_render_subspace, r__dsgraph_render.cpp ) calls r4_mtb_sub_phase after its object list, before it
// draws the objects. The candidates = the objects its loop draws ( their sector is in its traversal, a frustum of that
// sector holds their sphere ); the skeletons are taken by the rules of r4_mtb_run and get their bones by its steps. The
// search's own list and traversal: the phase works with "r__sun_early" 0, 1 and 2. Measured before ( ruler 2-4,
// "r__mt_bones 0", runs 87-97 ): the cascades' bones 0.35-0.46 ms a frame on the main thread
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" ( xrRender_console.cpp, r4_lamp_lists.h ) - фаза
// кісток каскадів сонця. render_sun_cascade ( r2_R_sun.cpp ) позначає пошук кожного каскаду ( r4_mtb_sun_mark ); пошук
// ( r_dsgraph_render_subspace, r__dsgraph_render.cpp ) викликає r4_mtb_sub_phase після свого списку об'єктів, до того
// як малює об'єкти. Кандидати = об'єкти, які малює його цикл ( їхній сектор є в його проході, піраміда цього сектора
// містить їхню сферу ); скелети беруться за правилами r4_mtb_run і отримують кістки його кроками. Власні список і
// прохід пошуку: фаза працює з "r__sun_early" 0, 1 і 2. Заміряно раніше ( замір 2-4, "r__mt_bones 0", прогони
// 87-97 ): кістки каскадів 0,35-0,46 мс за кадр на головному потоці
bool r4_mtb_sub_armed = false;

// in a marked cascade's search, after its object list ( once a search )
void r4_mtb_sub_phase(const xr_vector<ISpatial*>& list) {
    r4_mtb_sub_armed = false;
    r4_mtsun_cand.clear();
    for (ISpatial* s : list) {
        CSector* sector = (CSector*)s->spatial.sector;
        if (!sector || PortalTraverser.i_marker != sector->r_marker)
            continue; // the search's loop leaves it out too
        IRenderable* r = s->dcast_Renderable();
        if (!r)
            continue;
        for (const CFrustum& F : sector->r_frustums)
            if (F.testSphere_dirty(s->spatial.sphere.P, s->spatial.sphere.R)) {
                r4_mtsun_cand.push_back(r);
                break;
            }
    }
    // the phase's own calls ( the animations, the visual callbacks ) are not the search's: no marks, no counts
    r4_mtb_set_replay(false, false);
    r4_mtb_view_run(r4_mtsun_cand, r4_mtsun_win);
    r4_mtb_set_replay(true, ps_cpu_frame_stats != 0);
}

// a sun cascade's search ( render_sun_cascade, r2_R_sun.cpp ): true before it - the marks of r4_mtb_view_mark and the
// phase in the search ( r4_mtb_sub_armed ); false after it
void r4_mtb_sun_mark(bool on) {
    r4_mtb_sub_armed = false;
    r4_mtb_view_mark(on, r4_mtsun_win, r4_mtsun_marking);
    r4_mtb_sub_armed = on && r4_mtsun_marking;
}

namespace {
float far_cut_k_objects = 0.f, far_cut_k_particles = 0.f;
int far_cut_view = -1;         // this render_main counts for: -1 none, 0 the main view, 1 the lens
bool vis_forward_pass = false; // render_forward's render_main
u32 lens_hom_frame = u32(-1);  // the frame whose 3D scope lens pass switched the test off

// what was cut ( "cpu_frame_stats 1" ): this frame per view, the 5 s window per view
u32 vis_cut_particles[2] = { 0, 0 }, vis_cut_objects[2] = { 0, 0 }, vis_cut_hidden[2] = { 0, 0 };
struct vis_cut_window {
    u32 start = 0;
    u32 frames[2] = { 0, 0 };
    double particles[2] = { 0, 0 }, objects[2] = { 0, 0 }, statics[2] = { 0, 0 }, hidden[2] = { 0, 0 };
    // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - the transparent pass's static inserts
    // ( "r__transparent_static" )
    // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - вставки статичних сіток проходом прозорого
    // ( "r__transparent_static" )
    double tp_inserted[2] = { 0, 0 }, tp_unmarked[2] = { 0, 0 };
};
vis_cut_window vis_cut;

// render_main: this view's limits. The diameter on a 1080-pixel-high screen = radius * scale /
// distance, scale = mProject._22 * 1080 ( the view's own zoom ); cut when radius^2 * k < distance^2.
void far_cut_begin(bool count) {
    const int level = ps_r__far_cull;
    if (level <= 0) {
        far_cut_k_objects = far_cut_k_particles = 0.f;
        r4_far_cut_static_k = 0.f;
        far_cut_view = r4_far_cut_count_view = -1;
        return;
    }
    const float scale = Device.mProject._22 * 1080.f;
    const float px_objects = level >= 2 ? 4.f : 2.f;
    const float px_particles = level >= 2 ? 6.f : 3.f;
    far_cut_k_objects = xr::sqr(scale / px_objects);
    far_cut_k_particles = xr::sqr(scale / px_particles);
    r4_far_cut_static_k = far_cut_k_objects;
    far_cut_view = count ? (Device.scopeLensPass ? 1 : 0) : -1;
    r4_far_cut_count_view = far_cut_view;
}

void far_cut_end() {
    far_cut_k_objects = far_cut_k_particles = 0.f;
    r4_far_cut_static_k = 0.f;
    far_cut_view = r4_far_cut_count_view = -1;
}

// a renderable under the limit, or one the game's own size limit drops anyway after its update
bool far_cut_renderable(IRenderable* renderable, ISpatial* spatial) {
    if (far_cut_k_objects <= 0.f)
        return false;
    const dxRender_Visual* V = (const dxRender_Visual*)renderable->renderable.visual;
    if (!V || V->Type == MT_SKELETON_ANIM)
        return false; // characters and monsters always stay
    const bool particles = V->Type == MT_PARTICLE_EFFECT || V->Type == MT_PARTICLE_GROUP;
    const float R = spatial->spatial.sphere.R;
    const float distSQ = Device.vCameraPosition.distance_to_sqr(spatial->spatial.sphere.P) + EPS;
    if (R * R * (particles ? far_cut_k_particles : far_cut_k_objects) >= distSQ &&
        R > r_ssaDISCARD * distSQ)
        return false;
    if (far_cut_view >= 0)
        (particles ? vis_cut_particles : vis_cut_objects)[far_cut_view]++;
    return true;
}

// the transparent pass: this frame's result of this view, else a test of this frame's buffer
BOOL forward_visible(CHOM& hom, const vis_data& v) {
    BOOL visible;
    if (v.hom_tested == Device.dwFrame)
        visible = v.hom_frame != Device.dwFrame + 1; // hidden = tested again next frame
    else if (Device.dwFrame < v.hom_frame)
        visible = TRUE; // found visible within the last frames
    else
        visible = hom.visible_frame(v.box);
    if (!visible)
        vis_cut_hidden[Device.scopeLensPass ? 1 : 0]++;
    return visible;
}

// the end of a view: add its frame; the main view prints the window every 5 s
void vis_cut_view_end(bool lens) {
    const int view = lens ? 1 : 0;
    if (ps_cpu_frame_stats) {
        vis_cut.frames[view]++;
        vis_cut.particles[view] += vis_cut_particles[view];
        vis_cut.objects[view] += vis_cut_objects[view];
        vis_cut.statics[view] += r4_far_cut_static_count[view];
        vis_cut.hidden[view] += vis_cut_hidden[view];
        // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - the transparent pass's static inserts
        // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - вставки статичних сіток проходом прозорого
        vis_cut.tp_inserted[view] += r4_tp_count[view][0];
        vis_cut.tp_unmarked[view] += r4_tp_count[view][1];
    }
    vis_cut_particles[view] = vis_cut_objects[view] = vis_cut_hidden[view] = 0;
    r4_far_cut_static_count[view] = 0;
    // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - the counts of this view start again
    // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - лічильники цього виду починаються знову
    r4_tp_count[view][0] = r4_tp_count[view][1] = 0;
    if (!ps_cpu_frame_stats) {
        vis_cut = vis_cut_window();
        return;
    }
    if (lens)
        return;
    if (!vis_cut.start)
        vis_cut.start = Device.dwTimeContinual;
    if (Device.dwTimeContinual - vis_cut.start < 5000)
        return;
    const double m = double(vis_cut.frames[0]);
    const double l = vis_cut.frames[1] ? double(vis_cut.frames[1]) : 1.0;
    Msg("* Visibility cut [a frame, main view | 3D scope lens view]: far small ( r__far_cull %d ): "
        "particles %.0f | %.0f, objects %.0f | %.0f, static meshes %.0f | %.0f | hidden in the "
        "transparent pass ( r__occlusion_ext %d ): %.0f | %.0f | lens frames %u of %u",
        ps_r__far_cull, vis_cut.particles[0] / m, vis_cut.particles[1] / l, vis_cut.objects[0] / m,
        vis_cut.objects[1] / l, vis_cut.statics[0] / m, vis_cut.statics[1] / l, ps_r__occlusion_ext,
        vis_cut.hidden[0] / m, vis_cut.hidden[1] / l, vis_cut.frames[1], vis_cut.frames[0]);
    // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - the transparent pass's static inserts
    // ( "r__transparent_static": 0 and 1 must give the same numbers at one place; with 2 the second pair must be 0 )
    // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - вставки статичних сіток проходом прозорого
    // ( "r__transparent_static": 0 і 1 мають дати однакові числа в одному місці; з 2 друга пара має бути 0 )
    Msg("* Transparent pass static inserts [main view | 3D scope lens view] ( r__transparent_static %d ): a frame "
        "%.1f | %.1f, inside a branch without the mark in 5 s %.0f | %.0f ( counted only with 2, must be 0 )",
        ps_r__transparent_static, vis_cut.tp_inserted[0] / m, vis_cut.tp_inserted[1] / l, vis_cut.tp_unmarked[0],
        vis_cut.tp_unmarked[1]);
    vis_cut = vis_cut_window();
    vis_cut.start = Device.dwTimeContinual;
}
} // namespace

// Written by Ivan Danko, 2026-12-03: plan step 3.1 "visibility measurement" ( r4_frame_parts.h ). The
// parts of a view's search add up per frame and per view ( 0 = the main view, 1 = the 3D scope lens
// view ); the end of each view moves its frame into a 5 s window ( the average and the worst frame ),
// and the main view prints the window. Only measured: no work changes.
// Створено (Ivan Danko, 2026-12-03): крок 3.1 плану "замір видимості" ( r4_frame_parts.h ). Частини
// пошуку виду складаються за кадр і за видом ( 0 = основний вид, 1 = вид лінзи 3D-прицілу ); кінець
// кожного виду переносить свій кадр у вікно 5 с ( середнє й найгірший кадр ), а основний вид друкує
// вікно. Лише замір: жодна робота не змінюється.
namespace {
struct r4v_window {
    u32 start = 0;
    u32 frames[2] = { 0, 0 };
    double sum[2][R4V_COUNT] = {}, worst[2][R4V_COUNT] = {}, count[2][R4V_COUNT] = {};
};
u64 r4v_frame[2][R4V_COUNT] = {};
u32 r4v_frame_n[2][R4V_COUNT] = {};
std::atomic<u64> r4v_hom_ticks(0); // HOM.cpp adds to it ( any thread )
r4v_window r4v_win;

void r4v_put(u32 part, u64 ticks, u32 count) {
    const int view = Device.scopeLensPass ? 1 : 0;
    r4v_frame[view][part] += ticks;
    r4v_frame_n[view][part] += count;
}

// a part of a pass's search ( base = R4V_D or R4V_T; u32(-1) = the z-prefill, counted whole ): the
// time since start; returns the time now ( 0 = not measured )
u64 r4v_mark(u32 base, u32 k, u64 start, size_t count) {
    if (!start)
        return 0;
    const u64 now = frame_part_now();
    if (base != u32(-1))
        r4v_put(base + k, now - start, u32(count));
    return now;
}

double r4v_ms(double ticks) { return ticks * 1000.0 / double(CPU::qpc_freq); }

void r4v_print() {
    const r4v_window& w = r4v_win;
    const double m = double(w.frames[0]);
    auto avg = [&w](int v, u32 i, double n) { return r4v_ms(w.sum[v][i] / n); };
    auto bad = [&w](int v, u32 i) { return r4v_ms(w.worst[v][i]); };
    auto num = [&w](int v, u32 i, double n) { return w.count[v][i] / n; };
    Msg("* Visibility search, main view [a frame, avg (worst) ms]: calc %.2f (%.2f) | wait for the "
        "occlusion buffer %.2f (%.2f) | z-prefill %.2f (%.2f) | sun cascades %.2f (%.2f), %.1f a frame | "
        "shadowed lamps %.2f (%.2f), %.1f a frame",
        avg(0, R4V_CALC, m), bad(0, R4V_CALC), avg(0, R4V_HOM, m), bad(0, R4V_HOM), avg(0, R4V_ZFILL, m),
        bad(0, R4V_ZFILL), avg(0, R4V_SUN, m), bad(0, R4V_SUN), num(0, R4V_SUN, m), avg(0, R4V_LAMPS, m),
        bad(0, R4V_LAMPS), num(0, R4V_LAMPS, m));
    for (int p = 0; p < 2; ++p) {
        const u32 b = p ? u32(R4V_T) : u32(R4V_D);
        Msg("* Visibility search, main view, %s pass: all %.2f (%.2f) | object list %.2f (%.2f), %.0f "
            "found | portals %.2f (%.2f), %.1f sectors | static meshes %.2f (%.2f) | dynamic %.2f (%.2f), "
            "of it the objects' own calls %.2f (%.2f) for %.0f | particles %.2f (%.2f), %.0f effects | "
            "HUD %.2f (%.2f)",
            p ? "transparent" : "deferred", avg(0, b + R4VK_ALL, m), bad(0, b + R4VK_ALL),
            avg(0, b + R4VK_LIST, m), bad(0, b + R4VK_LIST), num(0, b + R4VK_LIST, m),
            avg(0, b + R4VK_PORTALS, m), bad(0, b + R4VK_PORTALS), num(0, b + R4VK_PORTALS, m),
            avg(0, b + R4VK_STATIC, m), bad(0, b + R4VK_STATIC), avg(0, b + R4VK_DYNAMIC, m),
            bad(0, b + R4VK_DYNAMIC), avg(0, b + R4VK_OBJECTS, m), bad(0, b + R4VK_OBJECTS),
            num(0, b + R4VK_OBJECTS, m), avg(0, b + R4VK_PARTICLES, m), bad(0, b + R4VK_PARTICLES),
            num(0, b + R4VK_PARTICLES, m), avg(0, b + R4VK_HUD, m), bad(0, b + R4VK_HUD));
    }
    // Written by Ivan Danko, 2026-12-08: ruler 2-0 ( culling stage 2 ) - the static meshes of each search split into
    // the walk of the static tree and the inserts ( r_dsgraph_insert_static ), each shadow view into its search and
    // its drawing ( r4_frame_parts.h ). Each insert carries the ruler's two clock reads ( one read is measured here ):
    // one falls into the inserts, the other into the walk; both are taken out of them and stand apart as "ruler", so
    // the parts add up to the measured whole. "rest" of a shadow view's search = its portals + its dynamic objects.
    // Створено (Ivan Danko, 2026-12-08): замір 2-0 ( етап 2 відсікання ) - статичні меші кожного пошуку діляться на
    // обхід статичного дерева та вставки ( r_dsgraph_insert_static ), кожен тіньовий вид - на свій пошук і своє
    // малювання ( r4_frame_parts.h ). Кожна вставка несе два зчитування годинника заміру ( одне зчитування
    // заміряється тут ): одне потрапляє до вставок, друге - до обходу; обидва виймаються з них і стоять окремо як
    // "ruler", тож частини дають заміряне ціле. "rest" пошуку тіньового виду = його портали + його динамічні об'єкти.
    {
        const u64 read_start = frame_part_now();
        for (int i = 0; i < 1000; ++i)
            frame_part_now();
        const double read_ms = r4v_ms(double(frame_part_now() - read_start) / 1001.0); // one read
        struct split_ms {
            double whole, walk, ins, n, ruler;
        };
        auto split_of = [&](u32 whole, u32 ins) {
            const double n = num(0, ins, m), r = read_ms * n; // one read for each insert, ms a frame
            return split_ms{avg(0, whole, m), avg(0, whole, m) - avg(0, ins, m) - r, avg(0, ins, m) - r, n, 2 * r};
        };
        const split_ms sd = split_of(u32(R4V_D) + R4VK_STATIC, R4V_D_INS);
        const split_ms stp = split_of(u32(R4V_T) + R4VK_STATIC, R4V_T_INS);
        const split_ms ssun = split_of(R4V_SUN_STATIC, R4V_SUN_INS);
        const split_ms slamp = split_of(R4V_LAMPS_STATIC, R4V_LAMPS_INS);
        Msg("* Search split ( ruler 2-0 ), main view [a frame, avg ms]: clock read %.0f ns | deferred static "
            "meshes %.2f = walk %.2f + inserts %.2f ( %.0f ) + ruler %.2f | transparent static meshes %.2f = walk "
            "%.2f + inserts %.2f ( %.0f ) + ruler %.2f",
            read_ms * 1e6, sd.whole, sd.walk, sd.ins, sd.n, sd.ruler, stp.whole, stp.walk, stp.ins, stp.n, stp.ruler);
        Msg("* Search split ( ruler 2-0 ), shadow views [a frame, avg ms]: sun cascades %.1f: search %.2f = rest "
            "%.2f + static meshes %.2f ( walk %.2f + inserts %.2f ( %.0f ) + ruler %.2f ), drawing %.2f | shadowed "
            "lamps %.1f: search %.2f = rest %.2f + static meshes %.2f ( walk %.2f + inserts %.2f ( %.0f ) + ruler "
            "%.2f ), drawing %.2f",
            num(0, R4V_SUN, m), avg(0, R4V_SUN, m), avg(0, R4V_SUN, m) - ssun.whole, ssun.whole, ssun.walk, ssun.ins,
            ssun.n, ssun.ruler, avg(0, R4V_SUN_DRAW, m), num(0, R4V_LAMPS, m), avg(0, R4V_LAMPS, m),
            avg(0, R4V_LAMPS, m) - slamp.whole, slamp.whole, slamp.walk, slamp.ins, slamp.n, slamp.ruler,
            avg(0, R4V_LAMPS_DRAW, m));
        // Written by Ivan Danko, 2026-12-09: ruler 2-1 ( culling stage 2b / 2c ) - the "rest" of the shadow views' searches split
        // ( r4_frame_parts.h ): portals + object list + dynamic objects ~ "rest" of the line above; the remainder = the
        // frustum set-up of a search ( a lamp's: CFrustum::CreateFromMatrix ) and this ruler's 5 clock reads a search
        // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 ( етап 2b / 2c відсікання ) - "rest" пошуків видів тіней, розбитий
        // ( r4_frame_parts.h ): портали + список об'єктів + динамічні об'єкти ~ "rest" рядка вище; решта = підготовка
        // усіченої піраміди видимості пошуку ( у лампи: CFrustum::CreateFromMatrix ) і 5 читань годинника на пошук
        Msg("* Search split ( ruler 2-1 ), shadow views' rest [a frame, avg ms]: sun cascades: portals %.2f | object "
            "list %.2f ( %.0f found ) | dynamic objects %.2f ( %.0f own calls ) | shadowed lamps: portals %.2f | "
            "object list %.2f ( %.0f found ) | dynamic objects %.2f ( %.0f own calls )",
            avg(0, R4V_SUN_PORTALS, m), avg(0, R4V_SUN_LIST, m), num(0, R4V_SUN_LIST, m), avg(0, R4V_SUN_DYN, m),
            num(0, R4V_SUN_DYN, m), avg(0, R4V_LAMPS_PORTALS, m), avg(0, R4V_LAMPS_LIST, m),
            num(0, R4V_LAMPS_LIST, m), avg(0, R4V_LAMPS_DYN, m), num(0, R4V_LAMPS_DYN, m));
        // Written by Ivan Danko, 2026-12-09: ruler 2-2 ( culling stage 2c ) - the shadow views' dynamic objects split
        // ( r4_frame_parts.h ): own calls ( the clock reads of each call and of its inserts included ) = the inserts +
        // the objects' own code; the repeated calls ( "new visuals" = in the 5 s: 0 = a repeat added nothing ); the
        // objects called in the frame, each once
        // Створено (Ivan Danko, 2026-12-09): замір 2-2 ( етап 2c відсікання ) - динамічні об'єкти тіньових видів поділено
        // ( r4_frame_parts.h ): власні виклики ( з читаннями годинника кожного виклику та його вставок ) = вставки +
        // власний код об'єктів; повторні виклики ( "нові візуали" = за 5 с: 0 = повтор нічого не додав ); об'єкти,
        // викликані за кадр, кожен один раз
        Msg("* Search split ( ruler 2-2 ), shadow views' dynamic objects [a frame, avg ms]: sun cascades: own calls "
            "%.2f ( %.0f ) = inserts %.2f ( %.0f ) + the rest; repeated calls %.2f ( %.0f, new visuals in 5 s %.0f ); "
            "objects %.0f | shadowed lamps: own calls %.2f ( %.0f ) = inserts %.2f ( %.0f ) + the rest; repeated calls "
            "%.2f ( %.0f, new visuals in 5 s %.0f ); objects %.0f | objects of both %.0f",
            avg(0, R4V_SUN_CALLS, m), num(0, R4V_SUN_DYN, m), avg(0, R4V_SUN_DINS, m), num(0, R4V_SUN_DINS, m),
            avg(0, R4V_SUN_REPEAT, m), num(0, R4V_SUN_CALLS, m), num(0, R4V_SUN_REPEAT, 1.0), num(0, R4V_SUN_OBJS, m),
            avg(0, R4V_LAMPS_CALLS, m), num(0, R4V_LAMPS_DYN, m), avg(0, R4V_LAMPS_DINS, m), num(0, R4V_LAMPS_DINS, m),
            avg(0, R4V_LAMPS_REPEAT, m), num(0, R4V_LAMPS_CALLS, m), num(0, R4V_LAMPS_REPEAT, 1.0),
            num(0, R4V_LAMPS_OBJS, m), num(0, R4V_SHADOW_OBJS, m));
        // Written by Ivan Danko, 2026-12-09: ruler 2-3 ( culling stage 2c ) - the objects' own calls split into an object's
        // first call in the frame's shadow searches and its later calls; add_Visual = the render's part of the calls
        // ( the inserts included ); a later call's own code = the later calls - add_Visual in them
        // Створено (Ivan Danko, 2026-12-09): замір 2-3 ( етап 2c відсікання ) - власні виклики об'єктів поділено на перший
        // виклик об'єкта в тіньових пошуках кадру та його пізніші виклики; add_Visual = частина викликів, яку робить
        // рендер ( разом зі вставками ); власний код пізніших викликів = пізніші виклики - add_Visual у них
        Msg("* Search split ( ruler 2-3 ), shadow views' objects [a frame, avg ms]: sun cascades: own calls %.2f = "
            "first in the frame %.2f + later %.2f ( %.0f ); add_Visual %.2f ( %.0f ), of it in the later calls %.2f | "
            "shadowed lamps: own calls %.2f = first in the frame %.2f + later %.2f ( %.0f ); add_Visual %.2f ( %.0f ), "
            "of it in the later calls %.2f",
            avg(0, R4V_SUN_CALLS, m), avg(0, R4V_SUN_CALLS, m) - avg(0, R4V_SUN_LATER, m), avg(0, R4V_SUN_LATER, m),
            num(0, R4V_SUN_LATER, m), avg(0, R4V_SUN_ADDV, m), num(0, R4V_SUN_ADDV, m), avg(0, R4V_SUN_LADDV, m),
            avg(0, R4V_LAMPS_CALLS, m), avg(0, R4V_LAMPS_CALLS, m) - avg(0, R4V_LAMPS_LATER, m),
            avg(0, R4V_LAMPS_LATER, m), num(0, R4V_LAMPS_LATER, m), avg(0, R4V_LAMPS_ADDV, m),
            num(0, R4V_LAMPS_ADDV, m), avg(0, R4V_LAMPS_LADDV, m));
        // Written by Ivan Danko, 2026-12-09: ruler 2-4 ( culling stage 2c ) - add_Visual of the shadow views by the visual's kind:
        // the skeletons ( of it CalculateBones ), the particles, the rest = add_Visual - the two ( each kind's own clock
        // reads included )
        // Створено (Ivan Danko, 2026-12-09): замір 2-4 ( етап 2c відсікання ) - add_Visual тіньових видів за видом візуала:
        // скелети ( з них CalculateBones ), частинки, решта = add_Visual - ці два ( з власними читаннями годинника
        // кожного виду )
        Msg("* Search split ( ruler 2-4 ), shadow views' add_Visual by kind [a frame, avg ms]: sun cascades: skeletons "
            "%.2f ( %.0f ), of it bones %.2f ( %.0f ) | particles %.2f ( %.0f ) | the rest %.2f | shadowed lamps: "
            "skeletons %.2f ( %.0f ), of it bones %.2f ( %.0f ) | particles %.2f ( %.0f ) | the rest %.2f",
            avg(0, R4V_SUN_ASKEL, m), num(0, R4V_SUN_ASKEL, m), avg(0, R4V_SUN_BONES, m), num(0, R4V_SUN_BONES, m),
            avg(0, R4V_SUN_APART, m), num(0, R4V_SUN_APART, m),
            avg(0, R4V_SUN_ADDV, m) - avg(0, R4V_SUN_ASKEL, m) - avg(0, R4V_SUN_APART, m), avg(0, R4V_LAMPS_ASKEL, m),
            num(0, R4V_LAMPS_ASKEL, m), avg(0, R4V_LAMPS_BONES, m), num(0, R4V_LAMPS_BONES, m),
            avg(0, R4V_LAMPS_APART, m), num(0, R4V_LAMPS_APART, m),
            avg(0, R4V_LAMPS_ADDV, m) - avg(0, R4V_LAMPS_ASKEL, m) - avg(0, R4V_LAMPS_APART, m));
        // Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - the lamps' object lists on a task worker ( r4_lamp_lists.h )
        // Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - списки об'єктів ламп на робочому потоці ( r4_lamp_lists.h )
        r4_lamp_lists_print(m);
        // Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 ( r4_caster_cut.h; the line only with "r__caster_ruler 1" )
        // Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 ( r4_caster_cut.h; рядок лише з "r__caster_ruler 1" )
        r4_caster_ruler_print(m);
        // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( r4_occ_ruler.h; the line only with "r__occ_ruler 1" )
        // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( r4_occ_ruler.h; рядок лише з "r__occ_ruler 1" )
        r4_occ_print(m);
        // Written by Ivan Danko, 2026-12-08: culling stage 2a-1 ( "r__one_search" ) - the units of the static walk
        // ( their walks run on the task workers; the deferred static line above = the main thread's time )
        // Створено (Ivan Danko, 2026-12-08): етап 2a-1 відсікання ( "r__one_search" ) - частини статичного обходу
        // ( їхні обходи йдуть на робочих потоках; рядок статики відкладеного проходу вище = час головного потоку )
        Msg("* One search ( stage 2a-1 ): r__one_search %d, depth %d | units %.1f a search ( %u searches ), task "
            "slots %u",
            ps_r__one_search, ps_r__one_search_depth,
            r4_os_searches ? double(r4_os_units_sum) / r4_os_searches : 0.0, r4_os_searches, xrTasks::Slots());
        r4_os_units_sum = 0;
        r4_os_searches = 0;
        // Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the bones phase's two lines ( r4_mtb_print
        // above; only when the split pass ran in the window )
        // Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - два рядки фази кісток ( r4_mtb_print вище;
        // лише коли прохід з поділом працював у вікні )
        r4_mtb_print();
    }
    // Written by Ivan Danko, 2026-12-08: plan step 3 "the lamps on the GPU", the measurement ( r2_R_lights.cpp ) -
    // the CPU side of the lamps' lighting: the lamps not tested this frame ( LP_normal ) and the lamps tested this
    // frame ( LP_pending ) with the reads of their tests ( the CPU waits for the GPU there ); the shadow map atlases
    // and the lamps drawn into them ( of the lamps searched ); the lamps without shadows lit; the volumetric draws
    // Створено (Ivan Danko, 2026-12-08): крок плану 3 "лампи на відеокарті", замір ( r2_R_lights.cpp ) - бік CPU
    // освітлення ламп: лампи, не перевірені в цьому кадрі ( LP_normal ), і лампи, перевірені в цьому кадрі
    // ( LP_pending ), з читанням їхніх тестів ( там CPU чекає на відеокарту ); атласи карт тіней і лампи в них
    // ( із шуканих ); освітлені лампи без тіні; малювання об'ємного світла
    Msg("* Lamps, main view [a frame, avg (worst) ms]: not tested this frame %.2f (%.2f), %.1f shadowed | tested this "
        "frame %.2f (%.2f), %.1f shadowed, of it the reads of the tests %.2f (%.2f) for %.1f lamps | shadow map "
        "atlases %.1f ( %u x %u ), lamps drawn into them %.1f of %.1f searched, %.2f M texels | lamps without shadows "
        "lit %.1f | volumetric draws %.1f",
        avg(0, R4V_LAMPS_NORMAL, m), bad(0, R4V_LAMPS_NORMAL), num(0, R4V_LAMPS_NORMAL, m),
        avg(0, R4V_LAMPS_PENDING, m), bad(0, R4V_LAMPS_PENDING), num(0, R4V_LAMPS_PENDING, m),
        avg(0, R4V_LAMPS_WAIT, m), bad(0, R4V_LAMPS_WAIT), num(0, R4V_LAMPS_WAIT, m), num(0, R4V_LAMPS_ATLAS, m),
        u32(RImplementation.o.smapsize), u32(RImplementation.o.smapsize), num(0, R4V_LAMPS_SMAP, m),
        num(0, R4V_LAMPS, m), num(0, R4V_LAMPS_TEXELS, m) / 1e6, num(0, R4V_LAMPS_LIT, m),
        num(0, R4V_LAMPS_VOLUME, m));
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-3 ( plan step 3c ) - then the shadowed lamps
    // by kind ( r4_lamp_kind_print, r2_R_lights.cpp; it empties its window )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-3 ( крок 3в плану ) - далі лампи з тінню за
    // видом ( r4_lamp_kind_print, r2_R_lights.cpp; він спорожнює своє вікно )
    r4_lamp_kind_print(m);
    if (!w.frames[1])
        return;
    const double l = double(w.frames[1]);
    Msg("* Visibility search, 3D scope lens view [a lens frame, avg (worst) ms], lens frames %u of %u: "
        "calc %.2f (%.2f) | wait for the occlusion buffer %.2f (%.2f) | deferred pass %.2f (%.2f), "
        "objects' own calls %.2f (%.2f) | transparent pass %.2f (%.2f) | sun cascades %.2f (%.2f) | "
        "shadowed lamps %.2f (%.2f), %.1f a frame",
        w.frames[1], w.frames[0], avg(1, R4V_CALC, l), bad(1, R4V_CALC), avg(1, R4V_HOM, l),
        bad(1, R4V_HOM), avg(1, R4V_D + R4VK_ALL, l), bad(1, R4V_D + R4VK_ALL),
        avg(1, R4V_D + R4VK_OBJECTS, l), bad(1, R4V_D + R4VK_OBJECTS), avg(1, R4V_T + R4VK_ALL, l),
        bad(1, R4V_T + R4VK_ALL), avg(1, R4V_SUN, l), bad(1, R4V_SUN), avg(1, R4V_LAMPS, l),
        bad(1, R4V_LAMPS), num(1, R4V_LAMPS, l));
}
} // namespace

// Written by Ivan Danko, 2026-12-03: plan step 3.2 "particles split measurement"; edited by Ivan Danko, 2026-12-05:
// FPS plan step 4e - the particle worker's measurement ( "cpu_frame_stats 1" ). The worker ( r4_ps_worker_* below )
// measures its parts: the start on the main thread ( the lists, the main thread's own effects ), the worker's own
// time and whether it ran on the main thread, how long the render waited for it, and each effect's own update by
// its definition. The main view's end moves the frame into the 5 s window and prints it after the visibility lines.
// "main thread all" = the start + the wait: what the particles cost the main thread ( step 3.2: the batches ). Only
// measured: no work changes. Edited by Ivan Danko, 2026-12-05: FPS plan step 4f - also the effects the start left
// to the scheduler ( not drawn in the last frame ) and the updates at the draw ( r4_ps_drawn_now ); "main thread
// all" adds the updates at the draw.
// Створено (Ivan Danko, 2026-12-03): крок 3.2 плану "розділений замір частинок"; змінено (Ivan Danko, 2026-12-05):
// крок 4ґ плану FPS - замір потоку частинок ( "cpu_frame_stats 1" ). Потік ( r4_ps_worker_* нижче ) міряє свої
// частини: старт у головному потоці ( списки, власні ефекти головного потоку ), власний час потоку і чи виконувався
// він у головному потоці, скільки рендер чекав на нього, і власне оновлення кожного ефекту за його визначенням.
// Кінець основного виду переносить кадр у вікно 5 с і друкує його після рядків видимості. "main thread all" = старт +
// очікування: скільки частинки коштують головному потоку ( крок 3.2: пачки ). Лише замір: робота не змінюється.
// Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS - також ефекти, які старт лишив планувальнику ( не намальовані
// в попередньому кадрі ), і оновлення під час малювання ( r4_ps_drawn_now ); "main thread all" додає оновлення під
// час малювання.
namespace {
// where an effect's update runs ( r4_ps_main_only below; R4PS_AT_DRAW = at its draw, r4_ps_drawn_now, step 4f )
enum : u32 { R4PS_WORKER, R4PS_NO_DEF, R4PS_COLLISION, R4PS_AT_DRAW, R4PS_WHY };

// this frame
struct r4ps_frame_data {
    u32 posts = 0, inline_runs = 0;
    u32 effects[R4PS_WHY] = {};
    u32 rest = 0; // step 4f: left to the scheduler at the start
    u64 lists = 0, main_only = 0, post = 0, worker = 0, wait = 0;
    u64 at_draw = 0; // step 4f: the updates at the draw
    u64 effect_worst = 0;
};

// the 5 s window: the frames' sums ( avg = sum / frames ) and the worst frame
struct r4ps_window_data {
    u32 frames = 0;
    double posts = 0, inline_runs = 0;
    double effects[R4PS_WHY] = {};
    double rest = 0; // step 4f
    double lists = 0, main_only = 0, post = 0, worker = 0, wait = 0;
    double at_draw = 0; // step 4f
    double effect_worst = 0;
    double worst_worker = 0, worst_wait = 0, worst_main = 0;
};

// one effect definition in the window
struct r4ps_name_data {
    shared_str name;
    double ticks = 0, worst = 0;
    u32 updates = 0, why = 0; // why: a bit for each R4PS_* seen
};

r4ps_frame_data r4ps_frame;
r4ps_window_data r4ps_win;
xr_map<const void*, r4ps_name_data> r4ps_names; // by the definition ( CPEDef / CPGDef )

// one effect's update into its definition's line ( the main thread )
void r4ps_name_add(IRenderable* renderable, u64 ticks, u32 why) {
    dxRender_Visual* visual = (dxRender_Visual*)renderable->renderable.visual;
    const void* key = nullptr;
    const shared_str* name = nullptr;
    if (visual->Type == MT_PARTICLE_EFFECT) {
        const PS::CPEDef* def = static_cast<PS::CParticleEffect*>(visual)->GetDefinition();
        key = def;
        if (def)
            name = &def->m_Name;
    } else {
        const PS::CPGDef* def = static_cast<PS::CParticleGroup*>(visual)->GetDefinition();
        key = def;
        if (def)
            name = &def->m_Name;
    }
    r4ps_name_data& d = r4ps_names[key];
    if (!d.updates && name)
        d.name = *name;
    d.ticks += double(ticks);
    if (double(ticks) > d.worst)
        d.worst = double(ticks);
    d.updates++;
    d.why |= 1u << why;
}

// the main view's end: this frame into the window
void r4ps_frame_end() {
    const r4ps_frame_data& f = r4ps_frame;
    r4ps_window_data& w = r4ps_win;
    w.frames++;
    w.posts += f.posts;
    w.inline_runs += f.inline_runs;
    for (u32 i = 0; i < R4PS_WHY; ++i)
        w.effects[i] += f.effects[i];
    w.lists += double(f.lists);
    w.main_only += double(f.main_only);
    w.post += double(f.post);
    w.worker += double(f.worker);
    w.wait += double(f.wait);
    w.rest += double(f.rest);
    w.at_draw += double(f.at_draw);
    w.effect_worst += double(f.effect_worst);
    const double main = double(f.post + f.wait + f.at_draw);
    if (double(f.worker) > w.worst_worker)
        w.worst_worker = double(f.worker);
    if (double(f.wait) > w.worst_wait)
        w.worst_wait = double(f.wait);
    if (main > w.worst_main)
        w.worst_main = main;
    r4ps_frame = r4ps_frame_data();
}

// "cpu_frame_stats 0": nothing kept
void r4ps_reset() {
    r4ps_frame = r4ps_frame_data();
    r4ps_win = r4ps_window_data();
    r4ps_names.clear();
}

// where a definition's effects were updated ( the bits of r4ps_name_data::why )
LPCSTR r4ps_where(u32 why) {
    switch (why) {
    case 1u << R4PS_WORKER:
        return "worker";
    case 1u << R4PS_COLLISION:
        return "main thread, collisions";
    case 1u << R4PS_NO_DEF:
        return "main thread, no definition";
    case 1u << R4PS_AT_DRAW:
        return "at the draw, main thread";
    default:
        return "mixed";
    }
}

// the window's two lines ( after the visibility lines ), then a new window
void r4ps_print() {
    const r4ps_window_data& w = r4ps_win;
    if (w.frames) {
        const double n = double(w.frames);
        Msg("* Particles worker [a frame, avg ms]: starts %.1f, of them run on the main thread %.1f | effects: "
            "worker %.0f, main thread only %.0f ( collisions %.0f, no definition %.0f ), left to the scheduler "
            "( not drawn in the last frame ) %.0f, updated at the draw %.1f | start on the main thread %.2f ( lists "
            "%.2f, main thread only %.2f ) | worker %.2f ( worst frame %.2f ) | the render waits for the worker %.2f "
            "( worst frame %.2f ) | updates at the draw %.2f | slowest single update %.2f | main thread all %.2f "
            "( worst frame %.2f )",
            w.posts / n, w.inline_runs / n, w.effects[R4PS_WORKER] / n,
            (w.effects[R4PS_COLLISION] + w.effects[R4PS_NO_DEF]) / n, w.effects[R4PS_COLLISION] / n,
            w.effects[R4PS_NO_DEF] / n, w.rest / n, w.effects[R4PS_AT_DRAW] / n, r4v_ms(w.post / n),
            r4v_ms(w.lists / n), r4v_ms(w.main_only / n), r4v_ms(w.worker / n), r4v_ms(w.worst_worker),
            r4v_ms(w.wait / n), r4v_ms(w.worst_wait), r4v_ms(w.at_draw / n), r4v_ms(w.effect_worst / n),
            r4v_ms((w.post + w.wait + w.at_draw) / n), r4v_ms(w.worst_main));
        // the 8 definitions with the most update time
        xr_vector<const r4ps_name_data*> top;
        top.reserve(r4ps_names.size());
        for (const auto& it : r4ps_names)
            top.push_back(&it.second);
        const size_t shown = top.size() < 8 ? top.size() : 8;
        std::partial_sort(top.begin(), top.begin() + shown, top.end(),
                          [](const r4ps_name_data* a, const r4ps_name_data* b) {
                              return a->ticks > b->ticks;
                          });
        xr_string line = "* Particles, slowest effects [ms a frame, updates a frame, slowest update "
                         "ms, where]:";
        for (size_t i = 0; i < shown; ++i) {
            const r4ps_name_data& d = *top[i];
            char part[512];
            const int len = snprintf(part, sizeof(part), " | %s %.2f, %.1f, %.2f, %s",
                                     d.name.size() ? d.name.c_str() : "(no name)",
                                     r4v_ms(d.ticks / n), double(d.updates) / n, r4v_ms(d.worst),
                                     r4ps_where(d.why));
            part[sizeof(part) - 1] = 0;
            if (len > 0)
                line += part;
        }
        Msg("%s", line.c_str());
    }
    r4ps_win = r4ps_window_data();
    r4ps_names.clear();
}
} // namespace

u64 r4_vis_now() { return ps_cpu_frame_stats ? frame_part_now() : 0; }

void r4_vis_add(u32 part, u64 start, u32 count) {
    if (start)
        r4v_put(part, frame_part_now() - start, count);
}

void r4_vis_hom_wait(u64 start) {
    if (start)
        r4v_hom_ticks.fetch_add(frame_part_now() - start, std::memory_order_relaxed);
}

// Written by Ivan Danko, 2026-12-08: ruler 2-0 ( r4_frame_parts.h ): the window of one search's static meshes split
// Створено (Ivan Danko, 2026-12-08): замір 2-0 ( r4_frame_parts.h ): вікно поділу статичних мешів одного пошуку
bool r4_vis_split_on = false;
u64 r4_vis_split_ins = 0;
u32 r4_vis_split_n = 0;
u64 r4_vis_split_static = 0;
// Written by Ivan Danko, 2026-12-09: ruler 2-1 - the window's "rest" ( r4_frame_parts.h )
// Створено (Ivan Danko, 2026-12-09): лінійка 2-1 - "rest" вікна ( r4_frame_parts.h )
u64 r4_vis_split_portals = 0;
u64 r4_vis_split_list = 0;
u32 r4_vis_split_found = 0;
u64 r4_vis_split_dyn = 0;
u32 r4_vis_split_calls = 0;
// Written by Ivan Danko, 2026-12-09: ruler 2-2 - the window's dynamic objects ( r4_frame_parts.h ), and the objects called in the
// frame's shadow searches ( per view: the sun's, the lamps', both; each counted once at the view's end )
// Створено (Ivan Danko, 2026-12-09): замір 2-2 - динамічні об'єкти вікна ( r4_frame_parts.h ), і об'єкти, викликані в тіньових
// пошуках кадру ( для кожного виду: сонця, ламп, обох; кожен лічиться один раз у кінці виду )
u64 r4_vis_split_call_t = 0;
u64 r4_vis_split_rep_t = 0;
u32 r4_vis_split_rep = 0;
u32 r4_vis_split_rep_new = 0;
u64 r4_vis_split_dins_t = 0;
u32 r4_vis_split_dins = 0;
u32 r4_vis_split_dins_new = 0;
namespace {
xr_vector<const void*> r4_vis_objs_win;   // the objects the window called ( their first call in the search )
xr_vector<const void*> r4_vis_objs[2][3]; // [view][the sun's, the lamps', both]: the objects called in the frame
} // namespace
void r4_vis_split_object(const void* renderable) { r4_vis_objs_win.push_back(renderable); }
// Written by Ivan Danko, 2026-12-09: ruler 2-3 - the later calls ( not an object's first call in the frame's shadow searches ) and
// add_Visual's time in the window; r4_vis_split_first keeps the frame's objects ( per view, sorted )
// Створено (Ivan Danko, 2026-12-09): замір 2-3 - пізніші виклики ( не перший виклик об'єкта в тіньових пошуках кадру ) і час
// add_Visual у вікні; r4_vis_split_first тримає об'єкти кадру ( для кожного виду, впорядковані )
u64 r4_vis_split_later_t = 0;
u32 r4_vis_split_later = 0;
u64 r4_vis_split_addv_t = 0;
u32 r4_vis_split_addv = 0;
u64 r4_vis_split_laddv_t = 0;
// Written by Ivan Danko, 2026-12-09: ruler 2-4 - add_Visual's time by the visual's kind and CalculateBones' time in the window
// Створено (Ivan Danko, 2026-12-09): замір 2-4 - час add_Visual за видом візуала і час CalculateBones у вікні
u64 r4_vis_split_askel_t = 0;
u32 r4_vis_split_askel = 0;
u64 r4_vis_split_apart_t = 0;
u32 r4_vis_split_apart = 0;
u64 r4_vis_split_bones_t = 0;
u32 r4_vis_split_bones = 0;
namespace {
xr_vector<const void*> r4_vis_seen[2]; // [view]: the objects the frame's shadow searches called, sorted
} // namespace
bool r4_vis_split_first(const void* renderable) {
    xr_vector<const void*>& s = r4_vis_seen[Device.scopeLensPass ? 1 : 0];
    const auto it = std::lower_bound(s.begin(), s.end(), renderable);
    if (it != s.end() && *it == renderable)
        return false;
    s.insert(it, renderable);
    return true;
}

void r4_vis_split_begin() {
    r4_vis_split_ins = 0;
    r4_vis_split_n = 0;
    r4_vis_split_static = 0;
    // Written by Ivan Danko, 2026-12-09: ruler 2-1 - the window's "rest" starts at zero
    // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 - "rest" вікна починається з нуля
    r4_vis_split_portals = 0;
    r4_vis_split_list = 0;
    r4_vis_split_found = 0;
    r4_vis_split_dyn = 0;
    r4_vis_split_calls = 0;
    // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the window's dynamic objects start at zero
    // Створено (Ivan Danko, 2026-12-09): замір 2-2 - динамічні об'єкти вікна починаються з нуля
    r4_vis_split_call_t = 0;
    r4_vis_split_rep_t = 0;
    r4_vis_split_rep = 0;
    r4_vis_split_rep_new = 0;
    r4_vis_split_dins_t = 0;
    r4_vis_split_dins = 0;
    r4_vis_split_dins_new = 0;
    // Written by Ivan Danko, 2026-12-09: ruler 2-3 - the window's later calls and add_Visual's time start at zero
    // Створено (Ivan Danko, 2026-12-09): замір 2-3 - пізніші виклики вікна і час add_Visual починаються з нуля
    r4_vis_split_later_t = 0;
    r4_vis_split_later = 0;
    r4_vis_split_addv_t = 0;
    r4_vis_split_addv = 0;
    r4_vis_split_laddv_t = 0;
    // Written by Ivan Danko, 2026-12-09: ruler 2-4 - the window's add_Visual by kind and CalculateBones start at zero
    // Створено (Ivan Danko, 2026-12-09): замір 2-4 - add_Visual за видом і CalculateBones вікна починаються з нуля
    r4_vis_split_askel_t = 0;
    r4_vis_split_askel = 0;
    r4_vis_split_apart_t = 0;
    r4_vis_split_apart = 0;
    r4_vis_split_bones_t = 0;
    r4_vis_split_bones = 0;
    r4_vis_objs_win.clear();
    r4_vis_split_on = ps_cpu_frame_stats != 0;
}

void r4_vis_split_end(u32 ins_part, u32 static_part) {
    if (r4_vis_split_on) {
        if (ins_part != u32(-1))
            r4v_put(ins_part, r4_vis_split_ins, r4_vis_split_n);
        if (static_part != u32(-1))
            r4v_put(static_part, r4_vis_split_static, 1);
        // Written by Ivan Danko, 2026-12-09: ruler 2-1 - the "rest" of a shadow view's search into its three parts
        // ( r4_frame_parts.h ); other windows ( the main view ) have no "rest" here
        // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 - "rest" пошуку виду тіней до трьох його частин
        // ( r4_frame_parts.h ); інші вікна ( головний вид ) тут "rest" не мають
        u32 rest_part = u32(-1);
        if (static_part == u32(R4V_SUN_STATIC))
            rest_part = R4V_SUN_PORTALS;
        else if (static_part == u32(R4V_LAMPS_STATIC))
            rest_part = R4V_LAMPS_PORTALS;
        if (rest_part != u32(-1)) {
            r4v_put(rest_part, r4_vis_split_portals, 1);
            r4v_put(rest_part + 1, r4_vis_split_list, r4_vis_split_found);
            r4v_put(rest_part + 2, r4_vis_split_dyn, r4_vis_split_calls);
            // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the dynamic objects into their three parts, the objects called into
            // the frame's lists ( r4_frame_parts.h )
            // Створено (Ivan Danko, 2026-12-09): замір 2-2 - динамічні об'єкти в їхні три частини, викликані об'єкти в
            // списки кадру ( r4_frame_parts.h )
            const int kind = rest_part == u32(R4V_SUN_PORTALS) ? 0 : 1;
            const u32 calls_part = kind ? u32(R4V_LAMPS_CALLS) : u32(R4V_SUN_CALLS);
            r4v_put(calls_part, r4_vis_split_call_t, r4_vis_split_rep);
            r4v_put(calls_part + 1, r4_vis_split_rep_t, r4_vis_split_rep_new);
            r4v_put(calls_part + 2, r4_vis_split_dins_t, r4_vis_split_dins);
            const int view = Device.scopeLensPass ? 1 : 0;
            for (int k : {kind, 2})
                r4_vis_objs[view][k].insert(r4_vis_objs[view][k].end(), r4_vis_objs_win.begin(), r4_vis_objs_win.end());
            // Written by Ivan Danko, 2026-12-09: ruler 2-3 - the later calls and add_Visual into their three parts ( r4_frame_parts.h )
            // Створено (Ivan Danko, 2026-12-09): замір 2-3 - пізніші виклики і add_Visual у їхні три частини ( r4_frame_parts.h )
            const u32 later_part = kind ? u32(R4V_LAMPS_LATER) : u32(R4V_SUN_LATER);
            r4v_put(later_part, r4_vis_split_later_t, r4_vis_split_later);
            r4v_put(later_part + 1, r4_vis_split_addv_t, r4_vis_split_addv);
            r4v_put(later_part + 2, r4_vis_split_laddv_t, 0);
            // Written by Ivan Danko, 2026-12-09: ruler 2-4 - add_Visual by kind and CalculateBones into their three parts
            // Створено (Ivan Danko, 2026-12-09): замір 2-4 - add_Visual за видом і CalculateBones у їхні три частини
            const u32 kind_part = kind ? u32(R4V_LAMPS_ASKEL) : u32(R4V_SUN_ASKEL);
            r4v_put(kind_part, r4_vis_split_askel_t, r4_vis_split_askel);
            r4v_put(kind_part + 1, r4_vis_split_apart_t, r4_vis_split_apart);
            r4v_put(kind_part + 2, r4_vis_split_bones_t, r4_vis_split_bones);
        }
    }
    r4_vis_split_on = false;
}

// Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - the ruler line of step 2.1 and its window ( below,
// after r4_ps_is; r4_vis_view_end prints the line after the particle lines )
// Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - рядок заміру кроку 2.1 і його вікно ( нижче, після
// r4_ps_is; r4_vis_view_end друкує рядок після рядків частинок )
namespace {
void r4_mts_print();
void r4_mts_reset();
// Written by Ivan Danko, 2026-12-15: step 2.1 part 2 - its line and its window ( r4_fl_print / r4_fl_reset below )
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 - її рядок і її вікно ( r4_fl_print / r4_fl_reset нижче )
void r4_fl_print();
void r4_fl_reset();
} // namespace
// Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - the "Sort G" lines, their window and the shadow view tag
// of the ruler's groups ( xrRenderCommon\r__dsgraph_render.cpp )
// Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - рядки "Sort G", їхнє вікно і мітка тіньового виду для
// груп заміру ( xrRenderCommon\r__dsgraph_render.cpp )
void r4_srt_print();
void r4_srt_reset();
extern int r4_srt_view; // 1 = the sun, 2 = the lamps, 3 = the rain ( the deferred pass sets 0 )

void r4_vis_view_begin() {
    const int view = Device.scopeLensPass ? 1 : 0;
    for (u32 i = 0; i < R4V_COUNT; ++i) {
        r4v_frame[view][i] = 0;
        r4v_frame_n[view][i] = 0;
    }
    r4v_hom_ticks.store(0, std::memory_order_relaxed);
    // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the view's lists of the objects called start empty
    // Створено (Ivan Danko, 2026-12-09): замір 2-2 - списки викликаних об'єктів виду починаються порожніми
    // Written by Ivan Danko, 2026-12-09: ruler 2-3 - the view's objects of the frame's shadow searches start empty
    // Створено (Ivan Danko, 2026-12-09): замір 2-3 - об'єкти тіньових пошуків кадру для виду починаються порожніми
    r4_vis_seen[view].clear();
    for (xr_vector<const void*>& o : r4_vis_objs[view])
        o.clear();
}

void r4_vis_view_end(bool lens) {
    const int view = lens ? 1 : 0;
    r4v_frame[view][R4V_HOM] += r4v_hom_ticks.exchange(0, std::memory_order_relaxed);
    // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the objects called in the view's shadow searches, each once
    // Створено (Ivan Danko, 2026-12-09): замір 2-2 - об'єкти, викликані в тіньових пошуках виду, кожен один раз
    for (u32 k = 0; k < 3; ++k) {
        xr_vector<const void*>& o = r4_vis_objs[view][k];
        std::sort(o.begin(), o.end());
        r4v_frame_n[view][R4V_SUN_OBJS + k] = u32(std::unique(o.begin(), o.end()) - o.begin());
        o.clear();
    }
    if (!ps_cpu_frame_stats) {
        r4v_win = r4v_window();
        // Edited by Ivan Danko, 2026-12-03: plan step 3.2 - the particles' window too
        // Змінено (Ivan Danko, 2026-12-03): крок 3.2 - і вікно частинок
        r4ps_reset();
        // Written by Ivan Danko, 2026-12-10: part B's window too ( r4_ps_geom_reset, ParticleEffect.cpp )
        // Створено (Ivan Danko, 2026-12-10): і вікно частини B ( r4_ps_geom_reset, ParticleEffect.cpp )
        r4_ps_geom_reset();
        // Written by Ivan Danko, 2026-12-10: the window of Crowd ruler C-3 too ( r4_lamp_kind_reset,
        // r2_R_lights.cpp )
        // Створено (Ivan Danko, 2026-12-10): і вікно лінійки Crowd C-3 ( r4_lamp_kind_reset,
        // r2_R_lights.cpp )
        r4_lamp_kind_reset();
        // Written by Ivan Danko, 2026-12-11: step 2.1 - the window of the step 2.1 line too ( r4_mts_reset )
        // Створено (Ivan Danko, 2026-12-11): крок 2.1 - і вікно рядка кроку 2.1 ( r4_mts_reset )
        r4_mts_reset();
        // Written by Ivan Danko, 2026-12-15: step 2.1 part 2 - the window of its line too ( r4_fl_reset )
        // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 - і вікно її рядка ( r4_fl_reset )
        r4_fl_reset();
        // Written by Ivan Danko, 2026-12-15: stage G - the window of the "Sort G" lines too ( r4_srt_reset )
        // Створено (Ivan Danko, 2026-12-15): етап G - і вікно рядків "Sort G" ( r4_srt_reset )
        r4_srt_reset();
        return;
    }
    r4v_window& w = r4v_win;
    w.frames[view]++;
    for (u32 i = 0; i < R4V_COUNT; ++i) {
        const double t = double(r4v_frame[view][i]);
        w.sum[view][i] += t;
        if (t > w.worst[view][i])
            w.worst[view][i] = t;
        w.count[view][i] += double(r4v_frame_n[view][i]);
    }
    if (lens)
        return;
    // Edited by Ivan Danko, 2026-12-03: plan step 3.2; edited by Ivan Danko, 2026-12-05: FPS plan step 4e - the
    // frame's particle worker into its window ( the render waited for the worker in the frame's first transparent
    // pass: the 3D scope lens view's or this one's )
    // Змінено (Ivan Danko, 2026-12-03): крок 3.2 плану; змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - потік
    // частинок кадру у своє вікно ( рендер дочекався потоку в першому прозорому проході кадру: виду лінзи
    // 3D-прицілу або цьому )
    r4ps_frame_end();
    // Written by Ivan Danko, 2026-12-10: part B's frame too ( r4_ps_geom_frame_end, ParticleEffect.cpp )
    // Створено (Ivan Danko, 2026-12-10): і кадр частини B ( r4_ps_geom_frame_end, ParticleEffect.cpp )
    r4_ps_geom_frame_end();
    if (!w.start)
        w.start = Device.dwTimeContinual;
    if (Device.dwTimeContinual - w.start < 5000)
        return;
    r4v_print();
    // Edited by Ivan Danko, 2026-12-03: plan step 3.2 - then the particles' two lines
    // Змінено (Ivan Danko, 2026-12-03): крок 3.2 - далі два рядки частинок
    r4ps_print();
    // Written by Ivan Danko, 2026-12-10: then part B's line ( r4_ps_geom_print, ParticleEffect.cpp )
    // Створено (Ivan Danko, 2026-12-10): далі рядок частини B ( r4_ps_geom_print, ParticleEffect.cpp )
    r4_ps_geom_print();
    // Written by Ivan Danko, 2026-12-11: step 2.1 - then the step 2.1 line ( r4_mts_print )
    // Створено (Ivan Danko, 2026-12-11): крок 2.1 - потім рядок кроку 2.1 ( r4_mts_print )
    r4_mts_print();
    // Written by Ivan Danko, 2026-12-15: step 2.1 part 2 - then its line ( r4_fl_print )
    // Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 - потім її рядок ( r4_fl_print )
    r4_fl_print();
    // Written by Ivan Danko, 2026-12-15: stage G - then the "Sort G" lines ( r4_srt_print )
    // Створено (Ivan Danko, 2026-12-15): етап G - потім рядки "Sort G" ( r4_srt_print )
    r4_srt_print();
    r4v_win = r4v_window();
    r4v_win.start = Device.dwTimeContinual;
}

IC bool pred_sp_sort(ISpatial* _1, ISpatial* _2) {
    float d1 = _1->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
    float d2 = _2->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
    return d1 < d2;
}

// Only the centre of the second view can be seen through an aimed scope.
// Narrow visibility queries without changing the actual rendering projection:
// screen-space sampling and the weapon's point of aim stay exactly the same.
static Fmatrix scope_visibility_transform() {
    if (!Device.scopeLensPass || !pSettings ||
        !pSettings->section_exist("shader_extensions") ||
        !pSettings->line_exist("shader_extensions", "scope_world_cull_scale"))
        return Device.mFullTransform;

    const float scale = pSettings->r_float("shader_extensions", "scope_world_cull_scale");
    if (!(scale >= 0.5f && scale < 1.f))
        return Device.mFullTransform;

    const float half_fov = atanf(tanf(deg2rad(Device.fFOV * 0.5f)) * scale);
    Fmatrix projection, transform;
    projection.build_projection(2.f * half_fov, Device.fASPECT, VIEWPORT_NEAR,
                                g_pGamePersistent->Environment().CurrentEnv->far_plane);
    transform.mul(projection, Device.mView);
    return transform;
}

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4e "the particle worker"
// ( donor xrParticles\ParticlesAsyncManager.cpp, CParticlesAsync; "mt_particles", on by default,
// xrEngine\xr_ioc_cmd.cpp ). Right after the frame update ( device.cpp ) the new particles go into ps_active and the
// particle effects are updated as one task of the task system ( xrCore\xrTasks.h; the donor: one task on its
// secondary thread, all the active effects ) while the main thread goes on with the frame. The render waits for
// that task at the top of the frame's first transparent pass ( render_forward below; his choice 2026-12-05 "late,
// as the donor" ), the frame's end waits for it anyway ( device.cpp ). renderable_Render only hands the effects to
// the render ( xrGame\ParticlesObject.cpp ). Kept on the main thread, right after the start ( variant B, his choice
// 2026-12-05 ): the effects that collide with the world and the groups with such an effect or child effect ( the
// collision query is not made for many threads ), and effects without a definition. The update itself is the
// game's ( CParticlesObject::BatchUpdate through g_ps_batch_update ). "mt_particles 0" = the same update on the main
// thread at the start ( the donor's "0" updated twice, the second time unwaited: not taken ). Not ported: the
// donor's second loop ( the scheduler's work: his decision 2026-12-05 ). Step 2b part A is gone ( this file's batch
// of the drawn particles, the shadow passes' batch in r__dsgraph_render.cpp, the thread's random numbers in
// ParticleEffect.cpp, ps_batch_frame in dxParticleCustom.h ).
// Edited by Ivan Danko, 2026-12-05: FPS plan step 4f ( his choice 2026-12-05 after his test of step 4e: keep step
// 4e, update the effects that are not seen rarely, by the distance ). The donor updated every active effect every
// frame: 491 updates instead of 280, no FPS gain, more long frames. Now the start takes only the effects the
// transparent pass handed to the render in the last frame ( r4_ps_drawn: the main view and the 3D scope lens view );
// the others are left to the scheduler, which updates them rarely, by the distance to the camera
// ( CParticlesObject::shedule_Update, shedule_Scale: 30 ms near, up to 525 ms at 200 m ), as before step 4e. One of
// them that comes into view is updated by the transparent pass right before it is handed to the render
// ( r4_ps_drawn_now, after the wait for the worker ), as before step 4e. Step 2b part B is gone with its command
// "mt_particles_geom" ( the particle vertex buffer of ParticleEffect.cpp: no gain in his test of step 4e ).
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4ґ плану FPS "потік частинок"
// ( xrParticles\ParticlesAsyncManager.cpp донора, CParticlesAsync; "mt_particles", увімкнено за замовчуванням,
// xrEngine\xr_ioc_cmd.cpp ). Одразу після оновлення кадру ( device.cpp ) нові частинки йдуть у ps_active, а ефекти
// частинок оновлюються одним завданням системи завдань ( xrCore\xrTasks.h; у донора - одне завдання в його другому
// потоці, усі активні ефекти ), поки головний потік продовжує кадр. Рендер чекає на це завдання на початку першого
// прозорого проходу кадру ( render_forward нижче; його вибір 2026-12-05 "пізно, як донор" ), кінець кадру чекає на
// нього в будь-якому разі ( device.cpp ). renderable_Render лише передає ефекти рендеру ( xrGame\ParticlesObject.cpp ).
// У головному потоці, одразу після старту, лишаються ( варіант Б, його вибір 2026-12-05 ): ефекти, що стикаються зі
// світом, і групи з таким ефектом або дочірнім ефектом ( запит зіткнень не розрахований на багато потоків ), а також
// ефекти без визначення. Саме оновлення - гри ( CParticlesObject::BatchUpdate через g_ps_batch_update ).
// "mt_particles 0" = те саме оновлення в головному потоці під час старту ( "0" донора оновлював двічі, другий раз без
// очікування: не взято ). Не перенесено: другий цикл донора ( робота планувальника: його рішення 2026-12-05 ).
// Частини A кроку 2б більше немає ( пачка намальованих частинок у цьому файлі, пачка тіньових проходів у
// r__dsgraph_render.cpp, власні випадкові числа потоку в ParticleEffect.cpp, ps_batch_frame у dxParticleCustom.h ).
// Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS ( його вибір 2026-12-05 після його тесту кроку 4ґ: лишити
// крок 4ґ, ефекти, яких не видно, оновлювати рідко, за відстанню ). Донор оновлював кожен активний ефект щокадру:
// 491 оновлення замість 280, без виграшу FPS, більше довгих кадрів. Тепер старт бере лише ефекти, які прозорий
// прохід передав рендеру в попередньому кадрі ( r4_ps_drawn: основний вид і вид лінзи 3D-прицілу ); інші лишаються
// планувальнику, який оновлює їх рідко, за відстанню до камери ( CParticlesObject::shedule_Update, shedule_Scale:
// 30 мс поруч, до 525 мс на 200 м ), як до кроку 4ґ. Такий ефект, що входить у кадр, прозорий прохід оновлює одразу
// перед передачею рендеру ( r4_ps_drawn_now, після очікування потоку ), як до кроку 4ґ. Частини B кроку 2б більше
// немає разом з її командою "mt_particles_geom" ( буфер вершин частинок у ParticleEffect.cpp: без виграшу в його
// тесті кроку 4ґ ).
// Edited by Ivan Danko, 2026-12-10: step 2b part B is back with "mt_particles_geom" ( now in the DX11 render's
// console, xrRender_console.cpp ) for a test in heavy views; its queue opens only in the transparent pass's walk,
// after the wait for this worker ( render_forward, r4_ps_geom_pass ).
// Змінено (Ivan Danko, 2026-12-10): частина B кроку 2б повернулася з "mt_particles_geom" ( тепер у консолі рендера
// DX11, xrRender_console.cpp ) для тесту у важких видах; її черга відкривається лише в обході проходу прозорого,
// після очікування цього потоку ( render_forward, r4_ps_geom_pass ).
namespace {
xrTasks::Group r4_ps_group;                         // the worker's task
bool r4_ps_posted = false;                          // started and not joined yet ( the main thread )
DWORD r4_ps_main_thread = 0;                        // the thread that started it
xr_vector<IRenderable*> r4_ps_worker_list;          // the worker's effects ( built at the start )
xr_vector<IRenderable*> r4_ps_main_list;            // the main thread's effects
// Written by Ivan Danko, 2026-12-05: FPS plan step 4f - the effects the transparent pass handed to the render in
// this frame ( r4_ps_drawn_now; the next start reads them: only compares, never uses them as objects ) and the
// effects the start left to the scheduler ( not drawn in the last frame; sorted )
// Створено (Ivan Danko, 2026-12-05): крок 4д плану FPS - ефекти, які прозорий прохід передав рендеру в цьому
// кадрі ( r4_ps_drawn_now; їх читає наступний старт: лише порівнює, ніколи не звертається до них як до об'єктів ),
// і ефекти, які старт лишив планувальнику ( не намальовані в попередньому кадрі; відсортовані )
xr_vector<IRenderable*> r4_ps_drawn;
xr_vector<IRenderable*> r4_ps_rest;
u32 r4_ps_worker_done = 0, r4_ps_main_done = 0;     // the updates that ran ( read after the join )
bool r4ps_measure = false;                          // this start is measured
bool r4ps_worker_on_main = false;                   // measured: the worker's task ran on the main thread
u64 r4ps_worker_time = 0;                           // measured: the worker's task, start to end
xr_vector<u64> r4ps_worker_ticks;                   // measured: each worker effect's update
xr_vector<u64> r4ps_main_ticks;                     // measured: each main thread effect's update

// an effect definition that collides with the world, by its name ( a group's effects and child effects )
bool r4_ps_name_collides(const shared_str& name) {
    if (!name.size())
        return false;
    const PS::CPEDef* def = RImplementation.PSLibrary.FindPED(name.c_str());
    return def && def->m_Flags.is(PS::CPEDef::dfCollision);
}

// a group definition: does an effect or a child effect of it collide with the world. Kept until the render goes,
// with the definition's name: "part_export" / "part_import" reload the particle library ( xrRender_console.cpp ),
// a new definition may then take an old one's address.
struct r4_ps_group_data {
    shared_str name;
    bool known = false, collides = false;
};
xr_map<const PS::CPGDef*, r4_ps_group_data> r4_ps_group_collides;

bool r4_ps_group_def_collides(const PS::CPGDef* def) {
    r4_ps_group_data& data = r4_ps_group_collides[def];
    if (data.known && data.name == def->m_Name)
        return data.collides;
    bool collides = false;
    for (const PS::CPGDef::SEffect* effect : def->m_Effects) {
        if (r4_ps_name_collides(effect->m_EffectName) || r4_ps_name_collides(effect->m_OnPlayChildName) ||
            r4_ps_name_collides(effect->m_OnBirthChildName) || r4_ps_name_collides(effect->m_OnDeadChildName)) {
            collides = true;
            break;
        }
    }
    data.name = def->m_Name;
    data.known = true;
    data.collides = collides;
    return collides;
}

// where an effect's update runs ( R4PS_*, above ): the worker, or the main thread and why
u32 r4_ps_main_only(dxRender_Visual* visual) {
    if (visual->Type == MT_PARTICLE_EFFECT) {
        const PS::CPEDef* def = static_cast<PS::CParticleEffect*>(visual)->GetDefinition();
        if (!def)
            return R4PS_NO_DEF;
        return def->m_Flags.is(PS::CPEDef::dfCollision) ? R4PS_COLLISION : R4PS_WORKER;
    }
    const PS::CPGDef* def = static_cast<PS::CParticleGroup*>(visual)->GetDefinition();
    if (!def)
        return R4PS_NO_DEF;
    return r4_ps_group_def_collides(def) ? R4PS_COLLISION : R4PS_WORKER;
}

// a particle effect or group ( the objects of the worker; render_main's measurement )
bool r4_ps_is(IRenderable* renderable) {
    dxRender_Visual* visual = (dxRender_Visual*)renderable->renderable.visual;
    return visual && (visual->Type == MT_PARTICLE_EFFECT || visual->Type == MT_PARTICLE_GROUP);
}
} // namespace

// Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" ( xrRender_console.cpp ), part 1 - the transparent
// pass's particle effects go into its lists on a task worker. The main view's deferred pass records its visible
// particle effects ( render_main below ). When this frame's particle updates are done ( the worker's task below ) and
// the deferred pass has ended ( Render ), one task of the particle group ( r4_ps_group ) puts the recorded effects
// this frame's start updated ( r4_ps_worker_post: the worker's list and the main thread's list ) into lists of its
// own, as r_dsgraph_insert_dynamic ( r__dsgraph_build.cpp ) puts them in the transparent pass ( PHASE_NORMAL,
// r_pmask( false, true ): the passes of priority 1, the strict-sorted list, the heat haze list ). render_forward
// waits for the task, moves its lists into the render's lists, marks its effects drawn ( r4_ps_drawn ) and
// queues their vertices ( part B ); the transparent pass's search skips the effects the task took. An effect with a
// part that is not a particle effect, has no shader or has an emissive element of priority 1 stays with the main
// thread ( the emissive list is drawn before the transparent pass ). Off in a frame with the 3D scope lens. The draw
// calls stay on the main thread. "cpu_frame_stats 1": the "Search 2.1" line after the particle lines.
// Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" ( xrRender_console.cpp ), частина 1 - ефекти частинок
// прозорого проходу потрапляють у його списки на робочому потоці задач. Відкладений прохід основного виду записує
// свої видимі ефекти частинок ( render_main нижче ). Коли оновлення частинок цього кадру завершені ( задача потоку
// частинок нижче ) і відкладений прохід закінчився ( Render ), одна задача групи частинок ( r4_ps_group ) кладе
// записані ефекти, які оновив старт цього кадру ( r4_ps_worker_post: список потоку й список основного потоку ), у
// власні списки так, як їх кладе r_dsgraph_insert_dynamic ( r__dsgraph_build.cpp ) у прозорому проході
// ( PHASE_NORMAL, r_pmask( false, true ): проходи пріоритету 1, список суворого сортування, список марева ).
// render_forward чекає на задачу, переносить її списки в списки рендера, позначає її ефекти намальованими
// ( r4_ps_drawn ) і ставить їхні вершини в чергу ( частина B ); пошук прозорого проходу пропускає ефекти, які взяла
// задача. Ефект із частиною, яка не є ефектом частинок, не має шейдера або має випромінювальний елемент пріоритету 1,
// лишається основному потоку ( список випромінювання малюється до прозорого проходу ). Вимкнено в кадрі з лінзою
// 3D-прицілу. Виклики малювання лишаються на основному потоці. "cpu_frame_stats 1": рядок "Search 2.1" після рядків
// частинок.
extern int ps_r__mt_search;                     // xrRender_console.cpp
// Written by Ivan Danko, 2026-12-15: step 2.1 part 2 "r__forward_list" ( r4_fl_* below )
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 "r__forward_list" ( r4_fl_* нижче )
extern int ps_r__forward_list; // xrRender_console.cpp
extern float r_dtex_range;                      // r4.cpp
void r4_ps_geom_queue(dxRender_Visual* visual); // xrRenderCommon\ParticleEffect.cpp ( part B )

namespace {
struct r4_mts_lists_t {
    R_dsgraph::mapMatrixPasses_T matrix; // the passes of priority 1
    R_dsgraph::mapSorted_T sorted;       // the strict-sorted list
    R_dsgraph::mapSorted_T distort;      // the heat haze list
};
r4_mts_lists_t r4_mts_lists;              // the task's lists ( render_forward swaps them with the render's lists )
xr_vector<IRenderable*> r4_mts_ok;        // the effects this frame's start updated ( sorted )
xr_vector<IRenderable*> r4_mts_list;      // the deferred pass's visible particle effects, in its order
xr_vector<IRenderable*> r4_mts_taken;     // the effects the task put into its lists ( sorted )
xr_vector<dxRender_Visual*> r4_mts_geom;  // the parts for the vertex queue ( part B ), in the task's order
xr_vector<dxRender_Visual*> r4_mts_parts; // the parts of one effect ( the task )
std::atomic<u32> r4_mts_events(0);        // 2: the updates are done and the list is ready ( r4_mts_event )
u32 r4_mts_frame = 0;                     // the frame whose start made r4_mts_ok
u32 r4_mts_rec_frame = 0;                 // the frame whose deferred pass records r4_mts_list
u32 r4_mts_arm_frame = 0;                 // the frame whose deferred pass handed the task out
bool r4_mts_armed = false;                // the task is handed out and not joined yet ( the main thread )
bool r4_mts_built = false;                // the task ran ( read after the wait )
bool r4_mts_used = false;                 // this frame's transparent pass skips the taken effects
bool r4_mts_on_worker = false;            // the task ran on a worker thread
Fvector r4_mts_cam;                       // the task's camera, limits, heat haze switch and measurement ( taken
float r4_mts_discard = 0.f;               // on the main thread when the task is handed out )
float r4_mts_dtex = 0.f;
bool r4_mts_distort = false;
bool r4_mts_measure = false;
u64 r4_mts_ticks = 0;                     // the task's own time ( "cpu_frame_stats 1" )
u32 r4_mts_inserted = 0;                  // the parts the task put into the passes and the strict-sorted list

// the 5 s window of the "Search 2.1" line ( "cpu_frame_stats 1"; the main thread )
struct r4_mts_window {
    u32 frames = 0, armed = 0, built = 0, workers = 0, used = 0, dropped = 0;
    double recorded = 0, taken = 0, seen = 0, parts = 0, sorted = 0, distort = 0;
    u64 ticks = 0, worst = 0, arm = 0, join = 0;
};
r4_mts_window r4_mts_win;

// two FixedMAP lists change places by their bytes ( the node buffer goes with its list; a list holds no pointer
// into itself, xrCore\FixedMap.h )
template <class M>
void r4_mts_swap(M& a, M& b) {
    alignas(M) unsigned char t[sizeof(M)];
    std::memcpy(t, static_cast<void*>(&a), sizeof(M));
    std::memcpy(static_cast<void*>(&a), static_cast<void*>(&b), sizeof(M));
    std::memcpy(static_cast<void*>(&b), t, sizeof(M));
}

// a part the task can take: a particle effect with a shader and without an emissive element of priority 1
bool r4_mts_part_ok(dxRender_Visual* V) {
    if (V->Type != MT_PARTICLE_EFFECT || !V->shader._get())
        return false;
    for (int id = SE_R2_NORMAL_HQ; id <= SE_R2_NORMAL_LQ; ++id) {
        ShaderElement* sh = V->shader->E[id]._get();
        if (sh && sh->flags.iPriority / 2 == 1 && sh->flags.bEmissive)
            return false;
    }
    return true;
}

// the parts of an effect, as add_leafs_Dynamic ( r__dsgraph_build.cpp ) walks them ( a group under its lock );
// false: a part the task does not take ( the effect stays with the main thread )
bool r4_mts_collect(dxRender_Visual* V) {
    if (!V)
        return true;
    if (V->Type != MT_PARTICLE_GROUP) {
        if (!r4_mts_part_ok(V))
            return false;
        r4_mts_parts.push_back(V);
        return true;
    }
    PS::CParticleGroup* G = (PS::CParticleGroup*)V;
    std::lock_guard<std::recursive_mutex> guard(G->onframe_lock);
    for (PS::CParticleGroup::SItem& I : G->items) {
        if (I._effect && !r4_mts_collect(I._effect))
            return false;
        for (dxRender_Visual* child : I._children_related)
            if (!r4_mts_collect(child))
                return false;
        for (dxRender_Visual* child : I._children_free)
            if (!r4_mts_collect(child))
                return false;
    }
    return true;
}

// one part into the task's lists: r_dsgraph_insert_dynamic ( r__dsgraph_build.cpp ) as the transparent pass runs it
// ( PHASE_NORMAL, r_pmask( false, true ), not the HUD, not invisible, no recorder; its rulers are not run ). No
// marker test: render_main meets an object once in a pass, and the parts of an effect are its own.
void r4_mts_insert(IRenderable* r, dxRender_Visual* V) {
    Fmatrix& xf = r->renderable.xform;
    Fvector C;
    xf.transform_tiny(C, V->vis.sphere.P);
    const float distSQ = r4_mts_cam.distance_to_sqr(C) + EPS;
    const float SSA = V->vis.sphere.R / distSQ;
    if (SSA <= r4_mts_discard)
        return;
    ShaderElement* sh_d = V->shader->E[4]._get();
    if (r4_mts_distort && sh_d && sh_d->flags.bDistort && sh_d->flags.iPriority / 2 == 1) {
        R_dsgraph::mapSorted_Node* N = r4_mts_lists.distort.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = r;
        N->val.pVisual = V;
        N->val.Matrix = xf;
        N->val.se = sh_d;
        r4_mts_geom.push_back(V);
    }
    // the shader element rimp_select_sh_dynamic ( r4.cpp ) selects in PHASE_NORMAL
    const int id = (std::sqrt(distSQ) - V->vis.sphere.R) < r4_mts_dtex ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    ShaderElement* sh = V->shader->E[id]._get();
    if (!sh || sh->flags.iPriority / 2 != 1)
        return;
    r4_mts_geom.push_back(V);
    ++r4_mts_inserted;
    if (sh->flags.bStrictB2F) {
        R_dsgraph::mapSorted_Node* N = r4_mts_lists.sorted.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = r;
        N->val.pVisual = V;
        N->val.Matrix = xf;
        N->val.se = sh;
        return;
    }
    const R_dsgraph::_MatrixItem item = { SSA, r, V, xf };
    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass) {
        SPass& pass = *sh->passes[iPass];
        R_dsgraph::mapMatrixVS::TNode* Nvs = r4_mts_lists.matrix[iPass].insert(&*pass.vs);
        R_dsgraph::mapMatrixGS::TNode* Ngs = Nvs->val.insert(pass.gs->gs);
        R_dsgraph::mapMatrixPS::TNode* Nps = Ngs->val.insert(pass.ps->ps);
        Nps->val.hs = pass.hs->sh;
        Nps->val.ds = pass.ds->sh;
        R_dsgraph::mapMatrixCS::TNode* Ncs = Nps->val.mapCS.insert(pass.constants._get());
        R_dsgraph::mapMatrixStates::TNode* Nstate = Ncs->val.insert(pass.state->state);
        R_dsgraph::mapMatrixTextures::TNode* Ntex = Nstate->val.insert(pass.T._get());
        Ntex->val.push_back(item);
        // the sort keys for the HZB, as r_dsgraph_insert_dynamic sets them
        if (SSA > Ntex->val.ssa) {
            Ntex->val.ssa = SSA;
            if (SSA > Nstate->val.ssa) {
                Nstate->val.ssa = SSA;
                if (SSA > Ncs->val.ssa) {
                    Ncs->val.ssa = SSA;
                    if (SSA > Nps->val.mapCS.ssa) {
                        Nps->val.mapCS.ssa = SSA;
                        if (SSA > Ngs->val.ssa) {
                            Ngs->val.ssa = SSA;
                            if (SSA > Nvs->val.ssa)
                                Nvs->val.ssa = SSA;
                        }
                    }
                }
            }
        }
    }
}

// the task ( a worker of r4_ps_group; the main thread when no worker takes it ): each recorded effect this frame's
// start updated goes into the lists with all its parts, or with none of them
void r4_mts_task() {
    const u64 t0 = r4_mts_measure ? frame_part_now() : 0;
    r4_mts_taken.clear();
    r4_mts_geom.clear();
    r4_mts_inserted = 0;
    for (IRenderable* r : r4_mts_list) {
        if (!std::binary_search(r4_mts_ok.begin(), r4_mts_ok.end(), r, std::less<IRenderable*>()))
            continue; // not updated by this start: the transparent pass updates it first ( r4_ps_drawn_now )
        dxRender_Visual* V = (dxRender_Visual*)r->renderable.visual;
        if (!V)
            continue;
        // a group stays locked from its walk to its last insert, as in add_leafs_Dynamic
        std::unique_lock<std::recursive_mutex> guard;
        if (V->Type == MT_PARTICLE_GROUP)
            guard = std::unique_lock<std::recursive_mutex>(((PS::CParticleGroup*)V)->onframe_lock);
        r4_mts_parts.clear();
        if (!r4_mts_collect(V))
            continue;
        for (dxRender_Visual* part : r4_mts_parts)
            r4_mts_insert(r, part);
        r4_mts_taken.push_back(r);
    }
    std::sort(r4_mts_taken.begin(), r4_mts_taken.end(), std::less<IRenderable*>());
    r4_mts_on_worker = GetCurrentThreadId() != r4_ps_main_thread;
    r4_mts_ticks = t0 ? frame_part_now() - t0 : 0;
    r4_mts_built = true;
}

// this frame's particle updates are done, or the deferred pass's list is ready: the second of the two hands the
// task out ( the main thread ) or runs it at once ( the worker's task, at its end )
void r4_mts_event(bool main_thread) {
    if (r4_mts_events.fetch_add(1, std::memory_order_acq_rel) != 1)
        return;
    if (main_thread)
        xrTasks::Run(r4_ps_group, &r4_mts_task, xrTasks::Priority::Frame);
    else
        r4_mts_task();
}

// the task's lists are not used: emptied for the next task ( the passes go with their inner lists: destroy )
void r4_mts_drop() {
    for (u32 i = 0; i < SHADER_PASSES_MAX; ++i)
        if (r4_mts_lists.matrix[i].size())
            r4_mts_lists.matrix[i].destroy();
    r4_mts_lists.sorted.clear();
    r4_mts_lists.distort.clear();
    r4_mts_taken.clear();
    r4_mts_geom.clear();
}

// r4_ps_worker_post ( the main thread; this start's lists are built, its worker's task is not handed out yet ): the
// effects this start updates; a task of an earlier frame that no transparent pass joined is dropped
void r4_mts_post() {
    if (r4_mts_armed) {
        xrTasks::Wait(r4_ps_group);
        r4_mts_armed = false;
        r4_mts_drop();
        if (ps_cpu_frame_stats)
            ++r4_mts_win.dropped;
    }
    r4_mts_used = false;
    r4_mts_ok.clear();
    r4_mts_frame = 0;
    r4_mts_events.store(r4_ps_worker_list.empty() ? 1u : 0u, std::memory_order_release);
    if (!ps_r__mt_search)
        return;
    r4_mts_ok.insert(r4_mts_ok.end(), r4_ps_worker_list.begin(), r4_ps_worker_list.end());
    r4_mts_ok.insert(r4_mts_ok.end(), r4_ps_main_list.begin(), r4_ps_main_list.end());
    std::sort(r4_mts_ok.begin(), r4_mts_ok.end(), std::less<IRenderable*>());
    r4_mts_frame = Device.dwFrame;
}

// render_main ( the main thread ): 1 = this deferred pass of the main view records its visible particle effects,
// 2 = this transparent pass skips the effects the task took, 0 = neither
int r4_mts_view(u32 vis_base) {
    if (Device.scopeLensPass)
        return 0;
    if (vis_base == u32(R4V_T))
        return r4_mts_used ? 2 : 0;
    if (vis_base != u32(R4V_D) || !ps_r__mt_search || r4_mts_frame != Device.dwFrame || r4_mts_ok.empty() ||
        r4_mts_armed || Device.scopeLensActive)
        return 0;
    r4_mts_list.clear();
    r4_mts_rec_frame = Device.dwFrame;
    return 1;
}

// render_main's dynamic loop, a visible particle effect ( the main thread ): true = the transparent pass skips it
bool r4_mts_meet(int mode, IRenderable* renderable) {
    if (mode == 1) {
        r4_mts_list.push_back(renderable);
        return false;
    }
    if (!std::binary_search(r4_mts_taken.begin(), r4_mts_taken.end(), renderable, std::less<IRenderable*>()))
        return false;
    if (ps_cpu_frame_stats)
        r4_mts_win.seen += 1;
    return true;
}

// Render, the end of the main view's deferred pass ( the main thread ): its list is ready
void r4_mts_arm() {
    if (Device.scopeLensPass || r4_mts_rec_frame != Device.dwFrame)
        return;
    r4_mts_rec_frame = 0;
    const bool stats = ps_cpu_frame_stats != 0;
    if (stats)
        r4_mts_win.recorded += double(r4_mts_list.size());
    if (r4_mts_list.empty())
        return;
    const u64 t0 = stats ? frame_part_now() : 0;
    r4_mts_cam = Device.vCameraPosition;
    r4_mts_discard = r_ssaDISCARD;
    r4_mts_dtex = r_dtex_range;
    r4_mts_distort = RImplementation.o.distortion_enabled != 0;
    r4_mts_measure = stats;
    r4_mts_built = false;
    r4_mts_arm_frame = Device.dwFrame;
    r4_mts_armed = true;
    r4_mts_event(true);
    if (!stats)
        return;
    ++r4_mts_win.armed;
    r4_mts_win.arm += frame_part_now() - t0;
}

// render_forward ( the main thread; the transparent pass's walk is open: r4_ps_geom_pass ): the task's lists replace
// the render's empty lists ( the strict-sorted list may hold the deferred pass's items of a strict-sorted shader of
// priority 0 or 1: the task's items go in after them, in the task's order ), the taken effects are marked drawn
// ( r4_ps_drawn ) and their parts wait for their vertices ( part B ). Passes or a heat haze list that are not empty,
// a task of another frame or a task that did not run: dropped, the old way. The 3D scope lens view's transparent
// pass does not join.
void r4_mts_join() {
    if (Device.scopeLensPass)
        return;
    r4_mts_used = false;
    const bool stats = ps_cpu_frame_stats != 0;
    if (stats)
        ++r4_mts_win.frames;
    if (!r4_mts_armed)
        return;
    r4_mts_armed = false;
    const u64 t0 = stats ? frame_part_now() : 0;
    xrTasks::Wait(r4_ps_group);
    CRender& RI = RImplementation;
    bool empty = RI.mapDistort.size() == 0;
    for (u32 i = 0; empty && i < SHADER_PASSES_MAX; ++i)
        empty = RI.mapMatrixPasses[1][i].size() == 0;
    if (r4_mts_built && empty && r4_mts_arm_frame == Device.dwFrame && !r4_mts_taken.empty()) {
        for (u32 i = 0; i < SHADER_PASSES_MAX; ++i)
            r4_mts_swap(RI.mapMatrixPasses[1][i], r4_mts_lists.matrix[i]);
        r4_mts_swap(RI.mapDistort, r4_mts_lists.distort);
        if (RI.mapSorted.size() == 0)
            r4_mts_swap(RI.mapSorted, r4_mts_lists.sorted);
        else {
            R_dsgraph::mapSorted_T& from = r4_mts_lists.sorted;
            for (R_dsgraph::mapSorted_Node* N = from.begin(); N != from.end(); ++N)
                RI.mapSorted.insertInAnyWay(N->key)->val = N->val;
            from.clear();
        }
        r4_ps_drawn.insert(r4_ps_drawn.end(), r4_mts_taken.begin(), r4_mts_taken.end());
        for (dxRender_Visual* V : r4_mts_geom)
            r4_ps_geom_queue(V);
        r4_mts_used = true;
    } else
        r4_mts_drop();
    if (!stats)
        return;
    if (r4_mts_built) {
        ++r4_mts_win.built;
        if (r4_mts_on_worker)
            ++r4_mts_win.workers;
        r4_mts_win.ticks += r4_mts_ticks;
        if (r4_mts_ticks > r4_mts_win.worst)
            r4_mts_win.worst = r4_mts_ticks;
        r4_mts_win.parts += double(r4_mts_inserted);
    }
    if (r4_mts_used) {
        ++r4_mts_win.used;
        r4_mts_win.taken += double(r4_mts_taken.size());
    } else
        ++r4_mts_win.dropped;
    r4_mts_win.join += frame_part_now() - t0;
}

// render_forward, after the transparent pass's search ( the main thread ): its strict-sorted and heat haze lists
// ( "cpu_frame_stats 1": the same numbers with r__mt_search 0 and 1 at one place = no effect lost )
void r4_mts_count() {
    if (!ps_cpu_frame_stats || Device.scopeLensPass)
        return;
    r4_mts_win.sorted += double(RImplementation.mapSorted.size());
    r4_mts_win.distort += double(RImplementation.mapDistort.size());
}

// the render's end ( r4_ps_worker_unbind ): the task is done, its lists go
void r4_mts_release() {
    xrTasks::Wait(r4_ps_group);
    r4_mts_armed = false;
    r4_mts_used = false;
    r4_mts_frame = 0;
    r4_mts_rec_frame = 0;
    for (u32 i = 0; i < SHADER_PASSES_MAX; ++i)
        r4_mts_lists.matrix[i].destroy();
    r4_mts_lists.sorted.destroy();
    r4_mts_lists.distort.destroy();
    r4_mts_ok.clear();
    r4_mts_list.clear();
    r4_mts_taken.clear();
    r4_mts_geom.clear();
    r4_mts_parts.clear();
}

void r4_mts_reset() { r4_mts_win = r4_mts_window(); }

// the "Search 2.1" line ( r4_vis_view_end, every 5 s with "cpu_frame_stats 1" ), then a new window
void r4_mts_print() {
    r4_mts_window& w = r4_mts_win;
    if (!w.frames) {
        w = r4_mts_window();
        return;
    }
    const double f = double(w.frames), ms = 1000.0 / double(CPU::qpc_freq);
    Msg("* Search 2.1 ( step 2.1, the transparent pass's particles on a task ): r__mt_search %d | a frame: handed "
        "out %.2f, ran %.2f ( on a worker %.2f ), used %.2f, not used %.2f | effects: recorded %.1f, taken %.1f, "
        "met and skipped %.1f, parts in the lists %.1f | the transparent pass's lists: strict-sorted %.1f, heat haze "
        "%.1f | ms a frame: task %.3f ( worst %.3f ), main thread: hand-out %.3f, join %.3f",
        ps_r__mt_search, w.armed / f, w.built / f, w.workers / f, w.used / f, w.dropped / f, w.recorded / f,
        w.taken / f, w.seen / f, w.parts / f, w.sorted / f, w.distort / f, w.ticks * ms / f, w.worst * ms,
        w.arm * ms / f, w.join * ms / f);
    w = r4_mts_window();
}

// Written by Ivan Danko, 2026-12-15: step 2.1 part 2 "r__forward_list" ( xrRender_console.cpp ) - the transparent
// pass of a view takes the object list the deferred pass of the same view made this frame ( q_frustum + the sort by
// distance, render_main ) instead of making it again. Both ask the same frustum: ViewBase is set once per view in
// Render, r_dsgraph_render_subspace saves and puts it back ( r__dsgraph_render.cpp ). Objects leave the base only in
// the game update, before the render; an object that moves between the two passes ( the 2nd thread's updates can
// run in the render window ) is what test mode 2 counts. Taken only for the same frame, the same view ( the 3D scope
// lens or the main one ) and the same frustum planes bit for bit; else the query as before. 2 = test: the query as
// before + the compare with the kept list ( the picture = 0 ). "cpu_frame_stats 1": the "Search 2.1 part 2" line.
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 "r__forward_list" ( xrRender_console.cpp ) - прозорий
// прохід виду бере список об'єктів, який відкладений прохід того самого виду зробив у цьому кадрі ( q_frustum +
// сортування за відстанню, render_main ), а не робить його знову. Обидва питають ту саму піраміду видимості:
// ViewBase задається раз на вид у Render, r_dsgraph_render_subspace зберігає і повертає її ( r__dsgraph_render.cpp ).
// Об'єкти покидають базу лише під час оновлення гри, до рендера; об'єкт, що рухається між двома проходами ( оновлення
// другого потоку можуть іти у вікні рендера ), рахує тестовий режим 2. Береться лише для того самого кадру, того
// самого виду ( лінза 3D-прицілу або основний ) і тих самих площин піраміди біт у біт; інакше запит як раніше.
// 2 = тест: запит як раніше + порівняння зі збереженим списком ( картинка = 0 ). "cpu_frame_stats 1": рядок
// "Search 2.1 part 2".
xr_vector<ISpatial*> r4_fl_list; // the deferred pass's sorted list, kept for the transparent pass
CFrustum r4_fl_view;             // its frustum
u32 r4_fl_frame = 0;             // its frame ( 0 = none or used )
bool r4_fl_lens = false;         // its view is the 3D scope lens view

// the 5 s window of the "Search 2.1 part 2" line ( "cpu_frame_stats 1"; the main thread )
struct r4_fl_window {
    u32 frames = 0, kept = 0, taken = 0, missed = 0, compared = 0, different = 0;
    double entries = 0, lost = 0, extra = 0;
};
r4_fl_window r4_fl_win;

// the kept list is of this frame and this view, made with the same frustum planes ( bit for bit )
bool r4_fl_same(const CFrustum& view) {
    return r4_fl_frame == Device.dwFrame && r4_fl_lens == !!Device.scopeLensPass &&
           r4_fl_view.p_count == view.p_count &&
           std::memcmp(r4_fl_view.planes, view.planes, sizeof(view.planes[0]) * u32(view.p_count)) == 0;
}

// render_main, before the object list ( the main thread ): true = this transparent pass took the kept list
// ( r__forward_list 1 ) and makes none
bool r4_fl_take(u32 vis_base, xr_vector<ISpatial*>& list, const CFrustum& view) {
    if (vis_base != u32(R4V_T) || ps_r__forward_list == 0)
        return false;
    if (ps_cpu_frame_stats)
        ++r4_fl_win.frames;
    if (ps_r__forward_list != 1)
        return false;
    if (!r4_fl_same(view)) {
        if (ps_cpu_frame_stats)
            ++r4_fl_win.missed;
        return false;
    }
    list.swap(r4_fl_list);
    r4_fl_frame = 0;
    if (ps_cpu_frame_stats)
        ++r4_fl_win.taken;
    return true;
}

// render_main, after a list it made ( the main thread ): the deferred pass keeps it ( r__forward_list 1, 2 ); the
// transparent pass with r__forward_list 2 compares it with the kept one
void r4_fl_made(u32 vis_base, const xr_vector<ISpatial*>& list, const CFrustum& view) {
    if (ps_r__forward_list == 0)
        return;
    if (vis_base == u32(R4V_D)) {
        r4_fl_list.assign(list.begin(), list.end());
        r4_fl_view = view;
        r4_fl_frame = Device.dwFrame;
        r4_fl_lens = !!Device.scopeLensPass;
        if (ps_cpu_frame_stats)
            ++r4_fl_win.kept;
        return;
    }
    if (vis_base != u32(R4V_T) || ps_r__forward_list != 2)
        return;
    const bool same = r4_fl_same(view);
    r4_fl_frame = 0;
    if (!ps_cpu_frame_stats)
        return;
    if (!same) {
        ++r4_fl_win.missed;
        return;
    }
    ++r4_fl_win.compared;
    r4_fl_win.entries += double(list.size());
    if (list == r4_fl_list)
        return;
    ++r4_fl_win.different;
    xr_vector<ISpatial*> a(list.begin(), list.end()), b(r4_fl_list.begin(), r4_fl_list.end()), d;
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    std::set_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(d));
    r4_fl_win.lost += double(d.size());
    d.clear();
    std::set_difference(b.begin(), b.end(), a.begin(), a.end(), std::back_inserter(d));
    r4_fl_win.extra += double(d.size());
}

void r4_fl_reset() { r4_fl_win = r4_fl_window(); }

// the "Search 2.1 part 2" line ( r4_vis_view_end, every 5 s with "cpu_frame_stats 1" ), then a new window
void r4_fl_print() {
    r4_fl_window& w = r4_fl_win;
    if (!w.frames) {
        w = r4_fl_window();
        return;
    }
    const double f = double(w.frames);
    Msg("* Search 2.1 part 2 ( the transparent pass takes the deferred pass's object list ): r__forward_list %d | "
        "a transparent pass: lists kept %.2f, taken %.2f, not taken %.2f | test ( 2 ): compared %.2f, different "
        "%.4f, entries %.1f, only in the new list %.3f, only in the kept list %.3f",
        ps_r__forward_list, w.kept / f, w.taken / f, w.missed / f, w.compared / f, w.different / f,
        w.compared ? w.entries / double(w.compared) : 0.0, w.lost / f, w.extra / f);
    w = r4_fl_window();
}

// the worker's task ( the donor's CParticlesAsync::Start, its first loop; the dead are skipped in BatchUpdate )
void r4_ps_worker_task() {
    const bool measure = r4ps_measure;
    const u64 start = measure ? frame_part_now() : 0;
    u32 done = 0;
    const size_t count = r4_ps_worker_list.size();
    for (size_t i = 0; i < count; ++i) {
        const u64 effect_start = measure ? frame_part_now() : 0;
        if (g_ps_batch_update(r4_ps_worker_list[i]))
            ++done;
        if (measure)
            r4ps_worker_ticks[i] = frame_part_now() - effect_start;
    }
    r4_ps_worker_done = done;
    if (measure) {
        r4ps_worker_time = frame_part_now() - start;
        r4ps_worker_on_main = GetCurrentThreadId() == r4_ps_main_thread;
    }
    // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - this start's updates are done ( r4_mts_event )
    // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - оновлення цього старту завершені ( r4_mts_event )
    r4_mts_event(false);
}
} // namespace

// the start ( device.cpp, after the frame update; the main thread, no worker runs ): the new particles go into
// ps_active ( the donor: UpdateParticles ), the lists, the worker's task ( "mt_particles 1" ) or the same work here
// ( "mt_particles 0" ), then the main thread's own effects
void r4_ps_worker_post() {
    if (r4_ps_posted || !g_pGamePersistent)
        return;
    const u64 measure_begin = r4_vis_now(); // 0 = not measured
    // Edited by Ivan Danko, 2026-12-06 ( the counter fix he agreed to with step 4f ): a start whose frame drew no
    // main view ( a menu, a pause, an inactive game: r4ps_frame_end runs only at the main view's end ) left its
    // values in the frame record; they are dropped here, so they no longer go into the next world frame
    // Змінено (Ivan Danko, 2026-12-06) ( виправлення лічильників, на яке він погодився з кроком 4д ): старт, чий кадр
    // не намалював основного виду ( меню, пауза, неактивна гра: r4ps_frame_end виконується лише в кінці основного
    // виду ), лишив свої значення в записі кадру; тут вони відкидаються, тож більше не потрапляють у наступний кадр
    // світу
    if (r4ps_frame.posts)
        r4ps_frame = r4ps_frame_data();
    g_pGamePersistent->UpdateParticles();
    // Edited by Ivan Danko, 2026-12-05: FPS plan step 4f - without the game's entry the drawn effects are not kept
    // Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS - без входу гри намальовані ефекти не зберігаються
    if (!g_ps_batch_update) {
        r4_ps_drawn.clear();
        r4_ps_rest.clear();
        return; // the game's entry is not set: nothing to update
    }
    r4_ps_worker_list.clear();
    r4_ps_main_list.clear();
    // Edited by Ivan Danko, 2026-12-05: FPS plan step 4f - only the effects drawn in the last frame go into the
    // lists; the others are left to the scheduler ( rarely, by the distance, as before step 4e ) and, when one of
    // them comes into view, to the transparent pass ( r4_ps_drawn_now )
    // Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS - до списків ідуть лише ефекти, намальовані в
    // попередньому кадрі; інші лишаються планувальнику ( рідко, за відстанню, як до кроку 4ґ ), а коли такий ефект
    // входить у кадр, - прозорому проходу ( r4_ps_drawn_now )
    std::sort(r4_ps_drawn.begin(), r4_ps_drawn.end(), std::less<IRenderable*>());
    r4_ps_rest.clear();
    for (CPS_Instance* psi : g_pGamePersistent->ps_active) {
        IRenderable* renderable = psi;
        dxRender_Visual* visual = (dxRender_Visual*)renderable->renderable.visual;
        if (!visual || (visual->Type != MT_PARTICLE_EFFECT && visual->Type != MT_PARTICLE_GROUP))
            continue;
        if (!std::binary_search(r4_ps_drawn.begin(), r4_ps_drawn.end(), renderable, std::less<IRenderable*>())) {
            r4_ps_rest.push_back(renderable);
            continue;
        }
        const u32 why = r4_ps_main_only(visual);
        (why != R4PS_WORKER ? r4_ps_main_list : r4_ps_worker_list).push_back(renderable);
        if (measure_begin)
            r4ps_frame.effects[why]++;
    }
    std::sort(r4_ps_rest.begin(), r4_ps_rest.end(), std::less<IRenderable*>());
    r4_ps_drawn.clear();
    if (measure_begin)
        r4ps_frame.rest += u32(r4_ps_rest.size());
    r4ps_measure = measure_begin != 0;
    if (r4ps_measure) {
        r4ps_worker_ticks.assign(r4_ps_worker_list.size(), 0);
        r4ps_main_ticks.assign(r4_ps_main_list.size(), 0);
        r4ps_worker_time = 0;
        r4ps_worker_on_main = false;
    }
    r4_ps_worker_done = 0;
    r4_ps_main_done = 0;
    r4_ps_main_thread = GetCurrentThreadId();
    const u64 lists_end = r4ps_measure ? frame_part_now() : 0;
    r4_ps_posted = true;
    // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - the effects this start updates ( r4_mts_post )
    // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - ефекти, які оновлює цей старт ( r4_mts_post )
    r4_mts_post();
    if (!r4_ps_worker_list.empty()) {
        if (psDeviceFlags.test(mtParticles))
            xrTasks::Run(r4_ps_group, &r4_ps_worker_task, xrTasks::Priority::Frame);
        else
            r4_ps_worker_task();
    }
    const u64 main_start = r4ps_measure ? frame_part_now() : 0;
    u32 main_done = 0;
    for (size_t i = 0; i < r4_ps_main_list.size(); ++i) {
        const u64 effect_start = r4ps_measure ? frame_part_now() : 0;
        if (g_ps_batch_update(r4_ps_main_list[i]))
            ++main_done;
        if (r4ps_measure)
            r4ps_main_ticks[i] = frame_part_now() - effect_start;
    }
    r4_ps_main_done = main_done;
    if (r4ps_measure) {
        const u64 end = frame_part_now();
        r4ps_frame_data& f = r4ps_frame;
        f.posts++;
        f.lists += lists_end - measure_begin;
        f.main_only += end - main_start;
        f.post += end - measure_begin;
    }
}

// the join ( the top of render_forward, the frame's end, destroy_particles, the render's end; the main thread ): the
// worker's task is done, then its measurement
void r4_ps_worker_join() {
    if (!r4_ps_posted)
        return;
    r4_ps_posted = false;
    const u64 wait_start = r4ps_measure ? frame_part_now() : 0;
    xrTasks::Wait(r4_ps_group);
    if (!r4ps_measure)
        return;
    r4ps_measure = false;
    const u64 wait = frame_part_now() - wait_start;
    r4ps_frame_data& f = r4ps_frame;
    f.wait += wait;
    f.worker += r4ps_worker_time;
    if (r4ps_worker_on_main)
        f.inline_runs++;
    for (size_t i = 0; i < r4_ps_worker_list.size(); ++i) {
        const u64 t = r4ps_worker_ticks[i];
        if (t > f.effect_worst)
            f.effect_worst = t;
        r4ps_name_add(r4_ps_worker_list[i], t, R4PS_WORKER);
    }
    for (size_t i = 0; i < r4_ps_main_list.size(); ++i) {
        const u64 t = r4ps_main_ticks[i];
        if (t > f.effect_worst)
            f.effect_worst = t;
        IRenderable* renderable = r4_ps_main_list[i];
        r4ps_name_add(renderable, t, r4_ps_main_only((dxRender_Visual*)renderable->renderable.visual));
    }
    // the main thread's particle time of this frame ( the start + the wait ) into the frame parts
    // ( "Frame update" line, FP_PARTICLES ); calls = the effects updated
    frame_part_add_n(FP_PARTICLES, f.post + wait, r4_ps_worker_done + r4_ps_main_done);
}

// the render's start and end ( r4.cpp create / destroy )
void r4_ps_worker_bind() {
    g_ps_worker_post = &r4_ps_worker_post;
    g_ps_worker_join = &r4_ps_worker_join;
}

void r4_ps_worker_unbind() {
    r4_ps_worker_join();
    // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - the task's lists go too ( r4_mts_release )
    // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - списки задачі теж ідуть ( r4_mts_release )
    r4_mts_release();
    g_ps_worker_post = nullptr;
    g_ps_worker_join = nullptr;
    // the new particles go into ps_active: without the worker the constructor puts them there itself
    if (g_pGamePersistent)
        g_pGamePersistent->UpdateParticles();
    r4_ps_worker_list.clear();
    r4_ps_main_list.clear();
    r4_ps_group_collides.clear();
    // Edited by Ivan Danko, 2026-12-05: FPS plan step 4f - the drawn effects and the ones left to the scheduler go too
    // Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS - намальовані ефекти й лишені планувальнику теж ідуть
    r4_ps_drawn.clear();
    r4_ps_rest.clear();
}

namespace {
// Written by Ivan Danko, 2026-12-05: FPS plan step 4f - a particle effect the transparent pass hands to the render
// ( render_main below; the main thread, after the wait for the worker at the top of render_forward ): it is marked
// drawn for the next start; one the start left to the scheduler ( not drawn in the last frame ) is updated here
// first, as before step 4e, when renderable_Render updated an effect where it was drawn. Drawn twice in a frame
// ( the 3D scope lens view and the main view ): the second time there is nothing to do ( BatchUpdate: no time
// passed ).
// Створено (Ivan Danko, 2026-12-05): крок 4д плану FPS - ефект частинок, який прозорий прохід передає рендеру
// ( render_main нижче; головний потік, після очікування потоку на початку render_forward ): він позначається
// намальованим для наступного старту; ефект, який старт лишив планувальнику ( не намальований у попередньому
// кадрі ), спершу оновлюється тут, як до кроку 4ґ, коли renderable_Render оновлював ефект там, де його малювали.
// Намальований двічі за кадр ( вид лінзи 3D-прицілу й основний вид ): удруге робити нічого ( BatchUpdate: час не
// минув ).
void r4_ps_drawn_now(IRenderable* renderable) {
    if (!g_ps_batch_update)
        return;
    r4_ps_drawn.push_back(renderable);
    if (!std::binary_search(r4_ps_rest.begin(), r4_ps_rest.end(), renderable, std::less<IRenderable*>()))
        return;
    r4_ps_worker_join(); // render_forward waited already: nothing to wait for here
    const u64 start = r4_vis_now(); // 0 = not measured
    const bool ran = g_ps_batch_update(renderable);
    if (!start || !ran)
        return;
    const u64 t = frame_part_now() - start;
    r4ps_frame_data& f = r4ps_frame;
    f.at_draw += t;
    f.effects[R4PS_AT_DRAW]++;
    if (t > f.effect_worst)
        f.effect_worst = t;
    r4ps_name_add(renderable, t, R4PS_AT_DRAW);
    frame_part_add_n(FP_PARTICLES, t, 1);
}
} // namespace

// Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( "r__one_search", r4.h ). The static loop of
// render_main below, the new way: the main thread walks the top of each one-frustum sector's tree ( units cut at
// "r__one_search_depth" ), the task workers walk the units, then the main thread does it all in the old order.
// Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( "r__one_search", r4.h ). Статичний цикл
// render_main нижче, новим шляхом: головний потік обходить верх дерева кожного сектора з одним фрустумом
// ( частини ріжуться на "r__one_search_depth" ), робочі потоки обходять частини, потім головний потік робить усе
// в старому порядку.
void CRender::r4_os_static() {
    r4_os_top.clear();
    r4_os_count = 0;
    HOM.worker_sync();
    const bool lens = CHOM::LensView();
    const int split = ps_r__one_search_depth - 1; // 0 = the root's children are the units
    for (u32 s_it = 0; s_it < PortalTraverser.r_sectors.size(); s_it++) {
        CSector* sector = (CSector*)PortalTraverser.r_sectors[s_it];
        dxRender_Visual* root = sector->root();
        const u32 nf = u32(sector->r_frustums.size());
        for (u32 v_it = 0; v_it < nf; v_it++) {
            CFrustum* f = &(sector->r_frustums[v_it]);
            r4_os_top.push_back(r4_os_act{f, 0.f, 0.f, R4OS_FRUSTUM, 0});
            if (nf == 1)
                r4_os_walk(root, f->getMask(), f, lens, r4_os_top, split);
            else
                r4_os_top.push_back(r4_os_act{root, 0.f, 0.f, R4OS_OLD, 0});
        }
    }
    if (r4_os_count) {
        const u32 grain = std::max(1u, r4_os_count / (xrTasks::Slots() * 4));
        xrTasks::ParallelFor(r4_os_count, grain, [this](u32 b, u32 e) {
            for (u32 i = b; i < e; i++) {
                r4_os_unit& u = r4_os_units[i];
                if (u.leafs)
                    r4_os_walk_leafs(u.v, u.lens, u.acts, -1);
                else
                    r4_os_walk(u.v, u.planes, u.f, u.lens, u.acts, -1);
            }
        });
    }
    r4_os_units_sum += r4_os_count;
    ++r4_os_searches;
    r4_os_replay(r4_os_top);
}
void CRender::render_main(Fmatrix& m_ViewProjection, bool _fportals) {
    PIX_EVENT(render_main);
    //	Msg						("---begin");
    marker++;
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - this view's far small limits ( the main
    // calc counts what is cut )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - межі дрібного далекого для цього
    // виду ( основний розрахунок рахує відкинуте )
    far_cut_begin(_fportals);
    // Edited by Ivan Danko, 2026-12-03: plan step 3.1 "visibility measurement" - this search's parts:
    // the deferred pass ( R4V_D ), the transparent pass ( R4V_T ), the z-prefill as one part
    // Змінено (Ivan Danko, 2026-12-03): крок 3.1 плану "замір видимості" - частини цього пошуку:
    // відкладений прохід ( R4V_D ), прозорий прохід ( R4V_T ), попереднє заповнення глибини одним цілим
    const u32 vis_base =
        vis_forward_pass ? u32(R4V_T) : (phase == PHASE_NORMAL ? u32(R4V_D) : u32(-1));
    const u64 vis_t0 = r4_vis_now();
    u64 vis_t = vis_t0, vis_obj_ticks = 0;
    u32 vis_obj_count = 0;

    // Calculate sector(s) and their objects
    if (pLastSector) {
        //!!!
        //!!! BECAUSE OF PARALLEL HOM RENDERING TRY TO DELAY ACCESS TO HOM AS MUCH AS POSSIBLE
        //!!!
        {
            // Edited by Ivan Danko, 2026-12-15: step 2.1 part 2 "r__forward_list" - the transparent pass takes the
            // list its deferred pass made this frame ( r4_fl_take ); a list made here: the deferred pass keeps it,
            // test mode 2 compares it ( r4_fl_made )
            // Змінено (Ivan Danko, 2026-12-15): крок 2.1, частина 2 "r__forward_list" - прозорий прохід бере
            // список, який його відкладений прохід зробив у цьому кадрі ( r4_fl_take ); список, зроблений тут:
            // відкладений прохід зберігає його, тестовий режим 2 порівнює його ( r4_fl_made )
            if (!r4_fl_take(vis_base, lstRenderables, ViewBase)) {
                // Traverse object database
                g_SpatialSpace->q_frustum(lstRenderables, ISpatial_DB::O_ORDERED,
                                          STYPE_RENDERABLE + STYPE_LIGHTSOURCE, ViewBase);

                // (almost) Exact sorting order (front-to-back)
                std::sort(lstRenderables.begin(), lstRenderables.end(), pred_sp_sort);
                r4_fl_made(vis_base, lstRenderables, ViewBase);
            }

            // Determine visibility for dynamic part of scene
            set_Object(0);
            u32 uID_LTRACK = 0xffffffff;
            if (phase == PHASE_NORMAL) {
                uLastLTRACK++;
                if (lstRenderables.size())
                    uID_LTRACK = uLastLTRACK % lstRenderables.size();

                // update light-vis for current entity / actor
                CObject* O = g_pGameLevel->CurrentViewEntity();
                if (O) {
                    CROS_impl* R = (CROS_impl*)O->ROS();
                    if (R)
                        R->update(O);
                }

                // update light-vis for selected entity
                // track lighting environment
                if (lstRenderables.size()) {
                    IRenderable* renderable = lstRenderables[uID_LTRACK]->dcast_Renderable();
                    if (renderable) {
                        CROS_impl* T = (CROS_impl*)renderable->renderable_ROS();
                        if (T)
                            T->update(renderable);
                    }
                }
            }
        }

        // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the object list ends here
        // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - тут закінчується список об'єктів
        vis_t = r4v_mark(vis_base, R4VK_LIST, vis_t, lstRenderables.size());

        // Traverse sector/portal structure
        PortalTraverser.traverse(
            pLastSector, ViewBase, Device.vCameraPosition, m_ViewProjection,
            CPortalTraverser::VQ_HOM + CPortalTraverser::VQ_SSA + CPortalTraverser::VQ_FADE
            //. disabled scissoring (HW.Caps.bScissor?CPortalTraverser::VQ_SCISSOR:0)	// generate
            //scissoring info
        );

        // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the sectors and portals end here
        // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - тут закінчуються сектори й портали
        vis_t = r4v_mark(vis_base, R4VK_PORTALS, vis_t, PortalTraverser.r_sectors.size());

        // Determine visibility for static geometry hierrarhy
        // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 ( "r__transparent_static",
        // r__dsgraph_build.cpp r4_tp_walk ) - the transparent pass walks only the branches of the static tree that
        // hold a mesh it draws. The marks are set once per level, at its first transparent pass: a new level brings
        // new visuals without a mark.
        // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 ( "r__transparent_static",
        // r__dsgraph_build.cpp r4_tp_walk ) - прохід прозорого обходить лише ті гілки статичного дерева, де є сітка,
        // яку він малює. Позначки задаються один раз на рівень, під час його першого проходу прозорого: новий рівень
        // приносить нові візуали без позначки.
        r4_tp_mode = vis_forward_pass ? ps_r__transparent_static : -1;
        if (r4_tp_mode > 0 && !Sectors.empty()) {
            dxRender_Visual* first = ((CSector*)Sectors[0])->root();
            if (!first || !first->r4_tp_mark)
                for (IRender_Sector* S : Sectors)
                    if (dxRender_Visual* root = ((CSector*)S)->root())
                        r4_tp_branch(root);
        }
        // Written by Ivan Danko, 2026-12-08: ruler 2-0 - the inserts of this static walk ( r4_frame_parts.h ): the
        // deferred pass's or the transparent pass's ( the z-prefill's are not measured )
        // Створено (Ivan Danko, 2026-12-08): замір 2-0 - вставки цього статичного обходу ( r4_frame_parts.h ):
        // відкладеного проходу або прозорого ( вставки попереднього заповнення глибини не заміряються )
        const u32 vis_ins_part =
            vis_base == u32(R4V_D) ? u32(R4V_D_INS) : (vis_base == u32(R4V_T) ? u32(R4V_T_INS) : u32(-1));
        if (vis_ins_part != u32(-1))
            r4_vis_split_begin();
        // Edited by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( "r__one_search", r4.h ) - the deferred
        // pass's walk ( the main view, the 3D scope lens view ) on the task workers; the loop below = the old way
        // Змінено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( "r__one_search", r4.h ) - обхід
        // відкладеного проходу ( основний вид, вид лінзи 3D-прицілу ) на робочих потоках; цикл нижче = старий шлях
        const bool r4_os_on = vis_base == u32(R4V_D) && ps_r__one_search;
        if (r4_os_on)
            r4_os_static();
        for (u32 s_it = 0; !r4_os_on && s_it < PortalTraverser.r_sectors.size(); s_it++) {
            CSector* sector = (CSector*)PortalTraverser.r_sectors[s_it];
            dxRender_Visual* root = sector->root();
            for (u32 v_it = 0; v_it < sector->r_frustums.size(); v_it++) {
                set_Frustum(&(sector->r_frustums[v_it]));
                add_Geometry(root);
            }
        }
        r4_tp_mode = -1;
        r4_vis_split_end(vis_ins_part, u32(-1));

        // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the static meshes end here
        // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - тут закінчуються статичні меші
        vis_t = r4v_mark(vis_base, R4VK_STATIC, vis_t, 0);
        // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - 1: this deferred pass of the main view records
        // its visible particle effects, 2: this transparent pass skips the effects the task took ( r4_mts_view )
        // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - 1: цей відкладений прохід основного виду
        // записує свої видимі ефекти частинок, 2: цей прозорий прохід пропускає ефекти, які взяла задача
        // ( r4_mts_view )
        const int r4_mts_mode = r4_mts_view(vis_base);

        // Edited by Ivan Danko, 2026-12-05: FPS plan step 4e - the particle effects are handed to the render where
        // they are met ( renderable_Render only adds them, the particle worker updates them ); their calls are
        // measured apart from the other objects' ( "cpu_frame_stats 1" ). Edited by Ivan Danko, 2026-12-05: FPS plan
        // step 4f - the worker updates the ones drawn in the last frame; the transparent pass marks each one it hands
        // over and first updates one that comes into view ( r4_ps_drawn_now, inside the measured call )
        // Змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - ефекти частинок передаються рендеру там, де їх
        // зустріли ( renderable_Render лише додає їх, оновлює їх потік частинок ); їхні виклики міряються окремо
        // від викликів інших об'єктів ( "cpu_frame_stats 1" ). Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS -
        // потік оновлює ті, що намальовані в попередньому кадрі; прозорий прохід позначає кожен, який передає, і
        // спершу оновлює той, що входить у кадр ( r4_ps_drawn_now, усередині заміряного виклику )
        u64 vis_ps_ticks = 0;
        u32 vis_ps_count = 0;
        // Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the deferred pass of the main view and of the
        // 3D scope lens keeps its visible objects here and draws them after the bones phase ( r4_mtb_run above ).
        // 0, the transparent pass, the z-prefill, one task slot: as before
        // Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - відкладений прохід основного виду й лінзи
        // 3D-прицілу зберігає тут свої видимі об'єкти й малює їх після фази кісток ( r4_mtb_run вище ). 0, прохід
        // прозорого, попереднє заповнення глибини, один слот задач: як раніше
        const bool r4_mtb_on = ps_r__mt_bones && vis_base == u32(R4V_D) && xrTasks::Slots() > 1;
        r4_mtb_list.clear();
        // Traverse frustums
        for (u32 o_it = 0; o_it < lstRenderables.size(); o_it++) {
            ISpatial* spatial = lstRenderables[o_it];
            spatial->spatial_updatesector();
            CSector* sector = (CSector*)spatial->spatial.sector;
            if (0 == sector)
                continue; // disassociated from S/P structure

            if (spatial->spatial.type & STYPE_LIGHTSOURCE) {
                // lightsource
                light* L = (light*)(spatial->dcast_Light());
                VERIFY(L);
                float lod = L->get_LOD();
                if (lod > EPS_L) {
                    vis_data& vis = L->get_homdata();
                    if (HOM.visible(vis))
                        Lights.add_light(L);
                }
                continue;
            }

            if (PortalTraverser.i_marker != sector->r_marker)
                continue; // inactive (untouched) sector
            for (u32 v_it = 0; v_it < sector->r_frustums.size(); v_it++) {
                CFrustum& view = sector->r_frustums[v_it];
                if (!view.testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                    continue;

                if (spatial->spatial.type & STYPE_RENDERABLE) {
                    // renderable
                    IRenderable* renderable = spatial->dcast_Renderable();
                    VERIFY(renderable);
                    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - far small ( r__far_cull )
                    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - дрібне далеке
                    // ( r__far_cull )
                    if (far_cut_renderable(renderable, spatial))
                        break; // exit loop on frustums

                    // Occlusion
                    //	casting is faster then using getVis method
                    vis_data& v_orig = ((dxRender_Visual*)renderable->renderable.visual)->vis;
                    vis_data v_copy = v_orig;
                    v_copy.box.xform(renderable->renderable.xform);
                    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the transparent pass takes
                    // this frame's occlusion result ( r__occlusion_ext )
                    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - прохід прозорого
                    // бере результат перевірки перекриття цього кадру ( r__occlusion_ext )
                    BOOL bVisible = (vis_forward_pass && ps_r__occlusion_ext)
                                        ? forward_visible(HOM, v_copy)
                                        : HOM.visible(v_copy);
                    v_orig.marker = v_copy.marker;
                    v_orig.accept_frame = v_copy.accept_frame;
                    v_orig.hom_frame = v_copy.hom_frame;
                    v_orig.hom_tested = v_copy.hom_tested;
                    // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - a visible particle effect: the
                    // deferred pass records it, the transparent pass skips it when the task took it ( r4_mts_meet )
                    // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - видимий ефект частинок:
                    // відкладений прохід записує його, прозорий прохід пропускає його, коли його взяла задача
                    // ( r4_mts_meet )
                    if (r4_mts_mode && bVisible && r4_ps_is(renderable) && r4_mts_meet(r4_mts_mode, renderable))
                        break; // exit loop on frustums
                    if (!bVisible)
                        break; // exit loop on frustums
                    // Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - kept; drawn after the bones phase
                    // Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - зберігається; малюється після
                    // фази кісток
                    if (r4_mtb_on) {
                        r4_mtb_list.push_back(renderable);
                        break; // exit loop on frustums
                    }

                    // Rendering
                    // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the object's own call, measured; edited by
                    // Ivan Danko, 2026-12-05: FPS plan step 4e - a particle effect's call counts as the particles
                    // Змінено (Ivan Danko, 2026-12-03): крок 3.1 плану - власний виклик об'єкта, заміряний; змінено
                    // (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - виклик ефекту частинок рахується як частинки
                    const u64 vis_obj = vis_t ? frame_part_now() : 0;
                    // Edited by Ivan Danko, 2026-12-05: FPS plan step 4f - the transparent pass: a particle effect
                    // is marked drawn, and first updated when the particle worker did not take it ( r4_ps_drawn_now )
                    // Змінено (Ivan Danko, 2026-12-05): крок 4д плану FPS - прозорий прохід: ефект частинок
                    // позначається намальованим і спершу оновлюється, якщо потік частинок його не брав
                    // ( r4_ps_drawn_now )
                    if (vis_forward_pass && r4_ps_is(renderable))
                        r4_ps_drawn_now(renderable);
                    set_Object(renderable);
                    renderable->renderable_Render();
                    set_Object(0);
                    if (vis_obj) {
                        if (r4_ps_is(renderable)) {
                            vis_ps_ticks += frame_part_now() - vis_obj;
                            ++vis_ps_count;
                        } else {
                            vis_obj_ticks += frame_part_now() - vis_obj;
                            ++vis_obj_count;
                        }
                    }
                }
                break; // exit loop on frustums
            }
        }
        // Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the bones phase, then the kept objects are
        // drawn as the loop above draws them ( the deferred pass: no particle mark of the transparent pass )
        // Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - фаза кісток, потім збережені об'єкти
        // малюються так, як їх малює цикл вище ( відкладений прохід: без позначки частинок прозорого проходу )
        if (r4_mtb_on) {
            CObject* r4_view = g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
            r4_mtb_run(r4_view ? r4_view->dcast_Renderable() : nullptr);
            for (IRenderable* renderable : r4_mtb_list) {
                const u64 vis_obj = vis_t ? frame_part_now() : 0;
                set_Object(renderable);
                renderable->renderable_Render();
                set_Object(0);
                if (vis_obj) {
                    if (r4_ps_is(renderable)) {
                        vis_ps_ticks += frame_part_now() - vis_obj;
                        ++vis_ps_count;
                    } else {
                        vis_obj_ticks += frame_part_now() - vis_obj;
                        ++vis_obj_count;
                    }
                }
            }
            r4_mtb_replay_end();
        }
        // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the dynamic objects end here ( of it the
        // objects' own calls )
        // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - тут закінчуються динамічні об'єкти ( з них
        // власні виклики об'єктів )
        vis_t = r4v_mark(vis_base, R4VK_DYNAMIC, vis_t, 0);
        if (vis_t && vis_base != u32(-1))
            r4v_put(vis_base + R4VK_OBJECTS, vis_obj_ticks, vis_obj_count);
        // Edited by Ivan Danko, 2026-12-05: FPS plan step 4e - the particle effects' calls ( inside the dynamic
        // objects above; was: the view's batch of step 2b after them ), then the HUD
        // Змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - виклики ефектів частинок ( усередині динамічних
        // об'єктів вище; було: пачка виду кроку 2б після них ), потім HUD
        if (vis_t && vis_base != u32(-1))
            r4v_put(vis_base + R4VK_PARTICLES, vis_ps_ticks, vis_ps_count);
        if (g_pGameLevel && (phase == PHASE_NORMAL) && !Device.scopeLensPass)
            g_hud->Render_Last(); // HUD
        vis_t = r4v_mark(vis_base, R4VK_HUD, vis_t, 0);
    } else {
        set_Object(0);
        if (g_pGameLevel && (phase == PHASE_NORMAL) && !Device.scopeLensPass)
            g_hud->Render_Last(); // HUD
    }
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the limits end with this view ( the
    // shadow passes never cut )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - межі закінчуються з цим видом
    // ( проходи тіней ніколи не відкидають )
    // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the whole search ( the z-prefill: its only part )
    // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - увесь пошук ( попереднє заповнення глибини: його
    // єдина частина )
    if (vis_t0)
        r4v_put(vis_base == u32(-1) ? u32(R4V_ZFILL) : vis_base + R4VK_ALL, frame_part_now() - vis_t0, 0);
    far_cut_end();
}

void CRender::render_menu() {
    PIX_EVENT(render_menu);
    //	Globals
    RCache.set_CullMode(CULL_CCW);
    RCache.set_Stencil(FALSE);
    RCache.set_ColorWriteEnable();

    // Main Render
    {
        Target->u_setrt(Target->rt_Generic_0, 0, 0, HW.pBaseZB); // LDR RT
        g_pGamePersistent->OnRenderPPUI_main();                  // PP-UI
    }

    // Distort
    {
        FLOAT ColorRGBA[4] = { 127.0f / 255.0f, 127.0f / 255.0f, 0.0f, 127.0f / 255.0f };
        Target->u_setrt(Target->rt_Generic_1, 0, 0, HW.pBaseZB); // Now RT is a distortion mask
        HW.pContext->ClearRenderTargetView(Target->rt_Generic_1->pRT, ColorRGBA);
        g_pGamePersistent->OnRenderPPUI_PP(); // PP-UI
    }

    // Actual Display
    Target->u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, NULL, NULL, HW.pBaseZB);
    RCache.set_Shader(Target->s_menu);
    RCache.set_Geometry(Target->g_menu);

    Fvector2 p0, p1;
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    float _w = float(Device.dwWidth);
    float _h = float(Device.dwHeight);
    float d_Z = EPS_S;
    float d_W = 1.f;
    p0.set(.5f / _w, .5f / _h);
    p1.set((_w + .5f) / _w, (_h + .5f) / _h);

    FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, Target->g_menu->vb_stride, Offset);
    pv->set(EPS, float(_h + EPS), d_Z, d_W, C, p0.x, p1.y);
    pv++;
    pv->set(EPS, EPS, d_Z, d_W, C, p0.x, p0.y);
    pv++;
    pv->set(float(_w + EPS), float(_h + EPS), d_Z, d_W, C, p1.x, p1.y);
    pv++;
    pv->set(float(_w + EPS), EPS, d_Z, d_W, C, p1.x, p0.y);
    pv++;
    RCache.Vertex.Unlock(4, Target->g_menu->vb_stride);
    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

extern u32 g_r;
void CRender::Render() {
    PIX_EVENT(CRender_Render);

    if (Device.scopeLensPass)
        m_bScopeLensRendered = false;
    g_r = 1;
    VERIFY(0 == mapDistort.size());

    rmNormal();

    bool _menu_pp = g_pGamePersistent ? g_pGamePersistent->OnRenderPPUI_query() : false;
    if (_menu_pp) {
        render_menu();
        return;
    };

    IMainMenu* pMainMenu = g_pGamePersistent ? g_pGamePersistent->m_pMainMenu : 0;
    bool bMenu = pMainMenu ? pMainMenu->CanSkipSceneRendering() : false;

    if (!(g_pGameLevel && g_hud) || bMenu) {
        Target->u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, NULL, NULL, HW.pBaseZB);
        return;
    }

    if (m_bFirstFrameAfterReset) {
        m_bFirstFrameAfterReset = false;
        return;
    }

    // Written by Ivan Danko, 2026-12-09: FSR step, stage 2 - from here to the upscale point the frame works at the
    // render size ( r4_scale.h ); the 3D scope lens pass and the main pass both start here
    // Створено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - звідси до точки апскейлу кадр працює з розміром
    // рендера ( r4_scale.h ); тут починаються і прохід лінзи 3D-прицілу, і основний прохід
    r4_scale_render_begin();

    //.	VERIFY					(g_pGameLevel && g_pGameLevel->pHUD);

    // Configure
    RImplementation.o.distortion = FALSE; // disable distorion
    Fcolor sun_color = ((light*)Lights.sun_adapted._get())->color;
    BOOL bSUN = ps_r2_ls_flags.test(R2FLAG_SUN) &&
                (u_diffuse2s(sun_color.r, sun_color.g, sun_color.b) > EPS);
    if (o.sunstatic)
        bSUN = FALSE;
    // Msg						("sstatic: %s, sun: %s",o.sunstatic?;"true":"false",
    // bSUN?"true":"false");

    // HOM
    Fmatrix visibility_transform = scope_visibility_transform();
    ViewBase.CreateFromMatrix(visibility_transform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    View = 0;
    if (!Device.scopeLensPass && !ps_r2_ls_flags.test(R2FLAG_EXP_MT_CALC)) {
        // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the occlusion buffer built on this thread,
        // measured
        // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - буфер перекриттів, побудований у цьому потоці,
        // заміряний
        const u64 vis_hom = r4_vis_now();
        HOM.Enable();
        HOM.Render(ViewBase);
        r4_vis_hom_wait(vis_hom);
    } else if (Device.scopeLensPass) {
        // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the 3D scope lens view tests against
        // the main view's buffer of this frame ( the same eye ) and keeps the main view's state
        // ( r__occlusion_ext; 0 = off, as before ). Its lights switch the test off below, so the
        // main view switches it back on.
        // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - вид лінзи 3D-прицілу
        // перевіряється по буферу основного виду цього кадру ( те саме око ) і не змінює стану
        // основного виду ( r__occlusion_ext; 0 = вимкнено, як раніше ). Його світло нижче вимикає
        // перевірку, тож основний вид вмикає її знову.
        if (ps_r__occlusion_ext) {
            HOM.EnableFrame();
            CHOM::SetLensView(true);
        } else
            HOM.Disable();
        lens_hom_frame = Device.dwFrame;
    } else if (lens_hom_frame == Device.dwFrame) {
        // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the main view after the 3D scope lens
        // pass gets its occlusion test back, as in a frame without the lens ( it stayed off while
        // aiming )
        // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - основний вид після проходу
        // лінзи 3D-прицілу отримує перевірку перекриття назад, як у кадрі без лінзи ( під час
        // прицілювання вона лишалася вимкненою )
        HOM.EnableFrame();
    }

    //******* Z-prefill calc - DEFERRER RENDERER
    // Edited by Ivan Danko, 2026-12-06: the z-prefill ( "r2_zfill" ) is always off in DX11: its pass is gone. It cost
    // ~5 ms GPU and did not make the scene cheaper ( tests 12-06 ), and it broke the picture ( white patches in the
    // distance, the body's outlines; the 12-06 fix with m_bZFillSearch is gone with it, r4.h ). The console commands
    // "r2_zfill" / "r2_zfill_depth" are not registered in R4 ( xrRender_console.cpp ). Was: with R2FLAG_ZFILL a
    // search with the near projection ( PHASE_SMAP ) and the depth-only pass r_dsgraph_render_graph(0) before
    // phase_scene_prepare().
    // Змінено (Ivan Danko, 2026-12-06): попереднє заповнення глибини ( "r2_zfill" ) у DX11 завжди вимкнене: його
    // прохід прибрано. Він коштував ~5 мс відеокарти і не робив сцену дешевшою ( тести 12-06 ), а ще псував картинку
    // ( білі плями вдалині, контури тіла; виправлення 12-06 з m_bZFillSearch прибрано разом з ним, r4.h ). Команди
    // консолі "r2_zfill" / "r2_zfill_depth" у R4 не реєструються ( xrRender_console.cpp ). Було: з R2FLAG_ZFILL
    // пошук з ближньою проекцією ( PHASE_SMAP ) і прохід лише глибини r_dsgraph_render_graph(0) перед
    // phase_scene_prepare().
    Target->phase_scene_prepare();
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the render parts ( "cpu_frame_stats
    // 1", r4_frame_parts.h ): visibility, HOM and the z-prefill end here
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини рендеру ( "cpu_frame_stats
    // 1", r4_frame_parts.h ): тут закінчуються видимість, HOM і попереднє заповнення глибини
    r4_frame_parts_mark(R4P_VISIBILITY);

    //*******
    // Sync point
    Device.Statistic->RenderDUMP_Wait_S.Begin();
    if (1) {
        CTimer T;
        T.Start();
        BOOL result = FALSE;
        HRESULT hr = S_FALSE;
        // while	((hr=q_sync_point[q_sync_count]->GetData
        // (&result,sizeof(result),D3DGETDATA_FLUSH))==S_FALSE) {
        while ((hr = GetData(q_sync_point[q_sync_count], &result, sizeof(result))) == S_FALSE) {
            if (!SwitchToThread())
                Sleep(ps_r2_wait_sleep);
            if (T.GetElapsed_ms() > 500) {
                result = FALSE;
                break;
            }
        }
    }
    Device.Statistic->RenderDUMP_Wait_S.End();
    q_sync_count = (q_sync_count + 1) % HW.Caps.iGPUNum;
    // CHK_DX
    // (q_sync_point[q_sync_count]->Issue(D3DISSUE_END));
    CHK_DX(EndQuery(q_sync_point[q_sync_count]));
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the wait for the GPU ends here
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчується очікування
    // відеокарти
    r4_frame_parts_mark(R4P_GPU_WAIT);

    //******* Main calc - DEFERRER RENDERER
    // Main calc
    Device.Statistic->RenderCALC.Begin();
    r_pmask(true, false, true); // enable priority "0",+ capture wmarks
    if (bSUN)
        set_Recorder(&main_coarse_structure);
    else
        set_Recorder(NULL);
    phase = PHASE_NORMAL;
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 - the visuals of this search are noted
    // ( r4_occ_ruler.h; "r__occ_ruler 1" only )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 - візуали цього пошуку записуються
    // ( r4_occ_ruler.h; лише "r__occ_ruler 1" )
    r4_occ_begin();
    render_main(visibility_transform, true);
    r4_occ_end();
    set_Recorder(NULL);
    r_pmask(true, false); // disable priority "1"
    // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - the deferred pass's list is ready: the task may go
    // to a worker now ( r4_mts_arm )
    // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - список відкладеного проходу готовий: задача може
    // тепер піти на робочий потік ( r4_mts_arm )
    r4_mts_arm();
    Device.Statistic->RenderCALC.End();
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the main calc ends here
    // ( visibility )
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчується основний
    // розрахунок ( видимість )
    r4_frame_parts_mark(R4P_VISIBILITY);

    // SSFX: clear the motion vectors buffer and fill it with the sky motion. The G-buffer and
    // forward passes write the geometry on top of it.
    if (RImplementation.o.ssfx_motionvectors) {
        // Edited by Ivan Danko, 2026-12-09: FSR step, stage 2 - the size of the frame phase ( r4_scale.h )
        // Змінено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - розмір фази кадру ( r4_scale.h )
        Target->u_setrt(r4_scale_w(), r4_scale_h(), 0, 0, Target->rt_ssfx_motion_vectors->pRT, 0);

        FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        HW.pContext->ClearRenderTargetView(Target->rt_ssfx_motion_vectors->pRT, ColorRGBA);

        RCache.set_Stencil(FALSE);
        g_pGamePersistent->Environment().RenderSky(true);

        RCache.Index.Flush();
        RCache.Vertex.Flush();

        RCache.set_xform_world(Fidentity);
    }

    BOOL split_the_scene_to_minimize_wait = FALSE;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE))
        split_the_scene_to_minimize_wait = TRUE;

    //******* Main render :: PART-0	-- first
    if (!split_the_scene_to_minimize_wait) {
        PIX_EVENT(DEFER_PART0_NO_SPLIT);
        // level, DO NOT SPLIT
        Target->phase_scene_begin();
        // Written by Ivan Danko, 2026-12-06: the new frame system, stage 1 "the measurement by group" ( r4_frame_parts.h ):
        // the scene's GPU time by sub-part - the motion vectors' clear and sky ( above ), the HUD, each shader group of
        // the scene graph ( r__dsgraph_render.cpp ), the LODs; below - the light tests, the HUD interface, the
        // wallmarks, the wet surfaces, the contact shadows, the sun. Only measured: the work is the same.
        // Створено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 "замір за групами" ( r4_frame_parts.h ): час
        // відеокарти сцени за підчастинами - очищення і небо векторів руху ( вище ), HUD, кожна група шейдерів графа
        // сцени ( r__dsgraph_render.cpp ), LOD; нижче - перевірки світла, інтерфейс HUD, сліди на стінах, мокрі
        // поверхні, контактні тіні, сонце. Лише замір: робота та сама.
        r4_gpu_sub_mark("motion vectors + sky");
        if (!Device.scopeLensPass)
            r_dsgraph_render_hud();
        r4_gpu_sub_mark("HUD");
        r4_gpu_groups(true);
        r_dsgraph_render_graph(0);
        r4_gpu_groups(false);
        r_dsgraph_render_lods(true, true);
        r4_gpu_sub_mark("LODs");
        // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the scene so far, then the
        // grass
        // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - сцена до цього місця, потім
        // трава
        r4_frame_parts_mark(R4P_SCENE);
        if (Details)
            Details->Render();
        r4_frame_parts_mark(R4P_GRASS);
        Target->phase_scene_end();
    } else {
        PIX_EVENT(DEFER_PART0_SPLIT);
        // level, SPLIT
        Target->phase_scene_begin();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - as without the split: the motion vectors'
        // clear and sky, then each shader group of the scene graph ( the HUD and the LODs are in PART-1 below )
        // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - як без поділу: очищення і небо векторів
        // руху, потім кожна група шейдерів графа сцени ( HUD і LOD - у PART-1 нижче )
        r4_gpu_sub_mark("motion vectors + sky");
        r4_gpu_groups(true);
        r_dsgraph_render_graph(0);
        r4_gpu_groups(false);
        Target->disable_aniso();
    }

    //******* Occlusion testing of volume-limited light-sources
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut ( xrRenderCommon\Light_DB.cpp ) - the weapon shot lights
    // held back by add_light go into the package now: the nearest keep the shadow
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - світла пострілів, затримані add_light, ідуть у пакет
    // зараз: найближчі лишають тінь
    Lights.shot_cut_end();
    Target->phase_occq();
    LP_normal.clear();
    LP_pending.clear();
    if (RImplementation.o.dx10_msaa)
        RCache.set_ZB(RImplementation.Target->rt_MSAADepth->pZRT);
    {
        PIX_EVENT(DEFER_TEST_LIGHT_VIS);
        // perform tests
        size_t count = 0;
        light_Package& LP = Lights.package;

        // stats
        stats.l_shadowed = LP.v_shadowed.size();
        stats.l_unshadowed = LP.v_point.size() + LP.v_spot.size();
        stats.l_total = stats.l_shadowed + stats.l_unshadowed;

        // perform tests
        count = std::max(count, LP.v_point.size());
        count = std::max(count, LP.v_spot.size());
        count = std::max(count, LP.v_shadowed.size());
        for (u32 it = 0; it < count; it++) {
            if (it < LP.v_point.size()) {
                light* L = LP.v_point[it];
                if (!Device.scopeLensPass)
                    L->vis_prepare();
                if (!Device.scopeLensPass && L->vis.pending)
                    LP_pending.v_point.push_back(L);
                else
                    LP_normal.v_point.push_back(L);
            }
            if (it < LP.v_spot.size()) {
                light* L = LP.v_spot[it];
                if (!Device.scopeLensPass)
                    L->vis_prepare();
                if (!Device.scopeLensPass && L->vis.pending)
                    LP_pending.v_spot.push_back(L);
                else
                    LP_normal.v_spot.push_back(L);
            }
            if (it < LP.v_shadowed.size()) {
                light* L = LP.v_shadowed[it];
                if (!Device.scopeLensPass)
                    L->vis_prepare();
                if (!Device.scopeLensPass && L->vis.pending)
                    LP_pending.v_shadowed.push_back(L);
                else
                    LP_normal.v_shadowed.push_back(L);
            }
        }
    }
    LP_normal.sort();
    LP_pending.sort();
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-1 ( r4_lamp_lists.h ) - the task worker finds the object lists of the
    // shadowed lamps known before their test, while this thread draws on
    // Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання ( r4_lamp_lists.h ) - робочий потік знаходить списки об'єктів ламп з
    // тінню, відомих до їхньої перевірки, поки цей потік малює далі
    r4_lamp_lists_post(LP_normal.v_shadowed);
    // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
    // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується підчастина GPU
    r4_gpu_sub_mark("light tests");

    //******* Main render :: PART-1 (second)
    if (split_the_scene_to_minimize_wait) {
        PIX_EVENT(DEFER_PART1_SPLIT);
        // skybox can be drawn here
#if 0
            if (!RImplementation.o.dx10_msaa)
                Target->u_setrt(Target->rt_Generic_0, Target->rt_Generic_1, 0, HW.pBaseZB);
            else
                Target->u_setrt(Target->rt_Generic_0_r, Target->rt_Generic_1, 0,
                                RImplementation.Target->rt_MSAADepth->pZRT);
            RCache.set_CullMode(CULL_NONE);
            RCache.set_Stencil(FALSE);

            // draw skybox
            RCache.set_ColorWriteEnable();
            // CHK_DX(HW.pDevice->SetRenderState			( D3DRS_ZENABLE,	FALSE
            // ));
            RCache.set_Z(FALSE);
            g_pGamePersistent->Environment().RenderSky();
            // CHK_DX(HW.pDevice->SetRenderState			( D3DRS_ZENABLE,	TRUE
            // ));
            RCache.set_Z(TRUE);
#endif

        // level
        Target->phase_scene_begin();
        if (!Device.scopeLensPass)
            r_dsgraph_render_hud();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - the GPU sub-parts "HUD" and "LODs" end here
        // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчуються підчастини GPU "HUD" і "LODs"
        r4_gpu_sub_mark("HUD");
        r_dsgraph_render_lods(true, true);
        r4_gpu_sub_mark("LODs");
        // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the scene so far, then the
        // grass
        // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - сцена до цього місця, потім
        // трава
        r4_frame_parts_mark(R4P_SCENE);
        if (Details)
            Details->Render();
        r4_frame_parts_mark(R4P_GRASS);
        Target->phase_scene_end();
    }

    if (!Device.scopeLensPass && g_hud && g_hud->RenderActiveItemUIQuery()) {
        Target->phase_wallmarks();
        r_dsgraph_render_hud_ui();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується підчастина GPU
        r4_gpu_sub_mark("HUD interface");
    }

    // Wall marks
    if (Wallmarks) {
        PIX_EVENT(DEFER_WALLMARKS);
        Target->phase_wallmarks();
        g_r = 0;
        Wallmarks->Render(); // wallmarks has priority as normal geometry
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується підчастина GPU
        r4_gpu_sub_mark("wallmarks");
    }

    // Update incremental shadowmap-visibility solver
    // Edited by Ivan Danko, 2026-11-14: not in the 3D scope lens pass - the list holds the main
    // view's lamps, and only the main view's next pass reads their shadow tests (testQ_frame);
    // reading and clearing it here lost those queries for good ("Too many occlusion queries").
    // Змінено (Ivan Danko, 2026-11-14): не в проході 3D-лінзи - у списку ліхтарі основного кадру,
    // і їхні перевірки тіні читає лише наступний прохід основного кадру (testQ_frame); читання й
    // очищення тут губило ці запити назавжди ("Too many occlusion queries").
    if (!Device.scopeLensPass) {
        PIX_EVENT(DEFER_FLUSH_OCCLUSION);
        u32 it = 0;
        for (it = 0; it < Lights_LastFrame.size(); it++) {
            if (0 == Lights_LastFrame[it])
                continue;
            try {
                Lights_LastFrame[it]->svis.flushoccq();
            } catch (...) {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }
        }
        Lights_LastFrame.clear();
    }

    // full screen pass to mark msaa-edge pixels in highest stencil bit
    if (RImplementation.o.dx10_msaa) {
        PIX_EVENT(MARK_MSAA_EDGES);
        Target->mark_msaa_edges();
    }

    //	TODO: DX10: Implement DX10 rain.
    if (ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF)) {
        PIX_EVENT(DEFER_RAIN);
        // Written by Ivan Danko, 2026-12-15: stage G - the rain's graphs ( the ruler's group, r4_srt_view )
        // Створено (Ivan Danko, 2026-12-15): етап G - графи дощу ( група заміру, r4_srt_view )
        r4_srt_view = 3;
        render_rain();
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
        // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується підчастина GPU
        r4_gpu_sub_mark("wet surfaces");
    }

    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the rest of the scene ends here
    // ( the light tests, the wallmarks, the rain )
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчується решта сцени
    // ( перевірки світла, сліди на стінах, дощ )
    r4_frame_parts_mark(R4P_SCENE);

    // Screen Space Shaders: contact shadows for the sun and for the eight nearest shadow casting
    // lights. They run before the lighting, so the matrix pair that phase_combine normally
    // computes has to be available already - the same pair, just computed earlier in the frame.
    if (RImplementation.o.ssfx_core) {
        {
            static Fmatrix mm_saved_viewproj;

            if (!Device.scopeLensPass) {
                // (new-camera) -> (world) -> (old_viewproj)
                Fmatrix m_invview;
                m_invview.invert(Device.mView);
                Target->Matrix_previous.mul(mm_saved_viewproj, m_invview);
                Target->Matrix_current.set(Device.mProject);
                mm_saved_viewproj.set(Device.mFullTransform);
            }
        }

        if (RImplementation.o.ssfx_sss && !Device.scopeLensPass) {
            static bool sss_rendered, sss_extended_rendered;

            // SSS Shadows
            if (ps_ssfx_sss_quality.z > 0) {
                Target->phase_ssfx_sss();
                // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
                // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується підчастина GPU
                r4_gpu_sub_mark("SSS contact shadows, sun");
                sss_rendered = true;
            } else {
                if (sss_rendered) { // Clear buffer
                    sss_rendered = false;
                    FLOAT ColorRGBA[4] = { 1, 1, 1, 1 };
                    HW.pContext->ClearRenderTargetView(Target->rt_ssfx_sss->pRT, ColorRGBA);
                }
            }

            if (ps_ssfx_sss_quality.w > 0) {
                // Extra lights
                Target->phase_ssfx_sss_ext(Lights.package);
                // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - a GPU sub-part ends here
                // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується підчастина GPU
                r4_gpu_sub_mark("SSS contact shadows, lights");
                sss_extended_rendered = true;
            } else {
                if (sss_extended_rendered) { // Clear buffer
                    sss_extended_rendered = false;
                    FLOAT ColorRGBA[4] = { 1, 1, 1, 1 };
                    HW.pContext->ClearRenderTargetView(Target->rt_ssfx_sss_tmp->pRT, ColorRGBA);
                }
            }
        }
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the contact shadows end here
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчуються контактні тіні
    r4_frame_parts_mark(R4P_SSS);

    // Directional light - fucking sun
    if (bSUN) {
        PIX_EVENT(DEFER_SUN);
        RImplementation.stats.l_visible++;
        // Written by Ivan Danko, 2026-12-15: stage G - the sun's graphs ( the ruler's group, r4_srt_view )
        // Створено (Ivan Danko, 2026-12-15): етап G - графи сонця ( група заміру, r4_srt_view )
        r4_srt_view = 1;
        if (!ps_r2_ls_flags_ext.is(R2FLAGEXT_SUN_OLD))
            render_sun_cascades();
        else {
            render_sun_near();
            render_sun();
            render_sun_filtered();
        }
        // Edited by Ivan Danko, 2026-12-06: the new frame system, stage 1 - the GPU sub-parts "sun shadows + cascades"
        // and "sun blend" end here
        // Змінено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчуються підчастини GPU "sun shadows +
        // cascades" і "sun blend"
        r4_gpu_sub_mark("sun shadows + cascades");
        Target->accum_direct_blend();
        r4_gpu_sub_mark("sun blend");
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the sun ends here
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчується сонце
    r4_frame_parts_mark(R4P_SUN);

    {
        PIX_EVENT(DEFER_SELF_ILLUM);
        Target->phase_accumulator();
        // Render emissive geometry, stencil - write 0x0 at pixel pos
        RCache.set_xform_project(Device.mProject);
        RCache.set_xform_view(Device.mView);
        // Stencil - write 0x1 at pixel pos -
        if (!RImplementation.o.dx10_msaa)
            RCache.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0xff, D3DSTENCILOP_KEEP,
                               D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        else
            RCache.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP,
                               D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        // RCache.set_Stencil
        // (TRUE,D3DCMP_ALWAYS,0x00,0xff,0xff,D3DSTENCILOP_KEEP,D3DSTENCILOP_REPLACE,D3DSTENCILOP_KEEP);
        RCache.set_CullMode(CULL_CCW);
        RCache.set_ColorWriteEnable();
        // Screen Space Shaders build bloom from a separate emissive buffer, so the emissive lists
        // are kept here and drawn a second time just below.
        RImplementation.r_dsgraph_render_emissive(RImplementation.o.ssfx_bloom ? false : true);
    }

    if (RImplementation.o.ssfx_bloom) {
        // Render emissive geometry into `rt_ssfx_bloom_emissive`
        FLOAT ColorRGBA[4] = { 0, 0, 0, 0 };
        HW.pContext->ClearRenderTargetView(Target->rt_ssfx_bloom_emissive->pRT, ColorRGBA);
        Target->u_setrt(Target->rt_ssfx_bloom_emissive, 0, 0,
                        !RImplementation.o.dx10_msaa ? HW.pBaseZB : Target->rt_MSAADepth->pZRT);
        RImplementation.r_dsgraph_render_emissive(true, true);
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the emissive geometry ends here
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчується геометрія, що
    // світиться
    r4_frame_parts_mark(R4P_EMISSIVE);

    // Lighting, non dependant on OCCQ
    {
        PIX_EVENT(DEFER_LIGHT_NO_OCCQ);
        Target->phase_accumulator();
        HOM.Disable();
        // Edited by Ivan Danko, 2026-12-08: the lamps' measurement ( r2_R_lights.cpp ) - the CPU time of this call
        // and its shadowed lamps
        // Змінено (Ivan Danko, 2026-12-08): замір ламп ( r2_R_lights.cpp ) - час CPU цього виклику і його лампи
        // з тінню
        // Written by Ivan Danko, 2026-12-15: stage G - the lamps' graphs, here and below ( the ruler's group,
        // r4_srt_view )
        // Створено (Ivan Danko, 2026-12-15): етап G - графи ламп, тут і нижче ( група заміру, r4_srt_view )
        r4_srt_view = 2;
        const u32 r4_lamps_known = u32(LP_normal.v_shadowed.size());
        const u64 r4_lamps_known_start = r4_vis_now();
        render_lights(LP_normal);
        r4_vis_add(R4V_LAMPS_NORMAL, r4_lamps_known_start, r4_lamps_known);
    }

    // Lighting, dependant on OCCQ
    {
        PIX_EVENT(DEFER_LIGHT_OCCQ);
        // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - the same for the lamps tested this frame
        // Змінено (Ivan Danko, 2026-12-08): замір ламп - те саме для ламп, перевірених у цьому кадрі
        const u32 r4_lamps_tested = u32(LP_pending.v_shadowed.size());
        const u64 r4_lamps_tested_start = r4_vis_now();
        render_lights(LP_pending);
        r4_vis_add(R4V_LAMPS_PENDING, r4_lamps_tested_start, r4_lamps_tested);
        // Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - the lamps are done: the task is joined ( when no lamp search did it )
        // Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - лампи готові: задачу дочекано ( коли жоден пошук лампи цього не зробив )
        r4_lamp_lists_end();
        // Written by Ivan Danko, 2026-12-11: the shot shadow cut - the lamps are drawn: the cut lights get their
        // shadow back ( xrRenderCommon\Light_DB.cpp shot_cut_restore )
        // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - лампи намальовано: зрізані світла отримують тінь
        // назад ( xrRenderCommon\Light_DB.cpp shot_cut_restore )
        Lights.shot_cut_restore();
    }

    // Screen Space Shaders: blur and resolve the spot/omni volumetric buffer once all the lights
    // have been accumulated, before the combine reads it.
    // Edited by Ivan Danko, 2026-12-08: the lamps' measurement - a GPU sub-part ends after the blur ( braces added )
    // Змінено (Ivan Danko, 2026-12-08): замір ламп - ділянка GPU закінчується після розмиття ( додано дужки )
    if (RImplementation.o.ssfx_volumetric) {
        Target->phase_ssfx_volumetric_blur();
        r4_gpu_sub_mark("lamp volumetric blur");
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the lights end here
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчуються джерела світла
    r4_frame_parts_mark(R4P_LIGHTS);

    // Postprocess
    {
        PIX_EVENT(DEFER_LIGHT_COMBINE);
        Target->phase_combine();
    }
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the post-process ends here
    // ( phase_combine marks its own parts )
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - тут закінчується
    // постобробка ( phase_combine позначає свої частини сам )
    r4_frame_parts_mark(R4P_POST);

    // Screen Space Shaders. Monolith r4_R_render.cpp:652-653. Puts the grass fade distance back
    // after the shadow passes moved it, and drops the visibility lists those passes kept alive.
    // Skipped for the 3D scope's lens pass, which is untouchable: that pass and the main view
    // share one frame's visibility result, so it may not be dropped between them.
    if (Details && !Device.scopeLensPass)
        Details->details_clear();
    // Written by Ivan Danko, 2026-12-06: the lens view draws its own shadow passes ( its sun cascades, r2_R_sun.cpp;
    // its lamps, r2_R_lights.cpp ), and they move the grass fade distance. Without a reset the main view of the same
    // frame drew its grass only inside that shadow radius ( 14.1 m with ssfx_grass_shadows.y = 0 ): the grass in front
    // vanished while aiming. The lists stay for the main view, as above; only the fade goes back to "no fade", as
    // details_clear does it.
    // Створено (Ivan Danko, 2026-12-06): вид лінзи малює власні проходи тіней ( свої каскади сонця, r2_R_sun.cpp;
    // свої лампи, r2_R_lights.cpp ), і вони зсувають відстань згасання трави. Без скидання основний вид того самого
    // кадру малював траву лише в межах радіуса тіні ( 14,1 м при ssfx_grass_shadows.y = 0 ): трава попереду зникала
    // під час прицілювання. Списки лишаються для основного виду, як вище; лише згасання повертається до "без
    // згасання", як це робить details_clear.
    else if (Details)
        Details->fade_distance = 99999;

    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the view reached its end: its
    // parts count ( the lens view as one part )
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - вид дійшов до кінця: його
    // частини зараховуються ( вид лінзи - як одна частина )
    r4_frame_parts_pass_end();
    if (Device.scopeLensPass)
        m_bScopeLensRendered = true;
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the lens view ends here; what this view cut
    // ( "cpu_frame_stats 1" )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - вид лінзи тут закінчується; що цей
    // вид відкинув ( "cpu_frame_stats 1" )
    CHOM::SetLensView(false);
    vis_cut_view_end(Device.scopeLensPass);
    // Edited by Ivan Danko, 2026-12-03: plan step 3.1 - the view's search parts ( "cpu_frame_stats 1" )
    // Змінено (Ivan Danko, 2026-12-03): крок 3.1 - частини пошуку цього виду ( "cpu_frame_stats 1" )
    r4_vis_view_end(Device.scopeLensPass);
    // Written by Ivan Danko, 2026-12-09: FSR step, stage 2 - after the frame every size is the display size again
    // ( r4_scale.h ), also when this pass had no upscale point
    // Створено (Ivan Danko, 2026-12-09): етап FSR, крок 2 - після кадру кожен розмір знову - розмір виводу
    // ( r4_scale.h ), також коли цей прохід не мав точки апскейлу
    r4_scale_upscale_done();

    VERIFY(0 == mapDistort.size());
}

bool CRender::CaptureScopeLens() {
    if (!Device.scopeLensPass || !Target)
        return false;

    if (!m_bScopeLensRendered)
        return false;
    Target->CaptureScopeLens();
    return true;
}

// Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - the merged particle runs ( "r__ps_merge",
// xrRenderCommon\ParticleEffect.cpp )
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - злиті ряди частинок ( "r__ps_merge",
// xrRenderCommon\ParticleEffect.cpp )
void r4_ps_merge_begin();
void r4_ps_merge_end();

void CRender::render_forward() {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4e - the render waits
    // for the particle worker here, before the transparent pass collects and draws the particles ( his choice
    // 2026-12-05 "late, as the donor": the donor waits in render_forward too, CParticlesAsync::Wait ). The frame's
    // first transparent pass waits ( the 3D scope lens view's or the main view's ); later calls do nothing.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4ґ плану FPS - рендер чекає на
    // потік частинок тут, перш ніж прозорий прохід збирає й малює частинки ( його вибір 2026-12-05 "пізно, як
    // донор": донор теж чекає в render_forward, CParticlesAsync::Wait ). Чекає перший прозорий прохід кадру ( виду
    // лінзи 3D-прицілу або основного виду ); наступні виклики нічого не роблять.
    r4_ps_worker_join();
    VERIFY(0 == mapDistort.size());
    RImplementation.o.distortion = RImplementation.o.distortion_enabled; // enable distorion

    //******* Main render - second order geometry (the one, that doesn't support deffering)
    //.todo: should be done inside "combine" with estimation of of luminance, tone-mapping, etc.
    {
        // level
        r_pmask(false, true); // enable priority "1"
        phase = PHASE_NORMAL;
        Fmatrix visibility_transform = scope_visibility_transform();
        // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the transparent pass ( forward_visible )
        // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - прохід прозорого ( forward_visible )
        vis_forward_pass = true;
        // Written by Ivan Danko, 2026-12-10: FPS plan step 2b part B ( back ) - the particle effects of this walk go into
        // the queue of the particle vertex buffer ( r4_ps_geom_pass, xrRenderCommon\ParticleEffect.cpp )
        // Створено (Ivan Danko, 2026-12-10): крок 2б плану FPS, частина B ( повернута ) - ефекти частинок цього обходу
        // стають у чергу буфера вершин частинок ( r4_ps_geom_pass, xrRenderCommon\ParticleEffect.cpp )
        r4_ps_geom_pass = true;
        // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - the task's lists of the transparent pass come in
        // before its search ( r4_mts_join )
        // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - списки задачі для прозорого проходу приходять
        // перед його пошуком ( r4_mts_join )
        r4_mts_join();
        render_main(visibility_transform, false); //
        // Written by Ivan Danko, 2026-12-10: part B - the walk is over ( r4_ps_geom_pass above )
        // Створено (Ivan Danko, 2026-12-10): частина B - обхід закінчено ( r4_ps_geom_pass вище )
        r4_ps_geom_pass = false;
        vis_forward_pass = false;
        // Written by Ivan Danko, 2026-12-11: step 2.1 "r__mt_search" - the transparent pass's lists counted
        // ( r4_mts_count; "cpu_frame_stats 1" )
        // Створено (Ivan Danko, 2026-12-11): крок 2.1 "r__mt_search" - списки прозорого проходу пораховані
        // ( r4_mts_count; "cpu_frame_stats 1" )
        r4_mts_count();
        //	Igor: we don't want to render old lods on next frame.
        mapLOD.clear();
        // Written by Ivan Danko, 2026-12-11: step 2.3 part 1 ( "r__ps_merge", xrRenderCommon\ParticleEffect.cpp ) - the
        // graph's lists sorted now and the particle vertices filled in their order; the merged runs end after the
        // strict-sorted list ( r4_ps_merge_end below )
        // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 ( "r__ps_merge", xrRenderCommon\ParticleEffect.cpp ) -
        // списки графа відсортовано зараз і вершини частинок заповнено в їхньому порядку; злиті ряди закінчуються
        // після списку строгого сортування ( r4_ps_merge_end нижче )
        r4_ps_merge_begin();
        r_dsgraph_render_graph(1);                     // normal level, secondary priority
        PortalTraverser.fade_render();                 // faded-portals
        // Postprocessing uses the HUD depth/normal buffers and can reintroduce
        // the optic housing over an opaque lens. Draw sorted HUD after it.
        r_dsgraph_render_sorted(!Device.scopeLensActive || Device.scopeLensPass);
        // Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - the merged runs end ( r4_ps_merge_begin above )
        // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - злиті ряди закінчуються ( r4_ps_merge_begin вище )
        r4_ps_merge_end();
        // Monolith r4_R_render.cpp:675 comments the next call out: with SSS on the rain is drawn
        // by phase_combine, before this pass. With SSS off it stays here, where the game has it.
        if (!RImplementation.o.ssfx_core)
            g_pGamePersistent->Environment().RenderLast(); // rain/thunder-bolts
    }

    RImplementation.o.distortion = FALSE; // disable distorion
}
