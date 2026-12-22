////////////////////////////////////////////////////////////////////////////
//	Module 		: script_game_object_script3.cpp
//	Created 	: 17.11.2004
//  Modified 	: 17.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Script game object class script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "script_game_object.h"
#include "script_game_object_impl.h"
#include "ai_space.h"
#include "script_engine.h"
#include "cover_evaluators.h"
#include "cover_point.h"
#include "cover_manager.h"
#include "ai/stalker/ai_stalker.h"
#include "stalker_animation_manager.h"
#include "stalker_planner.h"
#include "weapon.h"
#include "inventory.h"
#include "customzone.h"
#include "patrol_path_manager.h"
#include "object_handler_planner.h"
#include "object_handler_space.h"
#include "memory_manager.h"
#include "visual_memory_manager.h"
#include "sound_memory_manager.h"
#include "hit_memory_manager.h"
#include "sight_manager.h"
#include "stalker_movement_manager_smart_cover.h"
#include "movement_manager_space.h"
#include "detail_path_manager_space.h"
#include "level_debug.h"
#include "ai/monsters/BaseMonster/base_monster.h"
#include "trade_parameters.h"
#include "script_ini_file.h"
#include "sound_player.h"
#include "stalker_decision_space.h"
#include "space_restriction_manager.h"
#include "xrRender/Kinematics.h"

namespace MemorySpace {
struct CVisibleObject;
struct CSoundObject;
struct CHitObject;
}; // namespace MemorySpace

const CCoverPoint* CScriptGameObject::best_cover(const Fvector& position,
                                                 const Fvector& enemy_position, float radius,
                                                 float min_enemy_distance,
                                                 float max_enemy_distance) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CGameObject : cannot access class member best_cover!");
        return (0);
    }
    stalker->m_ce_best->setup(enemy_position, min_enemy_distance, max_enemy_distance, 0.f);
    const CCoverPoint* point =
        ai().cover_manager().best_cover(position, radius, *stalker->m_ce_best);
    return (point);
}

const CCoverPoint* CScriptGameObject::safe_cover(const Fvector& position, float radius,
                                                 float min_distance) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CGameObject : cannot access class member best_cover!");
        return (0);
    }
    stalker->m_ce_safe->setup(min_distance);
    const CCoverPoint* point =
        ai().cover_manager().best_cover(position, radius, *stalker->m_ce_safe);
    return (point);
}

const xr_vector<MemorySpace::CVisibleObject>& CScriptGameObject::memory_visible_objects() const {
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CGameObject : cannot access class member memory_visible_objects!");
        NODEFAULT;
    }
    return (monster->memory().visual().objects());
}

const xr_vector<MemorySpace::CSoundObject>& CScriptGameObject::memory_sound_objects() const {
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CGameObject : cannot access class member memory_sound_objects!");
        NODEFAULT;
    }
    return (monster->memory().sound().objects());
}

const xr_vector<MemorySpace::CHitObject>& CScriptGameObject::memory_hit_objects() const {
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CGameObject : cannot access class member memory_hit_objects!");
        NODEFAULT;
    }
    return (monster->memory().hit().objects());
}

void CScriptGameObject::ChangeTeam(u8 team, u8 squad, u8 group) {
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CCustomMonster: cannot access class member ChangeTeam!");
    else
        custom_monster->ChangeTeam(team, squad, group);
}

void CScriptGameObject::SetVisualMemoryEnabled(bool enabled) {
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CCustomMonster: cannot access class member ChangeTeam!");
    else
        custom_monster->memory().visual().enable(enabled);
}

CScriptGameObject* CScriptGameObject::GetEnemy() const {
    CCustomMonster* l_tpCustomMonster = smart_cast<CCustomMonster*>(&object());
    if (l_tpCustomMonster && l_tpCustomMonster->g_Alive()) {
        if (l_tpCustomMonster->GetCurrentEnemy() &&
            !l_tpCustomMonster->GetCurrentEnemy()->getDestroy())
            return (l_tpCustomMonster->GetCurrentEnemy()->lua_game_object());
        else
            return (0);
    } else {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CScriptGameObject : cannot access class member GetEnemy!");
        return (0);
    }
}

CScriptGameObject* CScriptGameObject::GetCorpse() const {
    CCustomMonster* l_tpCustomMonster = smart_cast<CCustomMonster*>(&object());
    if (l_tpCustomMonster)
        if (l_tpCustomMonster->GetCurrentCorpse() &&
            !l_tpCustomMonster->GetCurrentCorpse()->getDestroy())
            return (l_tpCustomMonster->GetCurrentCorpse()->lua_game_object());
        else
            return (0);
    else {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member GetCorpse!");
        return (0);
    }
}

bool CScriptGameObject::CheckTypeVisibility(const char* section_name) {
    CCustomMonster* l_tpCustomMonster = smart_cast<CCustomMonster*>(&object());
    if (l_tpCustomMonster)
        return (l_tpCustomMonster->CheckTypeVisibility(section_name));
    else {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member CheckTypeVisibility!");
        return (false);
    }
}

CScriptGameObject* CScriptGameObject::GetCurrentWeapon() const {
    CAI_Stalker* l_tpStalker = smart_cast<CAI_Stalker*>(&object());
    if (!l_tpStalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member GetCurrentWeapon!");
        return (0);
    }
    CGameObject* current_weapon = l_tpStalker->GetCurrentWeapon();
    return (current_weapon ? current_weapon->lua_game_object() : 0);
}

void CScriptGameObject::deadbody_closed(bool status) {
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member deadbody_closed!");
        return;
    }
    inventoryOwner->deadbody_closed(status);
}

bool CScriptGameObject::deadbody_closed_status() {
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member deadbody_closed_status!");
        return (0);
    }
    return inventoryOwner->deadbody_closed_status();
}

void CScriptGameObject::can_select_weapon(bool status) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member can_select_weapon!");
        return;
    }
    stalker->can_select_weapon(status);
}

bool CScriptGameObject::can_select_weapon() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member can_select_weapon!");
        return (0);
    }
    return stalker->can_select_weapon();
}

void CScriptGameObject::deadbody_can_take(bool status) {
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member deadbody_can_take!");
        return;
    }
    inventoryOwner->deadbody_can_take(status);
}

bool CScriptGameObject::deadbody_can_take_status() {
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member deadbody_can_take_status!");
        return (0);
    }
    return inventoryOwner->deadbody_can_take_status();
}
#include "CustomOutfit.h"

CScriptGameObject* CScriptGameObject::GetCurrentOutfit() const {
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member GetCurrentOutfit!");
        return (0);
    }
    CGameObject* current_equipment = inventoryOwner->GetOutfit();
    return (current_equipment ? current_equipment->lua_game_object() : 0);
}

float CScriptGameObject::GetCurrentOutfitProtection(int hit_type) {
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member GetCurrentOutfitProtection!");
        return (0);
    }
    CGameObject* current_equipment = inventoryOwner->GetOutfit();
    CCustomOutfit* o = smart_cast<CCustomOutfit*>(current_equipment);
    if (!o)
        return 0.0f;

    return o->GetDefHitTypeProtection(ALife::EHitType(hit_type));
}

CScriptGameObject* CScriptGameObject::GetFood() const {
    CAI_Stalker* l_tpStalker = smart_cast<CAI_Stalker*>(&object());
    if (!l_tpStalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member GetFood!");
        return (0);
    }
    CGameObject* food = l_tpStalker->GetFood() ? &l_tpStalker->GetFood()->object() : 0;
    return (food ? food->lua_game_object() : 0);
}

CScriptGameObject* CScriptGameObject::GetMedikit() const {
    CAI_Stalker* l_tpStalker = smart_cast<CAI_Stalker*>(&object());
    if (!l_tpStalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member GetCurrentWeapon!");
        return (0);
    }
    CGameObject* medikit = l_tpStalker->GetMedikit() ? &l_tpStalker->GetMedikit()->object() : 0;
    return (medikit ? medikit->lua_game_object() : 0);
}

LPCSTR CScriptGameObject::GetPatrolPathName() {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        CScriptEntity* script_monster = smart_cast<CScriptEntity*>(&object());
        if (!script_monster) {
            ai().script_engine().script_log(
                ScriptStorage::eLuaMessageTypeError,
                "CGameObject : cannot access class member GetPatrolPathName!");
            return ("");
        } else
            return (script_monster->GetPatrolPathName());
    } else
        return (*stalker->movement().patrol().path_name());
}

void CScriptGameObject::add_animation(LPCSTR animation, bool hand_usage,
                                      bool use_movement_controller) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CGameObject : cannot access class member add_animation!");
        return;
    }

    if (stalker->movement().current_params().cover()) {
        ai().script_engine().script_log(eLuaMessageTypeError,
                                        "Cannot add animation [%s]: object [%s] is in smart_cover!",
                                        animation, stalker->cName().c_str());
    }

    if (stalker->animation().global_selector()) {
        ai().script_engine().script_log(eLuaMessageTypeError,
                                        "Cannot add animation [%s]: global selector is set for "
                                        "object [%s], in_smart_cover returned [%s]!",
                                        animation, stalker->cName().c_str(),
                                        in_smart_cover() ? "true" : "false");
        return;
    }

    stalker->animation().add_script_animation(animation, hand_usage, use_movement_controller);
}

void CScriptGameObject::add_animation(LPCSTR animation, bool hand_usage, Fvector position,
                                      Fvector rotation, bool local_animation) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CGameObject : cannot access class member add_animation!");
        return;
    }

    if (stalker->movement().current_params().cover()) {
        ai().script_engine().script_log(eLuaMessageTypeError,
                                        "Cannot add animation [%s]: object [%s] is in smart_cover!",
                                        animation, stalker->cName().c_str());
    }

    if (stalker->animation().global_selector()) {
        ai().script_engine().script_log(eLuaMessageTypeError,
                                        "Cannot add animation [%s]: global selector is set for "
                                        "object [%s], in_smart_cover returned [%s]!",
                                        animation, stalker->cName().c_str(),
                                        in_smart_cover() ? "true" : "false");
        return;
    }

    stalker->animation().add_script_animation(animation, hand_usage, position, rotation,
                                              local_animation);
}

void CScriptGameObject::clear_animations() {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CGameObject : cannot access class member clear_animations!");
        return;
    }
    stalker->animation().clear_script_animations();
}

int CScriptGameObject::animation_count() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CGameObject : cannot access class member clear_animations!");
        return (-1);
    }
    return ((int)stalker->animation().script_animations().size());
}

Flags32 CScriptGameObject::get_actor_relation_flags() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    THROW(stalker);

    return stalker->m_actor_relation_flags;
}

void CScriptGameObject::set_actor_relation_flags(Flags32 flags) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    THROW(stalker);
    stalker->m_actor_relation_flags = flags;
}

void CScriptGameObject::set_patrol_path(LPCSTR path_name,
                                        const PatrolPathManager::EPatrolStartType patrol_start_type,
                                        const PatrolPathManager::EPatrolRouteType patrol_route_type,
                                        bool random) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().patrol().set_path(path_name, patrol_start_type, patrol_route_type,
                                              random);
}

void CScriptGameObject::inactualize_patrol_path() {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().patrol().make_inactual();
}

void CScriptGameObject::set_dest_level_vertex_id(u32 level_vertex_id) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member set_dest_level_vertex_id!");
    else {

        if (!ai().level_graph().valid_vertex_id(level_vertex_id)) {
#ifdef DEBUG
            ai().script_engine().script_log(
                ScriptStorage::eLuaMessageTypeError,
                "CAI_Stalker : invalid vertex id being setup by action %s!",
                stalker->brain().CStalkerPlanner::current_action().m_action_name);
#endif
            return;
        }
        if (!stalker->movement().restrictions().accessible(level_vertex_id)) {
            ai().script_engine().script_log(
                ScriptStorage::eLuaMessageTypeError,
                "! you are trying to setup destination for the stalker %s, which is not accessible "
                "by its restrictors in[%s] out[%s]",
                stalker->cName().c_str(),
                Level().space_restriction_manager().in_restrictions(stalker->ID()).c_str(),
                Level().space_restriction_manager().out_restrictions(stalker->ID()).c_str());
            return;
        }
        stalker->movement().set_level_dest_vertex(level_vertex_id);
    }
}

void CScriptGameObject::set_dest_game_vertex_id(GameGraph::_GRAPH_ID game_vertex_id) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member set_dest_game_vertex_id!");
    else {

        if (!ai().game_graph().valid_vertex_id(game_vertex_id)) {
#ifdef DEBUG
            ai().script_engine().script_log(
                ScriptStorage::eLuaMessageTypeError,
                "CAI_Stalker : invalid vertex id being setup by action %s!",
                stalker->brain().CStalkerPlanner::current_action().m_action_name);
#endif
            return;
        }
        stalker->movement().set_game_dest_vertex(game_vertex_id);
    }
}
void CScriptGameObject::set_movement_selection_type(ESelectionType selection_type) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member set_movement_selection_type!");
    stalker->movement().game_selector().set_selection_type(selection_type);
}

CHARACTER_RANK_VALUE CScriptGameObject::GetRank() {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member GetRank!");
        return (CHARACTER_RANK_VALUE(0));
    } else
        return (stalker->Rank());
}

void CScriptGameObject::set_desired_position() {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_desired_position(0);
}

void CScriptGameObject::set_desired_position(const Fvector* desired_position) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else {
        THROW2(desired_position || stalker->movement().restrictions().accessible(*desired_position),
               *stalker->cName());
        stalker->movement().set_desired_position(desired_position);
    }
}

void CScriptGameObject::set_desired_direction() {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_desired_direction(0);
}

void CScriptGameObject::set_desired_direction(const Fvector* desired_direction) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else {
        if (fsimilar(desired_direction->magnitude(), 0.f))
            ai().script_engine().script_log(
                ScriptStorage::eLuaMessageTypeError,
                "CAI_Stalker : [%s] set_desired_direction - you passed zero direction!",
                stalker->cName().c_str());
        else {
            if (!fsimilar(desired_direction->magnitude(), 1.f))
                ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                                "CAI_Stalker : [%s] set_desired_direction - you "
                                                "passed non-normalized direction!",
                                                stalker->cName().c_str());
        }

        Fvector direction = *desired_direction;
        direction.normalize_safe();
        stalker->movement().set_desired_direction(&direction);
    }
}

void CScriptGameObject::set_body_state(EBodyState body_state) {
    THROW((body_state == eBodyStateStand) || (body_state == eBodyStateCrouch));
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_body_state(body_state);
}

void CScriptGameObject::set_movement_type(EMovementType movement_type) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_movement_type(movement_type);
}

void CScriptGameObject::set_mental_state(EMentalState mental_state) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else {
#if 0  // def DEBUG
		if (mental_state != eMentalStateDanger) {
			if (stalker->brain().initialized()) {
				if (stalker->brain().current_action_id() == StalkerDecisionSpace::eWorldOperatorCombatPlanner) {
					ai().script_engine().script_log	(ScriptStorage::eLuaMessageTypeError,"CAI_Stalker : set_mental_state is used during universal combat!, object[%s]", stalker->cName().c_str());
//					return;
				}
			}
		}
#endif // DEBUG
        stalker->movement().set_mental_state(mental_state);
    }
}

void CScriptGameObject::set_path_type(MovementManager::EPathType path_type) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_path_type(path_type);
}

void CScriptGameObject::set_detail_path_type(DetailPathManager::EDetailPathType detail_path_type) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_detail_path_type(detail_path_type);
}

MonsterSpace::EBodyState CScriptGameObject::body_state() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member body_state!");
        return (MonsterSpace::eBodyStateStand);
    }
    return (stalker->movement().body_state());
}

MonsterSpace::EBodyState CScriptGameObject::target_body_state() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member body_state!");
        return (MonsterSpace::eBodyStateStand);
    }
    return (stalker->movement().target_body_state());
}

MonsterSpace::EMovementType CScriptGameObject::movement_type() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member movement_type!");
        return (MonsterSpace::eMovementTypeStand);
    }
    return (stalker->movement().movement_type());
}

MonsterSpace::EMovementType CScriptGameObject::target_movement_type() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member target_movement_type!");
        return (MonsterSpace::eMovementTypeStand);
    }
    return (stalker->movement().target_movement_type());
}

MonsterSpace::EMentalState CScriptGameObject::mental_state() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member mental_state!");
        return (MonsterSpace::eMentalStateDanger);
    }
    return (stalker->movement().mental_state());
}

MonsterSpace::EMentalState CScriptGameObject::target_mental_state() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member mental_state!");
        return (MonsterSpace::eMentalStateDanger);
    }
    return (stalker->movement().target_mental_state());
}

MovementManager::EPathType CScriptGameObject::path_type() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CAI_Stalker : cannot access class member path_type!");
        return (MovementManager::ePathTypeNoPath);
    }
    return (stalker->movement().path_type());
}

DetailPathManager::EDetailPathType CScriptGameObject::detail_path_type() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member detail_path_type!");
        return (DetailPathManager::eDetailPathTypeSmooth);
    }
    return (DetailPathManager::eDetailPathTypeSmooth);
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, Fvector* vector3d,
                                  u32 dwLookOverDelay) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else {
        if ((sight_type == SightManager::eSightTypeDirection) && vector3d &&
            (xr::abs(vector3d->magnitude() - 1.f) > .01f)) {
            VERIFY2(false,
                    make_string("non-normalized direction passed [%f][%f][%f]", VPUSH(*vector3d)));
            vector3d->normalize();
        }

        stalker->sight().setup(sight_type, vector3d);
    }
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, bool torso_look, bool path) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(sight_type, torso_look, path);
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, Fvector& vector3d,
                                  bool torso_look = false) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else {
        if ((sight_type == SightManager::eSightTypeDirection) &&
            (xr::abs(vector3d.magnitude() - 1.f) > .01f)) {
            VERIFY2(false,
                    make_string("non-normalized direction passed [%f][%f][%f]", VPUSH(vector3d)));
            vector3d.normalize();
        }

        stalker->sight().setup(sight_type, vector3d, torso_look);
    }
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, Fvector* vector3d) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else {
        if ((sight_type == SightManager::eSightTypeDirection) && vector3d &&
            (xr::abs(vector3d->magnitude() - 1.f) > .01f)) {
            VERIFY2(false,
                    make_string("non-normalized direction passed [%f][%f][%f]", VPUSH(*vector3d)));
            vector3d->normalize();
        }

        stalker->sight().setup(sight_type, vector3d);
    }
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(&object_to_look->object());
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look, bool torso_look) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(&object_to_look->object(), torso_look);
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look, bool torso_look,
                                  bool fire_object) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(&object_to_look->object(), torso_look, fire_object);
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look, bool torso_look,
                                  bool fire_object, bool no_pitch) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(
            CSightAction(&object_to_look->object(), torso_look, fire_object, no_pitch));
}

void CScriptGameObject::set_sight(const CMemoryInfo* memory_object, bool torso_look) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(memory_object, torso_look);
}

// CAI_Stalker
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

u32 CScriptGameObject::GetInventoryObjectCount() const {
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner)
        return (l_tpInventoryOwner->inventory().dwfGetObjectCount());
    else {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member obj_count!");
        return (0);
    }
}

CScriptGameObject* CScriptGameObject::GetActiveItem() {
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner)
        if (l_tpInventoryOwner->inventory().ActiveItem())
            return (l_tpInventoryOwner->inventory().ActiveItem()->object().lua_game_object());
        else
            return (0);
    else {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member activge_item!");
        return (0);
    }
}

CScriptGameObject* CScriptGameObject::GetObjectByName(LPCSTR caObjectName) const {
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner) {
        CInventoryItem* l_tpInventoryItem =
            l_tpInventoryOwner->inventory().GetItemFromInventory(caObjectName);
        CGameObject* l_tpGameObject = smart_cast<CGameObject*>(l_tpInventoryItem);
        if (!l_tpGameObject)
            return (0);
        else
            return (l_tpGameObject->lua_game_object());
    } else {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CScriptGameObject : cannot access class member object!");
        return (0);
    }
}

CScriptGameObject* CScriptGameObject::GetObjectByIndex(int iIndex) const {
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner) {
        CInventoryItem* l_tpInventoryItem =
            l_tpInventoryOwner->inventory().tpfGetObjectByIndex(iIndex);
        CGameObject* l_tpGameObject = smart_cast<CGameObject*>(l_tpInventoryItem);
        if (!l_tpGameObject)
            return (0);
        else
            return (l_tpGameObject->lua_game_object());
    } else {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CScriptGameObject : cannot access class member object!");
        return (0);
    }
}

void CScriptGameObject::EnableAnomaly() {
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    zone->ZoneEnable();
}

void CScriptGameObject::DisableAnomaly() {
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    zone->ZoneDisable();
}

float CScriptGameObject::GetAnomalyPower() {
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    return zone->GetMaxPower();
}
void CScriptGameObject::SetAnomalyPower(float p) {
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    zone->SetMaxPower(p);
}

bool CScriptGameObject::weapon_strapped() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member weapon_strapped!");
        return (false);
    }

    bool const result = stalker->weapon_strapped();
    //	Msg					( "[%6d][%s] weapon_strapped = %s", Device.dwTimeGlobal,
    //stalker->cName().c_str(), result ? "true" : "false" );
    return (result);
}

bool CScriptGameObject::weapon_unstrapped() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member weapon_unstrapped!");
        return (false);
    }
    bool const result = stalker->weapon_unstrapped();
    //	Msg					( "[%6d][%s] weapon_unstrapped = %s", Device.dwTimeGlobal,
    //stalker->cName().c_str(), result ? "true" : "false" );
    return (result);
}

bool CScriptGameObject::path_completed() const {
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member path_completed!");
        return (false);
    }
    return (monster->movement().path_completed());
}

void CScriptGameObject::patrol_path_make_inactual() {
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member patrol_path_make_inactual!");
        return;
    }
    monster->movement().patrol().make_inactual();
}

Fvector CScriptGameObject::head_orientation() const {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot access class member head_orientation!");
        return (Fvector().set(flt_max, flt_max, flt_max));
    }
    const SRotation& r = stalker->movement().head_orientation().current;
    return (Fvector().setHP(-r.yaw, -r.pitch));
}

void CScriptGameObject::info_add(LPCSTR text) {
#ifdef DEBUG
    DBG().object_info(&object(), this).add_item(text, D3DCOLOR_XRGB(255, 0, 0), 0);
#endif
}

void CScriptGameObject::info_clear() {
#ifdef DEBUG
    DBG().object_info(&object(), this).clear();
#endif
}

void CScriptGameObject::jump(const Fvector& position, float factor) {
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CScriptGameObject : cannot process jump for not a monster!");
        return;
    }

    monster->jump(position, factor);
}

void CScriptGameObject::make_object_visible_somewhen(CScriptGameObject* object) {
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CAI_Stalker : cannot access class member make_object_visible_somewhen!");
        return;
    }

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(&object->object());
    if (!entity_alive) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CEntityAlive : cannot access class member make_object_visible_somewhen!");
        return;
    }

    stalker->memory().make_object_visible_somewhen(entity_alive);
}

void CScriptGameObject::sell_condition(CScriptIniFile* ini_file, LPCSTR section) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member sell_condition!");
        return;
    }

    inventory_owner->trade_parameters().process(CTradeParameters::action_sell(0), *ini_file,
                                                section);
}

void CScriptGameObject::sell_condition(float friend_factor, float enemy_factor) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member sell_condition!");
        return;
    }

    inventory_owner->trade_parameters().default_factors(CTradeParameters::action_sell(0),
                                                        CTradeFactors(friend_factor, enemy_factor));
}

void CScriptGameObject::buy_condition(CScriptIniFile* ini_file, LPCSTR section) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member buy_condition!");
        return;
    }

    inventory_owner->trade_parameters().process(CTradeParameters::action_buy(0), *ini_file,
                                                section);
}

void CScriptGameObject::buy_condition(float friend_factor, float enemy_factor) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member buy_condition!");
        return;
    }

    inventory_owner->trade_parameters().default_factors(CTradeParameters::action_buy(0),
                                                        CTradeFactors(friend_factor, enemy_factor));
}

void CScriptGameObject::show_condition(CScriptIniFile* ini_file, LPCSTR section) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member show_condition!");
        return;
    }

    inventory_owner->trade_parameters().process(CTradeParameters::action_show(0), *ini_file,
                                                section);
}

void CScriptGameObject::buy_supplies(CScriptIniFile* ini_file, LPCSTR section) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member buy_condition!");
        return;
    }

    inventory_owner->buy_supplies(*ini_file, section);
}

void CScriptGameObject::buy_item_condition_factor(float factor) {
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CInventoryOwner : cannot access class member buy_item_condition_factor!");
        return;
    }

    inventory_owner->trade_parameters().buy_item_condition_factor = factor;
}

void sell_condition(CScriptIniFile* ini_file, LPCSTR section) {
    default_trade_parameters().process(CTradeParameters::action_sell(0), *ini_file, section);
}

void sell_condition(float friend_factor, float enemy_factor) {
    default_trade_parameters().default_factors(CTradeParameters::action_sell(0),
                                               CTradeFactors(friend_factor, enemy_factor));
}

void buy_condition(CScriptIniFile* ini_file, LPCSTR section) {
    default_trade_parameters().process(CTradeParameters::action_buy(0), *ini_file, section);
}

void buy_condition(float friend_factor, float enemy_factor) {
    default_trade_parameters().default_factors(CTradeParameters::action_buy(0),
                                               CTradeFactors(friend_factor, enemy_factor));
}

void show_condition(CScriptIniFile* ini_file, LPCSTR section) {
    default_trade_parameters().process(CTradeParameters::action_show(0), *ini_file, section);
}

LPCSTR CScriptGameObject::sound_prefix() const {
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CCustomMonster : cannot access class member sound_prefix!");
        return (0);
    }

    return (*custom_monster->sound().sound_prefix());
}

// Written by Ivan Danko, 2026-12-12: ruler S1 ( script_binder.cpp ) - the sound prefix set from Lua timed while a
// measured net_spawn runs ( what 4 ); no timing at other times
// Написано (Ivan Danko, 2026-12-12): замір S1 ( script_binder.cpp ) - префікс звуку з Lua вимірюється, поки йде
// виміряний net_spawn ( what 4 ); в інший час без заміру
u64 slr_cpp_now();
void slr_cpp_add(u32 what, u64 start);

void CScriptGameObject::sound_prefix(LPCSTR sound_prefix) {
    const u64 slr_start = slr_cpp_now();
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CCustomMonster : cannot access class member sound_prefix!");
        return;
    }

    custom_monster->sound().sound_prefix(sound_prefix);
    slr_cpp_add(4, slr_start);
}

bool CScriptGameObject::is_weapon_going_to_be_strapped(CScriptGameObject const* object) const {
    if (!object) {
        ai().script_engine().script_log(ScriptStorage::eLuaMessageTypeError,
                                        "CGameObject : cannot access class member "
                                        "is_weapon_going_to_be_strapped (object passed is null)!");
        return false;
    }

    CAI_Stalker const* stalker = smart_cast<CAI_Stalker const*>(&this->object());
    if (!stalker) {
        ai().script_engine().script_log(
            ScriptStorage::eLuaMessageTypeError,
            "CGameObject : cannot access class member is_weapon_going_to_be_strapped!");
        return false;
    }

    return stalker->is_weapon_going_to_be_strapped(&object->object());
}

// --- Custom Bone IK Tracking ---
struct SBoneLookTarget {
    CGameObject* owner;
    u16 target_id;          // 0xffff if looking at a static point
    Fvector static_pos;
};

static void CustomBoneLookCallback(CBoneInstance* B) {
    if (!B->callback_param()) return;
    SBoneLookTarget* data = (SBoneLookTarget*)B->callback_param();
    if (!data->owner) return;

    Fvector target_world = data->static_pos;

    // If there is a living target object, use its coordinates
    if (data->target_id != 0xffff) {
        CGameObject* target_obj = smart_cast<CGameObject*>(Level().Objects.net_Find(data->target_id));
        if (target_obj) {
            target_world = target_obj->Position();
            target_world.y += 1.2f; // Raise to chest/face level
        }
    }

    Fmatrix& M = B->mTransform;
    Fvector bone_pos_world;
    data->owner->XFORM().transform_tiny(bone_pos_world, M.c);

    Fvector dir_world;
    dir_world.sub(target_world, bone_pos_world).normalize_safe();

    Fvector dir_local;
    data->owner->XFORM().transform_dir(dir_local, dir_world);

    // Build matrix axes manually
    Fvector fwd = dir_local;
    fwd.normalize_safe();

    Fvector up;
    up.set(0.f, 1.f, 0.f);

    // Singularities protection (when NPC looks straight up or down)
    if (fwd.y > 0.99f || fwd.y < -0.99f) {
        up.set(1.f, 0.f, 0.f);
    }

    // Compute the "right" vector (cross product of Y and Z)
    Fvector right;
    right.crossproduct(up, fwd).normalize_safe();
    
    // Recompute the exact "up" vector (cross product of Z and X)
    up.crossproduct(fwd, right).normalize_safe();

    // Fill the matrix
    Fmatrix look_at;
    look_at.identity();
    look_at.i = right;  // X axis
    look_at.j = up;     // Y axis
    look_at.k = fwd;    // Z axis (look direction)
    look_at.c = M.c;    // Bone position remains unchanged

    // AXIS FIX (X-Ray skeleton specifics)
    /*
    Fmatrix fixed_rot;
    fixed_rot.i = look_at.k;      // X axis becomes Z
    fixed_rot.j = look_at.j;      // Y axis stays the same
    fixed_rot.k = look_at.i;      // Z axis becomes X
    fixed_rot.c = M.c;
    M = fixed_rot;
    */

    M = look_at; 
}

void CScriptGameObject::force_bone_look_obj(LPCSTR bone_name, CScriptGameObject* target) {
    if (!target) return;
    IKinematics* K = smart_cast<IKinematics*>(object().Visual());
    if (!K) return;

    u16 bone_id = K->LL_BoneID(bone_name);
    if (bone_id == BI_NONE) return;

    // Written by Ivan Danko, 2026-12-17: step (a) of the plan of 2026-12-16 ( the review of 2026-12-16 ) - a script
    // can call this on the secondary thread ( "mt_scheduler" 1 / 2: an object's scheduled update ) while the main
    // thread calculates this skeleton's bones and runs its bone callbacks. The old param is deleted and the callback is
    // changed under the skeleton's bone lock ( IKinematics::mt_bones_lock ), so the calculation never runs a deleted
    // param. The same in force_bone_look_pos and restore_bone_look below. In Monolith MT the game code takes no lock
    // for these writes.
    // Створено (Ivan Danko, 2026-12-17): крок (a) плану від 2026-12-16 ( перевірка 2026-12-16 ) - скрипт може
    // викликати це в другому потоці ( "mt_scheduler" 1 / 2: оновлення об'єкта за розкладом ), поки головний потік
    // рахує кістки цього скелета й викликає їхні зворотні виклики. Старий параметр видаляється, а зворотний виклик
    // змінюється під замком кісток скелета ( IKinematics::mt_bones_lock ), тож розрахунок ніколи не бере видалений
    // параметр. Так само в force_bone_look_pos і restore_bone_look нижче. У Monolith MT код гри не бере замка для цих
    // записів.
    const mt_bones_scope bones_lock(K);
    CBoneInstance& B = K->LL_GetBoneInstance(bone_id);
    if (B.callback_param()) {
        SBoneLookTarget* old_data = (SBoneLookTarget*)B.callback_param();
        xr_delete(old_data);
    }

    SBoneLookTarget* data = xr_new<SBoneLookTarget>();
    data->owner = &object();
    data->target_id = target->object().ID();

    B.set_callback(bctCustom, CustomBoneLookCallback, data, TRUE);
}

void CScriptGameObject::force_bone_look_pos(LPCSTR bone_name, Fvector pos) {
    IKinematics* K = smart_cast<IKinematics*>(object().Visual());
    if (!K) return;

    u16 bone_id = K->LL_BoneID(bone_name);
    if (bone_id == BI_NONE) return;

    // Written by Ivan Danko, 2026-12-17: the skeleton's bone lock, as in force_bone_look_obj above
    // Створено (Ivan Danko, 2026-12-17): замок кісток скелета, як у force_bone_look_obj вище
    const mt_bones_scope bones_lock(K);
    CBoneInstance& B = K->LL_GetBoneInstance(bone_id);
    if (B.callback_param()) {
        SBoneLookTarget* old_data = (SBoneLookTarget*)B.callback_param();
        xr_delete(old_data);
    }

    SBoneLookTarget* data = xr_new<SBoneLookTarget>();
    data->owner = &object();
    data->target_id = 0xffff;
    data->static_pos = pos;

    B.set_callback(bctCustom, CustomBoneLookCallback, data, TRUE);
}

void CScriptGameObject::restore_bone_look(LPCSTR bone_name) {
    IKinematics* K = smart_cast<IKinematics*>(object().Visual());
    if (!K) return;

    u16 bone_id = K->LL_BoneID(bone_name);
    if (bone_id == BI_NONE) return;

    // Written by Ivan Danko, 2026-12-17: the skeleton's bone lock, as in force_bone_look_obj above
    // Створено (Ivan Danko, 2026-12-17): замок кісток скелета, як у force_bone_look_obj вище
    const mt_bones_scope bones_lock(K);
    CBoneInstance& B = K->LL_GetBoneInstance(bone_id);
    if (B.callback_param()) {
        SBoneLookTarget* data = (SBoneLookTarget*)B.callback_param();
        xr_delete(data);
    }
    B.set_callback(bctCustom, NULL, NULL, FALSE);
}
// ----------------------------------------

// Screen Space Shaders. Monolith script_game_object3.cpp:1863-1880, unchanged. The animation state
// of a held item: a weapon answers directly, any other inventory item through its HUD part, and an
// object that is neither returns 65535, which the caller reads as "no state".
u32 CScriptGameObject::GetState() {
    CWeapon* Weapon = object().cast_weapon();
    if (Weapon) {
        return Weapon->GetState();
    }

    CInventoryItem* IItem = object().cast_inventory_item();
    if (IItem) {
        CHudItem* itm = IItem->cast_hud_item();
        if (itm)
            return itm->GetState();
    }

    return 65535;
}