#include "stdafx.h"
#include "xrSheduler.h"
#include "xr_object.h"
// Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the frame parts
// Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини кадру
#include "frame_parts.h"

//#define DEBUG_SCHEDULER

float psShedulerCurrent = 10.f;
float psShedulerTarget = 10.f;
const float psShedulerReaction = 0.1f;
BOOL g_bSheduleInProgress = FALSE;
// Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - the console command ( xr_ioc_cmd.cpp ) and the strings'
// hold of xrCore ( xrstring.cpp: not 0 = str_container::clean() frees nothing; set once, never cleared )
// Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - команда консолі ( xr_ioc_cmd.cpp ) і утримання рядків
// xrCore ( xrstring.cpp: не 0 = str_container::clean() нічого не звільняє; задається раз і не скидається )
extern int ps_mt_scheduler;
XRCORE_API extern int g_str_container_hold;

//-------------------------------------------------------------------------------------
void CSheduler::Initialize() {
    m_current_step_obj = NULL;
    m_processing_now = false;
}

void CSheduler::Destroy() {
    internal_Registration();

    for (u32 it = 0; it < Items.size(); it++) {
        if (0 == Items[it].Object) {
            Items.erase(Items.begin() + it);
            it--;
        }
    }
#ifdef DEBUG
    if (!Items.empty()) {
        string1024 _objects;
        _objects[0] = 0;

        Msg("! Sheduler work-list is not empty");
        for (u32 it = 0; it < Items.size(); it++)
            Msg("%s", Items[it].Object->shedule_Name().c_str());
    }
#endif // DEBUG
    ItemsRT.clear();
    Items.clear();
    ItemsProcessed.clear();
    Registration.clear();
    // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - and the main thread's queue ( empty with 0 )
    // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - і черга головного потоку ( з 0 порожня )
    ItemsMain.clear();
}

void CSheduler::internal_Registration() {
    for (u32 it = 0; it < Registration.size(); it++) {
        ItemReg& R = Registration[it];
        if (R.OP) {
            // register
            // search for paired "unregister"
            BOOL bFoundAndErased = FALSE;
            for (u32 pair = it + 1; pair < Registration.size(); pair++) {
                ItemReg& R_pair = Registration[pair];
                if ((!R_pair.OP) && (R_pair.Object == R.Object)) {
                    bFoundAndErased = TRUE;
                    Registration.erase(Registration.begin() + pair);
                    break;
                }
            }

            // register if non-paired
            if (!bFoundAndErased) {
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal register [%s][%x][%s]", *R.Object->shedule_Name(),
                    R.Object, R.RT ? "true" : "false");
#endif // DEBUG_SCHEDULER
                internal_Register(R.Object, R.RT);
            }
#ifdef DEBUG_SCHEDULER
            else
                Msg("SCHEDULER: internal register skipped, because unregister found [%s][%x][%s]",
                    "unknown", R.Object, R.RT ? "true" : "false");
#endif // DEBUG_SCHEDULER
        } else {
            // unregister
            internal_Unregister(R.Object, R.RT);
        }
    }
    Registration.clear();
}

void CSheduler::internal_Register(ISheduled* O, BOOL RT) {
    VERIFY(!O->shedule.b_locked);
    if (RT) {
        // Fill item structure
        Item TNext;
        TNext.dwTimeForExecute = Device.dwTimeGlobal;
        TNext.dwTimeOfLastExecute = Device.dwTimeGlobal;
        TNext.Object = O;
        TNext.scheduled_name = O->shedule_Name();
        O->shedule.b_RT = TRUE;

        ItemsRT.push_back(TNext);
    } else {
        // Fill item structure
        Item TNext;
        TNext.dwTimeForExecute = Device.dwTimeGlobal;
        TNext.dwTimeOfLastExecute = Device.dwTimeGlobal;
        TNext.Object = O;
        TNext.scheduled_name = O->shedule_Name();
        O->shedule.b_RT = FALSE;

        // Insert into priority Queue
        // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - with 1 / 2 an object that stays on the main
        // thread ( ISheduled.h b_main: the particles ) goes to the main thread's queue
        // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - з 1 / 2 об'єкт, що лишається в головному
        // потоці ( ISheduled.h b_main: частинки ), іде до черги головного потоку
        if (m_mt_mode > 0 && O->shedule.b_main)
            mt_HeapPush(ItemsMain, TNext);
        else
            Push(TNext);
    }
}

bool CSheduler::internal_Unregister(ISheduled* O, BOOL RT, bool warn_on_not_found) {
    // the object may be already dead
    // VERIFY	(!O->shedule.b_locked)	;
    if (RT) {
        for (u32 i = 0; i < ItemsRT.size(); i++) {
            if (ItemsRT[i].Object == O) {
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal unregister [%s][%x][%s]", "unknown", O, "true");
#endif // DEBUG_SCHEDULER
                ItemsRT.erase(ItemsRT.begin() + i);
                return (true);
            }
        }
    } else {
        for (u32 i = 0; i < Items.size(); i++) {
            if (Items[i].Object == O) {
#ifdef DEBUG_SCHEDULER
                Msg("SCHEDULER: internal unregister [%s][%x][%s]", *Items[i].scheduled_name, O,
                    "false");
#endif // DEBUG_SCHEDULER
                Items[i].Object = NULL;
                return (true);
            }
        }
        // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - and the main thread's queue ( empty with 0 )
        // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - і черга головного потоку ( з 0 порожня )
        for (u32 i = 0; i < ItemsMain.size(); i++) {
            if (ItemsMain[i].Object == O) {
                ItemsMain[i].Object = NULL;
                return (true);
            }
        }
    }
    if (m_current_step_obj == O) {
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: internal unregister (self unregistering) [%x][%s]", O, "false");
#endif // DEBUG_SCHEDULER

        m_current_step_obj = NULL;
        return true;
    }

#ifdef DEBUG
    if (warn_on_not_found)
        Msg("! scheduled object %s tries to unregister but is not registered", *O->shedule_Name());
#endif // DEBUG

    return (false);
}

#ifdef DEBUG
bool CSheduler::Registered(ISheduled* object) const {
    u32 count = 0;
    typedef xr_vector<Item> ITEMS;

    {
        ITEMS::const_iterator I = ItemsRT.begin();
        ITEMS::const_iterator E = ItemsRT.end();
        for (; I != E; ++I)
            if ((*I).Object == object) {
                //				Msg				("0x%8x found in
                //RT",object);
                count = 1;
                break;
            }
    }
    {
        ITEMS::const_iterator I = Items.begin();
        ITEMS::const_iterator E = Items.end();
        for (; I != E; ++I)
            if ((*I).Object == object) {
                //				Msg				("0x%8x found in
                //non-RT",object);
                VERIFY(!count);
                count = 1;
                break;
            }
    }

    // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - the main thread's queue ( 1 / 2 )
    // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - черга головного потоку ( 1 / 2 )
    {
        ITEMS::const_iterator I = ItemsMain.begin();
        ITEMS::const_iterator E = ItemsMain.end();
        for (; I != E; ++I)
            if ((*I).Object == object) {
                VERIFY(!count);
                count = 1;
                break;
            }
    }

    {
        ITEMS::const_iterator I = ItemsProcessed.begin();
        ITEMS::const_iterator E = ItemsProcessed.end();
        for (; I != E; ++I)
            if ((*I).Object == object) {
                //				Msg				("0x%8x found in process
                //items",object);
                VERIFY(!count);
                count = 1;
                break;
            }
    }

    typedef xr_vector<ItemReg> ITEMS_REG;
    ITEMS_REG::const_iterator I = Registration.begin();
    ITEMS_REG::const_iterator E = Registration.end();
    for (; I != E; ++I) {
        if ((*I).Object == object) {
            if ((*I).OP) {
                //				Msg				("0x%8x found in registration
                //on register",object);
                VERIFY(!count);
                ++count;
            } else {
                //				Msg				("0x%8x found in registration
                //on UNregister",object);
                VERIFY(count == 1);
                --count;
            }
        }
    }

    if (!count && (m_current_step_obj == object)) {
        VERIFY2(m_processing_now,
                "trying to unregister self unregistering object while not processing now");
        count = 1;
    }
    VERIFY(!count || (count == 1));
    return (count == 1);
}
#endif // DEBUG

void CSheduler::Register(ISheduled* A, BOOL RT) {
    VERIFY(!Registered(A));

    ItemReg R;
    R.OP = TRUE;
    R.RT = RT;
    R.Object = A;
    R.Object->shedule.b_RT = RT;

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: register [%s][%x]", *A->shedule_Name(), A);
#endif // DEBUG_SCHEDULER

    // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - under its lock: with 1 / 2 any thread may register
    // ( a particle that an NPC's script starts on the secondary thread ); with 0 no thread waits for the lock
    // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - під своїм замком: з 1 / 2 будь-який потік може
    // реєструвати ( частинку, яку скрипт NPC запускає в другому потоці ); з 0 жоден потік не чекає на замок
    std::lock_guard<std::mutex> lock(m_reg_lock);
    Registration.push_back(R);
}

void CSheduler::Unregister(ISheduled* A) {
    VERIFY(Registered(A));

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: unregister [%s][%x]", *A->shedule_Name(), A);
#endif // DEBUG_SCHEDULER

    // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - with 1 / 2 any thread may unregister
    // ( mt_Unregister )
    // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - з 1 / 2 будь-який потік може знімати з реєстрації
    // ( mt_Unregister )
    if (m_mt_mode > 0) {
        mt_Unregister(A);
        return;
    }
    if (m_processing_now) {
        if (internal_Unregister(A, A->shedule.b_RT, false))
            return;
    }

    ItemReg R;
    R.OP = FALSE;
    R.RT = A->shedule.b_RT;
    R.Object = A;

    Registration.push_back(R);
}

void CSheduler::EnsureOrder(ISheduled* Before, ISheduled* After) {
    VERIFY(Before->shedule.b_RT && After->shedule.b_RT);

    for (u32 i = 0; i < ItemsRT.size(); i++) {
        if (ItemsRT[i].Object == After) {
            Item A = ItemsRT[i];
            ItemsRT.erase(ItemsRT.begin() + i);
            ItemsRT.push_back(A);
            return;
        }
    }
}

void CSheduler::Push(Item& I) {
    Items.push_back(I);
    std::push_heap(Items.begin(), Items.end());
}

void CSheduler::Pop() {
    std::pop_heap(Items.begin(), Items.end());
    Items.pop_back();
}

void CSheduler::ProcessStep() {
    // Normal priority
    u32 dwTime = Device.dwTimeGlobal;
    CTimer eTimer;
    for (int i = 0; !Items.empty() && Top().dwTimeForExecute < dwTime; ++i) {
        u32 delta_ms = dwTime - Top().dwTimeForExecute;

        // Update
        Item T = Top();
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: process step [%s][%x][false]", *T.scheduled_name, T.Object);
#endif // DEBUG_SCHEDULER
        u32 Elapsed = dwTime - T.dwTimeOfLastExecute;
        bool condition;

        condition = (NULL == T.Object || !T.Object->shedule_Needed());
        if (condition) {
// Erase element
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister [%s][%x][%s]", *T.scheduled_name, T.Object, "false");
#endif      // DEBUG_SCHEDULER
            //			if (T.Object)
            //				Msg					("0x%08x UNREGISTERS because shedule_Needed() returned
            //false",T.Object); 			else 				Msg
            //("UNREGISTERS unknown object");
            Pop();
            continue;
        }

        // Insert into priority Queue
        Pop();

// Real update call
// Msg						("------- %d:",Device.dwFrame);
#ifdef DEBUG
        T.Object->dbg_startframe = Device.dwFrame;
        eTimer.Start();
//		LPCSTR		_obj_name		= T.Object->shedule_Name().c_str();
#endif // DEBUG

        // Calc next update interval
        u32 dwMin = std::max(u32(30), T.Object->shedule.t_min);
        u32 dwMax = (1000 + T.Object->shedule.t_max) / 2;
        float scale = T.Object->shedule_Scale();
        u32 dwUpdate = dwMin + iFloor(float(dwMax - dwMin) * scale);
        clamp(dwUpdate, u32(std::max(dwMin, u32(20))), dwMax);

        m_current_step_obj = T.Object;
        //			try {
        // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - each object's time for the slowest
        // one of the frame; T is a copy, its name stays valid
        // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - час кожного об'єкта для
        // найповільнішого за кадр; T - копія, її ім'я лишається дійсним
        const u64 fp_object_start = frame_part_begin();
        T.Object->shedule_Update(
            clampr(Elapsed, u32(1), u32(std::max(u32(T.Object->shedule.t_max), u32(1000)))));
        if (fp_object_start)
            frame_stats_object(0, frame_part_now() - fp_object_start, *T.scheduled_name);
        if (!m_current_step_obj) {
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister (self unregistering) [%s][%x][%s]",
                *T.scheduled_name, T.Object, "false");
#endif // DEBUG_SCHEDULER
            continue;
        }
//			} catch (...) {
#ifdef DEBUG
//				Msg		("! xrSheduler: object '%s' raised an exception",
//_obj_name); 				throw	;
#endif  // DEBUG
        //			}
        m_current_step_obj = NULL;

#ifdef DEBUG
//		u32	execTime				= eTimer.GetElapsed_ms		();
#endif // DEBUG

        // Fill item structure
        Item TNext;
        TNext.dwTimeForExecute = dwTime + dwUpdate;
        TNext.dwTimeOfLastExecute = dwTime;
        TNext.Object = T.Object;
        TNext.scheduled_name = T.Object->shedule_Name();
        ItemsProcessed.push_back(TNext);

#ifdef DEBUG
        //		u32	execTime				= eTimer.GetElapsed_ms
        //();
        // VERIFY3					(T.Object->dbg_update_shedule ==
        // T.Object->dbg_startframe, "Broken sequence of calls to 'shedule_Update'", _obj_name );
        if (delta_ms > 3 * dwUpdate) {
            // Msg	("! xrSheduler: failed to shedule object [%s] (%dms)",	_obj_name, delta_ms
            // );
        }
//		if (execTime> 15)			{
//			Msg	("* xrSheduler: too much time consumed by object [%s] (%dms)",
//_obj_name, execTime	);
//		}
#endif // DEBUG

        //
        if ((i % 3) != (3 - 1))
            continue;

        if (Device.dwPrecacheFrame == 0 && CPU::QPC() > cycles_limit) {
            // we have maxed out the load - increase heap
            psShedulerTarget += (psShedulerReaction * 3);
            break;
        }
    }

    // Push "processed" back
    while (ItemsProcessed.size()) {
        Push(ItemsProcessed.back());
        ItemsProcessed.pop_back();
    }

    // always try to decrease target
    psShedulerTarget -= psShedulerReaction;
}
/*
void CSheduler::Switch				()
{
        if (fibered)
        {
                fibered						= FALSE;
                SwitchToFiber				(fiber_main);
        }
}
*/
void CSheduler::Update() {
    // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - with 1 / 2 the frame goes the new way ( mt_Update );
    // with 0 the code below runs as before
    // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - з 1 / 2 кадр іде новим шляхом ( mt_Update ); з 0
    // код нижче виконується як раніше
    if (mt_Update())
        return;
    R_ASSERT(Device.Statistic);
    // Initialize
    Device.Statistic->Sheduler.Begin();
    // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the whole scheduler as a part
    // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - увесь планувальник як частина
    frame_part_scope fp_scheduler(FP_SCHEDULER);
    cycles_start = CPU::QPC();
    cycles_limit = CPU::qpc_freq * u64(iCeil(psShedulerCurrent)) / 1000i64 + cycles_start;
    internal_Registration();
    g_bSheduleInProgress = TRUE;

#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: PROCESS STEP %d", Device.dwFrame);
#endif // DEBUG_SCHEDULER
    // Realtime priority
    m_processing_now = true;
    u32 dwTime = Device.dwTimeGlobal;
    for (u32 it = 0; it < ItemsRT.size(); it++) {
        Item& T = ItemsRT[it];
        R_ASSERT(T.Object);
#ifdef DEBUG_SCHEDULER
        Msg("SCHEDULER: process step [%s][%x][true]", *T.Object->shedule_Name(), T.Object);
#endif // DEBUG_SCHEDULER
        if (!T.Object->shedule_Needed()) {
#ifdef DEBUG_SCHEDULER
            Msg("SCHEDULER: process unregister [%s][%x][%s]", *T.Object->shedule_Name(), T.Object,
                "false");
#endif // DEBUG_SCHEDULER
            T.dwTimeOfLastExecute = dwTime;
            continue;
        }

        u32 Elapsed = dwTime - T.dwTimeOfLastExecute;
#ifdef DEBUG
        VERIFY(T.Object->dbg_startframe != Device.dwFrame);
        T.Object->dbg_startframe = Device.dwFrame;
#endif
        // Edited by Ivan Danko, 2026-11-14: item 9 "full measurement" - the realtime object's time; the item
        // may move while the object updates, so its name is copied first
        // Змінено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - час об'єкта реального часу; запис
        // може зсунутися, поки об'єкт оновлюється, тому його ім'я копіюється заздалегідь
        const u64 fp_object_start = frame_part_begin();
        const shared_str fp_object_name = fp_object_start ? T.scheduled_name : shared_str();
        T.Object->shedule_Update(Elapsed);
        if (fp_object_start)
            frame_stats_object(0, frame_part_now() - fp_object_start, *fp_object_name);
        T.dwTimeOfLastExecute = dwTime;
    }

    // Normal (sheduled)
    ProcessStep();
    m_processing_now = false;
#ifdef DEBUG_SCHEDULER
    Msg("SCHEDULER: PROCESS STEP FINISHED %d", Device.dwFrame);
#endif // DEBUG_SCHEDULER
    clamp(psShedulerTarget, 3.f, 66.f);
    psShedulerCurrent = 0.9f * psShedulerCurrent + 0.1f * psShedulerTarget;
    Device.Statistic->fShedulerLoad = psShedulerCurrent;

    // Finalize
    g_bSheduleInProgress = FALSE;
    internal_Registration();
    Device.Statistic->Sheduler.End();
}

//-------------------------------------------------------------------------------------
// Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" - Update() split in two, the Monolith MT way ( MT
// xrSheduler.cpp: UpdateInit + UpdateRT here on the main thread, UpdateDeferred + UpdateFinalize on the secondary
// thread while the main thread draws ). Where it differs from MT, the reason:
// - the secondary thread's part starts with the queue of registrations ( B1: an object destroyed on the main thread
//   after Update() leaves the queues before any update of that part; MT moved the destroy instead );
// - Unregister knows the thread: it waits only while another thread updates the same object ( MT: a wait with no
//   thread check ); the queue keeps our pairs of register / unregister ( MT keeps the last one only );
// - the secondary thread checks its time after each object ( MT: each 8th ); with 2 its time is the room the last
//   frame's render left it ( MT: the one-thread budget );
// - the particles stay on the main thread ( ISheduled.h b_main ): the render's particle worker updates them too.
// Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" - Update(), поділений надвоє, як у Monolith MT ( MT
// xrSheduler.cpp: UpdateInit + UpdateRT тут, у головному потоці, UpdateDeferred + UpdateFinalize - у другому
// потоці, поки головний потік малює ). Де код відрізняється від MT, причина:
// - частина другого потоку починається з черги реєстрацій ( B1: об'єкт, знищений у головному потоці після
//   Update(), виходить із черг до будь-якого оновлення цієї частини; MT натомість переніс знищення );
// - Unregister знає потік: він чекає лише тоді, коли інший потік оновлює той самий об'єкт ( MT: очікування без
//   перевірки потоку ); черга зберігає наші пари реєстрації й зняття ( MT зберігає лише останню дію );
// - другий потік перевіряє свій час після кожного об'єкта ( MT: після кожного 8-го ); з 2 його час - це місце, яке
//   йому залишив рендер попереднього кадру ( MT: бюджет одного потоку );
// - частинки лишаються в головному потоці ( ISheduled.h b_main ): потік частинок рендера теж їх оновлює.

// a push into one of the queues ( Push is the common queue's )
// додавання до однієї з черг ( Push - для спільної черги )
void CSheduler::mt_HeapPush(xr_vector<Item>& heap, Item& I) {
    heap.push_back(I);
    std::push_heap(heap.begin(), heap.end());
}

// the queue of registrations with the pairs of internal_Registration ( a register that an unregister of the same
// object follows is dropped with it ). The caller holds m_items_lock: an Unregister that goes into the queue does so
// under the same lock ( mt_Unregister ), so no pass misses it.
// черга реєстрацій з парами internal_Registration ( реєстрація, за якою йде зняття того самого об'єкта, відкидається
// разом із ним ). Той, хто викликає, тримає m_items_lock: Unregister, що йде до черги, робить це під тим самим
// замком ( mt_Unregister ), тож жоден прохід його не пропускає.
void CSheduler::mt_RegistrationLocked() {
    {
        std::lock_guard<std::mutex> lock(m_reg_lock);
        m_reg_work.swap(Registration);
    }
    for (u32 it = 0; it < m_reg_work.size(); it++) {
        ItemReg& R = m_reg_work[it];
        if (R.OP) {
            BOOL bFoundAndErased = FALSE;
            for (u32 pair = it + 1; pair < m_reg_work.size(); pair++) {
                ItemReg& R_pair = m_reg_work[pair];
                if ((!R_pair.OP) && (R_pair.Object == R.Object)) {
                    bFoundAndErased = TRUE;
                    m_reg_work.erase(m_reg_work.begin() + pair);
                    break;
                }
            }
            if (!bFoundAndErased)
                internal_Register(R.Object, R.RT);
        } else
            internal_Unregister(R.Object, R.RT);
    }
    m_reg_work.clear();
}

// main thread, the start of Update(): false = 0, the old Update() runs. Else the main thread's part of this frame,
// UpdateInit + UpdateRT of MT: the queue of registrations, the realtime objects ( the loop of Update() ), the objects
// that stay on the main thread ( the time check of ProcessStep, the target unchanged ); then the secondary thread's
// part is due ( mt_DeferredRun ). With 2 its time is the last frame's render minus the secondary thread's other work,
// 3..66 ms ( the clamp of Update() ). From the first frame of 1 / 2 the strings stay to the end of the run
// ( xrstring.cpp ). A part the secondary thread did not run runs here first ( a guard: on_idle runs the part in each
// frame that ran Update() ).
// головний потік, початок Update(): false = 0, виконується старий Update(). Інакше - частина цього кадру для
// головного потоку, UpdateInit + UpdateRT з MT: черга реєстрацій, об'єкти реального часу ( цикл Update() ), об'єкти,
// що лишаються в головному потоці ( перевірка часу з ProcessStep, ціль не змінюється ); потім настає черга частини
// другого потоку ( mt_DeferredRun ). З 2 її час - рендер попереднього кадру мінус інша робота другого потоку,
// 3..66 мс ( обмеження з Update() ). З першого кадру 1 / 2 рядки лишаються до кінця роботи гри ( xrstring.cpp ).
// Частина, яку другий потік не виконав, виконується тут першою ( захист: on_idle виконує цю частину в кожному кадрі,
// де був Update() ).
bool CSheduler::mt_Update() {
    const int mode = ps_mt_scheduler;
    if (m_deferred_pending)
        mt_DeferredRun();
    if (mode != m_mt_mode)
        mt_SwitchMode(mode);
    if (mode <= 0)
        return false;
    g_str_container_hold = 1;
    R_ASSERT(Device.Statistic);
    Device.Statistic->Sheduler.Begin();
    {
        frame_part_scope fp_scheduler(FP_SCHEDULER);
        cycles_start = CPU::QPC();
        cycles_limit = CPU::qpc_freq * u64(iCeil(psShedulerCurrent)) / 1000i64 + cycles_start;
        {
            std::lock_guard<std::mutex> lock(m_items_lock);
            mt_RegistrationLocked();
            m_processing_now = true;
            m_step_thread = GetCurrentThreadId();
        }
        u32 dwTime = Device.dwTimeGlobal;
        for (u32 it = 0; it < ItemsRT.size(); it++) {
            Item& T = ItemsRT[it];
            R_ASSERT(T.Object);
            if (!T.Object->shedule_Needed()) {
                T.dwTimeOfLastExecute = dwTime;
                continue;
            }
            u32 Elapsed = dwTime - T.dwTimeOfLastExecute;
#ifdef DEBUG
            VERIFY(T.Object->dbg_startframe != Device.dwFrame);
            T.Object->dbg_startframe = Device.dwFrame;
#endif
            const u64 fp_object_start = frame_part_begin();
            const shared_str fp_object_name = fp_object_start ? T.scheduled_name : shared_str();
            T.Object->shedule_Update(Elapsed);
            if (fp_object_start)
                frame_stats_object(0, frame_part_now() - fp_object_start, *fp_object_name);
            T.dwTimeOfLastExecute = dwTime;
        }
        mt_Step(ItemsMain, cycles_limit, false);
        std::lock_guard<std::mutex> lock(m_items_lock);
        m_processing_now = false;
    }
    Device.Statistic->fShedulerLoad = psShedulerCurrent;
    Device.Statistic->Sheduler.End();
    if (mode == 2) {
        const double k = 1000.0 / double(CPU::qpc_freq);
        float budget = float(double(m_window_ticks) * k - double(m_other_ticks) * k);
        clamp(budget, 3.f, 66.f);
        m_deferred_budget_ms = budget;
    }
    m_deferred_pending = true;
    return true;
}

// main thread, at Update() while the secondary thread waits: the mode changes ( and the first frame: -1 -> the
// mode ). Between 0 and 1 / 2 the objects move between the two queues; the queue of registrations goes first, so every
// object left in the queues is alive. One line in the log: "* mt_scheduler N".
// головний потік, в Update(), поки другий потік чекає: режим змінюється ( і перший кадр: -1 -> режим ). Між 0 і
// 1 / 2 об'єкти переходять між двома чергами; спершу йде черга реєстрацій, тож кожен об'єкт, що лишився в чергах,
// живий. Один рядок у журналі: "* mt_scheduler N".
void CSheduler::mt_SwitchMode(int mode) {
    {
        std::lock_guard<std::mutex> lock(m_items_lock);
        const bool was_split = m_mt_mode > 0;
        m_mt_mode = mode;
        if (was_split != (mode > 0)) {
            mt_RegistrationLocked();
            xr_vector<Item> all;
            all.swap(Items);
            for (u32 i = 0; i < ItemsMain.size(); i++)
                all.push_back(ItemsMain[i]);
            ItemsMain.clear();
            for (u32 i = 0; i < all.size(); i++) {
                if (mode > 0 && all[i].Object && all[i].Object->shedule.b_main)
                    mt_HeapPush(ItemsMain, all[i]);
                else
                    Push(all[i]);
            }
        }
    }
    Msg("* mt_scheduler %d", mode);
}

// the secondary thread ( device.cpp mt_Thread, while the main thread draws ) or, when it missed the frame, the main
// thread after the join ( the fallback ): UpdateDeferred + UpdateFinalize of MT. Once for each mt_Update that asked
// for it: the queue of registrations first ( B1 ), the common queue with the time check after each object, the
// target and the current time of Update(), the queue of registrations again.
// другий потік ( device.cpp mt_Thread, поки головний потік малює ) або, коли він пропустив кадр, головний потік
// після приєднання ( запасний шлях ): UpdateDeferred + UpdateFinalize з MT. Раз на кожен mt_Update, що його попросив:
// спершу черга реєстрацій ( B1 ), спільна черга з перевіркою часу після кожного об'єкта, ціль і поточний час з
// Update(), знову черга реєстрацій.
void CSheduler::mt_DeferredRun() {
    if (!m_deferred_pending)
        return;
    m_deferred_pending = false;
    frame_part_scope fp_scheduler(FP_SCHEDULER);
    const float ms = m_mt_mode == 2 ? m_deferred_budget_ms : psShedulerCurrent;
    const u64 limit = CPU::qpc_freq * u64(iCeil(ms)) / 1000i64 + frame_part_now();
    {
        std::lock_guard<std::mutex> lock(m_items_lock);
        mt_RegistrationLocked();
        m_processing_now = true;
        m_step_thread = GetCurrentThreadId();
    }
    mt_Step(Items, limit, true);
    std::lock_guard<std::mutex> lock(m_items_lock);
    m_processing_now = false;
    clamp(psShedulerTarget, 3.f, 66.f);
    psShedulerCurrent = 0.9f * psShedulerCurrent + 0.1f * psShedulerTarget;
    mt_RegistrationLocked();
}

// one pass over a queue: ProcessStep with m_items_lock around each object's queue work, never around its update.
// The object's pointer goes to m_current_step_obj under the same lock as its pop, so another thread's Unregister of
// it waits until its update ends ( mt_Unregister ). deferred: the secondary thread's part - the time after each
// object and the target of ProcessStep; else the main thread's part - the time after each 3rd object, the target
// unchanged.
// один прохід черги: ProcessStep з m_items_lock навколо роботи з чергою для кожного об'єкта, ніколи навколо його
// оновлення. Вказівник об'єкта йде до m_current_step_obj під тим самим замком, що і його вилучення, тож Unregister
// цього об'єкта з іншого потоку чекає, поки його оновлення не закінчиться ( mt_Unregister ). deferred: частина
// другого потоку - час після кожного об'єкта й ціль з ProcessStep; інакше - частина головного потоку: час після
// кожного 3-го об'єкта, ціль не змінюється.
void CSheduler::mt_Step(xr_vector<Item>& heap, u64 limit, bool deferred) {
    const u32 dwTime = Device.dwTimeGlobal;
    for (int i = 0;; ++i) {
        Item T;
        {
            std::lock_guard<std::mutex> lock(m_items_lock);
            if (heap.empty() || heap.front().dwTimeForExecute >= dwTime)
                break;
            T = heap.front();
            std::pop_heap(heap.begin(), heap.end());
            heap.pop_back();
            m_current_step_obj = T.Object;
        }
        if (NULL == T.Object || !T.Object->shedule_Needed()) {
            std::lock_guard<std::mutex> lock(m_items_lock);
            m_current_step_obj = NULL;
            continue;
        }
#ifdef DEBUG
        T.Object->dbg_startframe = Device.dwFrame;
#endif
        u32 Elapsed = dwTime - T.dwTimeOfLastExecute;
        u32 dwMin = std::max(u32(30), T.Object->shedule.t_min);
        u32 dwMax = (1000 + T.Object->shedule.t_max) / 2;
        float scale = T.Object->shedule_Scale();
        u32 dwUpdate = dwMin + iFloor(float(dwMax - dwMin) * scale);
        clamp(dwUpdate, u32(std::max(dwMin, u32(20))), dwMax);

        const u64 fp_object_start = frame_part_begin();
        T.Object->shedule_Update(
            clampr(Elapsed, u32(1), u32(std::max(u32(T.Object->shedule.t_max), u32(1000)))));
        if (fp_object_start)
            frame_stats_object(0, frame_part_now() - fp_object_start, *T.scheduled_name);
        {
            std::lock_guard<std::mutex> lock(m_items_lock);
            if (!m_current_step_obj)
                continue;
        }
        Item TNext;
        TNext.dwTimeForExecute = dwTime + dwUpdate;
        TNext.dwTimeOfLastExecute = dwTime;
        TNext.Object = T.Object;
        TNext.scheduled_name = T.Object->shedule_Name();
        {
            std::lock_guard<std::mutex> lock(m_items_lock);
            m_current_step_obj = NULL;
            ItemsProcessed.push_back(TNext);
        }
        if (deferred) {
            if (Device.dwPrecacheFrame == 0 && frame_part_now() > limit) {
                psShedulerTarget += (psShedulerReaction * 3);
                break;
            }
        } else if ((i % 3) == (3 - 1) && Device.dwPrecacheFrame == 0 && CPU::QPC() > limit)
            break;
    }
    std::lock_guard<std::mutex> lock(m_items_lock);
    while (ItemsProcessed.size()) {
        mt_HeapPush(heap, ItemsProcessed.back());
        ItemsProcessed.pop_back();
    }
    if (deferred)
        psShedulerTarget -= psShedulerReaction;
}

// Unregister with 1 / 2, from any thread. While another thread updates this object, it waits for the end of that
// update ( MT: xrSpinWait ). Then as in Unregister: at once, while a pass runs and the object is in a queue; else into
// the queue of registrations, under m_items_lock, so the next pass applies it before its first update.
// Unregister з 1 / 2, з будь-якого потоку. Поки інший потік оновлює цей об'єкт, він чекає кінця того оновлення ( MT:
// xrSpinWait ). Далі як в Unregister: одразу, поки йде прохід і об'єкт є в черзі; інакше - до черги реєстрацій, під
// m_items_lock, тож наступний прохід застосує це до свого першого оновлення.
void CSheduler::mt_Unregister(ISheduled* A) {
    const u32 me = GetCurrentThreadId();
    for (u32 spin = 0;; ++spin) {
        {
            std::lock_guard<std::mutex> lock(m_items_lock);
            if (!m_processing_now || m_current_step_obj != A || m_step_thread == me) {
                if (m_processing_now && internal_Unregister(A, A->shedule.b_RT, false))
                    return;
                ItemReg R;
                R.OP = FALSE;
                R.RT = A->shedule.b_RT;
                R.Object = A;
                std::lock_guard<std::mutex> lock_reg(m_reg_lock);
                Registration.push_back(R);
                return;
            }
        }
        if (spin < 64)
            YieldProcessor();
        else
            SwitchToThread();
    }
}

// device.cpp on_idle: the secondary thread is released, the render starts ( 1 / 2 ); the ray tests take the bones as
// they are from here ( mt_skip_bones, xr_collide_form.cpp )
// device.cpp on_idle: другий потік відпущено, рендер починається ( 1 / 2 ); звідси перевірки променем беруть кістки
// такими, як вони є ( mt_skip_bones, xr_collide_form.cpp )
void CSheduler::mt_WindowOpen() {
    if (m_mt_mode <= 0)
        return;
    m_window_start = frame_part_now();
    m_window_open = true;
}

// device.cpp on_idle: the render is done, the join starts: the render's time ( 2 uses it in the next frame )
// device.cpp on_idle: рендер завершено, приєднання починається: час рендера ( 2 бере його в наступному кадрі )
void CSheduler::mt_WindowDrawn() {
    if (m_window_open)
        m_window_ticks = frame_part_now() - m_window_start;
}

// device.cpp on_idle: the secondary thread is joined
// device.cpp on_idle: другий потік приєднано
void CSheduler::mt_WindowClose() { m_window_open = false; }

// device.cpp mt_Thread: the secondary thread's work after the scheduler, up to the Lua collector, from start to now
// ( 2: the room the scheduler leaves to it )
// device.cpp mt_Thread: робота другого потоку після планувальника, до збирача Lua, від start до зараз ( 2: місце,
// яке планувальник їй лишає )
void CSheduler::mt_OtherDone(u64 start) { m_other_ticks = frame_part_now() - start; }
