#ifndef LAYERS_XRRENDER_LIGHT_H_INCLUDED
#define LAYERS_XRRENDER_LIGHT_H_INCLUDED

#include "xrcdb/ispatial.h"

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
#include "light_package.h"
#include "light_smapvis.h"
#include "light_GI.h"
#endif //(RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)

class light : public IRender_Light, public ISpatial {
public:
    struct {
        u32 type : 4;
        u32 bStatic : 1;
        u32 bActive : 1;
        u32 bShadow : 1;
        u32 bVolumetric : 1;
        u32 bHudMode : 1;
    } flags{};

    // C++11/17 Default Member Initialization
    Fvector position{0.f, -1000.f, 0.f};
    Fvector direction{0.f, -1.f, 0.f};
    Fvector right{0.f, 0.f, 0.f};
    float range{8.f};
    float cone{deg2rad(60.f)};
    Fcolor color{1.f, 1.f, 1.f, 1.f};

    vis_data hom;
    u32 frame_render{0};
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-3 ( plan step 3c; r2_R_lights.cpp ) - the
    // time this light was switched on ( set_active, Device.dwTimeGlobal ) and, for a point light's
    // face, whether its light is a level light ( export_ copies both into the six faces )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-3 ( крок 3в плану; r2_R_lights.cpp ) -
    // час, коли це світло увімкнули ( set_active, Device.dwTimeGlobal ), і для грані точкового
    // світла - чи її світло є світлом рівня ( export_ копіює обидва в шість граней )
    u32 r4_on_time{0};
    bool r4_level{false};
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut ( r__shot_shadow_cut; Light_DB.cpp shot_cut_end ) - a
    // weapon shot light ( xrGame ShootingObject.cpp marks it, set_virtual_size below ), whether the cut took its
    // shadow away in this frame ( Light_DB.cpp shot_cut_restore gives it back ) and the last frame it kept the shadow
    // Створено (Ivan Danko, 2026-12-11): зріз тіней пострілів ( r__shot_shadow_cut; Light_DB.cpp shot_cut_end ) -
    // світло пострілу зброї ( xrGame ShootingObject.cpp його позначає, set_virtual_size нижче ), чи забрав зріз його
    // тінь у цьому кадрі ( Light_DB.cpp shot_cut_restore її повертає ) і останній кадр, коли тінь лишилась
    bool r4_shot{false};
    bool r4_shot_cut{false};
    u32 r4_shot_keep_frame{0};
    // Written by Ivan Danko, 2026-12-11: the shot shadow cut, fix 1 ( review ) - the distance fade the shadowed
    // light had ( a face's get_LOD: accum_spot multiplies the face's colour by it ); Light_DB.cpp shot_cut_end keeps
    // it for a cut light ( r4_shot_face_lod: the six faces of a point light, light.cpp ), the cut light's pass uses
    // it ( r4_rendertarget_accum_point.cpp; get_LOD for a spot ) - a far flash stays as bright as before
    // Змінено (Ivan Danko, 2026-12-11): зріз тіней пострілів, виправлення 1 ( перевірка ) - згасання з відстанню,
    // яке мало світло з тінню ( get_LOD грані: accum_spot множить на нього колір грані ); Light_DB.cpp
    // shot_cut_end зберігає його для зрізаного світла ( r4_shot_face_lod: шість граней точкового світла,
    // light.cpp ), прохід зрізаного світла його бере ( r4_rendertarget_accum_point.cpp; get_LOD для прожектора ) -
    // дальній спалах лишається таким самим яскравим, як раніше
    float r4_shot_lod{1.f};
    [[nodiscard]] float r4_shot_face_lod() const;
#endif

    // Screen Space Shaders. The SSS pass keeps up to 8 shadow casting lights in fixed slots, so it
    // has to recognise a light across frames (sss_id), tell an omnipart face from its parent, and
    // know how far the light is. `distance` is the squared distance written by get_LOD(); it is
    // mutable because get_LOD() is const here and that signature must not change.
    int omnipart_num{0};
    int sss_id{-1};
    int sss_refresh{0};
    s8 sss_priority{0};
    bool sss_is_playerlight{false};
    fastdelegate::FastDelegate1<light*, void> sss_on_light_destroy;

    light* omipart_parent{nullptr};
    mutable float distance{0.f};
    float distance_lpos{0.f};

    float m_volumetric_quality{1.f};
    float m_volumetric_intensity{1.f};
    float m_volumetric_distance{1.f};

#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
    float falloff{0.f};      
    float attenuation0{0.f}; 
    float attenuation1{0.f}; 
    float attenuation2{0.f}; 

    u32 frame_scope_render{0};
    light* omnipart[6]{nullptr}; 
    xr_vector<light_indirect> indirect;
    u32 indirect_photons{0};

    smapvis svis; 

    ref_shader s_spot;
    ref_shader s_point;
    ref_shader s_volumetric;

#if (RENDER == R_R3) || (RENDER == R_R4)
    ref_shader s_spot_msaa[8];
    ref_shader s_point_msaa[8];
    ref_shader s_volumetric_msaa[8];
#endif // (RENDER==R_R3) || (RENDER==R_R4)

    u32 m_xform_frame{0};
    Fmatrix m_xform;

    struct _vis {
        u32 frame2test;
        u32 query_id;
        u32 query_order;
        bool visible;
        bool pending;
        u16 smap_ID;
        // Screen Space Shaders: distance to the camera, used to fade volumetric lights out
        float distance;
    } vis{};

    union _xform {
        struct _D {
            Fmatrix combine;
            s32 minX, maxX;
            s32 minY, maxY;
            BOOL transluent;
        } D;
        struct _P {
            Fmatrix world;
            Fmatrix view;
            Fmatrix project;
            Fmatrix combine;
        } P;
        struct _S {
            Fmatrix view;
            Fmatrix project;
            Fmatrix combine;
            u32 size;
            u32 posX;
            u32 posY;
            BOOL transluent;
        } S;
    } X;
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)

public:
    light();
    ~light() override;

    void set_type(LT type) override { flags.type = type; }
    void set_active(bool b) override;
    bool get_active() override { return flags.bActive; }
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-11: the shot shadow cut - a call of the game wins over the cut of this frame
    // ( Light_DB.cpp shot_cut_restore then leaves the light as the game set it )
    // Змінено (Ivan Danko, 2026-12-11): зріз тіней пострілів - виклик гри важить більше за зріз цього кадру
    // ( Light_DB.cpp shot_cut_restore тоді лишає світло таким, як його задала гра )
    void set_shadow(bool b) override {
        flags.bShadow = b;
        r4_shot_cut = false;
    }
#else
    void set_shadow(bool b) override { flags.bShadow = b; }
#endif
#if RENDER == R_R4
    // Screen Space Shaders: on DX11 these three are defined in light.cpp (Monolith light.h).
    // The other renderers keep the stock inline setters below.
    void set_volumetric(bool b) override;

    void set_volumetric_quality(float fValue) override { m_volumetric_quality = fValue; }
    void set_volumetric_intensity(float fValue) override;
    void set_volumetric_distance(float fValue) override;
#else
    void set_volumetric(bool b) override { flags.bVolumetric = b; }

    void set_volumetric_quality(float fValue) override { m_volumetric_quality = fValue; }
    void set_volumetric_intensity(float fValue) override { m_volumetric_intensity = fValue; }
    void set_volumetric_distance(float fValue) override { m_volumetric_distance = fValue; }
#endif

    void set_position(const Fvector& P) override;
    void set_rotation(const Fvector& D, const Fvector& R) override;
    void set_cone(float angle) override;
    void set_range(float R) override;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-11: the shot shadow cut - xrGame ShootingObject.cpp marks a weapon shot light by
    // a negative size ( the call was empty in every renderer and stays empty in the others: the engine interface is
    // the same )
    // Змінено (Ivan Danko, 2026-12-11): зріз тіней пострілів - xrGame ShootingObject.cpp позначає світло пострілу
    // від'ємним розміром ( виклик був порожній у кожному рендері й лишається порожнім в інших: інтерфейс рушія той
    // самий )
    void set_virtual_size(float R) override { r4_shot = R < 0.f; }
#else
    void set_virtual_size(float R) override {};
#endif
    void set_color(const Fcolor& C) override { color.set(C); }
    void set_color(float r, float g, float b) override { color.set(r, g, b, 1.f); }
    void set_texture(LPCSTR name) override;
    void set_hud_mode(bool b) override { flags.bHudMode = b; }
    bool get_hud_mode() override { return flags.bHudMode; }
    void set_is_playerlight(bool b) override { sss_is_playerlight = b; }

    void spatial_move() override;
    Fvector spatial_sector_point() override;

    IRender_Light* dcast_Light() override { return this; }

    vis_data& get_homdata();
#if (RENDER == R_R2) || (RENDER == R_R3) || (RENDER == R_R4)
    void gi_generate();
    void xform_calc();
    void vis_prepare();
    void vis_update();
    bool visible_in_current_view();
    void export_(light_Package& dest);
    void set_attenuation_params(float a0, float a1, float a2, float fo);
#endif // (RENDER==R_R2) || (RENDER==R_R3) || (RENDER==R_R4)

    [[nodiscard]] float get_LOD() const;
};

#endif // LAYERS_XRRENDER_LIGHT_H_INCLUDED