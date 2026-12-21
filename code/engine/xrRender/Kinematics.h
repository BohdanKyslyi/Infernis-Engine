#ifndef Kinematics_included
#define Kinematics_included
#pragma once

#include "RenderVisual.h"

typedef void (*UpdateCallback)(IKinematics* P);

class CBoneData;
class IBoneData;
class IKinematicsAnimated;
class IRenderVisual;
class CBoneInstance;
struct SEnumVerticesCallback;

// 10 fps
#define UCalc_Interval (u32(100))

class IKinematics {
public:
    typedef xr_vector<std::pair<std::string, u16>> accel;
    struct pick_result {
        Fvector normal;
        float dist;
        Fvector tri[3];
    };

public:
    virtual void Bone_Calculate(CBoneData* bd, Fmatrix* parent) = 0;
    virtual void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool ignore_callbacks) = 0;

    virtual bool PickBone(const Fmatrix& parent_xform, pick_result& r, float dist,
                          const Fvector& start, const Fvector& dir, u16 bone_id) = 0;
    virtual void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) = 0;

    // Low level interface
    virtual u16 LL_BoneID(const std::string_view B) = 0;
    virtual LPCSTR LL_BoneName_dbg(u16 ID) = 0;

    virtual CInifile* LL_UserData() = 0;
    virtual accel* LL_Bones() = 0;

    virtual ICF CBoneInstance& LL_GetBoneInstance(u16 bone_id) = 0;

    virtual CBoneData& LL_GetData(u16 bone_id) = 0;

    virtual const IBoneData& GetBoneData(u16 bone_id) const = 0;

    virtual u16 LL_BoneCount() const = 0;
    virtual u16 LL_VisibleBoneCount() = 0;

    virtual ICF Fmatrix& LL_GetTransform(u16 bone_id) = 0;
    virtual ICF const Fmatrix& LL_GetTransform(u16 bone_id) const = 0;

    virtual ICF Fmatrix& LL_GetTransform_R(u16 bone_id) = 0;
    virtual Fobb& LL_GetBox(u16 bone_id) = 0;
    virtual const Fbox& GetBox() const = 0;
    virtual void LL_GetBindTransform(xr_vector<Fmatrix>& matrices) = 0;
    virtual int LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups) = 0;

    virtual u16 LL_GetBoneRoot() = 0;
    virtual void LL_SetBoneRoot(u16 bone_id) = 0;

    virtual BOOL LL_GetBoneVisible(u16 bone_id) = 0;
    virtual void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive) = 0;
    virtual u64 LL_GetBonesVisible() = 0;
    virtual void LL_SetBonesVisible(u64 mask) = 0;

    // Main functionality
    virtual void CalculateBones(BOOL bForceExact = FALSE) = 0; // Recalculate skeleton
    virtual void CalculateBones_Invalidate() = 0;
    virtual void Callback(UpdateCallback C, void* Param) = 0;

    //	Callback: data manipulation
    virtual void SetUpdateCallback(UpdateCallback pCallback) = 0;
    virtual void SetUpdateCallbackParam(void* pCallbackParam) = 0;

    virtual UpdateCallback GetUpdateCallback() = 0;
    virtual void* GetUpdateCallbackParam() = 0;
    // UpdateCallback						Update_Callback;
    // void*								Update_Callback_Param;
    virtual IRenderVisual* dcast_RenderVisual() = 0;
    virtual IKinematicsAnimated* dcast_PKinematicsAnimated() = 0;

    // Written by Ivan Danko, 2026-12-17: this skeleton's bone lock for the game code off the main thread. With
    // "mt_scheduler" 1 / 2 the scheduled updates run on the secondary thread while the main thread draws and
    // calculates the bones; the render holds this lock while it calculates this skeleton ( R4: the skeleton's own
    // lock, with "r__mt_bones 0" the one lock of all skeletons first; R1-R3: the one lock of all skeletons ), so the
    // bone callbacks, their params and the animation blends do not change under the calculation. A thread that holds
    // no skeleton lock waits for it; a thread that holds one only tries ( two threads never wait for each other ):
    // false = not locked, one log line a session. mt_bones_unlock only after a true; mt_bones_scope below does both.
    // Monolith MT has a lock here too ( Include\xrRender\Kinematics.h:26 UCalc_Mutex ), but its game code takes it
    // only for some reads of the bones.
    // Створено (Ivan Danko, 2026-12-17): замок кісток цього скелета для коду гри поза головним потоком. З
    // "mt_scheduler" 1 / 2 оновлення за розкладом ідуть у другому потоці, поки головний потік малює й рахує кістки;
    // рендер тримає цей замок, поки рахує цей скелет ( R4: власний замок скелета, з "r__mt_bones 0" спершу один замок
    // усіх скелетів; R1-R3: один замок усіх скелетів ), тож зворотні виклики кісток, їхні параметри й суміші анімацій
    // не змінюються під час розрахунку. Потік, що не тримає жодного замка скелета, чекає на нього; потік, що тримає
    // замок, лише пробує ( два потоки ніколи не чекають один на одного ): false = не заблоковано, один рядок журналу
    // за сесію. mt_bones_unlock - лише після true; mt_bones_scope нижче робить обидва. Monolith MT теж має тут замок
    // ( Include\xrRender\Kinematics.h:26 UCalc_Mutex ), але його код гри бере його лише для деяких читань кісток.
    virtual bool mt_bones_lock() = 0;
    virtual void mt_bones_unlock() = 0;

// debug
#ifdef DEBUG
    virtual void DebugRender(Fmatrix& XFORM) = 0;
    virtual shared_str getDebugName() = 0;
#endif
};

IC IKinematics* PKinematics(IRenderVisual* V) { return V ? V->dcast_PKinematics() : 0; }

// Written by Ivan Danko, 2026-12-17: IKinematics::mt_bones_lock for the time of a scope ( a null skeleton = nothing )
// Створено (Ivan Danko, 2026-12-17): IKinematics::mt_bones_lock на час області ( порожній скелет = нічого )
class mt_bones_scope {
    IKinematics* m_kinematics;
    bool m_locked;

public:
    explicit mt_bones_scope(IKinematics* kinematics)
        : m_kinematics(kinematics), m_locked(kinematics ? kinematics->mt_bones_lock() : false) {}
    ~mt_bones_scope() {
        if (m_locked)
            m_kinematics->mt_bones_unlock();
    }
    bool locked() const { return m_locked; }
    mt_bones_scope(const mt_bones_scope&) = delete;
    mt_bones_scope& operator=(const mt_bones_scope&) = delete;
};

#endif //	Kinematics_included