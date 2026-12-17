#include "stdafx.h"

#include "fhierrarhyvisual.h"
#include "SkeletonCustom.h"
#include "xrEngine/fmesh.h"
#include "xrEngine/irenderable.h"

#include "flod.h"
#include "particlegroup.h"
#include "FTreeVisual.h"
#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-08: ruler 2-0 - r4_vis_insert_timer ( r_dsgraph_insert_static below )
// Створено (Ivan Danko, 2026-12-08): замір 2-0 - r4_vis_insert_timer ( r_dsgraph_insert_static нижче )
#include "r4_frame_parts.h"
// Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 - r4_caster_cut.h ( the inserts below )
// Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 - r4_caster_cut.h ( вставки нижче )
#include "r4_caster_cut.h"
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 - r4_occ_ruler.h ( the inserts below )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 - r4_occ_ruler.h ( вставки нижче )
#include "r4_occ_ruler.h"
#endif

using namespace R_dsgraph;

////////////////////////////////////////////////////////////////////////////////////////////////////
// Scene graph actual insertion and sorting ////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
float r_ssaDISCARD;
float r_ssaDONTSORT;
float r_ssaLOD_A, r_ssaLOD_B;
float r_ssaGLOD_start, r_ssaGLOD_end;
float r_ssaHZBvsTEX;

#if RENDER == R_R4
// The mapWater diagnostic of 2026-10-08 is removed on DX11, where it printed in normal play (the
// list is drawn one frame after it is filled). The other renderers keep their code as it was;
// their water list is always empty, so it never prints there.
#else
// Frame in which mapWater was last filled (diagnostics only).
u32 g_mapWaterFrame = u32(-1);
#endif

#if RENDER == R_R4
// Written by Ivan Danko, 2026-11-15: FPS fix step 1 "do not draw what cannot be seen" - far small
// static meshes ( "r__far_cull" ). xrRenderPC_R4\r4_R_render.cpp sets these for the camera views
// only ( render_main ), never for the shadow passes.
// Створено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS "не малювати те, чого не видно" -
// дрібні далекі статичні сітки ( "r__far_cull" ). xrRenderPC_R4\r4_R_render.cpp задає це лише
// для видів камери ( render_main ), ніколи для проходів тіней.
extern float r4_far_cut_static_k;      // ( scale on the screen / limit )^2, 0 = no cut
extern int r4_far_cut_count_view;      // -1 = no count, 0 = the main view, 1 = the 3D scope lens
extern u32 r4_far_cut_static_count[2]; // meshes cut in this frame

// Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - every particle effect the frame will
// draw goes into the queue of the particle vertex buffer: at its first draw the vertices of all of them
// are built at once on all cores ( ParticleEffect.cpp, r4_ps_geom_* ).
// Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - кожен ефект частинок, який кадр
// малюватиме, стає в чергу буфера вершин частинок: на першому малюванні вершини їх усіх будуються
// разом на всіх ядрах ( ParticleEffect.cpp, r4_ps_geom_* ).
// Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
// Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
void r4_ps_geom_queue(dxRender_Visual* visual);
#endif

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-06: the culling system, stage 1 ( "r__transparent_static", xrRender_console.cpp;
// xrRenderPC_R4\r4_R_render.cpp ). The transparent pass ( render_forward ) walks the level's static tree only to
// find the meshes it draws ( priority 2-3 and the distortion: glass, water ), and they are few. Each node of the
// tree gets a mark once per level ( dxRender_Visual::r4_tp_mark ): does its branch hold such a mesh. r4_tp_mode -
// the mode of the transparent pass's static walk ( -1 = another walk ): 1 = a branch without the mark is skipped,
// so the same meshes reach r_dsgraph_insert_static as in the whole walk, through fewer nodes; 0 = the whole walk,
// as before; 2 = the whole walk, and each mesh inserted inside a branch without the mark is counted ( must be 0 ).
// A mesh counts when any element of its shader has priority 2-3 ( the transparent pass inserts only such elements,
// the distortion element 4 included ); a skeleton or a particle group always counts ( walked as before ).
// "cpu_frame_stats 1" prints the counts ( r4_R_render.cpp ).
// Створено (Ivan Danko, 2026-12-06): система відсікання, етап 1 ( "r__transparent_static", xrRender_console.cpp;
// xrRenderPC_R4\r4_R_render.cpp ). Прохід прозорого ( render_forward ) обходить статичне дерево рівня лише для того,
// щоб знайти сітки, які він малює ( пріоритет 2-3 і спотворення: скло, вода ), а їх небагато. Кожен вузол дерева
// один раз на рівень отримує позначку ( dxRender_Visual::r4_tp_mark ): чи є в його гілці така сітка. r4_tp_mode -
// режим статичного обходу проходу прозорого ( -1 = інший обхід ): 1 = гілка без позначки пропускається, тож до
// r_dsgraph_insert_static доходять ті самі сітки, що й за повного обходу, через менше вузлів; 0 = повний обхід, як
// раніше; 2 = повний обхід, і кожна сітка, вставлена всередині гілки без позначки, рахується ( має бути 0 ). Сітка
// враховується, коли будь-який елемент її шейдера має пріоритет 2-3 ( прохід прозорого вставляє лише такі елементи,
// разом з елементом спотворення 4 ); скелет або група частинок враховується завжди ( обходиться як раніше ).
// "cpu_frame_stats 1" друкує лічильники ( r4_R_render.cpp ).
extern int r4_tp_mode;         // -1, or the mode of this transparent pass's static walk
extern u32 r4_tp_count[2][2];  // [view: 0 main, 1 the 3D scope lens][0 inserts, 1 of them without the mark]
static int r4_tp_unmarked = 0; // mode 2: how many branches without the mark the walk is inside now

// the mark of a node: does its branch hold a mesh the transparent pass draws ( set once, kept in the visual )
bool r4_tp_branch(dxRender_Visual* V) {
    if (V->r4_tp_mark)
        return V->r4_tp_mark == 2;
    bool has = false;
    switch (V->Type) {
    case MT_PARTICLE_GROUP:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        has = true; // walked as before
        break;
    case MT_HIERRARHY:
    case MT_LOD:
        for (dxRender_Visual* child : ((FHierrarhyVisual*)V)->children) // every child gets its mark
            if (child && r4_tp_branch(child))
                has = true;
        break;
    default:
        if (!V->shader._get()) {
            has = true; // not known: walked as before
            break;
        }
        for (ref_selement& el : V->shader->E)
            if (el._get() && el->flags.iPriority / 2 == 1)
                has = true;
        break;
    }
    V->r4_tp_mark = has ? 2 : 1;
    return has;
}

namespace {
// the transparent pass's static walk: mode 1 skips a branch without the mark, mode 2 counts how deep the walk is
// inside such branches ( for the check in r_dsgraph_insert_static )
struct r4_tp_walk {
    bool skip = false, inside = false;
    explicit r4_tp_walk(dxRender_Visual* V) {
        if (r4_tp_mode == 1)
            skip = !r4_tp_branch(V);
        else if (r4_tp_mode == 2 && !r4_tp_branch(V)) {
            inside = true;
            ++r4_tp_unmarked;
        }
    }
    ~r4_tp_walk() {
        if (inside)
            --r4_tp_unmarked;
    }
};

// an insert by the transparent pass's static walk
void r4_tp_inserted() {
    if (r4_tp_mode < 0)
        return;
    u32* count = r4_tp_count[Device.scopeLensPass ? 1 : 0];
    ++count[0];
    if (r4_tp_mode == 2 && r4_tp_unmarked)
        ++count[1];
}
} // namespace
#endif

ICF float CalcSSA(float& distSQ, Fvector& C, dxRender_Visual* V) {
    float R = V->vis.sphere.R + 0;
    distSQ = Device.vCameraPosition.distance_to_sqr(C) + EPS;
    return R / distSQ;
}
ICF float CalcSSA(float& distSQ, Fvector& C, float R) {
    distSQ = Device.vCameraPosition.distance_to_sqr(C) + EPS;
    return R / distSQ;
}

void R_dsgraph_structure::r_dsgraph_insert_dynamic(dxRender_Visual* pVisual, Fvector& Center) {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: ruler 2-2 - the time of this call while a search's split window is open, and whether its
    // visual is new to the search ( r4_frame_parts.h; "cpu_frame_stats 1" only ), each return below included
    // Створено (Ivan Danko, 2026-12-09): замір 2-2 - час цього виклику, поки вікно поділу пошуку відкрите, і чи його візуал
    // новий для пошуку ( r4_frame_parts.h; лише "cpu_frame_stats 1" ), разом з кожним поверненням нижче
    const r4_vis_dyn_insert_timer r4_dins_timer(pVisual->vis.marker != RImplementation.marker);
#endif
    CRender& RI = RImplementation;

    if (pVisual->vis.marker == RI.marker)
        return;
    pVisual->vis.marker = RI.marker;
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - a particle effect
    // reached a shadow map's search ( r4_ps_smap_note, ParticleEffect.cpp; "cpu_frame_stats 1"
    // only; counted, nothing changed )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - ефект частинок
    // дійшов до пошуку карти тіні ( r4_ps_smap_note, ParticleEffect.cpp; лише
    // "cpu_frame_stats 1"; лічиться, нічого не змінюється )
    if (ps_cpu_frame_stats && RI.phase == CRender::PHASE_SMAP && pVisual->Type == MT_PARTICLE_EFFECT)
        r4_ps_smap_note(0);
#endif

#if RENDER == R_R1
    if (RI.o.vis_intersect && (pVisual->vis.accept_frame != Device.dwFrame))
        return;
    pVisual->vis.accept_frame = Device.dwFrame;
#endif

    float distSQ;
    float SSA = CalcSSA(distSQ, Center, pVisual);
    if (SSA <= r_ssaDISCARD)
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    ShaderElement* sh_d = &*pVisual->shader->E[4];
    if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort &&
        pmask[sh_d->flags.iPriority / 2]) {
        mapSorted_Node* N = mapDistort.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = RI.val_pObject;
        N->val.pVisual = pVisual;
        N->val.Matrix = *RI.val_pTransform;
        N->val.se = sh_d; // 4=L_special
#if RENDER == R_R4
        // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - a particle effect drawn into the
        // heat haze waits for its vertices ( r4_ps_geom_queue above ).
        // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - ефект частинок, що
        // малюється в марево, чекає на свої вершини ( r4_ps_geom_queue вище ).
        // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
        // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
        if (pVisual->Type == MT_PARTICLE_EFFECT)
            r4_ps_geom_queue(pVisual);
#endif
#if RENDER == R_R4
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - a particle
        // effect of a shadow map's search went into the heat haze list ( r4_ps_smap_note,
        // ParticleEffect.cpp; "cpu_frame_stats 1" only; counted, nothing changed )
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - ефект
        // частинок з пошуку карти тіні потрапив у список марева ( r4_ps_smap_note,
        // ParticleEffect.cpp; лише "cpu_frame_stats 1"; лічиться, нічого не змінюється )
        if (ps_cpu_frame_stats && RI.phase == CRender::PHASE_SMAP && pVisual->Type == MT_PARTICLE_EFFECT)
            r4_ps_smap_note(3);
#endif
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_dynamic(pVisual, distSQ);
    if (0 == sh)
        return;
    if (!pmask[sh->flags.iPriority / 2])
        return;
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - a particle effect this pass will draw
    // waits for its vertices ( r4_ps_geom_queue above ); one that only casts a shadow ( val_bInvisible,
    // not the HUD ) is not drawn.
    // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - ефект частинок, який цей прохід
    // малюватиме, чекає на свої вершини ( r4_ps_geom_queue вище ); той, що лише відкидає тінь
    // ( val_bInvisible, не HUD ), не малюється.
    // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
    // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
    if (pVisual->Type == MT_PARTICLE_EFFECT && (RI.val_bHUD || !RI.val_bInvisible))
        r4_ps_geom_queue(pVisual);
#endif
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-4 ( plan step 3c ) - a particle effect of
    // a shadow map's search passed the pass mask: into the strict-sorted list ( only the
    // transparent shadow pass draws it ) or into the passes ( r4_ps_smap_note,
    // ParticleEffect.cpp; "cpu_frame_stats 1" only; counted, nothing changed )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-4 ( крок 3в плану ) - ефект частинок з
    // пошуку карти тіні пройшов маску проходів: у строго відсортований список ( його малює лише
    // прозорий прохід тіні ) або в проходи ( r4_ps_smap_note, ParticleEffect.cpp; лише
    // "cpu_frame_stats 1"; лічиться, нічого не змінюється )
    if (ps_cpu_frame_stats && RI.phase == CRender::PHASE_SMAP && pVisual->Type == MT_PARTICLE_EFFECT &&
        !RI.val_bHUD && !RI.val_bInvisible)
        r4_ps_smap_note(sh->flags.bStrictB2F ? 2 : 1);
#endif

    // Create common node
    // NOTE: Invisible elements exist only in R1
    _MatrixItem item = { SSA, RI.val_pObject, pVisual, *RI.val_pTransform };

    // HUD rendering
    if (RI.val_bHUD) {
        if (sh->flags.bStrictB2F) {
            // Forward HUD geometry must use the same projection as the rest of the weapon.
#if RENDER != R_R1
            auto& sorted = pVisual->hudDisplayLayer != dxRender_Visual::HudDisplayLayer::None &&
                           !Device.scopeLensPass ? mapHUDDisplay : mapHUDSorted;
#else
            auto& sorted = mapHUDSorted;
#endif
            mapSorted_Node* N = sorted.insertInAnyWay(distSQ);
            N->val.ssa = SSA;
            N->val.pObject = RI.val_pObject;
            N->val.pVisual = pVisual;
            N->val.Matrix = *RI.val_pTransform;
            N->val.se = sh;
            return;
        } else {
            mapHUD_Node* N = mapHUD.insertInAnyWay(distSQ);
            N->val.ssa = SSA;
            N->val.pObject = RI.val_pObject;
            N->val.pVisual = pVisual;
            N->val.Matrix = *RI.val_pTransform;
            N->val.se = sh;
#if RENDER != R_R1
            if (sh->flags.bEmissive) {
                mapSorted_Node* N = mapHUDEmissive.insertInAnyWay(distSQ);
                N->val.ssa = SSA;
                N->val.pObject = RI.val_pObject;
                N->val.pVisual = pVisual;
                N->val.Matrix = *RI.val_pTransform;
                N->val.se = &*pVisual->shader->E[4]; // 4=L_special
            }
#endif //	RENDER!=R_R1
            return;
        }
    }

// Shadows registering
#if RENDER == R_R1
    RI.L_Shadows->add_element(item);
#endif
    if (RI.val_bInvisible)
        return;

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 - this visual in a shadowed lamp's search: can its shadow
    // reach the main view? ( r4_caster_cut.h; "r__caster_ruler 1" only, counted, nothing skipped )
    // Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 - цей візуал у пошуку лампи з тінню: чи може його тінь
    // дістати головний вид? ( r4_caster_cut.h; лише "r__caster_ruler 1", підрахунок, нічого не пропускається )
    // Edited by Ivan Danko, 2026-12-15: culling step 2.2 - with "r__caster_cut 1" a visual whose shadow cannot
    // reach the view is not put in ( r4_caster_dynamic returns true )
    // Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - з "r__caster_cut 1" візуал, чия тінь не може
    // дістати вид, не додається ( r4_caster_dynamic повертає true )
    if (r4_caster_armed && r4_caster_dynamic(pVisual, Center, RI.val_pTransform))
        return;
#endif

    // strict-sorting selection
    if (sh->flags.bStrictB2F) {
        mapSorted_Node* N = mapSorted.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = RI.val_pObject;
        N->val.pVisual = pVisual;
        N->val.Matrix = *RI.val_pTransform;
        N->val.se = sh;
        return;
    }

#if RENDER != R_R1
    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive) {
        mapSorted_Node* N = mapEmissive.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = RI.val_pObject;
        N->val.pVisual = pVisual;
        N->val.Matrix = *RI.val_pTransform;
        N->val.se = &*pVisual->shader->E[4]; // 4=L_special
    }
    if (sh->flags.bWmark && pmask_wmark) {
        mapSorted_Node* N = mapWmark.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = RI.val_pObject;
        N->val.pVisual = pVisual;
        N->val.Matrix = *RI.val_pTransform;
        N->val.se = sh;
        return;
    }
#endif

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 - an opaque visual of the main view's deferred search
    // ( r4_occ_ruler.h; "r__occ_ruler 1" only, counted, nothing skipped )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 - непрозорий візуал відкладеного пошуку головного
    // виду ( r4_occ_ruler.h; лише "r__occ_ruler 1", підрахунок, нічого не пропускається )
    if (r4_occ_collect)
        r4_occ_dynamic(pVisual, Center, RI.val_pTransform);
#endif

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass) {
        // the most common node
        // SPass&						pass	= *sh->passes.front	();
        // mapMatrix_T&				map		= mapMatrix
        // [sh->flags.iPriority/2];
        SPass& pass = *sh->passes[iPass];
        mapMatrix_T& map = mapMatrixPasses[sh->flags.iPriority / 2][iPass];

#ifdef USE_RESOURCE_DEBUGGER
#if defined(USE_DX10) || defined(USE_DX11)
        mapMatrixVS::TNode* Nvs = map.insert(pass.vs);
        mapMatrixGS::TNode* Ngs = Nvs->val.insert(pass.gs);
        mapMatrixPS::TNode* Nps = Ngs->val.insert(pass.ps);
#else  //	USE_DX10
        mapMatrixVS::TNode* Nvs = map.insert(pass.vs);
        mapMatrixPS::TNode* Nps = Nvs->val.insert(pass.ps);
#endif //	USE_DX10
#else
#if defined(USE_DX10) || defined(USE_DX11)
        mapMatrixVS::TNode* Nvs = map.insert(&*pass.vs);
        mapMatrixGS::TNode* Ngs = Nvs->val.insert(pass.gs->gs);
        mapMatrixPS::TNode* Nps = Ngs->val.insert(pass.ps->ps);
#else  //	USE_DX10
        mapMatrixVS::TNode* Nvs = map.insert(pass.vs->vs);
        mapMatrixPS::TNode* Nps = Nvs->val.insert(pass.ps->ps);
#endif //	USE_DX10
#endif

#ifdef USE_DX11
#ifdef USE_RESOURCE_DEBUGGER
        Nps->val.hs = pass.hs;
        Nps->val.ds = pass.ds;
        mapMatrixCS::TNode* Ncs = Nps->val.mapCS.insert(pass.constants._get());
#else
        Nps->val.hs = pass.hs->sh;
        Nps->val.ds = pass.ds->sh;
        mapMatrixCS::TNode* Ncs = Nps->val.mapCS.insert(pass.constants._get());
#endif
#else
        mapMatrixCS::TNode* Ncs = Nps->val.insert(pass.constants._get());
#endif
        mapMatrixStates::TNode* Nstate = Ncs->val.insert(pass.state->state);
        mapMatrixTextures::TNode* Ntex = Nstate->val.insert(pass.T._get());
        mapMatrixItems& items = Ntex->val;
        items.push_back(item);

        // Need to sort for HZB efficient use
        if (SSA > Ntex->val.ssa) {
            Ntex->val.ssa = SSA;
            if (SSA > Nstate->val.ssa) {
                Nstate->val.ssa = SSA;
                if (SSA > Ncs->val.ssa) {
                    Ncs->val.ssa = SSA;
#ifdef USE_DX11
                    if (SSA > Nps->val.mapCS.ssa) {
                        Nps->val.mapCS.ssa = SSA;
#else
                    if (SSA > Nps->val.ssa) {
                        Nps->val.ssa = SSA;
#endif
#if defined(USE_DX10) || defined(USE_DX11)
                        if (SSA > Ngs->val.ssa) {
                            Ngs->val.ssa = SSA;
#endif //	USE_DX10
                            if (SSA > Nvs->val.ssa) {
                                Nvs->val.ssa = SSA;
#if defined(USE_DX10) || defined(USE_DX11)
                            }
                        }
                    }
                }
            }
        }
#else  //	USE_DX10
                        }
                    }
                }
            }
        }
#endif //	USE_DX10
    }

#if RENDER != R_R1
    if (val_recorder) {
        Fbox3 temp;
        Fmatrix& xf = *RI.val_pTransform;
        temp.xform(pVisual->vis.box, xf);
        val_recorder->push_back(temp);
    }
#endif
}

void R_dsgraph_structure::r_dsgraph_insert_static(dxRender_Visual* pVisual) {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-08: ruler 2-0 - the time of this call while a search's split window is open
    // ( r4_frame_parts.h; "cpu_frame_stats 1" only ), each return below included
    // Створено (Ivan Danko, 2026-12-08): замір 2-0 - час цього виклику, поки вікно поділу пошуку відкрите
    // ( r4_frame_parts.h; лише "cpu_frame_stats 1" ), разом з кожним поверненням нижче
    const r4_vis_insert_timer r4_ins_timer;
#endif
    CRender& RI = RImplementation;

    if (pVisual->vis.marker == RI.marker)
        return;
    pVisual->vis.marker = RI.marker;

#if RENDER == R_R1
    if (RI.o.vis_intersect && (pVisual->vis.accept_frame != Device.dwFrame))
        return;
    pVisual->vis.accept_frame = Device.dwFrame;
#endif

    float distSQ;
    float SSA = CalcSSA(distSQ, pVisual->vis.sphere.P, pVisual);
    if (SSA <= r_ssaDISCARD)
        return;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - a far small mesh is not drawn ( camera
    // views only; trees and glowing meshes always stay )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - дрібна далека сітка не малюється
    // ( лише види камери; дерева й сітки, що світяться, лишаються завжди )
    if (r4_far_cut_static_k > 0.f && pVisual->Type != MT_TREE_ST && pVisual->Type != MT_TREE_PM &&
        pVisual->vis.sphere.R * pVisual->vis.sphere.R * r4_far_cut_static_k < distSQ) {
        ShaderElement* sh_cut = RImplementation.rimp_select_sh_static(pVisual, distSQ);
        if (!(sh_cut && sh_cut->flags.bEmissive)) {
            if (r4_far_cut_count_view >= 0)
                r4_far_cut_static_count[r4_far_cut_count_view]++;
            return;
        }
    }
#endif

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    ShaderElement* sh_d = &*pVisual->shader->E[4];
    if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort &&
        pmask[sh_d->flags.iPriority / 2]) {
        mapSorted_Node* N = mapDistort.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = NULL;
        N->val.pVisual = pVisual;
        N->val.Matrix = Fidentity;
        N->val.se = &*pVisual->shader->E[4]; // 4=L_special
#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - counted for "r__transparent_static"
        // ( r4_tp_inserted above )
        // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - рахується для "r__transparent_static"
        // ( r4_tp_inserted вище )
        r4_tp_inserted();
#endif
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_static(pVisual, distSQ);
    if (0 == sh)
        return;
    if (!pmask[sh->flags.iPriority / 2])
        return;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - counted for "r__transparent_static"
    // ( r4_tp_inserted above )
    // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - рахується для "r__transparent_static"
    // ( r4_tp_inserted вище )
    r4_tp_inserted();
#endif

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 - this visual in a shadowed lamp's search: can its shadow
    // reach the main view? ( r4_caster_cut.h; "r__caster_ruler 1" only, counted, nothing skipped )
    // Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 - цей візуал у пошуку лампи з тінню: чи може його тінь
    // дістати головний вид? ( r4_caster_cut.h; лише "r__caster_ruler 1", підрахунок, нічого не пропускається )
    // Edited by Ivan Danko, 2026-12-15: culling step 2.2 - with "r__caster_cut 1" a visual whose shadow cannot
    // reach the view is not put in ( r4_caster_static returns true; before counter_S, so the lamp's smapvis counts
    // only the visuals put in )
    // Змінено (Ivan Danko, 2026-12-15): крок 2.2 відсікання - з "r__caster_cut 1" візуал, чия тінь не може
    // дістати вид, не додається ( r4_caster_static повертає true; до counter_S, тож smapvis лампи рахує лише
    // додані візуали )
    if (r4_caster_armed && r4_caster_static(pVisual))
        return;
#endif

    // Screen Space Shaders: water gets its own bucket so it can be drawn twice. It has already
    // been added to the distortion mask above, exactly as before.
#if RENDER == R_R4
    if (sh->flags.isWater && RImplementation.o.ssfx_water) {
        mapWater_Node* N = mapWater.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = NULL;
        N->val.pVisual = pVisual;
        N->val.Matrix = Fidentity;
        N->val.se = sh;
        return;
    }
#endif

    // strict-sorting selection
    if (sh->flags.bStrictB2F) {
        mapSorted_Node* N = mapSorted.insertInAnyWay(distSQ);
        N->val.pObject = NULL;
        N->val.pVisual = pVisual;
        N->val.Matrix = Fidentity;
        N->val.se = sh;
        return;
    }

#if RENDER != R_R1
    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive) {
        mapSorted_Node* N = mapEmissive.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = NULL;
        N->val.pVisual = pVisual;
        N->val.Matrix = Fidentity;
        N->val.se = &*pVisual->shader->E[4]; // 4=L_special
    }
    if (sh->flags.bWmark && pmask_wmark) {
        mapSorted_Node* N = mapWmark.insertInAnyWay(distSQ);
        N->val.ssa = SSA;
        N->val.pObject = NULL;
        N->val.pVisual = pVisual;
        N->val.Matrix = Fidentity;
        N->val.se = sh;
        return;
    }
#endif

#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 - an opaque visual of the main view's deferred search
    // ( r4_occ_ruler.h; "r__occ_ruler 1" only, counted, nothing skipped )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 - непрозорий візуал відкладеного пошуку головного
    // виду ( r4_occ_ruler.h; лише "r__occ_ruler 1", підрахунок, нічого не пропускається )
    if (r4_occ_collect)
        r4_occ_static(pVisual);
#endif

    if (val_feedback && counter_S == val_feedback_breakp)
        val_feedback->rfeedback_static(pVisual);

    counter_S++;

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass) {
        // SPass&						pass	= *sh->passes.front	();
        // mapNormal_T&				map		= mapNormal
        // [sh->flags.iPriority/2];
        SPass& pass = *sh->passes[iPass];
        mapNormal_T& map = mapNormalPasses[sh->flags.iPriority / 2][iPass];

//#ifdef USE_RESOURCE_DEBUGGER
//	mapNormalVS::TNode*			Nvs		= map.insert		(pass.vs);
//	mapNormalPS::TNode*			Nps		= Nvs->val.insert	(pass.ps);
//#else
//#if defined(USE_DX10) || defined(USE_DX11)
//	mapNormalVS::TNode*			Nvs		= map.insert		(&*pass.vs);
//#else	//	USE_DX10
//	mapNormalVS::TNode*			Nvs		= map.insert
//(pass.vs->vs); #endif	//	USE_DX10 	mapNormalPS::TNode*			Nps
//= Nvs->val.insert	(pass.ps->ps); #endif

#ifdef USE_RESOURCE_DEBUGGER
#if defined(USE_DX10) || defined(USE_DX11)
        mapNormalVS::TNode* Nvs = map.insert(pass.vs);
        mapNormalGS::TNode* Ngs = Nvs->val.insert(pass.gs);
        mapNormalPS::TNode* Nps = Ngs->val.insert(pass.ps);
#else  //	USE_DX10
        mapNormalVS::TNode* Nvs = map.insert(pass.vs);
        mapNormalPS::TNode* Nps = Nvs->val.insert(pass.ps);
#endif //	USE_DX10
#else  // USE_RESOURCE_DEBUGGER
#if defined(USE_DX10) || defined(USE_DX11)
        mapNormalVS::TNode* Nvs = map.insert(&*pass.vs);
        mapNormalGS::TNode* Ngs = Nvs->val.insert(pass.gs->gs);
        mapNormalPS::TNode* Nps = Ngs->val.insert(pass.ps->ps);
#else  //	USE_DX10
        mapNormalVS::TNode* Nvs = map.insert(pass.vs->vs);
        mapNormalPS::TNode* Nps = Nvs->val.insert(pass.ps->ps);
#endif //	USE_DX10
#endif // USE_RESOURCE_DEBUGGER

#ifdef USE_DX11
#ifdef USE_RESOURCE_DEBUGGER
        Nps->val.hs = pass.hs;
        Nps->val.ds = pass.ds;
        mapNormalCS::TNode* Ncs = Nps->val.mapCS.insert(pass.constants._get());
#else
        Nps->val.hs = pass.hs->sh;
        Nps->val.ds = pass.ds->sh;
        mapNormalCS::TNode* Ncs = Nps->val.mapCS.insert(pass.constants._get());
#endif
#else
        mapNormalCS::TNode* Ncs = Nps->val.insert(pass.constants._get());
#endif
        mapNormalStates::TNode* Nstate = Ncs->val.insert(pass.state->state);
        mapNormalTextures::TNode* Ntex = Nstate->val.insert(pass.T._get());
        mapNormalItems& items = Ntex->val;
        _NormalItem item = { SSA, pVisual };
        items.push_back(item);

        // Need to sort for HZB efficient use
        if (SSA > Ntex->val.ssa) {
            Ntex->val.ssa = SSA;
            if (SSA > Nstate->val.ssa) {
                Nstate->val.ssa = SSA;
                if (SSA > Ncs->val.ssa) {
                    Ncs->val.ssa = SSA;
#ifdef USE_DX11
                    if (SSA > Nps->val.mapCS.ssa) {
                        Nps->val.mapCS.ssa = SSA;
#else
                    if (SSA > Nps->val.ssa) {
                        Nps->val.ssa = SSA;
#endif
//	if (SSA>Nvs->val.ssa)		{ Nvs->val.ssa = SSA;
//	} } } } }
#if defined(USE_DX10) || defined(USE_DX11)
                        if (SSA > Ngs->val.ssa) {
                            Ngs->val.ssa = SSA;
#endif //	USE_DX10
                            if (SSA > Nvs->val.ssa) {
                                Nvs->val.ssa = SSA;
#if defined(USE_DX10) || defined(USE_DX11)
                            }
                        }
                    }
                }
            }
        }
#else  //	USE_DX10
                        }
                    }
                }
            }
        }
#endif //	USE_DX10
    }

#if RENDER != R_R1
    if (val_recorder) {
        val_recorder->push_back(pVisual->vis.box);
    }
#endif
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-10: Crowd F-2 ( plan step 3c, the FPS with many NPC; "r__smap_ps_skip",
// xrRender_console.cpp ). A shadow map's search ( PHASE_SMAP ) without its second priority ( pmask[ 1 ] off: without
// "-tsh", and the rain's search ) takes no particle effect into its lists while no particle effect's shader
// has a shadow element ( SE_R2_SHADOW ) or heat haze element ( 4 ) of priority 0-1 ( r4_ps_smap_capable,
// ParticleEffect.cpp ): r_dsgraph_insert_dynamic rejects each one by the pass mask, after its marker, SSA and shader
// work. Such a search skips the particle effects and groups here, at their entry ( add_leafs_Dynamic, add_Dynamic,
// the group cases of add_leafs_Static and add_Static ), before the group lock and the walk of the group's parts: the
// same lists, the same picture. "r__smap_ps_skip 0" = the old way. "cpu_frame_stats 1": "skipped early" in the C-4
// line.
// Створено (Ivan Danko, 2026-12-10): Crowd F-2 ( крок 3в плану, FPS з багатьма NPC; "r__smap_ps_skip",
// xrRender_console.cpp ). Пошук карти тіні ( PHASE_SMAP ) без другого пріоритету ( pmask[ 1 ] вимкнено: без "-tsh",
// а також пошук дощу ) не бере жодного ефекту частинок у свої списки, поки жоден шейдер ефекту частинок не
// має елемента тіні ( SE_R2_SHADOW ) або елемента марева ( 4 ) з пріоритетом 0-1 ( r4_ps_smap_capable,
// ParticleEffect.cpp ): r_dsgraph_insert_dynamic відкидає кожен маскою проходів, після роботи з міткою, SSA і
// шейдером. Такий пошук пропускає ефекти й групи частинок тут, на їхньому вході ( add_leafs_Dynamic, add_Dynamic,
// гілки груп у add_leafs_Static і add_Static ), до замка групи й обходу її частин: ті самі списки, та сама
// картинка. "r__smap_ps_skip 0" = по-старому. "cpu_frame_stats 1": "skipped early" у рядку C-4.
extern int ps_r__smap_ps_skip; // xrRender_console.cpp
bool r4_ps_smap_capable_now(); // ParticleEffect.cpp
void r4_ps_smap_skipped();     // ParticleEffect.cpp ( C-4 )
// Written by Ivan Danko, 2026-12-11: step 2.3 part 2 ( "r__deferred_ps_skip", xrRender_console.cpp ) - the same skip
// for the deferred pass's search: PHASE_NORMAL without its second priority ( pmask[ 1 ] off ) takes no particle
// effect into its lists while no particle effect's shader has a normal element ( SE_R2_NORMAL_HQ, SE_R2_NORMAL_LQ ) or
// a heat haze element of priority 0-1 ( r4_ps_deferred_capable, ParticleEffect.cpp ): r_dsgraph_insert_dynamic
// rejects each one by the pass mask, after its marker, SSA and shader work. The same lists, the same picture.
// "r__deferred_ps_skip 0" = the old way. "cpu_frame_stats 1": "deferred search skipped early" in the step 2.3 line.
// Створено (Ivan Danko, 2026-12-11): крок 2.3, частина 2 ( "r__deferred_ps_skip", xrRender_console.cpp ) - той самий
// пропуск для пошуку проходу deferred: PHASE_NORMAL без другого пріоритету ( pmask[ 1 ] вимкнено ) не бере жодного
// ефекту частинок у свої списки, поки шейдер жодного ефекту частинок не має звичайного елемента ( SE_R2_NORMAL_HQ,
// SE_R2_NORMAL_LQ ) або елемента марева з пріоритетом 0-1 ( r4_ps_deferred_capable, ParticleEffect.cpp ):
// r_dsgraph_insert_dynamic відкидає кожен за маскою проходів, після роботи з маркером, SSA і шейдером. Ті самі
// списки, та сама картинка. "r__deferred_ps_skip 0" = по-старому. "cpu_frame_stats 1": "deferred search skipped
// early" у рядку кроку 2.3.
extern int ps_r__deferred_ps_skip;  // xrRender_console.cpp
bool r4_ps_deferred_capable_now(); // ParticleEffect.cpp
void r4_ps_deferred_skipped();     // ParticleEffect.cpp ( the step 2.3 ruler )

// true: this particle effect or group of a shadow map's search is skipped here ( counted for C-4 )
// Edited by Ivan Danko, 2026-12-11: step 2.3 part 2 - or of the deferred pass's search ( counted for the step 2.3
// ruler )
// Змінено (Ivan Danko, 2026-12-11): крок 2.3, частина 2 - або пошуку проходу deferred ( лічиться для лінійки
// кроку 2.3 )
static bool r4_smap_ps_skip() {
    const CRender& RI = RImplementation;
    if (RI.phase == CRender::PHASE_NORMAL) {
        if (!ps_r__deferred_ps_skip || RI.pmask[1] || r4_ps_deferred_capable_now())
            return false;
        r4_ps_deferred_skipped();
        return true;
    }
    if (RI.phase != CRender::PHASE_SMAP || !ps_r__smap_ps_skip || RI.pmask[1] || r4_ps_smap_capable_now())
        return false;
    r4_ps_smap_skipped();
    return true;
}
#endif

////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
void CRender::add_leafs_Dynamic(dxRender_Visual* pVisual) {
    if (0 == pVisual)
        return;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-10: Crowd F-2 - a particle effect or group of a shadow map's search is skipped
    // here when it cannot reach the lists ( r4_smap_ps_skip above; add_Visual, a group's parts )
    // Змінено (Ivan Danko, 2026-12-10): Crowd F-2 - ефект або група частинок пошуку карти тіні пропускається тут,
    // коли не може потрапити до списків ( r4_smap_ps_skip вище; add_Visual, частини групи )
    if ((pVisual->Type == MT_PARTICLE_EFFECT || pVisual->Type == MT_PARTICLE_GROUP) && r4_smap_ps_skip())
        return;
#endif

    // Visual is 100% visible - simply add it
    xr_vector<dxRender_Visual*>::iterator I, E; // it may be useful for 'hierrarhy' visual

    switch (pVisual->Type) {
    case MT_PARTICLE_GROUP: {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
#if RENDER == R_R4
        // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4d - the render
        // list takes the group lock while it walks the parts of the group ( donor r__dsgraph_build.cpp add_Dynamic ).
        // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4г плану FPS - список
        // рендеру бере замок групи, поки обходить її частини ( add_Dynamic з r__dsgraph_build.cpp донора ).
        std::lock_guard<std::recursive_mutex> onframe_guard(pG->onframe_lock);
#endif
        for (auto i_it = pG->items.begin(); i_it != pG->items.end(); i_it++) {
            PS::CParticleGroup::SItem& I = *i_it;
            if (I._effect)
                add_leafs_Dynamic(I._effect);
            for (xr_vector<dxRender_Visual*>::iterator pit = I._children_related.begin();
                 pit != I._children_related.end(); pit++)
                add_leafs_Dynamic(*pit);
            for (xr_vector<dxRender_Visual*>::iterator pit = I._children_free.begin();
                 pit != I._children_free.end(); pit++)
                add_leafs_Dynamic(*pit);
        }
    }
        return;
    case MT_HIERRARHY: {
        // Add all children, doesn't perform any tests
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        I = pV->children.begin();
        E = pV->children.end();
        for (; I != E; I++)
            add_leafs_Dynamic(*I);
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        BOOL _use_lod = FALSE;
        if (pV->m_lod) {
            Fvector Tpos;
            float D;
            val_pTransform->transform_tiny(Tpos, pV->vis.sphere.P);
            float ssa = CalcSSA(
                D, Tpos, pV->vis.sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod) {
            add_leafs_Dynamic(pV->m_lod);
        } else {
#if RENDER == R_R4
            // Written by Ivan Danko, 2026-12-09: ruler 2-4 - the time of this call while a search's split window is open
            // ( r4_frame_parts.h; "cpu_frame_stats 1" only )
            // Створено (Ivan Danko, 2026-12-09): замір 2-4 - час цього виклику, поки вікно поділу пошуку відкрите
            // ( r4_frame_parts.h; лише "cpu_frame_stats 1" )
            {
                const r4_vis_bones_timer r4_bones_timer;
                pV->CalculateBones(TRUE);
            }
#else
            pV->CalculateBones(TRUE);
#endif
            pV->CalculateWallmarks(); //. bug?
#if RENDER == R_R4
            // Written by Ivan Danko, 2026-12-09: culling stage 4, ruler 4-0 - the child visuals below are tested with this
            // skeleton's own sphere ( r4_caster_cut.h; only while a lamp's search counts )
            // Створено (Ivan Danko, 2026-12-09): етап 4 відсікання, замір 4-0 - дочірні візуали нижче перевіряються з власною
            // сферою цього скелета ( r4_caster_cut.h; лише поки пошук лампи рахує )
            const r4_caster_parent_scope r4_caster_skel(pV);
#endif
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++)
                add_leafs_Dynamic(*I);
        }
    }
        return;
    default: {
        // General type of visual
        // Calculate distance to it's center
        Fvector Tpos;
        val_pTransform->transform_tiny(Tpos, pVisual->vis.sphere.P);
        r_dsgraph_insert_dynamic(pVisual, Tpos);
    }
        return;
    }
}

void CRender::add_leafs_Static(dxRender_Visual* pVisual) {
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - the transparent pass skips a branch without a
    // mesh it draws ( r4_tp_walk above, "r__transparent_static" )
    // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - прохід прозорого пропускає гілку без сітки, яку
    // він малює ( r4_tp_walk вище, "r__transparent_static" )
    const r4_tp_walk tp_walk(pVisual);
    if (tp_walk.skip)
        return;
#endif
    if (!HOM.visible(pVisual->vis))
        return;

    // Visual is 100% visible - simply add it
    xr_vector<dxRender_Visual*>::iterator I, E; // it may be usefull for 'hierrarhy' visuals

    switch (pVisual->Type) {
    case MT_PARTICLE_GROUP: {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-12-10: Crowd F-2 - the same skip before the group lock ( r4_smap_ps_skip
        // above; a group of the static tree, its occlusion test above done as before )
        // Змінено (Ivan Danko, 2026-12-10): Crowd F-2 - той самий пропуск до замка групи ( r4_smap_ps_skip
        // вище; група статичного дерева, її перевірка затуляння вище - як раніше )
        if (r4_smap_ps_skip())
            return;
#endif
#if RENDER == R_R4
        // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4d - the render
        // list takes the group lock while it walks the parts of the group ( donor r__dsgraph_build.cpp add_Dynamic ).
        // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4г плану FPS - список
        // рендеру бере замок групи, поки обходить її частини ( add_Dynamic з r__dsgraph_build.cpp донора ).
        std::lock_guard<std::recursive_mutex> onframe_guard(pG->onframe_lock);
#endif
        for (auto i_it = pG->items.begin(); i_it != pG->items.end(); i_it++) {
            PS::CParticleGroup::SItem& I = *i_it;
            if (I._effect)
                add_leafs_Dynamic(I._effect);
            for (xr_vector<dxRender_Visual*>::iterator pit = I._children_related.begin();
                 pit != I._children_related.end(); pit++)
                add_leafs_Dynamic(*pit);
            for (xr_vector<dxRender_Visual*>::iterator pit = I._children_free.begin();
                 pit != I._children_free.end(); pit++)
                add_leafs_Dynamic(*pit);
        }
    }
        return;
    case MT_HIERRARHY: {
        // Add all children, doesn't perform any tests
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        I = pV->children.begin();
        E = pV->children.end();
        for (; I != E; I++)
            add_leafs_Static(*I);
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        pV->CalculateBones(TRUE);
        I = pV->children.begin();
        E = pV->children.end();
        for (; I != E; I++)
            add_leafs_Static(*I);
    }
        return;
    case MT_LOD: {
        FLOD* pV = (FLOD*)pVisual;
        float D;
        float ssa = CalcSSA(D, pV->vis.sphere.P, pV);
        ssa *= pV->lod_factor;
        if (ssa < r_ssaLOD_A) {
            if (ssa < r_ssaDISCARD)
                return;
            mapLOD_Node* N = mapLOD.insertInAnyWay(D);
            N->val.ssa = ssa;
            N->val.pVisual = pVisual;
        }
#if RENDER != R_R1
        if (ssa > r_ssaLOD_B || phase == PHASE_SMAP)
#else
        if (ssa > r_ssaLOD_B)
#endif
        {
            // Add all children, doesn't perform any tests
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++)
                add_leafs_Static(*I);
        }
    }
        return;
    case MT_TREE_PM:
    case MT_TREE_ST: {
        // General type of visual
        r_dsgraph_insert_static(pVisual);
    }
        return;
    default: {
        // General type of visual
        r_dsgraph_insert_static(pVisual);
    }
        return;
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
BOOL CRender::add_Dynamic(dxRender_Visual* pVisual, u32 planes) {
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-10: Crowd F-2 - the same skip for a part of a partly seen group
    // ( r4_smap_ps_skip above; the callers do not read the result )
    // Змінено (Ivan Danko, 2026-12-10): Crowd F-2 - той самий пропуск для частини частково видимої групи
    // ( r4_smap_ps_skip вище; викликачі не читають результат )
    if ((pVisual->Type == MT_PARTICLE_EFFECT || pVisual->Type == MT_PARTICLE_GROUP) && r4_smap_ps_skip())
        return TRUE;
#endif
    // Check frustum visibility and calculate distance to visual's center
    Fvector Tpos; // transformed position
    EFC_Visible VIS;

    val_pTransform->transform_tiny(Tpos, pVisual->vis.sphere.P);
    VIS = View->testSphere(Tpos, pVisual->vis.sphere.R, planes);
    if (fcvNone == VIS)
        return FALSE;

    // If we get here visual is visible or partially visible
    xr_vector<dxRender_Visual*>::iterator I, E; // it may be usefull for 'hierrarhy' visuals

    switch (pVisual->Type) {
    case MT_PARTICLE_GROUP: {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
#if RENDER == R_R4
        // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4d - the render
        // list takes the group lock while it walks the parts of the group ( donor r__dsgraph_build.cpp add_Dynamic ).
        // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4г плану FPS - список
        // рендеру бере замок групи, поки обходить її частини ( add_Dynamic з r__dsgraph_build.cpp донора ).
        std::lock_guard<std::recursive_mutex> onframe_guard(pG->onframe_lock);
#endif
        for (auto i_it = pG->items.begin(); i_it != pG->items.end(); i_it++) {
            PS::CParticleGroup::SItem& I = *i_it;
            if (fcvPartial == VIS) {
                if (I._effect)
                    add_Dynamic(I._effect, planes);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_related.begin();
                     pit != I._children_related.end(); pit++)
                    add_Dynamic(*pit, planes);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_free.begin();
                     pit != I._children_free.end(); pit++)
                    add_Dynamic(*pit, planes);
            } else {
                if (I._effect)
                    add_leafs_Dynamic(I._effect);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_related.begin();
                     pit != I._children_related.end(); pit++)
                    add_leafs_Dynamic(*pit);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_free.begin();
                     pit != I._children_free.end(); pit++)
                    add_leafs_Dynamic(*pit);
            }
        }
    } break;
    case MT_HIERRARHY: {
        // Add all children
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        I = pV->children.begin();
        E = pV->children.end();
        if (fcvPartial == VIS) {
            for (; I != E; I++)
                add_Dynamic(*I, planes);
        } else {
            for (; I != E; I++)
                add_leafs_Dynamic(*I);
        }
    } break;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        BOOL _use_lod = FALSE;
        if (pV->m_lod) {
            Fvector Tpos;
            float D;
            val_pTransform->transform_tiny(Tpos, pV->vis.sphere.P);
            float ssa = CalcSSA(
                D, Tpos, pV->vis.sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod) {
            add_leafs_Dynamic(pV->m_lod);
        } else {
            pV->CalculateBones(TRUE);
            pV->CalculateWallmarks(); //. bug?
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++)
                add_leafs_Dynamic(*I);
        }
        /*
        I = pV->children.begin		();
        E = pV->children.end		();
        if (fcvPartial==VIS) {
                for (; I!=E; I++)	add_Dynamic			(*I,planes);
        } else {
                for (; I!=E; I++)	add_leafs_Dynamic	(*I);
        }
        */
    } break;
    default: {
        // General type of visual
        r_dsgraph_insert_dynamic(pVisual, Tpos);
    } break;
    }
    return TRUE;
}

void CRender::add_Static(dxRender_Visual* pVisual, u32 planes) {
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-06: the culling system, stage 1 - the transparent pass skips a branch without a
    // mesh it draws ( r4_tp_walk above, "r__transparent_static" )
    // Змінено (Ivan Danko, 2026-12-06): система відсікання, етап 1 - прохід прозорого пропускає гілку без сітки, яку
    // він малює ( r4_tp_walk вище, "r__transparent_static" )
    const r4_tp_walk tp_walk(pVisual);
    if (tp_walk.skip)
        return;
#endif
    // Check frustum visibility and calculate distance to visual's center
    EFC_Visible VIS;
    vis_data& vis = pVisual->vis;
    VIS = View->testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
    if (fcvNone == VIS)
        return;

    if (!HOM.visible(vis))
        return;

    // If we get here visual is visible or partially visible
    xr_vector<dxRender_Visual*>::iterator I, E; // it may be usefull for 'hierrarhy' visuals

    switch (pVisual->Type) {
    case MT_PARTICLE_GROUP: {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-12-10: Crowd F-2 - the same skip before the group lock ( r4_smap_ps_skip
        // above; a group of the static tree, its frustum and occlusion tests above done as before )
        // Змінено (Ivan Danko, 2026-12-10): Crowd F-2 - той самий пропуск до замка групи ( r4_smap_ps_skip
        // вище; група статичного дерева, її перевірки піраміди й затуляння вище - як раніше )
        if (r4_smap_ps_skip())
            return;
#endif
#if RENDER == R_R4
        // Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4d - the render
        // list takes the group lock while it walks the parts of the group ( donor r__dsgraph_build.cpp add_Dynamic ).
        // Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4г плану FPS - список
        // рендеру бере замок групи, поки обходить її частини ( add_Dynamic з r__dsgraph_build.cpp донора ).
        std::lock_guard<std::recursive_mutex> onframe_guard(pG->onframe_lock);
#endif
        for (auto i_it = pG->items.begin(); i_it != pG->items.end(); i_it++) {
            PS::CParticleGroup::SItem& I = *i_it;
            if (fcvPartial == VIS) {
                if (I._effect)
                    add_Dynamic(I._effect, planes);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_related.begin();
                     pit != I._children_related.end(); pit++)
                    add_Dynamic(*pit, planes);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_free.begin();
                     pit != I._children_free.end(); pit++)
                    add_Dynamic(*pit, planes);
            } else {
                if (I._effect)
                    add_leafs_Dynamic(I._effect);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_related.begin();
                     pit != I._children_related.end(); pit++)
                    add_leafs_Dynamic(*pit);
                for (xr_vector<dxRender_Visual*>::iterator pit = I._children_free.begin();
                     pit != I._children_free.end(); pit++)
                    add_leafs_Dynamic(*pit);
            }
        }
    } break;
    case MT_HIERRARHY: {
        // Add all children
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        I = pV->children.begin();
        E = pV->children.end();
        if (fcvPartial == VIS) {
            for (; I != E; I++)
                add_Static(*I, planes);
        } else {
            for (; I != E; I++)
                add_leafs_Static(*I);
        }
    } break;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        pV->CalculateBones(TRUE);
        I = pV->children.begin();
        E = pV->children.end();
        if (fcvPartial == VIS) {
            for (; I != E; I++)
                add_Static(*I, planes);
        } else {
            for (; I != E; I++)
                add_leafs_Static(*I);
        }
    } break;
    case MT_LOD: {
        FLOD* pV = (FLOD*)pVisual;
        float D;
        float ssa = CalcSSA(D, pV->vis.sphere.P, pV);
        ssa *= pV->lod_factor;
        if (ssa < r_ssaLOD_A) {
            if (ssa < r_ssaDISCARD)
                return;
            mapLOD_Node* N = mapLOD.insertInAnyWay(D);
            N->val.ssa = ssa;
            N->val.pVisual = pVisual;
        }
#if RENDER != R_R1
        if (ssa > r_ssaLOD_B || phase == PHASE_SMAP)
#else
        if (ssa > r_ssaLOD_B)
#endif
        {
            // Add all children, perform tests
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++)
                add_leafs_Static(*I);
        }
    } break;
    case MT_TREE_ST:
    case MT_TREE_PM: {
        // General type of visual
        r_dsgraph_insert_static(pVisual);
    }
        return;
    default: {
        // General type of visual
        r_dsgraph_insert_static(pVisual);
    } break;
    }
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( "r__one_search", xrRenderPC_R4\r4.h ). The
// walk of add_Static / add_leafs_Static above for a task worker: the same tests in the same order ( the frustum
// test with the given frustum, not View; the occlusion test CHOM::visible_worker ), but what the old walk would do
// is written down ( r4_os_act ), and r4_os_replay does it later on the main thread, in the same order. A skeleton or
// a particle group is written down untested: the main thread runs add_Static / add_leafs_Static for it ( its
// tests, its lock, CalculateBones ). split >= 0 ( the main thread ): at that level the children that are
// hierarchies become units for the workers; -1 ( a worker ): no units.
// Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( "r__one_search", xrRenderPC_R4\r4.h ).
// Обхід add_Static / add_leafs_Static вище для робочого потоку: ті самі перевірки в тому самому порядку
// ( перевірка фрустума з даним фрустумом, не View; перевірка затулення CHOM::visible_worker ), але те, що зробив
// би старий обхід, записується ( r4_os_act ), а r4_os_replay робить це пізніше в головному потоці, у тому самому
// порядку. Скелет або група частинок записується без перевірок: головний потік запускає для нього add_Static /
// add_leafs_Static ( його перевірки, його блокування, CalculateBones ). split >= 0 ( головний потік ): на цьому
// рівні діти-ієрархії стають частинами для робочих потоків; -1 ( робочий потік ): без частин.
void CRender::r4_os_unit_add(dxRender_Visual* V, u32 planes, CFrustum* f, bool lens, bool leafs,
                             xr_vector<r4_os_act>& out) {
    if (r4_os_count == r4_os_units.size())
        r4_os_units.emplace_back();
    r4_os_unit& u = r4_os_units[r4_os_count];
    u.v = V;
    u.f = f;
    u.planes = planes;
    u.leafs = leafs;
    u.lens = lens;
    u.acts.clear();
    out.push_back(r4_os_act{nullptr, 0.f, 0.f, R4OS_UNIT, r4_os_count++});
}

void CRender::r4_os_walk(dxRender_Visual* V, u32 planes, CFrustum* f, bool lens, xr_vector<r4_os_act>& out,
                         int split) {
    switch (V->Type) {
    case MT_PARTICLE_GROUP:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_MAIN_STATIC, planes});
        return;
    }
    vis_data& vis = V->vis;
    const EFC_Visible VIS = f->testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
    if (fcvNone == VIS)
        return;
    if (!HOM.visible_worker(vis, lens))
        return;
    const int next = split > 0 ? split - 1 : split;
    switch (V->Type) {
    case MT_HIERRARHY:
        for (dxRender_Visual* child : ((FHierrarhyVisual*)V)->children) {
            if (split == 0 && child->Type == MT_HIERRARHY)
                r4_os_unit_add(child, planes, f, lens, fcvPartial != VIS, out);
            else if (fcvPartial == VIS)
                r4_os_walk(child, planes, f, lens, out, next);
            else
                r4_os_walk_leafs(child, lens, out, next);
        }
        break;
    case MT_LOD: {
        FLOD* pV = (FLOD*)V;
        float D;
        float ssa = CalcSSA(D, pV->vis.sphere.P, pV);
        ssa *= pV->lod_factor;
        if (ssa < r_ssaLOD_A) {
            if (ssa < r_ssaDISCARD)
                return;
            out.push_back(r4_os_act{V, D, ssa, R4OS_LOD, 0});
        }
        if (ssa > r_ssaLOD_B || phase == PHASE_SMAP)
            for (dxRender_Visual* child : pV->children)
                r4_os_walk_leafs(child, lens, out, next);
    } break;
    default: // MT_TREE_ST, MT_TREE_PM and the other meshes: r_dsgraph_insert_static
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_LEAF, 0});
        break;
    }
}

void CRender::r4_os_walk_leafs(dxRender_Visual* V, bool lens, xr_vector<r4_os_act>& out, int split) {
    switch (V->Type) {
    case MT_PARTICLE_GROUP:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_MAIN_LEAFS, 0});
        return;
    }
    if (!HOM.visible_worker(V->vis, lens))
        return;
    const int next = split > 0 ? split - 1 : split;
    switch (V->Type) {
    case MT_HIERRARHY:
        for (dxRender_Visual* child : ((FHierrarhyVisual*)V)->children) {
            if (split == 0 && child->Type == MT_HIERRARHY)
                r4_os_unit_add(child, 0, nullptr, lens, true, out);
            else
                r4_os_walk_leafs(child, lens, out, next);
        }
        break;
    case MT_LOD: {
        FLOD* pV = (FLOD*)V;
        float D;
        float ssa = CalcSSA(D, pV->vis.sphere.P, pV);
        ssa *= pV->lod_factor;
        if (ssa < r_ssaLOD_A) {
            if (ssa < r_ssaDISCARD)
                return;
            out.push_back(r4_os_act{V, D, ssa, R4OS_LOD, 0});
        }
        if (ssa > r_ssaLOD_B || phase == PHASE_SMAP)
            for (dxRender_Visual* child : pV->children)
                r4_os_walk_leafs(child, lens, out, next);
    } break;
    default: // MT_TREE_ST, MT_TREE_PM and the other meshes: r_dsgraph_insert_static
        out.push_back(r4_os_act{V, 0.f, 0.f, R4OS_LEAF, 0});
        break;
    }
}

void CRender::r4_os_replay(const xr_vector<r4_os_act>& acts) {
    for (const r4_os_act& a : acts) {
        switch (a.kind) {
        case R4OS_LEAF:
            r_dsgraph_insert_static((dxRender_Visual*)a.p);
            break;
        case R4OS_LOD: {
            mapLOD_Node* N = mapLOD.insertInAnyWay(a.D);
            N->val.ssa = a.ssa;
            N->val.pVisual = (dxRender_Visual*)a.p;
        } break;
        case R4OS_MAIN_STATIC:
            add_Static((dxRender_Visual*)a.p, a.n);
            break;
        case R4OS_MAIN_LEAFS:
            add_leafs_Static((dxRender_Visual*)a.p);
            break;
        case R4OS_UNIT:
            r4_os_replay(r4_os_units[a.n].acts);
            break;
        case R4OS_FRUSTUM:
            set_Frustum((CFrustum*)a.p);
            break;
        case R4OS_OLD: // a sector with 2+ frusta, the old way ( set_Frustum + add_Geometry in render_main )
            add_Geometry((dxRender_Visual*)a.p);
            break;
        }
    }
}
#endif
