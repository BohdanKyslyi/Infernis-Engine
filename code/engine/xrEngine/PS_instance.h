#ifndef _CPS_Instance_H_
#define _CPS_Instance_H_

#include "../xrcdb/ispatial.h"
#include "isheduled.h"
#include "irenderable.h"

class ENGINE_API CPS_Instance : public ISpatial, public ISheduled, public IRenderable {
    friend class IGame_Persistent;

    template <bool _is_pm, typename T>
    friend struct xr_special_free;

private:
    bool m_destroy_on_game_load;

protected:
    int m_iLifeTime;
    BOOL m_bAutoRemove;
    BOOL m_bDead;

protected:
    virtual ~CPS_Instance();
    virtual void PSI_internal_delete();

public:
    CPS_Instance(bool destroy_on_game_load);

    IC const bool& destroy_on_game_load() const { return m_destroy_on_game_load; }
    virtual void PSI_destroy();
    IC BOOL PSI_alive() { return m_iLifeTime > 0; }
    IC BOOL PSI_IsAutomatic() { return m_bAutoRemove; }
    IC void PSI_SetLifeTime(float life_time) { m_iLifeTime = iFloor(life_time * 1000); }

    virtual void Play(bool bHudMode) = 0;
    virtual BOOL Locked() { return FALSE; }

    virtual shared_str shedule_Name() const { return shared_str("particle_instance"); };

    virtual void shedule_Update(u32 dt);
    virtual IRenderable* dcast_Renderable() { return this; }
};

// Written by Ivan Danko, 2026-11-17: FPS plan step 2b; edited by Ivan Danko, 2026-12-05: FPS plan step 4e - the
// entry of one particle object's update, which the game sets ( xrGame\ParticlesObject.cpp,
// CParticlesObject::BatchUpdate ). The DX11 render's particle worker ( xrRenderPC_R4\r4_R_render.cpp, ported from
// Monolith MT ) runs the particles' update through it once a frame: on a worker thread, the effects that collide
// with the world on the main thread. Edited by Ivan Danko, 2026-12-05: FPS plan step 4f - the worker takes only the
// effects drawn in the last frame; the render's transparent pass runs it for an effect that comes into view, at its
// draw; the others update themselves in the scheduler, as before step 4e. true = the object's update ran.
// nullptr = not set: every object updates itself, as before.
// Створено (Ivan Danko, 2026-11-17): крок 2б плану FPS; змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - вхід
// оновлення одного об'єкта частинок, який задає гра ( xrGame\ParticlesObject.cpp, CParticlesObject::BatchUpdate ).
// Потік частинок рендера DX11 ( xrRenderPC_R4\r4_R_render.cpp, перенесено з Monolith MT ) раз на кадр виконує через
// нього оновлення частинок: у робочому потоці, ефекти, що стикаються зі світом, - у головному. Змінено (Ivan Danko,
// 2026-12-05): крок 4д плану FPS - потік бере лише ефекти, намальовані в попередньому кадрі; прозорий прохід рендера
// виконує його для ефекту, що входить у кадр, під час його малювання; інші оновлюють себе в планувальнику, як до
// кроку 4ґ. true = оновлення об'єкта виконано. nullptr = не задано: кожен об'єкт оновлює себе сам, як раніше.
typedef bool ps_batch_update_fn(IRenderable* renderable);
ENGINE_API extern ps_batch_update_fn* g_ps_batch_update;

#endif
