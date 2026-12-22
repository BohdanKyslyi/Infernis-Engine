#ifndef particle_actionsH
#define particle_actionsH
#pragma once

namespace PAPI {

struct ParticleEffect;

struct PARTICLES_API ParticleAction {
    enum { ALLOW_ROTATE = (1 << 1) };
    Flags32 m_Flags;
    PActionEnum type;
    
    ParticleAction() { m_Flags.zero(); }
    
    virtual ~ParticleAction() = default;

    virtual void Execute(ParticleEffect* pe, const float dt, float& m_max) = 0;
    virtual void Transform(const Fmatrix& m) = 0;

    virtual void Load(IReader& F) = 0;
    virtual void Save(IWriter& F) = 0;
};

using PAVec = xr_vector<ParticleAction*>;
using PAVecIt = PAVec::iterator;

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - as the donor,
// an action list lives in the manager's map under an intrusive_ptr with an atomic count
// ( xrCore\intrusive_ptr.h ): a thread that walks it keeps it alive while another one removes it.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS - як у донора,
// список дій живе в таблиці менеджера під intrusive_ptr з атомарним лічильником: потік, що його
// обходить, тримає його живим, поки інший його прибирає.
class ParticleActions : public intrusive_base_atomic {
    PAVec actions;
    bool m_bLocked = false;

public:
    ParticleActions() {
        actions.reserve(4);
    }
    
    ~ParticleActions() { clear(); }
    
    void clear() {
        R_ASSERT(!m_bLocked);
        for (auto* action : actions) {
            xr_delete(action);
        }
        actions.clear();
    }
    
    void append(ParticleAction* pa) {
        R_ASSERT(!m_bLocked);
        actions.push_back(pa);
    }
    
    [[nodiscard]] bool empty() const { return actions.empty(); }
    [[nodiscard]] PAVecIt begin() { return actions.begin(); }
    [[nodiscard]] PAVecIt end() { return actions.end(); }
    [[nodiscard]] int size() const { return static_cast<int>(actions.size()); }
    
    void resize(int cnt) {
        R_ASSERT(!m_bLocked);
        actions.resize(cnt);
    }

    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
    // donor's reserve ( its particle_actions.h ): LoadActions makes room for all actions of a list at once.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
    // reserve донора: LoadActions одразу дає місце для всіх дій списку.
    void reserve(u32 capacity) { actions.reserve(capacity); }
    
    void copy(ParticleActions* src);
    
    void lock() {
        R_ASSERT(!m_bLocked);
        m_bLocked = true;
    }
    
    void unlock() {
        R_ASSERT(m_bLocked);
        m_bLocked = false;
    }
};

}; // namespace PAPI
#endif