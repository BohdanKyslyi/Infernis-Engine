#include "StdAfx.h"
#include "xrEngine/_d3d_extensions.h"
#include "xrEngine/xrLevel.h"
#include "xrEngine/igame_persistent.h"
#include "xrEngine/environment.h"
#include "xrLC_Light/R_light.h"
#include "light_db.h"
#if RENDER == R_R4
#include <algorithm>
// Written by Ivan Danko, 2026-12-11: the shot shadow cut - its switches ( xrRender_console.cpp ) and its counters for
// the log line "* Shot shadows" ( r2_R_lights.cpp r4_lamp_kind_print; the main view only )
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - його перемикачі ( xrRender_console.cpp ) і лічильники
// для рядка журналу "* Shot shadows" ( r2_R_lights.cpp r4_lamp_kind_print; лише основний вигляд )
extern int ps_r__shot_shadow_cut;
extern int ps_r__shot_shadow_near;
u32 r4_shot_seen = 0; // shadowed weapon shot lights met / світла пострілів з тінню
u32 r4_shot_kept = 0; // of them: kept the shadow / з них: тінь лишилась
u32 r4_shot_lost = 0; // of them: drawn without the shadow / з них: без тіні
// Written by Ivan Danko, 2026-12-11: fixes 1 + 2 ( review ) / виправлення 1 + 2 ( перевірка )
u32 r4_shot_faded = 0; // of the cut: faded out, not drawn / зі зрізаних: згаслі, не малюються
u32 r4_shot_late = 0;  // added after the lamps, as before / додані після ламп, як раніше
#endif

void CLight_DB::Load(IReader* fs) {
    sun_original = nullptr;
    sun_adapted = nullptr;

    // МАКСИМАЛЬНА БЕЗПЕКА: if-init захищає від вильотів на битих рівнях
    if (IReader* F = fs->open_chunk(fsL_LIGHT_DYNAMIC)) {
        const u32 size = F->length();
        const u32 element = sizeof(Flight) + 4;
        const u32 count = size / element;
        VERIFY(count * element == size);
        
        v_static.reserve(count);
        
        for (u32 i = 0; i < count; ++i) {
            Flight Ldata;
            auto* L = Create();
            L->flags.bStatic = true;
            L->set_type(IRender_Light::POINT);

#if RENDER == R_R1
            L->set_shadow(false);
#else
            L->set_shadow(true);
#endif
            u32 controller = 0;
            F->r(&controller, 4);
            F->r(&Ldata, sizeof(Flight));
            
            if (Ldata.type == D3DLIGHT_DIRECTIONAL) {
                // Швидка агрегатна ініціалізація C++11
                Fvector tmp_R{ 1.f, 0.f, 0.f };

                // directional (base)
                sun_original = L;
                L->set_type(IRender_Light::DIRECT);
                L->set_shadow(true);
                L->set_rotation(Ldata.direction, tmp_R);

                // copy to env-sun
                sun_adapted = L = Create();
                L->flags.bStatic = true;
                L->set_type(IRender_Light::DIRECT);
                L->set_shadow(true);
                L->set_rotation(Ldata.direction, tmp_R);
            } else {
                Fvector tmp_D{ 0.f, 0.f, -1.f }; 
                Fvector tmp_R{ 1.f, 0.f, 0.f };  

                // point
                v_static.push_back(L);
                L->set_position(Ldata.position);
                L->set_rotation(tmp_D, tmp_R);
                L->set_range(Ldata.range);
                L->set_color(Ldata.diffuse);
                L->set_active(true);
            }
        }
        F->close();
    }
    R_ASSERT2(sun_original && sun_adapted, "Where is sun?");
}

#if RENDER != R_R1
void CLight_DB::LoadHemi() {
    string_path fn_game;
    if (FS.exist(fn_game, "$level$", "build.lights")) {
        if (IReader* F = FS.r_open(fn_game)) {
            if (IReader* chunk = F->open_chunk(1)) { // Hemispheric light chunk
                const u32 size = chunk->length();
                const u32 element = sizeof(R_Light);
                const u32 count = size / element;
                VERIFY(count * element == size);
                
                v_hemi.reserve(count);
                
                for (u32 i = 0; i < count; ++i) {
                    R_Light Ldata;
                    chunk->r(&Ldata, sizeof(R_Light));

                    if (Ldata.type == D3DLIGHT_POINT) {
                        auto* L = Create();
                        L->flags.bStatic = true;
                        L->set_type(IRender_Light::POINT);

                        Fvector tmp_D{ 0.f, 0.f, -1.f };
                        Fvector tmp_R{ 1.f, 0.f, 0.f };

                        v_hemi.push_back(L);
                        L->set_position(Ldata.position);
                        L->set_rotation(tmp_D, tmp_R);
                        L->set_range(Ldata.range);
                        L->set_color(Ldata.diffuse.x, Ldata.diffuse.y, Ldata.diffuse.z);
                        L->set_active(true);
                        L->set_attenuation_params(Ldata.attenuation0, Ldata.attenuation1, Ldata.attenuation2, Ldata.falloff);
                        L->spatial.type = STYPE_LIGHTSOURCEHEMI;
                    }
                }
                chunk->close();
            }
            FS.r_close(F);
        }
    }
}
#endif

void CLight_DB::Unload() {
    v_static.clear();
    v_hemi.clear();
    sun_original.destroy();
    sun_adapted.destroy();
}

light* CLight_DB::Create() {
    auto* L = xr_new<light>();
    L->flags.bStatic = false;
    L->flags.bActive = false;
    L->flags.bShadow = true;
    return L;
}

#if RENDER == R_R1
void CLight_DB::add_light(light* L) {
    if (Device.dwFrame == L->frame_render) return;
    L->frame_render = Device.dwFrame;
    
    if (L->flags.bStatic) return; 
    
    if (ps_r1_flags.test(R1FLAG_DLIGHTS))
        RImplementation.L_Dynamic->add(L);
}
#endif

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
void CLight_DB::add_light(light* L) {
    // Track the source light, including shadowed points exported as six faces.
    u32& frame_render = Device.scopeLensPass ? L->frame_scope_render : L->frame_render;
    if (Device.dwFrame == frame_render) return;
    frame_render = Device.dwFrame;
    
    if (RImplementation.o.noshadows)
        L->flags.bShadow = FALSE;
        
    if (L->flags.bStatic && !ps_r2_ls_flags.test(R2FLAG_R1LIGHTS))
        return;
        
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut ( "r__shot_shadow_cut" 1 ) - a shadowed weapon shot light
    // of the main view waits for shot_cut_end ( r4_R_render.cpp, before the lamps' tests ): only the nearest ones
    // keep the shadow. The 3D scope lens view keeps them all, as before.
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - світло пострілу з тінню в основному вигляді чекає на
    // shot_cut_end ( r4_R_render.cpp, перед перевірками ламп ): тінь лишається лише найближчим. Вигляд 3D-прицілу
    // лишає їх усі, як раніше.
    if (L->r4_shot && L->flags.bShadow && !Device.scopeLensPass &&
        (L->flags.type == IRender_Light::POINT || L->flags.type == IRender_Light::SPOT)) {
        // Edited by Ivan Danko, 2026-12-11: fix 2 ( review ) - after shot_cut_end of this pass ( the transparent
        // pass's walk finds a flash switched on during the deferred walk ) the light goes the old way: it is not
        // drawn in this frame, as before
        // Змінено (Ivan Danko, 2026-12-11): виправлення 2 ( перевірка ) - після shot_cut_end цього проходу ( обхід
        // прозорого проходу знаходить спалах, увімкнений під час відкладеного обходу ) світло йде старим шляхом: у
        // цьому кадрі воно не малюється, як і раніше
        if (v_shot_closed) {
            ++r4_shot_late;
        } else {
            ++r4_shot_seen;
            if (ps_r__shot_shadow_cut) {
                v_shot.push_back(L);
                return;
            }
        }
    }
#endif
    L->export_(package);
}
#endif

void CLight_DB::Update() {
    // set sun params
    if (sun_original && sun_adapted) {
        auto* _sun_original = static_cast<light*>(sun_original._get());
        auto* _sun_adapted = static_cast<light*>(sun_adapted._get());
        CEnvDescriptor& E = *g_pGamePersistent->Environment().CurrentEnv;
        
        VERIFY(xr::valid(E.sun_dir));
        VERIFY2(E.sun_dir.y < 0.f, "Invalid sun direction settings in environment-config");

        Fvector OD, OP, AD, AP;
        OD.set(E.sun_dir).normalize();
        OP.mad(Device.vCameraPosition, OD, -500.f);
        
        AD.set(0.f, -0.75f, 0.f).add(E.sun_dir);

        // fix for rare upward sun directions
        int counter = 0;
        while (AD.magnitude() < 0.001f && counter < 10) {
            AD.add(E.sun_dir);
            counter++;
        }
        AD.normalize();
        AP.mad(Device.vCameraPosition, AD, -500.f);
        
        sun_original->set_rotation(OD, _sun_original->right);
        sun_original->set_position(OP);
        sun_original->set_color(E.sun_color.x, E.sun_color.y, E.sun_color.z);
        sun_original->set_range(600.f);
        
        sun_adapted->set_rotation(AD, _sun_adapted->right);
        sun_adapted->set_position(AP);
        sun_adapted->set_color(
            E.sun_color.x * ps_r2_sun_lumscale,
            E.sun_color.y * ps_r2_sun_lumscale,
            E.sun_color.z * ps_r2_sun_lumscale
        );
        sun_adapted->set_range(600.f);

        if (!::Render->is_sun_static()) {
            sun_adapted->set_rotation(OD, _sun_original->right);
            sun_adapted->set_position(OP);
        }
    }

    // Clear selection
    package.clear();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut - a new pass begins: a shadow still taken away ( a frame
    // that did not reach the lamps ) comes back, the waiting list is emptied
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - починається новий прохід: ще забрана тінь ( кадр, що
    // не дійшов до ламп ) повертається, список очікування порожніє
    shot_cut_restore();
    v_shot.clear();
    v_shot_closed = false; // fix 2: a new pass / виправлення 2: новий прохід
#endif
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-11: the shot shadow cut ( his "Да, делай" 2026-12-11 ~18:20; run 65: in the 40-NPC
// fight the lamps cost up to 9.9 ms CPU + 14.8 ms GPU a frame ). Called once a pass before the package is read
// ( r4_R_render.cpp ): the shadowed weapon shot lights of the main view, nearest to the camera first;
// "r__shot_shadow_near" of them keep the shadow, the others are exported as lights without a shadow for this frame
// ( no faces of a point light: no shadow maps, no volumetric light ). A light that kept the shadow in the last frame
// ranks as if 20 % nearer: two flashes at about the same distance do not swap the shadow every frame.
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів. Раз на прохід перед читанням пакета: світла пострілів з
// тінню в основному вигляді, найближчі до камери першими; "r__shot_shadow_near" з них лишають тінь, інші йдуть як
// світла без тіні на цей кадр ( без граней, карт тіней і об'ємного світла ). Світло, що мало тінь минулого кадру,
// стоїть як на 20 % ближче: два спалахи на схожій відстані не міняються тінню кожен кадр.
void CLight_DB::shot_cut_end() {
    v_shot_closed = true; // fix 2: later shot lights of this pass go the old way / виправлення 2
    if (v_shot.empty())
        return;
    static xr_vector<std::pair<float, light*>> rank;
    rank.clear();
    const Fvector& eye = Device.vCameraPosition;
    for (light* L : v_shot) {
        if (!L)
            continue;
        float d = eye.distance_to_sqr(L->position);
        if (L->r4_shot_keep_frame + 1 == Device.dwFrame)
            d *= 0.64f;
        // Edited by Ivan Danko, 2026-12-11: fix 3 - a flash whose range no longer passes the shadow map's near plane
        // ( r2_R_lights.cpp r4_lamp_no_reach: its shadow would be dropped ), or one the walk's test would now drop
        // ( get_LOD, r4_R_render.cpp ): the weapon set its last-frame range after the test. It takes no shadow
        // place: ranked last, it is cut or faded out, and the next flash keeps the shadow.
        // Змінено (Ivan Danko, 2026-12-11): виправлення 3 - спалах, чий радіус уже не сягає ближньої площини карти
        // тіні, або який перевірка обходу тепер прибрала б: зброя поставила радіус останнього кадру після
        // перевірки. Він не займає місця з тінню: стоїть останнім, його зрізано або він згас, тінь має наступний.
        if (L->range + EPS_S <= SMAP_near_plane || L->get_LOD() <= EPS_L)
            d = flt_max;
        rank.emplace_back(d, L);
    }
    std::sort(rank.begin(), rank.end(),
              [](const std::pair<float, light*>& a, const std::pair<float, light*>& b) { return a.first < b.first; });
    const size_t keep = size_t(std::max(ps_r__shot_shadow_near, 0));
    for (size_t i = 0; i < rank.size(); ++i) {
        light* L = rank[i].second;
        if (i < keep) {
            L->r4_shot_keep_frame = Device.dwFrame;
            ++r4_shot_kept;
        } else {
            // Edited by Ivan Danko, 2026-12-11: fix 1 ( review ) - the fade the shadowed light had ( light.h
            // r4_shot_lod ), taken while it still has the shadow; a light faded below EPS_L ( the limit of the walk's
            // gate, r4_R_render.cpp render_main ) is not drawn: its faces gave almost no light before
            // Змінено (Ivan Danko, 2026-12-11): виправлення 1 ( перевірка ) - згасання, яке мало світло з тінню
            // ( light.h r4_shot_lod ), взяте, поки тінь ще є; світло, що згасло нижче EPS_L ( межа обходу,
            // r4_R_render.cpp render_main ), не малюється: його грані раніше майже не світили
            L->r4_shot_lod = L->flags.type == IRender_Light::POINT ? L->r4_shot_face_lod() : L->get_LOD();
            L->flags.bShadow = FALSE;
            L->r4_shot_cut = true;
            v_shot_cut.push_back(L);
            ++r4_shot_lost;
            if (L->r4_shot_lod <= EPS_L) {
                ++r4_shot_faded;
                continue;
            }
        }
        L->export_(package);
    }
    v_shot.clear();
}

// Written by Ivan Danko, 2026-12-11: the shot shadow cut - after the lamps are drawn ( r4_R_render.cpp ) and at the
// start of a pass ( Update ): the lights cut in this frame cast their shadow again ( a game call of set_shadow in
// between wins: it clears r4_shot_cut, light.h )
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - після малювання ламп і на початку проходу: світла,
// зрізані в цьому кадрі, знову мають тінь ( виклик гри set_shadow між ними важить більше: він скидає r4_shot_cut )
void CLight_DB::shot_cut_restore() {
    for (light* L : v_shot_cut) {
        if (L && L->r4_shot_cut) {
            L->flags.bShadow = TRUE;
            L->r4_shot_cut = false;
        }
    }
    v_shot_cut.clear();
}

// Written by Ivan Danko, 2026-12-11: the shot shadow cut - a destroyed light leaves both lists ( light.cpp )
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - знищене світло виходить з обох списків ( light.cpp )
void CLight_DB::shot_cut_forget(light* L) {
    for (light*& l : v_shot)
        if (l == L)
            l = nullptr;
    for (light*& l : v_shot_cut)
        if (l == L)
            l = nullptr;
}
#endif