#pragma once
#include "firedeps.h"

#include "xrRender/Kinematics.h"
#include "xrRender/KinematicsAnimated.h"
#include "actor_defs.h"
#include "player_hud_backpack.h"
#include "PdaScreen.h"

class player_hud;
class CActorLegsController;
class CHudItem;
class CMotionDef;

struct motion_descr {
    MotionID mid;
    shared_str name;
};

struct player_hud_motion {
    shared_str m_alias_name;
    shared_str m_base_name;
    shared_str m_additional_name;
    float m_anim_speed = 1.f;
    xr_vector<motion_descr> m_animations;
};

struct player_hud_motion_container {
    xr_vector<player_hud_motion> m_anims;
    player_hud_motion* find_motion(const shared_str& name);
    void load(IKinematicsAnimated* model, const shared_str& sect, bool show_only = false);
};

struct hud_item_measures {
    enum {
        e_fire_point = (1 << 0),
        e_fire_point2 = (1 << 1),
        e_shell_point = (1 << 2),
        e_16x9_mode_now = (1 << 3)
    };
    Flags8 m_prop_flags;

    Fvector m_item_attach[2]; // pos,rot

    Fvector m_hands_offset[2][3]; // pos,rot/ normal,aim,GL

    u16 m_fire_bone;
    Fvector m_fire_point_offset;
    u16 m_fire_bone2;
    Fvector m_fire_point2_offset;
    u16 m_shell_bone;
    Fvector m_shell_point_offset;

    Fvector m_hands_attach[2]; // pos,rot

    void load(const shared_str& sect_name, IKinematics* K, const shared_str& pose_section = {});
};

struct HudInertionParams {
    Fvector pitch_offsets{-0.017f, -0.012f, -0.02f};
    float origin_offset = 0.05f;
    float speed = 5.f;

    void Load(LPCSTR section, LPCSTR prefix, LPCSTR suffix = "", bool allow_negative = false);
};

struct attachable_hud_item {
    player_hud* m_parent;
    CHudItem* m_parent_hud_item;
    bool m_controller_owned;
    bool m_controller_show_only = false;
    // Keep the opposite hand on its current motion when a controller-owned
    // HUD item is animated alongside another attached item.
    bool m_preserve_other_hand;
    shared_str m_sect_name;
    shared_str m_controller_pose_section;
    IKinematics* m_model;
    u16 m_attach_place_idx;
    // Optional per-section override of the global hud_fov from user.ltx.
    // Zero means that the global value must be used.
    float m_hud_fov;
    // Absolute HUD projection FOV in degrees. Takes priority over m_hud_fov.
    float m_hud_fov_degrees;
    float m_hud_fov_factor = 1.f;
    bool m_hud_inertion = true;
    HudInertionParams m_hip_inertion;
    HudInertionParams m_aim_inertion;
    HudInertionParams m_grenade_inertion;
    // Optional per-section override of [hud_extensions] viewport_near.
    // Zero means that the global engine_external.ltx value must be used.
    float m_viewport_near;
    hud_item_measures m_measures;

    // runtime positioning
    Fmatrix m_attach_offset;
    Fmatrix m_item_transform;

    player_hud_motion_container m_hand_motions;

    attachable_hud_item(player_hud* pparent)
        : m_parent(pparent), m_parent_hud_item(NULL), m_controller_owned(false),
          m_preserve_other_hand(false), m_hud_fov(0.f), m_hud_fov_degrees(0.f),
          m_viewport_near(0.f),
          m_upd_firedeps_frame(u32(-1)) {}
    ~attachable_hud_item();
    void load(const shared_str& sect_name);
    void update(bool bForce);
    void update_hud_additional(Fmatrix& trans);
    void setup_firedeps(firedeps& fd);
    void render();
    void render_item_ui();
    bool render_item_ui_query();
    bool need_renderable();
    void set_bone_visible(const shared_str& bone_name, BOOL bVisibility, BOOL bSilent = FALSE);
    void debug_draw_firedeps();

    // hands bind position
    Fvector& hands_attach_pos();
    Fvector& hands_attach_rot();

    // hands runtime offset
    Fvector& hands_offset_pos();
    Fvector& hands_offset_rot();

    // props
    u32 m_upd_firedeps_frame;
    void tune(Ivector values);
    u32 anim_play(const shared_str& anim_name, BOOL bMixIn, const CMotionDef*& md, u8& rnd);
    float last_anim_speed() const { return m_last_anim_speed; }

private:
    float m_last_anim_speed = 1.f;
};

class player_hud {
public:
    player_hud();
    ~player_hud();

    attachable_hud_item* attach_controller_item(const shared_str& hud_section,
        const shared_str& pose_section = {}, bool show_only = false);
    void detach_controller_item();
    bool open_pda_screen() { return m_pda_screen.Open(m_controller_item); }
    CPdaScreen& pda_screen() { return m_pda_screen; }

    void load(const shared_str& model_name);
    void load_default() {
        if (pSettings->section_exist("actor") &&
            pSettings->line_exist("actor", "player_hud_section")) {
            LPCSTR player_hud_section = pSettings->r_string("actor", "player_hud_section");
            load(player_hud_section);
        }
    };
    void update(const Fmatrix& trans);
    void render_hud();
    void render_item_ui();
    bool render_item_ui_query();
    u32 anim_play(u16 part, const MotionID& M, BOOL bMixIn, const CMotionDef*& md, float speed,
                  bool preserve_other_hand = false);
    bool can_attach_controller_item(const shared_str& hud_section, bool show_only = false);
    bool has_hud_motion(const shared_str& hud_section, const shared_str& motion_name);
    bool has_controller_motion(const shared_str& motion_name);
    u32 play_controller_motion(const shared_str& motion_name, BOOL bMixIn = TRUE,
                               shared_str* played_motion_name = NULL);
    float controller_motion_speed() const;
    bool controller_item_transform(Fmatrix& result, LPCSTR bone_name, const Fvector& offset,
                                   const Fvector& orientation);
    const shared_str& section_name() const { return m_sect_name; }

    attachable_hud_item* create_hud_item(const shared_str& sect, bool show_only = false);

    void attach_item(CHudItem* item);
    bool allow_activation(CHudItem* item);
    attachable_hud_item* attached_item(u16 item_idx) { return m_attached_items[item_idx]; };
    void detach_item_idx(u16 idx);
    void detach_item(CHudItem* item);
    void detach_all_items();

    void calc_transform(u16 attach_slot_idx, const Fmatrix& offset, Fmatrix& result);
    void tune(Ivector values);
    u32 motion_length(const MotionID& M, const CMotionDef*& md, float speed);
    u32 motion_length(const shared_str& anim_name, const shared_str& hud_name,
                      const CMotionDef*& md);
    void OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd);

private:
    CPdaScreen m_pda_screen;
    attachable_hud_item* m_controller_item;
    CActorLegsController* m_legs_controller;
    CBackpackHudVisual m_backpack_hands;

    void UpdateHudProjection();
    void ApplyControllerHandTransform(const Fmatrix& controller_trans);

    void update_inertion(Fmatrix& trans);
    void update_additional(Fmatrix& trans);
    bool inertion_allowed();

private:
    const Fvector& attach_rot() const;
    const Fvector& attach_pos() const;

    shared_str m_sect_name;

    Fmatrix m_attach_offset;

    Fmatrix m_transform;
    IKinematicsAnimated* m_model;
    MotionID m_controller_motion;
    shared_str m_controller_motion_alias;
    xr_vector<u16> m_ancors;
    attachable_hud_item* m_attached_items[2];
    xr_vector<attachable_hud_item*> m_pool;

    float m_default_hud_fov;
    float m_applied_hud_fov;
    bool m_hud_fov_override_active;
    attachable_hud_item* m_hud_fov_source;

    float m_default_viewport_near;
    bool m_viewport_near_override_active;
    attachable_hud_item* m_viewport_near_source;

    // Written by Ivan Danko, 2026-12-10: Crowd F-1 ( plan step 3c, the FPS with many NPC ) - the HUD motion lengths
    // of the sections without an item in m_pool ( an NPC's weapon; motion_length_light, player_hud.cpp ): per section,
    // per asked alias - the MotionID found on the hands model m_model and the alias's speed, parsed as
    // player_hud_motion_container::load parses them. Emptied when the hands change ( load ).
    // Створено (Ivan Danko, 2026-12-10): Crowd F-1 ( крок 3в плану, FPS з багатьма NPC ) - довжини рухів HUD для
    // секцій без предмета в m_pool ( зброя NPC; motion_length_light, player_hud.cpp ): на секцію, на кожен запитаний
    // псевдонім - MotionID, знайдений на моделі рук m_model, і швидкість псевдоніма, розібрані так, як їх розбирає
    // player_hud_motion_container::load. Спорожнюються, коли змінюються руки ( load ).
    struct hud_motion_length {
        shared_str anim;        // the alias ( anm_* )
        MotionID mid;           // the first motion found ( base, base1 .. base8 ); not valid: no such alias
        float anim_speed = 1.f; // player_hud_motion::m_anim_speed
    };
    struct hud_motion_lengths {
        shared_str sect;                      // the HUD section ( CHudItem::HudSection )
        xr_vector<hud_motion_length> motions; // its aliases asked so far
    };
    xr_vector<hud_motion_lengths> m_motion_lengths;
    u32 motion_length_light(const shared_str& anim_name, const shared_str& hud_name, const CMotionDef*& md);
};

extern player_hud* g_player_hud;
