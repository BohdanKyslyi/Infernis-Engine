//----------------------------------------------------
// file: TempObject.cpp
//----------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "ps_instance.h"
#include "IGame_Persistent.h"

// Written by Ivan Danko, 2026-11-17: FPS plan step 2b - the entry of the particles' update batch
// ( PS_instance.h ); xrGame\ParticlesObject.cpp sets it while the game module is loaded.
// Створено (Ivan Danko, 2026-11-17): крок 2б плану FPS - точка входу пачки оновлення частинок
// ( PS_instance.h ); xrGame\ParticlesObject.cpp задає її, поки модуль гри завантажено.
ENGINE_API ps_batch_update_fn* g_ps_batch_update = nullptr;

CPS_Instance::CPS_Instance(bool destroy_on_game_load)
    : ISpatial(g_SpatialSpace), m_destroy_on_game_load(destroy_on_game_load) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4e - while the DX11
    // render's particle worker is on, a new particle goes into the list of new particles, under its lock
    // ( IGame_Persistent.h ); the worker's next start ( device.cpp, after the frame update ) moves it into
    // ps_active. The donor puts it there in CParticlesObject::Create; here in the one constructor every particle
    // passes.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4ґ плану FPS - поки потік
    // частинок рендера DX11 увімкнений, нова частинка йде до списку нових частинок, під його замком
    // ( IGame_Persistent.h ); наступний старт потоку ( device.cpp, після оновлення кадру ) переносить її в
    // ps_active. Донор кладе її туди в CParticlesObject::Create; тут - в єдиному конструкторі, через який проходить
    // кожна частинка.
    if (g_ps_worker_post) {
        std::lock_guard<std::mutex> guard(g_pGamePersistent->ps_active_deffer_lock);
        g_pGamePersistent->ps_active_deffer.push_back(this);
    } else
        g_pGamePersistent->ps_active.insert(this);
    renderable.pROS_Allowed = FALSE;
    // Written by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" ( B3 ) - a particle updates on the main thread,
    // with "mt_scheduler 1 / 2" too: the render's particle worker updates it as well ( xrRenderPC_R4\r4_R_render.cpp ).
    // Set before shedule_register ( xrGame\ParticlesObject.cpp ), so the scheduler puts it in the main thread's queue.
    // Створено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" ( B3 ) - частинка оновлюється в головному потоці,
    // з "mt_scheduler 1 / 2" теж: потік частинок рендера теж її оновлює ( xrRenderPC_R4\r4_R_render.cpp ). Задано
    // до shedule_register ( xrGame\ParticlesObject.cpp ), тож планувальник кладе її в чергу головного потоку.
    shedule.b_main = TRUE;

    m_iLifeTime = int_max;
    m_bAutoRemove = TRUE;
    m_bDead = FALSE;
}
extern ENGINE_API BOOL g_bRendering;

//----------------------------------------------------
CPS_Instance::~CPS_Instance() {
    VERIFY(!g_bRendering);
    xr_set<CPS_Instance*>::iterator it = g_pGamePersistent->ps_active.find(this);
    // Edited by Ivan Danko, 2026-12-05: FPS plan step 4e - a particle not moved into ps_active yet leaves the list
    // of new particles ( IGame_Persistent.h ), under its lock.
    // Змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - частинка, ще не перенесена в ps_active, виходить зі
    // списку нових частинок ( IGame_Persistent.h ), під його замком.
    if (it != g_pGamePersistent->ps_active.end())
        g_pGamePersistent->ps_active.erase(it);
    else {
        std::lock_guard<std::mutex> guard(g_pGamePersistent->ps_active_deffer_lock);
        xr_vector<CPS_Instance*>& deffer = g_pGamePersistent->ps_active_deffer;
        xr_vector<CPS_Instance*>::iterator it3 = std::find(deffer.begin(), deffer.end(), this);
        VERIFY(it3 != deffer.end());
        if (it3 != deffer.end())
            deffer.erase(it3);
    }

    xr_vector<CPS_Instance*>::iterator it2 =
        std::find(g_pGamePersistent->ps_destroy.begin(), g_pGamePersistent->ps_destroy.end(), this);

    VERIFY(it2 == g_pGamePersistent->ps_destroy.end());

    spatial_unregister();
    shedule_unregister();
}
//----------------------------------------------------
void CPS_Instance::shedule_Update(u32 dt) {
    if (renderable.pROS)
        ::Render->ros_destroy(renderable.pROS); //. particles doesn't need ROS

    ISheduled::shedule_Update(dt);
    m_iLifeTime -= dt;

    // remove???
    if (m_bDead)
        return;
    if (m_bAutoRemove && m_iLifeTime <= 0)
        PSI_destroy();
}
//----------------------------------------------------
void CPS_Instance::PSI_destroy() {
    m_bDead = TRUE;
    m_iLifeTime = 0;
    g_pGamePersistent->ps_destroy.push_back(this);
}
//----------------------------------------------------
void CPS_Instance::PSI_internal_delete() {
    CPS_Instance* self = this;
    xr_delete(self);
}
