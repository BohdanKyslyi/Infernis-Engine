#include "stdafx.h"
#include "feel_vision.h"
#include "render.h"
#include "xr_object.h"
#include "xr_collide_form.h"
#include "igame_level.h"
#include "cl_intersect.h"
// Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the task system ( o_trace ) and the ruler
// ( frame_parts.h FP_AI_VISION* )
// Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - система задач ( o_trace ) і замір
// ( frame_parts.h FP_AI_VISION* )
#include "../xrCore/xrTasks.h"
#include "frame_parts.h"

// Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the switch ( xr_ioc_cmd.cpp ) and the mark of a vision
// task's thread ( xr_collide_form.cpp: its ray tests take the bones as they are )
// Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - перемикач ( xr_ioc_cmd.cpp ) і позначка потоку задачі
// зору ( xr_collide_form.cpp: його перевірки променем беруть кістки такими, як вони є )
extern int ps_ai_mt_vision;
extern thread_local bool g_ray_test_bones_as_is;

namespace Feel {

Vision::Vision(CObject const* owner) : pure_relcase(&Vision::feel_vision_relcase), m_owner(owner) {}

Vision::~Vision() {}

struct SFeelParam {
    Vision* parent;
    Vision::feel_visible_Item* item;
    float vis;
    float vis_threshold;
    SFeelParam(Vision* _parent, Vision::feel_visible_Item* _item, float _vis_threshold)
        : parent(_parent), item(_item), vis(1.f), vis_threshold(_vis_threshold) {}
};
IC BOOL feel_vision_callback(collide::rq_result& result, LPVOID params) {
    SFeelParam* fp = (SFeelParam*)params;
    float vis = fp->parent->feel_vision_mtl_transp(result.O, result.element);
    fp->vis *= vis;
    if (NULL == result.O && fis_zero(vis)) {
        CDB::TRI* T = g_pGameLevel->ObjectSpace.GetStaticTris() + result.element;
        Fvector* V = g_pGameLevel->ObjectSpace.GetStaticVerts();
        fp->item->Cache.verts[0].set(V[T->verts[0]]);
        fp->item->Cache.verts[1].set(V[T->verts[1]]);
        fp->item->Cache.verts[2].set(V[T->verts[2]]);
    }
    return (fp->vis > fp->vis_threshold);
}
void Vision::o_new(CObject* O) {
    feel_visible.push_back(feel_visible_Item());
    feel_visible_Item& I = feel_visible.back();
    I.O = O;
    I.Cache_vis = 1.f;
    I.Cache.verts[0].set(0, 0, 0);
    I.Cache.verts[1].set(0, 0, 0);
    I.Cache.verts[2].set(0, 0, 0);
    I.fuzzy = -EPS_S;
    I.cp_LP = O->get_new_local_point_on_mesh(I.bone_id);
    I.cp_LAST = O->get_last_local_point_on_mesh(I.cp_LP, I.bone_id);
}
void Vision::o_delete(CObject* O) {
    xr_vector<feel_visible_Item>::iterator I = feel_visible.begin(), TE = feel_visible.end();
    for (; I != TE; I++)
        if (I->O == O) {
            feel_visible.erase(I);
            return;
        }
}

void Vision::feel_vision_clear() {
    seen.clear();
    query.clear();
    diff.clear();
    feel_visible.clear();
}

void Vision::feel_vision_relcase(CObject* object) {
    xr_vector<CObject*>::iterator Io;
    Io = std::find(seen.begin(), seen.end(), object);
    if (Io != seen.end())
        seen.erase(Io);
    Io = std::find(query.begin(), query.end(), object);
    if (Io != query.end())
        query.erase(Io);
    Io = std::find(diff.begin(), diff.end(), object);
    if (Io != diff.end())
        diff.erase(Io);
    xr_vector<feel_visible_Item>::iterator Ii = feel_visible.begin(), IiE = feel_visible.end();
    for (; Ii != IiE; ++Ii)
        if (Ii->O == object) {
            feel_visible.erase(Ii);
            break;
        }
}

void Vision::feel_vision_query(Fmatrix& mFull, Fvector& P) {
    CFrustum Frustum;
    Frustum.CreateFromMatrix(mFull, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);

    // Traverse object database
    r_spatial.clear();
    g_SpatialSpace->q_frustum(r_spatial, 0, STYPE_VISIBLEFORAI, Frustum);

    // Determine visibility for dynamic part of scene
    clearAndReserve(seen);
    for (u32 o_it = 0; o_it < r_spatial.size(); o_it++) {
        ISpatial* spatial = r_spatial[o_it];
        CObject* object = spatial->dcast_CObject();
        if (object && feel_vision_isRelevant(object))
            seen.push_back(object);
    }
    if (seen.size() > 1) {
        std::sort(seen.begin(), seen.end());
        auto end = std::unique(seen.begin(), seen.end());
        if (end != seen.end())
            seen.erase(end, seen.end());
    }
}

void Vision::feel_vision_update(CObject* parent, Fvector& P, float dt, float vis_threshold) {
    // B-A = objects, that become visible
    if (!seen.empty()) {
        xr_vector<CObject*>::iterator E = std::remove(seen.begin(), seen.end(), parent);
        seen.resize(E - seen.begin());

        {
            diff.resize(std::max(seen.size(), query.size()));
            xr_vector<CObject*>::iterator E = std::set_difference(
                seen.begin(), seen.end(), query.begin(), query.end(), diff.begin());
            diff.resize(E - diff.begin());
            for (u32 i = 0; i < diff.size(); i++)
                o_new(diff[i]);
        }
    }

    // A-B = objects, that are invisible
    if (!query.empty()) {
        diff.resize(std::max(seen.size(), query.size()));
        xr_vector<CObject*>::iterator E =
            std::set_difference(query.begin(), query.end(), seen.begin(), seen.end(), diff.begin());
        diff.resize(E - diff.begin());
        for (u32 i = 0; i < diff.size(); i++)
            o_delete(diff[i]);
    }

    // Copy results and perform traces
    query = seen;
    o_trace(P, dt, vis_threshold);
}
// Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the AI vision's ray tests as tasks. The old loop of
// o_trace for the objects begin .. end of the list; the parameters keep the names of the members they stand for, so
// the loop's body is the old one. On the vision's own thread ( scratch = NULL ): the members, RayQuery with its lock
// and the next point of an object not seen at once, all as before. On a task ( o_trace below ): the piece's own
// results, spatial list and scratch, RayQueryNoLock ( xr_area_raypick.cpp ), and an object not seen is marked in
// not_seen: o_trace chooses its next point after all pieces, on its own thread ( get_new_local_point_on_mesh takes
// the global random and fills its tables at its first call, xrGame entity_alive.cpp ).
// Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - перевірки променями зору ШІ як задачі. Старий цикл
// o_trace для об'єктів begin .. end списку; параметри мають імена членів, замість яких стоять, тож тіло циклу -
// старе. У власному потоці зору ( scratch = NULL ): члени, RayQuery з її замком і наступна точка невидимого об'єкта
// одразу, усе як раніше. У задачі ( o_trace нижче ): власні результати, просторовий список і робоча пам'ять шматка,
// RayQueryNoLock ( xr_area_raypick.cpp ), а невидимий об'єкт позначається в not_seen: o_trace вибирає його наступну
// точку після всіх шматків, у своєму потоці ( get_new_local_point_on_mesh бере глобальне випадкове число й заповнює
// свої таблиці при першому виклику, xrGame entity_alive.cpp ).
static void o_trace_range(Vision* parent, CObject const* m_owner, Vision::feel_visible_Item* items, u32 begin,
                          u32 end, Fvector& P, float dt, float vis_threshold, collide::rq_results& RQR,
                          xr_vector<ISpatial*>& r_spatial, CObjectSpace::ray_scratch* scratch, u8* not_seen) {
    for (u32 it = begin; it != end; ++it) {
        Vision::feel_visible_Item* I = items + it;
        if (0 == I->O->CFORM()) {
            I->fuzzy = -1;
            continue;
        }

        // verify relation
        //			if (positive(I->fuzzy) &&
        //I->O->Position().similar(I->cp_LR_dst,lr_granularity) &&
        //P.similar(I->cp_LR_src,lr_granularity)) 				continue;

        I->cp_LR_dst = I->O->Position();
        I->cp_LR_src = P;
        I->cp_LAST = I->O->get_last_local_point_on_mesh(I->cp_LP, I->bone_id);

        //
        Fvector D, OP = I->cp_LAST;
        D.sub(OP, P);
        if (fis_zero(D.magnitude())) {
            I->fuzzy = 1.f;
            continue;
        }

        float f = D.magnitude() + .2f;
        if (f > fuzzy_guaranteed) {
            D.div(f);
            // setup ray defs & feel params
            collide::ray_defs RD(P, D, f, CDB::OPT_CULL,
                                 collide::rq_target(collide::rqtStatic | /**/ collide::rqtObject |
                                                    /**/ collide::rqtObstacle));
            // Edited by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the vision this loop works for ( parent )
            // Змінено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - зір, для якого працює цей цикл ( parent )
            SFeelParam feel_params(parent, &*I, vis_threshold);
            // check cache
            if (I->Cache.result && I->Cache.similar(P, D, f)) {
                // similar with previous query
                feel_params.vis = I->Cache_vis;
                //					Log("cache 0");
            } else {
                float _u, _v, _range;
                if (CDB::TestRayTri(P, D, I->Cache.verts, _u, _v, _range, false) &&
                    (_range > 0 && _range < f)) {
                    feel_params.vis = 0.f;
                    //						Log("cache 1");
                } else {
                    // cache outdated. real query.
                    VERIFY(!fis_zero(RD.dir.magnitude()));

                    // Edited by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - on a task: without the lock, on the
                    // piece's own scratch ( xr_area_raypick.cpp RayQueryNoLock ); on the vision's thread: as before
                    // Змінено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - у задачі: без замка, з власною
                    // робочою пам'яттю шматка ( xr_area_raypick.cpp RayQueryNoLock ); у потоці зору: як раніше
                    if (scratch ? g_pGameLevel->ObjectSpace.RayQueryNoLock(*scratch, RQR, RD, feel_vision_callback,
                                                                           &feel_params, NULL, NULL)
                                : g_pGameLevel->ObjectSpace.RayQuery(RQR, RD, feel_vision_callback, &feel_params,
                                                                     NULL, NULL)) {
                        I->Cache_vis = feel_params.vis;
                        I->Cache.set(P, D, f, TRUE);
                    } else {
                        //							feel_params.vis	=
                        //0.f;
                        //							I->Cache_vis	=
                        //feel_params.vis	;
                        I->Cache.set(P, D, f, FALSE);
                    }
                    //						Log("query");
                }
            }
            //				Log("Vis",feel_params.vis);
            r_spatial.clear();
            g_SpatialSpace->q_ray(r_spatial, 0, STYPE_VISIBLEFORAI, P, D, f);

            RD.flags = CDB::OPT_ONLYFIRST;

            bool collision_found = false;
            xr_vector<ISpatial*>::const_iterator i = r_spatial.begin();
            xr_vector<ISpatial*>::const_iterator e = r_spatial.end();
            for (; i != e; ++i) {
                if (*i == m_owner)
                    continue;

                if (*i == I->O)
                    continue;

                CObject const* object = (*i)->dcast_CObject();
                RQR.r_clear();
                if (object && object->collidable.model &&
                    !object->collidable.model->_RayQuery(RD, RQR))
                    continue;

                collision_found = true;
                break;
            }

            if (collision_found)
                feel_params.vis = 0.f;

            if (feel_params.vis < feel_params.vis_threshold) {
                // INVISIBLE, choose next point
                I->fuzzy -= fuzzy_update_novis * dt;
                clamp(I->fuzzy, -.5f, 1.f);
                // Edited by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - on a task: marked, o_trace chooses the
                // next point after all pieces ( the comment above o_trace_range ); on the vision's thread: at once
                // Змінено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - у задачі: позначено, o_trace вибирає
                // наступну точку після всіх шматків ( коментар над o_trace_range ); у потоці зору: одразу
                if (not_seen)
                    not_seen[it] = 1;
                else
                    I->cp_LP = I->O->get_new_local_point_on_mesh(I->bone_id);
            } else {
                // VISIBLE
                I->fuzzy += fuzzy_update_vis * dt;
                clamp(I->fuzzy, -.5f, 1.f);
            }
        } else {
            // VISIBLE, 'cause near
            I->fuzzy += fuzzy_update_vis * dt;
            clamp(I->fuzzy, -.5f, 1.f);
        }
    }
}

// Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the traces of the list. With "ai_mt_vision 1", a list
// of vision_mt_min objects or more and the task workers on, the list goes in pieces to the workers ( xrTasks
// ParallelFor ); this thread runs pieces too and waits here until all are done, so the caller's next step ( the
// memory's update, xrGame CustomMonster.cpp, vision_client.cpp ) sees all the results, as before. A piece writes only
// its own objects and has its own results, spatial list and scratch; its thread takes the bones as they are
// ( g_ray_test_bones_as_is, xr_collide_form.cpp ). Then this thread chooses the next points of the objects not seen,
// in the list's order. Else: the old loop on this thread. A piece has vision_mt_grain objects or more, about two
// pieces a thread; the marks of up to vision_mt_stack objects are on the stack. vision_mt_min and the piece size are
// not measured yet. "cpu_frame_stats 1": the parts FP_AI_VISION* ( device.cpp, the line "* AI vision tasks" ).
// Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - трасування списку. З "ai_mt_vision 1", списком з
// vision_mt_min об'єктів або більше й увімкненими робочими потоками задач список іде шматками на робочі потоки
// ( xrTasks ParallelFor ); цей потік теж виконує шматки й чекає тут, доки все не готово, тож наступний крок того, хто
// викликає ( оновлення пам'яті, xrGame CustomMonster.cpp, vision_client.cpp ), бачить усі результати, як раніше.
// Шматок пише лише свої об'єкти й має власні результати, просторовий список і робочу пам'ять; його потік бере кістки
// такими, як вони є ( g_ray_test_bones_as_is, xr_collide_form.cpp ). Потім цей потік вибирає наступні точки
// невидимих об'єктів у порядку списку. Інакше: старий цикл у цьому потоці. Шматок має vision_mt_grain об'єктів або
// більше, близько двох шматків на потік; позначки до vision_mt_stack об'єктів - у стеку. vision_mt_min і розмір
// шматка ще не заміряні. "cpu_frame_stats 1": частини FP_AI_VISION* ( device.cpp, рядок "* AI vision tasks" ).
static const u32 vision_mt_min = 16;
static const u32 vision_mt_grain = 2;
static const u32 vision_mt_stack = 256;

void Vision::o_trace(Fvector& P, float dt, float vis_threshold) {
    RQR.r_clear();
    const u32 count = u32(feel_visible.size());
    if (ps_ai_mt_vision && count >= vision_mt_min && xrTasks::Slots() > 1) {
        struct trace_job {
            Vision* parent;
            CObject const* owner;
            Vision::feel_visible_Item* items;
            Fvector* P;
            float dt;
            float vis_threshold;
            u8* not_seen;
            u64 start;
            DWORD caller;
            std::atomic<u64> own_ticks{0}, worker_ticks{0};
            std::atomic<u32> own_items{0}, worker_items{0};
        } job;
        u8 not_seen_stack[vision_mt_stack];
        xr_vector<u8> not_seen_heap;
        job.parent = this;
        job.owner = m_owner;
        job.items = feel_visible.data();
        job.P = &P;
        job.dt = dt;
        job.vis_threshold = vis_threshold;
        job.not_seen = not_seen_stack;
        if (count > vision_mt_stack) {
            not_seen_heap.resize(count);
            job.not_seen = not_seen_heap.data();
        }
        std::fill_n(job.not_seen, count, u8(0));
        job.start = frame_part_begin();
        job.caller = GetCurrentThreadId();
        const u32 slots = xrTasks::Slots();
        const u32 grain = std::max(vision_mt_grain, (count + 2 * slots - 1) / (2 * slots));
        const u64 pieces_start = job.start ? frame_part_now() : 0;
        xrTasks::ParallelFor(count, grain, [&job](u32 begin, u32 end) {
            const u64 piece_start = job.start ? frame_part_now() : 0;
            CObjectSpace::ray_scratch scratch;
            collide::rq_results results;
            xr_vector<ISpatial*> spatial;
            const bool bones_as_is = g_ray_test_bones_as_is;
            g_ray_test_bones_as_is = true;
            o_trace_range(job.parent, job.owner, job.items, begin, end, *job.P, job.dt, job.vis_threshold, results,
                          spatial, &scratch, job.not_seen);
            g_ray_test_bones_as_is = bones_as_is;
            if (piece_start) {
                const u64 ticks = frame_part_now() - piece_start;
                if (GetCurrentThreadId() == job.caller) {
                    job.own_ticks.fetch_add(ticks, std::memory_order_relaxed);
                    job.own_items.fetch_add(end - begin, std::memory_order_relaxed);
                } else {
                    job.worker_ticks.fetch_add(ticks, std::memory_order_relaxed);
                    job.worker_items.fetch_add(end - begin, std::memory_order_relaxed);
                }
            }
        });
        const u64 pieces_ticks = job.start ? frame_part_now() - pieces_start : 0;
        for (u32 it = 0; it < count; ++it)
            if (job.not_seen[it])
                job.items[it].cp_LP = job.items[it].O->get_new_local_point_on_mesh(job.items[it].bone_id);
        if (job.start) {
            const u64 own_ticks = job.own_ticks.load(std::memory_order_relaxed);
            frame_part_add_n(FP_AI_VISION, frame_part_now() - job.start, 1);
            frame_part_add_n(FP_AI_VISION_OWN, own_ticks, job.own_items.load(std::memory_order_relaxed));
            frame_part_add_n(FP_AI_VISION_WAIT, pieces_ticks > own_ticks ? pieces_ticks - own_ticks : 0, 1);
            frame_part_add_n(FP_AI_VISION_WORKERS, job.worker_ticks.load(std::memory_order_relaxed),
                             job.worker_items.load(std::memory_order_relaxed));
        }
        return;
    }
    o_trace_range(this, m_owner, feel_visible.data(), 0, count, P, dt, vis_threshold, RQR, r_spatial, NULL, NULL);
}
}; // namespace Feel
