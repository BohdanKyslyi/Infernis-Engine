#include "stdafx.h"
#pragma hdrstop

#include "particle_manager.h"
#include "particle_effect.h"
#include "particle_actions_collection.h"
#include <algorithm> 
// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
// donor's xrSpinWait for the ActionIter waits below.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
// xrSpinWait донора для очікувань ActionIter нижче.
#include "../xrCore/xrSpinWait.h"

using namespace PAPI;

// system
CParticleManager PM;
PARTICLES_API IParticleManager* PAPI::ParticleManager() { return &PM; }

CParticleManager::CParticleManager() = default;

CParticleManager::~CParticleManager() {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // maps hold the effects and action lists ( particle_manager.h ): clearing them deletes every one, the
    // effects first, as before.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // таблиці тримають ефекти й списки дій ( particle_manager.h ): їх очищення видаляє кожен, спершу
    // ефекти, як раніше.
    m_effect_map.clear();
    m_alist_map.clear();
}

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the donor's
// CParticleManager functions ( its particle_manager.cpp ): a reader takes the map's lock shared and gets
// an intrusive_ptr ( empty when the id is unknown ); create and destroy take it alone; the ids only grow;
// an action list is created and destroyed only when no PlayEffect / StopEffect walk runs ( ActionIter ),
// a destroyed one is deleted outside the lock.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS - функції
// CParticleManager донора: читач бере замок таблиці спільно й отримує intrusive_ptr ( порожній, коли
// номера немає ); створення й видалення беруть його самі; номери лише зростають; список дій
// створюється й видаляється лише тоді, коли не йде жоден обхід PlayEffect / StopEffect ( ActionIter ),
// видалений список знищується поза замком.
CParticleManager::SharedParticleEffect CParticleManager::GetEffectPtr(int effect_id) {
    std::shared_lock<std::shared_mutex> guard(m_effect_guard);
    auto effectIter = m_effect_map.find(effect_id);
    if (effectIter != m_effect_map.end())
        return effectIter->second;

    return SharedParticleEffect();
}

CParticleManager::SharedParticleActions CParticleManager::GetActionListPtr(int a_list_num) {
    std::shared_lock<std::shared_mutex> guard(m_action_guard);
    auto actionIter = m_alist_map.find(a_list_num);
    if (actionIter != m_alist_map.end())
        return actionIter->second;

    return SharedParticleActions();
}

// create
int CParticleManager::CreateEffect(u32 max_particles) {
    std::unique_lock<std::shared_mutex> guard(m_effect_guard);
    int effectId = m_effect_counter++;

    auto EffectResultPair = m_effect_map.emplace(effectId, xr_new<ParticleEffect>(max_particles));
    R_ASSERT2(EffectResultPair.second, "Can't create particle effect with global counter");

    return effectId;
}

void CParticleManager::DestroyEffect(int effect_id) {
    std::unique_lock<std::shared_mutex> guard(m_effect_guard);
    m_effect_map.erase(effect_id);
}

int CParticleManager::CreateActionList() {
    int actionId = m_action_counter++;

    xrSpinWait w;
    while (ActionIter.load(std::memory_order_acquire) != 0)
        w();

    std::unique_lock<std::shared_mutex> guard(m_action_guard);
    auto ActionResultPair = m_alist_map.emplace(actionId, xr_new<ParticleActions>());
    R_ASSERT2(ActionResultPair.second, "Can't create particle action with global counter");

    return actionId;
}

void CParticleManager::DestroyActionList(int alist_id) {
    SharedParticleActions to_delete;
    {
        std::unique_lock<std::shared_mutex> guard(m_action_guard);
        auto it = m_alist_map.find(alist_id);
        if (it != m_alist_map.end()) {
            to_delete = it->second; // Keep a ref so it doesn't die yet
            m_alist_map.erase(it);
        }
    }

    xrSpinWait w;
    while (ActionIter.load(std::memory_order_acquire) != 0)
        w();
}

// control
void CParticleManager::PlayEffect(int effect_id, int alist_id) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // list is held by its intrusive_ptr, ActionIter counts this walk ( no flag lock: the update on another
    // core and this call may meet on one list, as in the donor ).
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // список тримає його intrusive_ptr, ActionIter рахує цей обхід ( без замка-прапорця: оновлення на
    // іншому ядрі й цей виклик можуть зустрітися на одному списку, як у донора ).
    SharedParticleActions pa = GetActionListPtr(alist_id);
    VERIFY(pa);
    if (!pa) return; 

    ActionIter.fetch_add(1, std::memory_order_relaxed);
    
    for (auto* action : *pa) {
        VERIFY(action);
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - as in Anomaly (Monolith particle_manager.cpp),
        // an empty entry (nullptr) of the action list is skipped; only DX11 switches this on (AnomalyMode).
        // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - як в Anomaly (Monolith particle_manager.cpp),
        // порожній запис (nullptr) списку дій пропускається; це вмикає лише DX11 (AnomalyMode).
        if (!action && AnomalyMode())
            continue;
        switch (action->type) {
        case PASourceID:
            static_cast<PASource*>(action)->m_Flags.set(PASource::flSilent, FALSE);
            break;
        case PAExplosionID:
            static_cast<PAExplosion*>(action)->age = 0.0f;
            break;
        case PATurbulenceID:
            static_cast<PATurbulence*>(action)->age = 0.0f;
            break;
        default:
            break;
        }
    }
    ActionIter.fetch_sub(1, std::memory_order_release);
}

void CParticleManager::StopEffect(int effect_id, int alist_id, BOOL deffered) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - as
    // PlayEffect above; the stop that empties the effect takes the donor's mParticleRemoveCS.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS - як
    // PlayEffect вище; зупинка, що спорожняє ефект, бере mParticleRemoveCS донора.
    SharedParticleActions pa = GetActionListPtr(alist_id);
    VERIFY(pa);
    if (!pa) return;

    ActionIter.fetch_add(1, std::memory_order_relaxed);

    for (auto* action : *pa) {
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - as in PlayEffect (Monolith).
        // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - як у PlayEffect (Monolith).
        if (!action && AnomalyMode())
            continue;
        if (action->type == PASourceID) {
            static_cast<PASource*>(action)->m_Flags.set(PASource::flSilent, TRUE);
        }
    }
    ActionIter.fetch_sub(1, std::memory_order_release);
    
    if (!deffered) {
        SharedParticleEffect pe = GetEffectPtr(effect_id);
        if (pe) {
            std::lock_guard<std::recursive_mutex> cs(ParticleEffect::mParticleRemoveCS);
            pe->p_count = 0;
        }
    }
}

// update&render
void CParticleManager::Update(int effect_id, int alist_id, float dt) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // effect and its list are held by their intrusive_ptr while the actions run ( no flag lock ).
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // ефект і його список тримають їхні intrusive_ptr, поки виконуються дії ( без замка-прапорця ).
    SharedParticleEffect pe = GetEffectPtr(effect_id);
    SharedParticleActions pa = GetActionListPtr(alist_id);

    VERIFY(pa && pe);
    if (!pe || !pa)
        return;

    float kill_old_time = 1.0f;
    for (auto* action : *pa) {
        VERIFY(action);
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - as in PlayEffect (Monolith).
        // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - як у PlayEffect (Monolith).
        if (!action && AnomalyMode())
            continue;
        action->Execute(&*pe, dt, kill_old_time);
    }
}

void CParticleManager::Render(int effect_id) { }

void CParticleManager::Transform(int alist_id, const Fmatrix& full, const Fvector& vel) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // list is held by its intrusive_ptr ( no flag lock ), as in the donor.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // список тримає його intrusive_ptr ( без замка-прапорця ), як у донора.
    SharedParticleActions pa = GetActionListPtr(alist_id);
    VERIFY(pa);
    if (!pa) return;

    Fmatrix mT;
    mT.translate(full.c);

    for (auto* action : *pa) {
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - as in PlayEffect (Monolith).
        // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - як у PlayEffect (Monolith).
        if (!action && AnomalyMode())
            continue;
        const bool r = action->m_Flags.is(ParticleAction::ALLOW_ROTATE);
        const Fmatrix& m = r ? full : mT;
        
        action->Transform(m);
        
        if (action->type == PASourceID) {
            auto* source = static_cast<PASource*>(action);
            source->parent_vel = pVector(vel.x, vel.y, vel.z) * source->parent_motion;
        }
    }
}

// effect
// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - as in the
// donor, every effect function holds the effect by its intrusive_ptr and does nothing for an unknown id
// ( GetParticles gives no particles then ).
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS - як у
// донора, кожна функція ефекту тримає ефект його intrusive_ptr і нічого не робить для невідомого номера
// ( GetParticles тоді не дає частинок ).
void CParticleManager::RemoveParticle(int effect_id, u32 p_id) {
    SharedParticleEffect pe = GetEffectPtr(effect_id);
    if (!pe)
        return;
    pe->Remove(p_id);
}
void CParticleManager::SetMaxParticles(int effect_id, u32 max_particles) {
    SharedParticleEffect pe = GetEffectPtr(effect_id);
    if (!pe)
        return;
    pe->Resize(max_particles);
}
void CParticleManager::SetCallback(int effect_id, OnBirthParticleCB b, OnDeadParticleCB d, void* owner, u32 param) {
    SharedParticleEffect pe = GetEffectPtr(effect_id);
    if (!pe)
        return;
    pe->b_cb = b;
    pe->d_cb = d;
    pe->owner = owner;
    pe->param = param;
}
void CParticleManager::GetParticles(int effect_id, Particle*& particles, u32& cnt) {
    SharedParticleEffect pe = GetEffectPtr(effect_id);
    if (!pe) {
        particles = nullptr;
        cnt = 0;
        return;
    }
    particles = pe->particles;
    cnt = pe->p_count;
}
u32 CParticleManager::GetParticlesCount(int effect_id) {
    SharedParticleEffect pe = GetEffectPtr(effect_id);
    if (!pe)
        return 0;
    return pe->p_count;
}

// action
ParticleAction* CParticleManager::CreateAction(PActionEnum type) {
    ParticleAction* pa = nullptr;
    switch (type) {
    case PAAvoidID:           pa = xr_new<PAAvoid>(); break;
    case PABounceID:          pa = xr_new<PABounce>(); break;
    case PACopyVertexBID:     pa = xr_new<PACopyVertexB>(); break;
    case PADampingID:         pa = xr_new<PADamping>(); break;
    case PAExplosionID:       pa = xr_new<PAExplosion>(); break;
    case PAFollowID:          pa = xr_new<PAFollow>(); break;
    case PAGravitateID:       pa = xr_new<PAGravitate>(); break;
    case PAGravityID:         pa = xr_new<PAGravity>(); break;
    case PAJetID:             pa = xr_new<PAJet>(); break;
    case PAKillOldID:         pa = xr_new<PAKillOld>(); break;
    case PAMatchVelocityID:   pa = xr_new<PAMatchVelocity>(); break;
    case PAMoveID:            pa = xr_new<PAMove>(); break;
    case PAOrbitLineID:       pa = xr_new<PAOrbitLine>(); break;
    case PAOrbitPointID:      pa = xr_new<PAOrbitPoint>(); break;
    case PARandomAccelID:     pa = xr_new<PARandomAccel>(); break;
    case PARandomDisplaceID:  pa = xr_new<PARandomDisplace>(); break;
    case PARandomVelocityID:  pa = xr_new<PARandomVelocity>(); break;
    case PARestoreID:         pa = xr_new<PARestore>(); break;
    case PASinkID:            pa = xr_new<PASink>(); break;
    case PASinkVelocityID:    pa = xr_new<PASinkVelocity>(); break;
    case PASourceID:          pa = xr_new<PASource>(); break;
    case PASpeedLimitID:      pa = xr_new<PASpeedLimit>(); break;
    case PATargetColorID:     pa = xr_new<PATargetColor>(); break;
    case PATargetSizeID:      pa = xr_new<PATargetSize>(); break;
    case PATargetRotateID:
    case PATargetRotateDID:   pa = xr_new<PATargetRotate>(); break;
    case PATargetVelocityID:
    case PATargetVelocityDID: pa = xr_new<PATargetVelocity>(); break;
    case PAVortexID:          pa = xr_new<PAVortex>(); break;
    case PATurbulenceID:      pa = xr_new<PATurbulence>(); break;
    case PAScatterID:         pa = xr_new<PAScatter>(); break;
    default: NODEFAULT;
    }
    
    if (pa) pa->type = type;
    return pa;
}

u32 CParticleManager::LoadActions(int alist_id, IReader& R) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // list is held by its intrusive_ptr; an unknown id loads nothing, as in the donor.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // список тримає його intrusive_ptr; для невідомого номера нічого не завантажується, як у донора.
    SharedParticleActions pa = GetActionListPtr(alist_id);
    VERIFY(pa);
    if (!pa)
        return 0;
    pa->clear();
    
    if (R.length()) {
        u32 cnt = R.r_u32();
        // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - as
        // in the donor, room for all actions of the list at once ( ParticleActions::reserve ).
        // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS - як
        // у донора, місце для всіх дій списку одразу ( ParticleActions::reserve ).
        pa->reserve(cnt);
        for (u32 k = 0; k < cnt; k++) {
            // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - as in Anomaly (Monolith LoadActions), the type
            // u32(-1) marks an empty entry (SaveActions below) and is skipped; only with DX11 (AnomalyMode).
            // The type is read into a variable first; without DX11 the same reading as before.
            // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - як в Anomaly (Monolith LoadActions), тип
            // u32(-1) позначає порожній запис (SaveActions нижче) і пропускається; лише з DX11 (AnomalyMode).
            // Тип спершу читається у змінну; без DX11 - те саме читання, що й раніше.
            const u32 type = R.r_u32();
            if (type == u32(-1) && AnomalyMode())
                continue;
            auto* act = CreateAction(static_cast<PActionEnum>(type));
            act->Load(R);
            pa->append(act);
        }
    }
    return static_cast<u32>(pa->size());
}

void CParticleManager::SaveActions(int alist_id, IWriter& W) {
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // list is held by its intrusive_ptr ( no flag lock ); an unknown id writes nothing, as in the donor.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // список тримає його intrusive_ptr ( без замка-прапорця ); для невідомого номера нічого не
    // записується, як у донора.
    SharedParticleActions pa = GetActionListPtr(alist_id);
    VERIFY(pa);
    if (!pa)
        return;
    
    W.w_u32(static_cast<u32>(pa->size()));
    
    for (auto* action : *pa) {
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - as in Anomaly (Monolith SaveActions): with DX11
        // (AnomalyMode) every action is written with its type, as LoadActions reads it, and an empty entry
        // as u32(-1); without DX11 as before.
        // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - як в Anomaly (Monolith SaveActions): з DX11
        // (AnomalyMode) кожна дія записується зі своїм типом, як її читає LoadActions, а порожній запис - як
        // u32(-1); без DX11 - як раніше.
        if (AnomalyMode()) {
            if (!action) {
                W.w_u32(u32(-1));
                continue;
            }
            W.w_u32(action->type);
        }
        action->Save(W);
    }
}