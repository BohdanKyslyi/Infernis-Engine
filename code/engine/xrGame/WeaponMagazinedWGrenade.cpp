#include "stdafx.h"

#include <cstring>
#include "weaponmagazinedwgrenade.h"
#include "entity.h"
#include "ParticlesObject.h"
#include "GrenadeLauncher.h"
#include "ai/monsters/controller/controller.h"
#include "xrserver_objects_alife_items.h"
#include "ExplosiveRocket.h"
#include "Actor.h"
#include "xr_level_controller.h"
#include "level.h"
#include "object_broker.h"
#include "game_base_space.h"
#include "../xrphysics/MathUtils.h"
#include "player_hud.h"
#include "xrRender/Kinematics.h"

#ifdef DEBUG
#include "phdebug.h"
#endif

CWeaponMagazinedWGrenade::CWeaponMagazinedWGrenade(ESoundTypes eSoundType)
    : CWeaponMagazined(eSoundType) {
    m_ammoType2 = 0;
    m_bGrenadeMode = false;
}

CWeaponMagazinedWGrenade::~CWeaponMagazinedWGrenade() {}

void CWeaponMagazinedWGrenade::Load(LPCSTR section) {
    inherited::Load(section);
    CRocketLauncher::Load(section);

    //// Sounds
    m_sounds.LoadSound(section, "snd_shoot_grenade", "sndShotG", false, m_eSoundShot);
    const LPCSTR reload_sound = pSettings->line_exist(section, "snd_load_grenade")
        ? "snd_load_grenade" : "snd_reload_grenade";
    m_sounds.LoadSound(section, reload_sound, "sndReloadG", true, m_eSoundReload);
    if (pSettings->line_exist(section, "snd_change_grenade"))
        m_sounds.LoadSound(section, "snd_change_grenade", "sndChangeGrenade", true, m_eSoundReload);
    const LPCSTR switch_sound = READ_IF_EXISTS(pSettings, r_string, section, "snd_switch", nullptr);
    m_has_switch_sound = switch_sound && xr_strcmp(switch_sound, "$silent") != 0;
    if (m_has_switch_sound)
        m_sounds.LoadSound(section, "snd_switch", "sndSwitch", true, m_eSoundReload);

    // GUNSLINGER stores launcher switch sounds on the HUD animation aliases.
    const LPCSTR hud_section = HudSection().c_str();
    if (pSettings->section_exist(hud_section)) {
        LPCSTR key, sound;
        for (u32 i = 0; pSettings->r_line(hud_section, i, &key, &sound); ++i) {
            if (std::strncmp(key, "snd_anm_switch", sizeof("snd_anm_switch") - 1) == 0 &&
                pSettings->line_exist(hud_section, key + sizeof("snd_") - 1) &&
                sound && sound[0] && xr_strcmp(sound, "$silent") != 0)
                m_sounds.LoadSound(hud_section, key, key, true, m_eSoundReload);
        }
    }

    m_sFlameParticles2 = pSettings->r_string(section, "grenade_flame_particles");

    if (m_eGrenadeLauncherStatus == ALife::eAddonPermanent) {
        CRocketLauncher::m_fLaunchSpeed = pSettings->r_float(section, "grenade_vel");
    }

    // load ammo classes SECOND (grenade_class)
    m_ammoTypes2.clear();
    LPCSTR S = pSettings->r_string(section, "grenade_class");
    if (S && S[0]) {
        string128 _ammoItem;
        int count = _GetItemCount(S);
        for (int it = 0; it < count; ++it) {
            _GetItem(S, it, _ammoItem);
            m_ammoTypes2.push_back(_ammoItem);
        }
    }

    iMagazineSize2 = iMagazineSize;
}

void CWeaponMagazinedWGrenade::net_Destroy() { inherited::net_Destroy(); }

BOOL CWeaponMagazinedWGrenade::net_Spawn(CSE_Abstract* DC) {
    CSE_ALifeItemWeapon* const weapon = smart_cast<CSE_ALifeItemWeapon*>(DC);
    R_ASSERT(weapon);
    if (IsGameTypeSingle()) {
        inherited::net_Spawn_install_upgrades(weapon->m_upgrades);
    }

    BOOL l_res = inherited::net_Spawn(DC);

    SetPending(FALSE);

    if (!m_bGrenadeMode && !m_ammoTypes2.empty()) {
        const auto& grenades = weapon->a_elapsed_grenades;
        const bool server_has_grenade = grenades.grenades_count &&
            grenades.grenades_type < m_ammoTypes2.size();
        if (server_has_grenade)
            m_ammoType2 = grenades.grenades_type;

        m_DefaultCartridge2.Load(m_ammoTypes2[m_ammoType2].c_str(), m_ammoType2);
        if (server_has_grenade && IsGrenadeLauncherAttached())
            m_magazine2.assign(1, m_DefaultCartridge2);
    }
    iAmmoElapsed2 = static_cast<u8>(m_magazine2.size());

    const auto& grenades = m_bGrenadeMode ? m_magazine : m_magazine2;
    if (IsGrenadeLauncherAttached() && !grenades.empty() && !getRocketCount())
        CRocketLauncher::SpawnRocket(pSettings->r_string(grenades.back().m_ammoSect,
            "fake_grenade_name"), this);
    UpdateGrenadeVisibility(false);
    return l_res;
}

void CWeaponMagazinedWGrenade::switch2_Reload() {
    VERIFY(GetState() == eReload);
    if (!m_bGrenadeMode) {
        inherited::switch2_Reload();
        return;
    }

    const bool changing = iAmmoElapsed > 0 && IsReloadAmmoChange();
    PlaySound(changing && pSettings->line_exist(cNameSect(), "snd_change_grenade")
        ? "sndChangeGrenade" : "sndReloadG", get_LastFP2());
    SetPending(TRUE);
    const shared_str motion = LauncherReloadMotion();
    if (!motion.c_str() || !PlayMagazineReloadMotion(motion, FALSE))
        OnAnimationEnd(eReload);
}

void CWeaponMagazinedWGrenade::OnShot() {
    if (!m_bGrenadeMode) {
        inherited::OnShot();
        return;
    }

    PlaySound("sndShotG", get_LastFP2());
    AddShotEffector();
    StartFlameParticles2();
    PlayAnimShoot();
}

bool CWeaponMagazinedWGrenade::SwitchMode() {
    bool bUsefulStateToSwitch = ((eIdle == GetState()) || (eHidden == GetState()) ||
                                 (eMisfire == GetState()) || (eMagEmpty == GetState())) &&
                                (!IsPending());

    if (!bUsefulStateToSwitch)
        return false;

    if (!IsGrenadeLauncherAttached() || (m_bGrenadeMode ? m_ammoTypes.empty() : m_ammoTypes2.empty()))
        return false;

    OnZoomOut();

    SetPending(TRUE);

    PerformSwitchGL();
    m_set_next_ammoType_on_reload = undefined_ammo_type;

    PlayAnimModeSwitch();

    m_BriefInfo_CalcFrame = 0;

    return true;
}

void CWeaponMagazinedWGrenade::PerformSwitchGL() {
    m_bGrenadeMode = !m_bGrenadeMode;

    iMagazineSize = m_bGrenadeMode ? 1 : iMagazineSize2;

    m_ammoTypes.swap(m_ammoTypes2);

    swap(m_ammoType, m_ammoType2);
    swap(m_DefaultCartridge, m_DefaultCartridge2);

    m_magazine.swap(m_magazine2);
    iAmmoElapsed = static_cast<int>(m_magazine.size());
    iAmmoElapsed2 = static_cast<u8>(m_magazine2.size());

    m_BriefInfo_CalcFrame = 0;
}

bool CWeaponMagazinedWGrenade::Action(u16 cmd, u32 flags) {
    if (m_bGrenadeMode && cmd == kWPN_FIRE) {
        if (HandleTimedFireInput(flags))
            return true;
        if (IsPending() || GetNextState() != GetState())
            return false;

        if ((flags & CMD_START) && GetState() == eIdle) {
            if (iAmmoElapsed) {
                LaunchGrenade();
            } else {
                Reload();
                if (!IsPending() && GetNextState() == eIdle) {
                    OnEmptyClick();
                    PlayDryFireMotion("anm_fakeshoot_g", "anm_fakeshoot_aim_g");
                }
            }
        }
        return true;
    }
    if (inherited::Action(cmd, flags))
        return true;

    switch (cmd) {
    case kWPN_FUNC: {
        if ((flags & CMD_START) && !IsPending() && GetState() == GetNextState())
            SwitchState(eSwitch);
        return true;
    }
    }
    return false;
}

#include "inventory.h"
#include "inventoryOwner.h"
void CWeaponMagazinedWGrenade::state_Fire(float dt) {
    VERIFY(fOneShotTime > 0.f);

    //режим стрельбы подствольника
    if (m_bGrenadeMode) {
        /*
        fTime					-=dt;
        while (fTime<=0 && (iAmmoElapsed>0) && (IsWorking() || m_bFireSingleShot))
        {
                ++m_iShotNum;
                OnShot			();
                

                // Ammo
                if(Local())
                {
                        VERIFY				(m_magazine.size());
                        m_magazine.pop_back	();
                        --iAmmoElapsed;
                

                        VERIFY((u32)iAmmoElapsed == m_magazine.size());
                }
        }
        UpdateSounds				();
        if(m_iShotNum == m_iQueueSize)
                FireEnd();
        */
    }
    //режим стрельбы очередями
    else
        inherited::state_Fire(dt);
}

void CWeaponMagazinedWGrenade::OnEvent(NET_Packet& P, u16 type) {
    inherited::OnEvent(P, type);
    u16 id;
    switch (type) {
    case GE_OWNERSHIP_TAKE: {
        P.r_u16(id);
        CRocketLauncher::AttachRocket(id, this);
    } break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET: {
        bool bLaunch = (type == GE_LAUNCH_ROCKET);
        P.r_u16(id);
        CRocketLauncher::DetachRocket(id, bLaunch);
        if (bLaunch && m_bGrenadeMode && H_Parent())
            OnShot();
        UpdateGrenadeVisibility(false);
        break;
    }
    }
}

bool CWeaponMagazinedWGrenade::CanFireControllerGrenade(const CController& attacker) const {
    if (!m_bGrenadeMode || !IsGrenadeLauncherAttached() || m_magazine.empty() || !H_Parent() ||
        !READ_IF_EXISTS(pSettings, r_bool, HudSection(), "controller_can_shoot_gl", false))
        return false;

    const float min_distance = READ_IF_EXISTS(
        pSettings, r_float, HudSection(), "controller_shoot_gl_min_dist", 10.f);
    return std::isfinite(min_distance) && min_distance >= 0.f &&
        H_Parent()->Position().distance_to(attacker.Position()) > min_distance;
}

bool CWeaponMagazinedWGrenade::LaunchGrenade(bool controller_attack) {
    if (!m_bGrenadeMode || m_magazine.empty() || !getRocketCount() || !H_Parent() ||
        (controller_attack ? GetState() != eControllerAttack : IsPending()))
        return false;

    const LPCSTR rocket_section = pSettings->r_string(m_magazine.back().m_ammoSect, "fake_grenade_name");
    if (xr_strcmp(getCurrentRocket()->cNameSect(), rocket_section))
        return false;
    {
        Fvector p1, d;
        p1.set(get_LastFP2());
        d.set(get_LastFD());
        CEntity* E = smart_cast<CEntity*>(H_Parent());

        if (E) {
            CInventoryOwner* io = smart_cast<CInventoryOwner*>(H_Parent());
            if (NULL == io->inventory().ActiveItem()) {
                Log("current_state", GetState());
                Log("next_state", GetNextState());
                Log("item_sect", cNameSect().c_str());
                Log("H_Parent", H_Parent()->cNameSect().c_str());
            }
            E->g_fireParams(this, p1, d);
        }
        if (IsGameTypeSingle())
            p1.set(get_LastFP2());
        if (controller_attack) {
            d.y = -1.f;
            d.normalize_safe();
        }

        Fmatrix launch_matrix;
        launch_matrix.identity();
        launch_matrix.k.set(d);
        Fvector::generate_orthonormal_basis(launch_matrix.k, launch_matrix.j, launch_matrix.i);

        launch_matrix.c.set(p1);

        if (!controller_attack && IsGameTypeSingle() && IsZoomed() && smart_cast<CActor*>(H_Parent())) {
            H_Parent()->setEnabled(FALSE);
            setEnabled(FALSE);

            collide::rq_result RQ;
            BOOL HasPick = Level().ObjectSpace.RayPick(p1, d, 300.0f, collide::rqtStatic, RQ, this);

            setEnabled(TRUE);
            H_Parent()->setEnabled(TRUE);

            if (HasPick) {
                Fvector Transference;
                Transference.mul(d, RQ.range);
                Fvector res[2];
#ifdef DEBUG
//.				DBG_OpenCashedDraw();
//.				DBG_DrawLine(p1,Fvector().add(p1,d),D3DCOLOR_XRGB(255,0,0));
#endif
                u8 canfire0 = TransferenceAndThrowVelToThrowDir(
                    Transference, CRocketLauncher::m_fLaunchSpeed, EffectiveGravity(), res);
#ifdef DEBUG
//.
//if(canfire0>0)DBG_DrawLine(p1,Fvector().add(p1,res[0]),D3DCOLOR_XRGB(0,255,0)); .
//if(canfire0>1)DBG_DrawLine(p1,Fvector().add(p1,res[1]),D3DCOLOR_XRGB(0,0,255)); .
//DBG_ClosedCashedDraw(30000);
#endif

                if (canfire0 != 0) {
                    d = res[0];
                };
            }
        };

        d.normalize();
        d.mul(CRocketLauncher::m_fLaunchSpeed);
        VERIFY2(xr::valid(launch_matrix),
                "CWeaponMagazinedWGrenade::SwitchState. Invalid launch_matrix!");
        if (Local() && OnServer())
            SetPending(TRUE);
        CRocketLauncher::LaunchRocket(launch_matrix, d, zero_vel);

        CExplosiveRocket* pGrenade = smart_cast<CExplosiveRocket*>(getCurrentRocket());
        VERIFY(pGrenade);
        pGrenade->SetInitiator(H_Parent()->ID());

        if (Local() && OnServer()) {
            VERIFY(m_magazine.size());
            m_magazine.pop_back();
            --iAmmoElapsed;
            VERIFY((u32)iAmmoElapsed == m_magazine.size());

            NET_Packet P;
            u_EventGen(P, GE_LAUNCH_ROCKET, ID());
            P.w_u16(getCurrentRocket()->ID());
            u_EventSend(P);
        };
    }
    return true;
}

void CWeaponMagazinedWGrenade::FireEnd() {
    if (m_bGrenadeMode) {
        CWeapon::FireEnd();
    } else
        inherited::FireEnd();
}

void CWeaponMagazinedWGrenade::OnMagazineEmpty() {
    if (!m_bGrenadeMode)
        inherited::OnMagazineEmpty();
}

void CWeaponMagazinedWGrenade::ReloadMagazine() {
    const shared_str previous = m_bGrenadeMode && !m_magazine.empty()
        ? m_magazine.back().m_ammoSect : shared_str();
    inherited::ReloadMagazine();

    if (!m_bGrenadeMode || m_bLockType || m_magazine.empty())
        return;

    const shared_str& loaded = m_magazine.back().m_ammoSect;
    if (!getRocketCount() || previous != loaded)
        CRocketLauncher::SpawnRocket(pSettings->r_string(loaded, "fake_grenade_name"), this);
}

void CWeaponMagazinedWGrenade::UnloadMagazine(bool spawn_ammo) {
    inherited::UnloadMagazine(spawn_ammo);

    // The server rejects the child before destroying it, so the rocket list is updated by OnEvent.
    if (m_bGrenadeMode && OnServer() && getRocketCount())
        getCurrentRocket()->DestroyObject();
}

void CWeaponMagazinedWGrenade::OnStateSwitch(u32 S) {
    const bool switching_mode = S == eSwitch || (GetState() == eSwitch && S == eIdle);
    switch (S) {
    case eSwitch: {
        if (!SwitchMode()) {
            SwitchState(eIdle);
            return;
        }
    } break;
    }

    inherited::OnStateSwitch(S);
    UpdateGrenadeVisibility(m_bGrenadeMode && S == eReload);
    if (switching_mode)
        ApplyConfiguredBoneVisibility(smart_cast<IKinematics*>(Visual()));
    if (S == eSwitch && !m_bStopAtEndAnimIsRunning) {
        SetPending(FALSE);
        SwitchState(eIdle);
    }
}

void CWeaponMagazinedWGrenade::OnAnimationEnd(u32 state) {
    switch (state) {
    case eSwitch: {
        SwitchState(eIdle);
    } break;
    case eFire: {
        if (m_bGrenadeMode)
            FinishGrenadeShot();
    } break;
    }
    inherited::OnAnimationEnd(state);
}

void CWeaponMagazinedWGrenade::OnH_B_Independent(bool just_before_destroy) {
    inherited::OnH_B_Independent(just_before_destroy);

    SetPending(FALSE);
    if (m_bGrenadeMode) {
        SetState(eIdle);
        SetPending(FALSE);
    }
}

bool CWeaponMagazinedWGrenade::CanDetach(LPCSTR item_section_name) {
    if (ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
        0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
        !xr_strcmp(*m_sGrenadeLauncherName, item_section_name))
        return true;
    else
        return inherited::CanDetach(item_section_name);
}

bool CWeaponMagazinedWGrenade::Attach(PIItem pIItem, bool b_send_event) {
    CGrenadeLauncher* pGrenadeLauncher = smart_cast<CGrenadeLauncher*>(pIItem);
    if (pGrenadeLauncher && !IsAddonCompatible(pIItem))
        return false;

    if (pGrenadeLauncher && ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
        0 == (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
        !xr_strcmp(*m_sGrenadeLauncherName, pIItem->object().cNameSect())) {
        m_flagsAddOnState |= CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;

        CRocketLauncher::m_fLaunchSpeed = pGrenadeLauncher->GetGrenadeVel();

        //уничтожить подствольник из инвентаря
        if (b_send_event) {
            if (OnServer())
                pIItem->object().DestroyObject();
        }
        InitAddons();
        UpdateAddonsVisibility();

        if (GetState() == eIdle)
            PlayAnimIdle();

        return true;
    } else
        return inherited::Attach(pIItem, b_send_event);
}

bool CWeaponMagazinedWGrenade::Detach(LPCSTR item_section_name, bool b_spawn_item) {
    if (ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
        0 != (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
        !xr_strcmp(*m_sGrenadeLauncherName, item_section_name)) {
        m_flagsAddOnState &= ~CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;
        if (!m_bGrenadeMode && !m_magazine2.empty())
            PerformSwitchGL();
        if (m_bGrenadeMode) {
            OnZoomOut();
            UnloadMagazine();
            PerformSwitchGL();
        }

        UpdateAddonsVisibility();
        UpdateGrenadeVisibility(false);

        if (GetState() == eIdle)
            PlayAnimIdle();

        return CInventoryItemObject::Detach(item_section_name, b_spawn_item);
    } else
        return inherited::Detach(item_section_name, b_spawn_item);
}

void CWeaponMagazinedWGrenade::InitAddons() {
    inherited::InitAddons();

    if (GrenadeLauncherAttachable()) {
        if (IsGrenadeLauncherAttached()) {
            CRocketLauncher::m_fLaunchSpeed =
                pSettings->r_float(*m_sGrenadeLauncherName, "grenade_vel");
        }
    }
}

bool CWeaponMagazinedWGrenade::Is3DScopeEnabled() const {
    return !(IsGrenadeLauncherAttached() && m_bGrenadeMode) && inherited::Is3DScopeEnabled();
}

bool CWeaponMagazinedWGrenade::UseScopeTexture() {
    if (IsGrenadeLauncherAttached() && m_bGrenadeMode)
        return false;

    return inherited::UseScopeTexture();
};

bool CWeaponMagazinedWGrenade::UsesScopeZoom() const {
    return !m_bGrenadeMode && inherited::UsesScopeZoom();
}

float CWeaponMagazinedWGrenade::CurrentZoomFactor() {
    if (!m_bGrenadeMode)
        return inherited::CurrentZoomFactor();

    const float ironsight = m_zoom_params.m_fIronSightZoomFactor;
    if (!UsesGunslingerZoom())
        return ironsight;

    return READ_IF_EXISTS(pSettings, r_float, ScopeSettingSection("gl_zoom_factor"),
                          "gl_zoom_factor", ironsight);
}

//виртуальные функции для проигрывания анимации HUD
LPCSTR CWeaponMagazinedWGrenade::RifleHudState() const {
    if (bMisfire)
        return "_jammed";
    const auto& rifle_magazine = m_bGrenadeMode ? m_magazine2 : m_magazine;
    return rifle_magazine.empty() ? "_empty" : "";
}

shared_str CWeaponMagazinedWGrenade::FindLauncherMotion(LPCSTR base, LPCSTR variant) const {
    const auto& section = HudSection();
    const LPCSTR mode = m_bGrenadeMode ? "_g" : "_w_gl";
    string64 mask_key;
    if (m_iQueueSize < 0)
        xr_sprintf(mask_key, "mask_firemode_a");
    else
        xr_sprintf(mask_key, "mask_firemode_%d", m_iQueueSize);
    const LPCSTR mask = READ_IF_EXISTS(pSettings, r_string, section, mask_key, nullptr);

    string256 key;
    if (mask && mask[0]) {
        xr_sprintf(key, "%s%s%s%s", base, mask, variant, mode);
        if (pSettings->line_exist(section, key))
            return shared_str(key);
    }
    xr_sprintf(key, "%s%s%s", base, variant, mode);
    return pSettings->line_exist(section, key) ? shared_str(key) : shared_str();
}

shared_str CWeaponMagazinedWGrenade::HudStateVariant(LPCSTR base, LPCSTR fallback) const {
    if (!IsGrenadeLauncherAttached())
        return inherited::HudStateVariant(base, fallback);

    const LPCSTR state = RifleHudState();
    if (state[0]) {
        const auto motion = FindLauncherMotion(base, state);
        if (motion.c_str())
            return motion;
    }
    const auto motion = FindLauncherMotion(base, "");
    return motion.c_str() ? motion : shared_str(fallback);
}

shared_str CWeaponMagazinedWGrenade::InspectMotion() const {
    return HudStateVariant("anm_bore", inherited::InspectMotion().c_str());
}

shared_str CWeaponMagazinedWGrenade::SelectDryFireMotion(LPCSTR normal, LPCSTR aimed) const {
    if (IsGrenadeLauncherAttached()) {
        if (IsZoomed() && !IsRotatingToZoom()) {
            const auto motion = HudStateVariant("anm_fakeshoot_aim", nullptr);
            if (motion.c_str())
                return motion;
        }
        const auto motion = HudStateVariant("anm_fakeshoot", nullptr);
        if (motion.c_str())
            return motion;
    }
    return m_bGrenadeMode ? shared_str() : inherited::SelectDryFireMotion(normal, aimed);
}

shared_str CWeaponMagazinedWGrenade::LauncherReloadMotion() const {
    if (m_bGrenadeMode) {
        if (iAmmoElapsed > 0 && IsReloadAmmoChange()) {
            string64 variant;
            xr_sprintf(variant, "%s_ammochange", RifleHudState());
            auto motion = FindLauncherMotion("anm_reload", variant);
            if (!motion.c_str() && RifleHudState()[0])
                motion = FindLauncherMotion("anm_reload", "_ammochange");
            if (motion.c_str())
                return motion;
        }
        return HudStateVariant("anm_reload", OptionalHudMotion("anm_reload_g", nullptr));
    }

    if (IsMisfire() && IsLastRoundJam()) {
        const auto motion = FindLauncherMotion("anm_reload", "_jammed_last");
        if (motion.c_str())
            return motion;
    }
    if (IsReloadAmmoChange()) {
        const auto motion = FindLauncherMotion("anm_reload",
            iAmmoElapsed ? "_ammochange" : "_empty_ammochange");
        if (motion.c_str())
            return motion;
    }
    const auto motion = FindLauncherMotion("anm_reload", RifleHudState());
    return motion.c_str() ? motion : shared_str(ReloadMotion(true));
}

void CWeaponMagazinedWGrenade::PlayAnimShow() {
    if (!IsGrenadeLauncherAttached()) {
        inherited::PlayAnimShow();
        return;
    }
    PlayHUDMotion(HudStateVariant("anm_show", "anm_show"), FALSE, this, GetState());
}

void CWeaponMagazinedWGrenade::PlayAnimHide() {
    if (!IsGrenadeLauncherAttached()) {
        inherited::PlayAnimHide();
        return;
    }
    PlayHUDMotion(HudStateVariant("anm_hide", "anm_hide"), TRUE, this, GetState());
}

void CWeaponMagazinedWGrenade::PlayAnimReload() {
    VERIFY(GetState() == eReload);
    if (IsGrenadeLauncherAttached())
        PlayMagazineReloadMotion(LauncherReloadMotion(), TRUE);
    else
        inherited::PlayAnimReload();
}

void CWeaponMagazinedWGrenade::PlayAnimIdle() {
    if (!IsGrenadeLauncherAttached()) {
        inherited::PlayAnimIdle();
        return;
    }
    if (GetState() != eIdle || IsAimTransitionPlaying() || IsHudTransitionLocked())
        return;
    if (m_bStopAtEndAnimIsRunning && ((m_bGrenadeMode && m_startedMotionState == eFire) ||
        (m_current_motion.c_str() &&
        std::strncmp(m_current_motion.c_str(), "anm_idle_sprint_", sizeof("anm_idle_sprint_") - 1) == 0)))
        return;

    auto* actor = smart_cast<CActor*>(H_Parent());
    if (m_gunslinger_movement_idles && actor && GetHUDmode()) {
        if (GetNextState() == eIdle && !IsPending() && TryPlaySprintTransition(actor->MovingState()))
            return;
        const auto motion = GunslingerMovementIdle(actor->MovingState());
        if (motion.c_str()) {
            if (!m_current_motion_def || m_current_motion != motion)
                PlayHUDMotion(motion, TRUE, this, eIdle);
            return;
        }
    }

    LPCSTR base = "anm_idle";
    LPCSTR legacy_aim = nullptr;
    if (IsZoomed()) {
        base = "anm_idle_aim";
        legacy_aim = m_bGrenadeMode ? "anm_idle_g_aim" : "anm_idle_w_gl_aim";
        if (IsScopeAttached() && !m_bGrenadeMode) {
            const auto motion = HudStateVariant("anm_idle_aim_scope", nullptr);
            if (motion.c_str()) {
                PlayHUDMotion(motion, TRUE, nullptr, eIdle);
                return;
            }
        }
    } else if (actor) {
        CEntity::SEntityState state;
        actor->g_State(state);
        if (state.bSprint)
            base = "anm_idle_sprint";
        else if (actor->AnyMove())
            base = "anm_idle_moving";
    }
    auto motion = HudStateVariant(base, legacy_aim ? OptionalHudMotion(legacy_aim, nullptr) : nullptr);
    if (!motion.c_str())
        motion = HudStateVariant("anm_idle", "anm_idle");
    PlayHUDMotion(motion, TRUE, nullptr, eIdle);
}

void CWeaponMagazinedWGrenade::PlayAnimShoot() {
    const bool aimed = IsZoomed() && !IsRotatingToZoom();
    if (m_bGrenadeMode) {
        auto motion = aimed ? HudStateVariant("anm_shoot_aim", nullptr) : shared_str();
        if (!motion.c_str())
            motion = HudStateVariant("anm_shoot", OptionalHudMotion("anm_shots_g", nullptr));
        if (!motion.c_str() || !PlayHUDMotion(motion, FALSE, this, eFire))
            FinishGrenadeShot();
        return;
    }

    VERIFY(GetState() == eFire);
    if (IsGrenadeLauncherAttached()) {
        const LPCSTR shot_state = IsMisfire() ? "_jammed" : iAmmoElapsed == 1 ? "_last" : "";
        const LPCSTR bases[] = {"anm_shoot_aim_scope", "anm_shoot_aim", "anm_shoot"};
        const size_t start = !aimed ? 2 : IsScopeAttached() ? 0 : 1;
        for (LPCSTR variant : {shot_state, ""}) {
            for (size_t i = start; i < 3; ++i) {
                shared_str motion;
                if (IsSilencerAttached()) {
                    string64 silenced;
                    xr_sprintf(silenced, "%s_sil", variant);
                    motion = FindLauncherMotion(bases[i], silenced);
                }
                if (!motion.c_str())
                    motion = FindLauncherMotion(bases[i], variant);
                if (motion.c_str()) {
                    PlayFireMotion(motion);
                    return;
                }
            }
            if (!shot_state[0])
                break;
        }

        if (const LPCSTR legacy = OptionalHudMotion("anm_shots_w_gl", nullptr)) {
            PlayFireMotion(legacy);
            return;
        }
    }
    inherited::PlayAnimShoot();
}

void CWeaponMagazinedWGrenade::FinishGrenadeShot() {
    if (GetState() != eIdle || GetNextState() != eIdle)
        return;

    SetPending(FALSE);
    if (OnServer())
        Reload();
    if (!IsPending())
        PlayAnimIdle();
}

void CWeaponMagazinedWGrenade::PlayAnimModeSwitch() {
    const auto motion = HudStateVariant("anm_switch", m_bGrenadeMode
        ? OptionalHudMotion("anm_switch_g", nullptr) : OptionalHudMotion("anm_switch", nullptr));
    m_current_switch_sound = m_has_switch_sound ? "sndSwitch" : nullptr;
    if (motion.c_str()) {
        PlayHUDMotion(motion, FALSE, this, eSwitch);

        string256 key;
        xr_sprintf(key, "snd_%s", motion.c_str());
        if (pSettings->line_exist(HudSection(), key)) {
            const LPCSTR sound = pSettings->r_string(HudSection(), key);
            m_current_switch_sound = sound && sound[0] && xr_strcmp(sound, "$silent") != 0
                ? key : nullptr;
        }
    } else {
        StopCurrentAnimWithoutCallback();
    }

    if (m_current_switch_sound.c_str())
        PlaySound(m_current_switch_sound.c_str(), get_LastFP());
}

void CWeaponMagazinedWGrenade::PlayAnimBore() {
    if (!IsGrenadeLauncherAttached()) {
        inherited::PlayAnimBore();
        return;
    }
    PlayHUDMotion(HudStateVariant("anm_bore", "anm_bore"), TRUE, this, GetState());
}

void CWeaponMagazinedWGrenade::UpdateSounds() {
    inherited::UpdateSounds();
    m_sounds.SetPosition("sndShotG", get_LastFP2());
    m_sounds.SetPosition("sndReloadG", get_LastFP2());
    if (pSettings->line_exist(cNameSect(), "snd_change_grenade"))
        m_sounds.SetPosition("sndChangeGrenade", get_LastFP2());
    if (m_current_switch_sound.c_str())
        m_sounds.SetPosition(m_current_switch_sound.c_str(), get_LastFP());
}

void CWeaponMagazinedWGrenade::UpdateGrenadeVisibility(bool reloading) {
    if (!GetHUDmode())
        return;
    const auto& grenades = m_bGrenadeMode ? m_magazine : m_magazine2;
    HudItemData()->set_bone_visible("grenade",
        IsGrenadeLauncherAttached() && (reloading || !grenades.empty()), TRUE);
}

void CWeaponMagazinedWGrenade::save(NET_Packet& output_packet) {
    inherited::save(output_packet);
    save_data(m_bGrenadeMode, output_packet);
    save_data(m_magazine2.size(), output_packet);
}

void CWeaponMagazinedWGrenade::load(IReader& input_packet) {
    const u8 previous_ammo_type = m_ammoType;
    inherited::load(input_packet);
    bool grenade_mode;
    load_data(grenade_mode, input_packet);
    u32 secondary_count;
    load_data(secondary_count, input_packet);

    if (grenade_mode != m_bGrenadeMode && (!grenade_mode || !m_ammoTypes2.empty())) {
        // The active ammo index in the save belongs to the saved mode.
        const u8 saved_ammo_type = m_ammoType;
        const int saved_ammo_elapsed = iAmmoElapsed;
        m_ammoType = previous_ammo_type;
        PerformSwitchGL();
        m_ammoType = saved_ammo_type;
        iAmmoElapsed = saved_ammo_elapsed;
    }

    if (!m_ammoTypes2.empty()) {
        m_DefaultCartridge2.Load(m_ammoTypes2[m_ammoType2].c_str(), m_ammoType2);
        m_magazine2.assign(secondary_count, m_DefaultCartridge2);
    }
}

void CWeaponMagazinedWGrenade::net_Export(NET_Packet& P) {
    P.w_u8(m_bGrenadeMode ? 1 : 0);

    inherited::net_Export(P);
}

void CWeaponMagazinedWGrenade::net_Import(NET_Packet& P) {
    bool NewMode = FALSE;
    NewMode = !!P.r_u8();
    if (NewMode != m_bGrenadeMode)
        SwitchMode();

    inherited::net_Import(P);
}

bool CWeaponMagazinedWGrenade::IsNecessaryItem(const shared_str& item_sect) {
    return (std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end() ||
            std::find(m_ammoTypes2.begin(), m_ammoTypes2.end(), item_sect) != m_ammoTypes2.end());
}

u8 CWeaponMagazinedWGrenade::GetCurrentHudOffsetIdx() {
    bool b_aiming = ((IsZoomed() && m_zoom_params.m_fZoomRotationFactor <= 1.f) ||
                     (!IsZoomed() && m_zoom_params.m_fZoomRotationFactor > 0.f));

    if (!b_aiming)
        return 0;
    else if (m_bGrenadeMode)
        return 2;
    else
        return 1;
}

bool CWeaponMagazinedWGrenade::install_upgrade_ammo_class(LPCSTR section, bool test) {
    LPCSTR str;

    bool result =
        process_if_exists(section, "ammo_mag_size", &CInifile::r_s32, iMagazineSize2, test);
    if (!test)
        iMagazineSize = m_bGrenadeMode ? 1 : iMagazineSize2;

    //	ammo_class = ammo_5.45x39_fmj, ammo_5.45x39_ap  // name of the ltx-section of used ammo
    bool result2 = process_if_exists_set(section, "ammo_class", &CInifile::r_string, str, test);
    if (result2 && !test) {
        xr_vector<shared_str>& ammo_types = m_bGrenadeMode ? m_ammoTypes2 : m_ammoTypes;
        ammo_types.clear();
        for (int i = 0, count = _GetItemCount(str); i < count; ++i) {
            string128 ammo_item;
            _GetItem(str, i, ammo_item);
            ammo_types.push_back(ammo_item);
        }

        u8& type = m_bGrenadeMode ? m_ammoType2 : m_ammoType;
        CCartridge& cartridge = m_bGrenadeMode ? m_DefaultCartridge2 : m_DefaultCartridge;
        type = 0;
        if (!ammo_types.empty())
            cartridge.Load(ammo_types.front().c_str(), type);
        m_pCurrentAmmo = nullptr;
        m_set_next_ammoType_on_reload = undefined_ammo_type;
        m_BriefInfo_CalcFrame = 0;
    }
    result |= result2;

    return result;
}

bool CWeaponMagazinedWGrenade::install_upgrade_impl(LPCSTR section, bool test) {
    LPCSTR str;
    bool result = inherited::install_upgrade_impl(section, test);

    //	grenade_class = ammo_vog-25, ammo_vog-25p          // name of the ltx-section of used
    //grenades
    bool result2 = process_if_exists_set(section, "grenade_class", &CInifile::r_string, str, test);
    if (result2 && !test) {
        xr_vector<shared_str>& ammo_types = !m_bGrenadeMode ? m_ammoTypes2 : m_ammoTypes;
        ammo_types.clear();
        for (int i = 0, count = _GetItemCount(str); i < count; ++i) {
            string128 ammo_item;
            _GetItem(str, i, ammo_item);
            ammo_types.push_back(ammo_item);
        }

        u8& type = m_bGrenadeMode ? m_ammoType : m_ammoType2;
        CCartridge& cartridge = m_bGrenadeMode ? m_DefaultCartridge : m_DefaultCartridge2;
        type = 0;
        if (!ammo_types.empty())
            cartridge.Load(ammo_types.front().c_str(), type);
        m_pCurrentAmmo = nullptr;
        m_set_next_ammoType_on_reload = undefined_ammo_type;
        m_BriefInfo_CalcFrame = 0;
    }
    result |= result2;

    result |= process_if_exists(section, "launch_speed", &CInifile::r_float, m_fLaunchSpeed, test);

    result2 = process_if_exists_set(section, "snd_shoot_grenade", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_shoot_grenade", "sndShotG", false, m_eSoundShot);
    }
    result |= result2;

    result2 = process_if_exists_set(section, "snd_reload_grenade", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_sounds.ReloadSound(section, "snd_reload_grenade", "sndReloadG", true, m_eSoundReload);
    }
    result |= result2;

    result2 = process_if_exists_set(section, "snd_switch", &CInifile::r_string, str, test);
    if (result2 && !test) {
        m_has_switch_sound = str && xr_strcmp(str, "$silent") != 0;
        if (m_has_switch_sound)
            m_sounds.ReloadSound(section, "snd_switch", "sndSwitch", true, m_eSoundReload);
    }
    result |= result2;

    return result;
}

void CWeaponMagazinedWGrenade::net_Spawn_install_upgrades(Upgrades_type saved_upgrades) {
    // do not delete this
    // this is intended behaviour
}

#include "string_table.h"
bool CWeaponMagazinedWGrenade::GetBriefInfo(II_BriefInfo& info) {
    VERIFY(m_pInventory);
    /*
            if(!inherited::GetBriefInfo(info))
                    return false;
    */
    string32 int_str;
    int ae = GetAmmoElapsed();
    xr_sprintf(int_str, "%d", ae);
    info.cur_ammo._set(int_str);
    if (HasFireModes()) {
        if (m_iQueueSize == WEAPON_ININITE_QUEUE)
            info.fire_mode._set("A");
        else {
            xr_sprintf(int_str, "%d", m_iQueueSize);
            info.fire_mode._set(int_str);
        }
    }
    if (m_pInventory->ModifyFrame() <= m_BriefInfo_CalcFrame)
        return false;

    GetSuitableAmmoTotal();

    u32 at_size = m_bGrenadeMode ? m_ammoTypes2.size() : m_ammoTypes.size();
    if (unlimited_ammo() || at_size == 0) {
        info.fmj_ammo._set("--");
        info.ap_ammo._set("--");
    } else {
        u8 ammo_type = m_bGrenadeMode ? m_ammoType2 : m_ammoType;
        xr_sprintf(int_str, "%d", m_bGrenadeMode ? GetAmmoCount2(0) : GetAmmoCount(0));
        if (ammo_type == 0)
            info.fmj_ammo._set(int_str);
        else
            info.ap_ammo._set(int_str);

        if (at_size == 2) {
            xr_sprintf(int_str, "%d", m_bGrenadeMode ? GetAmmoCount2(1) : GetAmmoCount(1));
            if (ammo_type == 0)
                info.ap_ammo._set(int_str);
            else
                info.fmj_ammo._set(int_str);
        } else
            info.ap_ammo._set("");
    }

    if (ae != 0 && m_magazine.size() != 0) {
        LPCSTR ammo_type = m_ammoTypes[m_magazine.back().m_LocalAmmoType].c_str();
        info.name._set(CStringTable().translate(pSettings->r_string(ammo_type, "inv_name_short")));
        info.icon._set(ammo_type);
    } else {
        LPCSTR ammo_type = m_ammoTypes[m_ammoType].c_str();
        info.name._set(CStringTable().translate(pSettings->r_string(ammo_type, "inv_name_short")));
        info.icon._set(ammo_type);
    }

    if (!IsGrenadeLauncherAttached()) {
        info.grenade = "";
        return false;
    }

    int total2 = m_bGrenadeMode ? GetAmmoCount(0) : GetAmmoCount2(0);
    if (unlimited_ammo())
        xr_sprintf(int_str, "--");
    else {
        if (total2)
            xr_sprintf(int_str, "%d", total2);
        else
            xr_sprintf(int_str, "X");
    }
    info.grenade = int_str;

    return true;
}

int CWeaponMagazinedWGrenade::GetAmmoCount2(u8 ammo2_type) const {
    VERIFY(m_pInventory);
    R_ASSERT(ammo2_type < m_ammoTypes2.size());

    return GetAmmoCount_forType(m_ammoTypes2[ammo2_type]);
}
