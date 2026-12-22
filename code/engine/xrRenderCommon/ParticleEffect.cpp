#include "stdafx.h"
#pragma hdrstop

#include "ParticleEffect.h"

#ifndef _EDITOR
#include <xmmintrin.h>
#include "xrCPU_Pipe/ttapi.h"
#include <vector> 
#endif

using namespace PAPI;
using namespace PS;

const u32 PS::uDT_STEP = 33;
const float PS::fDT_STEP = float(uDT_STEP) / 1000.f;

static void ApplyTexgen(const Fmatrix& mVP) {
    Fmatrix mTexgen;

#if defined(USE_DX10) || defined(USE_DX11)
    Fmatrix mTexelAdjust = { 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f,
                             0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f,  0.0f, 1.0f };
#else
    float _w = float(RDEVICE.dwWidth);
    float _h = float(RDEVICE.dwHeight);
    float o_w = (.5f / _w);
    float o_h = (.5f / _h);
    Fmatrix mTexelAdjust = { 0.5f, 0.0f, 0.0f, 0.0f, 0.0f,       -0.5f,      0.0f, 0.0f,
                             0.0f, 0.0f, 1.0f, 0.0f, 0.5f + o_w, 0.5f + o_h, 0.0f, 1.0f };
#endif

    mTexgen.mul(mTexelAdjust, mVP);
    RCache.set_c("mVPTexgen", mTexgen);
}

void PS::OnEffectParticleBirth(void* owner, u32, PAPI::Particle& m, u32) {
    auto* PE = static_cast<CParticleEffect*>(owner);
    VERIFY(PE);
    CPEDef* PED = PE->GetDefinition();
    if (PED) {
        if (PED->m_Flags.is(CPEDef::dfRandomFrame))
            m.frame = static_cast<u16>(iFloor(Random.randI(PED->m_Frame.m_iFrameCount) * 255.f));
        if (PED->m_Flags.is(CPEDef::dfAnimated) && PED->m_Flags.is(CPEDef::dfRandomPlayback) &&
            Random.randI(2))
            m.flags.set(Particle::ANIMATE_CCW, TRUE);
    }
}

void PS::OnEffectParticleDead(void*, u32, PAPI::Particle&, u32) {
}

//------------------------------------------------------------------------------
// class CParticleEffect
//------------------------------------------------------------------------------
CParticleEffect::CParticleEffect() {
    m_HandleEffect = ParticleManager()->CreateEffect(1);
    VERIFY(m_HandleEffect >= 0);
    m_HandleActionList = ParticleManager()->CreateActionList();
    VERIFY(m_HandleActionList >= 0);
    m_RT_Flags.zero();
    m_Def = nullptr;
    m_fElapsedLimit = 0.0f;
    m_MemDT = 0;
    m_InitialPosition.set(0.0f, 0.0f, 0.0f);
    m_DestroyCallback = nullptr;
    m_CollisionCallback = nullptr;
    m_XFORM.identity();
}

CParticleEffect::~CParticleEffect() {
    OnDeviceDestroy();
    ParticleManager()->DestroyEffect(m_HandleEffect);
    ParticleManager()->DestroyActionList(m_HandleActionList);
}

void CParticleEffect::Play() {
    m_RT_Flags.set(flRT_DefferedStop, FALSE);
    m_RT_Flags.set(flRT_Playing, TRUE);
    ParticleManager()->PlayEffect(m_HandleEffect, m_HandleActionList);
}

void CParticleEffect::Stop(BOOL bDefferedStop) {
    ParticleManager()->StopEffect(m_HandleEffect, m_HandleActionList, bDefferedStop);
    if (bDefferedStop) {
        m_RT_Flags.set(flRT_DefferedStop, TRUE);
    } else {
        m_RT_Flags.set(flRT_Playing, FALSE);
    }
}

void CParticleEffect::RefreshShader() {
    OnDeviceDestroy();
    OnDeviceCreate();
}

void CParticleEffect::UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM) {
    m_RT_Flags.set(flRT_XFORM, bXFORM);
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - the effect gets its place again: its
    // vertices in the particle vertex buffer are no longer valid ( r4_ps_geom_* below ).
    // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - ефект знову отримує своє місце:
    // його вершини в буфері вершин частинок більше не дійсні ( r4_ps_geom_* нижче ).
    // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
    // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
    ps_geom_stamp = 0;
#endif
    if (bXFORM)
        m_XFORM.set(m);
    else {
        m_InitialPosition = m.c;
        ParticleManager()->Transform(m_HandleActionList, m, velocity);
    }
}

void CParticleEffect::OnFrame(u32 frame_dt) {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - the particles change: their vertices in
    // the particle vertex buffer are no longer valid ( r4_ps_geom_* below ).
    // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - частинки змінюються: їхні
    // вершини в буфері вершин частинок більше не дійсні ( r4_ps_geom_* нижче ).
    // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
    // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
    ps_geom_stamp = 0;
#endif
    if (m_Def && m_RT_Flags.is(flRT_Playing)) {
        m_MemDT += frame_dt;
#if RENDER == R_R4
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author themrdemonized): FPS plan step 2 - the effect's own update step times
        // particle_update_mod, as in Anomaly (Monolith CParticleEffect::OnFrame); these two hide the
        // fixed 33 ms step PS::uDT_STEP / PS::fDT_STEP in the code below.
        // Перенесення з Monolith (автор themrdemonized) - Ivan Danko, 2026-11-17: крок 2 плану FPS - власний крок оновлення ефекту,
        // помножений на particle_update_mod, як в Anomaly (Monolith CParticleEffect::OnFrame); ці дві
        // змінні затуляють фіксований крок 33 мс PS::uDT_STEP / PS::fDT_STEP у коді нижче.
        const u32 uDT_STEP = m_Def->GetUStep();
        const float fDT_STEP = m_Def->GetFStep();
#endif

        int StepCount = 0;
        if (m_MemDT >= uDT_STEP) {
            StepCount = m_MemDT / uDT_STEP;
            m_MemDT = m_MemDT % uDT_STEP;
            clamp(StepCount, 0, 3);
        }

        for (; StepCount; StepCount--) {
            if (m_Def->m_Flags.is(CPEDef::dfTimeLimit)) {
                if (!m_RT_Flags.is(flRT_DefferedStop)) {
                    m_fElapsedLimit -= fDT_STEP;
                    if (m_fElapsedLimit < 0.0f) {
                        m_fElapsedLimit = m_Def->m_fTimeLimit;
                        Stop(true);
                        break;
                    }
                }
            }
            ParticleManager()->Update(m_HandleEffect, m_HandleActionList, fDT_STEP);

            PAPI::Particle* particles;
            u32 p_cnt;
            ParticleManager()->GetParticles(m_HandleEffect, particles, p_cnt);

            if (m_Def->m_Flags.is(CPEDef::dfFramed | CPEDef::dfAnimated))
                m_Def->ExecuteAnimate(particles, p_cnt, fDT_STEP);
            if (m_Def->m_Flags.is(CPEDef::dfCollision))
                m_Def->ExecuteCollision(particles, p_cnt, fDT_STEP, this, m_CollisionCallback);

            if (p_cnt) {
                vis.box.invalidate();
                float p_size = 0.0f;
                for (u32 i = 0; i < p_cnt; i++) {
                    Particle& m = particles[i];
                    vis.box.modify((Fvector&)m.pos);
                    if (m.size.x > p_size) p_size = m.size.x;
                    if (m.size.y > p_size) p_size = m.size.y;
                    if (m.size.z > p_size) p_size = m.size.z;
                }
                vis.box.grow(p_size);
                vis.box.getsphere(vis.sphere.P, vis.sphere.R);
            }
            if (m_RT_Flags.is(flRT_DefferedStop) && (0 == p_cnt)) {
                m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
                break;
            }
        }
    } else {
        vis.box.set(m_InitialPosition, m_InitialPosition);
        vis.box.grow(EPS_L);
        vis.box.getsphere(vis.sphere.P, vis.sphere.R);
    }
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-10: Crowd F-2 - every shader a particle effect gets is noted for the shadow maps'
// searches ( r4_ps_smap_capable_note below; Compile, OnDeviceCreate; FBasicVisual.cpp, dxRender_Visual::Load )
// Створено (Ivan Danko, 2026-12-10): Crowd F-2 - кожен шейдер, який отримує ефект частинок, позначається для
// пошуків карт тіней ( r4_ps_smap_capable_note нижче; Compile, OnDeviceCreate; FBasicVisual.cpp,
// dxRender_Visual::Load )
void r4_ps_smap_capable_note(Shader* sh);
#endif

BOOL CParticleEffect::Compile(CPEDef* def) {
    m_Def = def;
    if (m_Def) {
        RefreshShader();

        IReader F(m_Def->m_Actions.pointer(), m_Def->m_Actions.size());
        ParticleManager()->LoadActions(m_HandleActionList, F);
        ParticleManager()->SetMaxParticles(m_HandleEffect, m_Def->m_MaxParticles);
        ParticleManager()->SetCallback(m_HandleEffect, OnEffectParticleBirth, OnEffectParticleDead, this, 0);

        if (m_Def->m_Flags.is(CPEDef::dfTimeLimit))
            m_fElapsedLimit = m_Def->m_fTimeLimit;
    }
    if (def)
        shader = def->m_CachedShader;
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-10: Crowd F-2 - the shader this effect got ( r4_ps_smap_capable_note below )
    // Створено (Ivan Danko, 2026-12-10): Crowd F-2 - шейдер, який отримав цей ефект ( r4_ps_smap_capable_note нижче )
    r4_ps_smap_capable_note(shader._get());
#endif
    return TRUE;
}

void CParticleEffect::SetBirthDeadCB(PAPI::OnBirthParticleCB bc, PAPI::OnDeadParticleCB dc, void* owner, u32 p) {
    ParticleManager()->SetCallback(m_HandleEffect, bc, dc, owner, p);
}

u32 CParticleEffect::ParticlesCount() {
    return ParticleManager()->GetParticlesCount(m_HandleEffect);
}

void CParticleEffect::Copy(dxRender_Visual*) {
    FATAL("Can't duplicate particle system - NOT IMPLEMENTED");
}

void CParticleEffect::OnDeviceCreate() {
    if (m_Def) {
        if (m_Def->m_Flags.is(CPEDef::dfSprite)) {
            geom.create(FVF::F_LIT, RCache.Vertex.Buffer(), RCache.QuadIB);
            if (m_Def)
                shader = m_Def->m_CachedShader;
#if RENDER == R_R4
            // Written by Ivan Danko, 2026-12-10: Crowd F-2 - the shader this effect got again
            // ( r4_ps_smap_capable_note below )
            // Створено (Ivan Danko, 2026-12-10): Crowd F-2 - шейдер, який цей ефект отримав знову
            // ( r4_ps_smap_capable_note нижче )
            r4_ps_smap_capable_note(shader._get());
#endif
        }
    }
}

void CParticleEffect::OnDeviceDestroy() {
    if (m_Def) {
        if (m_Def->m_Flags.is(CPEDef::dfSprite)) {
            geom.destroy();
            shader.destroy();
        }
    }
}

#ifndef _EDITOR
//----------------------------------------------------
IC void FillSprite_fpu(FVF::LIT*& pv, const Fvector& T, const Fvector& R, const Fvector& pos,
                       const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr,
                       float angle) {
    float sa = std::sin(angle);
    float ca = std::cos(angle);

    Fvector Vr, Vt;

    Vr.x = T.x * r1 * sa + R.x * r1 * ca;
    Vr.y = T.y * r1 * sa + R.y * r1 * ca;
    Vr.z = T.z * r1 * sa + R.z * r1 * ca;

    Vt.x = T.x * r2 * ca - R.x * r2 * sa;
    Vt.y = T.y * r2 * ca - R.y * r2 * sa;
    Vt.z = T.z * r2 * ca - R.z * r2 * sa;

    Fvector a, b, c, d;

    a.sub(Vt, Vr);
    b.add(Vt, Vr);

    c.invert(a);
    d.invert(b);

    pv->set(d.x + pos.x, d.y + pos.y, d.z + pos.z, clr, lt.x, rb.y);
    pv++;
    pv->set(a.x + pos.x, a.y + pos.y, a.z + pos.z, clr, lt.x, lt.y);
    pv++;
    pv->set(c.x + pos.x, c.y + pos.y, c.z + pos.z, clr, rb.x, rb.y);
    pv++;
    pv->set(b.x + pos.x, b.y + pos.y, b.z + pos.z, clr, rb.x, lt.y);
    pv++;
}

inline void fsincos(const float angle, float& sine, float& cosine) {
    sine = std::sin(angle);
    cosine = std::cos(angle);
}

IC void FillSprite(FVF::LIT*& pv, const Fvector& T, const Fvector& R, const Fvector& pos,
                   const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr, float sina,
                   float cosa) {
    __m128 Vr, Vt, _T, _R, _pos, _zz, _sa, _ca, a, b, c, d;

    _sa = _mm_set1_ps(sina);
    _ca = _mm_set1_ps(cosa);

    _T = _mm_load_ss((float*)&T.x);
    _T = _mm_loadh_pi(_T, (__m64*)&T.y);

    _R = _mm_load_ss((float*)&R.x);
    _R = _mm_loadh_pi(_R, (__m64*)&R.y);

    _pos = _mm_load_ss((float*)&pos.x);
    _pos = _mm_loadh_pi(_pos, (__m64*)&pos.y);

    _zz = _mm_setzero_ps();

    Vr = _mm_mul_ps(_mm_set1_ps(r1), _mm_add_ps(_mm_mul_ps(_T, _sa), _mm_mul_ps(_R, _ca)));
    Vt = _mm_mul_ps(_mm_set1_ps(r2), _mm_sub_ps(_mm_mul_ps(_T, _ca), _mm_mul_ps(_R, _sa)));

    a = _mm_sub_ps(Vt, Vr);
    b = _mm_add_ps(Vt, Vr);
    c = _mm_sub_ps(_zz, a);
    d = _mm_sub_ps(_zz, b);

    a = _mm_add_ps(a, _pos);
    d = _mm_add_ps(d, _pos);
    b = _mm_add_ps(b, _pos);
    c = _mm_add_ps(c, _pos);

    _mm_store_ss((float*)&pv->p.x, d);
    _mm_storeh_pi((__m64*)&pv->p.y, d);
    pv->color = clr;
    pv->t.set(lt.x, rb.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, a);
    _mm_storeh_pi((__m64*)&pv->p.y, a);
    pv->color = clr;
    pv->t.set(lt.x, lt.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, c);
    _mm_storeh_pi((__m64*)&pv->p.y, c);
    pv->color = clr;
    pv->t.set(rb.x, rb.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, b);
    _mm_storeh_pi((__m64*)&pv->p.y, b);
    pv->color = clr;
    pv->t.set(rb.x, lt.y);
    pv++;
}

IC void FillSprite(FVF::LIT*& pv, const Fvector& pos, const Fvector& dir, const Fvector2& lt,
                   const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa) {
    const Fvector& T = dir;
    Fvector R;

    __m128 _t, _t1, _t2, _r, _r1, _r2;

    _t = _mm_load_ss((float*)&T.x);
    _t = _mm_loadh_pi(_t, (__m64*)&T.y);

    _r = _mm_load_ss((float*)&RDEVICE.vCameraDirection.x);
    _r = _mm_loadh_pi(_r, (__m64*)&RDEVICE.vCameraDirection.y);

    _t1 = _mm_shuffle_ps(_t, _t, _MM_SHUFFLE(0, 3, 1, 2));
    _t2 = _mm_shuffle_ps(_t, _t, _MM_SHUFFLE(2, 0, 1, 3));

    _r1 = _mm_shuffle_ps(_r, _r, _MM_SHUFFLE(2, 0, 1, 3));
    _r2 = _mm_shuffle_ps(_r, _r, _MM_SHUFFLE(0, 3, 1, 2));

    _t1 = _mm_mul_ps(_t1, _r1);
    _t2 = _mm_mul_ps(_t2, _r2);

    _t1 = _mm_sub_ps(_t1, _t2);

    _t2 = _mm_mul_ps(_t1, _t1);                              
    _r1 = _mm_movehl_ps(_t2, _t2);                           
    _t2 = _mm_add_ss(_t2, _r1);                              
    _r1 = _mm_shuffle_ps(_r1, _r1, _MM_SHUFFLE(1, 1, 1, 1)); 
    _t2 = _mm_add_ss(_t2, _r1);                              

    _r1 = _mm_set_ss(std::numeric_limits<float>::min());

    if (_mm_comigt_ss(_t2, _r1)) {
        _t2 = _mm_rsqrt_ss(_t2);
        _t2 = _mm_shuffle_ps(_t2, _t2, _MM_SHUFFLE(0, 0, 0, 0));
        _t1 = _mm_mul_ps(_t1, _t2);
    }

    _mm_store_ss((float*)&R.x, _t1);
    _mm_storeh_pi((__m64*)&R.y, _t1);

    FillSprite(pv, T, R, pos, lt, rb, r1, r2, clr, sina, cosa);
}

extern ENGINE_API float psHUD_FOV;

struct PRS_PARAMS {
    FVF::LIT* pv;
    u32 p_from;
    u32 p_to;
    PAPI::Particle* particles;
    CParticleEffect* pPE;
};

inline void magnitude_sse(Fvector& vec, float& res) {
    __m128 tv, tu;

    tv = _mm_load_ss((float*)&vec.x);                     
    tv = _mm_loadh_pi(tv, (__m64*)&vec.y);                
    tv = _mm_mul_ps(tv, tv);                              
    tu = _mm_movehl_ps(tv, tv);                           
    tv = _mm_add_ss(tv, tu);                              
    tu = _mm_shuffle_ps(tu, tu, _MM_SHUFFLE(1, 1, 1, 1)); 
    tv = _mm_add_ss(tv, tu);                              
    tv = _mm_sqrt_ss(tv);                                 
    _mm_store_ss((float*)&res, tv);
}

void ParticleRenderStream(void* lpvParams) {
    float sina = 0.0f, cosa = 0.0f;
#if RENDER == R_R4
    // Ported by Ivan Danko, 2026-11-17, from Monolith (author Xottab_DUTY): FPS plan step 2 - the rotation fix of Anomaly (Monolith
    // ParticleRenderStream, Xottab_DUTY: "changed angle to be float instead of DWORD"): the sine and
    // cosine were taken of the angle's bits read as an integer, so rotated particles stood at wrong
    // angles; now of the angle itself.
    // Перенесення з Monolith (автор Xottab_DUTY) - Ivan Danko, 2026-11-17: крок 2 плану FPS - виправлення повороту з Anomaly (Monolith
    // ParticleRenderStream, Xottab_DUTY: кут став float замість DWORD): синус і косинус бралися від
    // бітів кута, прочитаних як ціле число, тож повернуті частинки стояли під хибними кутами; тепер -
    // від самого кута.
    float angle = 0xFFFFFFFF;
#else
    DWORD angle = 0xFFFFFFFF;
#endif

    PRS_PARAMS* pParams = (PRS_PARAMS*)lpvParams;

    FVF::LIT* pv = pParams->pv;
    u32 p_from = pParams->p_from;
    u32 p_to = pParams->p_to;
    PAPI::Particle* particles = pParams->particles;
    CParticleEffect& pPE = *pParams->pPE;

    for (u32 i = p_from; i < p_to; i++) {
        PAPI::Particle& m = particles[i];
        Fvector2 lt, rb;
        lt.set(0.f, 0.f);
        rb.set(1.f, 1.f);

        _mm_prefetch((char*)&particles[i + 1], _MM_HINT_NTA);

#if RENDER == R_R4
        // Ported by Ivan Danko, 2026-11-17, from Monolith (author Xottab_DUTY): FPS plan step 2 - the angle as a float (see above, Monolith).
        // Перенесення з Monolith (автор Xottab_DUTY) - Ivan Danko, 2026-11-17: крок 2 плану FPS - кут як float (див. вище, Monolith).
        if (angle != m.rot.x) {
            angle = m.rot.x;
            sina = std::sinf(*(float*)&angle);
            cosa = std::cosf(*(float*)&angle);
        }
#else
        if (angle != *((DWORD*)&m.rot.x)) {
            angle = *((DWORD*)&m.rot.x);
            sina = std::sin(angle);
            cosa = std::cos(angle);
        }
#endif

        _mm_prefetch(64 + (char*)&particles[i + 1], _MM_HINT_NTA);

        if (pPE.m_Def->m_Flags.is(CPEDef::dfFramed))
            pPE.m_Def->m_Frame.CalculateTC(iFloor(float(m.frame) / 255.f), lt, rb);

        float r_x = m.size.x * 0.5f;
        float r_y = m.size.y * 0.5f;
        float speed = 0.0f;
        bool speed_calculated = false;

        if (pPE.m_Def->m_Flags.is(CPEDef::dfVelocityScale)) {
            magnitude_sse(m.vel, speed);
            speed_calculated = true;
            r_x += speed * pPE.m_Def->m_VelocityScale.x;
            r_y += speed * pPE.m_Def->m_VelocityScale.y;
        }

        if (pPE.m_Def->m_Flags.is(CPEDef::dfAlignToPath)) {
            if (!speed_calculated)
                magnitude_sse(m.vel, speed);
            if ((speed < EPS_S) && pPE.m_Def->m_Flags.is(CPEDef::dfWorldAlign)) {
                Fmatrix M;
                M.setXYZ(pPE.m_Def->m_APDefaultRotation);
                if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM)) {
                    Fvector p;
                    pPE.m_XFORM.transform_tiny(p, m.pos);
                    M.mulA_43(pPE.m_XFORM);
                    FillSprite(pv, M.k, M.i, p, lt, rb, r_x, r_y, m.color, sina, cosa);
                } else {
                    FillSprite(pv, M.k, M.i, m.pos, lt, rb, r_x, r_y, m.color, sina, cosa);
                }
            } else if ((speed >= EPS_S) && pPE.m_Def->m_Flags.is(CPEDef::dfFaceAlign)) {
                Fmatrix M;
                M.identity();
                M.k.div(m.vel, speed);
                M.j.set(0, 1, 0);
                if (std::abs(M.j.dotproduct(M.k)) > .99f)
                    M.j.set(0, 0, 1);
                M.i.crossproduct(M.j, M.k);
                M.i.normalize();
                M.j.crossproduct(M.k, M.i);
                M.j.normalize();
                if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM)) {
                    Fvector p;
                    pPE.m_XFORM.transform_tiny(p, m.pos);
                    M.mulA_43(pPE.m_XFORM);
                    FillSprite(pv, M.j, M.i, p, lt, rb, r_x, r_y, m.color, sina, cosa);
                } else {
                    FillSprite(pv, M.j, M.i, m.pos, lt, rb, r_x, r_y, m.color, sina, cosa);
                }
            } else {
                Fvector dir;
                if (speed >= EPS_S)
                    dir.div(m.vel, speed);
                else
                    dir.setHP(-pPE.m_Def->m_APDefaultRotation.y, -pPE.m_Def->m_APDefaultRotation.x);
                if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM)) {
                    Fvector p, d;
                    pPE.m_XFORM.transform_tiny(p, m.pos);
                    pPE.m_XFORM.transform_dir(d, dir);
                    FillSprite(pv, p, d, lt, rb, r_x, r_y, m.color, sina, cosa);
                } else {
                    FillSprite(pv, m.pos, dir, lt, rb, r_x, r_y, m.color, sina, cosa);
                }
            }
        } else {
            if (pPE.m_RT_Flags.is(CParticleEffect::flRT_XFORM)) {
                Fvector p;
                pPE.m_XFORM.transform_tiny(p, m.pos);
                FillSprite(pv, RDEVICE.vCameraTop, RDEVICE.vCameraRight, p, lt, rb, r_x, r_y,
                           m.color, sina, cosa);
            } else {
                FillSprite(pv, RDEVICE.vCameraTop, RDEVICE.vCameraRight, m.pos, lt, rb, r_x, r_y,
                           m.color, sina, cosa);
            }
        }
    }
}
#if RENDER == R_R4

// Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B ( "all particle geometry of a frame in one
// batch on all cores" ). Before, every draw of a sprite effect built its vertices again on the drawing
// thread ( ParticleRenderStream ) into the common vertex stream: in the 3D scope's lens, in the main
// view and once more for the heat haze. Now the effects the frame will draw wait in a queue ( the scene
// graph puts them there, r__dsgraph_build.cpp ); at the first draw the vertices of all of them are built
// at once, on all cores, into the buffer below, and every draw of the frame takes them from there. An
// effect that changed after that ( an update, a move ) or did not fit is drawn the old way. Only with
// "mt_particles_geom 1"; "mt_particles_geom 0" = the old way for all. Edited by Ivan Danko, 2026-12-05: FPS plan step
// 4e - its own command ( was: "mt_particles", which switches the particle worker now ); step 2b part A ( the
// thread's own random numbers at a particle's birth, above ) is gone: the particle worker takes ::Random, as the
// donor.
// Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B ( "уся геометрія частинок кадру однією
// пачкою на всіх ядрах" ). Раніше кожне малювання ефекту-спрайта знову будувало його вершини в потоці
// малювання ( ParticleRenderStream ) у спільний потік вершин: у лінзі 3D-прицілу, в основному виді й ще
// раз для марева. Тепер ефекти, які кадр малюватиме, чекають у черзі ( туди їх ставить граф сцени,
// r__dsgraph_build.cpp ); на першому малюванні вершини їх усіх будуються разом, на всіх ядрах, у буфер
// нижче, і кожне малювання кадру бере їх звідти. Ефект, що змінився після цього ( оновлення, рух ) або
// не вмістився, малюється по-старому. Лише з "mt_particles_geom 1"; "mt_particles_geom 0" = по-старому для всіх.
// Змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - власна команда ( було: "mt_particles", яка тепер вмикає
// потік частинок ); частини A кроку 2б ( власні випадкові числа потоку при народженні частинки, вище ) більше
// немає: потік частинок бере ::Random, як донор.
// Edited by Ivan Danko, 2026-12-10: part B is back ( his word 2026-12-10 ). Step 4f took it out on 2026-12-05: no
// gain in his test, but that test was a light view ( 146-163 effects ); a heavy view ( 258 effects at the Yanov acid )
// was never compared. Changes: "mt_particles_geom" is in the DX11 render's console now ( xrRender_console.cpp ); only
// the effects of the transparent pass's walk go into the queue ( r4_ps_geom_pass, set by render_forward after the
// wait for the particle worker, xrRenderPC_R4\r4_R_render.cpp ): until that wait the worker updates the effects, so
// the other walks ( the deferred pass, the shadow maps ) keep the old way; "cpu_frame_stats 1" adds the line
// "* Particles part B" ( r4_pg_* below ).
// Змінено (Ivan Danko, 2026-12-10): частина B повернулася ( його слово 2026-12-10 ). Крок 4д прибрав її 2026-12-05:
// без виграшу в його тесті, але той тест був у легкому виді ( 146-163 ефекти ); важкий вид ( 258 ефектів біля кислоти
// на Янові ) не порівнювали. Зміни: "mt_particles_geom" тепер у консолі рендера DX11 ( xrRender_console.cpp ); у чергу
// стають лише ефекти обходу проходу прозорого ( r4_ps_geom_pass, його задає render_forward після очікування потоку
// частинок, xrRenderPC_R4\r4_R_render.cpp ): до цього очікування потік оновлює ефекти, тож інші обходи ( відкладений
// прохід, карти тіней ) лишаються по-старому; "cpu_frame_stats 1" додає рядок "* Particles part B" ( r4_pg_* нижче ).
#include "xrCore/xrTasks.h"
// Written by Ivan Danko, 2026-12-10: the clock and the switch of the measurement ( "cpu_frame_stats", r4_pg_* below )
// Створено (Ivan Danko, 2026-12-10): годинник і перемикач заміру ( "cpu_frame_stats", r4_pg_* нижче )
#include "xrEngine/frame_parts.h"

// Edited by Ivan Danko, 2026-12-05: FPS plan step 4e - part B has its own command "mt_particles_geom"
// ( xrEngine\xr_ioc_cmd.cpp, on by default ); before, it followed "mt_particles" ( r4_ps_batch_on, gone with part A ).
// Змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - частина B має власну команду "mt_particles_geom"
// ( xrEngine\xr_ioc_cmd.cpp, увімкнена за замовчуванням ); раніше вона йшла за "mt_particles" ( r4_ps_batch_on,
// пішла разом із частиною A ).
// Edited by Ivan Danko, 2026-12-10: the command is in the DX11 render's console now ( xrRender_console.cpp, on by
// default ); r4_ps_geom_pass - the transparent pass's walk is on ( xrRenderPC_R4\r4_R_render.cpp, render_forward ).
// Змінено (Ivan Danko, 2026-12-10): команда тепер у консолі рендера DX11 ( xrRender_console.cpp, увімкнена за
// замовчуванням ); r4_ps_geom_pass - іде обхід проходу прозорого ( xrRenderPC_R4\r4_R_render.cpp, render_forward ).
extern int ps_mt_particles_geom; // xrRenderCommon\xrRender_console.cpp
bool r4_ps_geom_pass = false;
// Written by Ivan Danko, 2026-12-11: step 2.3 part 1 ( "r__ps_merge", xrRender_console.cpp; r4_ps_merge_* below )
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 ( "r__ps_merge", xrRender_console.cpp; r4_ps_merge_* нижче )
extern int ps_r__ps_merge;

namespace {
constexpr u32 r4_ps_geom_quads = 4096;           // RCache.QuadIB holds 4096 quads: one a particle
constexpr u32 r4_ps_geom_piece = 256;            // particles of one effect in one piece of work
constexpr u32 r4_ps_geom_task = 512;             // particles a task at least ( less costs more to hand out )
constexpr u32 r4_ps_geom_min = 4 * 1024 * 1024;  // the buffer's first size, bytes
constexpr u32 r4_ps_geom_max = 64 * 1024 * 1024; // the buffer's biggest size, bytes
constexpr u32 r4_ps_geom_step = 1024 * 1024;     // the buffer grows in these steps, bytes

struct r4_ps_geom_state {
    ID3DVertexBuffer* vb = nullptr;     // the buffer
    ref_geom* geom = nullptr;           // its geometry ( on the heap: no destructor at the DLL's unload )
    bool broken = false;                // no buffer could be made: the old way until the next reset
    u32 size = 0;                       // the buffer's size, bytes
    u32 used = 0;                       // filled in this frame, bytes
    u32 need = 0;                       // asked for in this frame, bytes ( the next frame's size )
    u32 frame = 0;                      // the frame of used / need / stamp
    u32 stamp = 1;                      // new with every frame and every buffer, never 0
    bool discarded = false;             // mapped with DISCARD in this frame already
    xr_vector<CParticleEffect*> queue;  // this frame's effects waiting for their vertices
    xr_vector<CParticleEffect*> filled; // the effects of one fill
    xr_vector<PRS_PARAMS> pieces;       // the pieces of work of one fill
    // Written by Ivan Danko, 2026-12-11: step 2.3 part 1 - the queue in the order of the draws ( r4_ps_merge_begin )
    // Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 - черга в порядку малювання ( r4_ps_merge_begin )
    xr_vector<CParticleEffect*> order;
};
r4_ps_geom_state r4_ps_geom;

// Written by Ivan Danko, 2026-12-10: the measurement of part B ( "cpu_frame_stats 1" only; the main thread ): the 5 s
// window's sums, printed after the particle lines ( r4_ps_geom_print below; r4_R_render.cpp, r4_vis_view_end )
// Створено (Ivan Danko, 2026-12-10): замір частини B ( лише "cpu_frame_stats 1"; головний потік ): суми вікна 5 с,
// друк після рядків частинок ( r4_ps_geom_print нижче; r4_R_render.cpp, r4_vis_view_end )
struct r4_pg_window {
    u32 frames = 0;         // the main view's frames
    double queued = 0;      // effects put into the queue
    double built = 0;       // effects whose vertices the fills built
    double particles = 0;   // their particles
    double fills = 0;       // fills ( one map of the buffer each )
    double fill_ticks = 0;  // the fills' time
    double fill_worst = 0;  // the slowest fill
    double from_buffer = 0; // sprite draws from the buffer
    double old_way = 0;     // sprite draws the old way ( not in the buffer, or "mt_particles_geom 0" )
    u32 need_worst = 0;     // the most bytes a frame asked for
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - the particle effects
    // of the shadow maps' searches and the shadow views ( r4_ps_smap_note, r4_ps_smap_view below;
    // r__dsgraph_build.cpp, r2_R_lights.cpp, r2_R_sun.cpp )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - ефекти частинок у
    // пошуках карт тіней і види тіней ( r4_ps_smap_note, r4_ps_smap_view нижче;
    // r__dsgraph_build.cpp, r2_R_lights.cpp, r2_R_sun.cpp )
    double smap_note[4] = {};    // reached a shadow search, into the passes, into the sorted list, haze
    double smap_draws = 0;       // effects drawn into a shadow map ( Render, PHASE_SMAP )
    double smap_particles = 0;   // their particles
    double smap_view[2][4] = {}; // [ lamp, sun ][ views, drawn, transparent pass, that pass only for sorted ]
    // Written by Ivan Danko, 2026-12-10: Crowd F-2 - the particle effects and groups the shadow maps' searches
    // skipped before their lists ( r4_ps_smap_skipped below; r__dsgraph_build.cpp, r4_smap_ps_skip )
    // Створено (Ivan Danko, 2026-12-10): Crowd F-2 - ефекти й групи частинок, які пошуки карт тіней пропустили до
    // своїх списків ( r4_ps_smap_skipped нижче; r__dsgraph_build.cpp, r4_smap_ps_skip )
    double smap_skipped = 0;
    // Written by Ivan Danko, 2026-12-11: step 2.3 ruler - the strict-sorted list of the main view
    // ( r4_ps_sorted_ruler below ) and part 2: the particle effects and groups the deferred pass's search skipped
    // ( r4_ps_deferred_skipped below )
    // Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 - список строгого сортування головного виду
    // ( r4_ps_sorted_ruler нижче ) і частина 2: ефекти й групи частинок, які пошук проходу deferred пропустив
    // ( r4_ps_deferred_skipped нижче )
    double sorted_nodes = 0;     // the list's nodes
    double sorted_sprites = 0;   // of them particle sprite effects ( not the HUD's )
    double sorted_runs = 0;      // runs of such effects one after another in the list
    double sorted_same = 0;      // such effects with the same element and cull mode as the one before
    double sorted_kinds = 0;     // the different elements ( with the cull mode ) of each run, summed
    double deferred_skipped = 0; // skipped by the deferred pass's search
    // Written by Ivan Danko, 2026-12-11: the ruler's second build - the strict-sorted effects with no particles, the
    // level graph's particle sprites of the transparent pass ( r4_ps_graph_ruler below ) and the heat haze list's
    // ( r4_ps_distort_ruler below ); step 2.3 part 1 - the merged runs ( r4_ps_merge_draw below )
    // Створено (Ivan Danko, 2026-12-11): друга збірка лінійки - ефекти без частинок списку строгого сортування,
    // спрайти частинок графа рівня в проході прозорого ( r4_ps_graph_ruler нижче ) і списку марева
    // ( r4_ps_distort_ruler нижче ); частина 1 кроку 2.3 - злиті ряди ( r4_ps_merge_draw нижче )
    double merge_items = 0;     // effects drawn in merged runs ( step 2.3 part 1 )
    double merge_draws = 0;     // the draw calls of those runs
    double merge_zero = 0;      // effects with no particles a merged list or the strict-sorted list skipped
    double sorted_zero = 0;     // strict-sorted effects with no particles ( they draw nothing )
    double graph_items = 0;     // the level graph's items in PHASE_NORMAL ( the main view )
    double graph_sprites = 0;   // of them particle sprites with particles
    double graph_zero = 0;      // of them particle effects with no particles
    double graph_runs = 0;      // runs of such sprites one after another in one list ( the same cull mode )
    double distort_sprites = 0; // the heat haze list's particle sprites with particles
    double distort_runs = 0;    // runs of such sprites ( the same element and cull mode )
};
r4_pg_window r4_pg_win;

// one fill done ( r4_ps_geom_fill ): its effects, particles and time
// одне заповнення ( r4_ps_geom_fill ): його ефекти, частинки й час
void r4_pg_fill_done(u64 start, u32 effects, u32 particles) {
    const double t = double(frame_part_now() - start);
    r4_pg_window& w = r4_pg_win;
    w.fills += 1;
    w.built += effects;
    w.particles += particles;
    w.fill_ticks += t;
    if (t > w.fill_worst)
        w.fill_worst = t;
}

void r4_ps_geom_free(r4_ps_geom_state& g) {
    if (g.geom) {
        g.geom->destroy();
        xr_delete(g.geom);
    }
    if (g.vb) {
        HW.stats_manager.decrement_stats_vb(g.vb);
        _RELEASE(g.vb);
    }
    g.size = 0;
    g.used = 0;
    g.discarded = false;
    if (++g.stamp == 0)
        g.stamp = 1;
}

bool r4_ps_geom_create(r4_ps_geom_state& g, u32 size) {
    D3D_BUFFER_DESC desc = {};
    desc.ByteWidth = size;
    desc.Usage = D3D_USAGE_DYNAMIC;
    desc.BindFlags = D3D_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D_CPU_ACCESS_WRITE;
    desc.MiscFlags = 0;
    ID3DVertexBuffer* vb = nullptr;
    if (FAILED(HW.pDevice->CreateBuffer(&desc, nullptr, &vb)) || !vb)
        return false;
    HW.stats_manager.increment_stats_vb(vb);
    g.vb = vb;
    g.geom = xr_new<ref_geom>();
    g.geom->create(FVF::F_LIT, g.vb, RCache.QuadIB);
    if ((*g.geom)->vb_stride != sizeof(FVF::LIT)) {
        r4_ps_geom_free(g);
        return false;
    }
    g.size = size;
    g.used = 0;
    g.discarded = false;
    return true;
}

// the first call of a frame: the last frame's queue goes untouched ( those effects may be gone ), the
// new stamp leaves every effect unfilled, the buffer grows when the last frame asked for more
void r4_ps_geom_frame(r4_ps_geom_state& g) {
    if (g.frame == Device.dwFrame)
        return;
    g.frame = Device.dwFrame;
    if (g.vb && g.need > g.size && g.size < r4_ps_geom_max) {
        const u32 old_size = g.size;
        u64 want = u64(g.need) + g.need / 4;
        want = (want + r4_ps_geom_step - 1) / r4_ps_geom_step * r4_ps_geom_step;
        const u32 size = u32(std::min<u64>(want, r4_ps_geom_max));
        r4_ps_geom_free(g);
        if (!r4_ps_geom_create(g, size) && !r4_ps_geom_create(g, old_size))
            g.broken = true;
    }
    // Written by Ivan Danko, 2026-12-10: the measurement - the most bytes a frame asked for ( r4_pg_win above )
    // Створено (Ivan Danko, 2026-12-10): замір - найбільше байтів, які просив кадр ( r4_pg_win вище )
    if (ps_cpu_frame_stats && g.need > r4_pg_win.need_worst)
        r4_pg_win.need_worst = g.need;
    g.used = 0;
    g.need = 0;
    g.discarded = false;
    if (++g.stamp == 0)
        g.stamp = 1;
    g.queue.clear();
}

// the vertices of every effect in the queue at once: the places first ( one after another behind what
// this frame filled already ), then one map of the buffer, the pieces on all cores, unmap
void r4_ps_geom_fill(r4_ps_geom_state& g) {
    r4_ps_geom_frame(g);
    if (g.queue.empty())
        return;
    if (!g.vb && !g.broken && !r4_ps_geom_create(g, r4_ps_geom_min))
        g.broken = true;
    if (!g.vb) {
        for (CParticleEffect* e : g.queue)
            e->ps_geom_queued = 0;
        g.queue.clear();
        return;
    }

    constexpr u32 stride = sizeof(FVF::LIT);
    u32 at = g.used;
    g.filled.clear();
    for (CParticleEffect* e : g.queue) {
        e->ps_geom_queued = 0;
        PAPI::Particle* particles;
        u32 p_cnt;
        ParticleManager()->GetParticles(e->GetHandleEffect(), particles, p_cnt);
        // Edited by Ivan Danko, 2026-12-11: step 2.3 part 1 ( "r__ps_merge 1" ) - an effect with no particles gets its
        // place too ( no vertices ) and the stamp: a merged run skips it without the particle manager
        // ( r4_ps_merge_* below; a draw the old way asks for the count, as before )
        // Змінено (Ivan Danko, 2026-12-11): крок 2.3, частина 1 ( "r__ps_merge 1" ) - ефект без частинок теж отримує
        // місце ( без вершин ) і штамп: злитий ряд пропускає його без менеджера частинок ( r4_ps_merge_* нижче;
        // малювання по-старому, як і раніше, питає кількість )
        if (!p_cnt && ps_r__ps_merge) {
            e->ps_geom_offset = at / stride;
            e->ps_geom_count = 0;
            e->ps_geom_stamp = g.stamp;
            continue;
        }
        if (!p_cnt || p_cnt > r4_ps_geom_quads)
            continue; // nothing to draw, or more than the index buffer holds: the old way, as before
        const u32 bytes = p_cnt * 4 * stride;
        g.need += bytes;
        if (bytes > g.size - at)
            continue; // does not fit: the old way, the next frame's buffer is bigger
        e->ps_geom_offset = at / stride;
        e->ps_geom_count = p_cnt * 4;
        at += bytes;
        g.filled.push_back(e);
    }
    g.queue.clear();
    if (g.filled.empty())
        return;

    // Written by Ivan Danko, 2026-12-10: the measurement - the fill's time from the map to the unmap ( r4_pg_fill_done )
    // Створено (Ivan Danko, 2026-12-10): замір - час заповнення від map до unmap ( r4_pg_fill_done )
    const u64 r4_pg_start = ps_cpu_frame_stats ? frame_part_now() : 0;
    D3D11_MAPPED_SUBRESOURCE mapped;
    const D3D_MAP mode = g.discarded ? D3D_MAP_WRITE_NO_OVERWRITE : D3D_MAP_WRITE_DISCARD;
    if (FAILED(HW.pContext->Map(g.vb, 0, mode, 0, &mapped)) || !mapped.pData) {
        g.filled.clear();
        return;
    }
    g.discarded = true;

    FVF::LIT* base = static_cast<FVF::LIT*>(mapped.pData);
    u32 total = 0;
    g.pieces.clear();
    for (CParticleEffect* e : g.filled) {
        PAPI::Particle* particles;
        u32 p_cnt;
        ParticleManager()->GetParticles(e->GetHandleEffect(), particles, p_cnt);
        const u32 count = std::min(p_cnt, e->ps_geom_count / 4); // never past the effect's place
        total += count;
        for (u32 from = 0; from < count; from += r4_ps_geom_piece) {
            PRS_PARAMS piece;
            piece.pv = base + e->ps_geom_offset + from * 4;
            piece.p_from = from;
            piece.p_to = std::min(count, from + r4_ps_geom_piece);
            piece.particles = particles;
            piece.pPE = e;
            g.pieces.push_back(piece);
        }
    }
    PRS_PARAMS* pieces = g.pieces.data();
    const u32 n = u32(g.pieces.size());
    u32 tasks = total / r4_ps_geom_task;
    const u32 most = xrTasks::Slots() * 4;
    if (tasks > most)
        tasks = most;
    if (tasks < 1)
        tasks = 1;
    const u32 grain = (n + tasks - 1) / tasks;
    xrTasks::ParallelFor(n, grain, [pieces](u32 begin, u32 end) {
        for (u32 i = begin; i < end; ++i)
            ParticleRenderStream(&pieces[i]);
    });
    HW.pContext->Unmap(g.vb, 0);
    // Written by Ivan Danko, 2026-12-10: the measurement ( r4_pg_start above )
    // Створено (Ivan Danko, 2026-12-10): замір ( r4_pg_start вище )
    if (r4_pg_start)
        r4_pg_fill_done(r4_pg_start, u32(g.filled.size()), total);

    g.used = at;
    for (CParticleEffect* e : g.filled)
        e->ps_geom_stamp = g.stamp;
    g.filled.clear();
}

// one draw of an effect from the buffer: true = drawn, false = draw it the old way; the draw itself is
// the old way's ( CParticleEffect::Render below ) with this buffer and the effect's place in it
// Edited by Ivan Danko, 2026-12-10: the name gets "_one" ( r4_ps_geom_draw below counts the draws )
// Змінено (Ivan Danko, 2026-12-10): назва отримала "_one" ( r4_ps_geom_draw нижче рахує малювання )
bool r4_ps_geom_draw_one(CParticleEffect& e, u32 p_cnt) {
    r4_ps_geom_state& g = r4_ps_geom;
    r4_ps_geom_frame(g);
    if (e.ps_geom_stamp != g.stamp) {
        if (e.ps_geom_queued != Device.dwFrame)
            return false;
        r4_ps_geom_fill(g);
        if (e.ps_geom_stamp != g.stamp)
            return false;
    }
    const u32 dwCount = p_cnt << 2;
    if (!g.geom || e.ps_geom_count != dwCount)
        return false;

    Fmatrix Pold = Device.mProject;
    Fmatrix FTold = Device.mFullTransform;
    if (e.GetHudMode()) {
        RDEVICE.mProject.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT,
                                          IE_VIEWPORT_NEAR,
                                          g_pGamePersistent->Environment().CurrentEnv->far_plane);

        Device.mFullTransform.mul(Device.mProject, Device.mView);
        RCache.set_xform_project(Device.mProject);
        RImplementation.rmNear();
        ApplyTexgen(Device.mFullTransform);
    }

    RCache.set_xform_world(Fidentity);
    RCache.set_Geometry(*g.geom);

    RCache.set_CullMode(e.m_Def->m_Flags.is(CPEDef::dfCulling)
                            ? (e.m_Def->m_Flags.is(CPEDef::dfCullCCW) ? CULL_CCW : CULL_CW)
                            : CULL_NONE);
    RCache.Render(D3DPT_TRIANGLELIST, e.ps_geom_offset, 0, dwCount, 0, dwCount / 2);
    RCache.set_CullMode(CULL_CCW);
    if (e.GetHudMode()) {
        RImplementation.rmNormal();
        Device.mProject = Pold;
        Device.mFullTransform = FTold;
        RCache.set_xform_project(Device.mProject);
        ApplyTexgen(Device.mFullTransform);
    }
    return true;
}

// Written by Ivan Danko, 2026-12-10: the measurement - each sprite draw counts: from the buffer or the old way
// ( r4_ps_geom_draw_one above is the draw itself, the code of 2026-11-18 )
// Створено (Ivan Danko, 2026-12-10): замір - рахується кожне малювання спрайта: з буфера чи по-старому
// ( r4_ps_geom_draw_one вище - саме малювання, код 2026-11-18 )
bool r4_ps_geom_draw(CParticleEffect& e, u32 p_cnt) {
    const bool drawn = r4_ps_geom_draw_one(e, p_cnt);
    if (ps_cpu_frame_stats) {
        if (drawn)
            r4_pg_win.from_buffer += 1;
        else
            r4_pg_win.old_way += 1;
    }
    return drawn;
}
} // namespace

// the scene graph puts here every effect the frame will draw ( r__dsgraph_build.cpp, insert_dynamic )
void r4_ps_geom_queue(dxRender_Visual* visual) {
    r4_ps_geom_state& g = r4_ps_geom;
    // Edited by Ivan Danko, 2026-12-05: FPS plan step 4e - "mt_particles_geom" ( was: r4_ps_batch_on )
    // Змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - "mt_particles_geom" ( було: r4_ps_batch_on )
    // Edited by Ivan Danko, 2026-12-10: only in the transparent pass's walk ( r4_ps_geom_pass above )
    // Змінено (Ivan Danko, 2026-12-10): лише в обході проходу прозорого ( r4_ps_geom_pass вище )
    if (g.broken || !ps_mt_particles_geom || !r4_ps_geom_pass)
        return;
    auto* e = static_cast<CParticleEffect*>(visual);
    if (!e->m_Def || !e->m_Def->m_Flags.is(CPEDef::dfSprite))
        return;
    r4_ps_geom_frame(g);
    if (e->ps_geom_stamp == g.stamp || e->ps_geom_queued == Device.dwFrame)
        return;
    e->ps_geom_queued = Device.dwFrame;
    g.queue.push_back(e);
    // Written by Ivan Danko, 2026-12-10: the measurement ( r4_pg_win above )
    // Створено (Ivan Danko, 2026-12-10): замір ( r4_pg_win вище )
    if (ps_cpu_frame_stats)
        r4_pg_win.queued += 1;
}

// the renderer's end and a device reset ( r4.cpp: CRender::destroy, CRender::reset_begin ): the buffer
// goes before the resources it depends on; a new one is made when it is needed
void r4_ps_geom_release() {
    r4_ps_geom_state& g = r4_ps_geom;
    r4_ps_geom_free(g);
    g.broken = false;
    g.need = 0;
    g.frame = 0;
    g.queue.clear();
    g.filled.clear();
    g.pieces.clear();
}

// Written by Ivan Danko, 2026-12-10: the measurement's entries ( xrRenderPC_R4\r4_R_render.cpp, r4_vis_view_end ):
// the main view's end, the line every 5 s after the particle lines, the reset while "cpu_frame_stats" is off
// Створено (Ivan Danko, 2026-12-10): входи заміру ( xrRenderPC_R4\r4_R_render.cpp, r4_vis_view_end ): кінець
// основного виду, рядок кожні 5 с після рядків частинок, скидання, поки "cpu_frame_stats" вимкнено
void r4_ps_geom_frame_end() { r4_pg_win.frames++; }

void r4_ps_geom_reset() { r4_pg_win = r4_pg_window(); }

// Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c; r4_frame_parts.h ) - the
// entries: a particle effect in a shadow map's search ( r__dsgraph_build.cpp, insert_dynamic ), a
// shadow view's map done ( r2_R_lights.cpp, r2_R_sun.cpp ); "cpu_frame_stats 1" only, the 3D scope
// lens view not counted
// Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану; r4_frame_parts.h ) -
// входи: ефект частинок у пошуку карти тіні ( r__dsgraph_build.cpp, insert_dynamic ), карта виду
// тіні готова ( r2_R_lights.cpp, r2_R_sun.cpp ); лише "cpu_frame_stats 1", вид 3D-приціла не
// лічиться
void r4_ps_smap_note(u32 what) {
    if (!ps_cpu_frame_stats || Device.scopeLensPass || what > 3)
        return;
    r4_pg_win.smap_note[what] += 1;
}

void r4_ps_smap_view(bool lamp, bool drawn, bool special, bool sorted_only) {
    if (!ps_cpu_frame_stats || Device.scopeLensPass)
        return;
    double* v = r4_pg_win.smap_view[lamp ? 0 : 1];
    v[0] += 1;
    if (drawn)
        v[1] += 1;
    if (special)
        v[2] += 1;
    if (sorted_only)
        v[3] += 1;
}

// Written by Ivan Danko, 2026-12-10: Crowd F-2 ( plan step 3c; "r__smap_ps_skip", r__dsgraph_build.cpp ) - the
// flag r4_ps_smap_capable: some particle effect got a shader whose shadow element ( SE_R2_SHADOW ) or heat haze
// element ( 4, bDistort ) has priority 0-1, so a shadow map's search without its second priority could take that
// effect into its lists ( an effect with no shader is not noted: r_dsgraph_insert_dynamic reads the shader of each
// effect it gets with no test, so no such effect reaches a search ). Set once, never cleared, told once in the log;
// set on the thread that gives the shader
// ( a group's part: maybe a particle worker ), read by the shadow maps' searches. r4_ps_smap_skipped: C-4 counts a
// particle effect or group skipped before the lists ( "cpu_frame_stats 1" only, the 3D scope lens view not counted ).
// Створено (Ivan Danko, 2026-12-10): Crowd F-2 ( крок 3в плану; "r__smap_ps_skip", r__dsgraph_build.cpp ) -
// прапорець r4_ps_smap_capable: якийсь ефект частинок отримав шейдер, у якого елемент тіні ( SE_R2_SHADOW ) або
// елемент марева ( 4, bDistort ) має пріоритет 0-1, тож пошук карти тіні без другого пріоритету міг би взяти цей
// ефект у свої списки ( ефект без шейдера не позначається: r_dsgraph_insert_dynamic читає шейдер кожного
// ефекту, який отримує, без перевірки, тож жоден такий ефект не доходить до пошуку ). Ставиться раз, ніколи не
// скидається, один раз пишеться в лог;
// ставиться в потоці, що дає шейдер ( частина групи: можливо, потік частинок ), читається пошуками карт тіней.
// r4_ps_smap_skipped: C-4 лічить ефект або групу частинок, пропущені до списків ( лише "cpu_frame_stats 1", вид
// 3D-приціла не лічиться ).
#include <atomic>
static std::atomic<bool> r4_ps_smap_capable{false};

// Written by Ivan Danko, 2026-12-11: step 2.3 part 2 ( "r__deferred_ps_skip", r__dsgraph_build.cpp ) - the flag
// r4_ps_deferred_capable: some particle effect got a shader whose normal element ( SE_R2_NORMAL_HQ, SE_R2_NORMAL_LQ )
// or heat haze element ( 4, bDistort ) has priority 0-1, so the deferred pass's search ( PHASE_NORMAL, pmask[ 1 ] off )
// could take that effect into its lists. Set once, never cleared, told once in the log; set on the thread that gives
// the shader ( r4_ps_smap_capable_note below calls it for every shader ), read by the searches.
// r4_ps_deferred_skipped: the step 2.3 ruler counts a particle effect or group skipped there ( "cpu_frame_stats 1"
// only, the 3D scope lens view not counted ).
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 2 ( "r__deferred_ps_skip", r__dsgraph_build.cpp ) - прапорець
// r4_ps_deferred_capable: якийсь ефект частинок отримав шейдер, чий звичайний елемент ( SE_R2_NORMAL_HQ,
// SE_R2_NORMAL_LQ ) або елемент марева ( 4, bDistort ) має пріоритет 0-1, тож пошук проходу deferred ( PHASE_NORMAL,
// pmask[ 1 ] вимкнено ) міг би взяти цей ефект у свої списки. Ставиться раз, ніколи не скидається, один раз пишеться
// в лог; ставиться в потоці, що дає шейдер ( r4_ps_smap_capable_note нижче викликає його для кожного шейдера ),
// читається пошуками. r4_ps_deferred_skipped: лінійка кроку 2.3 лічить ефект або групу частинок, пропущені там
// ( лише "cpu_frame_stats 1", вид 3D-приціла не лічиться ).
extern int ps_r__deferred_ps_skip; // xrRender_console.cpp
static std::atomic<bool> r4_ps_deferred_capable{false};

static void r4_ps_deferred_capable_note(Shader* sh) {
    if (!sh || r4_ps_deferred_capable.load(std::memory_order_relaxed))
        return;
    const ShaderElement* hq = sh->E[SE_R2_NORMAL_HQ]._get();
    const ShaderElement* lq = sh->E[SE_R2_NORMAL_LQ]._get();
    const ShaderElement* haze = sh->E[4]._get();
    if ((hq && hq->flags.iPriority / 2 == 0) || (lq && lq->flags.iPriority / 2 == 0) ||
        (haze && haze->flags.bDistort && haze->flags.iPriority / 2 == 0)) {
        if (!r4_ps_deferred_capable.exchange(true, std::memory_order_relaxed))
            Msg("* r__deferred_ps_skip: a particle shader can be drawn in the deferred pass - the skip is off until "
                "the game restarts");
    }
}

bool r4_ps_deferred_capable_now() { return r4_ps_deferred_capable.load(std::memory_order_relaxed); }

void r4_ps_deferred_skipped() {
    if (!ps_cpu_frame_stats || Device.scopeLensPass)
        return;
    r4_pg_win.deferred_skipped += 1;
}

void r4_ps_smap_capable_note(Shader* sh) {
    // Edited by Ivan Danko, 2026-12-11: step 2.3 part 2 - the same shader is checked for the deferred pass first
    // ( r4_ps_deferred_capable_note above; each flag keeps its own early return )
    // Змінено (Ivan Danko, 2026-12-11): крок 2.3, частина 2 - той самий шейдер спершу перевіряється для проходу
    // deferred ( r4_ps_deferred_capable_note вище; кожен прапорець має свій ранній вихід )
    r4_ps_deferred_capable_note(sh);
    if (r4_ps_smap_capable.load(std::memory_order_relaxed))
        return;
    const ShaderElement* shadow = sh ? sh->E[SE_R2_SHADOW]._get() : nullptr;
    const ShaderElement* haze = sh ? sh->E[4]._get() : nullptr;
    if ((shadow && shadow->flags.iPriority / 2 == 0) ||
        (haze && haze->flags.bDistort && haze->flags.iPriority / 2 == 0)) {
        if (!r4_ps_smap_capable.exchange(true, std::memory_order_relaxed))
            Msg("* r__smap_ps_skip: a particle shader can be drawn into the shadow maps - the skip is off until the "
                "game restarts");
    }
}

bool r4_ps_smap_capable_now() { return r4_ps_smap_capable.load(std::memory_order_relaxed); }

void r4_ps_smap_skipped() {
    if (!ps_cpu_frame_stats || Device.scopeLensPass)
        return;
    r4_pg_win.smap_skipped += 1;
}

// Written by Ivan Danko, 2026-12-11: step 2.3 ruler ( "cpu_frame_stats 1" only, the main view; called by
// r__dsgraph_render.cpp, r_dsgraph_render_sorted, before its walk ) - how many draws the particle effects of the
// strict-sorted list make now and how many they could make joined: level 1 = an effect joins the one before it ( a
// particle sprite of the same element and cull mode: the same states, one draw ); level 2 = each run of particle
// sprites one after another draws once per element ( right only for blending whose order does not matter: the ruler
// shows the most it could give ). Nothing drawn changes.
// Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 ( лише "cpu_frame_stats 1", головний вид; викликає
// r__dsgraph_render.cpp, r_dsgraph_render_sorted, перед своїм обходом ) - скільки викликів малювання роблять ефекти
// частинок списку строгого сортування зараз і скільки могли б разом: рівень 1 = ефект іде разом із попереднім
// ( спрайт частинок того самого елемента й режиму відсікання граней: ті самі стани, один виклик ); рівень 2 = кожен
// ряд спрайтів частинок поспіль малюється раз на елемент ( правильно лише для змішування, де порядок не важить:
// лінійка показує найбільше, що він дав би ). Намальоване не змінюється.
#include "xrEngine/fmesh.h"
namespace {
struct r4_ps_sorted_state {
    const ShaderElement* prev_se = nullptr; // the node before: a particle sprite's element, or nullptr
    u32 prev_cull = 0;                      // its cull mode
    xr_vector<std::pair<const ShaderElement*, u32>> run; // the elements and cull modes of the current run
};
r4_ps_sorted_state r4_ps_sorted;

void __fastcall r4_ps_sorted_visit(R_dsgraph::mapSorted_Node* N) {
    r4_ps_sorted_state& s = r4_ps_sorted;
    r4_pg_window& w = r4_pg_win;
    w.sorted_nodes += 1;
    dxRender_Visual* V = N->val.pVisual;
    CParticleEffect* e = (V && V->Type == MT_PARTICLE_EFFECT) ? static_cast<CParticleEffect*>(V) : nullptr;
    CPEDef* def = e ? e->GetDefinition() : nullptr;
    if (!def || !def->m_Flags.is(CPEDef::dfSprite) || e->GetHudMode()) {
        s.prev_se = nullptr;
        s.run.clear();
        return;
    }
    // Edited by Ivan Danko, 2026-12-11: the ruler's second build - an effect with no particles draws nothing: it is
    // counted apart and does not end a run
    // Змінено (Ivan Danko, 2026-12-11): друга збірка лінійки - ефект без частинок нічого не малює: лічиться окремо й
    // не кінчає ряд
    if (!e->ParticlesCount()) {
        w.sorted_zero += 1;
        return;
    }
    const u32 cull = def->m_Flags.is(CPEDef::dfCulling) ? (def->m_Flags.is(CPEDef::dfCullCCW) ? 1u : 2u) : 0u;
    const ShaderElement* se = N->val.se;
    w.sorted_sprites += 1;
    if (!s.prev_se)
        w.sorted_runs += 1;
    else if (s.prev_se == se && s.prev_cull == cull)
        w.sorted_same += 1;
    s.prev_se = se;
    s.prev_cull = cull;
    const std::pair<const ShaderElement*, u32> kind(se, cull);
    if (std::find(s.run.begin(), s.run.end(), kind) == s.run.end()) {
        s.run.push_back(kind);
        w.sorted_kinds += 1;
    }
}
} // namespace

void r4_ps_sorted_ruler() {
    if (!ps_cpu_frame_stats || RImplementation.phase != CRender::PHASE_NORMAL || Device.scopeLensPass)
        return;
    r4_ps_sorted_state& s = r4_ps_sorted;
    s.prev_se = nullptr;
    s.run.clear();
    RImplementation.mapSorted.traverseRL(r4_ps_sorted_visit);
    s.prev_se = nullptr;
    s.run.clear();
}

// Written by Ivan Danko, 2026-12-11: the step 2.3 ruler, second build ( "cpu_frame_stats 1" only, the main view;
// nothing drawn changes ). r4_ps_graph_ruler: one list of the level graph after its sort
// ( r__dsgraph_render.cpp, mapMatrix_Render; the transparent pass's graph holds the particle effects whose shader is
// not strict-sorted ): its particle sprites with particles and their runs one after another with the same cull mode
// ( one list = the same
// states and textures, so a run could be one draw if its vertices lay one after another ). r4_ps_distort_ruler: the
// heat haze list ( r_dsgraph_render_distort ): its particle sprites and runs of the same element and cull mode.
// Створено (Ivan Danko, 2026-12-11): друга збірка лінійки кроку 2.3 ( лише "cpu_frame_stats 1", головний вид;
// намальоване не змінюється ). r4_ps_graph_ruler: один список графа рівня після його сортування
// ( r__dsgraph_render.cpp, mapMatrix_Render; граф проходу прозорого тримає ефекти частинок, чий шейдер не строгого
// сортування ): його спрайти частинок із частинками і їхні ряди поспіль з тим самим режимом відсікання граней ( один
// список = ті самі стани й текстури, тож ряд міг би бути одним викликом, якби його вершини лежали одна за одною ).
// r4_ps_distort_ruler: список марева ( r_dsgraph_render_distort ): його спрайти частинок і ряди того самого елемента
// й режиму відсікання граней.
void r4_ps_graph_ruler(R_dsgraph::mapMatrixItems& N) {
    if (!ps_cpu_frame_stats || RImplementation.phase != CRender::PHASE_NORMAL || Device.scopeLensPass)
        return;
    r4_pg_window& w = r4_pg_win;
    bool prev = false;
    u32 prev_cull = 0;
    for (R_dsgraph::_MatrixItem& Ni : N) {
        w.graph_items += 1;
        dxRender_Visual* V = Ni.pVisual;
        CParticleEffect* e = (V && V->Type == MT_PARTICLE_EFFECT) ? static_cast<CParticleEffect*>(V) : nullptr;
        CPEDef* def = e ? e->GetDefinition() : nullptr;
        if (!def || !def->m_Flags.is(CPEDef::dfSprite) || e->GetHudMode()) {
            prev = false;
            continue;
        }
        if (!e->ParticlesCount()) {
            w.graph_zero += 1;
            continue;
        }
        const u32 cull = def->m_Flags.is(CPEDef::dfCulling) ? (def->m_Flags.is(CPEDef::dfCullCCW) ? 1u : 2u) : 0u;
        w.graph_sprites += 1;
        if (!prev || prev_cull != cull)
            w.graph_runs += 1;
        prev = true;
        prev_cull = cull;
    }
}

namespace {
void __fastcall r4_ps_distort_visit(R_dsgraph::mapSorted_Node* N) {
    r4_ps_sorted_state& s = r4_ps_sorted;
    r4_pg_window& w = r4_pg_win;
    dxRender_Visual* V = N->val.pVisual;
    CParticleEffect* e = (V && V->Type == MT_PARTICLE_EFFECT) ? static_cast<CParticleEffect*>(V) : nullptr;
    CPEDef* def = e ? e->GetDefinition() : nullptr;
    if (!def || !def->m_Flags.is(CPEDef::dfSprite) || e->GetHudMode()) {
        s.prev_se = nullptr;
        return;
    }
    if (!e->ParticlesCount())
        return;
    const u32 cull = def->m_Flags.is(CPEDef::dfCulling) ? (def->m_Flags.is(CPEDef::dfCullCCW) ? 1u : 2u) : 0u;
    const ShaderElement* se = N->val.se;
    w.distort_sprites += 1;
    if (s.prev_se != se || s.prev_cull != cull)
        w.distort_runs += 1;
    s.prev_se = se;
    s.prev_cull = cull;
}
} // namespace

void r4_ps_distort_ruler() {
    if (!ps_cpu_frame_stats || Device.scopeLensPass)
        return;
    r4_ps_sorted_state& s = r4_ps_sorted;
    s.prev_se = nullptr;
    RImplementation.mapDistort.traverseRL(r4_ps_distort_visit);
    s.prev_se = nullptr;
}

// Written by Ivan Danko, 2026-12-11: the night plan 2026-12-11 step 2.3 part 1 = "r__ps_merge" ( xrRender_console.cpp;
// 1 = on, 0 = the old way ). Run 57 measured the transparent pass of the main view in the 40-NPC fight: the level graph
// ( priority 1 ) draws ~4080 particle sprites a frame in ~25 runs; a run = sprites one after another in one list of
// the graph ( the same shaders, states, textures and constants ) with the same cull mode. Each was one draw call.
// r4_ps_merge_begin ( r4_R_render.cpp, render_forward, before r_dsgraph_render_graph( 1 ) ): every list of that graph
// is sorted now, as mapMatrix_Render sorts it ( std::sort, the same compare: the same order ), the queue of the
// particle vertex buffer takes the order of those lists ( the rest of the queue after them, as it was ), and the fill
// runs at once. So the vertices of a run lie one after another, in the order of its draws. mapMatrix_Render
// ( r__dsgraph_render.cpp ) then skips its sort and draws such a run with one call ( at most 4096 quads a call, the
// index buffer ): r4_ps_merge_take gives an effect's place, r4_ps_merge_draw draws a run. Exact: the same vertices in
// the same order with the same states ( an item whose object has a light object, or a list whose shader has the LOD
// constant, goes the old way ). An effect with no particles draws nothing: skipped ( r4_ps_merge_zero; the
// strict-sorted list too, r4_ps_zero_now ). r4_ps_merge_end - after the strict-sorted list ( render_forward ).
// Створено (Ivan Danko, 2026-12-11): крок 2.3 нічного плану 2026-12-11, частина 1 = "r__ps_merge"
// ( xrRender_console.cpp; 1 = увімкн., 0 = по-старому ). Прогін 57 виміряв прохід прозорого головного виду в бою
// 40 NPC: граф рівня ( пріоритет 1 ) малює ~4080 спрайтів частинок за кадр у ~25 рядах; ряд = спрайти поспіль в
// одному списку графа ( ті самі шейдери, стани, текстури й константи ) з тим самим режимом відсікання граней. Кожен
// був окремим викликом. r4_ps_merge_begin ( r4_R_render.cpp, render_forward, перед r_dsgraph_render_graph( 1 ) ):
// кожен список цього графа сортується одразу, як його сортує mapMatrix_Render ( std::sort, те саме порівняння: той
// самий порядок ), черга буфера вершин частинок бере порядок цих списків ( решта черги після них, як була ), і
// заповнення йде одразу. Тож вершини ряду лежать одна за одною в порядку його малювання. mapMatrix_Render
// ( r__dsgraph_render.cpp ) тоді не сортує вдруге і малює такий ряд одним викликом ( до 4096 квадів за виклик,
// індексний буфер ): r4_ps_merge_take дає місце ефекту, r4_ps_merge_draw малює ряд. Точно: ті самі вершини в тому
// самому порядку з тими самими станами ( елемент, чий об'єкт має об'єкт світла, або список, чий шейдер має константу
// LOD, іде по-старому ). Ефект без частинок нічого не малює: пропускається ( r4_ps_merge_zero; у списку строгого
// сортування теж, r4_ps_zero_now ). r4_ps_merge_end - після списку строгого сортування ( render_forward ).
namespace {
bool r4_ps_merge_on = false; // r4_ps_merge_begin ran: the graph's lists are sorted, the queue is filled
} // namespace

void r4_ps_merge_begin() {
    r4_ps_merge_on = false;
    r4_ps_geom_state& g = r4_ps_geom;
    if (!ps_r__ps_merge || g.broken || !ps_mt_particles_geom || RImplementation.phase != CRender::PHASE_NORMAL)
        return;
    r4_ps_geom_frame(g);
    const u32 frame = Device.dwFrame;
    const u32 placed = frame + 1; // the effects already in the new order ( the fill clears the mark )
    xr_vector<CParticleEffect*>& order = g.order;
    order.clear();
    for (u32 pass = 0; pass < SHADER_PASSES_MAX; ++pass) {
        R_dsgraph::mapMatrixVS& vs = RImplementation.mapMatrixPasses[1][pass];
        for (auto* Nvs = vs.begin(); Nvs != vs.end(); ++Nvs)
            for (auto* Ngs = Nvs->val.begin(); Ngs != Nvs->val.end(); ++Ngs)
                for (auto* Nps = Ngs->val.begin(); Nps != Ngs->val.end(); ++Nps)
                    for (auto* Ncs = Nps->val.mapCS.begin(); Ncs != Nps->val.mapCS.end(); ++Ncs)
                        for (auto* Nst = Ncs->val.begin(); Nst != Ncs->val.end(); ++Nst)
                            for (auto* Ntex = Nst->val.begin(); Ntex != Nst->val.end(); ++Ntex) {
                                R_dsgraph::mapMatrixItems& items = Ntex->val;
                                std::sort(items.begin(), items.end(),
                                          [](const R_dsgraph::_MatrixItem& a, const R_dsgraph::_MatrixItem& b) {
                                              return a.ssa > b.ssa;
                                          });
                                for (R_dsgraph::_MatrixItem& Ni : items) {
                                    dxRender_Visual* V = Ni.pVisual;
                                    if (!V || V->Type != MT_PARTICLE_EFFECT)
                                        continue;
                                    auto* e = static_cast<CParticleEffect*>(V);
                                    if (e->ps_geom_queued != frame)
                                        continue;
                                    e->ps_geom_queued = placed;
                                    order.push_back(e);
                                }
                            }
    }
    for (CParticleEffect* e : g.queue)
        if (e->ps_geom_queued == frame)
            order.push_back(e);
    for (CParticleEffect* e : order)
        e->ps_geom_queued = frame;
    g.queue.swap(order);
    order.clear();
    r4_ps_geom_fill(g);
    r4_ps_merge_on = true;
}

void r4_ps_merge_end() { r4_ps_merge_on = false; }

bool r4_ps_merge_active() { return r4_ps_merge_on; }

// an effect that can join a merged run: its place in the vertex buffer ( count 0 = no particles ) and its cull
// mode ( 0 = none, 1 = CCW, 2 = CW )
bool r4_ps_merge_take(dxRender_Visual* V, u32& offset, u32& count, u32& cull) {
    if (!r4_ps_merge_on || !V || V->Type != MT_PARTICLE_EFFECT)
        return false;
    auto* e = static_cast<CParticleEffect*>(V);
    if (!e->m_Def || !e->m_Def->m_Flags.is(CPEDef::dfSprite) || e->GetHudMode() ||
        e->ps_geom_stamp != r4_ps_geom.stamp)
        return false;
    offset = e->ps_geom_offset;
    count = e->ps_geom_count;
    cull = e->m_Def->m_Flags.is(CPEDef::dfCulling) ? (e->m_Def->m_Flags.is(CPEDef::dfCullCCW) ? 1u : 2u) : 0u;
    return true;
}

// an effect with no particles ( sorted_L1, r__dsgraph_render.cpp ): it draws nothing
bool r4_ps_zero_now(dxRender_Visual* V) {
    u32 offset = 0, count = 0, cull = 0;
    return r4_ps_merge_take(V, offset, count, cull) && !count;
}

// a merged run's draw: the world is the identity ( the vertices are in the world already ), the frame's particle
// vertex buffer, the run's cull mode, as r4_ps_geom_draw_one above; the caller set the list's states
void r4_ps_merge_draw(u32 base, u32 end, u32 cull, u32 items) {
    r4_ps_geom_state& g = r4_ps_geom;
    if (!g.geom)
        return;
    RCache.set_xform_world(Fidentity);
    RCache.set_Geometry(*g.geom);
    RCache.set_CullMode(cull == 1 ? CULL_CCW : (cull == 2 ? CULL_CW : CULL_NONE));
    u32 draws = 0;
    for (u32 v = base; v < end; ++draws) {
        const u32 n = std::min(end - v, r4_ps_geom_quads * 4);
        RCache.Render(D3DPT_TRIANGLELIST, v, 0, n, 0, n / 2);
        v += n;
    }
    RCache.set_CullMode(CULL_CCW);
    if (ps_cpu_frame_stats && !Device.scopeLensPass) {
        r4_pg_win.merge_items += double(items);
        r4_pg_win.merge_draws += double(draws);
    }
}

void r4_ps_merge_zero() {
    if (ps_cpu_frame_stats && !Device.scopeLensPass)
        r4_pg_win.merge_zero += 1;
}

void r4_ps_geom_print() {
    const r4_pg_window& w = r4_pg_win;
    if (w.frames) {
        const double n = double(w.frames);
        const double ms = 1000.0 / double(CPU::qpc_freq);
        const double mb = 1.0 / (1024.0 * 1024.0);
        const r4_ps_geom_state& g = r4_ps_geom;
        Msg("* Particles part B ( mt_particles_geom %d ) [a frame, avg]: effects queued %.1f, built %.1f ( particles "
            "%.0f ) in %.2f fills, %.3f ms ( slowest fill %.3f ms ) | sprite draws: from the buffer %.1f, the old way "
            "%.1f | buffer %.1f MB, most asked in a frame %.1f MB%s",
            ps_mt_particles_geom, w.queued / n, w.built / n, w.particles / n, w.fills / n, w.fill_ticks / n * ms,
            w.fill_worst * ms, w.from_buffer / n, w.old_way / n, double(g.size) * mb, double(w.need_worst) * mb,
            g.broken ? ", no buffer ( all the old way )" : "");
        // Written by Ivan Danko, 2026-12-11: step 2.3 ruler and part 2 ( r4_ps_sorted_ruler, r4_ps_deferred_skipped
        // above )
        // Створено (Ivan Danko, 2026-12-11): лінійка кроку 2.3 і частина 2 ( r4_ps_sorted_ruler,
        // r4_ps_deferred_skipped вище )
        Msg("* Particles sorted ( step 2.3 ruler ) [a frame, avg]: list nodes %.1f, particle sprites %.1f in %.1f "
            "runs | their draws now %.1f, level 1 %.1f, level 2 ( the most ) %.1f | deferred search skipped early "
            "%.1f ( r__deferred_ps_skip %d )",
            w.sorted_nodes / n, w.sorted_sprites / n, w.sorted_runs / n, w.sorted_sprites / n,
            (w.sorted_sprites - w.sorted_same) / n, w.sorted_kinds / n, w.deferred_skipped / n,
            ps_r__deferred_ps_skip);
        // Written by Ivan Danko, 2026-12-11: the step 2.3 ruler, second build, and part 1 ( r4_ps_graph_ruler,
        // r4_ps_distort_ruler, r4_ps_merge_draw above )
        // Створено (Ivan Danko, 2026-12-11): друга збірка лінійки кроку 2.3 і частина 1 ( r4_ps_graph_ruler,
        // r4_ps_distort_ruler, r4_ps_merge_draw вище )
        Msg("* Particles graph ( step 2.3 ruler ) [a frame, avg]: sorted list effects with no particles %.1f | level "
            "graph items %.1f: particle sprites %.1f in %.1f runs, effects with no particles %.1f | heat haze list: "
            "particle sprites %.1f in %.1f runs | merged: %.1f effects in %.1f draws, %.1f with no particles skipped "
            "( r__ps_merge %d )",
            w.sorted_zero / n, w.graph_items / n, w.graph_sprites / n, w.graph_runs / n, w.graph_zero / n,
            w.distort_sprites / n, w.distort_runs / n, w.merge_items / n, w.merge_draws / n, w.merge_zero / n,
            ps_r__ps_merge);
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - the particle effects
        // in the shadow maps
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - ефекти частинок у
        // картах тіней
        const double* sn = w.smap_note;
        const auto& sv = w.smap_view;
        // Edited by Ivan Danko, 2026-12-10: Crowd F-2 - the field "skipped early": the particle effects and groups
        // the shadow maps' searches skipped before their lists ( r4_ps_smap_skipped above; "r__smap_ps_skip" )
        // Змінено (Ivan Danko, 2026-12-10): Crowd F-2 - поле "skipped early": ефекти й групи частинок, які пошуки
        // карт тіней пропустили до своїх списків ( r4_ps_smap_skipped вище; "r__smap_ps_skip" )
        Msg("* Particles in shadow views ( Crowd C-4 ) [a frame, avg]: reached %.1f, into the passes "
            "%.1f, into the strict-sorted list %.1f, rejected %.1f, into the heat haze list %.1f | drawn "
            "into the maps %.1f ( particles %.0f ) | lamp views %.1f: drawn %.1f, transparent pass %.1f, "
            "of it only for the sorted list %.1f | sun views %.1f: drawn %.1f, transparent pass %.1f, of "
            "it only for the sorted list %.1f | -tsh %s | skipped early %.1f",
            sn[0] / n, sn[1] / n, sn[2] / n, (sn[0] - sn[1] - sn[2]) / n, sn[3] / n, w.smap_draws / n,
            w.smap_particles / n, sv[0][0] / n, sv[0][1] / n, sv[0][2] / n, sv[0][3] / n, sv[1][0] / n,
            sv[1][1] / n, sv[1][2] / n, sv[1][3] / n, RImplementation.o.Tshadows ? "on" : "off",
            w.smap_skipped / n);
    }
    r4_pg_win = r4_pg_window();
}
#endif

void CParticleEffect::Render(float) {
    u32 dwOffset, dwCount;
    PAPI::Particle* particles;
    u32 p_cnt;
    ParticleManager()->GetParticles(m_HandleEffect, particles, p_cnt);

    if (p_cnt) {
#if RENDER == R_R4
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - an effect drawn into
        // a shadow map, and its particles ( r4_pg_win above; "cpu_frame_stats 1" only, the 3D scope
        // lens view not counted )
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - ефект,
        // намальований у карту тіні, і його частинки ( r4_pg_win вище; лише "cpu_frame_stats 1",
        // вид 3D-приціла не лічиться )
        if (ps_cpu_frame_stats && RImplementation.phase == CRender::PHASE_SMAP && !Device.scopeLensPass) {
            r4_pg_win.smap_draws += 1;
            r4_pg_win.smap_particles += double(p_cnt);
        }
#endif
        if (m_Def && m_Def->m_Flags.is(CPEDef::dfSprite)) {
#if RENDER == R_R4
            // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - the vertices from the frame's
            // particle vertex buffer, built for all the effects at once ( r4_ps_geom_draw above ); the
            // code below is the old way, for what is not there.
            // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - вершини з буфера вершин
            // частинок кадру, збудовані для всіх ефектів разом ( r4_ps_geom_draw вище ); код нижче -
            // старий шлях для того, чого там немає.
            // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
            // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
            if (r4_ps_geom_draw(*this, p_cnt))
                return;
#endif
            FVF::LIT* pv_start = (FVF::LIT*)RCache.Vertex.Lock(p_cnt * 4 * 4, geom->vb_stride, dwOffset);
            FVF::LIT* pv = pv_start;

#if RENDER == R_R4
            // Edited by Ivan Danko, 2026-11-14: FPS fix step 1 - an effect whose vertices are one piece
            // of work fills them right here. Handing that one piece to a task worker and waiting for it
            // cost more than the work itself, and a far view draws hundreds of effects a frame. Bigger
            // effects are cut into pieces as before; the #else part is the code as it was.
            // Змінено (Ivan Danko, 2026-11-14): крок 1 виправлення FPS - ефект, вершини якого є одним
            // шматком роботи, заповнює їх одразу тут. Передача цього шматка робочому потоку й
            // очікування на нього коштували більше за саму роботу, а дальній вид малює сотні ефектів
            // за кадр. Більші ефекти діляться на шматки, як і раніше; у частині #else - код без змін.
            size_t nWorkers = ttapi.threads.size();

            if (p_cnt < nWorkers * 20)
                nWorkers = 1;

            if (nWorkers == 1) {
                PRS_PARAMS prsParam;
                prsParam.pv = pv;
                prsParam.p_from = 0;
                prsParam.p_to = p_cnt;
                prsParam.particles = particles;
                prsParam.pPE = this;
                ParticleRenderStream((void*)&prsParam);
            } else {
                // КРИТИЧНИЙ ФІКС: Безпечна пам'ять (std::vector) замість _alloca
                std::vector<PRS_PARAMS> prsParams(nWorkers);

                u32 nSlice = p_cnt / 128;
                u32 nStep = ((p_cnt - nSlice) / nWorkers);

                for (u32 i = 0; i < nWorkers; ++i) {
                    prsParams[i].pv = pv + i * nStep * 4;
                    prsParams[i].p_from = i * nStep;
                    prsParams[i].p_to = (i == (nWorkers - 1)) ? p_cnt : (prsParams[i].p_from + nStep);
                    prsParams[i].particles = particles;
                    prsParams[i].pPE = this;

                    PRS_PARAMS* pParam = &prsParams[i];
                    ttapi.threads[i]->addJob([pParam] { ParticleRenderStream((void*)pParam); });
                }

                ttapi.wait();
            }
#else
            size_t nWorkers = ttapi.threads.size();

            if (p_cnt < nWorkers * 20)
                nWorkers = 1;

            // КРИТИЧНИЙ ФІКС: Безпечна пам'ять (std::vector) замість _alloca
            std::vector<PRS_PARAMS> prsParams(nWorkers);

            u32 nSlice = p_cnt / 128;
            u32 nStep = ((p_cnt - nSlice) / nWorkers);

            for (u32 i = 0; i < nWorkers; ++i) {
                prsParams[i].pv = pv + i * nStep * 4;
                prsParams[i].p_from = i * nStep;
                prsParams[i].p_to = (i == (nWorkers - 1)) ? p_cnt : (prsParams[i].p_from + nStep);
                prsParams[i].particles = particles;
                prsParams[i].pPE = this;
                
                PRS_PARAMS* pParam = &prsParams[i];
                ttapi.threads[i]->addJob([pParam] { ParticleRenderStream((void*)pParam); });
            }

            ttapi.wait();
#endif

            dwCount = p_cnt << 2;

            RCache.Vertex.Unlock(dwCount, geom->vb_stride);
            if (dwCount) {
#ifndef _EDITOR
                Fmatrix Pold = Device.mProject;
                Fmatrix FTold = Device.mFullTransform;
                if (GetHudMode()) {
                    RDEVICE.mProject.build_projection(
                        deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, IE_VIEWPORT_NEAR,
                        g_pGamePersistent->Environment().CurrentEnv->far_plane);

                    Device.mFullTransform.mul(Device.mProject, Device.mView);
                    RCache.set_xform_project(Device.mProject);
                    RImplementation.rmNear();
                    ApplyTexgen(Device.mFullTransform);
                }
#endif

                RCache.set_xform_world(Fidentity);
                RCache.set_Geometry(geom);

                RCache.set_CullMode(
                    m_Def->m_Flags.is(CPEDef::dfCulling)
                        ? (m_Def->m_Flags.is(CPEDef::dfCullCCW) ? CULL_CCW : CULL_CW)
                        : CULL_NONE);
                RCache.Render(D3DPT_TRIANGLELIST, dwOffset, 0, dwCount, 0, dwCount / 2);
                RCache.set_CullMode(CULL_CCW);
#ifndef _EDITOR
                if (GetHudMode()) {
                    RImplementation.rmNormal();
                    Device.mProject = Pold;
                    Device.mFullTransform = FTold;
                    RCache.set_xform_project(Device.mProject);
                    ApplyTexgen(Device.mFullTransform);
                }
#endif
            }
        }
    }
}

#else

IC void FillSprite(FVF::LIT*& pv, const Fvector& T, const Fvector& R, const Fvector& pos,
                   const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr,
                   float angle) {
    float sa = std::sin(angle);
    float ca = std::cos(angle);
    Fvector Vr, Vt;
    Vr.x = T.x * r1 * sa + R.x * r1 * ca;
    Vr.y = T.y * r1 * sa + R.y * r1 * ca;
    Vr.z = T.z * r1 * sa + R.z * r1 * ca;
    Vt.x = T.x * r2 * ca - R.x * r2 * sa;
    Vt.y = T.y * r2 * ca - R.y * r2 * sa;
    Vt.z = T.z * r2 * ca - R.z * r2 * sa;

    Fvector a, b, c, d;
    a.sub(Vt, Vr);
    b.add(Vt, Vr);
    c.invert(a);
    d.invert(b);
    pv->set(d.x + pos.x, d.y + pos.y, d.z + pos.z, clr, lt.x, rb.y);
    pv++;
    pv->set(a.x + pos.x, a.y + pos.y, a.z + pos.z, clr, lt.x, lt.y);
    pv++;
    pv->set(c.x + pos.x, c.y + pos.y, c.z + pos.z, clr, rb.x, rb.y);
    pv++;
    pv->set(b.x + pos.x, b.y + pos.y, b.z + pos.z, clr, rb.x, lt.y);
    pv++;
}

IC void FillSprite(FVF::LIT*& pv, const Fvector& pos, const Fvector& dir, const Fvector2& lt,
                   const Fvector2& rb, float r1, float r2, u32 clr, float angle) {
    float sa = std::sin(angle);
    float ca = std::cos(angle);
    const Fvector& T = dir;
    Fvector R;
    R.crossproduct(T, RDEVICE.vCameraDirection).normalize_safe();
    Fvector Vr, Vt;
    Vr.x = T.x * r1 * sa + R.x * r1 * ca;
    Vr.y = T.y * r1 * sa + R.y * r1 * ca;
    Vr.z = T.z * r1 * sa + R.z * r1 * ca;
    Vt.x = T.x * r2 * ca - R.x * r2 * sa;
    Vt.y = T.y * r2 * ca - R.y * r2 * sa;
    Vt.z = T.z * r2 * ca - R.z * r2 * sa;

    Fvector a, b, c, d;
    a.sub(Vt, Vr);
    b.add(Vt, Vr);
    c.invert(a);
    d.invert(b);
    pv->set(d.x + pos.x, d.y + pos.y, d.z + pos.z, clr, lt.x, rb.y);
    pv++;
    pv->set(a.x + pos.x, a.y + pos.y, a.z + pos.z, clr, lt.x, lt.y);
    pv++;
    pv->set(c.x + pos.x, c.y + pos.y, c.z + pos.z, clr, rb.x, rb.y);
    pv++;
    pv->set(b.x + pos.x, b.y + pos.y, b.z + pos.z, clr, rb.x, lt.y);
    pv++;
}

extern ENGINE_API float psHUD_FOV;
void CParticleEffect::Render(float) {
    u32 dwOffset, dwCount;
    PAPI::Particle* particles;
    u32 p_cnt;
    ParticleManager()->GetParticles(m_HandleEffect, particles, p_cnt);

    if (p_cnt > 0) {
        if (m_Def && m_Def->m_Flags.is(CPEDef::dfSprite)) {
            FVF::LIT* pv_start = (FVF::LIT*)RCache.Vertex.Lock(p_cnt * 4 * 4, geom->vb_stride, dwOffset);
            FVF::LIT* pv = pv_start;

            for (u32 i = 0; i < p_cnt; i++) {
                PAPI::Particle& m = particles[i];

                Fvector2 lt, rb;
                lt.set(0.f, 0.f);
                rb.set(1.f, 1.f);
                if (m_Def->m_Flags.is(CPEDef::dfFramed))
                    m_Def->m_Frame.CalculateTC(iFloor(float(m.frame) / 255.f), lt, rb);
                
                float r_x = m.size.x * 0.5f;
                float r_y = m.size.y * 0.5f;
                
                if (m_Def->m_Flags.is(CPEDef::dfVelocityScale)) {
                    float speed = m.vel.magnitude();
                    r_x += speed * m_Def->m_VelocityScale.x;
                    r_y += speed * m_Def->m_VelocityScale.y;
                }
                
                if (m_Def->m_Flags.is(CPEDef::dfAlignToPath)) {
                    float speed = m.vel.magnitude();
                    if ((speed < EPS_S) && m_Def->m_Flags.is(CPEDef::dfWorldAlign)) {
                        Fmatrix M;
                        M.setXYZ(m_Def->m_APDefaultRotation);
                        if (m_RT_Flags.is(flRT_XFORM)) {
                            Fvector p;
                            m_XFORM.transform_tiny(p, m.pos);
                            M.mulA_43(m_XFORM);
                            FillSprite(pv, M.k, M.i, p, lt, rb, r_x, r_y, m.color, m.rot.x);
                        } else {
                            FillSprite(pv, M.k, M.i, m.pos, lt, rb, r_x, r_y, m.color, m.rot.x);
                        }
                    } else if ((speed >= EPS_S) && m_Def->m_Flags.is(CPEDef::dfFaceAlign)) {
                        Fmatrix M;
                        M.identity();
                        M.k.div(m.vel, speed);
                        M.j.set(0, 1, 0);
                        if (std::abs(M.j.dotproduct(M.k)) > .99f)
                            M.j.set(0, 0, 1);
                        M.i.crossproduct(M.j, M.k);
                        M.i.normalize();
                        M.j.crossproduct(M.k, M.i);
                        M.j.normalize();
                        if (m_RT_Flags.is(flRT_XFORM)) {
                            Fvector p;
                            m_XFORM.transform_tiny(p, m.pos);
                            M.mulA_43(m_XFORM);
                            FillSprite(pv, M.j, M.i, p, lt, rb, r_x, r_y, m.color, m.rot.x);
                        } else {
                            FillSprite(pv, M.j, M.i, m.pos, lt, rb, r_x, r_y, m.color, m.rot.x);
                        }
                    } else {
                        Fvector dir;
                        if (speed >= EPS_S)
                            dir.div(m.vel, speed);
                        else
                            dir.setHP(-m_Def->m_APDefaultRotation.y, -m_Def->m_APDefaultRotation.x);
                        if (m_RT_Flags.is(flRT_XFORM)) {
                            Fvector p, d;
                            m_XFORM.transform_tiny(p, m.pos);
                            m_XFORM.transform_dir(d, dir);
                            FillSprite(pv, p, d, lt, rb, r_x, r_y, m.color, m.rot.x);
                        } else {
                            FillSprite(pv, m.pos, dir, lt, rb, r_x, r_y, m.color, m.rot.x);
                        }
                    }
                } else {
                    if (m_RT_Flags.is(flRT_XFORM)) {
                        Fvector p;
                        m_XFORM.transform_tiny(p, m.pos);
                        FillSprite(pv, RDEVICE.vCameraTop, RDEVICE.vCameraRight, p, lt, rb, r_x,
                                   r_y, m.color, m.rot.x);
                    } else {
                        FillSprite(pv, RDEVICE.vCameraTop, RDEVICE.vCameraRight, m.pos, lt, rb, r_x,
                                   r_y, m.color, m.rot.x);
                    }
                }
            }
            dwCount = u32(pv - pv_start);
            RCache.Vertex.Unlock(dwCount, geom->vb_stride);
            if (dwCount) {
#ifndef _EDITOR
                Fmatrix Pold = Device.mProject;
                Fmatrix FTold = Device.mFullTransform;
                if (GetHudMode()) {
                    RDEVICE.mProject.build_projection(
                        deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, IE_VIEWPORT_NEAR,
                        g_pGamePersistent->Environment().CurrentEnv->far_plane);

                    Device.mFullTransform.mul(Device.mProject, Device.mView);
                    RCache.set_xform_project(Device.mProject);
                    RImplementation.rmNear();
                    ApplyTexgen(Device.mFullTransform);
                }
#endif

                RCache.set_xform_world(Fidentity);
                RCache.set_Geometry(geom);

                RCache.set_CullMode(
                    m_Def->m_Flags.is(CPEDef::dfCulling)
                        ? (m_Def->m_Flags.is(CPEDef::dfCullCCW) ? CULL_CCW : CULL_CW)
                        : CULL_NONE);
                RCache.Render(D3DPT_TRIANGLELIST, dwOffset, 0, dwCount, 0, dwCount / 2);
                RCache.set_CullMode(CULL_CCW);
#ifndef _EDITOR
                if (GetHudMode()) {
                    RImplementation.rmNormal();
                    Device.mProject = Pold;
                    Device.mFullTransform = FTold;
                    RCache.set_xform_project(Device.mProject);
                    ApplyTexgen(Device.mFullTransform);
                }
#endif
            }
        }
    }
}

#endif // _EDITOR