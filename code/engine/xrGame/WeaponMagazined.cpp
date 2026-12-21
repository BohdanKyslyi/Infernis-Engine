#include "pch_script.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "WeaponMagazined.h"
#include "WeaponRPG7.h"
#include "WeaponMagazinedWGrenade.h"
#include "actor.h"
#include "ActorCondition.h"
#include "ai/monsters/controller/controller.h"
#include "entity_alive.h"
#include "ai/crow/ai_crow.h"
#include "ai/monsters/bloodsucker/bloodsucker.h"
#include "ItemUseController.h"
#include "level.h"
#include "ParticlesObject.h"
#include "scope.h"
#include "silencer.h"
#include "GrenadeLauncher.h"
#include "inventory.h"
#include "CustomDetector.h"
#include "player_hud.h"
#include "InventoryOwner.h"
#include "xrserver_objects_alife_items.h"
#include "ActorEffector.h"
#include "EffectorZoomInertion.h"
#include "xr_level_controller.h"
#include "UIGameCustom.h"
#include "object_broker.h"
#include "string_table.h"
#include "ui/UIXmlInit.h"
#include "ui/UIStatic.h"
#include "game_object_space.h"
#include "script_callback_ex.h"
#include "script_game_object.h"

CUIXml* pWpnScopeXml = NULL;

void createWpnScopeXML() {
    if (!pWpnScopeXml) {
        pWpnScopeXml = xr_new<CUIXml>();
        pWpnScopeXml->Load(CONFIG_PATH, UI_PATH, "scopes.xml");
    }
}

CWeaponMagazined::CWeaponMagazined(ESoundTypes eSoundType) : CWeapon() {
    m_eSoundShow = ESoundTypes(SOUND_TYPE_ITEM_TAKING | eSoundType);
    m_eSoundHide = ESoundTypes(SOUND_TYPE_ITEM_HIDING | eSoundType);
    m_eSoundShot = ESoundTypes(SOUND_TYPE_WEAPON_SHOOTING | eSoundType);
    m_eSoundEmptyClick = ESoundTypes(SOUND_TYPE_WEAPON_EMPTY_CLICKING | eSoundType);
    m_eSoundReload = ESoundTypes(SOUND_TYPE_WEAPON_RECHARGING | eSoundType);
    m_sounds_enabled = true;

    m_sSndShotCurrent = NULL;
    m_sSilencerSmokeParticles = nullptr;

    m_bFireSingleShot = false;
    m_iShotNum = 0;
    m_fOldBulletSpeed = 0;
    m_iQueueSize = WEAPON_ININITE_QUEUE;
    m_bLockType = false;
    m_chamber_round = false;
    m_reload_target_capacity = 0;
}

CWeaponMagazined::~CWeaponMagazined() {
    // sounds
}

void CWeaponMagazined::net_Destroy() { inherited::net_Destroy(); }

void CWeaponMagazined::Load(LPCSTR section) {
    m_max_queue_size = READ_IF_EXISTS(pSettings, r_s32, section, "max_queue_size", 0);
    inherited::Load(section);
    m_ammo_capacity_upgrades.clear();
    m_upgrade_scope_zoom = 0.f;
    m_recharge_time = READ_IF_EXISTS(pSettings, r_float, section, "recharge_time", 0.f);
    m_has_recharge_shot = false;
    m_autoaim_time = READ_IF_EXISTS(pSettings, r_float, section, "autoaim_time", 0.f);
    m_autoaim_modes = READ_IF_EXISTS(pSettings, r_string, section, "autoaim_modes", nullptr);
    m_autoaim_only_alive = READ_IF_EXISTS(pSettings, r_bool, section, "autoaim_only_alive", false);
    m_autoaim_ignore_dead = READ_IF_EXISTS(pSettings, r_bool, section, "autoaim_ignore_dead", false);
    m_autoaim_cancel = READ_IF_EXISTS(pSettings, r_bool, section, "autoaim_shot_cancellation", false);
    m_autoaim_after_release = READ_IF_EXISTS(pSettings, r_bool, section, "autoaim_shot_after_key_released", false);
    m_autoaim_waiting = false;
    m_upgrade_ironsight_zoom = 0.f;
    m_chamber_round = pSettings->line_exist(section, "chamber_round")
                          ? pSettings->r_bool(section, "chamber_round")
                          : READ_IF_EXISTS(pSettings, r_bool, section, "ammo_in_chamber", false);
    CWeaponMagazined::OnUpgradeHudChanged();

    // Sounds
    if (pSettings->line_exist(section, "snd_sprint_start"))
        m_sounds.LoadSound(section, "snd_sprint_start", "sndSprintStart", false, m_eSoundShow);
    if (pSettings->line_exist(section, "snd_sprint_end"))
        m_sounds.LoadSound(section, "snd_sprint_end", "sndSprintEnd", false, m_eSoundHide);

    if (pSettings->line_exist(section, "snd_aim_start"))
        m_sounds.LoadSound(section, "snd_aim_start", "sndAimStart", false, m_eSoundShow);
    if (pSettings->line_exist(section, "snd_aim_end"))
        m_sounds.LoadSound(section, "snd_aim_end", "sndAimEnd", false, m_eSoundHide);

    m_sounds.LoadSound(section, "snd_draw", "sndShow", false, m_eSoundShow);
    m_sounds.LoadSound(section, "snd_holster", "sndHide", false, m_eSoundHide);
    m_sounds.LoadSound(section, "snd_shoot", "sndShot", false, m_eSoundShot);
    const auto load_action_sound = [&](LPCSTR key, LPCSTR alias) {
        const LPCSTR value = READ_IF_EXISTS(pSettings, r_string, section, key, nullptr);
        if (!value || !value[0])
            return false;

        string256 path;
        _GetItem(value, 0, path);
        if (!path[0] || xr_strcmp(path, "$silent") == 0)
            return false;

        m_sounds.LoadSound(section, key, alias, true, m_eSoundReload);
        return true;
    };
    m_has_breechblock_sound = load_action_sound("snd_breechblock", "sndBreechblock");
    m_has_shot_jam_sound = load_action_sound("snd_jam", "sndShotJam");
    m_has_unload_sound = load_action_sound("snd_unload_mag", "sndUnloadMagazine");
    m_has_silencer_attach_sound = load_action_sound("snd_attach_sil", "sndSilencerAttach");
    m_has_silencer_detach_sound = load_action_sound("snd_detach_sil", "sndSilencerDetach");
    m_has_detector_prepare_sound = load_action_sound("snd_prepare_detector", "sndPrepareDet");
    m_has_detector_finish_sound = load_action_sound("snd_finish_detector", "sndFinishDet");
    m_has_controller_prepare_sound = load_action_sound("snd_suicide", "sndSuicide");
    m_has_controller_recovery_sound = load_action_sound("snd_stop_suicide", "sndStopSuicide");
    for (LPCSTR sound : {"snd_changefiremode", "snd_changefiremode_empty", "snd_changefiremode_jammed"})
        load_action_sound(sound, sound);
    m_sounds.LoadSound(section, "snd_empty", "sndEmptyClick", false, m_eSoundEmptyClick);
    if (pSettings->line_exist(section, "snd_light_misfire"))
        m_sounds.LoadSound(section, "snd_light_misfire", "sndLightMisfire", false, m_eSoundEmptyClick);
    m_sounds.LoadSound(section, "snd_reload", "sndReload", true, m_eSoundReload);
    const LPCSTR reload_sounds[] = {"snd_reload_empty", "snd_reload_full", "snd_reload_misfire",
                                   "snd_changecartridgetype",
                                   "snd_reload_jammed", "snd_reload_jammed_last", "snd_unjam",
                                   "snd_reload_detector", "snd_reload_empty_detector",
                                   "snd_reload_jammed_detector", "snd_reload_jammed_last_detector"};
    for (LPCSTR key : reload_sounds)
        if (pSettings->line_exist(section, key))
            m_sounds.LoadSound(section, key, key, true, m_eSoundReload);

    m_sSndShotCurrent = "sndShot";

    //звуки и партиклы глушителя, еслит такой есть
    if (m_eSilencerStatus == ALife::eAddonAttachable ||
        m_eSilencerStatus == ALife::eAddonPermanent) {
        if (pSettings->line_exist(section, "silencer_smoke_particles"))
            m_sSilencerSmokeParticles = pSettings->r_string(section, "silencer_smoke_particles");

        m_sounds.LoadSound(section, "snd_silncer_shot", "sndSilencerShot", false, m_eSoundShot);
    }

    m_iBaseDispersionedBulletsCount =
        READ_IF_EXISTS(pSettings, r_u8, section, "base_dispersioned_bullets_count", 0);
    m_fBaseDispersionedBulletsSpeed = READ_IF_EXISTS(
        pSettings, r_float, section, "base_dispersioned_bullets_speed", m_fStartBulletSpeed);
    m_fBaseDispersionedBulletsTimeDelta = READ_IF_EXISTS(
        pSettings, r_float, section, "base_dispersioned_bullets_time_delta", 0.f);
    m_fSingleShotsTimeDelta =
        READ_IF_EXISTS(pSettings, r_float, section, "singleshoots_time_delta", 0.f);

    if (pSettings->line_exist(section, "fire_modes")) {
        m_bHasDifferentFireModes = true;
        shared_str FireModesList = pSettings->r_string(section, "fire_modes");
        int ModesCount = _GetItemCount(FireModesList.c_str());
        m_aFireModes.clear();

        for (int i = 0; i < ModesCount; i++) {
            string16 sItem;
            _GetItem(FireModesList.c_str(), i, sItem);
            m_aFireModes.push_back((s8)atoi(sItem));
        }

        m_iCurFireMode = ModesCount - 1;
        m_iPrefferedFireMode = READ_IF_EXISTS(pSettings, r_s16, section, "preffered_fire_mode", -1);
    } else {
        m_bHasDifferentFireModes = false;
    }
    LoadSilencerKoeffs();
}

void CWeaponMagazined::OnUpgradeHudChanged() {
    m_gunslinger_movement_idles =
        READ_IF_EXISTS(pSettings, r_bool, HudSection(), "gunslinger_movement_idles", false) ||
        READ_IF_EXISTS(pSettings, r_bool, HudSection(), "enable_directions_anm_idle_aim", false);

    if (!HudSection().size() || !pSettings->section_exist(HudSection()))
        return;

    const auto& hud = pSettings->r_section(HudSection());
    for (const auto& line : hud.Data) {
        const LPCSTR motion = line.first.c_str();
        const bool shot = std::strncmp(motion, "anm_shoot", sizeof("anm_shoot") - 1) == 0;
        const bool selector = std::strncmp(motion, "anm_changefiremode_", sizeof("anm_changefiremode_") - 1) == 0;
        const bool silencer = std::strncmp(motion, "anm_attach_sil", sizeof("anm_attach_sil") - 1) == 0 ||
            std::strncmp(motion, "anm_detach_sil", sizeof("anm_detach_sil") - 1) == 0;
        const bool detector =
            std::strncmp(motion, "anm_prepare_detector", sizeof("anm_prepare_detector") - 1) == 0 ||
            std::strncmp(motion, "anm_draw_detector", sizeof("anm_draw_detector") - 1) == 0 ||
            std::strncmp(motion, "anm_finish_detector", sizeof("anm_finish_detector") - 1) == 0;
        const bool controller =
            std::strncmp(motion, "anm_suicide", sizeof("anm_suicide") - 1) == 0 ||
            std::strncmp(motion, "anm_stop_suicide", sizeof("anm_stop_suicide") - 1) == 0;
        if (!shot && !selector && !silencer && !detector && !controller)
            continue;
        string256 key, exclusive, alias, path;
        xr_sprintf(key, "snd_%s", motion);
        const LPCSTR value = READ_IF_EXISTS(pSettings, r_string, HudSection(), key, nullptr);
        if (!value || !value[0])
            continue;
        _GetItem(value, 0, path);
        if (!path[0] || xr_strcmp(path, "$silent") == 0)
            continue;
        xr_sprintf(exclusive, "snd_exclusive_%s", motion);
        xr_sprintf(alias, "%s:%s", HudSection().c_str(), key);
        m_sounds.ReloadSound(HudSection().c_str(), key, alias,
            READ_IF_EXISTS(pSettings, r_bool, HudSection(), exclusive, false),
            (detector || controller) ? m_eSoundReload : m_eSoundShot);
    }
}

bool CWeaponMagazined::PlayHudActionSound(const shared_str& motion) {
    if (!motion.size())
        return false;
    string256 key, alias, path;
    xr_sprintf(key, "snd_%s", motion.c_str());
    const LPCSTR value = READ_IF_EXISTS(pSettings, r_string, HudSection(), key, nullptr);
    if (!value || !value[0])
        return false;
    _GetItem(value, 0, path);
    if (!path[0] || xr_strcmp(path, "$silent") == 0)
        return false;
    xr_sprintf(alias, "%s:%s", HudSection().c_str(), key);
    PlaySound(alias, get_LastFP());
    return true;
}

float CWeaponMagazined::RechargeProgress() const {
    if (!m_has_recharge_shot || !std::isfinite(m_recharge_time) || m_recharge_time <= 0.f)
        return 1.f;

    const float elapsed = float(Device.dwTimeGlobal - m_last_recharge_shot) * 0.001f;
    return clampr(elapsed / m_recharge_time, 0.f, 1.f);
}

void CWeaponMagazined::FireStart() {
    if (IsEnteringAim() || !CanOwnerFire() || (!IsMisfire() && RechargeProgress() < 1.f))
        return;

    if (!IsMisfire()) {
        if (IsValid()) {
            if (!IsWorking() || AllowFireWhileWorking()) {
                if (GetState() == eReload)
                    return;
                if (GetState() == eShowing)
                    return;
                if (GetState() == eHiding)
                    return;
                if (GetState() == eMisfire)
                    return;

                inherited::FireStart();

                if (iAmmoElapsed == 0)
                    OnMagazineEmpty();
                else {
                    R_ASSERT(H_Parent());
                    SwitchState(eFire);
                }
            }
        } else {
            if (eReload != GetState())
                OnMagazineEmpty();
        }
    } else { // misfire
        if (smart_cast<CActor*>(this->H_Parent()) && (Level().CurrentViewEntity() == H_Parent()))
            CurrentGameUI()->AddCustomStatic("gun_jammed", true);

        OnEmptyClick();
        PlayDryFireMotion("anm_fakeshoot_jammed", "anm_fakeshoot_aim_jammed");
    }
}

void CWeaponMagazined::FireEnd() {
    StopCyclicShotSound();
    inherited::FireEnd();

    CActor* actor = smart_cast<CActor*>(H_Parent());
    if (m_pInventory && !iAmmoElapsed && !IsMisfire() && actor && GetState() != eReload)
        Reload();
}

void CWeaponMagazined::Reload() {
    inherited::Reload();
    TryReload();
}

bool CWeaponMagazined::TryReload() {
    if (m_pInventory) {
        if (IsGameTypeSingle() && ParentIsActor()) {
            int AC = GetSuitableAmmoTotal();
            Actor()->callback(GameObject::eWeaponNoAmmoAvailable)(lua_game_object(), AC);
        }

        if (IsMisfire()) {
            SetPending(TRUE);
            SwitchState(eReload);
            return true;
        }

        if (IsReloadAmmoChange()) {
            m_pCurrentAmmo = smart_cast<CWeaponAmmo*>(
                m_pInventory->GetAny(m_ammoTypes[m_set_next_ammoType_on_reload].c_str()));
            if (m_pCurrentAmmo || unlimited_ammo()) {
                SetPending(TRUE);
                SwitchState(eReload);
                return true;
            }
            m_set_next_ammoType_on_reload = undefined_ammo_type;
        }

        m_pCurrentAmmo =
            smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(m_ammoTypes[m_ammoType].c_str()));

        if (m_pCurrentAmmo || unlimited_ammo()) {
            SetPending(TRUE);
            SwitchState(eReload);
            return true;
        } else
            for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i) {
                m_pCurrentAmmo =
                    smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(m_ammoTypes[i].c_str()));
                if (m_pCurrentAmmo) {
                    m_ammoType = i;
                    SetPending(TRUE);
                    SwitchState(eReload);
                    return true;
                }
            }
    }

    if (GetState() != eIdle)
        SwitchState(eIdle);

    return false;
}

bool CWeaponMagazined::IsAmmoAvailable() {
    if (smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(m_ammoTypes[m_ammoType].c_str())))
        return (true);
    else
        for (u32 i = 0; i < m_ammoTypes.size(); ++i)
            if (smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(m_ammoTypes[i].c_str())))
                return (true);
    return (false);
}

void CWeaponMagazined::OnMagazineEmpty() {

    if (GetState() == eIdle) {
        OnEmptyClick();
        PlayDryFireMotion("anm_fakeshoot_empty", "anm_fakeshoot_aim_empty");
        return;
    }

    if (GetNextState() != eMagEmpty && GetNextState() != eReload) {
        SwitchState(eMagEmpty);
    }

    inherited::OnMagazineEmpty();
}

bool CWeaponMagazined::RequestMagazineUnload(bool animate) {
    if (GetState() == eUnloadMagazine || GetNextState() == eUnloadMagazine ||
        GetState() == eSilencerAction || GetNextState() == eSilencerAction ||
        GetState() == eDetectorTransition || GetNextState() == eDetectorTransition ||
        IsControllerAttackActive() || m_magazine.empty())
        return false;

    const auto* actor = smart_cast<const CActor*>(H_Parent());
    if (animate && IsGameTypeSingle() && OnServer() && actor && actor->g_Alive() &&
        actor->inventory().ActiveItem() == this &&
        READ_IF_EXISTS(pSettings, r_bool, HudSection(), "use_unloadmag_anim", false)) {
        const auto* item_use = actor->GetItemUseController();
        if (GetState() != eIdle || GetNextState() != eIdle || IsPending() ||
            IsZoomed() || m_bStopAtEndAnimIsRunning ||
            (item_use && item_use->IsWeaponLocked()))
            return false;

        const shared_str motion = WeaponActionMotion("anm_unload_mag");
        if (HasWeaponActionMotion(motion)) {
            m_unload_motion = motion;
            SetPending(TRUE);
            SwitchState(eUnloadMagazine);
            return true;
        }
    }

    UnloadMagazine();
    ForceUpdateAmmo();
    return false;
}

CWeaponMagazined::SilencerActionResult CWeaponMagazined::RequestSilencerAction(
    PIItem silencer, LPCSTR detach_section) {
    const auto* actor = smart_cast<const CActor*>(H_Parent());
    if (!IsGameTypeSingle() || !OnServer() || !actor ||
        actor != Level().CurrentControlEntity() || actor->inventory().ActiveItem() != this ||
        m_eSilencerStatus != ALife::eAddonAttachable)
        return SilencerActionResult::UseDefault;

    const bool attaching = silencer != nullptr;
    if (attaching ? !smart_cast<CSilencer*>(silencer)
                  : (!detach_section || !(m_sSilencerName == detach_section)))
        return SilencerActionResult::UseDefault;

    if (GetState() == eSilencerAction || GetNextState() == eSilencerAction)
        return SilencerActionResult::Busy;

    const LPCSTR flag = attaching ? "use_silattach_anim" : "use_sildetach_anim";
    if (!READ_IF_EXISTS(pSettings, r_bool, HudSection(), flag, false))
        return SilencerActionResult::UseDefault;

    const shared_str motion = WeaponActionMotion(attaching ? "anm_attach_sil" : "anm_detach_sil");
    if (!HasWeaponActionMotion(motion))
        return SilencerActionResult::UseDefault;

    const auto* item_use = actor->GetItemUseController();
    if (!actor->g_Alive() || GetState() != eIdle || GetNextState() != eIdle || IsPending() ||
        IsZoomed() || m_bStopAtEndAnimIsRunning || g_player_hud->attached_item(1) ||
        (item_use && item_use->IsWeaponLocked()))
        return SilencerActionResult::Busy;

    if (attaching && (silencer->m_pInventory != m_pInventory ||
        silencer->object().getDestroy() || !CanAttach(silencer)))
        return SilencerActionResult::Busy;
    if (!attaching && !IsSilencerAttached())
        return SilencerActionResult::Busy;

    SetPending(TRUE);
    // The donor installs the silencer when the action starts.
    if (attaching && !Attach(silencer, true)) {
        SetPending(FALSE);
        return SilencerActionResult::Busy;
    }

    m_silencer_action_motion = motion;
    m_silencer_to_detach = detach_section;
    SwitchState(eSilencerAction);
    return SilencerActionResult::Started;
}

void CWeaponMagazined::StartSilencerAction() {
    const shared_str motion = m_silencer_action_motion;
    m_silencer_action_motion = nullptr;
    if (!HasWeaponActionMotion(motion)) {
        SetPending(FALSE);
        SwitchState(eIdle);
        return;
    }

    const u32 duration = PlayHUDMotion(motion, TRUE, this, eSilencerAction);
    string256 key;
    xr_sprintf(key, "lock_time_%s", motion.c_str());
    const float seconds = READ_IF_EXISTS(pSettings, r_float, HudSection(), key, -1.f);
    m_silencer_detach_time = std::isfinite(seconds) && seconds >= 0.f
        ? u32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f) : duration;
    m_silencer_action_duration = (std::max)(duration, m_silencer_detach_time);

    const bool attaching = !m_silencer_to_detach.size();
    if (!PlayHudActionSound(motion) &&
        (attaching ? m_has_silencer_attach_sound : m_has_silencer_detach_sound))
        PlaySound(attaching ? "sndSilencerAttach" : "sndSilencerDetach", get_LastFP());

    UpdateSilencerAction();
}

void CWeaponMagazined::UpdateSilencerAction() {
    const auto* actor = smart_cast<const CActor*>(H_Parent());
    const bool active = actor && actor->g_Alive() && actor->inventory().ActiveItem() == this;
    if (!active || !GetHUDmode()) {
        StopCurrentAnimWithoutCallback();
        SetPending(FALSE);
        SwitchState(active ? eIdle : eHidden);
        return;
    }

    const u32 elapsed = CurrStateTime();
    if (m_silencer_to_detach.size() && elapsed >= m_silencer_detach_time) {
        const shared_str section = m_silencer_to_detach;
        m_silencer_to_detach = nullptr;
        if (m_eSilencerStatus == ALife::eAddonAttachable &&
            IsSilencerAttached() && m_sSilencerName == section)
            Detach(section.c_str(), true);
    }
    if (elapsed >= m_silencer_action_duration && !m_bStopAtEndAnimIsRunning) {
        SetPending(FALSE);
        SwitchState(eIdle);
    }
}

bool CWeaponMagazined::RequestDetectorTransition(DetectorTransition phase) {
    const auto* actor = smart_cast<const CActor*>(H_Parent());
    if (!IsGameTypeSingle() || !OnServer() || !actor || !actor->g_Alive() ||
        actor != Level().CurrentControlEntity() || actor->inventory().ActiveItem() != this ||
        GetState() != eIdle || GetNextState() != eIdle || IsPending() || IsZoomed() ||
        m_bStopAtEndAnimIsRunning || (actor->MovingState() & (mcSprint | mcClimb)) ||
        !GetHUDmode())
        return false;

    const auto* item_use = actor->GetItemUseController();
    if (item_use && item_use->IsBusy())
        return false;

    LPCSTR base = "anm_draw_detector";
    if (phase == DetectorTransition::Prepare) {
        if (g_player_hud->attached_item(1) ||
            !READ_IF_EXISTS(pSettings, r_bool, HudSection(), "use_prepare_detector_anim", false))
            return false;
        base = "anm_prepare_detector";
    } else if (phase == DetectorTransition::Finish) {
        if (!READ_IF_EXISTS(pSettings, r_bool, HudSection(), "use_finish_detector_anim", false))
            return false;
        base = "anm_finish_detector";
    }

    const shared_str motion = WeaponActionMotion(base);
    if (!HasWeaponActionMotion(motion))
        return false;

    m_detector_transition_motion = motion;
    m_detector_transition_phase = phase;
    SetPending(TRUE);
    SwitchState(eDetectorTransition);
    return true;
}

void CWeaponMagazined::StartDetectorTransition() {
    const shared_str motion = m_detector_transition_motion;
    m_detector_transition_motion = nullptr;
    if (!HasWeaponActionMotion(motion)) {
        SetPending(FALSE);
        SwitchState(eIdle);
        return;
    }

    const u32 duration = PlayHUDMotion(motion, TRUE, this, eDetectorTransition);
    string256 key;
    xr_sprintf(key, "lock_time_%s", motion.c_str());
    const float seconds = READ_IF_EXISTS(pSettings, r_float, HudSection(), key, 0.f);
    const u32 lock_time = std::isfinite(seconds)
        ? u32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f) : 0;
    m_detector_transition_duration = (std::max)(duration, lock_time);

    if (!PlayHudActionSound(motion)) {
        if (m_detector_transition_phase == DetectorTransition::Prepare && m_has_detector_prepare_sound)
            PlaySound("sndPrepareDet", get_LastFP());
        if (m_detector_transition_phase == DetectorTransition::Finish && m_has_detector_finish_sound)
            PlaySound("sndFinishDet", get_LastFP());
    }
}

void CWeaponMagazined::UpdateDetectorTransition() {
    const auto* actor = smart_cast<const CActor*>(H_Parent());
    const bool active = actor && actor->g_Alive() && actor->inventory().ActiveItem() == this;
    if (!active || !GetHUDmode()) {
        StopCurrentAnimWithoutCallback();
        SetPending(FALSE);
        SwitchState(active ? eIdle : eHidden);
    } else if (CurrStateTime() >= m_detector_transition_duration && !m_bStopAtEndAnimIsRunning) {
        SetPending(FALSE);
        SwitchState(eIdle);
    }
}

namespace {
bool HasControllerPsyBlockade(CActor& actor) {
    const auto boosters = actor.conditions().GetCurBoosterInfluences();
    for (const auto type : {eBoostTelepaticImmunity, eBoostTelepaticProtection}) {
        const auto it = boosters.find(type);
        if (it != boosters.end() && it->second.fBoostTime > 0.f && it->second.fBoostValue > 0.f)
            return true;
    }
    return false;
}
}

shared_str CWeaponMagazined::ControllerMotion(LPCSTR base) {
    if (iAmmoElapsed == 1 || iAmmoElapsed == 2) {
        string128 counted;
        xr_sprintf(counted, "%s_%d", base, iAmmoElapsed);
        if (HasWeaponActionMotion(counted))
            return counted;
    }

    const auto motion = WeaponActionMotion(base);
    return HasWeaponActionMotion(motion) ? motion : shared_str();
}

bool CWeaponMagazined::RequestControllerAttack(CController& attacker) {
    auto* actor = smart_cast<CActor*>(H_Parent());
    if (!IsGameTypeSingle() || !OnServer() || !actor || !actor->g_Alive() ||
        actor != Level().CurrentControlEntity() || actor->inventory().ActiveItem() != this ||
        GetState() != eIdle || GetNextState() != eIdle || IsPending() ||
        IsHudTransitionLocked() || m_bStopAtEndAnimIsRunning || m_magazine.empty() || IsMisfire() ||
        RechargeProgress() < 1.f || !GetHUDmode() ||
        g_player_hud->attached_item(1) || HasControllerPsyBlockade(*actor) ||
        (actor->GetItemUseController() && actor->GetItemUseController()->IsBusy()) ||
        (CurrentGameUI() && CurrentGameUI()->TopInputReceiver()))
        return false;

    if (READ_IF_EXISTS(pSettings, r_bool, HudSection(), "prohibit_suicide", false) ||
        !READ_IF_EXISTS(pSettings, r_bool, HudSection(), "suicide_by_animation", false))
        return false;

    if (UpgradeGrenadeMode()) {
        const auto* launcher = smart_cast<const CWeaponMagazinedWGrenade*>(this);
        if (!launcher || !CanOwnerFire() || !launcher->CanFireControllerGrenade(attacker))
            return false;
    }

    const auto motion = ControllerMotion("anm_suicide");
    if (!motion.size())
        return false;

    OnZoomOut();
    CWeapon::FireEnd();
    m_controller_attacker = attacker.ID();
    m_controller_prepare_motion = motion;
    SetPending(TRUE);
    SwitchState(eControllerAttack);
    return true;
}

u32 CWeaponMagazined::PlayControllerMotion(const shared_str& motion, LPCSTR fallback_sound) {
    if (!HasWeaponActionMotion(motion))
        return 0;

    const u32 duration = PlayHUDMotion(motion, TRUE, this, eControllerAttack);
    if (!PlayHudActionSound(motion) && fallback_sound)
        PlaySound(fallback_sound, get_LastFP());
    const s32 lock = HudLockTime("lock_time_", motion.c_str());
    return lock > 0 ? u32(lock) : duration;
}

void CWeaponMagazined::StartControllerAttack() {
    const auto motion = m_controller_prepare_motion;
    m_controller_prepare_motion = nullptr;
    if (!HasWeaponActionMotion(motion)) {
        SetPending(FALSE);
        SwitchState(eIdle);
        return;
    }

    m_controller_phase = ControllerPhase::Prepare;
    m_controller_phase_start = Device.dwTimeGlobal;
    m_controller_phase_duration = PlayControllerMotion(motion,
        m_has_controller_prepare_sound ? "sndSuicide" : nullptr);
    if (!m_controller_phase_duration) {
        StopCurrentAnimWithoutCallback();
        SetPending(FALSE);
        SwitchState(eIdle);
    }
}

void CWeaponMagazined::UpdateControllerAttack() {
    auto* actor = smart_cast<CActor*>(H_Parent());
    const bool active = actor && actor->g_Alive() && actor->inventory().ActiveItem() == this;
    if (!active || (!GetHUDmode() && m_controller_phase != ControllerPhase::Shot)) {
        SetPending(FALSE);
        StopCurrentAnimWithoutCallback();
        SwitchState(active ? eIdle : eHidden);
        return;
    }

    const u32 elapsed = Device.dwTimeGlobal - m_controller_phase_start;
    if (m_controller_phase == ControllerPhase::GrenadeShot) {
        if (!(m_bStopAtEndAnimIsRunning && m_startedMotionState == eFire) &&
            elapsed >= m_controller_phase_duration) {
            SetPending(FALSE);
            SwitchState(eIdle);
        }
        return;
    }

    if (m_controller_phase == ControllerPhase::Shot) {
        if (elapsed >= m_controller_phase_duration) {
            StopFlameParticles();
            SetPending(FALSE);
            SwitchState(eIdle);
            if (!actor->AlreadyDie())
                actor->KillEntity(actor->ID());
        }
        return;
    }

    if (m_controller_phase == ControllerPhase::Recover) {
        if (elapsed >= m_controller_phase_duration) {
            SetPending(FALSE);
            StopCurrentAnimWithoutCallback();
            SwitchState(eIdle);
        }
        return;
    }

    auto* attacker = m_controller_attacker != u16(-1)
        ? smart_cast<CController*>(Level().Objects.net_Find(m_controller_attacker)) : nullptr;
    const bool controlled = attacker && !attacker->getDestroy() && attacker->g_Alive() &&
        attacker->EnemyMan.see_enemy_now(actor) && !HasControllerPsyBlockade(*actor);
    auto* launcher = UpgradeGrenadeMode() ? smart_cast<CWeaponMagazinedWGrenade*>(this) : nullptr;
    if (!controlled || IsMisfire() || m_magazine.empty() ||
        (launcher && (!CanOwnerFire() || !launcher->CanFireControllerGrenade(*attacker)))) {
        m_controller_phase = ControllerPhase::Recover;
        m_controller_attacker = u16(-1);
        m_controller_phase_start = Device.dwTimeGlobal;
        StopCurrentAnimWithoutCallback();
        m_controller_phase_duration = PlayControllerMotion(ControllerMotion("anm_stop_suicide"),
            m_has_controller_recovery_sound ? "sndStopSuicide" : nullptr);
    } else if (elapsed >= m_controller_phase_duration) {
        if (!launcher) {
            FireControllerShot();
            return;
        }

        StopCurrentAnimWithoutCallback();
        m_controller_phase_start = Device.dwTimeGlobal;
        m_controller_phase_duration = 250;
        m_controller_phase = launcher->LaunchGrenade(true)
            ? ControllerPhase::GrenadeShot : ControllerPhase::Recover;
    }
}

void CWeaponMagazined::FireControllerShot() {
    shared_str motion;
    if (READ_IF_EXISTS(pSettings, r_bool, HudSection(), "custom_suicide_shot", false)) {
        if (iAmmoElapsed == 1 && IsSilencerAttached())
            motion = ControllerMotion("anm_shoot_last_suicide_sil");
        if (!motion.size() && iAmmoElapsed == 1)
            motion = ControllerMotion("anm_shoot_last_suicide");
        if (!motion.size() && IsSilencerAttached())
            motion = ControllerMotion("anm_shoot_suicide_sil");
        if (!motion.size())
            motion = ControllerMotion("anm_shoot_suicide");
    }
    if (!motion.size())
        motion = ShootMotion(OptionalHudMotion("anm_shots", "anm_shoot"));

    m_controller_phase = ControllerPhase::Shot;
    m_controller_phase_start = Device.dwTimeGlobal;
    const float delay = READ_IF_EXISTS(pSettings, r_float, HudSection(), "suicide_delay", 0.1f);
    m_controller_phase_duration = std::isfinite(delay)
        ? u32(clampr(delay, 0.f, 10.f) * 1000.f + 0.5f) : 100;
    StopCurrentAnimWithoutCallback();
    UpdateWorldAnimation(eFire, true);
    AddShotEffector();
    if (HasWeaponActionMotion(motion))
        PlayHUDMotion(motion, TRUE, this, eControllerAttack);
    PlayMagazineShotEffects();

    // Commit one round. The actor death event represents this scripted hit;
    // spawning a regular world projectile could also injure a bystander.
    ChangeCondition(-GetWeaponDeterioration() * m_magazine.back().param_s.impair);
    UpdateHudAmmoBones(&m_magazine.back());
    m_magazine.pop_back();
    --iAmmoElapsed;
    ForceUpdateAmmo();
}

void CWeaponMagazined::StartMagazineUnload() {
    const shared_str motion = m_unload_motion;
    m_unload_motion = nullptr;
    if (!HasWeaponActionMotion(motion)) {
        SetPending(FALSE);
        SwitchState(eIdle);
        return;
    }

    const u32 duration = PlayHUDMotion(motion, TRUE, this, eUnloadMagazine);
    if (auto* detector = ReloadDetector(); detector && detector->CanPlayWeaponReload(motion.c_str()))
        detector->PlayWeaponReload(motion.c_str());
    const auto timing = [&](LPCSTR prefix, u32 fallback) {
        string256 key;
        xr_sprintf(key, "%s%s", prefix, motion.c_str());
        const float seconds = READ_IF_EXISTS(pSettings, r_float, HudSection(), key, -1.f);
        return std::isfinite(seconds) && seconds >= 0.f
            ? u32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f) : fallback;
    };
    const u32 end_time = timing("lock_time_end_", u32(-1));
    const u32 start_time = timing("lock_time_start_", u32(-1));
    // With both keys present, the end interval starts at the commit point.
    m_unload_commit_time = start_time != u32(-1) ? start_time :
        (end_time != u32(-1) ? end_time : 0);
    const u32 after_commit = start_time != u32(-1) && end_time != u32(-1) ? end_time : 0;
    m_unload_duration = std::max(std::max(duration, timing("lock_time_", 0)),
                                m_unload_commit_time + after_commit);
    m_unload_committed = false;
    if (m_has_unload_sound)
        PlaySound("sndUnloadMagazine", get_LastFP());
    UpdateMagazineUnload();
}

void CWeaponMagazined::UpdateMagazineUnload() {
    const auto* actor = smart_cast<const CActor*>(H_Parent());
    if (!actor || !actor->g_Alive() || actor->inventory().ActiveItem() != this || !GetHUDmode()) {
        StopCurrentAnimWithoutCallback();
        SetPending(FALSE);
        SwitchState(actor && actor->g_Alive() && actor->inventory().ActiveItem() == this
            ? eIdle : eHidden);
        return;
    }

    const u32 elapsed = CurrStateTime();
    if (!m_unload_committed && elapsed >= m_unload_commit_time) {
        m_unload_committed = true;
        UnloadMagazine();
        ForceUpdateAmmo();
        UpdateHudAmmoBones();
    }
    if (elapsed >= m_unload_duration && !m_bStopAtEndAnimIsRunning) {
        SetPending(FALSE);
        SwitchState(eIdle);
    }
}

void CWeaponMagazined::UnloadMagazine(bool spawn_ammo) {
    xr_map<LPCSTR, u16> l_ammo;

    while (!m_magazine.empty()) {
        CCartridge& l_cartridge = m_magazine.back();
        xr_map<LPCSTR, u16>::iterator l_it;
        for (l_it = l_ammo.begin(); l_ammo.end() != l_it; ++l_it) {
            if (!xr_strcmp(*l_cartridge.m_ammoSect, l_it->first)) {
                ++(l_it->second);
                break;
            }
        }

        if (l_it == l_ammo.end())
            l_ammo[*l_cartridge.m_ammoSect] = 1;
        m_magazine.pop_back();
        --iAmmoElapsed;
    }

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    if (!spawn_ammo)
        return;

    xr_map<LPCSTR, u16>::iterator l_it;
    for (l_it = l_ammo.begin(); l_ammo.end() != l_it; ++l_it) {
        if (m_pInventory) {
            CWeaponAmmo* l_pA = smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(l_it->first));
            if (l_pA) {
                u16 l_free = l_pA->m_boxSize - l_pA->m_boxCurr;
                l_pA->m_boxCurr = l_pA->m_boxCurr + (l_free < l_it->second ? l_free : l_it->second);
                l_it->second = l_it->second - (l_free < l_it->second ? l_free : l_it->second);
            }
        }
        if (l_it->second && !unlimited_ammo())
            SpawnAmmo(l_it->second, l_it->first);
    }
}

int CWeaponMagazined::AmmoCapacity(u8 ammo_type) const {
    string64 key;
    xr_sprintf(key, "ammo_mag_size_for_type_%u", static_cast<unsigned>(ammo_type));
    int capacity = READ_IF_EXISTS(pSettings, r_s32, cNameSect(), key, 0);
    for (const auto& section : m_ammo_capacity_upgrades)
        capacity = READ_IF_EXISTS(pSettings, r_s32, section, key, capacity);
    return capacity > 0 ? capacity : iMagazineSize + (HasChamberRound() ? 1 : 0);
}

int CWeaponMagazined::GetAmmoMagSize() const {
    const u8 type = m_set_next_ammoType_on_reload < m_ammoTypes.size()
        ? m_set_next_ammoType_on_reload : m_ammoType;
    return AmmoCapacity(type);
}

void CWeaponMagazined::ReloadMagazine() {
    m_BriefInfo_CalcFrame = 0;

    //устранить осечку при перезарядке
    if (IsMisfire())
        bMisfire = false;

    if (!m_bLockType) {
        m_pCurrentAmmo = NULL;
    }

    if (!m_pInventory)
        return;

    // A full magazine with a chambered round needs only one more cartridge.
    // Keep the existing rounds even when the available ammo box has another type.
    const bool chamber_top_off = !m_bLockType && HasChamberRound() &&
        iAmmoElapsed == GetAmmoMagSize() - 1 &&
        m_set_next_ammoType_on_reload == undefined_ammo_type;

    if (m_set_next_ammoType_on_reload != undefined_ammo_type) {
        m_ammoType = m_set_next_ammoType_on_reload;
        m_set_next_ammoType_on_reload = undefined_ammo_type;
    }

    if (!unlimited_ammo()) {
        if (m_ammoTypes.size() <= m_ammoType)
            return;

        LPCSTR tmp_sect_name = m_ammoTypes[m_ammoType].c_str();

        if (!tmp_sect_name)
            return;

        //попытаться найти в инвентаре патроны текущего типа
        m_pCurrentAmmo = smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(tmp_sect_name));

        if (!m_pCurrentAmmo && !m_bLockType) {
            for (u8 i = 0; i < u8(m_ammoTypes.size()); ++i) {
                //проверить патроны всех подходящих типов
                m_pCurrentAmmo =
                    smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(m_ammoTypes[i].c_str()));
                if (m_pCurrentAmmo) {
                    m_ammoType = i;
                    break;
                }
            }
        }
    }

    //нет патронов для перезарядки
    if (!m_pCurrentAmmo && !unlimited_ammo())
        return;

    //разрядить магазин, если загружаем патронами другого типа
    // Capture whether a round was chambered before an ammo-type change unloads
    // the old magazine. Recursive refills keep the same target capacity.
    if (!m_bLockType)
        m_reload_target_capacity = GetAmmoMagSize() - (HasChamberRound() && iAmmoElapsed == 0 ? 1 : 0);

    if (!m_bLockType && !chamber_top_off && !m_magazine.empty() &&
        (!m_pCurrentAmmo || xr_strcmp(m_pCurrentAmmo->cNameSect(), *m_magazine.back().m_ammoSect)))
        UnloadMagazine();

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    if (m_DefaultCartridge.m_LocalAmmoType != m_ammoType)
        m_DefaultCartridge.Load(m_ammoTypes[m_ammoType].c_str(), m_ammoType);
    CCartridge l_cartridge = m_DefaultCartridge;
    while (iAmmoElapsed < m_reload_target_capacity) {
        if (!unlimited_ammo()) {
            if (!m_pCurrentAmmo->Get(l_cartridge))
                break;
        }
        ++iAmmoElapsed;
        l_cartridge.m_LocalAmmoType = m_ammoType;
        m_magazine.push_back(l_cartridge);
    }

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    //выкинуть коробку патронов, если она пустая
    if (m_pCurrentAmmo && !m_pCurrentAmmo->m_boxCurr && OnServer())
        m_pCurrentAmmo->SetDropManual(TRUE);

    if (m_reload_target_capacity > iAmmoElapsed) {
        m_bLockType = true;
        ReloadMagazine();
        m_bLockType = false;
    }

    VERIFY((u32)iAmmoElapsed == m_magazine.size());
}

void CWeaponMagazined::OnStateSwitch(u32 S) {
    // An action replaces the sprint pose. Re-enter it when idle resumes.
    if (S != eIdle)
        m_previous_hud_movement &= ~mcSprint;
    if (S != eFire)
        StopCyclicShotSound();
    if (S != eUnloadMagazine)
        m_unload_motion = nullptr;
    if (S != eSilencerAction) {
        m_silencer_action_motion = nullptr;
        m_silencer_to_detach = nullptr;
    }
    if (S != eDetectorTransition)
        m_detector_transition_motion = nullptr;
    if (S != eControllerAttack) {
        m_controller_attacker = u16(-1);
        m_controller_prepare_motion = nullptr;
    }
    m_timed_magazine_reload = false;
    m_magazine_reload_committed = false;
    m_restore_detector_after_reload = false;
    if (S != eIdle && S != eFire)
        m_deferred_hud_shot = false;
    if (S == eHiding || S == eHidden) {
        m_timed_hud_motion = nullptr;
        m_deferred_aim_exit = false;
        m_autoaim_trigger_held = false;
        m_fire_press_blocked_by_aim = false;
    }
    inherited::OnStateSwitch(S);
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(this->H_Parent());
    switch (S) {
    case eIdle:
        switch2_Idle();
        break;
    case eFire:
        switch2_Fire();
        break;
    case eUnloadMagazine:
        StartMagazineUnload();
        break;
    case eSilencerAction:
        StartSilencerAction();
        break;
    case eDetectorTransition:
        StartDetectorTransition();
        break;
    case eControllerAttack:
        StartControllerAttack();
        break;
    case eFireModeSwitch: {
        const shared_str motion = m_fire_mode_motion;
        m_fire_mode_motion = nullptr;
        m_fire_mode_duration = 0;
        if (HasWeaponActionMotion(motion)) {
            m_fire_mode_duration = PlayHUDMotion(motion, TRUE, this, eFireModeSwitch);
            string256 key;
            xr_sprintf(key, "lock_time_%s", motion.c_str());
            const float seconds = READ_IF_EXISTS(pSettings, r_float, HudSection().c_str(), key, 0.f);
            if (std::isfinite(seconds))
                m_fire_mode_duration = (std::max)(m_fire_mode_duration,
                    u32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f));

            const auto play_sound = [&](LPCSTR alias) {
                LPCSTR value = READ_IF_EXISTS(pSettings, r_string, cNameSect().c_str(), alias, nullptr);
                string256 path;
                if (!value || !value[0])
                    return false;
                _GetItem(value, 0, path);
                if (!path[0] || xr_strcmp(path, "$silent") == 0)
                    return false;
                PlaySound(alias, get_LastFP());
                return true;
            };
            const LPCSTR variant = IsMisfire() ? "snd_changefiremode_jammed"
                : (iAmmoElapsed == 0 ? "snd_changefiremode_empty" : nullptr);
            if (!PlayHudActionSound(motion) && (!variant || !play_sound(variant)))
                play_sound("snd_changefiremode");
        }
        if (!m_fire_mode_duration) {
            SetPending(FALSE);
            SwitchState(eIdle);
        }
        break;
    }
    case eMisfire:
        if (smart_cast<CActor*>(this->H_Parent()) && (Level().CurrentViewEntity() == H_Parent()))
            CurrentGameUI()->AddCustomStatic("gun_jammed", true);
        break;
    case eMagEmpty:
        switch2_Empty();
        break;
    case eReload:
        if (owner)
            m_sounds_enabled = owner->CanPlayShHdRldSounds();
        switch2_Reload();
        break;
    case eShowing:
        if (owner)
            m_sounds_enabled = owner->CanPlayShHdRldSounds();
        switch2_Showing();
        break;
    case eHiding:
        if (owner)
            m_sounds_enabled = owner->CanPlayShHdRldSounds();
        switch2_Hiding();
        break;
    case eHidden:
        switch2_Hidden();
        break;
    }
}

s32 CWeaponMagazined::HudLockTime(LPCSTR prefix, LPCSTR motion) const {
    string256 key;
    xr_sprintf(key, "%s%s", prefix, motion);
    const float seconds = READ_IF_EXISTS(pSettings, r_float, HudSection(), key, -1.f);
    return std::isfinite(seconds) && seconds >= 0.f
        ? s32(clampr(seconds, 0.f, 60.f) * 1000.f + 0.5f) : -1;
}

bool CWeaponMagazined::PlayMagazineReloadMotion(const shared_str& motion, BOOL mix) {
    const u32 duration = PlayHUDMotion(motion, mix, this, eReload);
    if (!IsGameTypeSingle() || !OnServer() || H_Parent() != Level().CurrentControlEntity() ||
        !GetHUDmode())
        return duration != 0;

    string256 key;
    xr_sprintf(key, "immediate_unhide_%s", motion.c_str());
    m_restore_detector_after_reload |= READ_IF_EXISTS(pSettings, r_bool, HudSection(), key, false);

    const s32 start = HudLockTime("lock_time_start_", motion.c_str());
    const s32 tail = HudLockTime("lock_time_end_", motion.c_str());
    const s32 total = HudLockTime("lock_time_", motion.c_str());
    if (start < 0 && tail < 0 && total < 0)
        return duration != 0;

    m_timed_magazine_reload = true;
    m_magazine_reload_commit_time = start >= 0 ? u32(start) : duration;
    m_magazine_reload_end_time = (std::max)(duration,
        (std::max)(m_magazine_reload_commit_time + u32((std::max)(tail, 0)),
                   u32((std::max)(total, 0))));
    return true;
}

void CWeaponMagazined::CommitMagazineReload() {
    if (IsMisfire()) {
        // Clearing a jam does not touch the magazine or reserve ammo.
        bMisfire = false;
        m_set_next_ammoType_on_reload = undefined_ammo_type;
    } else {
        ReloadMagazine();
    }
}

void CWeaponMagazined::UpdateMagazineReloadTiming() {
    const u32 elapsed = CurrStateTime();
    if (!m_magazine_reload_committed && elapsed >= m_magazine_reload_commit_time) {
        m_magazine_reload_committed = true;
        CommitMagazineReload();
        UpdateHudAmmoBones();
    }
    if (elapsed >= m_magazine_reload_end_time && !m_bStopAtEndAnimIsRunning)
        SwitchState(eIdle);
}

void CWeaponMagazined::UpdateCL() {
    if (m_telekinetic_flame_active &&
        (H_Parent() || Device.dwTimeGlobal - m_last_recharge_shot >= 120)) {
        StopFlameParticles();
        StopFlameParticles2();
        m_telekinetic_flame_active = false;
    }

    inherited::UpdateCL();
    float dt = Device.fTimeDelta;

    //когда происходит апдейт состояния оружия
    //ничего другого не делать
    if (GetNextState() == GetState()) {
        switch (GetState()) {
        case eShowing:
        case eHiding:
        case eReload:
        case eIdle: {
            if (GetState() == eReload && m_timed_magazine_reload)
                UpdateMagazineReloadTiming();
            fShotTimeCounter -= dt;
            clamp(fShotTimeCounter, 0.0f, flt_max);
        } break;
        case eUnloadMagazine:
            UpdateMagazineUnload();
            break;
        case eSilencerAction:
            UpdateSilencerAction();
            break;
        case eDetectorTransition:
            UpdateDetectorTransition();
            break;
        case eControllerAttack:
            UpdateControllerAttack();
            break;
        case eFireModeSwitch:
            if (CurrStateTime() >= m_fire_mode_duration && !m_bStopAtEndAnimIsRunning) {
                SetPending(FALSE);
                SwitchState(eIdle);
            }
            break;
        case eFire: {
            state_Fire(dt);
        } break;
        case eMisfire:
            state_Misfire(dt);
            break;
        case eMagEmpty:
            state_MagEmpty(dt);
            break;
        case eHidden:
            break;
        }
    }

    if (m_gunslinger_movement_idles)
        UpdateGunslingerMovementIdle();
    UpdateTimedHudInput();
    if (auto* hud = GetHUDmode() ? HudItemData() : nullptr) {
        const auto set_visible = [&](LPCSTR name, BOOL visible) {
            const u16 bone = hud->m_model->LL_BoneID(name);
            if (bone != BI_NONE && hud->m_model->LL_GetBoneVisible(bone) != visible)
                hud->m_model->LL_SetBoneVisible(bone, visible, FALSE);
        };
        set_visible("mui_broken", !!IsMisfire());
        set_visible("mui_loading", GetAmmoElapsed() > 0 && !IsMisfire() && RechargeProgress() < 1.f);
    }
    UpdateSounds();
}

void CWeaponMagazined::UpdateSounds() {
    if (Device.dwFrame == dwUpdateSounds_Frame)
        return;

    dwUpdateSounds_Frame = Device.dwFrame;

    Fvector P = get_LastFP();
    m_sounds.SetPosition("sndShow", P);
    m_sounds.SetPosition("sndHide", P);
    if (m_cyclic_shot_sound.size())
        m_sounds.SetPosition(m_cyclic_shot_sound.c_str(), P);
    m_sounds.SetPosition("sndReload", P);
    if (m_has_breechblock_sound)
        m_sounds.SetPosition("sndBreechblock", P);
    if (m_has_shot_jam_sound)
        m_sounds.SetPosition("sndShotJam", P);
    //. nah	m_sounds.SetPosition("sndEmptyClick", P);
}

bool CWeaponMagazined::RollForLightMisfire() const {
    const auto section = cNameSect();
    if (!READ_IF_EXISTS(pSettings, r_bool, section, "use_light_misfire", false))
        return false;
    if (READ_IF_EXISTS(pSettings, r_bool, HudSection(), "disable_light_misfires_with_detector", false) &&
        ReloadDetector())
        return false;

    const float start = READ_IF_EXISTS(pSettings, r_float, section, "light_misfire_start_condition", 1.f);
    const float end = READ_IF_EXISTS(pSettings, r_float, section, "light_misfire_end_condition", 0.f);
    const float condition = GetCondition();
    if (condition > start)
        return false;

    const float start_probability =
        READ_IF_EXISTS(pSettings, r_float, section, "light_misfire_start_probability", 0.f);
    const float end_probability =
        READ_IF_EXISTS(pSettings, r_float, section, "light_misfire_end_probability", 0.f);
    const float wear = end < start ? clampr((start - condition) / (start - end), 0.f, 1.f) : 1.f;
    const float probability =
        clampr(start_probability + wear * (end_probability - start_probability), 0.f, 1.f);
    return ::Random.randF(0.f, 1.f) < probability;
}

void CWeaponMagazined::PlayLightMisfire() {
    m_bFireSingleShot = false;
    CWeapon::FireEnd();
    SetPending(TRUE);

    LPCSTR motion = OptionalHudMotion("anm_shoot_lightmisfire", nullptr);
    if (IsZoomed() && !IsRotatingToZoom())
        motion = OptionalHudMotion("anm_shoot_lightmisfire_aim", motion);

    const bool has_misfire_sound = pSettings->line_exist(cNameSect(), "snd_light_misfire");
    PlaySound(has_misfire_sound ? "sndLightMisfire" : "sndEmptyClick", get_LastFP());

    float delay = fOneShotTime;
    if (motion && GetHUDmode()) {
        const u32 duration = PlayHUDMotion(motion, TRUE, this, eFire);
        delay = (std::max)(delay, float(duration) * 0.001f);

        string128 lock_key;
        xr_sprintf(lock_key, "lock_time_%s", motion);
        delay = (std::max)(delay, READ_IF_EXISTS(pSettings, r_float, HudSection(), lock_key, 0.f));
    }
    fShotTimeCounter = delay;
}

float CWeaponMagazined::ActiveAutoAimTime() {
    if (!IsGameTypeSingle() || !ParentIsActor() || !std::isfinite(m_autoaim_time) ||
        !m_autoaim_modes.size())
        return 0.f;
    string32 mode;
    if (GetQueueSize() < 0)
        xr_strcpy(mode, "a");
    else
        xr_sprintf(mode, "%d", GetQueueSize());
    string32 candidate;
    for (int i = 0, count = _GetItemCount(m_autoaim_modes.c_str()); i < count; ++i) {
        _GetItem(m_autoaim_modes.c_str(), i, candidate);
        if (xr_strcmp(mode, candidate) == 0)
            return m_autoaim_time;
    }
    return 0.f;
}

bool CWeaponMagazined::AutoAimAllowsShot(const Fvector& origin, const Fvector& direction, float wait) {
    collide::rq_result hit;
    const bool hit_object = Level().ObjectSpace.RayPick(origin, direction, 1000.f,
        collide::rqtBoth, hit, H_Parent()) && hit.O;
    const auto* entity = hit_object ? smart_cast<const CEntity*>(hit.O) : nullptr;
    const bool thermal_target = hit_object &&
        (smart_cast<const CAI_Crow*>(hit.O) ||
         (smart_cast<const CEntityAlive*>(hit.O) && !smart_cast<const CAI_Bloodsucker*>(hit.O)));
    const bool target = hit_object && (!m_autoaim_only_alive || thermal_target) &&
        (!m_autoaim_ignore_dead || (entity && entity->g_Alive()));

    if (wait < 0.f) {
        if (target && m_autoaim_trigger_held)
            return true;
        if (m_autoaim_cancel || !m_autoaim_trigger_held) {
            m_autoaim_waiting = false;
            m_bFireSingleShot = false;
            StopShooting();
        }
        return false;
    }

    const u32 now = Device.dwTimeGlobal;
    if (!m_autoaim_waiting || (m_autoaim_after_release && m_autoaim_trigger_held)) {
        m_autoaim_start_time = now;
        m_autoaim_waiting = true;
    }
    return target || float(now - m_autoaim_start_time) * 0.001f >= wait;
}

int CWeaponMagazined::EffectiveQueueSize() const {
    if (!IsGameTypeSingle() || m_max_queue_size <= 0)
        return m_iQueueSize;
    return m_iQueueSize < 0 ? m_max_queue_size : std::min(m_max_queue_size, m_iQueueSize);
}

void CWeaponMagazined::state_Fire(float dt) {
    const int queue_size = EffectiveQueueSize();
    if (IsHudTransitionLocked()) {
        fShotTimeCounter = (std::max)(fShotTimeCounter - dt, -dt);
        return;
    }

    if (iAmmoElapsed > 0 && !IsMisfire() && !IsPending()) {
        VERIFY(fOneShotTime > 0.f);

        Fvector p1, d;
        p1.set(get_LastFP());
        d.set(get_LastFD());

        if (!H_Parent())
            return;

        CInventoryOwner* io = smart_cast<CInventoryOwner*>(H_Parent());
        if (NULL == io->inventory().ActiveItem()) {
            Log("current_state", GetState());
            Log("next_state", GetNextState());
            Log("item_sect", cNameSect().c_str());
            Log("H_Parent", H_Parent()->cNameSect().c_str());
        }

        CEntity* E = smart_cast<CEntity*>(H_Parent());
        if (!TryGetGunslingerShotParams(*E, p1, d))
            E->g_fireParams(this, p1, d);

        const bool jam_prevents_shot = JamPreventsShot();
        const bool gunslinger_jam = IsGameTypeSingle() && ParentIsActor() &&
            (jam_prevents_shot || READ_IF_EXISTS(pSettings, r_bool, HudSection(), "gunslinger_jam_after_shot", false));
        const float autoaim_time = ActiveAutoAimTime();
        const bool waiting_after_release = autoaim_time > 0.f && m_autoaim_after_release && m_autoaim_waiting;
        if (!E->g_stateFire() && !(gunslinger_jam && m_bFireSingleShot) &&
            !waiting_after_release && !(autoaim_time != 0.f && m_autoaim_trigger_held)) {
            StopShooting();
            if (autoaim_time != 0.f)
                return;
        }

        if (m_iShotNum == 0) {
            m_vStartPos = p1;
            m_vStartDir = d;
        };

        VERIFY(!m_magazine.empty());

        while (!m_magazine.empty() && fShotTimeCounter < 0 &&
               (IsWorking() || m_bFireSingleShot || (autoaim_time != 0.f && m_autoaim_trigger_held) ||
                (waiting_after_release && m_autoaim_waiting)) &&
               (queue_size < 0 || m_iShotNum < queue_size)) {
            if (autoaim_time != 0.f && !AutoAimAllowsShot(p1, d, autoaim_time))
                return;
            m_autoaim_waiting = false;
            // RPG-7 checks electronics when it launches the rocket.
            const bool electronics_jam = HasElectronicsMisfire() && !smart_cast<CWeaponRPG7*>(this);
            const bool jam_this_shot = gunslinger_jam && (RollForMisfire() || electronics_jam);
            if (jam_this_shot && RollForLightMisfire()) {
                PlayLightMisfire();
                return;
            }
            if (jam_this_shot && jam_prevents_shot) {
                bMisfire = true;
                m_bFireSingleShot = false;
                CWeapon::FireEnd();
                SetPending(TRUE);
                PlaySound(m_has_shot_jam_sound ? "sndShotJam" : "sndEmptyClick", get_LastFP());
                PlayAnimShoot();
                UpdateWorldAnimation(eFire, true);
                fShotTimeCounter = fOneShotTime;
                if (m_bStopAtEndAnimIsRunning && m_startedMotionState == eFire) {
                    const float duration = float(m_dwMotionEndTm - m_dwMotionStartTm) * 0.001f;
                    fShotTimeCounter = (std::max)(fShotTimeCounter, duration);
                }
                return;
            }
            if (!gunslinger_jam && CheckForMisfire(electronics_jam)) {
                StopShooting();
                return;
            }

            m_bFireSingleShot = false;

            float shot_interval = fOneShotTime;
            if (m_iQueueSize == 1) {
                if (std::isfinite(m_fSingleShotsTimeDelta) && m_fSingleShotsTimeDelta > 0.f)
                    shot_interval = m_fSingleShotsTimeDelta;
            } else if (m_iBaseDispersionedBulletsCount > 1 &&
                       m_iShotNum < m_iBaseDispersionedBulletsCount - 1 &&
                       std::isfinite(m_fBaseDispersionedBulletsTimeDelta) &&
                       m_fBaseDispersionedBulletsTimeDelta > 0.f) {
                // m_iShotNum still excludes this shot. Shorten only the gaps within the initial burst.
                shot_interval = m_fBaseDispersionedBulletsTimeDelta;
            }

            if (std::isfinite(m_recharge_time) && m_recharge_time > shot_interval) {
                fShotTimeCounter = m_recharge_time;
            } else {
                fShotTimeCounter += shot_interval;
            }
            m_last_recharge_shot = Device.dwTimeGlobal;
            m_has_recharge_shot = true;

            ++m_iShotNum;

            // The jammed shot clip needs the jam flag before FireTrace consumes the round.
            if (jam_this_shot)
                bMisfire = true;
            m_deferred_hud_shot = false;
            OnShot();

            if (m_iShotNum > m_iBaseDispersionedBulletsCount)
                FireTrace(p1, d);
            else
                FireTrace(m_vStartPos, m_vStartDir);

            if (jam_this_shot || (waiting_after_release && !m_autoaim_trigger_held))
                break;
        }

        if (m_iShotNum == queue_size)
            m_bStopedAfterQueueFired = true;

        UpdateSounds();
    }

    if (fShotTimeCounter < 0) {
        /*
                        if(bDebug && H_Parent() && (H_Parent()->ID() != Actor()->ID()))
                        {
                                Msg("stop shooting w=[%s] magsize=[%d] sshot=[%s] qsize=[%d]
           shotnum=[%d]", IsWorking()?"true":"false", m_magazine.size(),
                                                m_bFireSingleShot?"true":"false",
                                                m_iQueueSize,
                                                m_iShotNum);
                        }
        */
        if (iAmmoElapsed == 0 && !IsMisfire())
            OnMagazineEmpty();

        StopShooting();
    } else {
        fShotTimeCounter -= dt;
    }
}

void CWeaponMagazined::state_Misfire(float dt) {
    OnEmptyClick();
    SwitchState(eIdle);

    bMisfire = true;

    UpdateSounds();
}

void CWeaponMagazined::state_MagEmpty(float dt) {}

void CWeaponMagazined::SetDefaults() { CWeapon::SetDefaults(); }

void CWeaponMagazined::OnShot() {
    UpdateWorldAnimation(eFire, true);

    // Camera
    AddShotEffector();

    // Animation
    PlayAnimShoot();
    PlayMagazineShotEffects();
}

void CWeaponMagazined::StopCyclicShotSound() {
    if (m_cyclic_shot_sound.size()) {
        m_sounds.StopSound(m_cyclic_shot_sound.c_str());
        m_cyclic_shot_sound = nullptr;
    }
}

void CWeaponMagazined::PlayMagazineShotSound() {
    if (!IsMisfire() && GetState() == eFire &&
        READ_IF_EXISTS(pSettings, r_bool, HudSection(), "cyclic_shoot_sound", false)) {
        if (m_cyclic_shot_sound.size())
            return;

        LPCSTR alias = ShotSound();
        string256 motion_key, motion_alias, sound_path;
        if (m_current_motion.size()) {
            xr_sprintf(motion_key, "snd_%s", m_current_motion.c_str());
            const LPCSTR sound = READ_IF_EXISTS(pSettings, r_string, HudSection(), motion_key, nullptr);
            if (sound && sound[0]) {
                _GetItem(sound, 0, sound_path);
                if (sound_path[0] && xr_strcmp(sound_path, "$silent") != 0) {
                    xr_sprintf(motion_alias, "%s:%s", HudSection().c_str(), motion_key);
                    alias = motion_alias;
                }
            }
        }

        if (alias && alias[0]) {
            m_sounds.PlaySound(alias, get_LastFP(), H_Root(), !!GetHUDmode(), true);
            m_cyclic_shot_sound = alias;
        }
        return;
    }

    if (m_motion_play_frame != Device.dwFrame || !PlayHudActionSound(m_current_motion))
        PlaySound(ShotSound(), get_LastFP());
}

void CWeaponMagazined::PlayMagazineShotEffects() {
    PlayMagazineShotSound();
    if (IsMisfire()) {
        if (m_has_shot_jam_sound)
            PlaySound("sndShotJam", get_LastFP());
    } else if (m_has_breechblock_sound) {
        PlaySound("sndBreechblock", get_LastFP());
    }

    // Shell Drop
    Fvector vel;
    PHGetLinearVell(vel);
    OnShellDrop(get_LastSP(), vel);

    // Огонь из ствола
    StartFlameParticles();

    //дым из ствола
    ForceUpdateFireParticles();
    StartSmokeParticles(get_LastFP(), vel);
}

LPCSTR CWeaponMagazined::TelekineticRocketSection() const {
    const LPCSTR rocket = READ_IF_EXISTS(pSettings, r_string, cNameSect(), "rocket_class", nullptr);
    if (rocket && rocket[0])
        return rocket;

    const LPCSTR grenade =
        READ_IF_EXISTS(pSettings, r_string, m_magazine.back().m_ammoSect, "fake_grenade_name", nullptr);
    return grenade && grenade[0] ? grenade : nullptr;
}

bool CWeaponMagazined::CanFireTelekinetically() const {
    if (H_Parent() || getDestroy() || IsQuestItem() || IsMisfire() ||
        GetCondition() <= 0.f || m_magazine.empty())
        return false;

    const LPCSTR rocket_section = TelekineticRocketSection();
    if (!rocket_section)
        return !UpgradeGrenadeMode();

    const auto* launcher = smart_cast<const CRocketLauncher*>(this);
    return launcher && launcher->CanLaunchTelekineticRocket(rocket_section);
}

const Fvector& CWeaponMagazined::TelekineticMuzzle() {
    return UpgradeGrenadeMode() ? get_LastFP2() : get_LastFP();
}

void CWeaponMagazined::FireTelekineticShot(CObject& shooter, const Fvector& pos, const Fvector& dir) {
    if (!OnServer() || !IsGameTypeSingle() || !CanFireTelekinetically())
        return;

    const u32 now = Device.dwTimeGlobal;
    const float shot_interval = (std::max)(fOneShotTime, m_recharge_time);
    if (m_has_recharge_shot && float(now - m_last_recharge_shot) * 0.001f < shot_interval)
        return;

    m_last_recharge_shot = now;
    m_has_recharge_shot = true;
    if (RollForMisfire()) {
        bMisfire = true;
        return;
    }

    if (const LPCSTR rocket_section = TelekineticRocketSection()) {
        auto* launcher = smart_cast<CRocketLauncher*>(this);
        if (!launcher)
            return;
        const u16 rocket_id = launcher->LaunchTelekineticRocket(*this, shooter.ID(), rocket_section, pos, dir);
        if (rocket_id == u16(-1))
            return;

        const auto& cartridge = m_magazine.back();
        ChangeCondition(-GetWeaponDeterioration() * cartridge.param_s.impair);
        UpdateHudAmmoBones(&cartridge);
        m_magazine.pop_back();
        --iAmmoElapsed;
        if (auto* rpg = smart_cast<CWeaponRPG7*>(this))
            rpg->UpdateMissileVisibility();

        NET_Packet packet;
        u_EventGen(packet, GE_LAUNCH_ROCKET, ID());
        packet.w_u16(rocket_id);
        u_EventSend(packet);
    } else {
        FireTraceFrom(shooter, pos, dir);
    }

    Fvector velocity;
    PHGetLinearVell(velocity);
    if (UpgradeGrenadeMode()) {
        PlaySound("sndShotG", pos);
        StartFlameParticles2();
    } else {
        PlaySound(ShotSound(), pos);
        OnShellDrop(get_LastSP(), velocity);
        StartFlameParticles();
        StartSmokeParticles(pos, velocity);
    }
    m_telekinetic_flame_active = true;
    ForceUpdateAmmo();
}

void CWeaponMagazined::OnEmptyClick() { PlaySound("sndEmptyClick", get_LastFP()); }

void CWeaponMagazined::PlayDryFireMotion(LPCSTR normal, LPCSTR aimed) {
    if (GetState() != eIdle || GetNextState() != eIdle || IsPending() || !GetHUDmode())
        return;

    const shared_str motion = SelectDryFireMotion(normal, aimed);
    // Stop-at-end clips return to idle through OnAnimationEnd(eIdle).
    if (motion.c_str() && !PlayHUDMotion(motion, TRUE, this, eIdle))
        PlayAnimIdle();
}

shared_str CWeaponMagazined::SelectDryFireMotion(LPCSTR normal, LPCSTR aimed) const {
    LPCSTR motion = OptionalHudMotion(normal, nullptr);
    if (IsZoomed() && !IsRotatingToZoom())
        motion = OptionalHudMotion(aimed, motion);
    const LPCSTR prefix = motion &&
        std::strncmp(motion, "anm_fakeshoot_aim", sizeof("anm_fakeshoot_aim") - 1) == 0
        ? "anm_fakeshoot_aim" : "anm_fakeshoot";
    return MaskedHudMotion(motion, prefix);
}

void CWeaponMagazined::OnAnimationEnd(u32 state) {
    switch (state) {
    case eReload:
        if (GetState() == eReload && GetNextState() == eReload && !m_timed_magazine_reload) {
            CommitMagazineReload();
            SwitchState(eIdle);
        }
        break;
    case eHiding:
        SwitchState(eHidden);
        break; // End of Hide
    case eShowing:
        SwitchState(eIdle);
        break; // End of Show
    case eIdle:
        if (IsHudTransitionLocked())
            break;
        if (GetState() == eIdle && GetNextState() == eIdle)
            switch2_Idle();
        else if (CanPlayHipIdleDuringRecharge())
            PlayAnimIdle();
        break; // Keep showing idle
    }
    inherited::OnAnimationEnd(state);
}

void CWeaponMagazined::switch2_Idle() {
    if (READ_IF_EXISTS(pSettings, r_bool, HudSection(), "stop_all_sounds_before_idle", false))
        m_sounds.StopAllSounds();
    m_iShotNum = 0;
    m_autoaim_waiting = false;
    if (m_fOldBulletSpeed != 0.f)
        SetBulletSpeed(m_fOldBulletSpeed);

    SetPending(FALSE);
    PlayAnimIdle();
}

#ifdef DEBUG
#include "ai\stalker\ai_stalker.h"
#include "object_handler_planner.h"
#endif
void CWeaponMagazined::switch2_Fire() {
    CInventoryOwner* io = smart_cast<CInventoryOwner*>(H_Parent());
    CInventoryItem* ii = smart_cast<CInventoryItem*>(this);
#ifdef DEBUG
    if (!io)
        return;
    // VERIFY2					(io,make_string("no inventory owner, item
    // %s",*cName()));

    if (ii != io->inventory().ActiveItem())
        Msg("! not an active item, item %s, owner %s, active item %s", *cName(),
            *H_Parent()->cName(),
            io->inventory().ActiveItem() ? *io->inventory().ActiveItem()->object().cName()
                                         : "no_active_item");

    if (!(io && (ii == io->inventory().ActiveItem()))) {
        CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(H_Parent());
        if (stalker) {
            stalker->planner().show();
            stalker->planner().show_current_world_state();
            stalker->planner().show_target_world_state();
        }
    }
#else
    if (!io)
        return;
#endif // DEBUG

    //
    //	VERIFY2(
    //		io && (ii == io->inventory().ActiveItem()),
    //		make_string(
    //			"item[%s], parent[%s]",
    //			*cName(),
    //			H_Parent() ? *H_Parent()->cName() : "no_parent"
    //		)
    //	);

    m_bStopedAfterQueueFired = false;
    m_autoaim_waiting = false;
    m_bFireSingleShot = true;
    m_iShotNum = 0;

    if ((OnClient() || Level().IsDemoPlay()) && !IsWorking())
        FireStart();
}

void CWeaponMagazined::switch2_Empty() {
    OnZoomOut();

    if (!TryReload()) {
        OnEmptyClick();
    } else {
        inherited::FireEnd();
    }
}
void CWeaponMagazined::PlayReloadSound() {
    if (m_sounds_enabled)
        PlaySound(ReloadSound(), get_LastFP());
}

bool CWeaponMagazined::IsLastRoundJam() const {
    if (iAmmoElapsed == 0)
        return true;

    // With post-shot jams the fired round has already been removed.
    // A remaining round needs the loaded unjam pose.
    return iAmmoElapsed == 1 &&
           !READ_IF_EXISTS(pSettings, r_bool, HudSection(), "gunslinger_jam_after_shot", false) &&
           READ_IF_EXISTS(pSettings, r_bool, HudSection(), "gunslinger_last_round_jam", false);
}

bool CWeaponMagazined::IsReloadAmmoChange() const {
    return !IsMisfire() && m_set_next_ammoType_on_reload < m_ammoTypes.size();
}

CCustomDetector* CWeaponMagazined::ReloadDetector() const {
    if (!g_player_hud || IsGrenadeLauncherAttached())
        return nullptr;

    const auto* weapon_hud = g_player_hud->attached_item(0);
    const auto* detector_hud = g_player_hud->attached_item(1);
    if (!weapon_hud || weapon_hud->m_parent_hud_item != this || !detector_hud)
        return nullptr;

    return smart_cast<CCustomDetector*>(detector_hud->m_parent_hud_item);
}

shared_str CWeaponMagazined::AmmoChangeReloadMotion(LPCSTR suffix, CCustomDetector* detector) const {
    if (!IsReloadAmmoChange())
        return {};

    const LPCSTR hud = HudSection().c_str();
    const int mode = FireModeForHudBones();
    string32 mask_key;
    if (mode < 0)
        xr_strcpy(mask_key, "mask_firemode_a");
    else
        xr_sprintf(mask_key, "mask_firemode_%d", mode);
    const LPCSTR mask = READ_IF_EXISTS(pSettings, r_string, hud, mask_key, nullptr);

    for (LPCSTR variant : {mask, ""}) {
        if (!variant)
            continue;
        string128 motion;
        xr_sprintf(motion, "anm_reload%s%s_ammochange%s", variant,
            iAmmoElapsed == 0 ? "_empty" : "", suffix);
        if (pSettings->line_exist(hud, motion) && (!detector || detector->CanPlayWeaponReload(motion)))
            return motion;
    }
    return {};
}

shared_str CWeaponMagazined::DetectorReloadMotion(CCustomDetector* detector) const {
    const shared_str ammo_change = AmmoChangeReloadMotion("_detector", detector);
    if (ammo_change.size())
        return ammo_change;

    LPCSTR motion = IsMisfire() ? (IsLastRoundJam() ? "anm_reload_jammed_last_detector"
                                                 : "anm_reload_jammed_detector")
                               : (iAmmoElapsed == 0 ? "anm_reload_empty_detector"
                                                    : "anm_reload_detector");
    const shared_str masked = MaskedHudMotion(motion, "anm_reload");
    if (pSettings->line_exist(HudSection(), masked.c_str()) &&
        (!detector || detector->CanPlayWeaponReload(masked.c_str())))
        return masked;
    return pSettings->line_exist(HudSection(), motion) && (!detector || detector->CanPlayWeaponReload(motion))
        ? shared_str(motion) : shared_str();
}

LPCSTR CWeaponMagazined::ReloadSound() const {
    const shared_str weapon_section = cNameSect();
    LPCSTR section = weapon_section.c_str();
    if (iAmmoElapsed > 0 && IsReloadAmmoChange() &&
        pSettings->line_exist(section, "snd_changecartridgetype"))
        return "snd_changecartridgetype";

    if (auto* detector = ReloadDetector()) {
        if (DetectorReloadMotion(detector).size()) {
            LPCSTR sound = IsMisfire()
                               ? (IsLastRoundJam() ? "snd_reload_jammed_last_detector"
                                                   : "snd_reload_jammed_detector")
                               : (iAmmoElapsed == 0 ? "snd_reload_empty_detector"
                                                    : "snd_reload_detector");
            const bool use_detector_sound = !IsMisfire() ||
                READ_IF_EXISTS(pSettings, r_bool, HudSection(),
                               IsLastRoundJam() ? "use_jammed_last_detector_snd" : "use_jammed_detector_snd",
                               true);
            if (use_detector_sound && pSettings->line_exist(section, sound))
                return sound;
        }
    }
    if (IsMisfire()) {
        if (IsLastRoundJam() && pSettings->line_exist(section, "snd_reload_jammed_last"))
            return "snd_reload_jammed_last";
        const LPCSTR keys[] = {"snd_unjam", "snd_reload_misfire", "snd_reload_jammed"};
        for (LPCSTR key : keys)
            if (pSettings->line_exist(section, key)) return key;
    } else if (!iAmmoElapsed) {
        const LPCSTR keys[] = {"snd_reload_full", "snd_reload_empty"};
        for (LPCSTR key : keys)
            if (pSettings->line_exist(section, key)) return key;
    }
    return "sndReload";
}

LPCSTR CWeaponMagazined::OptionalHudMotion(LPCSTR preferred, LPCSTR fallback) const {
    return pSettings->line_exist(HudSection().c_str(), preferred) ? preferred : fallback;
}

LPCSTR CWeaponMagazined::ReloadMotion(bool launcher) const {
    LPCSTR section = HudSection().c_str();
    if (IsReloadAmmoChange()) {
        LPCSTR motion = iAmmoElapsed == 0 ? "anm_reload_empty_ammochange" : "anm_reload_ammochange";
        if (launcher) {
            LPCSTR launcher_motion = iAmmoElapsed == 0 ? "anm_reload_empty_ammochange_w_gl"
                                                       : "anm_reload_ammochange_w_gl";
            if (pSettings->line_exist(section, launcher_motion))
                return launcher_motion;
        } else if (pSettings->line_exist(section, motion)) {
            return motion;
        }
    }
    if (IsMisfire()) {
        if (IsLastRoundJam() && launcher &&
            pSettings->line_exist(section, "anm_reload_jammed_last_w_gl"))
            return "anm_reload_jammed_last_w_gl";
        if (IsLastRoundJam() && pSettings->line_exist(section, "anm_reload_jammed_last"))
            return "anm_reload_jammed_last";
        if (launcher) {
            const LPCSTR keys[] = {"anm_unjam_w_gl", "anm_reload_misfire_w_gl",
                                  "anm_reload_jammed_w_gl"};
            for (LPCSTR key : keys)
                if (pSettings->line_exist(section, key)) return key;
        }
        const LPCSTR keys[] = {"anm_unjam", "anm_reload_misfire", "anm_reload_jammed"};
        for (LPCSTR key : keys)
            if (pSettings->line_exist(section, key)) return key;
    } else if (!iAmmoElapsed) {
        if (launcher) {
            const LPCSTR keys[] = {"anm_reload_full_w_gl", "anm_reload_empty_w_gl"};
            for (LPCSTR key : keys)
                if (pSettings->line_exist(section, key)) return key;
        }
        const LPCSTR keys[] = {"anm_reload_full", "anm_reload_empty"};
        for (LPCSTR key : keys)
            if (pSettings->line_exist(section, key)) return key;
    }
    if (launcher && pSettings->line_exist(section, "anm_reload_w_gl"))
        return "anm_reload_w_gl";
    return "anm_reload";
}

void CWeaponMagazined::switch2_Reload() {
    CWeapon::FireEnd();

    PlayReloadSound();
    PlayAnimReload();
    SetPending(TRUE);
}
void CWeaponMagazined::switch2_Hiding() {
    OnZoomOut();
    CWeapon::FireEnd();

    if (m_sounds_enabled)
        PlaySound("sndHide", get_LastFP());

    PlayAnimHide();
    SetPending(TRUE);
}

void CWeaponMagazined::switch2_Hidden() {
    CWeapon::FireEnd();

    StopCurrentAnimWithoutCallback();

    signal_HideComplete();
    RemoveShotEffector();
}
void CWeaponMagazined::switch2_Showing() {
    if (m_sounds_enabled)
        PlaySound("sndShow", get_LastFP());

    SetPending(TRUE);
    PlayAnimShow();
}

bool CWeaponMagazined::PlayTimedHudTransition(const shared_str& motion) {
    const u32 clip_time = PlayHUDMotion(motion, TRUE, this, eIdle);
    const s32 lock = IsGameTypeSingle() ? HudLockTime("lock_time_", motion.c_str()) : -1;
    m_timed_hud_motion = lock > 0 ? motion : shared_str();
    m_hud_transition_start = Device.dwTimeGlobal;
    m_hud_transition_lock = lock > 0 ? u32(lock) : 0;
    return clip_time != 0 || m_hud_transition_lock != 0;
}

bool CWeaponMagazined::IsHudTransitionLocked() const {
    return m_timed_hud_motion.size() && m_current_motion == m_timed_hud_motion &&
        Device.dwTimeGlobal - m_hud_transition_start < m_hud_transition_lock;
}

bool CWeaponMagazined::IsEnteringAim() {
    if (!IsGameTypeSingle() || !IsZoomed() || !HudItemData() ||
        H_Parent() != Level().CurrentControlEntity())
        return false;

    const LPCSTR motion = m_current_motion.c_str();
    const bool entry_motion = motion &&
        std::strncmp(motion, "anm_idle_aim_start", sizeof("anm_idle_aim_start") - 1) == 0;
    return IsRotatingToZoom() || (IsAlternativeAimActive() && m_fAlternativeAimFactor < 1.f) ||
        (entry_motion && (m_bStopAtEndAnimIsRunning || IsHudTransitionLocked()));
}

bool CWeaponMagazined::HasFireActionInProgress() {
    const LPCSTR motion = m_current_motion.c_str();
    const bool shot_motion = m_startedMotionState == eFire || (motion &&
        std::strncmp(motion, "anm_fakeshoot", sizeof("anm_fakeshoot") - 1) == 0);
    return IsWorking() || m_deferred_hud_shot || m_autoaim_waiting ||
        GetState() == eFire || GetNextState() == eFire ||
        GetState() == eFire2 || GetNextState() == eFire2 ||
        (m_bStopAtEndAnimIsRunning && shot_motion);
}

bool CWeaponMagazined::HandleTimedFireInput(u32 flags) {
    if (flags & CMD_STOP) {
        m_autoaim_trigger_held = false;
        if (m_fire_press_blocked_by_aim) {
            m_fire_press_blocked_by_aim = false;
            return true;
        }
        // The preceding press only queued a shot. It did not start firing or empty-mag reload.
        return GetState() == eIdle && GetNextState() == eIdle &&
            (m_deferred_hud_shot || IsHudTransitionLocked());
    }
    if (!(flags & CMD_START))
        return false;
    m_fire_press_blocked_by_aim = IsEnteringAim();
    if (m_fire_press_blocked_by_aim)
        return true;

    if (!CanOwnerFire())
        return true;

    if (!IsPending())
        m_autoaim_trigger_held = true;

    const auto* actor = smart_cast<const CActor*>(H_Parent());
    if (!IsGameTypeSingle() || !OnServer() || !actor || !actor->g_Alive() ||
        actor != Level().CurrentControlEntity() || !GetHUDmode())
        return false;

    if (m_gunslinger_movement_idles && (actor->MovingState() & mcSprint) && !IsPending() &&
        GetState() == eIdle && GetNextState() == eIdle) {
        const shared_str motion = SprintTransitionMotion(false);
        if (HasWeaponActionMotion(motion) && HudLockTime("lock_time_", motion.c_str()) > 0) {
            m_previous_hud_movement |= mcSprint;
            m_deferred_hud_shot = true;
            return true;
        }
    }
    const LPCSTR motion = m_current_motion.c_str();
    const bool leaving_aim = !IsZoomed() && motion &&
        std::strncmp(motion, "anm_idle_aim_end", sizeof("anm_idle_aim_end") - 1) == 0;
    if (IsHudTransitionLocked() && !leaving_aim) {
        string256 key;
        xr_sprintf(key, "autoshoot_%s", m_current_motion.c_str());
        m_deferred_hud_shot |= READ_IF_EXISTS(pSettings, r_bool, HudSection(), key, false);
        return true;
    }

    m_deferred_hud_shot = false;
    return false;
}

bool CWeaponMagazined::ShouldDelayAimExit() {
    if (!IsGameTypeSingle() || !OnServer() || H_Parent() != Level().CurrentControlEntity() ||
        !GetHUDmode() || !IsZoomed())
        return false;

    const bool firing = GetState() == eFire || GetNextState() == eFire;
    if (GetQueueSize() != 1 &&
        (m_autoaim_trigger_held || (firing && !IsRecoveringFromShot())))
        return true;

    if (!IsPending() && GetState() == eIdle && GetNextState() == eIdle)
        return false;

    constexpr LPCSTR key = "allow_halfaimstate";
    const shared_str optic = ScopeLensUpgradeSection(key);
    if (!pSettings->line_exist(HudSection(), key) &&
        (!IsScopeAttached() || !pSettings->line_exist(optic, key)))
        return false;

    const bool weapon_allows = READ_IF_EXISTS(pSettings, r_bool, HudSection(), key, false);
    const bool optic_allows = !IsScopeAttached() || READ_IF_EXISTS(pSettings, r_bool, optic, key, false);
    return !weapon_allows || !optic_allows;
}

bool CWeaponMagazined::DeferAimExit() {
    m_deferred_aim_exit = ShouldDelayAimExit();
    return m_deferred_aim_exit;
}

void CWeaponMagazined::UpdateTimedHudInput() {
    if (!m_timed_hud_motion.size() && !m_deferred_hud_shot && !m_deferred_aim_exit)
        return;

    const auto* actor = smart_cast<const CActor*>(H_Parent());
    if (!actor || !actor->g_Alive() || actor != Level().CurrentControlEntity() ||
        actor->inventory().ActiveItem() != this || !GetHUDmode()) {
        m_timed_hud_motion = nullptr;
        m_deferred_aim_exit = false;
        m_deferred_hud_shot = false;
        return;
    }

    if (m_timed_hud_motion.size() && !IsHudTransitionLocked()) {
        const bool play_idle = m_current_motion == m_timed_hud_motion &&
            !m_bStopAtEndAnimIsRunning && !IsPending();
        m_timed_hud_motion = nullptr;
        if (play_idle)
            PlayAnimIdle();
    }

    if (m_deferred_aim_exit && !ShouldDelayAimExit()) {
        OnZoomOut();
        PlayAimTransition(false);
    }

    if (!m_deferred_hud_shot)
        return;

    if ((CurrentGameUI() && CurrentGameUI()->TopInputReceiver()) ||
        (actor->GetItemUseController() && actor->GetItemUseController()->IsWeaponLocked())) {
        m_deferred_hud_shot = false;
        return;
    }
    if (IsHudTransitionLocked() || IsPending() || (actor->MovingState() & mcSprint) ||
        GetState() != eIdle || GetNextState() != eIdle || (!IsMisfire() && RechargeProgress() < 1.f))
        return;

    m_deferred_hud_shot = false;
    const bool trigger_held = m_autoaim_trigger_held;
    Action(kWPN_FIRE, CMD_START);
    if (!trigger_held) {
        m_autoaim_trigger_held = false;
        CWeapon::FireEnd();
    }
}

bool CWeaponMagazined::Action(u16 cmd, u32 flags) {
    if (cmd == kWPN_FIRE && HandleTimedFireInput(flags))
        return true;

    if (cmd == kWPN_ZOOM || cmd == kWPN_ZOOM_ALTER) {
        const bool entering_aim = !IsZoomed() ||
            (cmd == kWPN_ZOOM_ALTER && !IsAlternativeAimActive());
        if ((flags & CMD_START) && entering_aim && IsGameTypeSingle() &&
            H_Parent() == Level().CurrentControlEntity() && HasFireActionInProgress())
            return true;

        if ((flags & CMD_START) && m_deferred_aim_exit) {
            m_deferred_aim_exit = false;
            return true;
        }
        const bool was_zoomed = IsZoomed();
        const bool handled = inherited::Action(cmd, flags);
        if (handled && was_zoomed != IsZoomed())
            PlayAimTransition(IsZoomed());
        return handled;
    }

    if (IsHudTransitionLocked() && (cmd == kWPN_RELOAD || cmd == kWPN_NEXT ||
        cmd == kWPN_FIREMODE_PREV || cmd == kWPN_FIREMODE_NEXT))
        return true;
    if (inherited::Action(cmd, flags))
        return true;

    //если оружие чем-то занято, то ничего не делать
    if (IsPending())
        return false;

    switch (cmd) {
    case kWPN_RELOAD: {
        if (flags & CMD_START)
            if (iAmmoElapsed < GetAmmoMagSize() || IsMisfire())
                Reload();
    }
        return true;
    case kWPN_FIREMODE_PREV: {
        if (flags & CMD_START) {
            OnPrevFireMode();
            return true;
        };
    } break;
    case kWPN_FIREMODE_NEXT: {
        if (flags & CMD_START) {
            OnNextFireMode();
            return true;
        };
    } break;
    }
    return false;
}

bool CWeaponMagazined::IsAddonCompatible(PIItem addon) const {
    const auto section = cNameSect();
    const bool scope = smart_cast<CScope*>(addon) != nullptr;
    const bool silencer = smart_cast<CSilencer*>(addon) != nullptr;
    const bool launcher = smart_cast<CGrenadeLauncher*>(addon) != nullptr;

    if (((scope && IsSilencerAttached()) || (silencer && IsScopeAttached())) &&
        READ_IF_EXISTS(pSettings, r_bool, section, "restricted_scope_and_sil", false))
        return false;

    if (((scope && IsGrenadeLauncherAttached()) || (launcher && IsScopeAttached())) &&
        READ_IF_EXISTS(pSettings, r_bool, section, "restricted_scope_and_gl", false))
        return false;

    return !((silencer && IsGrenadeLauncherAttached()) || (launcher && IsSilencerAttached())) ||
        !READ_IF_EXISTS(pSettings, r_bool, section, "restricted_gl_and_sil", false);
}

bool CWeaponMagazined::CanAttach(PIItem pIItem) {
    if (!IsAddonCompatible(pIItem))
        return false;

    CScope* pScope = smart_cast<CScope*>(pIItem);
    CSilencer* pSilencer = smart_cast<CSilencer*>(pIItem);
    CGrenadeLauncher* pGrenadeLauncher = smart_cast<CGrenadeLauncher*>(pIItem);

    if (pScope && m_eScopeStatus == ALife::eAddonAttachable &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) == 0 /*&&
				(m_scopes[cur_scope]->m_sScopeName == pIItem->object().cNameSect())*/) {
        auto it = m_scopes.begin();
        for (; it != m_scopes.end(); it++) {
            if (pSettings->r_string((*it), "scope_name") == pIItem->object().cNameSect())
                return true;
        }
        return false;
    } else if (pSilencer && m_eSilencerStatus == ALife::eAddonAttachable &&
               (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) == 0 &&
               (m_sSilencerName == pIItem->object().cNameSect()))
        return true;
    else if (pGrenadeLauncher && m_eGrenadeLauncherStatus == ALife::eAddonAttachable &&
             (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) == 0 &&
             (m_sGrenadeLauncherName == pIItem->object().cNameSect()))
        return true;
    else
        return inherited::CanAttach(pIItem);
}

bool CWeaponMagazined::CanDetach(const char* item_section_name) {
    if (m_eScopeStatus == ALife::eAddonAttachable &&
        0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope)) /* &&
           (m_scopes[cur_scope]->m_sScopeName	== item_section_name))*/
    {
        auto it = m_scopes.begin();
        for (; it != m_scopes.end(); it++) {
            if (pSettings->r_string((*it), "scope_name") == item_section_name)
                return true;
        }
        return false;
    }
    //	   return true;
    else if (m_eSilencerStatus == ALife::eAddonAttachable &&
             0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) &&
             (m_sSilencerName == item_section_name))
        return true;
    else if (m_eGrenadeLauncherStatus == ALife::eAddonAttachable &&
             0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
             (m_sGrenadeLauncherName == item_section_name))
        return true;
    else
        return inherited::CanDetach(item_section_name);
}

bool CWeaponMagazined::Attach(PIItem pIItem, bool b_send_event) {
    if (!IsAddonCompatible(pIItem))
        return false;

    bool result = false;

    CScope* pScope = smart_cast<CScope*>(pIItem);
    CSilencer* pSilencer = smart_cast<CSilencer*>(pIItem);
    CGrenadeLauncher* pGrenadeLauncher = smart_cast<CGrenadeLauncher*>(pIItem);

    if (pScope && m_eScopeStatus == ALife::eAddonAttachable &&
        (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) == 0 /*&&
	   (m_scopes[cur_scope]->m_sScopeName == pIItem->object().cNameSect())*/) {
        auto it = m_scopes.begin();
        for (; it != m_scopes.end(); it++) {
            if (pSettings->r_string((*it), "scope_name") == pIItem->object().cNameSect())
                m_cur_scope = u8(it - m_scopes.begin());
        }
        m_flagsAddOnState |= CSE_ALifeItemWeapon::eWeaponAddonScope;
        result = true;
    } else if (pSilencer && m_eSilencerStatus == ALife::eAddonAttachable &&
               (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) == 0 &&
               (m_sSilencerName == pIItem->object().cNameSect())) {
        m_flagsAddOnState |= CSE_ALifeItemWeapon::eWeaponAddonSilencer;
        result = true;
    } else if (pGrenadeLauncher && m_eGrenadeLauncherStatus == ALife::eAddonAttachable &&
               (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) == 0 &&
               (m_sGrenadeLauncherName == pIItem->object().cNameSect())) {
        m_flagsAddOnState |= CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;
        result = true;
    }

    if (result) {
        if (b_send_event && OnServer()) {
            //уничтожить подсоединенную вещь из инвентаря
            //.			pIItem->Drop					();
            pIItem->object().DestroyObject();
        };

        UpdateAddonsVisibility();
        InitAddons();

        return true;
    } else
        return inherited::Attach(pIItem, b_send_event);
}

bool CWeaponMagazined::DetachScope(const char* item_section_name, bool b_spawn_item) {
    bool detached = false;
    auto it = m_scopes.begin();
    for (; it != m_scopes.end(); it++) {
        LPCSTR iter_scope_name = pSettings->r_string((*it), "scope_name");
        if (!xr_strcmp(iter_scope_name, item_section_name)) {
            m_cur_scope = NULL;
            detached = true;
        }
    }
    return detached;
}

bool CWeaponMagazined::Detach(const char* item_section_name, bool b_spawn_item) {
    if (m_eScopeStatus == ALife::eAddonAttachable && DetachScope(item_section_name, b_spawn_item)) {
        if ((m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope) == 0) {
            Msg("ERROR: scope addon already detached.");
            return true;
        }
        m_flagsAddOnState &= ~CSE_ALifeItemWeapon::eWeaponAddonScope;

        UpdateAddonsVisibility();
        InitAddons();

        return CInventoryItemObject::Detach(item_section_name, b_spawn_item);
    } else if (m_eSilencerStatus == ALife::eAddonAttachable &&
               (m_sSilencerName == item_section_name)) {
        if ((m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonSilencer) == 0) {
            Msg("ERROR: silencer addon already detached.");
            return true;
        }
        m_flagsAddOnState &= ~CSE_ALifeItemWeapon::eWeaponAddonSilencer;

        UpdateAddonsVisibility();
        InitAddons();
        return CInventoryItemObject::Detach(item_section_name, b_spawn_item);
    } else if (m_eGrenadeLauncherStatus == ALife::eAddonAttachable &&
               (m_sGrenadeLauncherName == item_section_name)) {
        if ((m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) == 0) {
            Msg("ERROR: grenade launcher addon already detached.");
            return true;
        }
        m_flagsAddOnState &= ~CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;

        UpdateAddonsVisibility();
        InitAddons();
        return CInventoryItemObject::Detach(item_section_name, b_spawn_item);
    } else
        return inherited::Detach(item_section_name, b_spawn_item);
    ;
}
/*
void CWeaponMagazined::LoadAddons()
{
        m_zoom_params.m_fIronSightZoomFactor = READ_IF_EXISTS( pSettings, r_float, cNameSect(),
"ironsight_zoom_factor", 50.0f );

}
*/
void CWeaponMagazined::UpdateMuzzleParticles() {
    const bool silenced = IsSilencerAttached();
    if (silenced)
        CParticlesObject::Destroy(m_pFlameParticles);
    m_sFlameParticlesCurrent = silenced ? shared_str() : m_sFlameParticles;
    m_sSmokeParticlesCurrent = silenced ? shared_str(m_sSilencerSmokeParticles) : m_sSmokeParticles;
}

void CWeaponMagazined::InitAddons() {
    const float scope_fallback = m_gunslinger_zoom ? 1.f : 50.f;
    m_zoom_params.m_fScopeZoomFactor = READ_IF_EXISTS(pSettings, r_float, cNameSect(),
        "scope_zoom_factor", scope_fallback);
    m_zoom_params.m_fIronSightZoomFactor = READ_IF_EXISTS(pSettings, r_float, cNameSect(),
        "ironsight_zoom_factor", m_gunslinger_zoom ? m_zoom_params.m_fScopeZoomFactor : 50.f);
    m_zoom_params.m_bUseDynamicZoom = READ_IF_EXISTS(pSettings, r_bool, cNameSect(),
        "scope_dynamic_zoom", FALSE);
    m_zoom_params.m_sUseZoomPostprocess = 0;
    m_zoom_params.m_sUseBinocularVision = 0;
    if (IsScopeAttached()) {
        shared_str scope_tex_name;
        if (m_eScopeStatus == ALife::eAddonAttachable) {
            // m_scopes[cur_scope]->m_sScopeName = pSettings->r_string(cNameSect(), "scope_name");
            // m_scopes[cur_scope]->m_iScopeX	 = pSettings->r_s32(cNameSect(),"scope_x");
            // m_scopes[cur_scope]->m_iScopeY	 = pSettings->r_s32(cNameSect(),"scope_y");

            scope_tex_name = READ_IF_EXISTS(pSettings, r_string,
                ScopeSettingSection("scope_texture"), "scope_texture", "");
            m_zoom_params.m_fScopeZoomFactor = READ_IF_EXISTS(pSettings, r_float,
                ScopeSettingSection("scope_zoom_factor"), "scope_zoom_factor",
                m_zoom_params.m_fScopeZoomFactor);
            m_zoom_params.m_sUseZoomPostprocess = READ_IF_EXISTS(pSettings, r_string,
                ScopeSettingSection("scope_nightvision"), "scope_nightvision", 0);
            m_zoom_params.m_bUseDynamicZoom = READ_IF_EXISTS(pSettings, r_bool,
                ScopeSettingSection("scope_dynamic_zoom"), "scope_dynamic_zoom", FALSE);
            m_zoom_params.m_sUseBinocularVision = READ_IF_EXISTS(pSettings, r_string,
                ScopeSettingSection("scope_alive_detector"), "scope_alive_detector", 0);
            m_fRTZoomFactor = m_zoom_params.m_fScopeZoomFactor;
            if (m_UIScope) {
                xr_delete(m_UIScope);
            }

            if (UseScopeTexture() && scope_tex_name.size()) {
                m_UIScope = xr_new<CUIWindow>();
                createWpnScopeXML();
                CUIXmlInit::InitWindow(*pWpnScopeXml, scope_tex_name.c_str(), 0, m_UIScope);
            }
        }
    } else {
        if (m_UIScope) {
            xr_delete(m_UIScope);
        }

        if (IsZoomEnabled() && !m_gunslinger_zoom)
            m_zoom_params.m_fIronSightZoomFactor = m_zoom_params.m_fScopeZoomFactor;
    }

    if (IsScopeAttached()) {
        m_zoom_params.m_fScopeZoomFactor += m_upgrade_scope_zoom;
        if (m_upgrade_scope_zoom != 0.f)
            m_fRTZoomFactor = m_zoom_params.m_fScopeZoomFactor;
    } else if (IsZoomEnabled() && !m_gunslinger_zoom) {
        m_zoom_params.m_fIronSightZoomFactor += m_upgrade_scope_zoom;
    }
    m_zoom_params.m_fIronSightZoomFactor += m_upgrade_ironsight_zoom;

    UpdateMuzzleParticles();
    if (IsSilencerAttached()) {
        m_sSndShotCurrent = "sndSilencerShot";

        //подсветка от выстрела
        light_time = -1.f;
        StopLight();
        ApplySilencerKoeffs();
    } else {
        m_sSndShotCurrent = "sndShot";

        //подсветка от выстрела
        LoadLights(*cNameSect(), "");
        ResetSilencerKoeffs();
    }

    inherited::InitAddons();
}

void CWeaponMagazined::LoadSilencerKoeffs() {
    if (m_eSilencerStatus == ALife::eAddonAttachable) {
        LPCSTR sect = m_sSilencerName.c_str();
        m_silencer_koef.hit_power =
            READ_IF_EXISTS(pSettings, r_float, sect, "bullet_hit_power_k", 1.0f);
        m_silencer_koef.hit_impulse =
            READ_IF_EXISTS(pSettings, r_float, sect, "bullet_hit_impulse_k", 1.0f);
        m_silencer_koef.bullet_speed =
            READ_IF_EXISTS(pSettings, r_float, sect, "bullet_speed_k", 1.0f);
        m_silencer_koef.fire_dispersion =
            READ_IF_EXISTS(pSettings, r_float, sect, "fire_dispersion_base_k", 1.0f);
        m_silencer_koef.cam_dispersion =
            READ_IF_EXISTS(pSettings, r_float, sect, "cam_dispersion_k", 1.0f);
        m_silencer_koef.cam_disper_inc =
            READ_IF_EXISTS(pSettings, r_float, sect, "cam_dispersion_inc_k", 1.0f);
    }

    clamp(m_silencer_koef.hit_power, 0.0f, 1.0f);
    clamp(m_silencer_koef.hit_impulse, 0.0f, 1.0f);
    clamp(m_silencer_koef.bullet_speed, 0.0f, 1.0f);
    clamp(m_silencer_koef.fire_dispersion, 0.0f, 3.0f);
    clamp(m_silencer_koef.cam_dispersion, 0.0f, 1.0f);
    clamp(m_silencer_koef.cam_disper_inc, 0.0f, 1.0f);
}

void CWeaponMagazined::ApplySilencerKoeffs() { cur_silencer_koef = m_silencer_koef; }

void CWeaponMagazined::ResetSilencerKoeffs() { cur_silencer_koef.Reset(); }

void CWeaponMagazined::PlayAnimShow() {
    VERIFY(GetState() == eShowing);
    const LPCSTR motion = StateMotion("anm_show", "anm_show_empty", "anm_show_jammed");
    PlayHUDMotion(MaskedHudMotion(motion, "anm_show"), FALSE, this, GetState());
}

void CWeaponMagazined::PlayAnimHide() {
    VERIFY(GetState() == eHiding);
    const LPCSTR motion = StateMotion("anm_hide", "anm_hide_empty", "anm_hide_jammed");
    PlayHUDMotion(MaskedHudMotion(motion, "anm_hide"), TRUE, this, GetState());
}

void CWeaponMagazined::PlayAnimReload() {
    VERIFY(GetState() == eReload);
    if (auto* detector = ReloadDetector()) {
        const shared_str motion = DetectorReloadMotion(detector);
        if (motion.size()) {
            detector->PlayWeaponReload(motion.c_str());
            PlayMagazineReloadMotion(motion, TRUE);
            return;
        }

        // The weapon may have a paired alias while this detector lacks its companion clip.
        const shared_str paired = DetectorReloadMotion(nullptr);
        if (paired.size()) {
            string256 key;
            xr_sprintf(key, "immediate_unhide_%s", paired.c_str());
            m_restore_detector_after_reload = READ_IF_EXISTS(pSettings, r_bool, HudSection(), key, false);
        }
    }
    const shared_str ammo_change = AmmoChangeReloadMotion("");
    PlayMagazineReloadMotion(ammo_change.size() ? ammo_change : MaskedHudMotion(ReloadMotion(), "anm_reload"), TRUE);
}

LPCSTR CWeaponMagazined::StateMotion(LPCSTR normal, LPCSTR empty, LPCSTR jammed) const {
    LPCSTR fallback = iAmmoElapsed == 0 ? OptionalHudMotion(empty, normal) : normal;
    return IsMisfire() ? OptionalHudMotion(jammed, fallback) : fallback;
}

void CWeaponMagazined::PlayAnimAim() {
    const LPCSTR motion = StateMotion("anm_idle_aim", "anm_idle_aim_empty", "anm_idle_aim_jammed");
    PlayHUDMotion(MaskedHudMotion(motion, "anm_idle_aim"), TRUE, NULL, GetState());
}

void CWeaponMagazined::PlayAnimIdleMoving() {
    const LPCSTR motion = StateMotion("anm_idle_moving", "anm_idle_moving_empty", "anm_idle_moving_jammed");
    PlayHUDMotion(MaskedHudMotion(motion, "anm_idle_moving"), TRUE, NULL, GetState());
}

void CWeaponMagazined::PlayAnimIdleSprint() {
    const LPCSTR motion = StateMotion("anm_idle_sprint", "anm_idle_sprint_empty", "anm_idle_sprint_jammed");
    PlayHUDMotion(MaskedHudMotion(motion, "anm_idle_sprint"), TRUE, NULL, GetState());
}

void CWeaponMagazined::PlayAnimBore() {
    const LPCSTR motion = StateMotion("anm_bore", "anm_bore_empty", "anm_bore_jammed");
    PlayHUDMotion(MaskedHudMotion(motion, "anm_bore"), TRUE, this, GetState());
}

shared_str CWeaponMagazined::MaskedHudMotion(LPCSTR motion, LPCSTR prefix) const {
    if (!motion || std::strncmp(motion, prefix, std::strlen(prefix)) != 0)
        return shared_str(motion);

    string64 key;
    if (GetQueueSize() < 0)
        xr_strcpy(key, "mask_firemode_a");
    else
        xr_sprintf(key, "mask_firemode_%d", GetQueueSize());
    const LPCSTR mask = READ_IF_EXISTS(pSettings, r_string, HudSection(), key, nullptr);
    if (!mask || !mask[0])
        return shared_str(motion);

    string256 candidate;
    xr_sprintf(candidate, "%s%s%s", prefix, mask, motion + std::strlen(prefix));
    return pSettings->line_exist(HudSection(), candidate) ? shared_str(candidate) : shared_str(motion);
}

shared_str CWeaponMagazined::HudStateVariant(LPCSTR base, LPCSTR fallback) const {
    return MaskedHudMotion(fallback, base);
}

shared_str CWeaponMagazined::WeaponActionMotion(LPCSTR base) const {
    const shared_str fallback = CWeapon::WeaponActionMotion(base);
    return IsGrenadeLauncherAttached() ? HudStateVariant(base, fallback.c_str()) : fallback;
}

bool CWeaponMagazined::IsRecoveringFromShot() const {
    return GetState() == eFire && GetNextState() == eFire && !IsPending() &&
           m_iShotNum > 0 && RechargeProgress() < 1.f;
}

bool CWeaponMagazined::CanPlayHipIdleDuringRecharge() {
    return !IsZoomed() && GetHUDmode() && IsRecoveringFromShot();
}

void CWeaponMagazined::PlayAimTransition(bool entering) {
    const bool during_recharge = !entering && CanPlayHipIdleDuringRecharge();
    if (!during_recharge &&
        (GetState() != eIdle || GetNextState() != eIdle || IsPending() || !GetHUDmode()))
        return;

    const LPCSTR base = entering ? "anm_idle_aim_start" : "anm_idle_aim_end";
    const LPCSTR fallback = entering
        ? StateMotion(base, "anm_idle_aim_start_empty", "anm_idle_aim_start_jammed")
        : StateMotion(base, "anm_idle_aim_end_empty", "anm_idle_aim_end_jammed");
    const shared_str motion = HudStateVariant(base, IsGrenadeLauncherAttached() ? nullptr : fallback);
    if (!HasWeaponActionMotion(motion)) {
        if (during_recharge)
            PlayAnimIdle();
        return;
    }

    if (!PlayTimedHudTransition(motion)) {
        PlayAnimIdle();
        return;
    }

    if (pSettings->line_exist(cNameSect(), entering ? "snd_aim_start" : "snd_aim_end"))
        PlaySound(entering ? "sndAimStart" : "sndAimEnd", get_LastFP());
}

shared_str CWeaponMagazined::GunslingerMovementIdle(u32 movement) const {
    if (movement & (mcSprint | mcClimb | mcJump | mcFall))
        return {};

    string128 base;
    if (IsZoomed()) {
        if (!(movement & mcAnyMove) ||
            !READ_IF_EXISTS(pSettings, r_bool, HudSection(), "enable_directions_anm_idle_aim", false))
            return {};

        const char* longitudinal = (movement & mcFwd) ? "_forward" : (movement & mcBack) ? "_back" : "";
        const char* lateral = (movement & mcLStrafe) ? "_left" : (movement & mcRStrafe) ? "_right" : "";
        xr_sprintf(base, "anm_idle_aim_moving%s%s", longitudinal, lateral);
    } else {
        const bool crouching = (movement & mcCrouch) != 0;
        const bool slow = (movement & mcAccel) != 0;
        if (!crouching && !slow)
            return {};
        xr_sprintf(base, "anm_idle%s%s%s", (movement & mcAnyMove) ? "_moving" : "",
                   crouching ? "_crouch" : "", slow ? "_slow" : "");
    }

    if (IsGrenadeLauncherAttached())
        return HudStateVariant(base, nullptr);

    string256 variant;
    if (IsMisfire() || iAmmoElapsed == 0) {
        xr_sprintf(variant, "%s%s", base, IsMisfire() ? "_jammed" : "_empty");
        // A normal variant may put the slide in the wrong pose.
        return HudStateVariant(base, pSettings->line_exist(HudSection(), variant) ? variant : nullptr);
    }
    return HudStateVariant(base, pSettings->line_exist(HudSection(), base) ? base : nullptr);
}

namespace {
bool IsSprintTransitionMotion(LPCSTR motion) {
    return motion &&
        (std::strncmp(motion, "anm_idle_sprint_start", sizeof("anm_idle_sprint_start") - 1) == 0 ||
         std::strncmp(motion, "anm_idle_sprint_end", sizeof("anm_idle_sprint_end") - 1) == 0);
}
}

shared_str CWeaponMagazined::SprintTransitionMotion(bool entering) const {
    const LPCSTR base = entering ? "anm_idle_sprint_start" : "anm_idle_sprint_end";
    const LPCSTR fallback = entering
        ? StateMotion(base, "anm_idle_sprint_start_empty", "anm_idle_sprint_start_jammed")
        : StateMotion(base, "anm_idle_sprint_end_empty", "anm_idle_sprint_end_jammed");
    return HudStateVariant(base, IsGrenadeLauncherAttached() ? nullptr : fallback);
}

bool CWeaponMagazined::TryPlaySprintTransition(u32 movement) {
    if (!((movement ^ m_previous_hud_movement) & mcSprint) ||
        IsZoomed() || !MovingAnimAllowedNow())
        return false;

    // Consume the transition only when the idle animation can accept it.
    m_previous_hud_movement = (m_previous_hud_movement & ~mcSprint) | (movement & mcSprint);
    const bool entering = (movement & mcSprint) != 0;
    const shared_str motion = SprintTransitionMotion(entering);
    if (HasWeaponActionMotion(motion) && PlayTimedHudTransition(motion)) {
        const auto section = cNameSect();
        const LPCSTR disable_sound = entering ? "disable_sprint_start_snd" : "disable_sprint_end_snd";
        if (!READ_IF_EXISTS(pSettings, r_bool, section, disable_sound, false) &&
            pSettings->line_exist(section, entering ? "snd_sprint_start" : "snd_sprint_end"))
            PlaySound(entering ? "sndSprintStart" : "sndSprintEnd", get_LastFP());
        return true;
    }
    if (IsSprintTransitionMotion(m_current_motion.c_str())) {
        m_timed_hud_motion = nullptr;
        StopCurrentAnimWithoutCallback();
    }
    return false;
}

void CWeaponMagazined::UpdateGunslingerMovementIdle() {
    const auto* actor = smart_cast<CActor*>(H_Parent());
    if (!actor || !GetHUDmode()) {
        m_previous_hud_movement = 0;
        return;
    }

    const u32 movement = actor->MovingState() &
        (mcAnyMove | mcSprint | mcCrouch | mcAccel | mcClimb | mcJump | mcFall);
    const u32 changed = movement ^ m_previous_hud_movement;
    if (!changed || GetState() != eIdle || GetNextState() != eIdle || IsPending())
        return;

    const bool sprint_changed = (changed & mcSprint) && !IsZoomed() && MovingAnimAllowedNow();
    const bool sprint_transition = IsSprintTransitionMotion(m_current_motion.c_str());
    if ((m_bStopAtEndAnimIsRunning || IsHudTransitionLocked()) &&
        !(sprint_changed && sprint_transition))
        return;

    const bool transition_started = TryPlaySprintTransition(movement);
    m_previous_hud_movement = movement;
    if (!transition_started)
        PlayAnimIdle();
}

bool CWeaponMagazined::IsAimTransitionPlaying() const {
    LPCSTR motion = m_current_motion.c_str();
    LPCSTR transition = IsZoomed() ? "anm_idle_aim_start" : "anm_idle_aim_end";
    return m_bStopAtEndAnimIsRunning && motion &&
        std::strncmp(motion, transition, std::strlen(transition)) == 0;
}

void CWeaponMagazined::PlayAnimIdle() {
    if ((GetState() != eIdle && !CanPlayHipIdleDuringRecharge()) ||
        IsAimTransitionPlaying() || IsHudTransitionLocked())
        return;

    if (m_gunslinger_movement_idles && GetHUDmode() &&
        GetState() == eIdle && GetNextState() == eIdle && !IsPending()) {
        if (m_bStopAtEndAnimIsRunning && IsSprintTransitionMotion(m_current_motion.c_str()))
            return;
        if (const auto* actor = smart_cast<CActor*>(H_Parent())) {
            if (TryPlaySprintTransition(actor->MovingState()))
                return;
        }
    }

    if (m_gunslinger_movement_idles && GetHUDmode() && !IsGrenadeLauncherAttached() &&
        MovingAnimAllowedNow()) {
        if (const auto* actor = smart_cast<CActor*>(H_Parent())) {
            const shared_str movement_motion = GunslingerMovementIdle(actor->MovingState());
            if (movement_motion.c_str()) {
                if (!m_current_motion_def || m_current_motion != movement_motion)
                    PlayHUDMotion(movement_motion, TRUE, this, eIdle);
                return;
            }
        }
    }

    if (IsZoomed()) {
        PlayAnimAim();
    } else {
        const LPCSTR normal = StateMotion("anm_idle", "anm_idle_empty", "anm_idle_jammed");
        const shared_str motion = MaskedHudMotion(normal, "anm_idle");
        if (!TryPlayAnimIdle())
            PlayHUDMotion(motion, TRUE, NULL, GetState());
    }
}

LPCSTR CWeaponMagazined::ShootMotion(LPCSTR fallback) const {
    // OnShot selects the motion before FireTrace consumes the cartridge.
    const bool last_shot = iAmmoElapsed == 1;
    const bool aimed = IsZoomed() && !IsRotatingToZoom();
    const bool silenced = IsSilencerAttached();

    if (silenced)
        fallback = OptionalHudMotion("anm_shoot_sil", fallback);
    if (aimed) {
        fallback = OptionalHudMotion("anm_shoot_aim", fallback);
        if (silenced)
            fallback = OptionalHudMotion("anm_shoot_aim_sil", fallback);
    }
    if (last_shot) {
        fallback = OptionalHudMotion("anm_shoot_last", fallback);
        if (silenced)
            fallback = OptionalHudMotion("anm_shoot_last_sil", fallback);
        if (aimed) {
            fallback = OptionalHudMotion("anm_shoot_aim_last", fallback);
            if (silenced)
                fallback = OptionalHudMotion("anm_shoot_aim_last_sil", fallback);
        }
    }
    if (IsMisfire()) {
        fallback = OptionalHudMotion("anm_shoot_jammed", fallback);
        if (silenced)
            fallback = OptionalHudMotion("anm_shoot_jammed_sil", fallback);
        if (aimed) {
            fallback = OptionalHudMotion("anm_shoot_aim_jammed", fallback);
            if (silenced)
                fallback = OptionalHudMotion("anm_shoot_aim_jammed_sil", fallback);
        }
    }
    return fallback;
}

BOOL CWeaponMagazined::MixShootMotion() const {
    const LPCSTR motion = m_current_motion.c_str();
    if (!motion)
        return FALSE;
    if (std::strncmp(motion, "anm_idle", sizeof("anm_idle") - 1) == 0)
        return READ_IF_EXISTS(pSettings, r_bool, HudSection(), "mix_shoot_after_idle", false);
    if (std::strncmp(motion, "anm_reload", sizeof("anm_reload") - 1) == 0)
        return READ_IF_EXISTS(pSettings, r_bool, HudSection(), "mix_shoot_after_reload", false);
    return GetQueueSize() < 0 && m_iShotNum > 1 &&
        std::strncmp(motion, "anm_shoot", sizeof("anm_shoot") - 1) == 0 &&
        READ_IF_EXISTS(pSettings, r_bool, HudSection(), "mix_shoot_after_shoot_in_queue", false);
}

void CWeaponMagazined::PlayFireMotion(const shared_str& motion) {
    if (!IsMisfire() && READ_IF_EXISTS(pSettings, r_bool, HudSection(), "cyclic_shoot_animations", false)) {
        const bool start = READ_IF_EXISTS(
            pSettings, r_bool, HudSection(), "cyclic_shoot_start_animation", false);
        if (start && m_iShotNum == 1) {
            LPCSTR entry = "anm_shoot_start";
            if (IsZoomed() && !IsRotatingToZoom())
                entry = OptionalHudMotion("anm_shoot_start_aim", entry);
            if (HasWeaponActionMotion(entry)) {
                PlayHUDMotion(entry, MixShootMotion(), this, eFire);
                return;
            }
        }

        const LPCSTR current = m_current_motion.c_str();
        const bool in_start = current && m_bStopAtEndAnimIsRunning &&
            std::strncmp(current, "anm_shoot_start", sizeof("anm_shoot_start") - 1) == 0;
        if (m_iShotNum > 1 && (in_start || m_current_motion == motion))
            return;
    }
    PlayHUDMotion(motion, MixShootMotion(), this, GetState());
}

void CWeaponMagazined::PlayAnimShoot() {
    VERIFY(GetState() == eFire);
    const LPCSTR motion = ShootMotion(OptionalHudMotion("anm_shots", "anm_shoot"));
    const LPCSTR prefix = std::strncmp(motion, "anm_shoot_aim", sizeof("anm_shoot_aim") - 1) == 0
        ? "anm_shoot_aim" : "anm_shoot";
    PlayFireMotion(MaskedHudMotion(motion, prefix));
}

void CWeaponMagazined::OnZoomIn() {
    if (!CanAimInGrenadeMode())
        return;

    inherited::OnZoomIn();

    if (GetState() == eIdle)
        PlayAnimIdle();

    CActor* pActor = smart_cast<CActor*>(H_Parent());
    if (pActor) {
        CEffectorZoomInertion* S =
            smart_cast<CEffectorZoomInertion*>(pActor->Cameras().GetCamEffector(eCEZoom));
        if (!S) {
            S = (CEffectorZoomInertion*)pActor->Cameras().AddCamEffector(
                xr_new<CEffectorZoomInertion>());
            S->Init(this);
        };
        S->SetRndSeed(pActor->GetZoomRndSeed());
        R_ASSERT(S);
    }
}
void CWeaponMagazined::OnZoomOut() {
    m_deferred_aim_exit = false;
    if (!IsZoomed())
        return;

    inherited::OnZoomOut();

    if (GetState() == eIdle)
        PlayAnimIdle();

    CActor* pActor = smart_cast<CActor*>(H_Parent());

    if (pActor)
        pActor->Cameras().RemoveCamEffector(eCEZoom);
}

//переключение режимов стрельбы одиночными и очередями
bool CWeaponMagazined::SwitchMode() {
    if (eIdle != GetState() || IsPending())
        return false;

    SetQueueSize(SingleShotMode() ? WEAPON_ININITE_QUEUE : 1);

    PlaySound("sndEmptyClick", get_LastFP());

    return true;
}

void CWeaponMagazined::OnNextFireMode() { ChangeFireMode(1); }

void CWeaponMagazined::OnPrevFireMode() { ChangeFireMode(-1); }

void CWeaponMagazined::ChangeFireMode(int step) {
    if (!m_bHasDifferentFireModes || m_aFireModes.size() < 2 || GetState() != eIdle ||
        GetNextState() != eIdle || IsPending())
        return;

    const int count = static_cast<int>(m_aFireModes.size());
    const int next = (m_iCurFireMode + step + count) % count;
    const int current_mode = GetQueueSize();
    const int next_mode = m_aFireModes[next];

    shared_str motion;
    if (current_mode != next_mode && IsGameTypeSingle() && GetHUDmode() &&
        READ_IF_EXISTS(pSettings, r_bool, HudSection().c_str(), "use_firemode_change_anim", false)) {
        string32 from, to;
        if (current_mode < 0)
            xr_strcpy(from, "a");
        else
            xr_sprintf(from, "%d", current_mode);
        if (next_mode < 0)
            xr_strcpy(to, "a");
        else
            xr_sprintf(to, "%d", next_mode);
        string128 base;
        xr_sprintf(base, "anm_changefiremode_from_%s_to_%s", from, to);
        motion = WeaponActionMotion(base);
    }

    m_iCurFireMode = next;
    SetQueueSize(next_mode);
    UpdateWorldAnimation(eIdle);
    if (HasWeaponActionMotion(motion)) {
        m_fire_mode_motion = motion;
        SetPending(TRUE);
        SwitchState(eFireModeSwitch);
    } else if (GetHUDmode()) {
        PlayAnimIdle();
    }
}

void CWeaponMagazined::OnH_A_Chield() {
    if (m_bHasDifferentFireModes) {
        CActor* actor = smart_cast<CActor*>(H_Parent());
        if (!actor)
            SetQueueSize(-1);
        else
            SetQueueSize(GetCurrentFireMode());
    };
    inherited::OnH_A_Chield();
};

void CWeaponMagazined::SetQueueSize(int size) {
    if (m_iQueueSize == size)
        return;

    m_iQueueSize = size;
    UpdateWorldFireModeBones();
}

float CWeaponMagazined::GetWeaponDeterioration() {
    // modified by Peacemaker [17.10.08]
    //	if (!m_bHasDifferentFireModes || m_iPrefferedFireMode == -1 || u32(GetCurrentFireMode()) <=
    //u32(m_iPrefferedFireMode)) 		return inherited::GetWeaponDeterioration();
    //	return m_iShotNum*conditionDecreasePerShot;
    return (m_iShotNum == 1) ? conditionDecreasePerShot : conditionDecreasePerQueueShot;
};

void CWeaponMagazined::save(NET_Packet& output_packet) {
    inherited::save(output_packet);
    save_data(m_iQueueSize, output_packet);
    save_data(m_iShotNum, output_packet);
    save_data(m_iCurFireMode, output_packet);
}

void CWeaponMagazined::load(IReader& input_packet) {
    inherited::load(input_packet);
    int queue_size;
    load_data(queue_size, input_packet);
    load_data(m_iShotNum, input_packet);
    load_data(m_iCurFireMode, input_packet);
    if (!m_aFireModes.empty() &&
        (m_iCurFireMode < 0 || static_cast<size_t>(m_iCurFireMode) >= m_aFireModes.size())) {
        m_iCurFireMode = static_cast<int>(m_aFireModes.size()) - 1;
        queue_size = GetCurrentFireMode();
    }
    SetQueueSize(queue_size);
}

void CWeaponMagazined::net_Export(NET_Packet& P) {
    inherited::net_Export(P);

    P.w_u8(u8(m_iCurFireMode & 0x00ff));
}

void CWeaponMagazined::net_Import(NET_Packet& P) {
    inherited::net_Import(P);

    m_iCurFireMode = P.r_u8();
    SetQueueSize(GetCurrentFireMode());
}

#include "string_table.h"
bool CWeaponMagazined::GetBriefInfo(II_BriefInfo& info) {
    VERIFY(m_pInventory);
    string32 int_str;

    int ae = GetAmmoElapsed();
    xr_sprintf(int_str, "%d", ae);
    info.cur_ammo = int_str;

    if (HasFireModes()) {
        if (m_iQueueSize == WEAPON_ININITE_QUEUE) {
            info.fire_mode = "A";
        } else {
            xr_sprintf(int_str, "%d", m_iQueueSize);
            info.fire_mode = int_str;
        }
    } else
        info.fire_mode = "";

    if (m_pInventory->ModifyFrame() <= m_BriefInfo_CalcFrame) {
        return false;
    }
    GetSuitableAmmoTotal(); // update m_BriefInfo_CalcFrame
    info.grenade = "";

    u32 at_size = m_ammoTypes.size();
    if (unlimited_ammo() || at_size == 0) {
        info.fmj_ammo._set("--");
        info.ap_ammo._set("--");
    } else {
        // GetSuitableAmmoTotal(); //mp = all type

        xr_sprintf(int_str, "%d", GetAmmoCount(0)); // !!!!!!!!!!! == 0 temp
        if (m_ammoType == 0)
            info.fmj_ammo = int_str;
        else
            info.ap_ammo = int_str;

        if (at_size == 2) {
            xr_sprintf(int_str, "%d", GetAmmoCount(1));
            if (m_ammoType == 0)
                info.ap_ammo = int_str;
            else
                info.fmj_ammo = int_str;
        } else {
            info.ap_ammo = "";
        }
    }

    if (ae != 0 && m_magazine.size() != 0) {
        LPCSTR ammo_type = m_ammoTypes[m_magazine.back().m_LocalAmmoType].c_str();
        info.name = CStringTable().translate(pSettings->r_string(ammo_type, "inv_name_short"));
        info.icon = ammo_type;
    } else {
        LPCSTR ammo_type = m_ammoTypes[m_ammoType].c_str();
        info.name = CStringTable().translate(pSettings->r_string(ammo_type, "inv_name_short"));
        info.icon = ammo_type;
    }
    return true;
}

bool CWeaponMagazined::install_upgrade_impl(LPCSTR section, bool test) {
    bool result = inherited::install_upgrade_impl(section, test);

    const auto& upgrade = pSettings->r_section(section);
    for (const auto& line : upgrade.Data) {
        const LPCSTR key = line.first.c_str();
        constexpr char prefix[] = "ammo_mag_size_for_type_";
        if (std::strncmp(key, prefix, sizeof(prefix) - 1) != 0)
            continue;
        result = true;
        if (!test)
            m_ammo_capacity_upgrades.emplace_back(section);
        break;
    }

    LPCSTR str;
    result |= process_if_exists(section, "recharge_time", &CInifile::r_float, m_recharge_time, test);
    result |= process_if_exists_set(section, "max_queue_size", &CInifile::r_s32, m_max_queue_size, test);
    result |= process_if_exists_set(section, "autoaim_time", &CInifile::r_float, m_autoaim_time, test);
    result |= process_if_exists_set(section, "autoaim_modes", &CInifile::r_string_wb, m_autoaim_modes, test);
    result |= process_if_exists_set(section, "autoaim_only_alive", &CInifile::r_bool, m_autoaim_only_alive, test);
    result |= process_if_exists_set(section, "autoaim_ignore_dead", &CInifile::r_bool, m_autoaim_ignore_dead, test);
    result |= process_if_exists_set(section, "autoaim_shot_cancellation", &CInifile::r_bool, m_autoaim_cancel, test);
    result |= process_if_exists_set(section, "autoaim_shot_after_key_released", &CInifile::r_bool, m_autoaim_after_release, test);
    // fire_modes = 1, 2, -1
    bool result2 = process_if_exists_set(section, "fire_modes", &CInifile::r_string, str, test);
    if (result2 && !test) {
        const int previous_mode = GetQueueSize();
        const bool had_fire_modes = !m_aFireModes.empty();
        int ModesCount = _GetItemCount(str);
        m_aFireModes.clear();
        for (int i = 0; i < ModesCount; ++i) {
            string16 sItem;
            _GetItem(str, i, sItem);
            m_aFireModes.push_back((s8)atoi(sItem));
        }
        if (m_aFireModes.empty())
            m_aFireModes.push_back(1);
        m_bHasDifferentFireModes = true;
        const auto previous = std::find(m_aFireModes.begin(), m_aFireModes.end(), previous_mode);
        m_iCurFireMode = had_fire_modes && previous != m_aFireModes.end()
            ? static_cast<int>(previous - m_aFireModes.begin())
            : static_cast<int>(m_aFireModes.size()) - 1;
        SetQueueSize(!H_Parent() || smart_cast<CActor*>(H_Parent()) ? GetCurrentFireMode() : -1);
    }
    result |= result2;

    result |= process_if_exists_set(section, "base_dispersioned_bullets_count", &CInifile::r_s32,
                                    m_iBaseDispersionedBulletsCount, test);
    result |= process_if_exists_set(section, "base_dispersioned_bullets_speed", &CInifile::r_float,
                                    m_fBaseDispersionedBulletsSpeed, test);

    // sounds (name of the sound, volume (0.0 - 1.0), delay (sec))
    result2 = process_if_exists_set(section, "snd_draw", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_draw", "sndShow", false, m_eSoundShow);
    }
    result |= result2;

    result2 = process_if_exists_set(section, "snd_holster", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_holster", "sndHide", false, m_eSoundHide);
    }
    result |= result2;

    result2 = process_if_exists_set(section, "snd_shoot", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_shoot", "sndShot", false, m_eSoundShot);
    }
    result |= result2;

    result2 = process_if_exists_set(section, "snd_empty", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_empty", "sndEmptyClick", false, m_eSoundEmptyClick);
    }
    result |= result2;

    result2 = process_if_exists_set(section, "snd_reload", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_reload", "sndReload", true, m_eSoundReload);
    }
    result |= result2;

    // snd_shoot1     = weapons\ak74u_shot_1 ??
    // snd_shoot2     = weapons\ak74u_shot_2 ??
    // snd_shoot3     = weapons\ak74u_shot_3 ??

    if (m_eSilencerStatus == ALife::eAddonAttachable ||
        m_eSilencerStatus == ALife::eAddonPermanent) {
        result |= process_if_exists_set(section, "silencer_smoke_particles", &CInifile::r_string,
                                        m_sSilencerSmokeParticles, test);

        result2 =
            process_if_exists_set(section, "snd_silncer_shot", &CInifile::r_string, str, test);
        if (result2 && !test) {
            m_sounds.ReloadSound(section, "snd_silncer_shot", "sndSilencerShot", false, m_eSoundShot);
        }
        result |= result2;
    }

    if (!test) {
        UpdateMuzzleParticles();
        m_sSndShotCurrent = IsSilencerAttached() ? "sndSilencerShot" : "sndShot";
    }

    bool zoom_changed = process_if_exists(section, "ironsight_zoom_factor", &CInifile::r_float,
                                          m_upgrade_ironsight_zoom, test);
    zoom_changed |= process_if_exists(section, "scope_zoom_factor", &CInifile::r_float,
                                      m_upgrade_scope_zoom, test);
    if (zoom_changed && !test)
        InitAddons();
    result |= zoom_changed;

    return result;
}
//текущая дисперсия (в радианах) оружия с учетом используемого патрона и недисперсионных пуль
float CWeaponMagazined::GetFireDispersion(float cartridge_k, bool for_crosshair) {
    float fire_disp = GetBaseDispersion(cartridge_k);
    if (for_crosshair || !m_iBaseDispersionedBulletsCount || !m_iShotNum ||
        m_iShotNum > m_iBaseDispersionedBulletsCount) {
        fire_disp = inherited::GetFireDispersion(cartridge_k);
    }
    return fire_disp;
}
void CWeaponMagazined::FireBullet(const Fvector& pos, const Fvector& shot_dir, float fire_disp,
                                  const CCartridge& cartridge, u16 parent_id, u16 weapon_id,
                                  bool send_hit) {
    if (H_Parent() && m_iBaseDispersionedBulletsCount) {
        if (m_iShotNum <= 1) {
            m_fOldBulletSpeed = GetBulletSpeed();
            SetBulletSpeed(m_fBaseDispersionedBulletsSpeed);
        } else if (m_iShotNum > m_iBaseDispersionedBulletsCount) {
            SetBulletSpeed(m_fOldBulletSpeed);
        }
    }
    inherited::FireBullet(pos, shot_dir, fire_disp, cartridge, parent_id, weapon_id, send_hit);
}
