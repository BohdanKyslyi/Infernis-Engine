#include "stdafx.h"
#include "igame_level.h"
#include "xr_collide_form.h"
#include "xr_object.h"
#include "../xrcdb/xr_area.h"
#include "x_ray.h"
#include "xrLevel.h"
#include "fmesh.h"
#include "../xrCDB/frustum.h"

//#include "skeletoncustom.h"
#include "xrRender/Kinematics.h"
#include "bone.h"
#ifdef DEBUG
IC float DET(const Fmatrix& a) {
    return ((a._11 * (a._22 * a._33 - a._23 * a._32) - a._12 * (a._21 * a._33 - a._23 * a._31) +
             a._13 * (a._21 * a._32 - a._22 * a._31)));
}
#include "objectdump.h"
#endif
using namespace collide;

// Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - a skeleton's ray test changes the skeleton: its top
// level ( BuildTopLevel ) and its elements ( BuildState makes the list again when the visible bones change ). Several
// threads test at once: the AI vision's tasks ( Feel_Vision.cpp ), and since step 1.1 the secondary thread's vision
// beside the render's ray tests ( LightTrack.cpp, the particles ). So one thread at a time tests a skeleton: 64
// locks, a skeleton takes the one its address picks. A thread that holds one never waits for another lock and never
// calculates the bones under it ( _RayQuery calculates them before it takes the lock ).
// Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - перевірка скелета променем змінює скелет: його
// верхній рівень ( BuildTopLevel ) і його елементи ( BuildState робить список знову, коли змінюються видимі кістки ).
// Кілька потоків перевіряють одночасно: задачі зору ШІ ( Feel_Vision.cpp ) і, від кроку 1.1, зір другого потоку
// поруч із перевірками променем рендера ( LightTrack.cpp, частинки ). Тож скелет перевіряє один потік за раз: 64
// замки, скелет бере той, який вибирає його адреса. Потік, що тримає замок, ніколи не чекає іншого замка й ніколи
// не рахує під ним кістки ( _RayQuery рахує їх до того, як бере замок ).
namespace {
const u32 skeleton_locks_count = 64;
SRWLOCK skeleton_locks[skeleton_locks_count] = {}; // all zero = SRWLOCK_INIT
thread_local bool skeleton_lock_held = false;      // this thread holds one: BuildState leaves the bones as they are

class skeleton_lock_scope {
    SRWLOCK* m_lock;

public:
    explicit skeleton_lock_scope(const void* skeleton)
        : m_lock(&skeleton_locks[(reinterpret_cast<uintptr_t>(skeleton) >> 4) % skeleton_locks_count]) {
        lock();
    }
    ~skeleton_lock_scope() { unlock(); }
    void lock() {
        AcquireSRWLockExclusive(m_lock);
        skeleton_lock_held = true;
    }
    void unlock() {
        skeleton_lock_held = false;
        ReleaseSRWLockExclusive(m_lock);
    }
    skeleton_lock_scope(const skeleton_lock_scope&) = delete;
    skeleton_lock_scope& operator=(const skeleton_lock_scope&) = delete;
};
} // namespace

// Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - true while this thread runs an AI vision task
// ( Feel_Vision.cpp ): its ray tests take the bones as they are, as Monolith MT always does and as mt_skip_bones does
// beside the render
// Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - true, поки цей потік виконує задачу зору ШІ
// ( Feel_Vision.cpp ): його перевірки променем беруть кістки такими, як вони є, як завжди робить Monolith MT і як
// робить mt_skip_bones поруч із рендером
thread_local bool g_ray_test_bones_as_is = false;
//----------------------------------------------------------------------
// Class	: CXR_CFObject
// Purpose	: stores collision form
//----------------------------------------------------------------------
ICollisionForm::ICollisionForm(CObject* _owner, ECollisionFormType tp) {
    owner = _owner;
    m_type = tp;
    bv_sphere.identity();
}

ICollisionForm::~ICollisionForm() {}

//----------------------------------------------------------------------------------
void CCF_Skeleton::SElement::center(Fvector& center) const {
    switch (type) {
    case SBoneShape::stBox:
        center.set(-b_IM.c.dotproduct(b_IM.i), -b_IM.c.dotproduct(b_IM.j),
                   -b_IM.c.dotproduct(b_IM.k));
        break;
    case SBoneShape::stSphere:
        center.set(s_sphere.P);
        break;
    case SBoneShape::stCylinder:
        center.set(c_cylinder.m_center);
        break;
    default:
        NODEFAULT;
    }
}
bool pred_find_elem(const CCF_Skeleton::SElement& E, u16 elem) { return E.elem_id < elem; }
bool CCF_Skeleton::_ElementCenter(u16 elem_id, Fvector& e_center) {
    auto it = std::lower_bound(elements.begin(), elements.end(), elem_id, pred_find_elem);
    if (it->elem_id == elem_id) {
        it->center(e_center);
        return true;
    }
    return false;
}

IC bool RAYvsOBB(const Fmatrix& IM, const Fvector& b_hsize, const Fvector& S, const Fvector& D,
                 float& R, BOOL bCull) {
    Fbox E = { -b_hsize.x, -b_hsize.y, -b_hsize.z, b_hsize.x, b_hsize.y, b_hsize.z };
    // XForm world-2-local
    Fvector SL, DL, PL;
    IM.transform_tiny(SL, S);
    IM.transform_dir(DL, D);

    // Actual test
    Fbox::ERP_Result rp_res = E.Pick2(SL, DL, PL);
    if ((rp_res == Fbox::rpOriginOutside) || (!bCull && (rp_res == Fbox::rpOriginInside))) {
        float d = PL.distance_to_sqr(SL);
        if (d < R * R) {
            R = std::sqrt(d);
            VERIFY(R >= 0.f);
            return true;
        }
    }
    return false;
}
IC bool RAYvsSPHERE(const Fsphere& s_sphere, const Fvector& S, const Fvector& D, float& R,
                    BOOL bCull) {
    Fsphere::ERP_Result rp_res = s_sphere.intersect(S, D, R);
    VERIFY(R >= 0.f);
    return ((rp_res == Fsphere::rpOriginOutside) ||
            (!bCull && (rp_res == Fsphere::rpOriginInside)));
}
IC bool RAYvsCYLINDER(const Fcylinder& c_cylinder, const Fvector& S, const Fvector& D, float& R,
                      BOOL bCull) {
    // Actual test
    Fcylinder::ERP_Result rp_res = c_cylinder.intersect(S, D, R);
    VERIFY(R >= 0.f);
    return ((rp_res == Fcylinder::rpOriginOutside) ||
            (!bCull && (rp_res == Fcylinder::rpOriginInside)));
}

CCF_Skeleton::CCF_Skeleton(CObject* O) : ICollisionForm(O, cftObject) {
    // getVisData
    IRenderVisual* pVisual = O->Visual();
    // IKinematics* K	= PKinematics(pVisual); VERIFY3(K,"Can't create skeleton without
    // Kinematics.",*O->cNameVisual());
    IKinematics* K = PKinematics(pVisual);
    VERIFY3(K, "Can't create skeleton without Kinematics.", *O->cNameVisual());
    // bv_box.set		(K->vis.box);
    bv_box.set(pVisual->getVisData().box);
    bv_box.getsphere(bv_sphere.P, bv_sphere.R);
    vis_mask = 0;
}

void CCF_Skeleton::BuildState() {
    dwFrame = Device.dwFrame;
    IRenderVisual* pVisual = owner->Visual();
    IKinematics* K = PKinematics(pVisual);
    // Edited by Ivan Danko, 2026-12-11: step 1.1 "mt_scheduler" ( B2 ) - while the secondary thread runs beside the
    // render ( mt_scheduler 1 / 2, xrSheduler.h mt_skip_bones ), a ray test takes the bones as they are: the render
    // calculates the bones on the main thread at that time under the one bones' mutex ( SkeletonCustom.cpp
    // UCalc_Mutex ), so the render would wait, and the objects' bone callbacks would run on the secondary thread
    // beside the render. Monolith MT never calculates the bones here. 0: as before.
    // Змінено (Ivan Danko, 2026-12-11): крок 1.1 "mt_scheduler" ( B2 ) - поки другий потік працює поруч із рендером
    // ( mt_scheduler 1 / 2, xrSheduler.h mt_skip_bones ), перевірка променем бере кістки такими, як вони є: рендер у
    // цей час рахує кістки в головному потоці під одним м'ютексом кісток ( SkeletonCustom.cpp UCalc_Mutex ), тож
    // рендер би чекав, а зворотні виклики кісток об'єктів працювали б у другому потоці поруч із рендером. Monolith MT
    // ніколи не рахує тут кістки. 0: як раніше.
    // Edited by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - and never under a skeleton lock: _RayQuery calculates
    // them before it takes the lock ( skeleton_locks above )
    // Змінено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - і ніколи під замком скелета: _RayQuery рахує їх до
    // того, як бере замок ( skeleton_locks вище )
    if (!Engine.Sheduler.mt_skip_bones() && !skeleton_lock_held)
        K->CalculateBones();
    const Fmatrix& L2W = owner->XFORM();

    if (vis_mask != K->LL_GetBonesVisible()) {
        vis_mask = K->LL_GetBonesVisible();
        elements.clear();
        bv_box.set(pVisual->getVisData().box);
        bv_box.getsphere(bv_sphere.P, bv_sphere.R);
        for (u16 i = 0; i < K->LL_BoneCount(); i++) {
            if (!K->LL_GetBoneVisible(i))
                continue;
            SBoneShape& shape = K->LL_GetData(i).shape;
            if (SBoneShape::stNone == shape.type)
                continue;
            if (shape.flags.is(SBoneShape::sfNoPickable))
                continue;
            elements.push_back(SElement(i, shape.type));
        }
    }

    for (auto I = elements.begin(); I != elements.end(); I++) {
        if (!I->valid())
            continue;
        SBoneShape& shape = K->LL_GetData(I->elem_id).shape;
        Fmatrix ME, T, TW;
        const Fmatrix& Mbone = K->LL_GetTransform(I->elem_id);

        VERIFY2(DET(Mbone) > EPS, (make_string("0 scale bone matrix, %d \n", I->elem_id) +
                                   dbg_object_full_dump_string(owner))
                                      .c_str());

        switch (I->type) {
        case SBoneShape::stBox: {
            const Fobb& B = shape.box;
            B.xform_get(ME);

            // VERIFY2( DET(ME)>EPS, ( make_string("0 scale bone matrix, %d \n", I->elem_id ) +
            // dbg_object_full_dump_string( owner ) ).c_str()  );

            I->b_hsize.set(B.m_halfsize);
            // prepare matrix World to Element
            T.mul_43(Mbone, ME); // model space
            TW.mul_43(L2W, T);   // world space
            bool b = I->b_IM.invert_b(TW);
            // check matrix validity
            if (!b) {
                Msg("! ERROR: invalid bone xform . Bone disabled.");
                Msg("! ERROR: bone_id=[%d], world_pos[%f,%f,%f]", I->elem_id, VPUSH(TW.c));
                Msg("visual name %s", owner->cNameVisual().c_str());
                Msg("object name %s", owner->cName().c_str());
#ifdef DEBUG
                Msg(dbg_object_full_dump_string(owner).c_str());
#endif                                //#ifdef DEBUG
                I->elem_id = u16(-1); //. hack - disable invalid bone
            }
        } break;
        case SBoneShape::stSphere: {
            const Fsphere& S = shape.sphere;
            Mbone.transform_tiny(I->s_sphere.P, S.P);
            L2W.transform_tiny(I->s_sphere.P);
            I->s_sphere.R = S.R;
        } break;
        case SBoneShape::stCylinder: {
            const Fcylinder& C = shape.cylinder;
            Mbone.transform_tiny(I->c_cylinder.m_center, C.m_center);
            L2W.transform_tiny(I->c_cylinder.m_center);
            Mbone.transform_dir(I->c_cylinder.m_direction, C.m_direction);
            L2W.transform_dir(I->c_cylinder.m_direction);
            I->c_cylinder.m_height = C.m_height;
            I->c_cylinder.m_radius = C.m_radius;
        } break;
        }
    }
}

void CCF_Skeleton::BuildTopLevel() {
    dwFrameTL = Device.dwFrame;
    IRenderVisual* K = owner->Visual();
    vis_data& vis = K->getVisData();
    Fbox& B = vis.box;
    bv_box.min.average(B.min);
    bv_box.max.average(B.max);
    bv_box.grow(0.05f);
    bv_sphere.P.average(vis.sphere.P);
    bv_sphere.R += vis.sphere.R;
    bv_sphere.R *= 0.5f;
    VERIFY(xr::valid(bv_sphere));
}

BOOL CCF_Skeleton::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R) {
    // Edited by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - one ray test of this skeleton at a time
    // ( skeleton_locks above )
    // Змінено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - одна перевірка цього скелета променем за раз
    // ( skeleton_locks вище )
    skeleton_lock_scope lock(this);
    if (dwFrameTL != Device.dwFrame)
        BuildTopLevel();

    Fsphere w_bv_sphere;
    owner->XFORM().transform_tiny(w_bv_sphere.P, bv_sphere.P);
    w_bv_sphere.R = bv_sphere.R;

    //
    float tgt_dist = Q.range;
    float aft[2];
    int quant;
    Fsphere::ERP_Result res = w_bv_sphere.intersect(Q.start, Q.dir, tgt_dist, quant, aft);
    if ((Fsphere::rpNone == res) || ((Fsphere::rpOriginOutside == res) && (aft[0] > tgt_dist)))
        return FALSE;

    // Written by Ivan Danko, 2026-12-11: step 1.2 "ai_mt_vision" - the bones of a state about to be built, outside the
    // lock ( skeleton_locks above ); as before only when the state is built below, never beside the render
    // ( mt_skip_bones ), and never on a vision task's thread ( g_ray_test_bones_as_is )
    // Створено (Ivan Danko, 2026-12-11): крок 1.2 "ai_mt_vision" - кістки стану, який зараз будуватиметься, поза
    // замком ( skeleton_locks вище ); як раніше, лише коли стан будується нижче, ніколи поруч із рендером
    // ( mt_skip_bones ) і ніколи в потоці задачі зору ( g_ray_test_bones_as_is )
    if (!Engine.Sheduler.mt_skip_bones() && !g_ray_test_bones_as_is) {
        IKinematics* K = PKinematics(owner->Visual());
        if (dwFrame != Device.dwFrame || K->LL_GetBonesVisible() != vis_mask) {
            lock.unlock();
            K->CalculateBones();
            lock.lock();
        }
    }
    if (dwFrame != Device.dwFrame)
        BuildState();
    else {
        IKinematics* K = PKinematics(owner->Visual());
        if (K->LL_GetBonesVisible() != vis_mask) {
            // Model changed between ray-picks
            dwFrame = Device.dwFrame - 1;
            BuildState();
        }
    }

    BOOL bHIT = FALSE;
    for (auto I = elements.begin(); I != elements.end(); I++) {
        if (!I->valid())
            continue;
        bool res = false;
        float range = Q.range;
        switch (I->type) {
        case SBoneShape::stBox:
            res = RAYvsOBB(I->b_IM, I->b_hsize, Q.start, Q.dir, range, Q.flags & CDB::OPT_CULL);
            break;
        case SBoneShape::stSphere:
            res = RAYvsSPHERE(I->s_sphere, Q.start, Q.dir, range, Q.flags & CDB::OPT_CULL);

            break;
        case SBoneShape::stCylinder:
            res = RAYvsCYLINDER(I->c_cylinder, Q.start, Q.dir, range, Q.flags & CDB::OPT_CULL);
            break;
        }
        if (res) {
            bHIT = TRUE;
            R.append_result(owner, range, I->elem_id, Q.flags & CDB::OPT_ONLYNEAREST);
            if (Q.flags & CDB::OPT_ONLYFIRST)
                break;
        }
    }
    return bHIT;
}

//----------------------------------------------------------------------------------
CCF_EventBox::CCF_EventBox(CObject* O) : ICollisionForm(O, cftShape) {
    Fvector A[8], B[8];
    A[0].set(-1, -1, -1);
    A[1].set(-1, -1, +1);
    A[2].set(-1, +1, +1);
    A[3].set(-1, +1, -1);
    A[4].set(+1, +1, +1);
    A[5].set(+1, +1, -1);
    A[6].set(+1, -1, +1);
    A[7].set(+1, -1, -1);

    const Fmatrix& T = O->XFORM();
    for (int i = 0; i < 8; i++) {
        A[i].mul(.5f);
        T.transform_tiny(B[i], A[i]);
    }
    bv_box.set(-.5f, -.5f, -.5f, +.5f, +.5f, +.5f);
    Fvector R;
    R.set(bv_box.min);
    T.transform_dir(R);
    bv_sphere.R = R.magnitude();

    Planes[0].build(B[0], B[3], B[5]);
    Planes[1].build(B[1], B[2], B[3]);
    Planes[2].build(B[6], B[5], B[4]);
    Planes[3].build(B[4], B[2], B[1]);
    Planes[4].build(B[3], B[2], B[4]);
    Planes[5].build(B[1], B[0], B[6]);
}

BOOL CCF_EventBox::Contact(CObject* O) {
    IRenderVisual* V = O->Visual();
    vis_data& vis = V->getVisData();
    Fvector& P = vis.sphere.P;
    float R = vis.sphere.R;

    Fvector PT;
    O->XFORM().transform_tiny(PT, P);

    for (int i = 0; i < 6; i++) {
        if (Planes[i].classify(PT) > R)
            return FALSE;
    }
    return TRUE;
}
BOOL CCF_EventBox::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R) { return FALSE; }
/*
void CCF_EventBox::_BoxQuery(const Fbox& B, const Fmatrix& M, u32 flags)
{   return; }
*/

//----------------------------------------------------------------------------------
//----------------------------------------------------------------------------------
//----------------------------------------------------------------------------------
CCF_Shape::CCF_Shape(CObject* _owner) : ICollisionForm(_owner, cftShape) {}
BOOL CCF_Shape::_RayQuery(const collide::ray_defs& Q, collide::rq_results& R) {
    // Convert ray into local model space
    Fvector dS, dD;
    Fmatrix temp;
    temp.invert(owner->XFORM());
    temp.transform_tiny(dS, Q.start);
    temp.transform_dir(dD, Q.dir);

    //
    if (!bv_sphere.intersect(dS, dD))
        return FALSE;

    BOOL bHIT = FALSE;
    for (u32 el = 0; el < shapes.size(); el++) {
        shape_def& shape = shapes[el];
        float range = Q.range;
        switch (shape.type) {
        case 0: { // sphere
            Fsphere::ERP_Result rp_res = shape.data.sphere.intersect(dS, dD, range);
            if ((rp_res == Fsphere::rpOriginOutside) ||
                (!(Q.flags & CDB::OPT_CULL) && (rp_res == Fsphere::rpOriginInside))) {
                bHIT = TRUE;
                R.append_result(owner, range, el, Q.flags & CDB::OPT_ONLYNEAREST);
                if (Q.flags & CDB::OPT_ONLYFIRST)
                    return TRUE;
            }
        } break;
        case 1: // box
        {
            Fbox box;
            box.identity();
            Fmatrix& B = shape.data.ibox;
            Fvector S1, D1, P;
            B.transform_tiny(S1, dS);
            B.transform_dir(D1, dD);
            Fbox::ERP_Result rp_res = box.Pick2(S1, D1, P);
            if ((rp_res == Fbox::rpOriginOutside) ||
                (!(Q.flags & CDB::OPT_CULL) && (rp_res == Fbox::rpOriginInside))) {
                float d = P.distance_to_sqr(dS);
                if (d < range * range) {
                    range = std::sqrt(d);
                    bHIT = TRUE;
                    R.append_result(owner, range, el, Q.flags & CDB::OPT_ONLYNEAREST);
                    if (Q.flags & CDB::OPT_ONLYFIRST)
                        return TRUE;
                }
            }
        } break;
        }
    }
    return bHIT;
}
/*
void CCF_Shape::_BoxQuery(const Fbox& B, const Fmatrix& M, u32 flags)
{   return; }
*/
void CCF_Shape::add_sphere(Fsphere& S) {
    shapes.push_back(shape_def());
    shapes.back().type = 0;
    shapes.back().data.sphere.set(S);
}

void CCF_Shape::add_box(Fmatrix& B) {
    shapes.push_back(shape_def());
    shapes.back().type = 1;
    shapes.back().data.box.set(B);
    shapes.back().data.ibox.invert(B);
}

void CCF_Shape::ComputeBounds() {
    bv_box.invalidate();

    BOOL bCalcSphere = (shapes.size() > 1);
    for (u32 el = 0; el < shapes.size(); el++) {
        switch (shapes[el].type) {
        case 0: // sphere
        {
            Fsphere T = shapes[el].data.sphere;
            Fvector P;
            P.set(T.P);
            P.sub(T.R);
            bv_box.modify(P);
            P.set(T.P);
            P.add(T.R);
            bv_box.modify(P);
            bv_sphere = T;
        } break;
        case 1: // box
        {
            Fvector A, B;
            Fmatrix& T = shapes[el].data.box;

            // Build points
            A.set(-.5f, -.5f, -.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(-.5f, -.5f, +.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(-.5f, +.5f, +.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(-.5f, +.5f, -.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(+.5f, +.5f, +.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(+.5f, +.5f, -.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(+.5f, -.5f, +.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);
            A.set(+.5f, -.5f, -.5f);
            T.transform_tiny(B, A);
            bv_box.modify(B);

            bCalcSphere = TRUE;
        } break;
        }
    }
    if (bCalcSphere)
        bv_box.getsphere(bv_sphere.P, bv_sphere.R);
}

BOOL CCF_Shape::Contact(CObject* O) {
    // Build object-sphere in World-Space
    Fsphere S;
    if (O->Visual()) {
        O->Center(S.P);
        S.R = O->Radius();
    } else if (O->CFORM()) {
        S = O->CFORM()->getSphere();
        O->XFORM().transform_tiny(S.P);
    } else
        return FALSE;

    // Get our matrix
    const Fmatrix& XF = Owner()->XFORM();

    // Iterate
    for (u32 el = 0; el < shapes.size(); el++) {
        switch (shapes[el].type) {
        case 0: // sphere
        {
            Fsphere Q;
            Fsphere& T = shapes[el].data.sphere;
            XF.transform_tiny(Q.P, T.P);
            Q.R = T.R;
            if (S.intersect(Q))
                return TRUE;
        } break;
        case 1: // box
        {
            Fmatrix Q;
            Fmatrix& T = shapes[el].data.box;
            Q.mul_43(XF, T);

            // Build points
            Fvector A, B[8];
            Fplane P;
            A.set(-.5f, -.5f, -.5f);
            Q.transform_tiny(B[0], A);
            A.set(-.5f, -.5f, +.5f);
            Q.transform_tiny(B[1], A);
            A.set(-.5f, +.5f, +.5f);
            Q.transform_tiny(B[2], A);
            A.set(-.5f, +.5f, -.5f);
            Q.transform_tiny(B[3], A);
            A.set(+.5f, +.5f, +.5f);
            Q.transform_tiny(B[4], A);
            A.set(+.5f, +.5f, -.5f);
            Q.transform_tiny(B[5], A);
            A.set(+.5f, -.5f, +.5f);
            Q.transform_tiny(B[6], A);
            A.set(+.5f, -.5f, -.5f);
            Q.transform_tiny(B[7], A);

            P.build(B[0], B[3], B[5]);
            if (P.classify(S.P) > S.R)
                break;
            P.build(B[1], B[2], B[3]);
            if (P.classify(S.P) > S.R)
                break;
            P.build(B[6], B[5], B[4]);
            if (P.classify(S.P) > S.R)
                break;
            P.build(B[4], B[2], B[1]);
            if (P.classify(S.P) > S.R)
                break;
            P.build(B[3], B[2], B[4]);
            if (P.classify(S.P) > S.R)
                break;
            P.build(B[1], B[0], B[6]);
            if (P.classify(S.P) > S.R)
                break;
            return TRUE;
        } break;
        }
    }
    return FALSE;
}
