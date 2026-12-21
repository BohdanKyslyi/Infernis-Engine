//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonCustom.h"

extern int psSkeletonUpdate;

#if RENDER == R_R4
// Item 9 stage C ( measure the bones before moving them, 2026-11-12 ): the main thread's
// CalculateBones time for "cpu_frame_stats 1" ( xrEngine\device.cpp ). A nested call ( one
// CalculateBones inside another ) is counted once, in the outer one.
#include <chrono>
ENGINE_API bool frame_stats_bones_on();
ENGINE_API void frame_stats_add_bones(float ms);

namespace {
thread_local int bones_timer_depth = 0;

struct bones_timer {
    const bool on;
    const std::chrono::steady_clock::time_point start;
    bones_timer()
        : on(bones_timer_depth++ == 0 && frame_stats_bones_on()),
          start(on ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point()) {}
    bones_timer(const bones_timer&) = delete;
    bones_timer& operator=(const bones_timer&) = delete;
    ~bones_timer() {
        --bones_timer_depth;
        if (on)
            frame_stats_add_bones(
                std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start)
                    .count());
    }
};
} // namespace

// Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the bones of the deferred pass's skeletons on the task
// workers ( r4_R_render.cpp, the bones phase ). With r__mt_bones 1 a skeleton has its own lock ( r4_mtb_lock ), not
// the one lock of all skeletons ( UCalc_Mutex ), and its bones are ready only after the whole calculation
// ( r4_mtb_ready ). A phase worker leaves the visual callback ( IK, attachments, script actions ) to the main thread
// ( r4_mtb_finish ) and takes its random numbers from its own generator. A call made while its thread holds a
// skeleton's lock never waits for a lock: a busy lock = the call is skipped and counted ( so two threads never wait
// for each other ). The drawing of the kept objects marks the skeletons it asks for ( r4_mtb_seen ): the next frame's
// phase takes only these. 0: the one lock, as before.
// Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - кістки скелетів відкладеного проходу на робочих
// потоках задач ( r4_R_render.cpp, фаза кісток ). З r__mt_bones 1 скелет має власний замок ( r4_mtb_lock ), а не
// один замок усіх скелетів ( UCalc_Mutex ), і його кістки готові лише після всього розрахунку ( r4_mtb_ready ).
// Робочий потік фази залишає візуальний зворотний виклик ( IK, приєднані предмети, дії скриптів ) основному потоку
// ( r4_mtb_finish ) і бере випадкові числа з власного генератора. Виклик, зроблений, поки його потік тримає замок
// скелета, ніколи не чекає на замок: зайнятий замок = виклик пропускається й рахується ( тож два потоки ніколи не
// чекають один на одного ). Малювання збережених об'єктів позначає скелети, кістки яких воно просить
// ( r4_mtb_seen ): фаза наступного кадру бере лише їх. 0: один замок, як раніше.
extern int ps_r__mt_bones;

namespace {
thread_local bool r4_mtb_phase = false;  // this thread calculates for the bones phase ( r4_mtb_calc )
thread_local bool r4_mtb_replay = false; // this thread draws the kept objects ( r4_mtb_set_replay )
thread_local bool r4_mtb_count = false;  // ... and counts its calls ( "cpu_frame_stats 1" )
thread_local int r4_mtb_depth = 0;       // the skeleton locks this thread holds ( r4_mtb_held )
thread_local bool r4_mtb_mt = false;     // the r__mt_bones value of this thread's outer call
thread_local u32 r4_mtb_rand = 0;        // a phase worker's own random numbers ( ::Random is not for threads )
u32 r4_mtb_ready_n = 0;                  // the counted calls that found the bones ready
u32 r4_mtb_calc_n = 0;                   // the counted calls that calculated
std::atomic<u32> r4_mtb_skip_n(0);       // the calls skipped on a busy lock ( any thread )
// Written by Ivan Danko, 2026-12-16: the step 1.1 fix ( Bone_GetAnimPos below ) - its log line is written once
// Створено (Ivan Danko, 2026-12-16): виправлення кроку 1.1 ( Bone_GetAnimPos нижче ) - його рядок журналу пишеться
// один раз
std::atomic<bool> r4_mtb_chain_told(false);
// Written by Ivan Danko, 2026-12-17: mt_bones_lock ( below ) writes its log line once
// Створено (Ivan Danko, 2026-12-17): mt_bones_lock ( нижче ) пише свій рядок журналу один раз
std::atomic<bool> r4_mtb_lock_told(false);

// the numbers of CRandom::randI( max ) ( xrCore\_random.h ), from this thread's own seed
int r4_mtb_randI(int max) {
    if (!r4_mtb_rand)
        r4_mtb_rand = u32(size_t(&r4_mtb_rand)) | 1u;
    r4_mtb_rand = r4_mtb_rand * 214013u + 2531011u;
    return int((r4_mtb_rand >> 16) & 0x7fff) % max;
}

// this thread holds a skeleton's lock while the object lives
struct r4_mtb_held {
    r4_mtb_held() { ++r4_mtb_depth; }
    ~r4_mtb_held() { --r4_mtb_depth; }
    r4_mtb_held(const r4_mtb_held&) = delete;
    r4_mtb_held& operator=(const r4_mtb_held&) = delete;
};

// Written by Ivan Danko, 2026-12-17: a skeleton's locks in the order of CalculateBones ( with "r__mt_bones 0" the one
// lock of all skeletons, then the skeleton's own lock ). A thread that holds no skeleton lock waits for them and fixes
// its "r__mt_bones" mode ( r4_mtb_mt ); a thread that holds one only tries the skeleton's own lock ( the one lock is
// then held already, or not needed ). Bone_GetAnimPos and mt_bones_lock take them so. Before, Bone_GetAnimPos took
// only the skeleton's own lock: with "r__mt_bones 0" a CalculateBones inside it ( a bone callback ) would wait for the
// one lock while holding the skeleton's lock, the reverse order of CalculateBones ( the review of 2026-12-16 ).
// Створено (Ivan Danko, 2026-12-17): замки скелета в порядку CalculateBones ( з "r__mt_bones 0" спершу один замок
// усіх скелетів, потім власний замок скелета ). Потік, що не тримає жодного замка скелета, чекає на них і фіксує свій
// режим "r__mt_bones" ( r4_mtb_mt ); потік, що тримає замок, лише пробує власний замок скелета ( один замок тоді вже
// утримується або не потрібен ). Так їх беруть Bone_GetAnimPos і mt_bones_lock. Раніше Bone_GetAnimPos брав лише
// власний замок скелета: з "r__mt_bones 0" CalculateBones усередині ( зворотний виклик кістки ) чекав би на один
// замок, тримаючи замок скелета, - зворотний порядок до CalculateBones ( перевірка 2026-12-16 ).
struct r4_mtb_enter {
    std::recursive_mutex& own;
    const bool outer;  // this thread held no skeleton lock
    const bool locked; // the locks are taken
    explicit r4_mtb_enter(std::recursive_mutex& lock) : own(lock), outer(!r4_mtb_depth), locked(take(lock, outer)) {}
    ~r4_mtb_enter() {
        if (locked)
            give(own, outer);
    }
    static bool take(std::recursive_mutex& lock, bool outer) {
        if (!outer)
            return lock.try_lock();
        r4_mtb_mt = ps_r__mt_bones != 0;
        if (!r4_mtb_mt)
            UCalc_Mutex.lock();
        lock.lock();
        return true;
    }
    static void give(std::recursive_mutex& lock, bool outer) {
        lock.unlock();
        if (outer && !r4_mtb_mt)
            UCalc_Mutex.unlock();
    }
    r4_mtb_enter(const r4_mtb_enter&) = delete;
    r4_mtb_enter& operator=(const r4_mtb_enter&) = delete;
};

// this thread calculates for the bones phase while the object lives
struct r4_mtb_phase_scope {
    r4_mtb_phase_scope() { r4_mtb_phase = true; }
    ~r4_mtb_phase_scope() { r4_mtb_phase = false; }
    r4_mtb_phase_scope(const r4_mtb_phase_scope&) = delete;
    r4_mtb_phase_scope& operator=(const r4_mtb_phase_scope&) = delete;
};
} // namespace
#endif

#ifdef DEBUG
void check_kinematics(CKinematics* _k, LPCSTR s);
#endif

void CKinematics::CalculateBones(BOOL bForceExact) {
    // early out.
    // check if the info is still relevant
    // skip all the computations - assume nothing changes in a small period of time :)
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" ( see above ) - the drawing of the kept objects marks
    // this skeleton. 1: the bones are ready when r4_mtb_ready and UCalc_Time both hold this frame; this skeleton's own
    // lock, not the one lock of all skeletons; a call made inside a held skeleton lock only tries the lock. 0: the one
    // lock, as before
    // Змінено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" ( див. вище ) - малювання збережених об'єктів позначає
    // цей скелет. 1: кістки готові, коли і r4_mtb_ready, і UCalc_Time містять цей кадр; власний замок цього скелета, а
    // не один замок усіх скелетів; виклик усередині утримуваного замка скелета лише пробує замок. 0: один замок, як
    // раніше
    const u32 r4_now = RDEVICE.dwTimeGlobal;
    if (r4_mtb_replay)
        r4_mtb_seen = RDEVICE.dwFrame; // the drawing asks for these bones: the next frame's phase takes them
    const bool r4_mt = r4_mtb_depth ? r4_mtb_mt : ps_r__mt_bones != 0;
    if (r4_mt ? (r4_mtb_ready.load(std::memory_order_acquire) == r4_now && UCalc_Time == r4_now)
              : r4_now == UCalc_Time) {
        if (r4_mtb_count)
            ++r4_mtb_ready_n;
        return; // early out for "fast" update
    }
    const bones_timer bones_measure; // item 9 stage C: the bone time for "cpu_frame_stats 1"
    std::unique_lock<decltype(UCalc_Mutex)> lock(UCalc_Mutex, std::defer_lock);
    if (!r4_mt)
        lock.lock();
    std::unique_lock<std::recursive_mutex> r4_own(r4_mtb_lock, std::defer_lock);
    if (!r4_mtb_depth)
        r4_own.lock();
    else if (!r4_own.try_lock()) {
        r4_mtb_skip_n.fetch_add(1, std::memory_order_relaxed);
        return; // another thread calculates this skeleton now
    }
    if (!r4_mtb_depth)
        r4_mtb_mt = r4_mt;
    const r4_mtb_held r4_held;
    if (r4_mt && r4_now == UCalc_Time) {
        if (r4_mtb_pending && !r4_mtb_phase)
            r4_mtb_finish_locked(); // the phase calculated it: its visual callback here
        return; // calculated meanwhile, or this thread's outer call calculates it now
    }
#else
    if (RDEVICE.dwTimeGlobal == UCalc_Time)
        return; // early out for "fast" update
    std::lock_guard<decltype(UCalc_Mutex)> lock(UCalc_Mutex);
#endif
    OnCalculateBones();
    if (!bForceExact && (RDEVICE.dwTimeGlobal < (UCalc_Time + UCalc_Interval)))
        return; // early out for "slow" update
    if (Update_Visibility)
        Visibility_Update();

    _DBG_SINGLE_USE_MARKER;
    // here we have either:
    //	1:	timeout elapsed
    //	2:	exact computation required
    UCalc_Time = RDEVICE.dwTimeGlobal;
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - a new calculation: a visual callback an older one
    // left is dropped ( this one calls it ); the drawing of the kept objects ( r4_R_render.cpp ) counts it
    // Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - новий розрахунок: візуальний зворотний виклик,
    // залишений старішим, скасовується ( цей його викликає ); малювання збережених об'єктів ( r4_R_render.cpp ) його
    // рахує
    r4_mtb_pending = false;
    if (r4_mtb_count)
        ++r4_mtb_calc_n;
#endif

// exact computation
// Calculate bones
#ifdef DEBUG
    RDEVICE.Statistic->Animation.Begin();
#endif

    Bone_Calculate(bones->at(iRoot), &Fidentity);
#ifdef DEBUG
    check_kinematics(this, dbg_name.c_str());
    RDEVICE.Statistic->Animation.End();
#endif
    VERIFY(LL_GetBonesVisible() != 0);
    // Calculate BOXes/Spheres if needed
    UCalc_Visibox++;
    if (UCalc_Visibox >= psSkeletonUpdate) {
        // mark
#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - a phase worker takes its own random numbers
        // Змінено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - робочий потік фази бере власні випадкові числа
        UCalc_Visibox = -(r4_mtb_phase ? r4_mtb_randI(psSkeletonUpdate - 1) : ::Random.randI(psSkeletonUpdate - 1));
#else
        UCalc_Visibox = -(::Random.randI(psSkeletonUpdate - 1));
#endif

        // the update itself
        Fbox Box;
        Box.invalidate();
        for (u32 b = 0; b < bones->size(); b++) {
            if (!LL_GetBoneVisible(u16(b)))
                continue;
            Fobb& obb = (*bones)[b]->obb;
            Fmatrix& Mbone = bone_instances[b].mTransform;
            Fmatrix Mbox;
            obb.xform_get(Mbox);
            Fmatrix X;
            X.mul_43(Mbone, Mbox);
            Fvector& S = obb.m_halfsize;

            Fvector P, A;
            A.set(-S.x, -S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(-S.x, -S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, -S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, -S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(-S.x, S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(-S.x, S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
        }
        if (bones->size()) {
            // previous frame we have updated box - update sphere
            vis.box.min = (Box.min);
            vis.box.max = (Box.max);
            vis.box.getsphere(vis.sphere.P, vis.sphere.R);
        }
#ifdef DEBUG
        // Validate
        VERIFY3(xr::valid(vis.box.min) && xr::valid(vis.box.max), "Invalid bones-xform in model",
                dbg_name.c_str());
        if (vis.sphere.R > 1000.f) {
            for (u16 ii = 0; ii < LL_BoneCount(); ++ii) {
                Fmatrix tr;
                tr = LL_GetTransform(ii);
                Log("bone ", LL_BoneName_dbg(ii));
                Log("bone_matrix", tr);
            }
            Log("end-------");
        }
        VERIFY3(vis.sphere.R < 1000.f, "Invalid bones-xform in model", dbg_name.c_str());
#endif
    }

    //
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - a phase worker leaves the visual callback to the main
    // thread ( r4_mtb_finish; the bones are ready after it ); else the callback, then the bones are ready
    // Змінено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - робочий потік фази залишає візуальний зворотний
    // виклик основному потоку ( r4_mtb_finish; кістки готові після нього ); інакше - виклик, потім кістки готові
    if (r4_mtb_phase && Update_Callback) {
        r4_mtb_pending = true;
        return;
    }
#endif
    if (Update_Callback)
        Update_Callback(this);
#if RENDER == R_R4
    r4_mtb_ready.store(r4_now, std::memory_order_release);
#endif
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-11: step 1.3 "r__mt_bones" - the steps of the bones phase ( r4_R_render.cpp ) and
// its counters for "cpu_frame_stats 1"
// Створено (Ivan Danko, 2026-12-11): крок 1.3 "r__mt_bones" - кроки фази кісток ( r4_R_render.cpp ) і її
// лічильники для "cpu_frame_stats 1"
bool CKinematics::r4_mtb_ready_now() {
    const u32 now = RDEVICE.dwTimeGlobal;
    return r4_mtb_ready.load(std::memory_order_acquire) == now && UCalc_Time == now;
}

// the main thread, before the phase: this frame's animations ( the game's animation callbacks run here )
void CKinematics::r4_mtb_prepare() {
    const bones_timer bones_measure;
    std::lock_guard<std::recursive_mutex> own(r4_mtb_lock);
    if (!r4_mtb_depth)
        r4_mtb_mt = true;
    const r4_mtb_held held;
    OnCalculateBones();
}

// a task worker: the bones of the phase ( a visual callback waits for r4_mtb_finish )
void CKinematics::r4_mtb_calc() {
    const r4_mtb_phase_scope phase;
    CalculateBones(TRUE);
}

// the main thread, after the phase: the visual callback the phase left, then the bones are ready
void CKinematics::r4_mtb_finish() {
    const bones_timer bones_measure;
    std::lock_guard<std::recursive_mutex> own(r4_mtb_lock);
    if (!r4_mtb_depth)
        r4_mtb_mt = true;
    const r4_mtb_held held;
    r4_mtb_finish_locked();
}

// under r4_mtb_lock
void CKinematics::r4_mtb_finish_locked() {
    if (!r4_mtb_pending)
        return;
    r4_mtb_pending = false;
    if (UCalc_Time != RDEVICE.dwTimeGlobal)
        return; // invalidated meanwhile: the next call calculates again, with the callback
    if (Update_Callback)
        Update_Callback(this);
    r4_mtb_ready.store(UCalc_Time, std::memory_order_release);
}

// the main thread draws the kept objects of the deferred pass: it marks the skeletons it asks for and counts its calls
void r4_mtb_set_replay(bool on, bool count) {
    r4_mtb_replay = on;
    r4_mtb_count = on && count;
}

// the counts since the last take, then zero
void r4_mtb_take_counts(u32& ready, u32& calc, u32& skipped) {
    ready = r4_mtb_ready_n;
    calc = r4_mtb_calc_n;
    skipped = r4_mtb_skip_n.exchange(0, std::memory_order_relaxed);
    r4_mtb_ready_n = 0;
    r4_mtb_calc_n = 0;
}
#endif

#ifdef DEBUG
void check_kinematics(CKinematics* _k, LPCSTR s) {
    CKinematics* K = _k;
    Fmatrix& MrootBone = K->LL_GetBoneInstance(K->LL_GetBoneRoot()).mTransform;
    if (MrootBone.c.y > 10000) {
        Msg("all bones transform:--------[%s]", s);

        for (u16 ii = 0; ii < K->LL_BoneCount(); ++ii) {
            Fmatrix tr;

            tr = K->LL_GetTransform(ii);
            Log("bone ", K->LL_BoneName_dbg(ii));
            Log("bone_matrix", tr);
        }
        Log("end-------");
        VERIFY3(0, "check_kinematics failed for ", s);
    }
}
#endif

void CKinematics::BuildBoneMatrix(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent,
                                  u8 channel_mask /* = (1<<0)*/) {
    bi.mTransform.mul_43(*parent, bd->bind_transform);
}

void CKinematics::CLBone(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent,
                         u8 channel_mask /*= (1<<0)*/) {

    u16 SelfID = bd->GetSelfID();

    if (LL_GetBoneVisible(SelfID)) {
        if (bi.callback_overwrite()) {
            if (bi.callback())
                bi.callback()(&bi);
        } else {

            BuildBoneMatrix(bd, bi, parent, channel_mask);
#ifndef MASTER_GOLD
            R_ASSERT2(xr::valid(bi.mTransform), "anim kils bone matrix");
#endif // #ifndef MASTER_GOLD
            if (bi.callback()) {
                bi.callback()(&bi);
#ifndef MASTER_GOLD
                R_ASSERT2(xr::valid(bi.mTransform),
                          make_string("callback kils bone matrix bone: %s ", bd->name.c_str()));
#endif // #ifndef MASTER_GOLD
            }
        }
        bi.mRenderTransform.mul_43(bi.mTransform, bd->m2b_transform);
    }
}

void CKinematics::Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 mask_channel, bool ignore_callbacks) {
    R_ASSERT(id < LL_BoneCount());
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-16: the step 1.1 fix - the chain is read under this skeleton's own lock
    // ( r4_mtb_lock: CalculateBones and the bones phase hold it in every "r__mt_bones" mode ). For its calculation
    // only, the IK ( xrGame ik\IKLimb.cpp CalculateBones, under that lock ) gives the leg bones its callbacks with a
    // pointer into its stack. The AI vision on the secondary thread ( "mt_scheduler 1": entity_alive.cpp
    // get_last_local_point_on_mesh ) copied these bones meanwhile and called that callback after the IK had ended:
    // the crash of 2026-12-16 near Yanov ( ang_evaluate, a read of the address 0x4 ). Monolith MT holds its skeleton
    // lock here too. A call made while its thread holds a skeleton's lock only tries the lock ( a thread that holds a
    // lock never waits for one ): a busy lock = the chain without the callbacks ( they may point into the other
    // thread ), one log line a session.
    // Створено (Ivan Danko, 2026-12-16): виправлення кроку 1.1 - ланцюг читається під власним замком цього скелета
    // ( r4_mtb_lock: його тримають CalculateBones і фаза кісток у кожному режимі "r__mt_bones" ). Лише на час свого
    // розрахунку IK ( xrGame ik\IKLimb.cpp CalculateBones, під цим замком ) дає кісткам ноги свої зворотні виклики з
    // вказівником у свій стек. Зір NPC у другому потоці ( "mt_scheduler 1": entity_alive.cpp
    // get_last_local_point_on_mesh ) тим часом копіював ці кістки й викликав цей виклик уже після кінця IK: виліт
    // 2026-12-16 біля Янова ( ang_evaluate, читання адреси 0x4 ). Monolith MT тут теж тримає замок скелета. Виклик,
    // зроблений, поки його потік тримає замок скелета, лише пробує замок ( потік, що тримає замок, ніколи не чекає
    // на інший ): зайнятий замок = ланцюг без зворотних викликів ( вони можуть вказувати в інший потік ), один рядок
    // журналу за сесію.
    // Edited by Ivan Danko, 2026-12-17: the locks in the order of CalculateBones ( r4_mtb_enter above )
    // Змінено (Ivan Danko, 2026-12-17): замки в порядку CalculateBones ( r4_mtb_enter вище )
    const r4_mtb_enter r4_own(r4_mtb_lock);
    if (!r4_own.locked) {
        ignore_callbacks = true;
        if (!r4_mtb_chain_told.exchange(true, std::memory_order_relaxed))
            Msg("! Bones ( the step 1.1 fix ): a bone chain met a busy skeleton lock inside another skeleton's lock "
                "and was read without its callbacks ( Bone_GetAnimPos )");
    }
    const r4_mtb_held r4_held; // the calls inside only try a skeleton's lock
#else
    // Written by Ivan Danko, 2026-12-17: the step 1.1 fix for R1-R3 - the chain is read under the one lock of all
    // skeletons, which CalculateBones holds ( see the R4 text above: the crash of 2026-12-16 near Yanov ). Ported from
    // Monolith MT ( author themrdemonized; Layers\xrRender\SkeletonRigid.cpp:181, its skeleton lock here ).
    // Створено (Ivan Danko, 2026-12-17): виправлення кроку 1.1 для R1-R3 - ланцюг читається під одним замком усіх
    // скелетів, який тримає CalculateBones ( див. текст R4 вище: виліт 2026-12-16 біля Янова ). Перенесено з Monolith
    // MT ( автор themrdemonized; Layers\xrRender\SkeletonRigid.cpp:181, тут його замок скелета ).
    std::lock_guard<std::recursive_mutex> lock(UCalc_Mutex);
#endif
    CBoneInstance bi = LL_GetBoneInstance(id);
    BoneChain_Calculate(&LL_GetData(id), bi, mask_channel, ignore_callbacks);
#ifndef MASTER_GOLD
    R_ASSERT(xr::valid(bi.mTransform));
#endif
    pos.set(bi.mTransform);
}

// Written by Ivan Danko, 2026-12-17: this skeleton's bone lock for the game code off the main thread ( Kinematics.h
// IKinematics::mt_bones_lock ). R4: the locks of CalculateBones in its order ( r4_mtb_enter ), and the thread counts
// the lock as held ( r4_mtb_depth: the calls inside only try a skeleton's lock ). R1-R3: the one lock of all
// skeletons.
// Створено (Ivan Danko, 2026-12-17): замок кісток цього скелета для коду гри поза головним потоком ( Kinematics.h
// IKinematics::mt_bones_lock ). R4: замки CalculateBones у його порядку ( r4_mtb_enter ), і потік вважає замок
// утримуваним ( r4_mtb_depth: виклики всередині лише пробують замок скелета ). R1-R3: один замок усіх скелетів.
bool CKinematics::mt_bones_lock() {
#if RENDER == R_R4
    if (!r4_mtb_enter::take(r4_mtb_lock, !r4_mtb_depth)) {
        if (!r4_mtb_lock_told.exchange(true, std::memory_order_relaxed))
            Msg("! Bones ( mt_bones_lock ): a skeleton lock was busy inside another skeleton's lock; the game code went "
                "on without it");
        return false;
    }
    ++r4_mtb_depth;
#else
    UCalc_Mutex.lock();
#endif
    return true;
}

void CKinematics::mt_bones_unlock() {
#if RENDER == R_R4
    --r4_mtb_depth;
    r4_mtb_enter::give(r4_mtb_lock, !r4_mtb_depth);
#else
    UCalc_Mutex.unlock();
#endif
}

void CKinematics::Bone_Calculate(CBoneData* bd, Fmatrix* parent) {

    u16 SelfID = bd->GetSelfID();
    CBoneInstance& BONE_INST = LL_GetBoneInstance(SelfID);
    CLBone(bd, BONE_INST, parent, u8(-1));
    // Calculate children
    for (xr_vector<CBoneData*>::iterator C = bd->children.begin(); C != bd->children.end(); C++)
        Bone_Calculate(*C, &BONE_INST.mTransform);
}

void CKinematics::BoneChain_Calculate(const CBoneData* bd, CBoneInstance& bi, u8 mask_channel,
                                      bool ignore_callbacks) {
    u16 SelfID = bd->GetSelfID();
    // CBlendInstance& BLEND_INST	= LL_GetBlendInstance(SelfID);
    // CBlendInstance::BlendSVec &Blend = BLEND_INST.blend_vector();
    // ignore callbacks
    BoneCallback bc = bi.callback();
    BOOL ow = bi.callback_overwrite();
    if (ignore_callbacks) {
        bi.set_callback(bi.callback_type(), 0, bi.callback_param(), 0);
    }
    if (SelfID == LL_GetBoneRoot()) {
        CLBone(bd, bi, &Fidentity, mask_channel);
        // restore callback
        bi.set_callback(bi.callback_type(), bc, bi.callback_param(), ow);
        return;
    }
    u16 ParentID = bd->GetParentID();
    R_ASSERT(ParentID != BI_NONE);
    CBoneData* ParrentDT = &LL_GetData(ParentID);
    CBoneInstance parrent_bi = LL_GetBoneInstance(ParentID);
    BoneChain_Calculate(ParrentDT, parrent_bi, mask_channel, ignore_callbacks);
    CLBone(bd, bi, &parrent_bi.mTransform, mask_channel);
    // restore callback
    bi.set_callback(bi.callback_type(), bc, bi.callback_param(), ow);
}
