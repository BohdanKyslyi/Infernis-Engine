// ModelPool.h: interface for the CModelPool class.
//////////////////////////////////////////////////////////////////////
#ifndef ModelPoolH
#define ModelPoolH
#pragma once

// refs
class dxRender_Visual;
namespace PS {
struct SEmitter;
};

// defs
class ECORE_API CModelPool {
private:
    friend class CRender;

    struct str_pred {
        IC bool operator()(const shared_str& x, const shared_str& y) const {
            return xr_strcmp(x, y) < 0;
        }
    };
    struct ModelDef {
        shared_str name;
        dxRender_Visual* model;
        u32 refs;
        ModelDef() {
            refs = 0;
            model = 0;
        }
    };

    typedef xr_multimap<shared_str, dxRender_Visual*, str_pred> POOL;
    typedef POOL::iterator POOL_IT;
    typedef xr_map<dxRender_Visual*, shared_str> REGISTRY;
    typedef REGISTRY::iterator REGISTRY_IT;

private:
    xr_vector<ModelDef> Models;                 // Reference / Base
    xr_vector<dxRender_Visual*> ModelsToDelete; //
    REGISTRY Registry;                          // Just pairing of pointer / Name
    POOL Pool;                                  // Unused / Inactive
    BOOL bLogging;
    BOOL bForceDiscard;
    BOOL bAllowChildrenDuplicate;
#if RENDER == R_R4
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4c - the deferred
    // delete queue of particle visuals ( donor ModelPool.h ). Any thread may fill it; the main thread empties it at
    // the top of CRender::OnFrame ( the donor: at the start of the frame, device.cpp ModelDefferClear ).
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4в плану FPS - черга
    // відкладеного видалення візуалів частинок ( ModelPool.h донора ). Заповнювати її може будь-який потік; спорожнює
    // її головний потік на початку CRender::OnFrame ( у донора - на початку кадру, device.cpp ModelDefferClear ).
    xr_vector<dxRender_Visual*> ModelsToDeleteDeffer;
    std::recursive_mutex deffered_del_lock;
#endif

    void Destroy();

public:
    CModelPool();
    virtual ~CModelPool();
    dxRender_Visual* Instance_Create(u32 Type);
    dxRender_Visual* Instance_Duplicate(dxRender_Visual* V);
    dxRender_Visual* Instance_Load(LPCSTR N, BOOL allow_register);
    dxRender_Visual* Instance_Load(LPCSTR N, IReader* data, BOOL allow_register);
    void Instance_Register(LPCSTR N, dxRender_Visual* V);
    dxRender_Visual* Instance_Find(LPCSTR N);

    dxRender_Visual* CreatePE(PS::CPEDef* source);
    dxRender_Visual* CreatePG(PS::CPGDef* source);
    dxRender_Visual* Create(LPCSTR name, IReader* data = 0);
    dxRender_Visual* CreateChild(LPCSTR name, IReader* data);
    void Delete(dxRender_Visual*& V, BOOL bDiscard = FALSE);
    void Discard(dxRender_Visual*& V, BOOL b_complete);
    void DeleteInternal(dxRender_Visual*& V, BOOL bDiscard = FALSE);
    void DeleteQueue();
#if RENDER == R_R4
    // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4c - put a visual into
    // the deferred delete queue ( any thread ) / delete the whole queue ( main thread ); donor ModelPool.h.
    // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4в плану FPS - покласти візуал
    // у чергу відкладеного видалення ( будь-який потік ) / видалити всю чергу ( головний потік ); ModelPool.h донора.
    void DeleteDeffered(dxRender_Visual*& V);
    void DeleteQueuedDeffer();
#endif

    void Logging(BOOL bEnable) { bLogging = bEnable; }

    void Prefetch();
    void ClearPool(BOOL b_complete);

    void dump();

    void memory_stats(u32& vb_mem_video, u32& vb_mem_system, u32& ib_mem_video, u32& ib_mem_system);
#ifdef _EDITOR
    void OnDeviceDestroy();
    void Render(dxRender_Visual* m_pVisual, const Fmatrix& mTransform, int priority, bool strictB2F,
                float m_fLOD);
    void RenderSingle(dxRender_Visual* m_pVisual, const Fmatrix& mTransform, float m_fLOD);
#endif
};
#endif // ModelPoolH
