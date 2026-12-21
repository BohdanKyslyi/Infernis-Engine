#include "stdafx.h"

#include "xrEngine/render.h"
#include "xrEngine/irenderable.h"
#include "xrEngine/igame_persistent.h"
#include "xrEngine/environment.h"
#include "xrEngine/CustomHUD.h"
#if RENDER == R_R4
#include "xrEngine/ssfx_console_vars.h"
// Written by Ivan Danko, 2026-12-06: the new frame system, stage 1 "the measurement by group" - the GPU marks of the
// scene graph's shader groups ( r4_frame_parts.h )
// Створено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 "замір за групами" - мітки GPU груп шейдерів графа
// сцени ( r4_frame_parts.h )
#include "r4_frame_parts.h"
// Written by Ivan Danko, 2026-12-09: culling stage 2b-1 - the lamps' object lists on a task worker ( r4_lamp_lists.h )
// Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання - списки об'єктів ламп на робочому потоці ( r4_lamp_lists.h )
#include "r4_lamp_lists.h"
// Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - the task system ( the sorts on the workers, below )
// Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - система задач ( сортування на робочих потоках, нижче )
#include "xrCore/xrTasks.h"
#endif

#include "FBasicVisual.h"

using namespace R_dsgraph;

extern float r_ssaDISCARD;
extern float r_ssaDONTSORT;
extern float r_ssaHZBvsTEX;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

ICF float calcLOD(float ssa /*fDistSq*/, float R) {
    return std::sqrt(clampr((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.f, 1.f));
}

// NORMAL
IC bool cmp_normal_items(const _NormalItem& N1, const _NormalItem& N2) { return (N1.ssa > N2.ssa); }
#if RENDER == R_R4

// Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" ( xrRender_console.cpp ) - the level graph's draw lists
// ( r_dsgraph_render_graph below ) sorted on the task workers. Monolith MT sorts one flat queue by a 64-bit key of
// 16-bit shader pointer hashes: another order than ours, so only its idea is taken. 0 = the old way. 1 = the plan: at
// the graph's start the main thread sorts the vertex, geometry and pixel shader lists as the walk would
// ( r4_srt_build ); each pixel shader node is a slot, and the workers sort the lists under it ( constant tables,
// states, textures, items ) with the walk's own calls, in its order ( r4_srt_lists ). The walk takes its lists from
// the plan; at a slot it waits only while a worker still sorts it, and sorts a slot no worker took itself
// ( r4_srt_enter ). The same std::sort on the same input gives the same order, equal keys too: the draw order is the
// old one. 2 = the test: the old sorts, compared with the plan ( "order differences" must be 0 ); the draw order is
// the old one. The draw calls stay on the main thread. A graph with fewer than R4_SRT_MIN_ITEMS items to sort goes
// the old way. Each list the walk takes is checked against its map; one that does not match ( must not happen:
// "plan misses" ) ends the plan: the workers finish, the rest of the graph goes the old way ( r4_srt_abort ).
// "cpu_frame_stats 1": the "Sort G" lines ( r4_srt_print, after the step 2.1 lines ).
// Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" ( xrRender_console.cpp ) - списки малювання графа рівня
// ( r_dsgraph_render_graph нижче ) сортуються на робочих потоках задач. Monolith MT сортує одну пласку чергу за
// 64-бітним ключем з 16-бітних хешів вказівників шейдерів: інший порядок, ніж наш, тому взято лише ідею.
// 0 = по-старому. 1 = план: на початку графа основний потік сортує списки вершинних, геометричних і піксельних
// шейдерів так, як це зробив би обхід ( r4_srt_build ); кожен вузол піксельного шейдера - слот, і робочі потоки
// сортують списки під ним ( таблиці констант, стани, текстури, елементи ) власними викликами обходу, в його порядку
// ( r4_srt_lists ). Обхід бере свої списки з плану; на слоті він чекає лише, поки робочий потік ще сортує його, а
// слот, якого не взяв жоден потік, сортує сам ( r4_srt_enter ). Той самий std::sort на тих самих даних дає той самий
// порядок, також для рівних ключів: порядок малювання старий. 2 = тест: старі сортування, звірені з планом
// ( "order differences" мають бути 0 ); порядок малювання старий. Виклики малювання лишаються на основному потоці.
// Граф, у якому менше R4_SRT_MIN_ITEMS елементів для сортування, іде по-старому. Кожен список, який бере обхід,
// звіряється з його картою; список, що не збігся ( не має бути: "plan misses" ), завершує план: робочі потоки
// закінчують, решта графа іде по-старому ( r4_srt_abort ). "cpu_frame_stats 1": рядки "Sort G" ( r4_srt_print,
// після рядків кроку 2.1 ).
extern int ps_r__mt_sort; // xrRender_console.cpp
// the shadow maps being drawn, for the ruler's groups only: r4_R_render.cpp sets 1 = the sun, 2 = the lamps, 3 = the
// rain; a view's deferred pass sets 0 ( r4_srt_begin )
int r4_srt_view = 0;

namespace {
// fewer items to sort: the old way ( KB logs, items a graph: the deferred pass ~4700, a sun cascade ~375 static ones
// and more in a fight, a lamp ~43 )
const u32 R4_SRT_MIN_ITEMS = 512;
const u32 R4_SRT_TASKS = 3; // at most this many workers on one graph
enum { R4_SRT_DEFERRED, R4_SRT_FORWARD, R4_SRT_SUN, R4_SRT_LAMPS, R4_SRT_OTHER, R4_SRT_GROUPS };

// a slot: one pixel shader node of the graph and the sorted lists under it, made by one thread
struct r4_srt_slot {
    std::atomic<u32> state{ 0 }; // 0 = free, 1 = a thread sorts it, 2 = sorted
    void* node = nullptr;        // mapNormalPS::TNode* or mapMatrixPS::TNode*
    const void* cs = nullptr;    // its constant table map ( r4_srt_enter checks the walk's one )
    bool matrix = false;         // a node of the dynamic objects' tree
    bool worker = false;         // a worker sorted it
    u64 ticks = 0;               // its time ( "cpu_frame_stats 1" )
    u32 lists = 0, nodes = 0, items = 0, longest = 0;
    u32 at = 0, at_len = 0, at_item = 0; // the walk's place in it ( the main thread )
    xr_vector<void*> ptr;                // its sorted lists one after another, in the walk's order
    xr_vector<u32> len;                  // their lengths
    xr_vector<void*> sorted;             // its item lists, in the walk's order
    xr_vector<u32> copy_at;              // the test: where the sorted copy of each item list starts
    mapNormalDirect nrm_copy;            // the test: the sorted copies
    mapMatrixDirect mat_copy;
    decltype(R_dsgraph_structure::nrmCS) ncs; // one level's list, the walk's vector types
    decltype(R_dsgraph_structure::nrmStates) nst;
    decltype(R_dsgraph_structure::nrmTextures) ntx, ntx2;
    decltype(R_dsgraph_structure::matCS) mcs;
    decltype(R_dsgraph_structure::matStates) mst;
    decltype(R_dsgraph_structure::matTextures) mtx, mtx2;
};

// the plan of the graph being drawn ( the main thread builds it; its workers read it until r4_srt_end )
struct r4_srt_plan {
    int mode = 0;                  // ps_r__mt_sort at the graph's start: 1 or 2
    bool merge = false;            // r4_ps_merge_active(): mapMatrix_Render does not sort then
    bool measure = false;          // "cpu_frame_stats 1" at the graph's start
    xr_vector<void*> up_ptr;       // the vertex, geometry and pixel shader lists, in the walk's order
    xr_vector<u32> up_len;         // their lengths
    u32 up_at = 0, up_at_len = 0;  // the walk's place in them
    xr_vector<r4_srt_slot*> slots; // made once each ( xr_new ), freed with the plan
    u32 used = 0;                  // the slots of this graph
    u32 cur = 0;                   // the walk's slot + 1 ( 0 = none yet )
    std::atomic<u32> next{ 0 };    // the next slot a worker looks at
    xrTasks::Group group;          // the workers' tasks
    ~r4_srt_plan() {
        for (r4_srt_slot*& s : slots)
            xr_delete(s);
    }
};

// the 5 s window of the "Sort G" lines ( the main thread )
struct r4_srt_window {
    u32 frames = 0, last_frame = u32(-1), diffs = 0, misses = 0;
    u64 pairs = 0; // the main thread's clock pairs
    struct group_t {
        u32 graphs = 0, planned = 0, longest = 0;
        u64 lists = 0, nodes = 0, items = 0, slots = 0, on_workers = 0;
        u64 sort = 0, wait = 0, work = 0, worst = 0; // ticks: main thread sorts, its waits, workers, slowest slot
    } g[R4_SRT_GROUPS];
};

r4_srt_plan r4_srt_p;
r4_srt_plan* r4_srt_cur = nullptr; // the plan while its graph is drawn
u32 r4_srt_depth = 0;              // r_dsgraph_render_graph calls under way ( a nested one goes the old way )
u32 r4_srt_grp = R4_SRT_OTHER;     // the graph's group
bool r4_srt_on = false;            // the ruler measures this graph
r4_srt_window r4_srt_win;

// the plan of the graph being drawn; none in a nested graph
r4_srt_plan* r4_srt_now() { return r4_srt_depth == 1 ? r4_srt_cur : nullptr; }

// the ruler: a sort of the main thread starts ( timed from two elements on )
u64 r4_srt_t0(size_t n) { return r4_srt_on && n > 1 ? frame_part_now() : 0; }

// the ruler: a sort of the main thread is done
void r4_srt_note(u64 t0, size_t n, bool items) {
    if (!r4_srt_on)
        return;
    r4_srt_window::group_t& g = r4_srt_win.g[r4_srt_grp];
    ++g.lists;
    if (items) {
        g.items += n;
        if (n > g.longest)
            g.longest = u32(n);
    } else
        g.nodes += n;
    if (t0) {
        g.sort += frame_part_now() - t0;
        ++r4_srt_win.pairs;
    }
}

// a list of the plan does not match the walk ( must not happen: "plan misses" ): no slot is handed out any more, the
// workers finish, the rest of the graph goes the old way
void r4_srt_abort(r4_srt_plan& p) {
    ++r4_srt_win.misses;
    p.next.store(p.used, std::memory_order_relaxed);
    xrTasks::Wait(p.group);
    r4_srt_cur = nullptr;
}

// the test: the same draw packet
bool r4_srt_same(const _NormalItem& a, const _NormalItem& b) {
    return a.pVisual == b.pVisual && !memcmp(&a.ssa, &b.ssa, sizeof(float));
}
bool r4_srt_same(const _MatrixItem& a, const _MatrixItem& b) {
    return a.pVisual == b.pVisual && a.pObject == b.pObject && !memcmp(&a.ssa, &b.ssa, sizeof(float)) &&
           !memcmp(&a.Matrix, &b.Matrix, sizeof(Fmatrix));
}
mapNormalDirect& r4_srt_copy(r4_srt_slot& s, const mapNormalItems&) { return s.nrm_copy; }
mapMatrixDirect& r4_srt_copy(r4_srt_slot& s, const mapMatrixItems&) { return s.mat_copy; }

// an item list ( mapNormal_Render, mapMatrix_Render ): sorted by the plan ( 1 ), else the old sort ( timed ); the test
// ( 2 ) compares the old sort with the plan's sorted copy
template <class N, class C>
void r4_srt_items(N& items, C cmp) {
    r4_srt_plan* p = r4_srt_now();
    r4_srt_slot* s = p && p->cur ? p->slots[p->cur - 1] : nullptr;
    if (p && (!s || s->at_item >= s->sorted.size() || s->sorted[s->at_item] != static_cast<void*>(&items))) {
        r4_srt_abort(*p);
        p = nullptr;
    }
    if (p && p->mode == 1) {
        ++s->at_item;
        return;
    }
    const u64 t0 = r4_srt_t0(items.size());
    std::sort(items.begin(), items.end(), cmp);
    r4_srt_note(t0, items.size(), true);
    if (!p)
        return;
    const auto& copy = r4_srt_copy(*s, items);
    const u32 at = s->copy_at[s->at_item];
    const u32 end = s->at_item + 1 < s->copy_at.size() ? s->copy_at[s->at_item + 1] : u32(copy.size());
    const u32 n = u32(items.size()), m = end - at, k = n < m ? n : m;
    u32 d = n > m ? n - m : m - n;
    for (u32 i = 0; i < k; ++i)
        if (!r4_srt_same(items[i], copy[at + i]))
            ++d;
    r4_srt_win.diffs += d;
    ++s->at_item;
}
} // namespace
#endif

void __fastcall mapNormal_Render(mapNormalItems& N) {
    // *** DIRECT ***
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - sorted by the plan, or the old sort ( r4_srt_items )
    // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - відсортовано планом, або старе сортування
    // ( r4_srt_items )
    r4_srt_items(N, cmp_normal_items);
#else
    std::sort(N.begin(), N.end(), cmp_normal_items);
#endif
    _NormalItem *I = std::data(N), *E = std::data(N) + std::size(N);
    for (; I != E; I++) {
        _NormalItem& Ni = *I;
        float LOD = calcLOD(Ni.ssa, Ni.pVisual->vis.sphere.R);
#ifdef USE_DX11
        RCache.LOD.set_LOD(LOD);
#endif
        Ni.pVisual->Render(LOD);
    }
}

// Matrix
IC bool cmp_matrix_items(const _MatrixItem& N1, const _MatrixItem& N2) { return (N1.ssa > N2.ssa); }

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-11: the step 2.3 ruler, second build - the particle sprites of one level graph list
// and of the heat haze list ( xrRenderCommon\ParticleEffect.cpp; "cpu_frame_stats 1" only, the main view; nothing
// drawn changes )
// Створено (Ivan Danko, 2026-12-11): друга збірка лінійки кроку 2.3 - спрайти частинок одного списку графа рівня і
// списку марева ( xrRenderCommon\ParticleEffect.cpp; лише "cpu_frame_stats 1", головний вид; намальоване не
// змінюється )
void r4_ps_graph_ruler(mapMatrixItems& N);
void r4_ps_distort_ruler();
// Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - the merged particle runs ( "r__ps_merge", ParticleEffect.cpp )
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - злиті ряди частинок ( "r__ps_merge", ParticleEffect.cpp )
bool r4_ps_merge_active();
bool r4_ps_merge_take(dxRender_Visual* V, u32& offset, u32& count, u32& cull);
void r4_ps_merge_draw(u32 base, u32 end, u32 cull, u32 items);
void r4_ps_merge_zero();
bool r4_ps_zero_now(dxRender_Visual* V);

// Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - mapMatrix_Render with the merged particle runs. The list was
// sorted by r4_ps_merge_begin ( the same sort ). A run = particle sprites one after another in this list with the same
// cull mode whose vertices lie one after another ( r4_ps_merge_take ): one call ( r4_ps_merge_draw ). An effect with no
// particles draws nothing: skipped. Every other item goes as in mapMatrix_Render. A list whose shader has the LOD
// constant goes the old way ( each item sets its own LOD ), and so does an item whose object has a light object
// ( apply_object would change the light of the next items ).
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - mapMatrix_Render зі злитими рядами частинок. Список уже
// відсортував r4_ps_merge_begin ( те саме сортування ). Ряд = спрайти частинок поспіль у цьому списку з тим самим
// режимом відсікання граней, чиї вершини лежать одна за одною ( r4_ps_merge_take ): один виклик ( r4_ps_merge_draw ).
// Ефект без частинок нічого не малює: пропускається. Кожен інший елемент іде як у mapMatrix_Render. Список, чий шейдер
// має константу LOD, іде по-старому ( кожен елемент ставить свій LOD ), як і елемент, чий об'єкт має об'єкт світла
// ( apply_object змінив би світло наступних елементів ).
static void r4_matrix_render_merged(mapMatrixItems& N) {
    r4_ps_graph_ruler(N);
    const bool lod_free = !RCache.LOD.c_LOD;
    u32 base = 0, end = 0, cull = 0, items = 0;
    _MatrixItem *I = std::data(N), *E = std::data(N) + std::size(N);
    for (; I != E; I++) {
        _MatrixItem& Ni = *I;
        u32 offset = 0, count = 0, c = 0;
        if (lod_free && r4_ps_merge_take(Ni.pVisual, offset, count, c) &&
            (!Ni.pObject || !Ni.pObject->renderable_ROS())) {
            if (!count) {
                r4_ps_merge_zero();
                continue;
            }
            if (items && (c != cull || offset != end)) {
                RImplementation.apply_lmaterial();
                r4_ps_merge_draw(base, end, cull, items);
                items = 0;
            }
            if (!items) {
                base = offset;
                end = offset;
                cull = c;
            }
            end += count;
            ++items;
            continue;
        }
        if (items) {
            RImplementation.apply_lmaterial();
            r4_ps_merge_draw(base, end, cull, items);
            items = 0;
        }
        RCache.set_xform_world(Ni.Matrix);
        RImplementation.apply_object(Ni.pObject);
        RImplementation.apply_lmaterial();

        float LOD = calcLOD(Ni.ssa, Ni.pVisual->vis.sphere.R);
        RCache.LOD.set_LOD(LOD);
        Ni.pVisual->Render(LOD);
    }
    if (items) {
        RImplementation.apply_lmaterial();
        r4_ps_merge_draw(base, end, cull, items);
    }
}
#endif

void __fastcall mapMatrix_Render(mapMatrixItems& N) {
    // *** DIRECT ***
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - in the transparent pass r4_ps_merge_begin sorted this list
    // already ( the same sort ) and filled the particle vertices in its order ( r4_matrix_render_merged above )
    // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - у проході прозорого r4_ps_merge_begin уже відсортував
    // цей список ( те саме сортування ) і заповнив вершини частинок у його порядку ( r4_matrix_render_merged вище )
    if (r4_ps_merge_active()) {
        r4_matrix_render_merged(N);
        N.clear();
        return;
    }
#endif
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - sorted by the plan, or the old sort ( r4_srt_items )
    // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - відсортовано планом, або старе сортування
    // ( r4_srt_items )
    r4_srt_items(N, cmp_matrix_items);
#else
    std::sort(N.begin(), N.end(), cmp_matrix_items);
#endif
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: the step 2.3 ruler ( r4_ps_graph_ruler above )
    // Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 ( r4_ps_graph_ruler вище )
    r4_ps_graph_ruler(N);
#endif
    _MatrixItem *I = std::data(N), *E = std::data(N) + std::size(N);
    for (; I != E; I++) {
        _MatrixItem& Ni = *I;
        RCache.set_xform_world(Ni.Matrix);
        RImplementation.apply_object(Ni.pObject);
        RImplementation.apply_lmaterial();

        float LOD = calcLOD(Ni.ssa, Ni.pVisual->vis.sphere.R);
#ifdef USE_DX11
        RCache.LOD.set_LOD(LOD);
#endif
        Ni.pVisual->Render(LOD);
    }
    N.clear();
}

// ALPHA
void __fastcall sorted_L1(mapSorted_Node* N) {
    VERIFY(N);
    dxRender_Visual* V = N->val.pVisual;
    VERIFY(V && V->shader._get());
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - in the transparent pass a particle effect with no particles
    // draws nothing: skipped, unless its object has a light object ( r4_ps_zero_now, ParticleEffect.cpp )
    // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - у проході прозорого ефект частинок без частинок нічого
    // не малює: пропускається, якщо його об'єкт не має об'єкта світла ( r4_ps_zero_now, ParticleEffect.cpp )
    if (r4_ps_zero_now(V) && (!N->val.pObject || !N->val.pObject->renderable_ROS())) {
        r4_ps_merge_zero();
        return;
    }
#endif
    RCache.set_Element(N->val.se);
    RCache.set_xform_world(N->val.Matrix);
    RImplementation.apply_object(N->val.pObject);
    RImplementation.apply_lmaterial();
    V->Render(calcLOD(N->key, V->vis.sphere.R));
}

#if RENDER != R_R4 // the water diagnostic: removed on DX11 only, see r__dsgraph_build.cpp
extern u32 g_mapWaterFrame; // defined in r__dsgraph_build.cpp
#endif

// Screen Space Shaders: water into the reflection buffer. The shader is forced, because this
// pass draws the same geometry the normal water pass does, only into a smaller target.
void __fastcall water_node_ssr(mapSorted_Node* N) {
#ifdef USE_DX11
    // VERIFY() is a no-op in release builds, so guard explicitly
    if (!N || !N->val.pVisual) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            Msg("! water_node_ssr: null visual, N=%p, frame=%u", (void*)N, Device.dwFrame);
        }
        return;
    }
    dxRender_Visual* V = N->val.pVisual;

    RCache.set_Shader(RImplementation.Target->s_ssfx_water_ssr);

    RCache.set_xform_world(N->val.Matrix);
    RImplementation.apply_object(N->val.pObject);
    RImplementation.apply_lmaterial();

    RCache.set_c("cam_pos", RImplementation.Target->Position_previous.x,
                 RImplementation.Target->Position_previous.y,
                 RImplementation.Target->Position_previous.z, 0.0f);

    // Previous matrix data
    RCache.set_c("m_current", RImplementation.Target->Matrix_current);
    RCache.set_c("m_previous", RImplementation.Target->Matrix_previous);

    V->Render(calcLOD(N->key, V->vis.sphere.R));
#endif
}

// Screen Space Shaders: the normal water pass. Falls back to the shader the visual already
// carries when the water module is not installed.
void __fastcall water_node(mapSorted_Node* N) {
    if (!N || !N->val.pVisual) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            Msg("! water_node: null visual, N=%p, frame=%u", (void*)N, Device.dwFrame);
        }
        return;
    }
    dxRender_Visual* V = N->val.pVisual;

#ifdef USE_DX11
    if (RImplementation.o.ssfx_water) {
        RCache.set_Shader(RImplementation.Target->s_ssfx_water);
    }
#endif

    RCache.set_xform_world(N->val.Matrix);
    RImplementation.apply_object(N->val.pObject);
    RImplementation.apply_lmaterial();

    // Wind settings
    float WindDir = g_pGamePersistent->Environment().CurrentEnv->wind_direction;
    float WindVel = g_pGamePersistent->Environment().CurrentEnv->wind_velocity;
#if RENDER == R_R4
    // NOT AS IN MONOLITH: the water gets the same minimum wind as the SSFX trees and grass
    // ("Minimum wind speed", ssfx_wind_trees.w, CEnvironment::OnFrame). This engine's weather
    // wind is 0..100 and mostly 0, the SSFX water expects Anomaly's 0..1000.
    WindVel = std::max(WindVel, ps_ssfx_wind_trees.w * 1000);
#endif
    RCache.set_c("wind_setup", WindDir, WindVel, 0, 0);

    V->Render(calcLOD(N->key, V->vis.sphere.R));
}

IC bool cmp_vs_nrm(mapNormalVS::TNode* N1, mapNormalVS::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}
IC bool cmp_vs_mat(mapMatrixVS::TNode* N1, mapMatrixVS::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}

IC bool cmp_ps_nrm(mapNormalPS::TNode* N1, mapNormalPS::TNode* N2) {
#ifdef USE_DX11
    return (N1->val.mapCS.ssa > N2->val.mapCS.ssa);
#else
    return (N1->val.ssa > N2->val.ssa);
#endif
}
IC bool cmp_ps_mat(mapMatrixPS::TNode* N1, mapMatrixPS::TNode* N2) {
#ifdef USE_DX11
    return (N1->val.mapCS.ssa > N2->val.mapCS.ssa);
#else
    return (N1->val.ssa > N2->val.ssa);
#endif
}

#if defined(USE_DX10) || defined(USE_DX11)
IC bool cmp_gs_nrm(mapNormalGS::TNode* N1, mapNormalGS::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}
IC bool cmp_gs_mat(mapMatrixGS::TNode* N1, mapMatrixGS::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}
#endif //	USE_DX10

IC bool cmp_cs_nrm(mapNormalCS::TNode* N1, mapNormalCS::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}
IC bool cmp_cs_mat(mapMatrixCS::TNode* N1, mapMatrixCS::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}

IC bool cmp_states_nrm(mapNormalStates::TNode* N1, mapNormalStates::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}
IC bool cmp_states_mat(mapMatrixStates::TNode* N1, mapMatrixStates::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}

IC bool cmp_textures_lex2_nrm(mapNormalTextures::TNode* N1, mapNormalTextures::TNode* N2) {
    STextureList* t1 = N1->key;
    STextureList* t2 = N2->key;
    if ((*t1)[0] < (*t2)[0])
        return true;
    if ((*t1)[0] > (*t2)[0])
        return false;
    if ((*t1)[1] < (*t2)[1])
        return true;
    else
        return false;
}
IC bool cmp_textures_lex2_mat(mapMatrixTextures::TNode* N1, mapMatrixTextures::TNode* N2) {
    STextureList* t1 = N1->key;
    STextureList* t2 = N2->key;
    if ((*t1)[0] < (*t2)[0])
        return true;
    if ((*t1)[0] > (*t2)[0])
        return false;
    if ((*t1)[1] < (*t2)[1])
        return true;
    else
        return false;
}
IC bool cmp_textures_lex3_nrm(mapNormalTextures::TNode* N1, mapNormalTextures::TNode* N2) {
    STextureList* t1 = N1->key;
    STextureList* t2 = N2->key;
    if ((*t1)[0] < (*t2)[0])
        return true;
    if ((*t1)[0] > (*t2)[0])
        return false;
    if ((*t1)[1] < (*t2)[1])
        return true;
    if ((*t1)[1] > (*t2)[1])
        return false;
    if ((*t1)[2] < (*t2)[2])
        return true;
    else
        return false;
}
IC bool cmp_textures_lex3_mat(mapMatrixTextures::TNode* N1, mapMatrixTextures::TNode* N2) {
    STextureList* t1 = N1->key;
    STextureList* t2 = N2->key;
    if ((*t1)[0] < (*t2)[0])
        return true;
    if ((*t1)[0] > (*t2)[0])
        return false;
    if ((*t1)[1] < (*t2)[1])
        return true;
    if ((*t1)[1] > (*t2)[1])
        return false;
    if ((*t1)[2] < (*t2)[2])
        return true;
    else
        return false;
}
IC bool cmp_textures_lexN_nrm(mapNormalTextures::TNode* N1, mapNormalTextures::TNode* N2) {
    STextureList* t1 = N1->key;
    STextureList* t2 = N2->key;
    return std::lexicographical_compare(t1->begin(), t1->end(), t2->begin(), t2->end());
}
IC bool cmp_textures_lexN_mat(mapMatrixTextures::TNode* N1, mapMatrixTextures::TNode* N2) {
    STextureList* t1 = N1->key;
    STextureList* t2 = N2->key;
    return std::lexicographical_compare(t1->begin(), t1->end(), t2->begin(), t2->end());
}
IC bool cmp_textures_ssa_nrm(mapNormalTextures::TNode* N1, mapNormalTextures::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}
IC bool cmp_textures_ssa_mat(mapMatrixTextures::TNode* N1, mapMatrixTextures::TNode* N2) {
    return (N1->val.ssa > N2->val.ssa);
}

void sort_tlist_nrm(
    xr_vector<mapNormalTextures::TNode*, render_alloc<mapNormalTextures::TNode*>>& lst,
    xr_vector<mapNormalTextures::TNode*, render_alloc<mapNormalTextures::TNode*>>& temp,
    mapNormalTextures& textures, BOOL bSSA) {
    int amount = textures.begin()->key->size();
    if (bSSA) {
        if (amount <= 1) {
            // Just sort by SSA
            textures.getANY_P(lst);
            std::sort(lst.begin(), lst.end(), cmp_textures_ssa_nrm);
        } else {
            // Split into 2 parts
            mapNormalTextures::TNode* _it = textures.begin();
            mapNormalTextures::TNode* _end = textures.end();
            for (; _it != _end; _it++) {
                if (_it->val.ssa > r_ssaHZBvsTEX)
                    lst.push_back(_it);
                else
                    temp.push_back(_it);
            }

            // 1st - part - SSA, 2nd - lexicographically
            std::sort(lst.begin(), lst.end(), cmp_textures_ssa_nrm);
            if (2 == amount)
                std::sort(temp.begin(), temp.end(), cmp_textures_lex2_nrm);
            else if (3 == amount)
                std::sort(temp.begin(), temp.end(), cmp_textures_lex3_nrm);
            else
                std::sort(temp.begin(), temp.end(), cmp_textures_lexN_nrm);

            // merge lists
            lst.insert(lst.end(), temp.begin(), temp.end());
        }
    } else {
        textures.getANY_P(lst);
        if (2 == amount)
            std::sort(lst.begin(), lst.end(), cmp_textures_lex2_nrm);
        else if (3 == amount)
            std::sort(lst.begin(), lst.end(), cmp_textures_lex3_nrm);
        else
            std::sort(lst.begin(), lst.end(), cmp_textures_lexN_nrm);
    }
}

void sort_tlist_mat(
    xr_vector<mapMatrixTextures::TNode*, render_alloc<mapMatrixTextures::TNode*>>& lst,
    xr_vector<mapMatrixTextures::TNode*, render_alloc<mapMatrixTextures::TNode*>>& temp,
    mapMatrixTextures& textures, BOOL bSSA) {
    int amount = textures.begin()->key->size();
    if (bSSA) {
        if (amount <= 1) {
            // Just sort by SSA
            textures.getANY_P(lst);
            std::sort(lst.begin(), lst.end(), cmp_textures_ssa_mat);
        } else {
            // Split into 2 parts
            mapMatrixTextures::TNode* _it = textures.begin();
            mapMatrixTextures::TNode* _end = textures.end();
            for (; _it != _end; _it++) {
                if (_it->val.ssa > r_ssaHZBvsTEX)
                    lst.push_back(_it);
                else
                    temp.push_back(_it);
            }

            // 1st - part - SSA, 2nd - lexicographically
            std::sort(lst.begin(), lst.end(), cmp_textures_ssa_mat);
            if (2 == amount)
                std::sort(temp.begin(), temp.end(), cmp_textures_lex2_mat);
            else if (3 == amount)
                std::sort(temp.begin(), temp.end(), cmp_textures_lex3_mat);
            else
                std::sort(temp.begin(), temp.end(), cmp_textures_lexN_mat);

            // merge lists
            lst.insert(lst.end(), temp.begin(), temp.end());
        }
    } else {
        textures.getANY_P(lst);
        if (2 == amount)
            std::sort(lst.begin(), lst.end(), cmp_textures_lex2_mat);
        else if (3 == amount)
            std::sort(lst.begin(), lst.end(), cmp_textures_lex3_mat);
        else
            std::sort(lst.begin(), lst.end(), cmp_textures_lexN_mat);
    }
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - the plan ( see above mapNormal_Render ): its lists, its
// slots on the workers, the walk's sorts through it, the ruler's lines
// Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - план ( див. вище mapNormal_Render ): його списки, його
// слоти на робочих потоках, сортування обходу через нього, рядки заміру
namespace {
// a sorted list after the plan's or a slot's lists
template <class V>
void r4_srt_put(xr_vector<void*>& ptr, xr_vector<u32>& len, const V& v) {
    len.push_back(u32(v.size()));
    for (u32 i = 0; i < v.size(); ++i)
        ptr.push_back(v[i]);
}

// the next list of the plan or of a slot into the walk's vector, when it holds the nodes of map ( as many, each one
// in its node array ); false = it does not ( the caller calls r4_srt_abort )
template <class V, class M>
bool r4_srt_take(const xr_vector<void*>& ptr, const xr_vector<u32>& len, u32& at, u32& at_len, V& out, M& map) {
    if (at_len >= len.size())
        return false;
    const u32 n = len[at_len];
    if (n != map.size() || at + n > ptr.size())
        return false;
    const uintptr_t lo = uintptr_t(map.begin()), hi = uintptr_t(map.end());
    for (u32 i = 0; i < n; ++i)
        if (uintptr_t(ptr[at + i]) < lo || uintptr_t(ptr[at + i]) >= hi)
            return false;
    out.resize(n);
    for (u32 i = 0; i < n; ++i)
        out[i] = static_cast<typename V::value_type>(ptr[at + i]);
    at += n;
    ++at_len;
    return true;
}

// the test: the next list of the plan or of a slot against the walk's old sort ( the places that differ )
template <class V>
void r4_srt_check(const xr_vector<void*>& ptr, const xr_vector<u32>& len, u32& at, u32& at_len, const V& out) {
    if (at_len >= len.size() || at + len[at_len] > ptr.size()) {
        ++r4_srt_win.misses;
        return;
    }
    const u32 n = len[at_len++], m = u32(out.size()), k = m < n ? m : n;
    u32 d = m > n ? m - n : n - m;
    for (u32 i = 0; i < k; ++i)
        if (static_cast<void*>(out[i]) != ptr[at + i])
            ++d;
    r4_srt_win.diffs += d;
    at += n;
}

// the lists under one pixel shader node, sorted by the walk's own calls ( r_dsgraph_render_graph below ), in its
// order: the constant tables, for each the states, for each the textures ( sort_tlist_* ), for each the items
template <class PSN, class VC, class VS, class VT, class D, class CC, class CS, class TL, class CI>
void r4_srt_lists(r4_srt_slot& s, PSN* Nps, VC& vc, VS& vs, VT& vt, VT& vt2, D& copy, CC cc, CS cst, TL tl, CI ci,
                  bool test, bool items_sorted) {
    auto& cs = Nps->val.mapCS;
    cs.getANY_P(vc);
    std::sort(vc.begin(), vc.end(), cc);
    r4_srt_put(s.ptr, s.len, vc);
    ++s.lists;
    s.nodes += u32(vc.size());
    for (u32 c = 0; c < vc.size(); ++c) {
        auto& states = vc[c]->val;
        states.getANY_P(vs);
        std::sort(vs.begin(), vs.end(), cst);
        r4_srt_put(s.ptr, s.len, vs);
        ++s.lists;
        s.nodes += u32(vs.size());
        for (u32 t = 0; t < vs.size(); ++t) {
            auto& tex = vs[t]->val;
            vt.clear();
            vt2.clear();
            tl(vt, vt2, tex, TRUE);
            r4_srt_put(s.ptr, s.len, vt);
            ++s.lists;
            s.nodes += u32(vt.size());
            if (!items_sorted)
                continue;
            for (u32 x = 0; x < vt.size(); ++x) {
                auto& items = vt[x]->val;
                const u32 n = u32(items.size());
                ++s.lists;
                s.items += n;
                if (n > s.longest)
                    s.longest = n;
                s.sorted.push_back(&items);
                if (!test) {
                    std::sort(items.begin(), items.end(), ci);
                    continue;
                }
                const u32 at = u32(copy.size());
                s.copy_at.push_back(at);
                copy.insert(copy.end(), items.begin(), items.end());
                std::sort(copy.begin() + at, copy.end(), ci);
            }
        }
    }
}

// a slot's lists, by the thread that took it
void r4_srt_run(const r4_srt_plan& p, r4_srt_slot& s) {
    const u64 t0 = p.measure ? frame_part_now() : 0;
    s.ptr.clear();
    s.len.clear();
    s.sorted.clear();
    s.copy_at.clear();
    s.nrm_copy.clear();
    s.mat_copy.clear();
    s.lists = s.nodes = s.items = s.longest = 0;
    if (s.matrix)
        r4_srt_lists(s, static_cast<mapMatrixPS::TNode*>(s.node), s.mcs, s.mst, s.mtx, s.mtx2, s.mat_copy, cmp_cs_mat,
                     cmp_states_mat, sort_tlist_mat, cmp_matrix_items, p.mode == 2, !p.merge);
    else
        r4_srt_lists(s, static_cast<mapNormalPS::TNode*>(s.node), s.ncs, s.nst, s.ntx, s.ntx2, s.nrm_copy, cmp_cs_nrm,
                     cmp_states_nrm, sort_tlist_nrm, cmp_normal_items, p.mode == 2, true);
    s.ticks = t0 ? frame_part_now() - t0 : 0;
}

// a worker's task: the free slots in the walk's order, until none is left
void r4_srt_task() {
    r4_srt_plan& p = r4_srt_p;
    for (;;) {
        const u32 i = p.next.fetch_add(1, std::memory_order_relaxed);
        if (i >= p.used)
            return;
        r4_srt_slot& s = *p.slots[i];
        u32 expect = 0;
        if (!s.state.compare_exchange_strong(expect, 1, std::memory_order_acq_rel))
            continue;
        s.worker = true;
        r4_srt_run(p, s);
        s.state.store(2, std::memory_order_release);
    }
}

// the walk comes to the pixel shader node whose constant table map is cs: its slot, sorted by a worker, or sorted
// here now; nullptr = the plan does not match the walk ( r4_srt_abort is done )
r4_srt_slot* r4_srt_enter(r4_srt_plan& p, const void* cs) {
    if (p.cur >= p.used || p.slots[p.cur]->cs != cs) {
        r4_srt_abort(p);
        return nullptr;
    }
    r4_srt_slot& s = *p.slots[p.cur++];
    u32 seen = 0;
    if (s.state.compare_exchange_strong(seen, 1, std::memory_order_acq_rel)) {
        r4_srt_run(p, s);
        s.state.store(2, std::memory_order_relaxed);
    } else if (seen != 2) {
        const u64 t0 = p.measure ? frame_part_now() : 0;
        for (u32 spin = 0; s.state.load(std::memory_order_acquire) != 2; ++spin) {
            if (spin < 1024)
                YieldProcessor();
            else
                SwitchToThread();
        }
        if (t0) {
            r4_srt_win.g[r4_srt_grp].wait += frame_part_now() - t0;
            ++r4_srt_win.pairs;
        }
    }
    s.at = s.at_len = s.at_item = 0;
    return &s;
}

// a vertex, geometry or pixel shader list of the walk: from the plan ( 1 ), else the old sort ( timed; the test ( 2 )
// compares it with the plan )
template <class V, class M, class C>
void r4_srt_up(V& out, M& map, C cmp) {
    r4_srt_plan* p = r4_srt_now();
    if (p && p->mode == 1) {
        if (r4_srt_take(p->up_ptr, p->up_len, p->up_at, p->up_at_len, out, map))
            return;
        r4_srt_abort(*p);
        p = nullptr;
    }
    const u64 t0 = r4_srt_t0(map.size());
    map.getANY_P(out);
    std::sort(out.begin(), out.end(), cmp);
    r4_srt_note(t0, out.size(), false);
    if (p && p->mode == 2)
        r4_srt_check(p->up_ptr, p->up_len, p->up_at, p->up_at_len, out);
}

// a constant table list ( enter: the walk comes to the next slot ) or a states list of the walk: from the slot ( 1 ),
// else the old sort ( timed; the test ( 2 ) compares it with the slot )
template <class V, class M, class C>
void r4_srt_low(V& out, M& map, C cmp, bool enter) {
    r4_srt_plan* p = r4_srt_now();
    r4_srt_slot* s = nullptr;
    if (p) {
        if (enter)
            s = r4_srt_enter(*p, &map);
        else if (p->cur)
            s = p->slots[p->cur - 1];
        else
            r4_srt_abort(*p);
        if (!s)
            p = nullptr;
    }
    if (p && p->mode == 1) {
        if (r4_srt_take(s->ptr, s->len, s->at, s->at_len, out, map))
            return;
        r4_srt_abort(*p);
        p = nullptr;
    }
    const u64 t0 = r4_srt_t0(map.size());
    map.getANY_P(out);
    std::sort(out.begin(), out.end(), cmp);
    r4_srt_note(t0, out.size(), false);
    if (p && p->mode == 2)
        r4_srt_check(s->ptr, s->len, s->at, s->at_len, out);
}

// a texture list of the walk ( sort_tlist_nrm, sort_tlist_mat ): from the slot ( 1 ), else the old sort ( timed; the
// test ( 2 ) compares it with the slot )
template <class V, class M, class F>
void r4_srt_tex(V& lst, V& temp, M& tex, F fn) {
    r4_srt_plan* p = r4_srt_now();
    r4_srt_slot* s = p && p->cur ? p->slots[p->cur - 1] : nullptr;
    if (p && !s) {
        r4_srt_abort(*p);
        p = nullptr;
    }
    if (p && p->mode == 1) {
        if (r4_srt_take(s->ptr, s->len, s->at, s->at_len, lst, tex))
            return;
        r4_srt_abort(*p);
        p = nullptr;
    }
    const u64 t0 = r4_srt_t0(tex.size());
    fn(lst, temp, tex, TRUE);
    r4_srt_note(t0, lst.size(), false);
    if (p && p->mode == 2)
        r4_srt_check(s->ptr, s->len, s->at, s->at_len, lst);
}

// the plan's lists of one pass's tree, sorted by the walk's own calls in its order, and a slot for each pixel shader
// node
template <class VSM, class V0, class V1, class V2, class C0, class C1, class C2>
void r4_srt_build(r4_srt_plan& p, VSM& vs, V0& v0, V1& v1, V2& v2, C0 c0, C1 c1, C2 c2, bool matrix) {
    vs.getANY_P(v0);
    std::sort(v0.begin(), v0.end(), c0);
    r4_srt_put(p.up_ptr, p.up_len, v0);
    for (u32 a = 0; a < v0.size(); ++a) {
        auto& gs = v0[a]->val;
        gs.getANY_P(v1);
        std::sort(v1.begin(), v1.end(), c1);
        r4_srt_put(p.up_ptr, p.up_len, v1);
        for (u32 b = 0; b < v1.size(); ++b) {
            auto& ps = v1[b]->val;
            ps.getANY_P(v2);
            std::sort(v2.begin(), v2.end(), c2);
            r4_srt_put(p.up_ptr, p.up_len, v2);
            for (u32 c = 0; c < v2.size(); ++c) {
                if (p.used == p.slots.size())
                    p.slots.push_back(xr_new<r4_srt_slot>());
                r4_srt_slot& s = *p.slots[p.used++];
                s.state.store(0, std::memory_order_relaxed);
                s.node = v2[c];
                s.cs = &v2[c]->val.mapCS;
                s.matrix = matrix;
                s.worker = false;
                s.ticks = 0;
            }
        }
    }
}

// the items the trees of one priority hold, counted up to limit ( the lists as they lie, nothing sorted )
template <class VSM>
u32 r4_srt_count(VSM (&passes)[SHADER_PASSES_MAX], u32 n, u32 limit) {
    for (u32 pass = 0; pass < SHADER_PASSES_MAX; ++pass)
        for (auto* a = passes[pass].begin(); a != passes[pass].end(); ++a)
            for (auto* b = a->val.begin(); b != a->val.end(); ++b)
                for (auto* c = b->val.begin(); c != b->val.end(); ++c)
                    for (auto* d = c->val.mapCS.begin(); d != c->val.mapCS.end(); ++d)
                        for (auto* e = d->val.begin(); e != d->val.end(); ++e)
                            for (auto* f = e->val.begin(); f != e->val.end(); ++f) {
                                n += u32(f->val.size());
                                if (n >= limit)
                                    return n;
                            }
    return n;
}

// the start of r_dsgraph_render_graph: the ruler's group; the plan when the graph has enough items to sort, its
// tasks handed out ( the count, the plan and the hand-out are the main thread's "sorts" )
void r4_srt_begin(R_dsgraph_structure& g, u32 prio, bool clear) {
    if (r4_srt_depth++)
        return;
    r4_srt_on = ps_cpu_frame_stats != 0;
    if (g.phase == CRender::PHASE_NORMAL) {
        r4_srt_grp = prio ? R4_SRT_FORWARD : R4_SRT_DEFERRED;
        if (!prio)
            r4_srt_view = 0;
    } else if (g.phase == CRender::PHASE_SMAP)
        r4_srt_grp = r4_srt_view == 1 ? R4_SRT_SUN : r4_srt_view == 2 ? R4_SRT_LAMPS : R4_SRT_OTHER;
    else
        r4_srt_grp = R4_SRT_OTHER;
    r4_srt_window& w = r4_srt_win;
    if (r4_srt_on) {
        if (w.last_frame != Device.dwFrame) {
            w.last_frame = Device.dwFrame;
            ++w.frames;
        }
        ++w.g[r4_srt_grp].graphs;
    }
    if (!ps_r__mt_sort || !clear || xrTasks::Slots() < 2)
        return;
    const u64 t0 = r4_srt_on ? frame_part_now() : 0;
    const bool merge = r4_ps_merge_active();
    u32 n = r4_srt_count(g.mapNormalPasses[prio], 0, R4_SRT_MIN_ITEMS);
    if (!merge && n < R4_SRT_MIN_ITEMS)
        n = r4_srt_count(g.mapMatrixPasses[prio], n, R4_SRT_MIN_ITEMS);
    if (n >= R4_SRT_MIN_ITEMS) {
        r4_srt_plan& p = r4_srt_p;
        p.mode = ps_r__mt_sort;
        p.merge = merge;
        p.measure = r4_srt_on;
        p.up_ptr.clear();
        p.up_len.clear();
        p.up_at = p.up_at_len = p.used = p.cur = 0;
        for (u32 pass = 0; pass < SHADER_PASSES_MAX; ++pass)
            r4_srt_build(p, g.mapNormalPasses[prio][pass], g.nrmVS, g.nrmGS, g.nrmPS, cmp_vs_nrm, cmp_gs_nrm,
                         cmp_ps_nrm, false);
        for (u32 pass = 0; pass < SHADER_PASSES_MAX; ++pass)
            r4_srt_build(p, g.mapMatrixPasses[prio][pass], g.matVS, g.matGS, g.matPS, cmp_vs_mat, cmp_gs_mat,
                         cmp_ps_mat, true);
        g.nrmVS.clear();
        g.nrmGS.clear();
        g.nrmPS.clear();
        g.matVS.clear();
        g.matGS.clear();
        g.matPS.clear();
        p.next.store(0, std::memory_order_relaxed);
        u32 tasks = p.used > 1 ? p.used - 1 : 0;
        if (tasks > R4_SRT_TASKS)
            tasks = R4_SRT_TASKS;
        if (tasks > xrTasks::ActiveWorkers())
            tasks = xrTasks::ActiveWorkers();
        for (u32 i = 0; i < tasks; ++i)
            xrTasks::Run(p.group, &r4_srt_task);
        r4_srt_cur = &p;
        if (t0)
            ++w.g[r4_srt_grp].planned;
    }
    if (t0) {
        w.g[r4_srt_grp].sort += frame_part_now() - t0;
        ++w.pairs;
    }
}

// the end of r_dsgraph_render_graph: the plan's tasks are done, the walk took all of it ( else a plan miss ); its
// numbers into the ruler
void r4_srt_end() {
    if (--r4_srt_depth)
        return;
    r4_srt_plan* p = r4_srt_cur;
    r4_srt_cur = nullptr;
    r4_srt_on = false;
    if (!p)
        return;
    const u64 t0 = p->measure ? frame_part_now() : 0;
    xrTasks::Wait(p->group);
    bool whole = p->cur == p->used && p->up_at_len == u32(p->up_len.size());
    for (u32 i = 0; whole && i < p->used; ++i) {
        const r4_srt_slot& s = *p->slots[i];
        whole = s.at_len == u32(s.len.size()) && s.at_item == u32(s.sorted.size());
    }
    if (!whole)
        ++r4_srt_win.misses;
    if (!t0)
        return;
    r4_srt_window::group_t& g = r4_srt_win.g[r4_srt_grp];
    g.wait += frame_part_now() - t0;
    ++r4_srt_win.pairs;
    if (p->mode == 1) {
        g.lists += p->up_len.size();
        g.nodes += p->up_ptr.size();
    }
    for (u32 i = 0; i < p->used; ++i) {
        const r4_srt_slot& s = *p->slots[i];
        ++g.slots;
        if (s.ticks > g.worst)
            g.worst = s.ticks;
        if (s.worker) {
            ++g.on_workers;
            g.work += s.ticks;
        } else {
            g.sort += s.ticks;
            ++r4_srt_win.pairs;
        }
        if (p->mode != 1)
            continue;
        g.lists += s.lists;
        g.nodes += s.nodes;
        g.items += s.items;
        if (s.longest > g.longest)
            g.longest = s.longest;
    }
}
} // namespace

// the "Sort G" lines ( r4_vis_view_end, r4_R_render.cpp: every 5 s with "cpu_frame_stats 1" ), then a new window
void r4_srt_print() {
    r4_srt_window& w = r4_srt_win;
    if (!w.frames) {
        w = r4_srt_window();
        return;
    }
    const u64 read_start = frame_part_now();
    for (int i = 0; i < 1000; ++i)
        frame_part_now();
    const double ms = 1000.0 / double(CPU::qpc_freq), f = double(w.frames);
    const double read_ms = double(frame_part_now() - read_start) * ms / 1001.0; // one clock read
    Msg("* Sort G ( stage G, the level graph's sorts ): r__mt_sort %d, %u task slots, the plan from %u items, up to %u "
        "workers a graph | the main thread's clock pairs %.0f a frame ( a read %.0f ns: one read of each pair, ~%.3f "
        "ms a frame, is inside the times below ) | order differences %u ( r__mt_sort 2: must be 0 ), plan misses %u "
        "( must be 0 )",
        ps_r__mt_sort, xrTasks::Slots(), R4_SRT_MIN_ITEMS, R4_SRT_TASKS, double(w.pairs) / f, read_ms * 1e6,
        double(w.pairs) * read_ms / f, w.diffs, w.misses);
    static const char* const names[R4_SRT_GROUPS] = { "deferred", "transparent", "sun", "lamps", "other" };
    for (u32 i = 0; i < R4_SRT_GROUPS; ++i) {
        const r4_srt_window::group_t& g = w.g[i];
        if (!g.graphs)
            continue;
        Msg("* Sort G, %s [a frame]: graphs %.1f ( with the plan %.1f ) | lists %.1f: nodes %.1f, items %.1f, the "
            "longest item list %u | main thread ms: sorts %.3f, waits %.3f | slots %.1f, %.1f of them on the workers: "
            "their sorts %.3f ms, the slowest slot %.3f ms",
            names[i], g.graphs / f, g.planned / f, g.lists / f, g.nodes / f, g.items / f, g.longest, g.sort * ms / f,
            g.wait * ms / f, g.slots / f, g.on_workers / f, g.work * ms / f, g.worst * ms);
    }
    w = r4_srt_window();
}

// "cpu_frame_stats 0": a new window ( r4_vis_view_end )
void r4_srt_reset() { r4_srt_win = r4_srt_window(); }

#endif
void R_dsgraph_structure::r_dsgraph_render_graph(u32 _priority, bool _clear) {

    // PIX_EVENT(r_dsgraph_render_graph);
    Device.Statistic->RenderDUMP.Begin();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - the ruler's group and the plan of this graph
    // ( r4_srt_begin above, r4_srt_end at the end )
    // Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - група заміру і план цього графа ( r4_srt_begin вище,
    // r4_srt_end у кінці )
    r4_srt_begin(*this, _priority, _clear);
#endif

    // **************************************************** NORMAL
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    {
        RCache.set_xform_world(Fidentity);

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass) {
            // mapNormalVS&	vs				= mapNormal	[_priority];
            mapNormalVS& vs = mapNormalPasses[_priority][iPass];
#if RENDER == R_R4
            // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_up )
            // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_up )
            r4_srt_up(nrmVS, vs, cmp_vs_nrm);
#else
            vs.getANY_P(nrmVS);
            std::sort(nrmVS.begin(), nrmVS.end(), cmp_vs_nrm);
#endif
            for (u32 vs_id = 0; vs_id < nrmVS.size(); vs_id++) {
                mapNormalVS::TNode* Nvs = nrmVS[vs_id];
                RCache.set_VS(Nvs->key);

#if defined(USE_DX10) || defined(USE_DX11)
                //	GS setup
                mapNormalGS& gs = Nvs->val;
                gs.ssa = 0;

#if RENDER == R_R4
                // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_up )
                // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_up )
                r4_srt_up(nrmGS, gs, cmp_gs_nrm);
#else
                gs.getANY_P(nrmGS);
                std::sort(nrmGS.begin(), nrmGS.end(), cmp_gs_nrm);
#endif
                for (u32 gs_id = 0; gs_id < nrmGS.size(); gs_id++) {
                    mapNormalGS::TNode* Ngs = nrmGS[gs_id];
                    RCache.set_GS(Ngs->key);

                    mapNormalPS& ps = Ngs->val;
                    ps.ssa = 0;
#else  //	USE_DX10
                mapNormalPS& ps = Nvs->val;
                ps.ssa = 0;
#endif //	USE_DX10

#if RENDER == R_R4
                    // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_up )
                    // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_up )
                    r4_srt_up(nrmPS, ps, cmp_ps_nrm);
#else
                    ps.getANY_P(nrmPS);
                    std::sort(nrmPS.begin(), nrmPS.end(), cmp_ps_nrm);
#endif
                    for (u32 ps_id = 0; ps_id < nrmPS.size(); ps_id++) {
                        mapNormalPS::TNode* Nps = nrmPS[ps_id];
                        RCache.set_PS(Nps->key);
#ifdef USE_DX11
                        mapNormalCS& cs = Nps->val.mapCS;
                        cs.ssa = 0;
                        RCache.set_HS(Nps->val.hs);
                        RCache.set_DS(Nps->val.ds);
#else
                    mapNormalCS& cs = Nps->val;
                    cs.ssa = 0;
#endif
#if RENDER == R_R4
                        // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_low )
                        // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_low )
                        r4_srt_low(nrmCS, cs, cmp_cs_nrm, true);
#else
                        cs.getANY_P(nrmCS);
                        std::sort(nrmCS.begin(), nrmCS.end(), cmp_cs_nrm);
#endif
                        for (u32 cs_id = 0; cs_id < nrmCS.size(); cs_id++) {
                            mapNormalCS::TNode* Ncs = nrmCS[cs_id];
                            RCache.set_Constants(Ncs->key);

                            mapNormalStates& states = Ncs->val;
                            states.ssa = 0;
#if RENDER == R_R4
                            // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_low )
                            // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_low )
                            r4_srt_low(nrmStates, states, cmp_states_nrm, false);
#else
                            states.getANY_P(nrmStates);
                            std::sort(nrmStates.begin(), nrmStates.end(), cmp_states_nrm);
#endif
                            for (u32 state_id = 0; state_id < nrmStates.size(); state_id++) {
                                mapNormalStates::TNode* Nstate = nrmStates[state_id];
                                RCache.set_States(Nstate->key);

                                mapNormalTextures& tex = Nstate->val;
                                tex.ssa = 0;
#if RENDER == R_R4
                                // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_tex )
                                // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_tex )
                                r4_srt_tex(nrmTextures, nrmTexturesTemp, tex, sort_tlist_nrm);
#else
                                sort_tlist_nrm(nrmTextures, nrmTexturesTemp, tex, true);
#endif
                                for (u32 tex_id = 0; tex_id < nrmTextures.size(); tex_id++) {
                                    mapNormalTextures::TNode* Ntex = nrmTextures[tex_id];
                                    RCache.set_Textures(Ntex->key);
                                    RImplementation.apply_lmaterial();

                                    mapNormalItems& items = Ntex->val;
                                    items.ssa = 0;
                                    mapNormal_Render(items);
                                    if (_clear)
                                        items.clear();
                                }
                                nrmTextures.clear();
                                nrmTexturesTemp.clear();
                                if (_clear)
                                    tex.clear();
                            }
                            nrmStates.clear();
                            if (_clear)
                                states.clear();
                        }
                        nrmCS.clear();
                        if (_clear)
                            cs.clear();
#if RENDER == R_R4
                        // Written by Ivan Danko, 2026-12-06: the new frame system, stage 1 - this pixel shader group of
                        // the static meshes ends here ( r4_frame_parts.h; measured only while r4_gpu_groups is on )
                        // Створено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується ця група
                        // піксельного шейдера статичних мешів ( r4_frame_parts.h; заміряється лише, поки r4_gpu_groups
                        // увімкнено )
                        r4_gpu_group_mark(Nvs->key, Nps->key, false);
#endif
                    }
                    nrmPS.clear();
                    if (_clear)
                        ps.clear();
#if defined(USE_DX10) || defined(USE_DX11)
                }
                nrmGS.clear();
                if (_clear)
                    gs.clear();
#endif //	USE_DX10
            }
            nrmVS.clear();
            if (_clear)
                vs.clear();
        }
    }

    // **************************************************** MATRIX
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    // Render several passes
    for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass) {
        // mapMatrixVS&	vs				= mapMatrix	[_priority];
        mapMatrixVS& vs = mapMatrixPasses[_priority][iPass];
#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_up )
        // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_up )
        r4_srt_up(matVS, vs, cmp_vs_mat);
#else
        vs.getANY_P(matVS);
        std::sort(matVS.begin(), matVS.end(), cmp_vs_mat);
#endif
        for (u32 vs_id = 0; vs_id < matVS.size(); vs_id++) {
            mapMatrixVS::TNode* Nvs = matVS[vs_id];
            RCache.set_VS(Nvs->key);

#if defined(USE_DX10) || defined(USE_DX11)
            mapMatrixGS& gs = Nvs->val;
            gs.ssa = 0;

#if RENDER == R_R4
            // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_up )
            // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_up )
            r4_srt_up(matGS, gs, cmp_gs_mat);
#else
            gs.getANY_P(matGS);
            std::sort(matGS.begin(), matGS.end(), cmp_gs_mat);
#endif
            for (u32 gs_id = 0; gs_id < matGS.size(); gs_id++) {
                mapMatrixGS::TNode* Ngs = matGS[gs_id];
                RCache.set_GS(Ngs->key);

                mapMatrixPS& ps = Ngs->val;
                ps.ssa = 0;
#else  //	USE_DX10
            mapMatrixPS& ps = Nvs->val;
            ps.ssa = 0;
#endif //	USE_DX10

#if RENDER == R_R4
                // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_up )
                // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_up )
                r4_srt_up(matPS, ps, cmp_ps_mat);
#else
                ps.getANY_P(matPS);
                std::sort(matPS.begin(), matPS.end(), cmp_ps_mat);
#endif
                for (u32 ps_id = 0; ps_id < matPS.size(); ps_id++) {
                    mapMatrixPS::TNode* Nps = matPS[ps_id];
                    RCache.set_PS(Nps->key);

#ifdef USE_DX11
                    mapMatrixCS& cs = Nps->val.mapCS;
                    cs.ssa = 0;
                    RCache.set_HS(Nps->val.hs);
                    RCache.set_DS(Nps->val.ds);
#else
                mapMatrixCS& cs = Nps->val;
                cs.ssa = 0;
#endif
#if RENDER == R_R4
                    // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_low )
                    // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_low )
                    r4_srt_low(matCS, cs, cmp_cs_mat, true);
#else
                    cs.getANY_P(matCS);
                    std::sort(matCS.begin(), matCS.end(), cmp_cs_mat);
#endif
                    for (u32 cs_id = 0; cs_id < matCS.size(); cs_id++) {
                        mapMatrixCS::TNode* Ncs = matCS[cs_id];
                        RCache.set_Constants(Ncs->key);

                        mapMatrixStates& states = Ncs->val;
                        states.ssa = 0;
#if RENDER == R_R4
                        // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_low )
                        // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_low )
                        r4_srt_low(matStates, states, cmp_states_mat, false);
#else
                        states.getANY_P(matStates);
                        std::sort(matStates.begin(), matStates.end(), cmp_states_mat);
#endif
                        for (u32 state_id = 0; state_id < matStates.size(); state_id++) {
                            mapMatrixStates::TNode* Nstate = matStates[state_id];
                            RCache.set_States(Nstate->key);

                            mapMatrixTextures& tex = Nstate->val;
                            tex.ssa = 0;
#if RENDER == R_R4
                            // Edited by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - via the plan ( r4_srt_tex )
                            // Змінено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - через план ( r4_srt_tex )
                            r4_srt_tex(matTextures, matTexturesTemp, tex, sort_tlist_mat);
#else
                            sort_tlist_mat(matTextures, matTexturesTemp, tex, true);
#endif
                            for (u32 tex_id = 0; tex_id < matTextures.size(); tex_id++) {
                                mapMatrixTextures::TNode* Ntex = matTextures[tex_id];
                                RCache.set_Textures(Ntex->key);
                                RImplementation.apply_lmaterial();

                                mapMatrixItems& items = Ntex->val;
                                items.ssa = 0;
                                mapMatrix_Render(items);
                            }
                            matTextures.clear();
                            matTexturesTemp.clear();
                            if (_clear)
                                tex.clear();
                        }
                        matStates.clear();
                        if (_clear)
                            states.clear();
                    }
                    matCS.clear();
                    if (_clear)
                        cs.clear();
#if RENDER == R_R4
                    // Written by Ivan Danko, 2026-12-06: the new frame system, stage 1 - this pixel shader group of the
                    // dynamic objects ends here ( r4_frame_parts.h; measured only while r4_gpu_groups is on )
                    // Створено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 - тут закінчується ця група
                    // піксельного шейдера динамічних об'єктів ( r4_frame_parts.h; заміряється лише, поки
                    // r4_gpu_groups увімкнено )
                    r4_gpu_group_mark(Nvs->key, Nps->key, true);
#endif
                }
                matPS.clear();
                if (_clear)
                    ps.clear();
#if defined(USE_DX10) || defined(USE_DX11)
            }
            matGS.clear();
            if (_clear)
                gs.clear();
#endif //	USE_DX10
        }
        matVS.clear();
        if (_clear)
            vs.clear();
    }

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-15: stage G "r__mt_sort" - the plan's tasks are done, its numbers go to the ruler
    // ( r4_srt_end above )
    // Створено (Ivan Danko, 2026-12-15): етап G "r__mt_sort" - задачі плану завершені, його числа йдуть у замір
    // ( r4_srt_end вище )
    r4_srt_end();
#endif
    Device.Statistic->RenderDUMP.End();
}

//////////////////////////////////////////////////////////////////////////
// HUD render
void R_dsgraph_structure::r_dsgraph_render_hud() {
    extern ENGINE_API float psHUD_FOV;

    // PIX_EVENT(r_dsgraph_render_hud);

    // Change projection
    Fmatrix Pold = Device.mProject;
    Fmatrix FTold = Device.mFullTransform;
    Device.mProject.build_projection(deg2rad(psHUD_FOV * Device.fFOV /* *Device.fASPECT*/),
                                     Device.fASPECT, IE_VIEWPORT_NEAR,
                                     g_pGamePersistent->Environment().CurrentEnv->far_plane);

    Device.mFullTransform.mul(Device.mProject, Device.mView);
    RCache.set_xform_project(Device.mProject);

    // SSFX motion vectors: previous frame HUD projection
    Fmatrix Pold_prev = Device.mProject_prev;
    RCache.set_xform_project_prev(Device.mProject);

    // Rendering
    rmNear();
    mapHUD.traverseLR(sorted_L1);
    mapHUD.clear();

#if RENDER == R_R1
    if (g_hud && g_hud->RenderActiveItemUIQuery())
        r_dsgraph_render_hud_ui(); // hud ui
#endif
    /*
    if(g_hud && g_hud->RenderActiveItemUIQuery())
    {
#if	RENDER!=R_R1
            // Targets, use accumulator for temporary storage
            const ref_rt	rt_null;
            //	Reset all rt.
            //RCache.set_RT(0,	0);
            RCache.set_RT(0,	1);
            RCache.set_RT(0,	2);
            //if (RImplementation.o.albedo_wo)
RCache.set_RT(RImplementation.Target->rt_Accumulator->pRT,	0);
            //else
RCache.set_RT(RImplementation.Target->rt_Color->pRT,	0); if (RImplementation.o.albedo_wo)
RImplementation.Target->u_setrt		(RImplementation.Target->rt_Accumulator,
rt_null,	rt_null,	HW.pBaseZB); else
RImplementation.Target->u_setrt		(RImplementation.Target->rt_Color,
rt_null,	rt_null,	HW.pBaseZB);
            //	View port is reset in DX9 when you change rt
            rmNear						();
#endif
            g_hud->RenderActiveItemUI	();

#if	RENDER!=R_R1
            //RCache.set_RT(0,	0);
            // Targets, use accumulator for temporary storage
            if (RImplementation.o.albedo_wo)	RImplementation.Target->u_setrt
(RImplementation.Target->rt_Position,	RImplementation.Target->rt_Normal,
RImplementation.Target->rt_Accumulator,	HW.pBaseZB); else
RImplementation.Target->u_setrt		(RImplementation.Target->rt_Position,
RImplementation.Target->rt_Normal,	RImplementation.Target->rt_Color,		HW.pBaseZB);
#endif
    }
    */

    rmNormal();

    // Restore projection
    Device.mProject = Pold;
    Device.mFullTransform = FTold;
    RCache.set_xform_project(Device.mProject);

    // Restore previous frame projection
    RCache.set_xform_project_prev(Pold_prev);
}

void R_dsgraph_structure::r_dsgraph_render_hud_ui() {
    VERIFY(g_hud && g_hud->RenderActiveItemUIQuery());

    extern ENGINE_API float psHUD_FOV;

    // Change projection
    Fmatrix Pold = Device.mProject;
    Fmatrix FTold = Device.mFullTransform;
    Device.mProject.build_projection(deg2rad(psHUD_FOV * Device.fFOV /* *Device.fASPECT*/),
                                     Device.fASPECT, IE_VIEWPORT_NEAR,
                                     g_pGamePersistent->Environment().CurrentEnv->far_plane);

    Device.mFullTransform.mul(Device.mProject, Device.mView);
    RCache.set_xform_project(Device.mProject);

#if RENDER != R_R1
    // Targets, use accumulator for temporary storage
    const ref_rt rt_null;
    RCache.set_RT(0, 1);
    RCache.set_RT(0, 2);
#if (RENDER == R_R3) || (RENDER == R_R4)
    if (!RImplementation.o.dx10_msaa) {
        if (RImplementation.o.albedo_wo)
            RImplementation.Target->u_setrt(RImplementation.Target->rt_Accumulator, rt_null,
                                            rt_null, HW.pBaseZB);
        else
            RImplementation.Target->u_setrt(RImplementation.Target->rt_Color, rt_null, rt_null,
                                            HW.pBaseZB);
    } else {
        if (RImplementation.o.albedo_wo)
            RImplementation.Target->u_setrt(RImplementation.Target->rt_Accumulator, rt_null,
                                            rt_null, RImplementation.Target->rt_MSAADepth->pZRT);
        else
            RImplementation.Target->u_setrt(RImplementation.Target->rt_Color, rt_null, rt_null,
                                            RImplementation.Target->rt_MSAADepth->pZRT);
    }
#else  // (RENDER==R_R3) || (RENDER==R_R4)
    if (RImplementation.o.albedo_wo)
        RImplementation.Target->u_setrt(RImplementation.Target->rt_Accumulator, rt_null, rt_null,
                                        HW.pBaseZB);
    else
        RImplementation.Target->u_setrt(RImplementation.Target->rt_Color, rt_null, rt_null,
                                        HW.pBaseZB);
#endif // (RENDER==R_R3) || (RENDER==R_R4)
#endif // RENDER!=R_R1

    rmNear();
    g_hud->RenderActiveItemUI();
    rmNormal();

    // Restore projection
    Device.mProject = Pold;
    Device.mFullTransform = FTold;
    RCache.set_xform_project(Device.mProject);
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-11: step 2.3 ruler - the particle effects of the strict-sorted list
// ( xrRenderCommon\ParticleEffect.cpp; "cpu_frame_stats 1" only, the main view; nothing drawn changes )
// Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 - ефекти частинок списку строгого сортування
// ( xrRenderCommon\ParticleEffect.cpp; лише "cpu_frame_stats 1", головний вид; намальоване не змінюється )
void r4_ps_sorted_ruler();
#endif

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_sorted(bool renderHUD) {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: step 2.3 ruler ( r4_ps_sorted_ruler above )
    // Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 ( r4_ps_sorted_ruler вище )
    r4_ps_sorted_ruler();
#endif
    // Sorted (back to front)
    mapSorted.traverseRL(sorted_L1);
    mapSorted.clear();

    if (!renderHUD || !mapHUDSorted.size())
        return;

    // Transparent HUD meshes (including scope lenses) are drawn in the forward
    // pass, but their vertices still need the weapon's near plane and HUD FOV.
    extern ENGINE_API float psHUD_FOV;
    Fmatrix Pold = Device.mProject;
    Fmatrix FTold = Device.mFullTransform;
    Device.mProject.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT,
                                     IE_VIEWPORT_NEAR,
                                     g_pGamePersistent->Environment().CurrentEnv->far_plane);
    Device.mFullTransform.mul(Device.mProject, Device.mView);
    RCache.set_xform_project(Device.mProject);

    rmNear();
    mapHUDSorted.traverseRL(sorted_L1);
    mapHUDSorted.clear();
    rmNormal();

    Device.mProject = Pold;
    Device.mFullTransform = FTold;
    RCache.set_xform_project(Device.mProject);
}

//////////////////////////////////////////////////////////////////////////
namespace {
void __fastcall render_display_background(mapSorted_Node* node) {
    if (node->val.pVisual->hudDisplayLayer == dxRender_Visual::HudDisplayLayer::Background)
        sorted_L1(node);
}

void __fastcall render_display_indicators(mapSorted_Node* node) {
    if (node->val.pVisual->hudDisplayLayer == dxRender_Visual::HudDisplayLayer::Indicators)
        sorted_L1(node);
}
}

// HUD displays need their weapon projection after the fullscreen postprocess.
void R_dsgraph_structure::r_dsgraph_render_hud_display() {
    if (!mapHUDDisplay.size())
        return;

    extern ENGINE_API float psHUD_FOV;
    const Fmatrix oldProject = Device.mProject;
    const Fmatrix oldTransform = Device.mFullTransform;
    Device.mProject.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT,
                                     IE_VIEWPORT_NEAR,
                                     g_pGamePersistent->Environment().CurrentEnv->far_plane);
    Device.mFullTransform.mul(Device.mProject, Device.mView);
    RCache.set_xform_project(Device.mProject);

    rmNear();
    mapHUDDisplay.traverseRL(render_display_background);
    mapHUDDisplay.traverseRL(render_display_indicators);
    mapHUDDisplay.clear();
    rmNormal();

    Device.mProject = oldProject;
    Device.mFullTransform = oldTransform;
    RCache.set_xform_project(Device.mProject);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
// Screen Space Shaders render the emissive geometry twice: once into the accumulator as before,
// and once into the bloom emissive buffer. `clear` lets the first call keep the lists for the
// second one, `renderHUD` adds the sorted HUD so glowing weapon parts bloom too. Both default to
// the original behaviour, so R2, R3 and a stock R4 are unaffected.
void R_dsgraph_structure::r_dsgraph_render_emissive(bool clear, bool renderHUD) {
#if RENDER != R_R1
    // Sorted (back to front)
    mapEmissive.traverseLR(sorted_L1);
    if (clear)
        mapEmissive.clear();

    //	HACK: Calculate this only once

    extern ENGINE_API float psHUD_FOV;

    // Change projection
    Fmatrix Pold = Device.mProject;
    Fmatrix FTold = Device.mFullTransform;
    Device.mProject.build_projection(deg2rad(psHUD_FOV * Device.fFOV /* *Device.fASPECT*/),
                                     Device.fASPECT, IE_VIEWPORT_NEAR,
                                     g_pGamePersistent->Environment().CurrentEnv->far_plane);

    Device.mFullTransform.mul(Device.mProject, Device.mView);
    RCache.set_xform_project(Device.mProject);

    // Rendering
    rmNear();
    // Sorted (back to front)
    mapHUDEmissive.traverseLR(sorted_L1);
    if (clear)
        mapHUDEmissive.clear();

    if (renderHUD)
        mapHUDSorted.traverseRL(sorted_L1);

    rmNormal();

    // Restore projection
    Device.mProject = Pold;
    Device.mFullTransform = FTold;
    RCache.set_xform_project(Device.mProject);
#endif
}

//////////////////////////////////////////////////////////////////////////
// Screen Space Shaders: water
void R_dsgraph_structure::r_dsgraph_render_water_ssr() {
#if RENDER != R_R4 // the water diagnostic: removed on DX11 only, see r__dsgraph_build.cpp
    static u32 s_logged = 0;
    if (g_mapWaterFrame != Device.dwFrame && mapWater.size() && s_logged < 20) {
        s_logged++;
        Msg("! mapWater: render in frame %u, last insert in frame %u, nodes %u", Device.dwFrame,
            g_mapWaterFrame, mapWater.size());
    }
#endif
    mapWater.traverseLR(water_node_ssr);
}

void R_dsgraph_structure::r_dsgraph_render_water() {
    mapWater.traverseLR(water_node);
    mapWater.clear();
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_wmarks() {
#if RENDER != R_R1
    // Sorted (back to front)
    mapWmark.traverseLR(sorted_L1);
    mapWmark.clear();
#endif
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_distort() {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: the step 2.3 ruler ( r4_ps_distort_ruler, above mapMatrix_Render )
    // Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 ( r4_ps_distort_ruler, над mapMatrix_Render )
    r4_ps_distort_ruler();
#endif
    // Sorted (back to front)
    mapDistort.traverseRL(sorted_L1);
    mapDistort.clear();
}

//////////////////////////////////////////////////////////////////////////
// sub-space rendering - shortcut to render with frustum extracted from matrix
void R_dsgraph_structure::r_dsgraph_render_subspace(IRender_Sector* _sector, Fmatrix& mCombined,
                                                    Fvector& _cop, BOOL _dynamic,
                                                    BOOL _precise_portals) {
    CFrustum temp;
    temp.CreateFromMatrix(mCombined, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
    r_dsgraph_render_subspace(_sector, &temp, mCombined, _cop, _dynamic, _precise_portals);
}

// sub-space rendering - main procedure
void R_dsgraph_structure::r_dsgraph_render_subspace(IRender_Sector* _sector, CFrustum* _frustum,
                                                    Fmatrix& mCombined, Fvector& _cop,
                                                    BOOL _dynamic, BOOL _precise_portals) {
    VERIFY(_sector);
    RImplementation.marker++; // !!! critical here

    // Save and build new frustum, disable HOM
    CFrustum ViewSave = ViewBase;
    ViewBase = *_frustum;
    View = &ViewBase;

    if (_precise_portals && RImplementation.rmPortals) {
        // Check if camera is too near to some portal - if so force DualRender
        Fvector box_radius;
        box_radius.set(EPS_L * 20, EPS_L * 20, EPS_L * 20);
        RImplementation.Sectors_xrc.box_options(CDB::OPT_FULL_TEST);
        RImplementation.Sectors_xrc.box_query(RImplementation.rmPortals, _cop, box_radius);
        for (int K = 0; K < RImplementation.Sectors_xrc.r_count(); K++) {
            CPortal* pPortal =
                (CPortal*)RImplementation
                    .Portals[RImplementation.rmPortals
                                 ->get_tris()[RImplementation.Sectors_xrc.r_begin()[K].id]
                                 .dummy];
            pPortal->bDualRender = TRUE;
        }
    }

    // Traverse sector/portal structure
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: ruler 2-1 ( culling stage 2b / 2c ) - the time of the sectors and portals, of the
    // object list and of the dynamic objects below, while the split window of the caller is open
    // ( r4_frame_parts.h; "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 ( етап 2b / 2c відсікання ) - час секторів і порталів, списку
    // об'єктів і динамічних об'єктів нижче, поки вікно розбиття того, хто викликав, відкрите
    // ( r4_frame_parts.h; лише "cpu_frame_stats 1" )
    const u64 r4_portals_start = r4_vis_split_now();
#endif
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-2 ( "r__lamp_static", r4_lamp_lists.h ) - a shadowed lamp's sectors and
    // portals from the task worker ( the same traversal with the same inputs, made earlier ), put into the state the
    // traversal below fills; none = the traversal below, as before
    // Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання ( "r__lamp_static", r4_lamp_lists.h ) - сектори й портали лампи з тінню від
    // робочого потоку ( той самий прохід з тими самими входами, зроблений раніше ), покладені в стан, який заповнює прохід
    // нижче; немає = прохід нижче, як раніше
    const bool r4_ls = r4_lamp_static_install(_sector, _cop, mCombined);
    if (!r4_ls)
#endif
    PortalTraverser.traverse(_sector, ViewBase, _cop, mCombined, 0);
#if RENDER == R_R4
    if (r4_portals_start)
        r4_vis_split_portals += frame_part_now() - r4_portals_start;
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-2 - "r__lamp_static 2": the traversal above ( as before ) compared with the
    // worker's, and the walk of it with the worker's walk ( counted; "cpu_frame_stats 1" )
    // Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання - "r__lamp_static 2": прохід вище ( як раніше ) порівняно з тим, що зробив
    // робочий потік, і обхід цього проходу з його обходом ( лічиться; "cpu_frame_stats 1" )
    if (!r4_ls)
        r4_lamp_static_test(_sector, _cop);
#endif

    // Determine visibility for static geometry hierrarhy
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-08: ruler 2-0 - the time of the static tree walk below ( its inserts included )
    // while the split window of the caller is open ( r4_frame_parts.h; "cpu_frame_stats 1" only )
    // Створено (Ivan Danko, 2026-12-08): замір 2-0 - час обходу статичного дерева нижче ( разом з його вставками ),
    // поки відкрите вікно поділу в коді, що викликав цю функцію ( r4_frame_parts.h; лише "cpu_frame_stats 1" )
    const u64 r4_static_start = r4_vis_split_now();
#endif
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-2 - the lamp's static walk from the task worker, done here in its order
    // ( r4_os_replay: the inserts, the LOD list, add_Static / add_leafs_Static of the skeletons and the particle groups )
    // Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання - обхід статики лампи від робочого потоку, виконаний тут у його порядку
    // ( r4_os_replay: вставки, список LOD, add_Static / add_leafs_Static для скелетів і груп частинок )
    if (r4_ls)
        r4_lamp_static_replay();
    else
#endif
    for (u32 s_it = 0; s_it < PortalTraverser.r_sectors.size(); s_it++) {
        CSector* sector = (CSector*)PortalTraverser.r_sectors[s_it];
        dxRender_Visual* root = sector->root();
        for (u32 v_it = 0; v_it < sector->r_frustums.size(); v_it++) {
            set_Frustum(&(sector->r_frustums[v_it]));
            add_Geometry(root);
        }
    }
#if RENDER == R_R4
    if (r4_static_start)
        r4_vis_split_static += frame_part_now() - r4_static_start;
    // Written by Ivan Danko, 2026-12-09: culling stage 2b-2 - "r__lamp_static 2": the static walk above ( as before ) checked against
    // the worker's walk ( counted; "cpu_frame_stats 1" )
    // Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання - "r__lamp_static 2": обхід статики вище ( як раніше ) перевірено проти
    // обходу робочого потоку ( лічиться; "cpu_frame_stats 1" )
    if (!r4_ls)
        r4_lamp_static_after();
#endif

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: ruler 2-1 - the object list's start and the dynamic objects' start ( 0 = not measured )
    // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 - початок списку об'єктів і початок динамічних об'єктів ( 0 = не вимірюється )
    u64 r4_list_start = 0, r4_dyn_start = 0;
#endif
    if (_dynamic) {
        set_Object(0);

        // Traverse object database
#if RENDER == R_R4
        r4_list_start = r4_vis_split_now();
#endif
#if RENDER == R_R4
        // Written by Ivan Danko, 2026-12-09: culling stage 2b-1 ( "r__lamp_lists", r4_lamp_lists.h ) - a lamp's object list found by
        // the task worker ( the same query with the same frustum, made earlier ); none = the query below, as before
        // Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання ( "r__lamp_lists", r4_lamp_lists.h ) - список об'єктів лампи, знайдений
        // робочим потоком ( той самий запит з тією самою пірамідою, зроблений раніше ); немає = запит нижче, як раніше
        if (!r4_lamp_list_take(lstRenderables, ViewBase))
#endif
        g_SpatialSpace->q_frustum(lstRenderables, ISpatial_DB::O_ORDERED, STYPE_RENDERABLE,
                                  ViewBase);

#if RENDER == R_R4
        if (r4_list_start) {
            r4_dyn_start = frame_part_now();
            r4_vis_split_list += r4_dyn_start - r4_list_start;
            r4_vis_split_found += u32(lstRenderables.size());
        }
#endif
#if RENDER == R_R4
        // Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" ( r4_lamp_lists.h ) - a sun cascade's search:
        // the skeletons of the objects drawn below get their bones on the task workers first ( r4_mtb_sub_phase )
        // Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" ( r4_lamp_lists.h ) - пошук каскаду сонця:
        // скелети об'єктів, які малюються нижче, спершу отримують кістки на робочих потоках задач ( r4_mtb_sub_phase )
        if (r4_mtb_sub_armed)
            r4_mtb_sub_phase(lstRenderables);
#endif
        // Determine visibility for dynamic part of scene
        for (u32 o_it = 0; o_it < lstRenderables.size(); o_it++) {
            ISpatial* spatial = lstRenderables[o_it];
            CSector* sector = (CSector*)spatial->spatial.sector;
            if (!sector)
                continue; // disassociated from S/P structure
            if (PortalTraverser.i_marker != sector->r_marker)
                continue; // inactive (untouched) sector
#if RENDER == R_R4
            // Written by Ivan Danko, 2026-12-09: ruler 2-2 - this object's calls in this search ( measured only )
            // Створено (Ivan Danko, 2026-12-09): замір 2-2 - виклики цього об'єкта в цьому пошуку ( лише замір )
            u32 r4_obj_calls = 0;
#endif
            for (u32 v_it = 0; v_it < sector->r_frustums.size(); v_it++) {
                set_Frustum(&(sector->r_frustums[v_it]));
                if (!View->testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                    continue;

                // renderable
                IRenderable* renderable = spatial->dcast_Renderable();
                if (!renderable)
                    continue; // unknown, but renderable object (r1_glow???)

#if RENDER == R_R4
                // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the call's time, and the visuals new to the search a repeated
                // call reaches ( measured only )
                // Створено (Ivan Danko, 2026-12-09): замір 2-2 - час виклику, і нові для пошуку візуали, до яких доходить
                // повторний виклик ( лише замір )
                const u64 r4_call_start = r4_dyn_start ? frame_part_now() : 0;
                const u32 r4_new_before = r4_vis_split_dins_new;
                // Written by Ivan Danko, 2026-12-09: ruler 2-3 - add_Visual's time in the window before the call
                // Створено (Ivan Danko, 2026-12-09): замір 2-3 - час add_Visual у вікні перед викликом
                const u64 r4_addv_before = r4_vis_split_addv_t;
#endif
                renderable->renderable_Render();
#if RENDER == R_R4
                // Written by Ivan Danko, 2026-12-09: ruler 2-1 - one more of the objects' own calls ( counted only in the window )
                // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 - ще один власний виклик об'єкта ( лічиться лише у вікні )
                if (r4_dyn_start)
                    ++r4_vis_split_calls;
                // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the call's time; a repeated call apart, the first call names the
                // object ( the objects called in the frame )
                // Створено (Ivan Danko, 2026-12-09): замір 2-2 - час виклику; повторний виклик окремо, перший виклик називає
                // об'єкт ( об'єкти, викликані за кадр )
                if (r4_call_start) {
                    const u64 r4_call_t = frame_part_now() - r4_call_start;
                    r4_vis_split_call_t += r4_call_t;
                    if (r4_obj_calls++) {
                        r4_vis_split_rep_t += r4_call_t;
                        ++r4_vis_split_rep;
                        r4_vis_split_rep_new += r4_vis_split_dins_new - r4_new_before;
                    } else
                        r4_vis_split_object(renderable);
                    // Written by Ivan Danko, 2026-12-09: ruler 2-3 - a later call of the object in the frame's shadow
                    // searches ( not its first one ), and the time add_Visual took in it
                    // Створено (Ivan Danko, 2026-12-09): замір 2-3 - пізніший виклик об'єкта в тіньових пошуках кадру
                    // ( не перший ), і час, який забрав у ньому add_Visual
                    if (!r4_vis_split_first(renderable)) {
                        r4_vis_split_later_t += r4_call_t;
                        ++r4_vis_split_later;
                        r4_vis_split_laddv_t += r4_vis_split_addv_t - r4_addv_before;
                    }
                }
#endif
            }
        }
    }

#if RENDER == R_R4
    if (r4_dyn_start)
        r4_vis_split_dyn += frame_part_now() - r4_dyn_start;
#endif

    // Restore
    ViewBase = ViewSave;
    View = nullptr;
}

#include "fhierrarhyvisual.h"
#include "SkeletonCustom.h"
#include "xrEngine/fmesh.h"
#include "flod.h"

void R_dsgraph_structure::r_dsgraph_render_R1_box(IRender_Sector* _S, Fbox& BB, int sh) {
    CSector* S = (CSector*)_S;
    lstVisuals.clear();
    lstVisuals.push_back(S->root());

    for (u32 test = 0; test < lstVisuals.size(); test++) {
        dxRender_Visual* V = lstVisuals[test];

        // Visual is 100% visible - simply add it
        xr_vector<dxRender_Visual*>::iterator I, E; // it may be usefull for 'hierrarhy' visuals

        switch (V->Type) {
        case MT_HIERRARHY: {
            // Add all children
            FHierrarhyVisual* pV = (FHierrarhyVisual*)V;
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++) {
                dxRender_Visual* T = *I;
                if (BB.intersect(T->vis.box))
                    lstVisuals.push_back(T);
            }
        } break;
        case MT_SKELETON_ANIM:
        case MT_SKELETON_RIGID: {
            // Add all children	(s)
            CKinematics* pV = (CKinematics*)V;
            pV->CalculateBones(TRUE);
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++) {
                dxRender_Visual* T = *I;
                if (BB.intersect(T->vis.box))
                    lstVisuals.push_back(T);
            }
        } break;
        case MT_LOD: {
            FLOD* pV = (FLOD*)V;
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++) {
                dxRender_Visual* T = *I;
                if (BB.intersect(T->vis.box))
                    lstVisuals.push_back(T);
            }
        } break;
        default: {
            // Renderable visual
            ShaderElement* E = V->shader->E[sh]._get();
            if (E && !(E->flags.bDistort)) {
                for (u32 pass = 0; pass < E->passes.size(); pass++) {
                    RCache.set_Element(E, pass);
                    V->Render(-1.f);
                }
            }
        } break;
        }
    }
}
