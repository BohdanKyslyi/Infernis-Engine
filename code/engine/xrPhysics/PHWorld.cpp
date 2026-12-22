#include "stdafx.h"

#include "PHWorld.h"
#include "tri-colliderknoopc/dTriList.h"
#include "PhysicsCommon.h"
//#include "Level.h"
#include "ExtendedGeom.h"
#include "draymotions.h"
#include "PHCollideValidator.h"
#include "../xrEngine/gamemtllib.h"
//#include "PhysicsGamePars.h"
#include "params.h"
#ifdef DEBUG
#include "debug_output.h"
#endif
//#include "PHCommander.h"
//#include "PHSimpleCalls.h"
#include "../xrserverentities/PHSynchronize.h"
#include "../xrserverentities/phnetstate.h"
#include "geometrybits.h"
#include "console_vars.h"
#include "../xrengine/device.h"
#include "../xrengine/defines.h"
#include "../xrcdb/xr_area.h"
#include "../xrcore/fs_internal.h"
// Written by Ivan Danko, 2026-12-12: step 1.5 (b) - the task system for "ph_mt_islands 1" ( CPHWorld::Step )
// Створено (Ivan Danko, 2026-12-12): крок 1.5 (b) - система задач для "ph_mt_islands 1" ( CPHWorld::Step )
#include "../xrCore/xrTasks.h"
#ifdef DEBUG
//				void DBG_ObjAfterPhDataUpdate	( CPHObject *obj );
//				void DBG_ObjBeforePhDataUpdate	( CPHObject *obj );
//				void DBG_ObjAfterStep			( CPHObject *obj );
//				void DBG_ObjBeforeStep			( CPHObject *obj );
//				void DBG_ObjeAfterPhTune		( CPHObject *obj );
//				void DBG_ObjBeforePhTune		( CPHObject *obj );
//				void DBG_ObjAfterCollision		( CPHObject *obj );
//				void DBG_ObjBeforeCollision		( CPHObject *obj );
#endif
//////////////////////////////////////////////////////////////
//////////////CPHMesh///////////////////////////////////////////
///////////////////////////////////////////////////////////
// BOOL		g_bDebugDumpPhysicsStep				= 0;
CPHWorld* ph_world = 0;

IPHWorld* __stdcall physics_world() { return ph_world; }

void __stdcall create_physics_world(bool mt, CObjectSpace* os, CObjectList* lo,
                                    CRenderDeviceBase* dv) // IPHWorldUpdateCallbck &commander,
{
    ph_world = xr_new<CPHWorld>(); //&commander
    VERIFY(os);
    //		VERIFY( lo );
    VERIFY(dv);
    ph_world->Create(mt, os, lo, dv);
}

void __stdcall destroy_physics_world() {
    ph_world->Destroy();
    xr_delete(ph_world);
}

CObjectSpace* __stdcall create_object_space() {
    // CFileReader* fr =
    // xr_new<CFileReader>("D:/STALKER/resources/gamedata/levels/stohe_selo/level.cform");
    CFileReader* fr = xr_new<CFileReader>("ActorEditorLevel.cform");
    CObjectSpace* os = xr_new<CObjectSpace>();
    g_SpatialSpace = xr_new<ISpatial_DB>();
    g_SpatialSpacePhysic = xr_new<ISpatial_DB>();
    os->Load(fr, 0);
    // xr_delete(fr);
    return os;
}
CObjectSpace* __stdcall mesh_create_object_space(Fvector* verts, CDB::TRI* tris, const hdrCFORM& H,
                                                 CDB::build_callback build_callback) {
    CObjectSpace* os = xr_new<CObjectSpace>();
    g_SpatialSpace = xr_new<ISpatial_DB>();
    g_SpatialSpacePhysic = xr_new<ISpatial_DB>();
    os->Create(verts, tris, H, build_callback);
    return os;
}
void __stdcall set_mtl_lib(CGameMtlLibrary* l) { PGMLib = l; }
void __stdcall destroy_object_space(CObjectSpace*& os) { xr_delete(os); }

void CPHMesh ::Create(dSpaceID space, dWorldID world) {
    Geom = dCreateTriList(space, 0, 0);
    CPHGeometryBits::init_geom(*this);
}
/////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////

void CPHMesh ::Destroy() {

    dGeomDestroy(Geom);
    dTriListClass = -1;
}

////////////////////////////////////////////////////////////////////////////
///////////CPHWorld/////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////
//#define PH_PLAIN
#ifdef PH_PLAIN
dGeomID plane;
#endif

#ifdef DEBUG

void CPHWorld::OnRender() { debug_output().PH_DBG_Render(); }
#endif

static struct sempty_update_callback : public IPHWorldUpdateCallbck {
    void update_step(){};
    void phys_shell_relcase(CPhysicsShell* sh){};
} empty_update_callback;

CPHWorld::CPHWorld()
    : // IPHWorldUpdateCallbck		*_update_callback
      m_update_callback(&empty_update_callback),
      m_default_contact_shotmark(0), m_default_character_contact_shotmark(0),
      physics_step_time_callback(0), m_object_space(0), m_level_objects(0), m_device(0) {

    disable_count = 0;
    m_frame_time = 0.f;
    m_previous_frame_time = 0.f;
    b_frame_mark = false;
    m_steps_num = 0;
    m_steps_short_num = 0;
    m_frame_sum = 0.f;
    m_delay = 0;
    m_previous_delay = 0;
    m_reduce_delay = 0;
    m_update_delay_count = 0;
    b_world_freezed = false;
    b_processing = false;
    m_gravity = default_world_gravity;
    b_exist = false;
}
void CPHWorld::SetStep(float s) {
    fixed_step = s;
    world_cfm = CFM(SPRING_S(base_cfm, base_erp, base_fixed_step), DAMPING(base_cfm, base_erp));
    world_erp = ERP(SPRING_S(base_cfm, base_erp, base_fixed_step), DAMPING(base_cfm, base_erp));
    world_spring = 1.0f * SPRING(world_cfm, world_erp);
    world_damping = 1.0f * DAMPING(world_cfm, world_erp);
    if (ph_world && ph_world->Exist()) {
        float frame_time = Device().fTimeDelta;
        u32 it_number = iFloor(frame_time / fixed_step);
        frame_time -= it_number * fixed_step;
        ph_world->m_previous_frame_time = frame_time;
        ph_world->m_frame_time = frame_time;
    }
}
void CPHWorld::Create(bool mt, CObjectSpace* os, CObjectList* lo, CRenderDeviceBase* dv) {
    LoadParams();
    dWorldID phWorld = 0;
    m_object_space = os;
    m_level_objects = lo;
    m_device = dv;
    // if (psDeviceFlags.test(mtPhysics))	Device.seqFrameMT.Add	(this,REG_PRIORITY_HIGH);
    // else								Device.seqFrame.Add
    // (this,REG_PRIORITY_LOW);

    // if ( mt )
    //	Device().seqFrameMT.Add	(this,REG_PRIORITY_HIGH);
    // else
    //	Device().seqFrame.Add		(this,REG_PRIORITY_LOW);

    Device().AddSeqFrame(this, mt);

// m_commander							=xr_new<CPHCommander>();
// dVector3 extensions={2048,256,2048};
/*
Fbox	level_box		=	Level().ObjectSpace.GetBoundingVolume();
Fvector level_size,level_center;
level_box				.	getsize		(level_size);
level_box				.	getcenter	(level_center);
dVector3 extensions		=	{ level_size.x ,256.f,level_size.z};
dVector3 center			=	{level_center.x,0.f,level_center.z};
*/

#ifdef ODE_SLOW_SOLVER
#else

    dWorldSetAutoEnableDepthSF1(phWorld, 100000000);
/// dWorldSetContactSurfaceLayer(phWorld,0.f);
// phWorld->contactp.min_depth =0.f;

#endif
    ContactGroup = dJointGroupCreate(0);
    dWorldSetGravity(phWorld, 0, -Gravity(), 0); //-2.f*9.81f
    Mesh.Create(0, phWorld);
#ifdef PH_PLAIN
    plane = dCreatePlane(Space, 0, 1, 0, 0.3f);
#endif

    // const  dReal k_p=2400000.f;//550000.f;///1000000.f;
    // const dReal k_d=200000.f;
    dWorldSetERP(phWorld, ERP(world_spring, world_damping));
    dWorldSetCFM(phWorld, CFM(world_spring, world_damping));
    // dWorldSetERP(phWorld,  0.2f);
    // dWorldSetCFM(phWorld,  0.000001f);
    disable_count = 0;
    m_motion_ray = dCreateRayMotions(0);
    phBoundaries.set(inl_ph_world().ObjectSpace().GetBoundingVolume());
    phBoundaries.y1 -= 30.f;
    CPHCollideValidator::Init();
    b_exist = true;

    StepNumIterations(phIterations);
    SetStep(ph_console::ph_step_time);
}

/////////////////////////////////////////////////////////////////////////////

void CPHWorld::Destroy() {
    r_spatial.clear();
    // xr_delete(m_commander);
    Mesh.Destroy();
#ifdef PH_PLAIN
    dGeomDestroy(plane);
#endif
#ifdef DEBUG
    debug_output().PH_DBG_Clear();
#endif
    dGeomDestroy(m_motion_ray);
    dJointGroupEmpty(ContactGroup);
    dJointGroupDestroy(ContactGroup);
    ContactFeedBacks.clear();
    ContactEffectors.clear();
    dCloseODE();
    dCylinderClassUser = -1;
    dRayMotionsClassUser = -1;

    //	Device().seqFrameMT.Remove	(this);
    //	Device().seqFrame.Remove		(this);
    Device().RemoveSeqFrame(this);
    b_exist = false;
}
void CPHWorld::SetGravity(float g) {
    m_gravity = g;
    dWorldID phWorld = 0;
    dWorldSetGravity(phWorld, 0, -m_gravity, 0); //-2.f*9.81f
}

void CPHWorld::OnFrame() {
// Msg									("------------- physics: %d /
// %d",u32(Device.dwFrame),u32(m_steps_num));
//просчитать полет пуль
/*
Device.Statistic->TEST0.Begin		();
Level().BulletManager().Update		();
Device.Statistic->TEST0.End			();
*/
#ifdef DEBUG
// DBG_DrawFrameStart();
// DBG_DrawStatBeforeFrameStep();
#endif
    Device().StatPhysics()->Physics.Begin();
    FrameStep(Device().fTimeDelta);
    Device().StatPhysics()->Physics.End();
#ifdef DEBUG
// DBG_DrawStatAfterFrameStep();

#endif
}

//////////////////////////////////////////////////////////////////////////////
#ifndef DEBUG
// Written by Ivan Danko, 2026-12-12: step 1.5 (b) - "ph_mt_islands 1" ( console_vars.h, default 0 ) steps the
// active islands of one physics step on the task system ( xrCore\xrTasks.h ), not one by one on the main thread.
// Safe ( the audit: phys_15_b_notes.md ): an island steps only its own bodies, joints, feedbacks and spaces; the ODE
// step keeps its buffers on the stack and its random order per thread; no callback runs in it; no other thread
// touches the physics during the frame update. The main thread lists the active islands ( a merged island is not
// active: it steps with its master ), the heaviest first ( bodies + joints ), cuts the list into about 2 pieces a
// task slot ( a heavy island alone, the light ones together ), runs the pieces and waits for all of them. False:
// nothing stepped ( the switch is 0, no workers, fewer than 2 active islands ) - the old loop runs. Monolith MT
// steps the islands one by one here. Not in DEBUG builds: their per-object checks stay in the old loop.
// Створено (Ivan Danko, 2026-12-12): крок 1.5 (b) - "ph_mt_islands 1" ( console_vars.h, типово 0 ) обчислює
// активні острови одного кроку фізики на системі задач ( xrCore\xrTasks.h ), а не по черзі в основному потоці.
// Безпечно ( аудит: phys_15_b_notes.md ): острів змінює лише свої тіла, з'єднання, зворотні зв'язки і простори;
// крок ODE тримає буфери на стеку, а випадковий порядок - окремо в кожному потоці; зворотних викликів у ньому
// немає; інші потоки не торкаються фізики під час оновлення кадру. Основний потік складає список активних островів
// ( злитий острів не активний: він обчислюється зі своїм головним ), найважчі першими ( тіла + з'єднання ), ріже
// список приблизно на 2 частини на слот задач ( важкий острів окремо, легкі разом ), запускає частини і чекає на
// всі. False: нічого не обчислено ( перемикач 0, немає робочих потоків, менш ніж 2 активні острови ) - працює
// старий цикл. Monolith MT тут обчислює острови по черзі. Не в DEBUG-збірках: їхні перевірки кожного об'єкта
// лишаються в старому циклі.
// Edited by Ivan Danko, 2026-12-12: the default is 1 now ( console_vars.cpp; the A / B runs 86-89 ); "default 0"
// and "типово 0" above are the first version's text
// Змінено (Ivan Danko, 2026-12-12): типово тепер 1 ( console_vars.cpp; A / B прогони 86-89 ); "default 0" і
// "типово 0" вище - текст першої версії
namespace {
struct ph_mt_island {
    CPHIsland* island;
    int cost;
};
xr_vector<ph_mt_island> ph_mt_list;
xr_vector<u32> ph_mt_piece_end;

bool ph_mt_islands_step(PH_OBJECT_STORAGE& objects) {
    if (!ph_console::ph_mt_islands || xrTasks::Slots() < 2)
        return false;
    ph_mt_list.clear();
    int total = 0;
    for (PH_OBJECT_I i = objects.begin(); objects.end() != i; ++i) {
        CPHIsland& island = (*i)->Island();
        if (!island.IsActive())
            continue;
        ph_mt_list.push_back({&island, island.nb + island.nj + 1});
        total += ph_mt_list.back().cost;
    }
    if (ph_mt_list.size() < 2)
        return false;
    std::sort(ph_mt_list.begin(), ph_mt_list.end(),
              [](const ph_mt_island& a, const ph_mt_island& b) { return a.cost > b.cost; });
    const int piece_cost = std::max(total / int(2 * xrTasks::Slots()), 1);
    ph_mt_piece_end.clear();
    int cost = 0;
    for (u32 k = 0; k < u32(ph_mt_list.size()); ++k) {
        cost += ph_mt_list[k].cost;
        if (cost >= piece_cost) {
            ph_mt_piece_end.push_back(k + 1);
            cost = 0;
        }
    }
    if (cost)
        ph_mt_piece_end.push_back(u32(ph_mt_list.size()));
    xrTasks::ParallelFor(u32(ph_mt_piece_end.size()), 1, [](u32 begin, u32 end) {
        for (u32 p = begin; p < end; ++p)
            for (u32 k = p ? ph_mt_piece_end[p - 1] : 0; k < ph_mt_piece_end[p]; ++k)
                ph_mt_list[k].island->Step(fixed_step);
    });
    return true;
}
} // namespace
#endif
// static dReal frame_time=0.f;
static u32 start_time = 0;
void CPHWorld::Step() {
#ifdef DEBUG
    debug_output().dbg_reused_queries_per_step() = 0;
    debug_output().dbg_new_queries_per_step() = 0;
#endif

    VERIFY(b_processing || IsFreezed());

    PH_OBJECT_I i_object;
    PH_UPDATE_OBJECT_I i_update_object;

    if (disable_count == 0) {
        disable_count = worldDisablingParams.objects_params.L2frames;
        for (i_object = m_recently_disabled_objects.begin();
             m_recently_disabled_objects.end() != i_object;) {
            CPHObject* obj = (*i_object);
            obj->check_recently_deactivated();
            ++i_object;
        }
    }
    if (!IsFreezed())
        --disable_count;

    ++m_steps_num;
    ++m_steps_short_num;
    Device().StatPhysics()->ph_collision.Begin();

    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
#ifdef DEBUG
        debug_output().DBG_ObjBeforeCollision(obj);
#endif
        obj->Collide();
#ifdef DEBUG
        debug_output().DBG_ObjAfterCollision(obj);
#endif
        ++i_object;
    }

    Device().StatPhysics()->ph_collision.End();

#ifdef DEBUG
    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        if (debug_output().ph_dbg_draw_mask().test(phDbgDrawEnabledAABBS))
            debug_output().DBG_DrawPHObject(obj);
        ++i_object;
    }
#endif

    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        ++i_object;

#ifdef DEBUG
        debug_output().DBG_ObjBeforePhTune(obj);
#endif

        obj->PhTune(fixed_step);

#ifdef DEBUG
        debug_output().DBG_ObjeAfterPhTune(obj);
#endif
    }

    for (i_update_object = m_update_objects.begin(); m_update_objects.end() != i_update_object;) {
        CPHUpdateObject* obj = (*i_update_object);
        ++i_update_object;
        obj->PhTune(fixed_step);
    }

    Device().StatPhysics()->ph_core.Begin();

#ifdef DEBUG
    debug_output().dbg_bodies_num() = 0;
    debug_output().dbg_joints_num() = 0;
    debug_output().dbg_islands_num() = 0;
#endif
    //////////////////////////////////////////////////////////////////////
    VERIFY(m_update_callback);
    m_update_callback->update_step();
    //	m_commander						->update();
    //////////////////////////////////////////////////////////////////////
#ifndef DEBUG
    // Written by Ivan Danko, 2026-12-12: step 1.5 (b) - "ph_mt_islands 1": the active islands on the task system
    // ( ph_mt_islands_step above ). The loop below is the body of this "if": the old path, as it was, when the switch
    // is 0, with no workers or with fewer than 2 active islands ( the frozen world of a death or an activation )
    // Створено (Ivan Danko, 2026-12-12): крок 1.5 (b) - "ph_mt_islands 1": активні острови на системі задач
    // ( ph_mt_islands_step вище ). Цикл нижче - тіло цього "if": старий шлях, як був, коли перемикач 0, без робочих
    // потоків або з менш ніж 2 активними островами ( заморожений світ смерті чи активації )
    if (!ph_mt_islands_step(m_objects))
#endif
    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        ++i_object;
#ifdef DEBUG
        if (debug_output().ph_dbg_draw_mask().test(phDbgDrawObjectStatistics)) {
            if (obj->Island().IsActive()) {
                debug_output().dbg_islands_num()++;
                debug_output().dbg_joints_num() += obj->Island().nj;
                debug_output().dbg_bodies_num() += obj->Island().nb;
            }
        }
#endif

#ifdef DEBUG
        debug_output().DBG_ObjBeforeStep(obj);
#endif
        obj->IslandStep(fixed_step);

#ifdef DEBUG
        debug_output().DBG_ObjAfterStep(obj);
#endif
    }

    Device().StatPhysics()->ph_core.End();

    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        ++i_object;
        obj->IslandReinit();

#ifdef DEBUG
        debug_output().DBG_ObjBeforePhDataUpdate(obj);
#endif

        obj->PhDataUpdate(fixed_step);

#ifdef DEBUG
        debug_output().DBG_ObjAfterPhDataUpdate(obj);
#endif

        obj->spatial_move();
    }

    for (i_update_object = m_update_objects.begin(); m_update_objects.end() != i_update_object;) {
        CPHUpdateObject* obj = *i_update_object;
        ++i_update_object;
        obj->PhDataUpdate(fixed_step);
    }

#ifdef DEBUG
    debug_output().dbg_contacts_num() = ContactGroup->num;
#endif
    dJointGroupEmpty(
        ContactGroup); // this is to be called after PhDataUpdate!!!-the order is critical!!!
    ContactFeedBacks.empty();
    ContactEffectors.empty();

    if (physics_step_time_callback) {
        physics_step_time_callback(start_time, start_time + u32(fixed_step * 1000));
        start_time += u32(fixed_step * 1000);
    };
}

void CPHWorld::StepTouch() {
    PH_OBJECT_I i_object;
    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        obj->Collide();

        ++i_object;
    }

    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        ++i_object;
        obj->Island().Enable();
    }
    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        ++i_object;
        obj->IslandReinit();
        obj->spatial_move();
    }
    dJointGroupEmpty(ContactGroup);
    ContactFeedBacks.empty();
    ContactEffectors.empty();
}

u32 CPHWorld::CalcNumSteps(u32 dTime) {
    if (dTime < m_frame_time * 1000)
        return 0;
    u32 res = iCeil((float(dTime) - m_frame_time * 1000) / (fixed_step * 1000));
    //	if (dTime < fixed_step*1000) return 0;
    //	u32 res = iFloor((float(dTime) / 1000 / fixed_step)+0.5f);
    return res;
};

void CPHWorld::FrameStep(dReal step) {
    if (IsFreezed())
        return;

    VERIFY(xr::valid(step));
    step *= phTimefactor;
    // compute contact joints and forces

    // step+=astep;

    // const  dReal k_p=24000000.f;//550000.f;///1000000.f;
    // const dReal k_d=400000.f;
    u32 it_number;
    float frame_time = m_frame_time;
    frame_time += step;
// m_frame_sum+=step;
#ifdef DEBUG
    if (debug_output().ph_dbg_draw_mask().test(phDbgDrawObjectStatistics)) {
        static float dbg_iterations = 0.f;
        dbg_iterations = dbg_iterations * 0.9f + step / fixed_step * 0.1f;
        b_processing = true;
        debug_output().DBG_OutText("phys steps per frame %2.1f", dbg_iterations);
        b_processing = false;
    }
#endif
    if (!(frame_time < fixed_step)) {
        it_number = iFloor(frame_time / fixed_step);
        frame_time -= it_number * fixed_step;
        m_previous_frame_time = m_frame_time;
        m_frame_time = frame_time;
        b_frame_mark = !b_frame_mark;
    } else {
        m_frame_time = frame_time;
        return;
    }
// for(UINT i=0;i<(m_reduce_delay+1);++i)
#ifdef DEBUG
    debug_output().DBG_DrawFrameStart();
    debug_output().DBG_DrawStatBeforeFrameStep();
#endif
    b_processing = true;

    start_time = Device().dwTimeGlobal; // - u32(m_frame_time*1000);
    if (ph_console::g_bDebugDumpPhysicsStep && it_number > 20)
        Msg("!!!TOO MANY PHYSICS STEPS PER FRAME = %d !!!", it_number);
    for (UINT i = 0; i < it_number; ++i)
        Step();
    b_processing = false;
#ifdef DEBUG
    debug_output().DBG_DrawStatAfterFrameStep();
#endif
}

void CPHWorld::AddObject(CPHObject* object) {
    m_objects.push_back(object);
    // xr_list <CPHObject*> ::iterator i= m_objects.end();
    // return (--m_objects.end());
};
void CPHWorld::AddRecentlyDisabled(CPHObject* object) {
    m_recently_disabled_objects.push_back(object);
}
void CPHWorld::RemoveFromRecentlyDisabled(PH_OBJECT_I i) { m_recently_disabled_objects.erase(i); }

void CPHWorld::AddUpdateObject(CPHUpdateObject* object) {
    //.	if(object->IsFreezed())m_freezed_update_objects.erase(i);
    m_update_objects.push_back(object);
}

void CPHWorld::RemoveUpdateObject(PH_UPDATE_OBJECT_I i) { m_update_objects.erase(i); }

void CPHWorld::RemoveObject(PH_OBJECT_I i) { m_objects.erase((i)); };

void CPHWorld::AddFreezedObject(CPHObject* obj) { m_freezed_objects.push_back(obj); }

void CPHWorld::RemoveFreezedObject(PH_OBJECT_I i) { m_freezed_objects.erase(i); }
void CPHWorld::Freeze() {
    R_ASSERT2(!b_world_freezed, "already freezed!!!");
    m_freezed_objects.move_items(m_objects);

    PH_OBJECT_I iter = m_freezed_objects.begin(), e = m_freezed_objects.end();

    for (; e != iter; ++iter)
        (*iter)->FreezeContent();

    m_freezed_update_objects.move_items(m_update_objects);

    b_world_freezed = true;
}
void CPHWorld::UnFreeze() {
    R_ASSERT2(b_world_freezed, "is not freezed!!!");
    PH_OBJECT_I iter = m_freezed_objects.begin(), e = m_freezed_objects.end();
    for (; e != iter; ++iter)
        (*iter)->UnFreezeContent();

    m_objects.move_items(m_freezed_objects);

    m_update_objects.move_items(m_freezed_update_objects);
    b_world_freezed = false;
}
bool CPHWorld::IsFreezed() { return b_world_freezed; }

void CPHWorld::CutVelocity(float l_limit, float a_limit) {
    PH_OBJECT_I i_object;
    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        obj->CutVelocity(l_limit, a_limit);
        ++i_object;
    }
}
void CPHWorld::NetRelcase(CPhysicsShell* s) {
    /*
            CPHReqComparerHasShell c(s);
            m_commander->remove_calls(&c);
    */
    VERIFY(m_update_callback);
    m_update_callback->phys_shell_relcase(s);
    PH_UPDATE_OBJECT_I i_update_object;
    for (i_update_object = m_update_objects.begin(); m_update_objects.end() != i_update_object;) {
        CPHUpdateObject* obj = (*i_update_object);
        ++i_update_object;
        obj->NetRelcase(s);
        // obj->PhTune(fixed_step);
    }
}
/*
void CPHWorld::AddCall(CPHCondition*c,CPHAction*a)
{
        m_commander->add_call(c,a);
}
*/
u16 CPHWorld::ObjectsNumber() { return m_objects.count(); }
u16 CPHWorld::UpdateObjectsNumber() { return m_update_objects.count(); }
void CPHWorld::GetState(V_PH_WORLD_STATE& state) {
    state.clear();
    PH_OBJECT_I i_object;
    for (i_object = m_objects.begin(); m_objects.end() != i_object;) {
        CPHObject* obj = (*i_object);
        const u16 els = obj->get_elements_number();
        for (u16 i = 0; els > i; ++i) {
            std::pair<CPHSynchronize*, SPHNetState> s;
            s.first = obj->get_element_sync(i);
            s.first->get_State(s.second);
            state.push_back(s);
        }
        ++i_object;
    }
}

void CPHWorld::StepNumIterations(int num_it) { dWorldSetQuickStepNumIterations(NULL, num_it); }