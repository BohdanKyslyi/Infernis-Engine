#include "StdAfx.h"
#include "light.h"
#if RENDER == R_R4
#include "xrEngine/ssfx_console_vars.h"
#endif
#include <algorithm> // Для std::clamp та std::max

static const float SQRT2 = 1.4142135623730950488016887242097f;
static const float RSQRTDIV2 = 0.70710678118654752440084436210485f;

light::light() : ISpatial(g_SpatialSpace) {
    spatial.type = STYPE_LIGHTSOURCE;
    flags.type = POINT;
    flags.bStatic = false;
    flags.bActive = false;
    flags.bShadow = false;
    flags.bVolumetric = false;
    flags.bHudMode = false;

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
    vis.frame2test = 0;
    vis.query_id = 0;
    vis.query_order = 0;
    vis.visible = true;
    vis.pending = false;
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)
}

light::~light() {
#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
    // C++11 Range-based for loop
    for (auto*& part : omnipart) {
        xr_delete(part);
    }

    // Screen Space Shaders: release the SSS slot this light occupies, otherwise the SSS pass keeps
    // a dangling pointer to it.
    if (sss_on_light_destroy)
        sss_on_light_destroy(this);
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)

    set_active(false);

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
    // C++11 Range-based for loop для безпечного видалення з рендера
    for (auto*& l : RImplementation.Lights_LastFrame) {
        if (this == l) l = nullptr;
    }
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut - the lists of the cut ( Light_DB.cpp ) lose this light
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів - списки зрізу ( Light_DB.cpp ) втрачають це світло
    if (r4_shot)
        RImplementation.Lights.shot_cut_forget(this);
#endif
}

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
void light::set_texture(LPCSTR name) {
    if (!name || !name[0]) {
        s_spot.destroy();
        s_point.destroy();
        s_volumetric.destroy();
        return;
    }

#pragma todo("Only shadowed spot implements projective texture")
    string256 temp;

    strconcat(sizeof(temp), temp, "r2\\accum_spot_", name);
    s_spot.create(RImplementation.Target->b_accum_spot, temp, name);

#if (RENDER != R_R3) && (RENDER != R_R4)
    s_volumetric.create("accum_volumetric", name);
#else 
    s_volumetric.create("accum_volumetric_nomsaa", name);
    if (RImplementation.o.dx10_msaa) {
        int bound = 1;
        if (!RImplementation.o.dx10_msaa_opt)
            bound = RImplementation.o.dx10_msaa_samples;

        for (int i = 0; i < bound; ++i) {
            s_spot_msaa[i].create(RImplementation.Target->b_accum_spot_msaa[i],
                                  strconcat(sizeof(temp), temp, "r2\\accum_spot_", name), name);
            s_volumetric_msaa[i].create(RImplementation.Target->b_accum_volumetric_msaa[i],
                                        strconcat(sizeof(temp), temp, "r2\\accum_volumetric_", name), name);
        }
    }
#endif // (RENDER!=R_R3) && (RENDER!=R_R4)
}
#endif

#if RENDER == R_R1
void light::set_texture(LPCSTR name) {}
#endif

void light::set_active(bool a) {
    if (a) {
        if (flags.bActive) return;
        flags.bActive = true;
#if RENDER == R_R4
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-3 ( plan step 3c; r2_R_lights.cpp ) -
        // the time this light was switched on
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-3 ( крок 3в плану; r2_R_lights.cpp ) -
        // час, коли це світло увімкнули
        r4_on_time = Device.dwTimeGlobal;
#endif
        spatial_register();
        spatial_move();

#ifdef DEBUG
        Fvector zero = { 0.f, -1000.f, 0.f };
        if (position.similar(zero)) {
            Msg("- Uninitialized light position.");
        }
#endif // DEBUG
    } else {
        if (!flags.bActive) return;
        flags.bActive = false;
        spatial_move();
        spatial_unregister();
    }
}

void light::set_position(const Fvector& P) {
    const float eps = EPS_L; 
    if (position.similar(P, eps)) return;
    position.set(P);
    spatial_move();
}

void light::set_range(float R) {
    const float eps = std::max(range * 0.1f, EPS_L);
    if (fsimilar(range, R, eps)) return;
    range = R;
    spatial_move();
}

void light::set_cone(float angle) {
    if (fsimilar(cone, angle)) return;
    VERIFY(cone < deg2rad(121.f)); // 120 is hard limit for lights
    cone = angle;
    spatial_move();
}

void light::set_rotation(const Fvector& D, const Fvector& R) {
    Fvector old_D = direction;
    direction.normalize(D);
    right.normalize(R);
    if (!fsimilar(1.f, old_D.dotproduct(D)))
        spatial_move();
}

void light::spatial_move() {
    switch (flags.type) {
    case IRender_Light::REFLECTED:
    case IRender_Light::POINT: {
        spatial.sphere.set(position, range);
    } break;
    case IRender_Light::SPOT: {
        VERIFY2(cone < deg2rad(121.f), "Too large light-cone angle. Maybe you have passed it in 'degrees'?");
        if (cone >= PI_DIV_2) {
            // obtused-angled
            spatial.sphere.P.mad(position, direction, range);
            spatial.sphere.R = range * std::tan(cone * 0.5f);
        } else {
            // acute-angled
            spatial.sphere.R = range / (2.f * xr::sqr(std::cos(cone * 0.5f)));
            spatial.sphere.P.mad(position, direction, spatial.sphere.R);
        }
    } break;
    case IRender_Light::OMNIPART: {
        const float fSphereR = range * RSQRTDIV2;
        spatial.sphere.P.mad(position, direction, fSphereR);
        spatial.sphere.R = fSphereR;
    } break;
    }

    ISpatial::spatial_move();

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
    if (flags.bActive) gi_generate();
    svis.invalidate();
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)
}

vis_data& light::get_homdata() {
    hom.sphere.set(spatial.sphere.P, spatial.sphere.R);
    hom.box.set(spatial.sphere.P, spatial.sphere.P);
    hom.box.grow(spatial.sphere.R);
    return hom;
}

Fvector light::spatial_sector_point() { return position; }

//////////////////////////////////////////////////////////////////////////
#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
void light::xform_calc() {
    if (Device.dwFrame == m_xform_frame) return;
    m_xform_frame = Device.dwFrame;

    Fvector L_dir, L_up, L_right;

    L_dir.set(direction);
    const float l_dir_m = L_dir.magnitude();
    if (xr::valid(l_dir_m) && l_dir_m > EPS_S)
        L_dir.div(l_dir_m);
    else
        L_dir.set(0.f, 0.f, 1.f);

    if (right.square_magnitude() > EPS) {
        L_right.set(right);
        L_right.normalize();
        L_up.crossproduct(L_dir, L_right);
        L_up.normalize();
        L_right.crossproduct(L_up, L_dir);
        L_right.normalize();
    } else {
        L_up.set(0.f, 1.f, 0.f);
        if (xr::abs(L_up.dotproduct(L_dir)) > 0.99f)
            L_up.set(0.f, 0.f, 1.f);
        L_right.crossproduct(L_up, L_dir);
        L_right.normalize();
        L_up.crossproduct(L_dir, L_right);
        L_up.normalize();
    }

    Fmatrix mR;
    mR.i = L_right; mR._14 = 0.f;
    mR.j = L_up;    mR._24 = 0.f;
    mR.k = L_dir;   mR._34 = 0.f;
    mR.c = position;mR._44 = 1.f;

    switch (flags.type) {
    case IRender_Light::REFLECTED:
    case IRender_Light::POINT: {
        Fmatrix mScale;
        mScale.scale(range, range, range);
        m_xform.mul_43(mR, mScale);
    } break;
    case IRender_Light::SPOT: {
        const float s = 2.f * range * std::tan(cone * 0.5f);
        Fmatrix mScale;
        mScale.scale(s, s, range); 
        m_xform.mul_43(mR, mScale);
    } break;
    case IRender_Light::OMNIPART: {
        const float L_R = 2.f * range; 
        Fmatrix mScale;
        mScale.scale(L_R, L_R, L_R);
        m_xform.mul_43(mR, mScale);
    } break;
    default:
        m_xform.identity();
        break;
    }
}

#if RENDER == R_R4
// Screen Space Shaders, Monolith light.h: with the volumetric module installed every light gets
// fog while "Force volumetric" is on, its intensity comes from the menu and the fog always reaches
// the whole light range. Without the module they do what the stock setters do. DX11 only: the
// other renderers keep the stock inline setters in light.h.
void light::set_volumetric(bool b) {
    if (RImplementation.o.ssfx_volumetric && ps_ssfx_volumetric.x > 0)
        b = true;
    flags.bVolumetric = b;
}

void light::set_volumetric_intensity(float fValue) {
    if (RImplementation.o.ssfx_volumetric)
        fValue = ps_ssfx_volumetric.y;
    m_volumetric_intensity = fValue;
}

void light::set_volumetric_distance(float fValue) {
    if (RImplementation.o.ssfx_volumetric)
        fValue = 1.0f;
    m_volumetric_distance = fValue;
}

#endif // RENDER == R_R4
static const Fvector cmNorm[6] = { {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f} };
static const Fvector cmDir[6]  = { {1.f, 0.f, 0.f}, {-1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, -1.f, 0.f}, {0.f, 0.f, 1.f}, {0.f, 0.f, -1.f} };

bool light::visible_in_current_view() {
    // Occlusion results from the lens projection must not cull the main view.
    if (Device.scopeLensPass)
        return true;
    vis_update();
    return vis.visible;
}

void light::export_(light_Package& package) {
    if (flags.bShadow) {
        switch (flags.type) {
        case IRender_Light::POINT: {
            if (!omnipart[0]) {
                for (auto*& part : omnipart) part = xr_new<light>();
            }
            
            for (int f = 0; f < 6; ++f) {
                light* L = omnipart[f];
                Fvector R;
                R.crossproduct(cmNorm[f], cmDir[f]);
                L->set_type(IRender_Light::OMNIPART);
                L->set_shadow(true);
                L->set_position(position);
                L->set_rotation(cmDir[f], R);
                L->set_cone(PI_DIV_2);
                L->set_range(range);
                L->set_color(color);
                L->spatial.sector = spatial.sector;
                L->s_spot = s_spot;
                L->s_point = s_point;

                // Screen Space Shaders: the SSS pass treats the six faces of a point light as one
                // light, so every face has to know its index and which light it came from.
                L->omnipart_num = f;
                L->omipart_parent = omnipart[0];
                L->sss_is_playerlight = sss_is_playerlight;
#if RENDER == R_R4
                // Monolith light.cpp marks every face active. The SSS pass only takes active
                // lights, so without it point lights never got screen space shadows. The faces are
                // never registered in the spatial tree, so set_active() is not involved.
                if (RImplementation.o.ssfx_sss)
                    L->flags.bActive = true;
#endif
#if RENDER == R_R4
                // Written by Ivan Danko, 2026-12-10: Crowd ruler C-3 ( plan step 3c; r2_R_lights.cpp ) -
                // the face takes its light's switch-on time and level flag ( set_active() never runs
                // for a face )
                // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-3 ( крок 3в плану;
                // r2_R_lights.cpp ) - грань бере час увімкнення свого світла і ознаку світла рівня
                // ( set_active() для грані не викликається )
                L->r4_on_time = r4_on_time;
                L->r4_level = flags.bStatic != 0;
#endif

#if (RENDER == R_R3) || (RENDER == R_R4)
                if (RImplementation.o.dx10_msaa) {
                    int bound = RImplementation.o.dx10_msaa_opt ? 1 : RImplementation.o.dx10_msaa_samples;
                    for (int i = 0; i < bound; ++i) {
                        L->s_point_msaa[i] = s_point_msaa[i];
                        L->s_spot_msaa[i] = s_spot_msaa[i];
                    }
                }
#endif // (RENDER==R_R3) || (RENDER==R_R4)

#if RENDER == R_R4
                // Monolith light.cpp: under "Force volumetric" the faces keep their own flag.
                if (!RImplementation.o.ssfx_volumetric || ps_ssfx_volumetric.x <= 0)
                    L->set_volumetric(flags.bVolumetric);
#else
                L->set_volumetric(flags.bVolumetric);
#endif
                L->set_volumetric_quality(m_volumetric_quality);
                L->set_volumetric_intensity(m_volumetric_intensity);
                L->set_volumetric_distance(m_volumetric_distance);

                package.v_shadowed.push_back(L);
            }
        } break;
        case IRender_Light::SPOT:
#if RENDER == R_R4
            // Monolith light.cpp: the menu intensity is applied again every frame (see the setter).
            set_volumetric_intensity(m_volumetric_intensity);
#endif
            package.v_shadowed.push_back(this);
            break;
        }
    } else {
        switch (flags.type) {
        case IRender_Light::POINT:
            package.v_point.push_back(this);
            break;
        case IRender_Light::SPOT:
            package.v_spot.push_back(this);
            break;
        }
    }
}

void light::set_attenuation_params(float a0, float a1, float a2, float fo) {
    attenuation0 = a0;
    attenuation1 = a1;
    attenuation2 = a2;
    falloff = fo;
}
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)

extern float r_ssaGLOD_start, r_ssaGLOD_end;
extern float ps_r2_slight_fade;

float light::get_LOD() const {
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-11: the shot shadow cut, fix 1 - a cut light keeps the fade it had with the
    // shadow ( r4_shot_lod, Light_DB.cpp shot_cut_end; a spot's colour in accum_spot )
    // Змінено (Ivan Danko, 2026-12-11): зріз тіней пострілів, виправлення 1 - зрізане світло зберігає згасання, яке
    // мало з тінню ( r4_shot_lod, Light_DB.cpp shot_cut_end; колір прожектора в accum_spot )
    if (!flags.bShadow) return r4_shot_cut ? r4_shot_lod : 1.f;
#else
    if (!flags.bShadow) return 1.f;
#endif
    const float distSQ = Device.vCameraPosition.distance_to_sqr(spatial.sphere.P) + EPS;

    // Screen Space Shaders: the SSS pass sorts its light slots by this value.
    distance = distSQ;

    const float ssa = ps_r2_slight_fade * spatial.sphere.R / distSQ;
    
    // МАКСИМАЛЬНА ОПТИМІЗАЦІЯ: Безпечний std::clamp
    return std::sqrt(std::clamp((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.f, 1.f));
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-11: the shot shadow cut, fix 1 ( review ) - the fade the six faces of this point
// light would have with the shadow ( export_ gives each face range * RSQRTDIV2 and a centre that far along cmDir;
// get_LOD above ), averaged: a cut light is drawn in one pass ( accum_point ) with one colour
// Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів, виправлення 1 ( перевірка ) - згасання, яке мали б
// шість граней цього точкового світла з тінню ( export_ дає кожній грані range * RSQRTDIV2 і центр на цій
// відстані вздовж cmDir; get_LOD вище ), середнє: зрізане світло малюється одним проходом ( accum_point ) з одним
// кольором
float light::r4_shot_face_lod() const {
    const float R = range * RSQRTDIV2;
    float sum = 0.f;
    for (const Fvector& D : cmDir) {
        Fvector P;
        P.mad(position, D, R);
        const float distSQ = Device.vCameraPosition.distance_to_sqr(P) + EPS;
        const float ssa = ps_r2_slight_fade * R / distSQ;
        sum += std::sqrt(std::clamp((ssa - r_ssaGLOD_end) / (r_ssaGLOD_start - r_ssaGLOD_end), 0.f, 1.f));
    }
    return sum / 6.f;
}
#endif