//---------------------------------------------------------------------------
#ifndef particle_managerH
#define particle_managerH
#pragma once
//---------------------------------------------------------------------------
#include "particle_actions.h"
// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
// effect's full type for its intrusive_ptr, the atomics and the reader / writer locks below.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
// повний тип ефекту для його intrusive_ptr, атомарні змінні й замки читання / запису нижче.
#include "particle_effect.h"
#include <atomic>
#include <shared_mutex>

namespace PAPI {
class CParticleManager : public IParticleManager {
    // These are static because all threads access the same effects.
    // All accesses to these should be locked.
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // donor's storage: the effects and action lists sit in hash maps by an id that only grows
    // ( m_effect_counter / m_action_counter ), each held by an intrusive_ptr with an atomic count, so a
    // thread that took one keeps it alive; every map has its own reader / writer lock ( std::shared_mutex
    // = the donor's xrSRWLock, both are the Windows SRW lock ): readers share it, create and destroy
    // take it alone. ActionIter counts the walks of PlayEffect / StopEffect: CreateActionList and
    // DestroyActionList wait until it is 0. The old vectors with reused slots could move under a reader.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // сховище донора: ефекти й списки дій лежать у хеш-таблицях за номером, що лише зростає
    // ( m_effect_counter / m_action_counter ), кожен під intrusive_ptr з атомарним лічильником, тож
    // потік, що його взяв, тримає його живим; кожна таблиця має свій замок читання / запису
    // ( std::shared_mutex = xrSRWLock донора, обидва - замок SRW Windows ): читачі ділять його,
    // створення й видалення беруть його самі. ActionIter рахує обходи PlayEffect / StopEffect:
    // CreateActionList і DestroyActionList чекають, поки він стане 0. Старі вектори з повторним
    // використанням місць могли переїхати під читачем.
    using SharedParticleEffect = intrusive_ptr<ParticleEffect, intrusive_base_atomic>;
    using SharedParticleActions = intrusive_ptr<ParticleActions, intrusive_base_atomic>;

    using ParticleEffectVec = xr_hash_map<int, SharedParticleEffect>;
    using ParticleActionsVec = xr_hash_map<int, SharedParticleActions>;
    ParticleEffectVec m_effect_map;
    ParticleActionsVec m_alist_map;
    std::atomic<int> m_effect_counter{ 0 };
    std::atomic<int> m_action_counter{ 0 };

    std::shared_mutex m_effect_guard;
    std::shared_mutex m_action_guard;
    std::atomic<int> ActionIter{ 0 };

public:
    CParticleManager();
    virtual ~CParticleManager();

    // Return an index into the list of particle effects where
    [[nodiscard]] SharedParticleEffect GetEffectPtr(int effect_id);
    [[nodiscard]] SharedParticleActions GetActionListPtr(int alist_id);

    // create & destroy
    virtual int CreateEffect(u32 max_particles);
    virtual void DestroyEffect(int effect_id);
    virtual int CreateActionList();
    virtual void DestroyActionList(int alist_id);

    // control
    virtual void PlayEffect(int effect_id, int alist_id);
    virtual void StopEffect(int effect_id, int alist_id, BOOL deffered = TRUE);

    // update & render
    virtual void Update(int effect_id, int alist_id, float dt);
    virtual void Render(int effect_id);
    virtual void Transform(int alist_id, const Fmatrix& m, const Fvector& velocity);

    // effect
    virtual void RemoveParticle(int effect_id, u32 p_id);
    virtual void SetMaxParticles(int effect_id, u32 max_particles);
    virtual void SetCallback(int effect_id, OnBirthParticleCB b, OnDeadParticleCB d, void* owner, u32 param);
    virtual void GetParticles(int effect_id, Particle*& particles, u32& cnt);
    virtual u32 GetParticlesCount(int effect_id);

    // action
    [[nodiscard]] virtual ParticleAction* CreateAction(PActionEnum action_id);
    virtual u32 LoadActions(int alist_id, IReader& R);
    virtual void SaveActions(int alist_id, IWriter& W);
};
}; // namespace PAPI
//---------------------------------------------------------------------------
#endif