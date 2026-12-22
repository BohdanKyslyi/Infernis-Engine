// HOM.h: interface for the CHOM class.
#pragma once

#ifndef HOM_H
#define HOM_H

#include "xrEngine/IGame_Persistent.h"
#include <atomic>
#include <mutex>

class occTri;

class CHOM
#ifdef DEBUG
    : public pureRender
#endif
{
private:
    xrXRC xrc;
    CDB::MODEL* m_pModel{ nullptr };
    occTri* m_pTris{ nullptr };
    BOOL bEnabled{ FALSE };
    Fmatrix m_xform;
    Fmatrix m_xform_01;

#ifdef DEBUG
    u32 tris_in_frame_visible{ 0 };
    u32 tris_in_frame{ 0 };
#endif

    std::recursive_mutex MT;
    std::atomic<u32> MT_frame_rendered{ 0 }; // C++11 Атомарність замість небезпечного volatile

    void Render_DB(CFrustum& base);

public:
    CHOM();
    ~CHOM();

    void Load();
    void Unload();
    void Render(CFrustum& base);
    void Render_ZB();

    void occlude(Fbox2& space) {}
    void Disable();
    void Enable();

    void __stdcall MT_RENDER();
    
    inline void MT_SYNC() {
        if (g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive())
            return;

#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-12-03: plan step 3.1 "visibility measurement" - the same work,
        // the wait for this frame's buffer measured ( HOM.cpp )
        // Змінено (Ivan Danko, 2026-12-03): крок 3.1 плану "замір видимості" - та сама робота,
        // очікування буфера цього кадру заміряється ( HOM.cpp )
        MT_SYNC_measured();
#else
        MT_RENDER();
#endif
    }

    BOOL visible(vis_data& vis);
    BOOL visible(const Fbox3& B);
    BOOL visible(const sPoly& P);
    BOOL visible(const Fbox2& B, float depth); // viewport-space (0..1)
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-11-15: FPS fix step 1 - the frame's buffer is made for the main
    // view. The 3D scope lens view ( the same eye, a narrower view ) tests against it without
    // changing the main view's state, and the transparent pass uses it once more. EnableFrame:
    // wait for this frame's buffer and switch the test on when it is ready. visible_frame: test a
    // world box against this frame's buffer whether the test is on or off ( a box reaching past
    // the buffer's edge counts as visible ). SetLensView: this thread draws the lens view ( one
    // flag per thread: the grass thread keeps its own, always off ).
    // Створено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - буфер кадру будується для
    // основного виду. Вид лінзи 3D-прицілу ( те саме око, вужчий вид ) перевіряється по ньому, не
    // змінюючи стану основного виду, а прохід прозорого використовує його ще раз. EnableFrame:
    // дочекатися буфера цього кадру й увімкнути перевірку, коли він готовий. visible_frame:
    // перевірити коробку у світі по буферу цього кадру незалежно від того, увімкнено перевірку чи
    // ні ( коробка, що виходить за край буфера, вважається видимою ). SetLensView: цей потік малює
    // вид лінзи ( окремий прапорець для кожного потоку: потік трави має свій, завжди вимкнений ).
    void EnableFrame();
    BOOL visible_frame(const Fbox3& B);
    static void SetLensView(bool on);
    // Written by Ivan Danko, 2026-12-03: plan step 3.1 "visibility measurement" - MT_SYNC with the
    // wait for this frame's buffer measured ( HOM.cpp )
    // Створено (Ivan Danko, 2026-12-03): крок 3.1 плану "замір видимості" - MT_SYNC із заміром
    // очікування буфера цього кадру ( HOM.cpp )
    void MT_SYNC_measured();
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b ( HOM.cpp ) - the wait of a test by buffer (a)
    // ( r4_occ_fine_box ): none once (a) is made for this frame; else the lock of MT_RENDER, which the HOM thread
    // holds until it has made (a) ( CHOM::Render marks its own buffer ready before (a), so MT_SYNC no longer waits
    // for (a) ); measured as MT_SYNC_measured; once a frame ( MT_fine_frame: the frame waited for, any thread ).
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b ( HOM.cpp ) - очікування перевірки буфером (a)
    // ( r4_occ_fine_box ): немає, щойно (a) зроблено для цього кадру; інакше замок MT_RENDER, який потік HOM тримає,
    // доки не зробить (a) ( CHOM::Render позначає свій буфер готовим до (a), тож MT_SYNC більше не чекає на (a) );
    // вимірюється, як MT_SYNC_measured; раз за кадр ( MT_fine_frame: кадр, на який чекали, будь-який потік ).
    void MT_SYNC_fine();
    std::atomic<u32> MT_fine_frame{ 0xFFFFFFFFu };
    // Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( "r__one_search", r__dsgraph_build.cpp
    // r4_os_walk ) - the main view's static walk on the task workers. worker_sync: the frame's buffer made ready
    // once, on the thread that hands the work out, before the workers start ( the sync each test of visible() makes,
    // MT_SYNC; only while the test is on, as visible() would ). visible_worker: the test of visible( vis_data& ) for
    // a worker thread, without that sync; lens = LensView() of the thread that hands the work out; the delay after
    // "visible" comes from a hash of the object and the frame, in the same 10-24 frames, not from ::Random ( the
    // global generator is not thread-safe ); the test itself is the same.
    // Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( "r__one_search", r__dsgraph_build.cpp
    // r4_os_walk ) - статичний обхід основного виду на робочих потоках. worker_sync: буфер кадру готується один
    // раз, у потоці, що роздає роботу, до старту робочих потоків ( синхронізація, яку робить кожна перевірка
    // visible(), MT_SYNC; лише коли перевірку ввімкнено, як у visible() ). visible_worker: перевірка visible(
    // vis_data& ) для робочого потоку, без цієї синхронізації; lens = LensView() потоку, що роздає роботу;
    // затримка після "видно" береться з хешу об'єкта й кадру, у тих самих 10-24 кадрах, а не з ::Random
    // ( глобальний генератор не потокобезпечний ); сама перевірка та сама.
    void worker_sync();
    BOOL visible_worker(vis_data& vis, bool lens);
    static bool LensView();
#endif

#ifdef DEBUG
    void OnRender() override;
    void stats();
#endif
};

#endif // HOM_H