#include "stdafx.h"
#include <dinput.h>
#include "Actor.h"
#include "Torch.h"
#include "trade.h"
#include "../xrEngine/CameraBase.h"

#ifdef DEBUG
#include "PHDebug.h"
#endif

#include "hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "UIGameSP.h"
#include "inventory.h"
#include "level.h"
#include "game_cl_base.h"
#include "xr_level_controller.h"
#include "UsableScriptObject.h"
#include "actorcondition.h"
#include "actor_input_handler.h"
#include "string_table.h"
#include "UI/UIStatic.h"
#include "UI/UIActorMenu.h"
#include "UI/UIDragDropReferenceList.h"
#include "CharacterPhysicsSupport.h"
#include "InventoryBox.h"
#include "player_hud.h"
#include "../xrEngine/xr_input.h"
#include "flare.h"
#include "CustomDetector.h"
#include "clsid_game.h"
#include "hudmanager.h"
#include "Weapon.h"
#include "WeaponKnife.h"
#include "Grenade.h"
#include "ItemUseController.h"
#include "CustomMonster.h"

extern u32 hud_adj_mode;

static bool ItemUseBlocksAction(int cmd) {
    switch (cmd) {
    case kDETECTOR:
    case kTORCH:
    case kWPN_TORCH:
    case kWPN_LASER:
    case kNIGHT_VISION:
    case kWPN_1:
    case kWPN_2:
    case kWPN_3:
    case kWPN_4:
    case kWPN_5:
    case kWPN_6:
    case kARTEFACT:
    case kWPN_NEXT:
    case kWPN_FIRE:
    case kWPN_ZOOM:
    case kWPN_ZOOM_ALTER:
    case kWPN_ZOOM_INC:
    case kWPN_ZOOM_DEC:
    case kSCOPE_BRIGHTNESS_PLUS:
    case kSCOPE_BRIGHTNESS_MINUS:
    case kWPN_RELOAD:
    case kWPN_INSPECT:
    case kQUICK_KICK:
    case kQUICK_GRENADE:
    case kINSPECT_WATCH:
    case kWIPE_VISOR:
    case kWPN_FUNC:
    case kWPN_FIREMODE_PREV:
    case kWPN_FIREMODE_NEXT:
    case kNEXT_SLOT:
    case kPREV_SLOT:
    case kQUICK_USE_1:
    case kQUICK_USE_2:
    case kQUICK_USE_3:
    case kQUICK_USE_4:
    case kUSE:
    case kDROP:
        return true;
    default:
        return false;
    }
}

static bool ItemUseBlocksMovement(int cmd) {
    switch (cmd) {
    case kFWD:
    case kBACK:
    case kL_STRAFE:
    case kR_STRAFE:
    case kJUMP:
    case kCROUCH:
    case kACCEL:
    case kSPRINT_TOGGLE:
    case kUP:
    case kDOWN:
    case kLEFT:
    case kRIGHT:
    case kL_LOOKOUT:
    case kR_LOOKOUT:
        return true;
    default:
        return false;
    }
}

void CActor::IR_OnKeyboardPress(int cmd) {
    if (hud_adj_mode && pInput->iGetAsyncKeyState(DIK_LSHIFT))
        return;

    if (Remote())
        return;

    if (IsTalking())
        return;
    if (m_input_external_handler && !m_input_external_handler->authorized(cmd))
        return;

    if (m_item_use && m_item_use->IsMovementLocked() && ItemUseBlocksMovement(cmd)) {
        StopAnyMove();
        return;
    }

    if (m_item_use && (m_item_use->IsWeaponLocked() || m_item_use->HasWeaponHudAction()) &&
        ItemUseBlocksAction(cmd))
        return;

    switch (cmd) {
    case kWPN_FIRE: {
        if ((mstate_wishful & mcLookout) && !IsGameTypeSingle())
            return;

        u16 slot = inventory().GetActiveSlot();
        if (inventory().ActiveItem() &&
            (slot == INV_SLOT_3 || slot == INV_SLOT_2 || slot == EXTRA_PISTOL_SLOT))
            mstate_wishful &= ~mcSprint;
        //-----------------------------
        if (OnServer()) {
            NET_Packet P;
            P.w_begin(M_PLAYER_FIRE);
            P.w_u16(ID());
            u_EventSend(P);
        }
    } break;
    default: { } break; }

    if (!g_Alive())
        return;

    if (m_holder && kUSE != cmd) {
        m_holder->OnKeyboardPress(cmd);
        if (m_holder->allowWeapon() && inventory().Action((u16)cmd, CMD_START))
            return;
        return;
    } else if (inventory().Action((u16)cmd, CMD_START))
        return;

#ifdef DEBUG
    if (psActorFlags.test(AF_NO_CLIP)) {
        NoClipFly(cmd);
        return;
    }
#endif // DEBUG
    switch (cmd) {
    case kJUMP: {
        mstate_wishful |= mcJump;
    } break;
    case kSPRINT_TOGGLE: {
        mstate_wishful ^= mcSprint;
    } break;
    case kCROUCH: {
        if (psActorFlags.test(AF_CROUCH_TOGGLE))
            mstate_wishful ^= mcCrouch;
    } break;
    // Ported from Monolith ( ActorInput.cpp:146-163 ): with g_lookout_toggle a press leans to that
    // side, or straightens up when already leaning there; leaning to one side ends the other.
    case kL_LOOKOUT: {
        if (psActorFlags.test(AF_LOOKOUT_TOGGLE)) {
            mstate_wishful &= ~mcRLookout;
            mstate_wishful ^= mcLLookout;
        }
    } break;
    case kR_LOOKOUT: {
        if (psActorFlags.test(AF_LOOKOUT_TOGGLE)) {
            mstate_wishful &= ~mcLLookout;
            mstate_wishful ^= mcRLookout;
        }
    } break;
    case kCAM_1:
        cam_Set(eacFirstEye);
        break;
    case kCAM_2:
        cam_Set(eacLookAt);
        break;
    case kCAM_3:
        cam_Set(eacFreeLook);
        break;
    case kNIGHT_VISION: {
        SwitchNightVision();
        break;
    }
    case kTORCH: {
        SwitchTorch();
        break;
    }

    case kDETECTOR: {
        PIItem det_active = inventory().ItemFromSlot(DETECTOR_SLOT);
        if (det_active) {
            CCustomDetector* det = smart_cast<CCustomDetector*>(det_active);
            det->ToggleDetector(g_player_hud->attached_item(0) != NULL);
            return;
        }
    } break;
    case kQUICK_KICK: {
        if (hud_adj_mode || !m_item_use || m_item_use->IsBusy())
            break;

        CWeapon* active_weapon = smart_cast<CWeapon*>(inventory().ActiveItem());
        CCustomDetector* detector =
            smart_cast<CCustomDetector*>(inventory().ItemFromSlot(DETECTOR_SLOT));
        if ((active_weapon && (active_weapon->IsZoomed() || active_weapon->IsPending())) ||
            (detector && !detector->IsHidden()))
            break;

        if (pSettings->section_exist("items_animations") &&
            !READ_IF_EXISTS(pSettings, r_bool, "items_animations", "enable_quick_kick", true))
            break;
        if (active_weapon && active_weapon->TryBayonetStrike())
            break;

        CWeaponKnife* knife = smart_cast<CWeaponKnife*>(inventory().ItemFromSlot(KNIFE_SLOT));
        if (knife && knife == active_weapon) {
            if (knife->GetState() == CWeapon::eIdle && knife->GetNextState() == CWeapon::eIdle) {
                knife->Action(kWPN_FIRE, CMD_START);
                knife->Action(kWPN_FIRE, CMD_STOP);
            }
        } else if (knife) {
            m_item_use->StartQuickKnife(knife);
        }
    } break;
    case kQUICK_GRENADE: {
        if (hud_adj_mode || (m_item_use && m_item_use->IsBusy()) ||
            inventory().GetActiveSlot() == GRENADE_SLOT ||
            inventory().GetActiveSlot() != inventory().GetNextActiveSlot())
            break;
        if (pSettings->section_exist("items_animations") &&
            pSettings->line_exist("items_animations", "enable_quick_throw_grenades") &&
            !pSettings->r_bool("items_animations", "enable_quick_throw_grenades"))
            break;

        CWeapon* active_weapon = smart_cast<CWeapon*>(inventory().ActiveItem());
        CCustomDetector* detector =
            smart_cast<CCustomDetector*>(inventory().ItemFromSlot(DETECTOR_SLOT));
        if ((active_weapon && (active_weapon->IsZoomed() || active_weapon->IsPending())) ||
            (detector && !detector->IsHidden()))
            break;

        CGrenade* grenade = smart_cast<CGrenade*>(inventory().ItemFromSlot(GRENADE_SLOT));
        if (grenade && READ_IF_EXISTS(pSettings, r_bool, grenade->cNameSect(),
                                      "supports_quick_throw", true)) {
            const u16 return_slot = inventory().GetActiveSlot();
            inventory().Activate(GRENADE_SLOT);
            if (inventory().GetNextActiveSlot() == GRENADE_SLOT)
                grenade->PrepareQuickThrow(return_slot);
        }
    } break;
    case kINSPECT_WATCH: {
        if (!hud_adj_mode)
            Level().HandClock().Inspect(*this);
    } break;
    case kWIPE_VISOR: {
        if (!hud_adj_mode && m_item_use && !m_item_use->IsBusy())
            m_item_use->StartRainWipe();
    } break;
    /*
            case kFLARE:{
                            PIItem fl_active = inventory().ItemFromSlot(FLARE_SLOT);
                            if(fl_active)
                            {
                                    CFlare* fl			= smart_cast<CFlare*>(fl_active);
                                    fl->DropFlare		();
                                    return				;
                            }

                            PIItem fli = inventory().Get(CLSID_DEVICE_FLARE, true);
                            if(!fli)			return;

                            CFlare* fl			= smart_cast<CFlare*>(fli);
                            

                            if(inventory().Slot(fl))
                                    fl->ActivateFlare	();
                    }break;
    */
    case kUSE:
        if (m_item_use && m_item_use->StartSelfExtinguish())
            return;
        ActorUse();
        break;
    case kDROP:
        b_DropActivated = TRUE;
        f_DropPower = 0;
        break;
    case kNEXT_SLOT: {
        OnNextWeaponSlot();
    } break;
    case kPREV_SLOT: {
        OnPrevWeaponSlot();
    } break;

    case kQUICK_USE_1:
    case kQUICK_USE_2:
    case kQUICK_USE_3:
    case kQUICK_USE_4: {
        const shared_str& item_name = g_quick_use_slots[cmd - kQUICK_USE_1];
        if (item_name.size()) {
            PIItem itm = inventory().GetAny(item_name.c_str());

            if (itm) {
                if (IsGameTypeSingle()) {
                    inventory().Eat(itm);
                } else {
                    inventory().ClientEat(itm);
                }

                SDrawStaticStruct* _s = CurrentGameUI()->AddCustomStatic("item_used", true);
                string1024 str;
                strconcat(sizeof(str), str, *CStringTable().translate("st_item_used"), ": ",
                          itm->NameItem());
                _s->wnd()->TextItemControl()->SetText(str);

                CurrentGameUI()->ActorMenu().m_pQuickSlot->ReloadReferences(this);
            }
        }
    } break;
    }
}

void CActor::IR_OnMouseWheel(int direction) {
    if (hud_adj_mode) {
        g_player_hud->tune(Ivector().set(0, 0, direction));
        return;
    }

    if (m_item_use && m_item_use->IsWeaponLocked())
        return;

    if (inventory().Action((direction > 0) ? (u16)kWPN_ZOOM_DEC : (u16)kWPN_ZOOM_INC, CMD_START))
        return;

    if (direction > 0)
        OnNextWeaponSlot();
    else
        OnPrevWeaponSlot();
}

void CActor::IR_OnKeyboardRelease(int cmd) {
    if (hud_adj_mode && pInput->iGetAsyncKeyState(DIK_LSHIFT))
        return;

    if (Remote())
        return;

    if (m_input_external_handler && !m_input_external_handler->authorized(cmd))
        return;

    if (g_Alive()) {
        if (m_holder) {
            m_holder->OnKeyboardRelease(cmd);

            if (m_holder->allowWeapon() && inventory().Action((u16)cmd, CMD_STOP))
                return;
            return;
        } else if (inventory().Action((u16)cmd, CMD_STOP))
            return;

        switch (cmd) {
        case kJUMP:
            mstate_wishful &= ~mcJump;
            break;
        case kDROP:
            if (GAME_PHASE_INPROGRESS == Game().Phase())
                g_PerformDrop();
            break;
        }
    }
}

void CActor::IR_OnKeyboardHold(int cmd) {
    if (hud_adj_mode && pInput->iGetAsyncKeyState(DIK_LSHIFT))
        return;

    if (Remote() || !g_Alive())
        return;
    if (m_input_external_handler && !m_input_external_handler->authorized(cmd))
        return;
    if (IsTalking())
        return;

    if (m_item_use && m_item_use->IsMovementLocked() && ItemUseBlocksMovement(cmd)) {
        StopAnyMove();
        return;
    }

    if (m_holder) {
        m_holder->OnKeyboardHold(cmd);
        return;
    }

#ifdef DEBUG
    if (psActorFlags.test(AF_NO_CLIP) && (cmd == kFWD || cmd == kBACK || cmd == kL_STRAFE ||
                                          cmd == kR_STRAFE || cmd == kJUMP || cmd == kCROUCH)) {
        NoClipFly(cmd);
        return;
    }
#endif // DEBUG
    float LookFactor = GetLookFactor();
    switch (cmd) {
    case kUP:
    case kDOWN:
        cam_Active()->Move((cmd == kUP) ? kDOWN : kUP, 0, LookFactor);
        break;
    case kCAM_ZOOM_IN:
    case kCAM_ZOOM_OUT:
        cam_Active()->Move(cmd);
        break;
    case kLEFT:
    case kRIGHT:
        if (eacFreeLook != cam_active)
            cam_Active()->Move(cmd, 0, LookFactor);
        break;

    case kACCEL:
        mstate_wishful |= mcAccel;
        break;
    case kL_STRAFE:
        mstate_wishful |= mcLStrafe;
        break;
    case kR_STRAFE:
        mstate_wishful |= mcRStrafe;
        break;
    // Held only without g_lookout_toggle ( Monolith ActorInput.cpp:392-403; its free-look check
    // is left out - this engine has no free look ).
    case kL_LOOKOUT:
        if (!psActorFlags.test(AF_LOOKOUT_TOGGLE))
            mstate_wishful |= mcLLookout;
        break;
    case kR_LOOKOUT:
        if (!psActorFlags.test(AF_LOOKOUT_TOGGLE))
            mstate_wishful |= mcRLookout;
        break;
    case kFWD:
        mstate_wishful |= mcFwd;
        break;
    case kBACK:
        mstate_wishful |= mcBack;
        break;
    case kCROUCH: {
        if (!psActorFlags.test(AF_CROUCH_TOGGLE))
            mstate_wishful |= mcCrouch;

    } break;
    }
}

void CActor::IR_OnMouseMove(int dx, int dy) {

    if (hud_adj_mode) {
        g_player_hud->tune(Ivector().set(dx, dy, 0));
        return;
    }

    PIItem iitem = inventory().ActiveItem();
    if (iitem && iitem->cast_hud_item())
        iitem->cast_hud_item()->ResetSubStateTime();

    if (Remote())
        return;

    if (m_item_use && m_item_use->IsMovementLocked())
        return;

    if (m_holder) {
        m_holder->OnMouseMove(dx, dy);
        return;
    }

    float LookFactor = GetLookFactor();

    CCameraBase* C = cameras[cam_active];
    float scale = (C->f_fov / g_fov) * psMouseSens * psMouseSensScale / 50.f / LookFactor;
    if (auto* weapon = iitem ? iitem->cast_weapon() : nullptr)
        scale *= weapon->AimMouseSensitivity();
    if (dx) {
        float d = float(dx) * scale;
        cam_Active()->Move((d < 0) ? kLEFT : kRIGHT, xr::abs(d));
    }
    if (dy) {
        float d = ((psMouseInvert.test(1)) ? -1 : 1) * float(dy) * scale * 3.f / 4.f;
        cam_Active()->Move((d > 0) ? kUP : kDOWN, xr::abs(d));
    }
}
#include "HudItem.h"
bool CActor::use_Holder(CHolderCustom* holder) {

    if (m_holder) {
        bool b = false;
        CGameObject* holderGO = smart_cast<CGameObject*>(m_holder);

        if (smart_cast<CCar*>(holderGO))
            b = use_Vehicle(0);
        else if (holderGO->CLS_ID == CLSID_OBJECT_W_STATMGUN)
            b = use_MountedWeapon(0);

        if (inventory().ActiveItem()) {
            CHudItem* hi = smart_cast<CHudItem*>(inventory().ActiveItem());
            if (hi)
                hi->OnAnimationEnd(hi->GetState());
        }

        return b;
    } else {
        bool b = false;
        CGameObject* holderGO = smart_cast<CGameObject*>(holder);
        if (smart_cast<CCar*>(holder))
            b = use_Vehicle(holder);

        if (holderGO->CLS_ID == CLSID_OBJECT_W_STATMGUN)
            b = use_MountedWeapon(holder);

        if (b) { // used succesfully
            // switch off torch...
            CAttachableItem* I = CAttachmentOwner::attachedItem(CLSID_DEVICE_TORCH);
            if (I) {
                CTorch* torch = smart_cast<CTorch*>(I);
                if (torch)
                    torch->Switch(false);
            }
        }

        if (inventory().ActiveItem()) {
            CHudItem* hi = smart_cast<CHudItem*>(inventory().ActiveItem());
            if (hi)
                hi->OnAnimationEnd(hi->GetState());
        }

        return b;
    }
}

void CActor::ActorUse() {
    if (m_holder) {
        CGameObject* GO = smart_cast<CGameObject*>(m_holder);
        NET_Packet P;
        CGameObject::u_EventGen(P, GEG_PLAYER_DETACH_HOLDER, ID());
        P.w_u16(GO->ID());
        CGameObject::u_EventSend(P);
        return;
    }

    if (character_physics_support()->movement()->PHCapture())
        character_physics_support()->movement()->PHReleaseObject();

    CCustomMonster* native_mutant = NULL;

    if (IsGameTypeSingle() && m_pObjectWeLookingAt) {
        CCustomMonster* monster = m_pObjectWeLookingAt->cast_custom_monster();

        if (monster && monster->HasMutantLootRecipe())
            native_mutant = monster;
    }

    // Configured mutant corpses use a native harvesting path. Handle it before
    // script callbacks and before the generic dead-body inventory interaction.
    // Shift+Use skips harvesting but may still reach the physical drag path.
    if (native_mutant && !Level().IR_GetKeyState(DIK_LSHIFT)) {
        if (m_item_use)
            m_item_use->StartMutantLoot(native_mutant);

        return;
    }

    if (!native_mutant && m_pUsableObject &&
        NULL == m_pObjectWeLookingAt->cast_inventory_item()) {
        m_pUsableObject->use(this);
    }

    if (m_pInvBoxWeLookingAt && m_pInvBoxWeLookingAt->nonscript_usable()) {
        CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
        if (pGameSP) // single
        {
            if (!m_pInvBoxWeLookingAt->closed()) {
                pGameSP->StartCarBody(this, m_pInvBoxWeLookingAt);
            }
        }
        return;
    }

    if (native_mutant || !m_pUsableObject || m_pUsableObject->nonscript_usable()) {
        if (!native_mutant && m_pPersonWeLookingAt) {
            CEntityAlive* pEntityAliveWeLookingAt = smart_cast<CEntityAlive*>(m_pPersonWeLookingAt);

            VERIFY(pEntityAliveWeLookingAt);

            if (IsGameTypeSingle()) {

                if (pEntityAliveWeLookingAt->g_Alive()) {
                    TryToTalk();
                } else {
                    //только если находимся в режиме single
                    CUIGameSP* pGameSP = smart_cast<CUIGameSP*>(CurrentGameUI());
                    if (pGameSP) {
                        if (!m_pPersonWeLookingAt->deadbody_closed_status()) {
                            if (pEntityAliveWeLookingAt->AlreadyDie() &&
                                pEntityAliveWeLookingAt->GetLevelDeathTime() + 3000 <
                                    Device.dwTimeGlobal)
                                // 99.9% dead
                                pGameSP->StartCarBody(this, m_pPersonWeLookingAt);
                        }
                    }
                }
            }
        }

        collide::rq_result& RQ = HUD().GetCurrentRayQuery();
        CPhysicsShellHolder* object = smart_cast<CPhysicsShellHolder*>(RQ.O);
        u16 element = BI_NONE;
        if (object)
            element = (u16)RQ.element;

        if (object && Level().IR_GetKeyState(DIK_LSHIFT)) {
            bool b_allow = !!pSettings->line_exist("ph_capture_visuals", object->cNameVisual());
            if (b_allow && !character_physics_support()->movement()->PHCapture()) {
                character_physics_support()->movement()->PHCaptureObject(object, element);
            }

        } else {
            if (object && smart_cast<CHolderCustom*>(object)) {
                NET_Packet P;
                CGameObject::u_EventGen(P, GEG_PLAYER_ATTACH_HOLDER, ID());
                P.w_u16(object->ID());
                CGameObject::u_EventSend(P);
                return;
            }
        }
    }
}

BOOL CActor::HUDview() const {
    return IsFocused() && (cam_active == eacFirstEye) &&
           ((!m_holder) || (m_holder && m_holder->allowWeapon() && m_holder->HUDView()));
}

static u16 SlotsToCheck[] = {
    KNIFE_SLOT,         // 0
    INV_SLOT_2,         // 1
    INV_SLOT_3,         // 2
    EXTRA_PISTOL_SLOT,  // optional third weapon slot
    GRENADE_SLOT,       // 3
    ARTEFACT_SLOT,      // 10
};

void CActor::OnNextWeaponSlot() {
    u32 ActiveSlot = inventory().GetActiveSlot();
    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = inventory().GetPrevActiveSlot();

    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = KNIFE_SLOT;

    u32 NumSlotsToCheck = sizeof(SlotsToCheck) / sizeof(SlotsToCheck[0]);

    u32 CurSlot = 0;
    for (; CurSlot < NumSlotsToCheck; CurSlot++) {
        if (SlotsToCheck[CurSlot] == ActiveSlot)
            break;
    };

    if (CurSlot >= NumSlotsToCheck)
        return;

    for (u32 i = CurSlot + 1; i < NumSlotsToCheck; i++) {
        if (inventory().ItemFromSlot(SlotsToCheck[i])) {
            const u16 slot = SlotsToCheck[i];
            if (slot == ARTEFACT_SLOT) {
                IR_OnKeyboardPress(kARTEFACT);
            } else if (slot == EXTRA_PISTOL_SLOT) {
                inventory().ActiveWeapon(EXTRA_PISTOL_SLOT);
            } else {
                IR_OnKeyboardPress(kWPN_1 + slot - KNIFE_SLOT);
            }
            return;
        }
    }
};

void CActor::OnPrevWeaponSlot() {
    u32 ActiveSlot = inventory().GetActiveSlot();
    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = inventory().GetPrevActiveSlot();

    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = KNIFE_SLOT;

    u32 NumSlotsToCheck = sizeof(SlotsToCheck) / sizeof(SlotsToCheck[0]);
    u32 CurSlot = 0;

    for (; CurSlot < NumSlotsToCheck; CurSlot++) {
        if (SlotsToCheck[CurSlot] == ActiveSlot)
            break;
    };

    if (CurSlot >= NumSlotsToCheck)
        CurSlot = NumSlotsToCheck - 1; // last in row

    for (s32 i = s32(CurSlot - 1); i >= 0; i--) {
        if (inventory().ItemFromSlot(SlotsToCheck[i])) {
            const u16 slot = SlotsToCheck[i];
            if (slot == ARTEFACT_SLOT) {
                IR_OnKeyboardPress(kARTEFACT);
            } else if (slot == EXTRA_PISTOL_SLOT) {
                inventory().ActiveWeapon(EXTRA_PISTOL_SLOT);
            } else {
                IR_OnKeyboardPress(kWPN_1 + slot - KNIFE_SLOT);
            }
            return;
        }
    }
};

float CActor::GetLookFactor() {
    if (m_input_external_handler)
        return m_input_external_handler->mouse_scale_factor();

    float factor = 1.f;

    PIItem pItem = inventory().ActiveItem();

    if (pItem)
        factor *= pItem->GetControlInertionFactor();

    VERIFY(!fis_zero(factor));

    return factor;
}

void CActor::set_input_external_handler(CActorInputHandler* handler) {
    // clear state
    if (handler)
        mstate_wishful = 0;

    // release fire button
    if (handler)
        IR_OnKeyboardRelease(kWPN_FIRE);

    // set handler
    m_input_external_handler = handler;
}

void CActor::SwitchNightVision() {
    if (m_item_use && (m_item_use->IsWeaponLocked() || m_item_use->HasWeaponHudAction()))
        return;
    CWeapon* wpn1 = NULL;
    CWeapon* wpn2 = NULL;
    CWeapon* wpn_extra = NULL;
    if (inventory().ItemFromSlot(INV_SLOT_2))
        wpn1 = smart_cast<CWeapon*>(inventory().ItemFromSlot(INV_SLOT_2));

    if (inventory().ItemFromSlot(INV_SLOT_3))
        wpn2 = smart_cast<CWeapon*>(inventory().ItemFromSlot(INV_SLOT_3));

    if (inventory().ItemFromSlot(EXTRA_PISTOL_SLOT))
        wpn_extra = smart_cast<CWeapon*>(inventory().ItemFromSlot(EXTRA_PISTOL_SLOT));

    xr_vector<CAttachableItem*> const& all = CAttachmentOwner::attached_objects();
    xr_vector<CAttachableItem*>::const_iterator it = all.begin();
    xr_vector<CAttachableItem*>::const_iterator it_e = all.end();
    for (; it != it_e; ++it) {
        CTorch* torch = smart_cast<CTorch*>(*it);
        if (torch) {
            if (wpn1 && wpn1->IsZoomed())
                return;

            if (wpn2 && wpn2->IsZoomed())
                return;

            if (wpn_extra && wpn_extra->IsZoomed())
                return;

            if (m_item_use && m_item_use->StartEquipmentToggle(torch, true))
                return;

            torch->SwitchNightVision();
            return;
        }
    }
}

void CActor::SwitchTorch() {
    if (m_item_use && (m_item_use->IsWeaponLocked() || m_item_use->HasWeaponHudAction()))
        return;
    xr_vector<CAttachableItem*> const& all = CAttachmentOwner::attached_objects();
    xr_vector<CAttachableItem*>::const_iterator it = all.begin();
    xr_vector<CAttachableItem*>::const_iterator it_e = all.end();
    for (; it != it_e; ++it) {
        CTorch* torch = smart_cast<CTorch*>(*it);
        if (torch) {
            if (m_item_use && m_item_use->StartEquipmentToggle(torch, false))
                return;

            torch->Switch();
            return;
        }
    }
}

#ifdef DEBUG
void CActor::NoClipFly(int cmd) {
    // Preserve the old 0.1 units-per-frame feel at 60 FPS without tying speed to FPS.
    constexpr float NO_CLIP_SPEED = 6.0f;

    Fvector cur_pos; // = Position();
    cur_pos.set(0, 0, 0);
    float scale = 1.0f;
    if (pInput->iGetAsyncKeyState(DIK_LSHIFT))
        scale = 0.25f;
    else if (pInput->iGetAsyncKeyState(DIK_LMENU))
        scale = 4.0f;

    switch (cmd) {
    case kJUMP:
        cur_pos.y += 0.1f;
        break;
    case kCROUCH:
        cur_pos.y -= 0.1f;
        break;
    case kFWD:
        cur_pos.z += 0.1f;
        break;
    case kBACK:
        cur_pos.z -= 0.1f;
        break;
    case kL_STRAFE:
        cur_pos.x -= 0.1f;
        break;
    case kR_STRAFE:
        cur_pos.x += 0.1f;
        break;
    case kCAM_1:
        cam_Set(eacFirstEye);
        break;
    case kCAM_2:
        cam_Set(eacLookAt);
        break;
    case kCAM_3:
        cam_Set(eacFreeLook);
        break;
    case kNIGHT_VISION:
        SwitchNightVision();
        break;
    case kTORCH:
        SwitchTorch();
        break;
    case kDETECTOR: {
        PIItem det_active = inventory().ItemFromSlot(DETECTOR_SLOT);
        if (det_active) {
            CCustomDetector* det = smart_cast<CCustomDetector*>(det_active);
            det->ToggleDetector(g_player_hud->attached_item(0) != NULL);
            return;
        }
    } break;
    case kUSE:
        ActorUse();
        break;
    }
    const float frame_delta = std::clamp(Device.fTimeDeltaReal, 0.f, 0.1f);
    cur_pos.mul(scale * NO_CLIP_SPEED * frame_delta);
    Fmatrix mOrient;
    mOrient.rotateY(-(cam_Active()->GetWorldYaw()));
    mOrient.transform_dir(cur_pos);
    Position().add(cur_pos);
    character_physics_support()->movement()->SetPosition(Position());
}
#endif // DEBUG
