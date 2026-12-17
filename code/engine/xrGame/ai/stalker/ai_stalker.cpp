////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker.cpp
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Stalker"
////////////////////////////////////////////////////////////////////////////
#include "stdafx.h"
#include "pch_script.h"
#include "ai_stalker.h"
//#include "../ai_monsters_misc.h"
#include "../../weapon.h"
#include "../../hit.h"
#include "../../phdestroyable.h"
#include "../../CharacterPhysicsSupport.h"
//#include "../../script_entity_action.h"
//#include "../../game_level_cross_table.h"
#include "../../game_graph.h"
#include "../../inventory.h"
#include "../../artefact.h"
//#include "../../phmovementcontrol.h"
#include "../../../xrServerEntities/xrserver_objects_alife_monsters.h"
#include "../../cover_evaluators.h"
#include "../../xrserver.h"
//#include "../../xr_level_controller.h"
#include "xrRender/Kinematics.h"
#include "../../../xrServerEntities/character_info.h"
#include "../../actor.h"
//#include "../../relation_registry.h"
#include "../../stalker_animation_manager.h"
#include "../../stalker_planner.h"
#include "../../script_game_object.h"
#include "../../detail_path_manager.h"
#include "../../agent_manager.h"
//#include "../../agent_corpse_manager.h"
#include "../../object_handler_planner.h"
#include "../../object_handler_space.h"
#include "../../memory_manager.h"
#include "../../sight_manager.h"
#include "../../ai_object_location.h"
#include "../../ai_object_location_impl.h"
#include "../../stalker_movement_manager_smart_cover.h"
#include "../../entitycondition.h"
#include "../../../xrServerEntities/script_engine.h"
#include "ai_stalker_impl.h"
#include "../../sound_player.h"
#include "../../stalker_sound_data.h"
#include "../../stalker_sound_data_visitor.h"
#include "ai_stalker_space.h"
#include "../../mt_config.h"
#include "../../effectorshot.h"
#include "../../visual_memory_manager.h"
#include "../../enemy_manager.h"
//#include "../../../xrServerEntities/alife_human_brain.h"
#include "../../profiler.h"
#include "../../BoneProtections.h"
#include "../../stalker_animation_names.h"
#include "../../stalker_decision_space.h"
#include "../../agent_member_manager.h"
#include "../../location_manager.h"
// Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 ( plan step 3c, the FPS with many NPC ) - the frame parts
// Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 ( крок 3в плану, FPS з багатьма NPC ) - частини кадру
#include "../../../xrEngine/frame_parts.h"
//#include "smart_cover_animation_selector.h"
//#include "smart_cover_animation_planner.h"
//#include "smart_cover_planner_target_selector.h"

#ifdef DEBUG
//#	include "../../alife_simulator.h"
//#	include "../../alife_object_registry.h"
#include "../../level.h"
#include "../../map_location.h"
#include "../../map_manager.h"
#endif // DEBUG

using namespace StalkerSpace;

extern int g_AI_inactive_time;

CAI_Stalker::CAI_Stalker()
    : m_sniper_update_rate(false), m_sniper_fire_mode(false), m_take_items_enabled(true),
      m_death_sound_enabled(true) {
    m_sound_user_data_visitor = 0;
    m_movement_manager = 0;
    m_group_behaviour = true;
    m_boneHitProtection = NULL;
    m_power_fx_factor = flt_max;
    m_wounded = false;
#ifdef DEBUG
    m_debug_planner = 0;
    m_dbg_hud_draw = false;
#endif // DEBUG
    m_registered_in_combat_on_migration = false;
}

CAI_Stalker::~CAI_Stalker() {
    xr_delete(m_pPhysics_support);
    xr_delete(m_animation_manager);
    xr_delete(m_brain);
    xr_delete(m_sight_manager);
    xr_delete(m_weapon_shot_effector);
    xr_delete(m_sound_user_data_visitor);
}

void CAI_Stalker::reinit() {
    CObjectHandler::reinit(this);
    sight().reinit();
    CCustomMonster::reinit();
    animation().reinit();
    //	movement().reinit				();

    //загрузка спецевической звуковой схемы для сталкера согласно m_SpecificCharacter
    sound().sound_prefix(SpecificCharacter().sound_voice_prefix());

    LoadSounds(*cNameSect());

    m_pPhysics_support->in_Init();

    m_best_item_to_kill = 0;
    m_best_item_value = 0.f;
    m_best_ammo = 0;
    m_best_found_item_to_kill = 0;
    m_best_found_ammo = 0;
    m_item_actuality = false;
    m_sell_info_actuality = false;

    m_ce_close = xr_new<CCoverEvaluatorCloseToEnemy>(&movement().restrictions());
    m_ce_far = xr_new<CCoverEvaluatorFarFromEnemy>(&movement().restrictions());
    m_ce_best = xr_new<CCoverEvaluatorBest>(&movement().restrictions());
    m_ce_angle = xr_new<CCoverEvaluatorAngle>(&movement().restrictions());
    m_ce_safe = xr_new<CCoverEvaluatorSafe>(&movement().restrictions());
    m_ce_ambush = xr_new<CCoverEvaluatorAmbush>(&movement().restrictions());

    m_ce_close->set_inertia(3000);
    m_ce_far->set_inertia(3000);
    m_ce_best->set_inertia(1000);
    m_ce_angle->set_inertia(5000);
    m_ce_safe->set_inertia(1000);
    m_ce_ambush->set_inertia(3000);

    m_can_kill_enemy = false;
    m_can_kill_member = false;
    m_pick_distance = 0.f;
    m_pick_frame_id = 0;

    m_weapon_shot_random_seed = s32(Level().timeServer_Async());

    m_best_cover = 0;
    m_best_cover_actual = false;
    m_best_cover_value = flt_max;

    m_throw_actual = false;
    m_computed_object_position = Fvector().set(flt_max, flt_max, flt_max);
    m_computed_object_direction = Fvector().set(flt_max, flt_max, flt_max);

    m_throw_target_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_ignore_object = 0;

    m_throw_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_velocity = Fvector().set(flt_max, flt_max, flt_max);

    m_throw_collide_position = Fvector().set(flt_max, flt_max, flt_max);
    m_throw_enabled = false;

    m_last_throw_time = 0;

    m_can_throw_grenades = true;
    m_throw_time_interval = 20000;

    brain().CStalkerPlanner::m_storage.set_property(
        StalkerDecisionSpace::eWorldPropertyCriticallyWounded, false);

    {
        m_critical_wound_weights.clear();
        //		LPCSTR							weights =
        //pSettings->r_string(cNameSect(),"critical_wound_weights");
        LPCSTR weights = SpecificCharacter().critical_wound_weights();
        string16 temp;
        for (int i = 0, n = _GetItemCount(weights); i < n; ++i)
            m_critical_wound_weights.push_back((float)atof(_GetItem(weights, i, temp)));
    }

    m_update_rotation_on_frame = false;
}

void CAI_Stalker::LoadSounds(LPCSTR section) {
    LPCSTR head_bone_name = pSettings->r_string(section, "bone_head");
    sound().add(pSettings->r_string(section, "sound_death"), 100, SOUND_TYPE_MONSTER_DYING, 0,
                u32(eStalkerSoundMaskDie), eStalkerSoundDie, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_anomaly_death"), 100, SOUND_TYPE_MONSTER_DYING,
                0, u32(eStalkerSoundMaskDieInAnomaly), eStalkerSoundDieInAnomaly, head_bone_name,
                0);
    sound().add(pSettings->r_string(section, "sound_hit"), 100, SOUND_TYPE_MONSTER_INJURING, 1,
                u32(eStalkerSoundMaskInjuring), eStalkerSoundInjuring, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_friendly_fire"), 100,
                SOUND_TYPE_MONSTER_INJURING, 1, u32(eStalkerSoundMaskInjuringByFriend),
                eStalkerSoundInjuringByFriend, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_panic_human"), 100, SOUND_TYPE_MONSTER_TALKING,
                2, u32(eStalkerSoundMaskPanicHuman), eStalkerSoundPanicHuman, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_panic_monster"), 100,
                SOUND_TYPE_MONSTER_TALKING, 2, u32(eStalkerSoundMaskPanicMonster),
                eStalkerSoundPanicMonster, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_grenade_alarm"), 100,
                SOUND_TYPE_MONSTER_TALKING, 3, u32(eStalkerSoundMaskGrenadeAlarm),
                eStalkerSoundGrenadeAlarm, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_friendly_grenade_alarm"), 100,
                SOUND_TYPE_MONSTER_TALKING, 3, u32(eStalkerSoundMaskFriendlyGrenadeAlarm),
                eStalkerSoundFriendlyGrenadeAlarm, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_tolls"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
                u32(eStalkerSoundMaskTolls), eStalkerSoundTolls, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_wounded"), 100, SOUND_TYPE_MONSTER_TALKING, 4,
                u32(eStalkerSoundMaskWounded), eStalkerSoundWounded, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_alarm"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
                u32(eStalkerSoundMaskAlarm), eStalkerSoundAlarm, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_no_allies"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskAttackNoAllies),
                eStalkerSoundAttackNoAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_allies_single_enemy"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskAttackAlliesSingleEnemy),
                eStalkerSoundAttackAlliesSingleEnemy, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_attack_allies_several_enemies"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskAttackAlliesSeveralEnemies),
                eStalkerSoundAttackAlliesSeveralEnemies, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_backup"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
                u32(eStalkerSoundMaskBackup), eStalkerSoundBackup, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_detour"), 100, SOUND_TYPE_MONSTER_TALKING, 5,
                u32(eStalkerSoundMaskDetour), eStalkerSoundDetour, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_search1_no_allies"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskSearch1NoAllies),
                eStalkerSoundSearch1NoAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_search1_with_allies"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskSearch1WithAllies),
                eStalkerSoundSearch1WithAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_lost_no_allies"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskEnemyLostNoAllies),
                eStalkerSoundEnemyLostNoAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_lost_with_allies"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskEnemyLostWithAllies),
                eStalkerSoundEnemyLostWithAllies, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_humming"), 100, SOUND_TYPE_MONSTER_TALKING, 6,
                u32(eStalkerSoundMaskHumming), eStalkerSoundHumming, head_bone_name, 0);
    sound().add(pSettings->r_string(section, "sound_need_backup"), 100, SOUND_TYPE_MONSTER_TALKING,
                4, u32(eStalkerSoundMaskNeedBackup), eStalkerSoundNeedBackup, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_running_in_danger"), 100,
                SOUND_TYPE_MONSTER_TALKING, 6, u32(eStalkerSoundMaskMovingInDanger),
                eStalkerSoundRunningInDanger, head_bone_name, xr_new<CStalkerSoundData>(this));
    //	sound().add						(pSettings->r_string(section,"sound_walking_in_danger"),			100,
    //SOUND_TYPE_MONSTER_TALKING,	6, u32(eStalkerSoundMaskMovingInDanger),
    //eStalkerSoundWalkingInDanger,			head_bone_name,
    //xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_kill_wounded"), 100, SOUND_TYPE_MONSTER_TALKING,
                5, u32(eStalkerSoundMaskKillWounded), eStalkerSoundKillWounded, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_critically_wounded"), 100,
                SOUND_TYPE_MONSTER_TALKING, 4, u32(eStalkerSoundMaskEnemyCriticallyWounded),
                eStalkerSoundEnemyCriticallyWounded, head_bone_name,
                xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_enemy_killed_or_wounded"), 100,
                SOUND_TYPE_MONSTER_TALKING, 4, u32(eStalkerSoundMaskEnemyKilledOrWounded),
                eStalkerSoundEnemyKilledOrWounded, head_bone_name, xr_new<CStalkerSoundData>(this));
    sound().add(pSettings->r_string(section, "sound_throw_grenade"), 100,
                SOUND_TYPE_MONSTER_TALKING, 5, u32(eStalkerSoundMaskKillWounded),
                eStalkerSoundThrowGrenade, head_bone_name, xr_new<CStalkerSoundData>(this));
}

void CAI_Stalker::reload(LPCSTR section) {
    brain().setup(this);

    CCustomMonster::reload(section);
    if (!already_dead())
        CStepManager::reload(section);

    //	if (!already_dead())
    CObjectHandler::reload(section);

    if (!already_dead())
        sight().reload(section);

    if (!already_dead())
        movement().reload(section);

    m_disp_walk_stand = pSettings->r_float(section, "disp_walk_stand");
    m_disp_walk_crouch = pSettings->r_float(section, "disp_walk_crouch");
    m_disp_run_stand = pSettings->r_float(section, "disp_run_stand");
    m_disp_run_crouch = pSettings->r_float(section, "disp_run_crouch");
    m_disp_stand_stand = pSettings->r_float(section, "disp_stand_stand");
    m_disp_stand_crouch = pSettings->r_float(section, "disp_stand_crouch");
    m_disp_stand_stand_zoom = pSettings->r_float(section, "disp_stand_stand_zoom");
    m_disp_stand_crouch_zoom = pSettings->r_float(section, "disp_stand_crouch_zoom");

    m_can_select_weapon = true;

    LPCSTR queue_sect = pSettings->r_string(*cNameSect(), "fire_queue_section");
    if (xr_strcmp(queue_sect, "") && pSettings->section_exist(queue_sect)) {
        m_pstl_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_min_queue_size_far", 1);
        m_pstl_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_max_queue_size_far", 1);
        m_pstl_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_min_queue_interval_far", 1000);
        m_pstl_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_max_queue_interval_far", 1250);

        m_pstl_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_min_queue_size_medium", 2);
        m_pstl_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_max_queue_size_medium", 4);
        m_pstl_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_min_queue_interval_medium", 750);
        m_pstl_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_max_queue_interval_medium", 1000);

        m_pstl_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_min_queue_size_close", 3);
        m_pstl_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_max_queue_size_close", 5);
        m_pstl_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_min_queue_interval_close", 500);
        m_pstl_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "pstl_max_queue_interval_close", 750);

        m_shtg_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_min_queue_size_far", 1);
        m_shtg_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_max_queue_size_far", 1);
        m_shtg_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_min_queue_interval_far", 1250);
        m_shtg_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_max_queue_interval_far", 1500);

        m_shtg_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_min_queue_size_medium", 1);
        m_shtg_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_max_queue_size_medium", 1);
        m_shtg_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_min_queue_interval_medium", 750);
        m_shtg_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_max_queue_interval_medium", 1250);

        m_shtg_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_min_queue_size_close", 1);
        m_shtg_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_max_queue_size_close", 1);
        m_shtg_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_min_queue_interval_close", 500);
        m_shtg_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "shtg_max_queue_interval_close", 1000);

        m_snp_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_min_queue_size_far", 1);
        m_snp_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_max_queue_size_far", 1);
        m_snp_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_min_queue_interval_far", 3000);
        m_snp_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_max_queue_interval_far", 4000);

        m_snp_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_min_queue_size_medium", 1);
        m_snp_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_max_queue_size_medium", 1);
        m_snp_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_min_queue_interval_medium", 3000);
        m_snp_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_max_queue_interval_medium", 4000);

        m_snp_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_min_queue_size_close", 1);
        m_snp_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_max_queue_size_close", 1);
        m_snp_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_min_queue_interval_close", 3000);
        m_snp_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "snp_max_queue_interval_close", 4000);

        m_mchg_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_min_queue_size_far", 1);
        m_mchg_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_max_queue_size_far", 6);
        m_mchg_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_min_queue_interval_far", 500);
        m_mchg_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_max_queue_interval_far", 1000);

        m_mchg_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_min_queue_size_medium", 4);
        m_mchg_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_max_queue_size_medium", 6);
        m_mchg_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_min_queue_interval_medium", 500);
        m_mchg_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_max_queue_interval_medium", 750);

        m_mchg_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_min_queue_size_close", 4);
        m_mchg_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_max_queue_size_close", 10);
        m_mchg_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_min_queue_interval_close", 300);
        m_mchg_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "mchg_max_queue_interval_close", 500);

        m_auto_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_min_queue_size_far", 1);
        m_auto_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_max_queue_size_far", 6);
        m_auto_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_min_queue_interval_far", 500);
        m_auto_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_max_queue_interval_far", 1000);

        m_auto_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_min_queue_size_medium", 4);
        m_auto_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_max_queue_size_medium", 6);
        m_auto_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_min_queue_interval_medium", 500);
        m_auto_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_max_queue_interval_medium", 750);

        m_auto_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_min_queue_size_close", 4);
        m_auto_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_max_queue_size_close", 10);
        m_auto_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_min_queue_interval_close", 300);
        m_auto_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, queue_sect, "auto_max_queue_interval_close", 500);

        //		m_pstl_queue_fire_dist_close		=
        //READ_IF_EXISTS(pSettings,r_float,queue_sect,"pstl_queue_fire_dist_close", 15.0f);
        m_pstl_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_med", 15.0f);
        m_pstl_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "pstl_queue_fire_dist_far", 30.0f);
        //		m_shtg_queue_fire_dist_close		=
        //READ_IF_EXISTS(pSettings,r_float,queue_sect,"shtg_queue_fire_dist_close", 15.0f);
        m_shtg_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_med", 15.0f);
        m_shtg_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "shtg_queue_fire_dist_far", 30.0f);
        //		m_snp_queue_fire_dist_close			=
        //READ_IF_EXISTS(pSettings,r_float,queue_sect,"snp_queue_fire_dist_close", 15.0f);
        m_snp_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_med", 15.0f);
        m_snp_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "snp_queue_fire_dist_far", 30.0f);
        //		m_mchg_queue_fire_dist_close			=
        //READ_IF_EXISTS(pSettings,r_float,queue_sect,"mchg_queue_fire_dist_close", 15.0f);
        m_mchg_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_med", 15.0f);
        m_mchg_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "mchg_queue_fire_dist_far", 30.0f);
        //		m_auto_queue_fire_dist_close		=
        //READ_IF_EXISTS(pSettings,r_float,queue_sect,"auto_queue_fire_dist_close", 15.0f);
        m_auto_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "auto_queue_fire_dist_med", 15.0f);
        m_auto_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, queue_sect, "auto_queue_fire_dist_far", 30.0f);
    } else {
        m_pstl_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_min_queue_size_far", 1);
        m_pstl_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_max_queue_size_far", 1);
        m_pstl_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_min_queue_interval_far", 1000);
        m_pstl_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_max_queue_interval_far", 1250);

        m_pstl_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_min_queue_size_medium", 2);
        m_pstl_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_max_queue_size_medium", 4);
        m_pstl_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_min_queue_interval_medium", 750);
        m_pstl_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_max_queue_interval_medium", 1000);

        m_pstl_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_min_queue_size_close", 3);
        m_pstl_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_max_queue_size_close", 5);
        m_pstl_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_min_queue_interval_close", 500);
        m_pstl_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "pstl_max_queue_interval_close", 750);

        m_shtg_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_min_queue_size_far", 1);
        m_shtg_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_max_queue_size_far", 1);
        m_shtg_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_min_queue_interval_far", 1250);
        m_shtg_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_max_queue_interval_far", 1500);

        m_shtg_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_min_queue_size_medium", 1);
        m_shtg_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_max_queue_size_medium", 1);
        m_shtg_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_min_queue_interval_medium", 750);
        m_shtg_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_max_queue_interval_medium", 1250);

        m_shtg_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_min_queue_size_close", 1);
        m_shtg_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_max_queue_size_close", 1);
        m_shtg_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_min_queue_interval_close", 500);
        m_shtg_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "shtg_max_queue_interval_close", 1000);

        m_snp_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_min_queue_size_far", 1);
        m_snp_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_max_queue_size_far", 1);
        m_snp_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_min_queue_interval_far", 3000);
        m_snp_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_max_queue_interval_far", 4000);

        m_snp_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_min_queue_size_medium", 1);
        m_snp_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_max_queue_size_medium", 1);
        m_snp_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_min_queue_interval_medium", 3000);
        m_snp_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_max_queue_interval_medium", 4000);

        m_snp_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_min_queue_size_close", 1);
        m_snp_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_max_queue_size_close", 1);
        m_snp_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_min_queue_interval_close", 3000);
        m_snp_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "snp_max_queue_interval_close", 4000);

        m_mchg_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_min_queue_size_far", 1);
        m_mchg_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_max_queue_size_far", 6);
        m_mchg_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_min_queue_interval_far", 500);
        m_mchg_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_max_queue_interval_far", 1000);

        m_mchg_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_min_queue_size_medium", 4);
        m_mchg_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_max_queue_size_medium", 6);
        m_mchg_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_min_queue_interval_medium", 500);
        m_mchg_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_max_queue_interval_medium", 750);

        m_mchg_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_min_queue_size_close", 4);
        m_mchg_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_max_queue_size_close", 10);
        m_mchg_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_min_queue_interval_close", 300);
        m_mchg_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "mchg_max_queue_interval_close", 500);

        m_auto_min_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_min_queue_size_far", 1);
        m_auto_max_queue_size_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_max_queue_size_far", 6);
        m_auto_min_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_min_queue_interval_far", 500);
        m_auto_max_queue_interval_far =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_max_queue_interval_far", 1000);

        m_auto_min_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_min_queue_size_medium", 4);
        m_auto_max_queue_size_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_max_queue_size_medium", 6);
        m_auto_min_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_min_queue_interval_medium", 500);
        m_auto_max_queue_interval_medium =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_max_queue_interval_medium", 750);

        m_auto_min_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_min_queue_size_close", 4);
        m_auto_max_queue_size_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_max_queue_size_close", 10);
        m_auto_min_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_min_queue_interval_close", 300);
        m_auto_max_queue_interval_close =
            READ_IF_EXISTS(pSettings, r_u32, *cNameSect(), "auto_max_queue_interval_close", 500);

        //		m_pstl_queue_fire_dist_close		=
        //READ_IF_EXISTS(pSettings,r_float,*cNameSect(),"pstl_queue_fire_dist_close", 15.0f);
        m_pstl_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "pstl_queue_fire_dist_med", 15.0f);
        m_pstl_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "pstl_queue_fire_dist_far", 30.0f);
        //		m_shtg_queue_fire_dist_close		=
        //READ_IF_EXISTS(pSettings,r_float,*cNameSect(),"shtg_queue_fire_dist_close", 15.0f);
        m_shtg_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "shtg_queue_fire_dist_med", 15.0f);
        m_shtg_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "shtg_queue_fire_dist_far", 30.0f);
        //		m_snp_queue_fire_dist_close			=
        //READ_IF_EXISTS(pSettings,r_float,*cNameSect(),"snp_queue_fire_dist_close", 15.0f);
        m_snp_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "snp_queue_fire_dist_med", 15.0f);
        m_snp_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "snp_queue_fire_dist_far", 30.0f);
        //		m_mchg_queue_fire_dist_close			=
        //READ_IF_EXISTS(pSettings,r_float,*cNameSect(),"mchg_queue_fire_dist_close", 15.0f);
        m_mchg_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "mchg_queue_fire_dist_med", 15.0f);
        m_mchg_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "mchg_queue_fire_dist_far", 30.0f);
        //		m_auto_queue_fire_dist_close		=
        //READ_IF_EXISTS(pSettings,r_float,**cNameSect(),"auto_queue_fire_dist_close", 15.0f);
        m_auto_queue_fire_dist_med =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "auto_queue_fire_dist_med", 15.0f);
        m_auto_queue_fire_dist_far =
            READ_IF_EXISTS(pSettings, r_float, *cNameSect(), "auto_queue_fire_dist_far", 30.0f);
    }
    m_power_fx_factor = pSettings->r_float(section, "power_fx_factor");
}

void CAI_Stalker::Die(CObject* who) {
    movement().on_death();

    notify_on_wounded_or_killed(who);

    SelectAnimation(XFORM().k, movement().detail().direction(), movement().speed());

    if (m_death_sound_enabled) {
        sound().set_sound_mask((u32)eStalkerSoundMaskDie);
        if (is_special_killer(who))
            sound().play(eStalkerSoundDieInAnomaly);
        else
            sound().play(eStalkerSoundDie);
    }

    m_hammer_is_clutched =
        m_clutched_hammer_enabled &&
        !CObjectHandler::planner().m_storage.property(ObjectHandlerSpace::eWorldPropertyStrapped) &&
        !::Random.randI(0, 2);

    inherited::Die(who);

    //запретить использование слотов в инвенторе
    inventory().SetSlotsUseful(false);

}

void CAI_Stalker::Load(LPCSTR section) {
    CCustomMonster::Load(section);
    CObjectHandler::Load(section);
    sight().Load(section);

    // skeleton physics
    m_pPhysics_support->in_Load(section);

    m_can_select_items = !!pSettings->r_bool(section, "can_select_items");
}

BOOL CAI_Stalker::net_Spawn(CSE_Abstract* DC) {
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeHumanStalker* tpHuman = smart_cast<CSE_ALifeHumanStalker*>(e);
    R_ASSERT(tpHuman);

    // static bool first_time			= true;
    // if ( first_time ) {
    //	tpHuman->o_Position.z		-= 3.f;
    //	first_time					= false;
    //}

    m_group_behaviour = !!tpHuman->m_flags.test(CSE_ALifeObject::flGroupBehaviour);

    if (!CObjectHandler::net_Spawn(DC) || !inherited::net_Spawn(DC))
        return (FALSE);

    set_money(tpHuman->m_dwMoney, false);

    animation().reload();

    movement().m_head.current.yaw = movement().m_head.target.yaw = movement().m_body.current.yaw =
        movement().m_body.target.yaw = angle_normalize_signed(-tpHuman->o_torso.yaw);
    movement().m_body.current.pitch = movement().m_body.target.pitch = 0;

    if (ai().game_graph().valid_vertex_id(tpHuman->m_tGraphID))
        ai_location().game_vertex(tpHuman->m_tGraphID);

    if (ai().game_graph().valid_vertex_id(tpHuman->m_tNextGraphID) &&
        movement().restrictions().accessible(
            ai().game_graph().vertex(tpHuman->m_tNextGraphID)->level_point()))
        movement().set_game_dest_vertex(tpHuman->m_tNextGraphID);

    R_ASSERT2(ai().get_game_graph() && ai().get_level_graph() && ai().get_cross_table() &&
                  (ai().level_graph().level_id() != u32(-1)),
              "There is no AI-Map, level graph, cross table, or graph is not compiled into the "
              "game graph!");

    setEnabled(TRUE);

    if (!Level().CurrentViewEntity())
        Level().SetEntity(this);

    if (!g_Alive())
        sound().set_sound_mask(u32(eStalkerSoundMaskDie));

    //загрузить иммунитеты из модельки сталкера
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(pKinematics);
    CInifile* ini = pKinematics->LL_UserData();
    if (ini) {
        if (ini->section_exist("immunities")) {
            LPCSTR imm_sect = ini->r_string("immunities", "immunities_sect");
            conditions().LoadImmunities(imm_sect, pSettings);
        }

        if (ini->line_exist("bone_protection", "bones_protection_sect")) {
            m_boneHitProtection = xr_new<SBoneProtections>();
            m_boneHitProtection->reload(ini->r_string("bone_protection", "bones_protection_sect"),
                                        pKinematics);
        }
    }

    //вычислить иммунета в зависимости от ранга
    static float novice_rank_immunity =
        pSettings->r_float("ranks_properties", "immunities_novice_k");
    static float expirienced_rank_immunity =
        pSettings->r_float("ranks_properties", "immunities_experienced_k");

    static float novice_rank_visibility =
        pSettings->r_float("ranks_properties", "visibility_novice_k");
    static float expirienced_rank_visibility =
        pSettings->r_float("ranks_properties", "visibility_experienced_k");

    static float novice_rank_dispersion =
        pSettings->r_float("ranks_properties", "dispersion_novice_k");
    static float expirienced_rank_dispersion =
        pSettings->r_float("ranks_properties", "dispersion_experienced_k");

    CHARACTER_RANK_VALUE rank = Rank();
    clamp(rank, 0, 100);
    float rank_k = float(rank) / 100.f;
    m_fRankImmunity =
        novice_rank_immunity + (expirienced_rank_immunity - novice_rank_immunity) * rank_k;
    m_fRankVisibility =
        novice_rank_visibility + (expirienced_rank_visibility - novice_rank_visibility) * rank_k;
    m_fRankDisperison = expirienced_rank_dispersion +
                        (novice_rank_dispersion - expirienced_rank_dispersion) * (1 - rank_k);

    if (!fis_zero(SpecificCharacter().panic_threshold()))
        m_panic_threshold = SpecificCharacter().panic_threshold();

    sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));

#ifdef _DEBUG
    if (ai().get_alife() && !Level().MapManager().HasMapLocation("debug_stalker", ID())) {
        CMapLocation* map_location = Level().MapManager().AddMapLocation("debug_stalker", ID());

        map_location->SetHint(cName());
    }
#endif // _DEBUG

    if (SpecificCharacter().terrain_sect().size()) {
        movement().locations().Load(*SpecificCharacter().terrain_sect());
    }

    sight().update();
    Exec_Look(.001f);

    m_pPhysics_support->in_NetSpawn(e);

    return (TRUE);
}

void CAI_Stalker::net_Destroy() {
    inherited::net_Destroy();
    CInventoryOwner::net_Destroy();
    m_pPhysics_support->in_NetDestroy();

    Device.remove_from_seq_parallel(
        fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler));

#ifdef DEBUG
    fastdelegate::FastDelegate0<> f =
        fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler);
    xr_vector<fastdelegate::FastDelegate0<>>::const_iterator I;
    I = std::find(Device.seqParallel.begin(), Device.seqParallel.end(), f);
    VERIFY(I == Device.seqParallel.end());
#endif // DEBUG

    xr_delete(m_ce_close);
    xr_delete(m_ce_far);
    xr_delete(m_ce_best);
    xr_delete(m_ce_angle);
    xr_delete(m_ce_safe);
    xr_delete(m_ce_ambush);
    xr_delete(m_boneHitProtection);
}

void CAI_Stalker::net_Save(NET_Packet& P) {
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
}

BOOL CAI_Stalker::net_SaveRelevant() {
    return (inherited::net_SaveRelevant() || BOOL(PPhysicsShell() != NULL));
}

void CAI_Stalker::net_Export(NET_Packet& P) {
    R_ASSERT(Local());

    // export last known packet
    R_ASSERT(!NET.empty());
    net_update& N = NET.back();
    //	P.w_float						(inventory().TotalWeight());
    //	P.w_u32							(m_dwMoney);

    P.w_float(GetfHealth());

    P.w_u32(N.dwTimeStamp);
    P.w_u8(0);
    P.w_vec3(N.p_pos);
    P.w_float /*w_angle8*/ (N.o_model);
    P.w_float /*w_angle8*/ (N.o_torso.yaw);
    P.w_float /*w_angle8*/ (N.o_torso.pitch);
    P.w_float /*w_angle8*/ (N.o_torso.roll);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));

    float f1 = 0;
    GameGraph::_GRAPH_ID l_game_vertex_id = ai_location().game_vertex_id();
    P.w(&l_game_vertex_id, sizeof(l_game_vertex_id));
    P.w(&l_game_vertex_id, sizeof(l_game_vertex_id));
    //	P.w						(&f1,
    //sizeof(f1)); 	P.w						(&f1,
    //sizeof(f1));
    if (ai().game_graph().valid_vertex_id(l_game_vertex_id)) {
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.w(&f1, sizeof(f1));
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.w(&f1, sizeof(f1));
    } else {
        P.w(&f1, sizeof(f1));
        P.w(&f1, sizeof(f1));
    }

    P.w_stringZ(m_sStartDialog);
}

void CAI_Stalker::net_Import(NET_Packet& P) {
    R_ASSERT(Remote());
    net_update N;

    u8 flags;

    P.r_float();
    set_money(P.r_u32(), false);

    float health;
    P.r_float(health);
    SetfHealth(health);
    //	fEntityHealth = health;

    P.r_u32(N.dwTimeStamp);
    P.r_u8(flags);
    P.r_vec3(N.p_pos);
    P.r_float /*r_angle8*/ (N.o_model);
    P.r_float /*r_angle8*/ (N.o_torso.yaw);
    P.r_float /*r_angle8*/ (N.o_torso.pitch);
    P.r_float /*r_angle8*/ (N.o_torso.roll);
    id_Team = P.r_u8();
    id_Squad = P.r_u8();
    id_Group = P.r_u8();

    GameGraph::_GRAPH_ID graph_vertex_id = movement().game_dest_vertex_id();
    P.r(&graph_vertex_id, sizeof(GameGraph::_GRAPH_ID));
    graph_vertex_id = ai_location().game_vertex_id();
    P.r(&graph_vertex_id, sizeof(GameGraph::_GRAPH_ID));

    if (NET.empty() || (NET.back().dwTimeStamp < N.dwTimeStamp)) {
        NET.push_back(N);
        NET_WasInterpolating = TRUE;
    }

    P.r_float();
    P.r_float();

    P.r_stringZ(m_sStartDialog);

    setVisible(TRUE);
    setEnabled(TRUE);
}

void CAI_Stalker::update_object_handler() {
    if (!g_Alive())
        return;

    try {
        try {
            CObjectHandler::update();
        }
#ifdef DEBUG
        catch (luabind::cast_failed& message) {
            Msg("! Expression \"%s\" from luabind::object to %s", message.what(),
                message.info()->name());
            throw;
        }
#endif
        catch (std::exception& message) {
            Msg("! Expression \"%s\"", message.what());
            throw;
        } catch (...) {
            throw;
        }
    } catch (...) {
        CObjectHandler::set_goal(eObjectActionIdle);
        CObjectHandler::update();
    }
}

void CAI_Stalker::create_anim_mov_ctrl(CBlend* b, Fmatrix* start_pose, bool local_animation) {
    inherited::create_anim_mov_ctrl(b, start_pose, local_animation);
}

void CAI_Stalker::destroy_anim_mov_ctrl() {
    inherited::destroy_anim_mov_ctrl();

    if (!g_Alive())
        return;

    if (getDestroy())
        return;

    movement().m_head.current.yaw = movement().m_body.current.yaw;
    movement().m_head.current.pitch = movement().m_body.current.pitch;
    movement().m_head.target.yaw = movement().m_body.current.yaw;
    movement().m_head.target.pitch = movement().m_body.current.pitch;

    movement().cleanup_after_animation_selector();
    movement().update(0);
}

void CAI_Stalker::UpdateCL() {
    START_PROFILE("stalker")
    START_PROFILE("stalker/client_update")
    VERIFY2(PPhysicsShell() || getEnabled(), *cName());

    if (g_Alive()) {
        if (g_mt_config.test(mtObjectHandler) && CObjectHandler::planner().initialized()) {
            fastdelegate::FastDelegate0<> f =
                fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler);
#ifdef DEBUG
            xr_vector<fastdelegate::FastDelegate0<>>::const_iterator I;
            I = std::find(Device.seqParallel.begin(), Device.seqParallel.end(), f);
            VERIFY(I == Device.seqParallel.end());
#endif
            Device.seqParallel.push_back(
                fastdelegate::FastDelegate0<>(this, &CAI_Stalker::update_object_handler));
        } else {
            START_PROFILE("stalker/client_update/object_handler")
            update_object_handler();
            STOP_PROFILE
        }

        if ((movement().speed(character_physics_support()->movement()) > EPS_L) &&
            (eMovementTypeStand != movement().movement_type()) &&
            (eMentalStateDanger == movement().mental_state())) {
            if ((eBodyStateStand == movement().body_state()) &&
                (eMovementTypeRun == movement().movement_type())) {
                sound().play(eStalkerSoundRunningInDanger);
            } else {
                //				sound().play	(eStalkerSoundWalkingInDanger);
            }
        }
    }

    START_PROFILE("stalker/client_update/inherited")
    inherited::UpdateCL();
    STOP_PROFILE

    START_PROFILE("stalker/client_update/physics")
    m_pPhysics_support->in_UpdateCL();
    STOP_PROFILE

    if (g_Alive()) {
        START_PROFILE("stalker/client_update/sight_manager")
        VERIFY(!m_pPhysicsShell);
        try {
            sight().update();
        } catch (...) {
            sight().setup(CSightAction(SightManager::eSightTypeCurrentDirection));
            sight().update();
        }

        Exec_Look(client_update_fdelta());
        STOP_PROFILE

        START_PROFILE("stalker/client_update/step_manager")
        CStepManager::update(false);
        STOP_PROFILE

        START_PROFILE("stalker/client_update/weapon_shot_effector")
        if (weapon_shot_effector().IsActive())
            weapon_shot_effector().Update();
        STOP_PROFILE
    }
#ifdef DEBUG
    debug_text();
#endif
    STOP_PROFILE
    STOP_PROFILE
}

void CAI_Stalker ::PHHit(SHit& H) { m_pPhysics_support->in_Hit(H, false); }

CPHDestroyable* CAI_Stalker::ph_destroyable() {
    return smart_cast<CPHDestroyable*>(character_physics_support());
}

#include "../../enemy_manager.h"

// Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 ( plan step 3c, the FPS with many NPC ) - the split of the NPC
// update ( his test of 2026-12-10 19:22: in the long frames of the fights the scheduler took about 19 ms, of it AI think
// 3.4..3.9 ms and the object scripts 4.0..4.9 ms, the rest not split ). While "cpu_frame_stats 1" each stalker update
// ( CAI_Stalker::shedule_Update ) is measured by its parts: the object handler made ( rare ), the delayed animation
// callbacks and the agent manager, the vision, the memory, the inherited update ( of it the object scripts, the frame
// part FP_OBJECT_SCRIPTS ), the think ( of it the brain and the movement, CAI_Stalker::Think ), the feel touch, the
// inventory, the physics; each monster update ( CCustomMonster::shedule_Update, CustomMonster.cpp ) by the vision, the
// memory, the inherited update, the think, the action. Every 5 s ( CLevel::OnFrame, after the ruler C-1 ) the lines
// "* Crowd NPC update ( C-2 )": the average of a frame, the worst frame, the slowest stalker update. Only measured: the
// same game.
// Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 ( крок 3в плану, FPS з багатьма NPC ) - розклад оновлення NPC
// ( його тест 2026-12-10 19:22: у довгих кадрах боїв планувальник забирав близько 19 мс, з них AI think 3.4..3.9 мс і
// скрипти об'єктів 4.0..4.9 мс, решта не розкладена ). Поки "cpu_frame_stats 1", кожне оновлення сталкера
// ( CAI_Stalker::shedule_Update ) вимірюється за його частинами: створення обробника об'єктів ( рідко ), відкладені
// виклики анімацій і менеджер агентів, зір, пам'ять, успадковане оновлення ( з нього скрипти об'єктів, частина кадру
// FP_OBJECT_SCRIPTS ), мислення ( з нього мозок і рух, CAI_Stalker::Think ), дотик, інвентар, фізика; кожне оновлення
// монстра ( CCustomMonster::shedule_Update, CustomMonster.cpp ) - за зором, пам'яттю, успадкованим оновленням,
// мисленням, дією. Кожні 5 с ( CLevel::OnFrame, після лінійки C-1 ) рядки "* Crowd NPC update ( C-2 )": середнє за
// кадр, найгірший кадр, найповільніше оновлення сталкера. Лише замір: та сама гра.
namespace {
enum : u32 {
    CROWD_NPC_HANDLER,   // the object handler made ( rare ) / створення обробника об'єктів ( рідко )
    CROWD_NPC_CALLBACKS, // the delayed animation callbacks, the agent manager / відкладені виклики анімацій, менеджер агентів
    CROWD_NPC_VISION,    // Exec_Visibility / зір
    CROWD_NPC_MEMORY,    // the memory / пам'ять
    CROWD_NPC_INHERITED, // CEntityAlive::shedule_Update / успадковане оновлення
    CROWD_NPC_SCRIPTS,   // of it: the object scripts ( FP_OBJECT_SCRIPTS ) / з нього: скрипти об'єктів
    CROWD_NPC_THINK,     // ProcessScripts or Think / мислення
    CROWD_NPC_BRAIN,     // of it: brain().update / з нього: мозок
    CROWD_NPC_MOVEMENT,  // of it: movement().update / з нього: рух
    CROWD_NPC_FEEL,      // feel_touch_update / дотик
    CROWD_NPC_INVENTORY, // UpdateInventoryOwner / інвентар
    CROWD_NPC_PHYSICS,   // the physics support's update / оновлення підтримки фізики
    CROWD_NPC_ACTION,    // the monster's Exec_Action / дія монстра
    CROWD_NPC_PARTS
};
// the parts not inside another part: the whole update = their sum + the rest
// частини, що не всередині іншої частини: усе оновлення = їхня сума + решта
const u32 cn_outer_parts[] = {CROWD_NPC_HANDLER, CROWD_NPC_CALLBACKS, CROWD_NPC_VISION,  CROWD_NPC_MEMORY,
                              CROWD_NPC_INHERITED, CROWD_NPC_THINK, CROWD_NPC_FEEL, CROWD_NPC_INVENTORY,
                              CROWD_NPC_PHYSICS, CROWD_NPC_ACTION};

// one stalker update being measured / одне оновлення сталкера, що вимірюється
struct crowd_npc_update {
    const CAI_Stalker* npc;
    u64 ticks[CROWD_NPC_PARTS];
    u64 seen;    // the vision's list after the vision / список зору після зору
    u32 visions; // the vision's runs / запуски зору
};
crowd_npc_update* cn_current = nullptr; // nullptr while no stalker update is measured / nullptr, поки жодне не вимірюється

// one kind ( the stalkers or the monsters ) in the window / один вид ( сталкери або монстри ) у вікні
struct crowd_npc_kind {
    u32 updates;
    u64 whole;
    u64 ticks[CROWD_NPC_PARTS];
    u32 frame;       // Device.dwFrame of frame_whole / Device.dwFrame для frame_whole
    u64 frame_whole; // the updates of this frame so far / оновлення цього кадру досі
    u64 worst;       // the updates of the worst frame / оновлення найгіршого кадру
};

// the window of 5 s / вікно 5 с
struct crowd_npc_window {
    u64 start;  // frame_part_now(), 0 = not started / 0 = не почалося
    u32 frames; // the calls of CLevel::OnFrame / виклики CLevel::OnFrame
    crowd_npc_kind stalkers;
    crowd_npc_kind monsters;
    u64 seen;    // the stalkers' vision lists, summed / списки зору сталкерів, сума
    u32 visions; // the stalkers' vision runs / запуски зору сталкерів
    u64 slowest; // the slowest stalker update / найповільніше оновлення сталкера
    u64 slowest_ticks[CROWD_NPC_PARTS];
    string128 slowest_name;
};
crowd_npc_window cn_window = {};

double cn_ms(u64 ticks) { return CPU::qpc_freq ? double(ticks) * 1000.0 / double(CPU::qpc_freq) : 0.0; }

// one update into its kind; a new Device.dwFrame closes the previous frame
// одне оновлення до його виду; новий Device.dwFrame закриває попередній кадр
void cn_put(crowd_npc_kind& k, u64 whole, const u64 (&ticks)[CROWD_NPC_PARTS]) {
    ++k.updates;
    k.whole += whole;
    for (u32 i = 0; i < CROWD_NPC_PARTS; ++i)
        k.ticks[i] += ticks[i];
    if (k.frame != Device.dwFrame) {
        if (k.frame_whole > k.worst)
            k.worst = k.frame_whole;
        k.frame = Device.dwFrame;
        k.frame_whole = 0;
    }
    k.frame_whole += whole;
}

// a kind's rest: the whole update without its outer parts / решта виду: усе оновлення без його зовнішніх частин
u64 cn_rest(const crowd_npc_kind& k) {
    u64 known = 0;
    for (const u32 part : cn_outer_parts)
        known += k.ticks[part];
    return k.whole > known ? k.whole - known : 0;
}

// a part's start: 0 while no stalker update is measured / початок частини: 0, поки оновлення сталкера не вимірюється
inline u64 crowd_npc_begin() { return cn_current ? frame_part_now() : 0; }

// a part's end: its time into the measured update / кінець частини: її час до оновлення, що вимірюється
inline void crowd_npc_end(u32 part, u64 start) {
    if (start)
        cn_current->ticks[part] += frame_part_now() - start;
}

// the vision's end: its time and its list ( Feel::Vision::feel_visible: the objects in its view, it traces them )
// кінець зору: його час і його список ( Feel::Vision::feel_visible: об'єкти в його полі зору, він їх трасує )
inline void crowd_npc_end_vision(u64 start) {
    if (!start)
        return;
    crowd_npc_end(CROWD_NPC_VISION, start);
    cn_current->seen += cn_current->npc->feel_visible.size();
    ++cn_current->visions;
}

// the object scripts of this frame so far ( FP_OBJECT_SCRIPTS ), read only while measured
// скрипти об'єктів цього кадру досі ( FP_OBJECT_SCRIPTS ), читаються лише під час заміру
inline u64 crowd_npc_scripts() {
    u64 ticks = 0;
    u32 calls = 0;
    if (cn_current)
        frame_part_read(FP_OBJECT_SCRIPTS, ticks, calls);
    return ticks;
}

// the inherited update's end: its time and, of it, the object scripts' time
// кінець успадкованого оновлення: його час і, з нього, час скриптів об'єктів
inline void crowd_npc_end_inherited(u64 start, u64 scripts) {
    if (!start)
        return;
    crowd_npc_end(CROWD_NPC_INHERITED, start);
    const u64 scripts_now = crowd_npc_scripts();
    cn_current->ticks[CROWD_NPC_SCRIPTS] += scripts_now >= scripts ? scripts_now - scripts : 0;
}

// one stalker update: from the start of CAI_Stalker::shedule_Update to its end, at its end into the window
// одне оновлення сталкера: від початку CAI_Stalker::shedule_Update до його кінця, у його кінці - до вікна
struct crowd_stalker_scope {
    u64 start;
    crowd_npc_update rec;
    crowd_npc_update* outer;
    explicit crowd_stalker_scope(const CAI_Stalker* npc) : start(frame_part_begin()) {
        if (!start)
            return;
        rec = crowd_npc_update();
        rec.npc = npc;
        outer = cn_current;
        cn_current = &rec;
    }
    ~crowd_stalker_scope() {
        if (!start)
            return;
        const u64 whole = frame_part_now() - start;
        cn_current = outer;
        crowd_npc_window& w = cn_window;
        cn_put(w.stalkers, whole, rec.ticks);
        w.seen += rec.seen;
        w.visions += rec.visions;
        if (whole <= w.slowest)
            return;
        w.slowest = whole;
        for (u32 i = 0; i < CROWD_NPC_PARTS; ++i)
            w.slowest_ticks[i] = rec.ticks[i];
        const shared_str name = rec.npc->cName();
        const shared_str section = rec.npc->cNameSect();
        xr_sprintf(w.slowest_name, "%.60s ( %.60s )", name.c_str() ? name.c_str() : "?",
                   section.c_str() ? section.c_str() : "?");
    }
    crowd_stalker_scope(const crowd_stalker_scope&) = delete;
    crowd_stalker_scope& operator=(const crowd_stalker_scope&) = delete;
};
} // namespace

// CustomMonster.cpp, at the end of a measured monster update ( "cpu_frame_stats 1" only ): its parts into the window
// CustomMonster.cpp, у кінці виміряного оновлення монстра ( лише "cpu_frame_stats 1" ): його частини до вікна
void crowd_monster_put(u64 whole, u64 vision, u64 memory, u64 inherited_update, u64 think, u64 action) {
    u64 ticks[CROWD_NPC_PARTS] = {};
    ticks[CROWD_NPC_VISION] = vision;
    ticks[CROWD_NPC_MEMORY] = memory;
    ticks[CROWD_NPC_INHERITED] = inherited_update;
    ticks[CROWD_NPC_THINK] = think;
    ticks[CROWD_NPC_ACTION] = action;
    cn_put(cn_window.monsters, whole, ticks);
}

// Level.cpp ( CLevel::OnFrame ), once a frame after the ruler C-1: every 5 s the lines of the window, then from zero;
// while "cpu_frame_stats 0" the window stays at zero
// Level.cpp ( CLevel::OnFrame ), раз на кадр після лінійки C-1: кожні 5 с рядки вікна, потім з нуля; поки
// "cpu_frame_stats 0", вікно лишається нульовим
void crowd_npc_print() {
    crowd_npc_window& w = cn_window;
    if (!ps_cpu_frame_stats) {
        if (w.start)
            w = crowd_npc_window();
        return;
    }
    const u64 now = frame_part_now();
    // the first frame: the window starts here, from zero / перший кадр: вікно починається тут, з нуля
    if (!w.start) {
        w = crowd_npc_window();
        w.start = now;
        return;
    }
    ++w.frames;
    if (now - w.start < 5 * CPU::qpc_freq)
        return;
    const double frames = double(w.frames);
    const crowd_npc_kind& s = w.stalkers;
    const crowd_npc_kind& m = w.monsters;
    // the last frame too / і останній кадр
    const u64 s_worst = s.frame_whole > s.worst ? s.frame_whole : s.worst;
    const u64 m_worst = m.frame_whole > m.worst ? m.frame_whole : m.worst;
    if (s.updates)
        Msg("* Crowd NPC update ( C-2 ), stalkers [a frame, avg ms]: %.1f updates, %.2f ms ( worst frame %.2f ) = vision "
            "%.2f ( list %.1f objects ) | memory %.2f | inherited %.2f, of it object scripts %.2f | think %.2f ( brain %.2f, "
            "movement %.2f ) | feel touch %.2f | inventory %.2f | physics %.2f | callbacks + agent %.2f | object handler "
            "%.2f | the rest %.2f | slowest update: %s %.2f ms ( vision %.2f, memory %.2f, think %.2f )",
            s.updates / frames, cn_ms(s.whole) / frames, cn_ms(s_worst), cn_ms(s.ticks[CROWD_NPC_VISION]) / frames,
            w.visions ? double(w.seen) / double(w.visions) : 0.0, cn_ms(s.ticks[CROWD_NPC_MEMORY]) / frames,
            cn_ms(s.ticks[CROWD_NPC_INHERITED]) / frames, cn_ms(s.ticks[CROWD_NPC_SCRIPTS]) / frames,
            cn_ms(s.ticks[CROWD_NPC_THINK]) / frames, cn_ms(s.ticks[CROWD_NPC_BRAIN]) / frames,
            cn_ms(s.ticks[CROWD_NPC_MOVEMENT]) / frames, cn_ms(s.ticks[CROWD_NPC_FEEL]) / frames,
            cn_ms(s.ticks[CROWD_NPC_INVENTORY]) / frames, cn_ms(s.ticks[CROWD_NPC_PHYSICS]) / frames,
            cn_ms(s.ticks[CROWD_NPC_CALLBACKS]) / frames, cn_ms(s.ticks[CROWD_NPC_HANDLER]) / frames,
            cn_ms(cn_rest(s)) / frames, w.slowest_name[0] ? w.slowest_name : "?", cn_ms(w.slowest),
            cn_ms(w.slowest_ticks[CROWD_NPC_VISION]), cn_ms(w.slowest_ticks[CROWD_NPC_MEMORY]),
            cn_ms(w.slowest_ticks[CROWD_NPC_THINK]));
    if (m.updates)
        Msg("* Crowd NPC update ( C-2 ), monsters [a frame, avg ms]: %.1f updates, %.2f ms ( worst frame %.2f ) = vision "
            "%.2f | memory %.2f | inherited %.2f | think %.2f | action %.2f | the rest %.2f",
            m.updates / frames, cn_ms(m.whole) / frames, cn_ms(m_worst), cn_ms(m.ticks[CROWD_NPC_VISION]) / frames,
            cn_ms(m.ticks[CROWD_NPC_MEMORY]) / frames, cn_ms(m.ticks[CROWD_NPC_INHERITED]) / frames,
            cn_ms(m.ticks[CROWD_NPC_THINK]) / frames, cn_ms(m.ticks[CROWD_NPC_ACTION]) / frames,
            cn_ms(cn_rest(m)) / frames);
    w = crowd_npc_window();
    w.start = now;
}

void CAI_Stalker::shedule_Update(u32 DT) {
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - this update measured by its parts ( crowd_stalker_scope
    // above; only while "cpu_frame_stats 1" )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - це оновлення вимірюється за його частинами
    // ( crowd_stalker_scope вище; лише поки "cpu_frame_stats 1" )
    crowd_stalker_scope crowd_update(this);
    START_PROFILE("stalker")
    START_PROFILE("stalker/schedule_update")
    VERIFY2(getEnabled() || PPhysicsShell(), *cName());

    if (!CObjectHandler::planner().initialized()) {
        START_PROFILE("stalker/client_update/object_handler")
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the object handler made ( rare )
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - створення обробника об'єктів ( рідко )
        const u64 crowd_handler = crowd_npc_begin();
        update_object_handler();
        crowd_npc_end(CROWD_NPC_HANDLER, crowd_handler);
        STOP_PROFILE
    }
    //	if (Position().distance_to(Level().CurrentEntity()->Position()) <= 50.f)
    //		Msg				("[%6d][SH][%s]",Device.dwTimeGlobal,*cName());
    // Queue shrink
    VERIFY(xr::valid(Position()));
    u32 dwTimeCL = Level().timeServer() - NET_Latency;
    VERIFY(!NET.empty());
    while ((NET.size() > 2) && (NET[1].dwTimeStamp < dwTimeCL))
        NET.pop_front();

    Fvector vNewPosition = Position();
    VERIFY(xr::valid(Position()));
    // *** general stuff
    float dt = float(DT) / 1000.f;

    if (g_Alive()) {
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the delayed animation callbacks and the agent manager
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - відкладені виклики анімацій і менеджер агентів
        const u64 crowd_callbacks = crowd_npc_begin();
        animation().play_delayed_callbacks();

#ifndef USE_SCHEDULER_IN_AGENT_MANAGER
        agent_manager().update();
#endif // USE_SCHEDULER_IN_AGENT_MANAGER
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the end of the callbacks and the agent manager
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - кінець викликів анімацій і менеджера агентів
        crowd_npc_end(CROWD_NPC_CALLBACKS, crowd_callbacks);

//		bool			check = !!memory().enemy().selected();
#if 0 // def DEBUG
		memory().visual().check_visibles();
#endif
        if (false && g_mt_config.test(mtAiVision))
            Device.seqParallel.push_back(
                fastdelegate::FastDelegate0<>(this, &CCustomMonster::Exec_Visibility));
        else {
            START_PROFILE("stalker/schedule_update/vision")
            // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the vision, then its list ( Feel::Vision::feel_visible )
            // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - зір, потім його список ( Feel::Vision::feel_visible )
            const u64 crowd_vision = crowd_npc_begin();
            Exec_Visibility();
            crowd_npc_end_vision(crowd_vision);
            STOP_PROFILE
        }

        START_PROFILE("stalker/schedule_update/memory")
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the memory: process_enemies and memory().update
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - пам'ять: process_enemies і memory().update
        const u64 crowd_memory = crowd_npc_begin();

        START_PROFILE("stalker/schedule_update/memory/process")
        process_enemies();
        STOP_PROFILE

        START_PROFILE("stalker/schedule_update/memory/update")
        memory().update(dt);
        STOP_PROFILE

        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the end of the memory
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - кінець пам'яті
        crowd_npc_end(CROWD_NPC_MEMORY, crowd_memory);
        STOP_PROFILE
    }

    START_PROFILE("stalker/schedule_update/inherited")
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the inherited update ( CEntityAlive::shedule_Update ) and, of
    // it, the object scripts ( FP_OBJECT_SCRIPTS )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - успадковане оновлення ( CEntityAlive::shedule_Update ) і, з
    // нього, скрипти об'єктів ( FP_OBJECT_SCRIPTS )
    const u64 crowd_scripts = crowd_npc_scripts();
    const u64 crowd_inherited = crowd_npc_begin();
    inherited::inherited::shedule_Update(DT);
    crowd_npc_end_inherited(crowd_inherited, crowd_scripts);
    STOP_PROFILE

    if (Remote()) {
    } else {
        // here is monster AI call
        VERIFY(xr::valid(Position()));
        m_fTimeUpdateDelta = dt;
        Device.Statistic->AI_Think.Begin();
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the think: ProcessScripts or Think ( of it the brain and
        // the movement, CAI_Stalker::Think below )
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - мислення: ProcessScripts або Think ( з нього мозок і
        // рух, CAI_Stalker::Think нижче )
        const u64 crowd_think = crowd_npc_begin();
        if (GetScriptControl())
            ProcessScripts();
        else
#ifdef DEBUG
            if (Device.dwFrame > (spawn_time() + g_AI_inactive_time))
#endif
            Think();
        // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the end of the think
        // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - кінець мислення
        crowd_npc_end(CROWD_NPC_THINK, crowd_think);
        m_dwLastUpdateTime = Device.dwTimeGlobal;
        Device.Statistic->AI_Think.End();
        VERIFY(xr::valid(Position()));

        // Look and action streams
        float temp = conditions().health();
        if (temp > 0) {
            START_PROFILE("stalker/schedule_update/feel_touch")
            // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the feel touch
            // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - дотик
            const u64 crowd_feel = crowd_npc_begin();
            Fvector C;
            float R;
            Center(C);
            R = Radius();
            feel_touch_update(C, R);
            crowd_npc_end(CROWD_NPC_FEEL, crowd_feel);
            STOP_PROFILE

            START_PROFILE("stalker/schedule_update/net_update")
            net_update uNext;
            uNext.dwTimeStamp = Level().timeServer();
            uNext.o_model = movement().m_body.current.yaw;
            uNext.o_torso = movement().m_head.current;
            uNext.p_pos = vNewPosition;
            uNext.fHealth = GetfHealth();
            NET.push_back(uNext);
            STOP_PROFILE
        } else {
            START_PROFILE("stalker/schedule_update/net_update")
            net_update uNext;
            uNext.dwTimeStamp = Level().timeServer();
            uNext.o_model = movement().m_body.current.yaw;
            uNext.o_torso = movement().m_head.current;
            uNext.p_pos = vNewPosition;
            uNext.fHealth = GetfHealth();
            NET.push_back(uNext);
            STOP_PROFILE
        }
    }
    VERIFY(xr::valid(Position()));

    START_PROFILE("stalker/schedule_update/inventory_owner")
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the inventory
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - інвентар
    const u64 crowd_inventory = crowd_npc_begin();
    UpdateInventoryOwner(DT);
    crowd_npc_end(CROWD_NPC_INVENTORY, crowd_inventory);
    STOP_PROFILE

    //#ifdef DEBUG
    //	if (psAI_Flags.test(aiALife)) {
    //		smart_cast<CSE_ALifeHumanStalker*>(ai().alife().objects().object(ID()))->check_inventory_consistency();
    //	}
    //#endif

    START_PROFILE("stalker/schedule_update/physics")
    VERIFY(xr::valid(Position()));
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the physics
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - фізика
    const u64 crowd_physics = crowd_npc_begin();
    m_pPhysics_support->in_shedule_Update(DT);
    crowd_npc_end(CROWD_NPC_PHYSICS, crowd_physics);
    VERIFY(xr::valid(Position()));
    STOP_PROFILE
    STOP_PROFILE
    STOP_PROFILE
}

float CAI_Stalker::Radius() const {
    float R = inherited::Radius();
    CWeapon* W = smart_cast<CWeapon*>(inventory().ActiveItem());
    if (W)
        R += W->Radius();
    return R;
}

void CAI_Stalker::spawn_supplies() {
    inherited::spawn_supplies();
    CObjectHandler::spawn_supplies();
}

void CAI_Stalker::Think() {
    START_PROFILE("stalker/schedule_update/think")
    u32 update_delta = Device.dwTimeGlobal - m_dwLastUpdateTime;

    START_PROFILE("stalker/schedule_update/think/brain")
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the brain ( a part of the think, CAI_Stalker::shedule_Update )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - мозок ( частина мислення, CAI_Stalker::shedule_Update )
    const u64 crowd_brain = crowd_npc_begin();
    //	try {
    //		try {
    brain().update(update_delta);
//		}
#ifdef DEBUG
//		catch (luabind::cast_failed &message) {
//			Msg						("! Expression \"%s\" from
//luabind::object to %s",message.what(),message.info()->name());  throw;
//		}
#endif
//		catch (std::exception &message) {
//			Msg						("! Expression
//\"%s\"",message.what()); 			throw;
//		}
//		catch (...) {
//			Msg						("! unknown exception
//occured"); 			throw;
//		}
//	}
//	catch(...) {
#ifdef DEBUG
//		Msg						("! Last action being executed :
//%s",brain().current_action().m_action_name);
#endif
    //		brain().setup			(this);
    //		brain().update			(update_delta);
    //	}
    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the end of the brain
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - кінець мозку
    crowd_npc_end(CROWD_NPC_BRAIN, crowd_brain);
    STOP_PROFILE

    START_PROFILE("stalker/schedule_update/think/movement")
    if (!g_Alive())
        return;

    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the movement ( a part of the think,
    // CAI_Stalker::shedule_Update )
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - рух ( частина мислення, CAI_Stalker::shedule_Update )
    const u64 crowd_movement = crowd_npc_begin();
    //	try {
    movement().update(update_delta);
//	}
#if 0  // def DEBUG
	catch (luabind::cast_failed &message) {
		Msg						("! Expression \"%s\" from luabind::object to %s",message.what(),message.info()->name());
		movement().initialize	();
		movement().update		(update_delta);
		throw;
	}
	catch (std::exception &message) {
		Msg						("! Expression \"%s\"",message.what());
		movement().initialize	();
		movement().update		(update_delta);
		throw;
	}
	catch (...) {
		Msg						("! unknown exception occured");
		movement().initialize	();
		movement().update		(update_delta);
		throw;
	}
#endif // DEBUG

    // Written by Ivan Danko, 2026-12-10: Crowd ruler C-2 - the end of the movement
    // Створено (Ivan Danko, 2026-12-10): лінійка Crowd C-2 - кінець руху
    crowd_npc_end(CROWD_NPC_MOVEMENT, crowd_movement);
    STOP_PROFILE
    STOP_PROFILE
}

void CAI_Stalker::SelectAnimation(const Fvector& view, const Fvector& move, float speed) {
    if (!Device.Paused())
        animation().update();
}

const SRotation CAI_Stalker::Orientation() const { return (movement().m_head.current); }

const MonsterSpace::SBoneRotation& CAI_Stalker::head_orientation() const {
    return (movement().head_orientation());
}

void CAI_Stalker::net_Relcase(CObject* O) {
    inherited::net_Relcase(O);

    sight().remove_links(O);
    movement().remove_links(O);

    if (!g_Alive())
        return;

    agent_manager().remove_links(O);
    m_pPhysics_support->in_NetRelcase(O);
}

CMovementManager* CAI_Stalker::create_movement_manager() {
    return (m_movement_manager = xr_new<stalker_movement_manager_smart_cover>(this));
}

CSound_UserDataVisitor* CAI_Stalker::create_sound_visitor() {
    return (m_sound_user_data_visitor = xr_new<CStalkerSoundDataVisitor>(this));
}

CMemoryManager* CAI_Stalker::create_memory_manager() {
    return (xr_new<CMemoryManager>(this, create_sound_visitor()));
}

DLL_Pure* CAI_Stalker::_construct() {
    m_pPhysics_support =
        xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etStalker, this);
    CCustomMonster::_construct();
    CObjectHandler::_construct();
    CStepManager::_construct();

    m_actor_relation_flags.zero();
    m_animation_manager = xr_new<CStalkerAnimationManager>(this);
    m_brain = xr_new<CStalkerPlanner>();
    m_sight_manager = xr_new<CSightManager>(this);
    m_weapon_shot_effector = xr_new<CWeaponShotEffector>();

    return (this);
}

bool CAI_Stalker::use_center_to_aim() const {
    return (!wounded() && (movement().body_state() != eBodyStateCrouch));
}

void CAI_Stalker::UpdateCamera() {
    float new_range = eye_range, new_fov = eye_fov;
    Fvector temp = eye_matrix.k;
    if (g_Alive()) {
        update_range_fov(new_range, new_fov,
                         memory().visual().current_state().m_max_view_distance * eye_range,
                         eye_fov);
        if (weapon_shot_effector().IsActive())
            temp = weapon_shot_effector_direction(temp);
    }

    g_pGameLevel->Cameras().Update(eye_matrix.c, temp, eye_matrix.j, new_fov, .75f, new_range, 0);
}

bool CAI_Stalker::can_attach(const CInventoryItem* inventory_item) const {
    if (already_dead())
        return (false);

    return (CObjectHandler::can_attach(inventory_item));
}

void CAI_Stalker::save(NET_Packet& packet) {
    inherited::save(packet);
    CInventoryOwner::save(packet);
    brain().save(packet);
}

void CAI_Stalker::load(IReader& packet) {
    inherited::load(packet);
    CInventoryOwner::load(packet);
    brain().load(packet);
}

void CAI_Stalker::load_critical_wound_bones() {
    fill_bones_body_parts("head", critical_wound_type_head);
    fill_bones_body_parts("torso", critical_wound_type_torso);
    fill_bones_body_parts("hand_left", critical_wound_type_hand_left);
    fill_bones_body_parts("hand_right", critical_wound_type_hand_right);
    fill_bones_body_parts("leg_left", critical_wound_type_leg_left);
    fill_bones_body_parts("leg_right", critical_wound_type_leg_right);
}

void CAI_Stalker::fill_bones_body_parts(LPCSTR bone_id, const ECriticalWoundType& wound_type) {
    LPCSTR body_parts_section_id = pSettings->r_string(cNameSect(), "body_parts_section_id");
    VERIFY(body_parts_section_id);

    LPCSTR body_part_section_id = pSettings->r_string(body_parts_section_id, bone_id);
    VERIFY(body_part_section_id);

    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    VERIFY(kinematics);

    CInifile::Sect& body_part_section = pSettings->r_section(body_part_section_id);
    auto I = body_part_section.Data.cbegin();
    auto E = body_part_section.Data.cend();
    for (; I != E; ++I)
        m_bones_body_parts.insert(
            // TODO: [imdex] remove shared_str
            std::make_pair(kinematics->LL_BoneID(*(*I).first), u32(wound_type)));
}

void CAI_Stalker::on_before_change_team() {
    m_registered_in_combat_on_migration = agent_manager().member().registered_in_combat(this);
}

void CAI_Stalker::on_after_change_team() {
    if (!m_registered_in_combat_on_migration)
        return;

    agent_manager().member().register_in_combat(this);
}

float CAI_Stalker::shedule_Scale() {
    if (!sniper_update_rate())
        return (inherited::shedule_Scale());

    return (0.f);
}

void CAI_Stalker::aim_bone_id(shared_str const& bone_id) {
    //	IKinematics				*kinematics = smart_cast<IKinematics*>(Visual());
    //	VERIFY2					(kinematics->LL_BoneID(bone_id) != BI_NONE, make_string("Cannot find bone
    //%s",bone_id));
    m_aim_bone_id = bone_id;
}

shared_str const& CAI_Stalker::aim_bone_id() const { return (m_aim_bone_id); }

void aim_target(shared_str const& aim_bone_id, Fvector& result, const CGameObject* object) {
    IKinematics* kinematics = smart_cast<IKinematics*>(object->Visual());
    VERIFY(kinematics);

    // TODO: [imdex] remove shared_str
    u16 bone_id = kinematics->LL_BoneID(*aim_bone_id);
    VERIFY2(bone_id != BI_NONE, make_string("Cannot find bone %s", bone_id));

    Fmatrix const& bone_matrix = kinematics->LL_GetTransform(bone_id);
    Fmatrix final;
    final.mul_43(object->XFORM(), bone_matrix);
    result = final.c;
}

void CAI_Stalker::aim_target(Fvector& result, const CGameObject* object) {
    VERIFY(m_aim_bone_id.size());

    ::aim_target(m_aim_bone_id, result, object);
}

BOOL CAI_Stalker::AlwaysTheCrow() {
    VERIFY(character_physics_support());
    return (character_physics_support()->interactive_motion());
}

smart_cover::cover const* CAI_Stalker::get_current_smart_cover() {
    if (movement().current_params().cover_id() != movement().target_params().cover_id())
        return 0;

    return movement().current_params().cover();
}

smart_cover::loophole const* CAI_Stalker::get_current_loophole() {
    if (movement().current_params().cover_id() != movement().target_params().cover_id())
        return 0;

    if (movement().current_params().cover_loophole_id() !=
        movement().target_params().cover_loophole_id())
        return 0;

    return movement().current_params().cover_loophole();
}

bool CAI_Stalker::can_fire_right_now() {
    if (!ready_to_kill())
        return (false);

    VERIFY(best_weapon());
    CWeapon& best_weapon = smart_cast<CWeapon&>(*this->best_weapon());
    return best_weapon.GetAmmoElapsed() > 0;
}

bool CAI_Stalker::unlimited_ammo() {
    return infinite_ammo() && CObjectHandler::planner().object().g_Alive();
}
