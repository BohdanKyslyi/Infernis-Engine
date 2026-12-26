#include "pch_script.h"
#include "infernis_spawner_runtime.h"
#include "UIGameCustom.h"
#include "level.h"
#include "ui/UIXmlInit.h"
#include "ui/UIStatic.h"
#include "object_broker.h"
#include "string_table.h"

#include "InventoryOwner.h"
#include "ui/UIActorMenu.h"
#include "ui/UIPdaWnd.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIMessagesWindow.h"
#include "ui/UIHudStatesWnd.h"
#include "ui/UIWeatherEditor.h"
#include "ui/UILuaWorkbench.h"
#include "ui/UIHudEditor.h"
#include "actor.h"
#include "inventory.h"
#include "ItemUseController.h"
#include "player_hud.h"
#include "NoirInventorySlots.h"
#include "UserBackpack.h"
#include "game_cl_base.h"

#include "../xrEngine/x_ray.h"

EGameIDs ParseStringToGameType(LPCSTR str);

bool predicate_sort_stat(const SDrawStaticStruct* s1, const SDrawStaticStruct* s2) {
    return (s1->IsActual() > s2->IsActual());
}

struct predicate_find_stat {
    LPCSTR m_id;
    predicate_find_stat(LPCSTR id) : m_id(id) {}
    bool operator()(SDrawStaticStruct* s) { return (s->m_name == m_id); }
};

CUIGameCustom::CUIGameCustom()
    : m_msgs_xml(NULL), m_ActorMenu(NULL), m_PdaMenu(NULL), m_window(NULL), UIMainIngameWnd(NULL),
      m_pMessagesWnd(NULL) {
    m_pda_hud_animation_active = false;
    m_pda_hud_pending_open = false;
    m_inventory_hud_animation_active = false;
    m_inventory_hud_pending_open = false;

    ShowGameIndicators(true);
    ShowCrosshair(true);
}
bool g_b_ClearGameCaptions = false;

CUIGameCustom::~CUIGameCustom() {
    infernis_spawner::runtime::release_ui();
    DestroyHudEditor();
    DestroyWeatherEditor();
    DestroyLuaWorkbench();
    delete_data(m_custom_statics);
    g_b_ClearGameCaptions = false;
}

void CUIGameCustom::OnFrame() {
    CDialogHolder::OnFrame();
    st_vec_it it = m_custom_statics.begin();
    st_vec_it it_e = m_custom_statics.end();
    for (; it != it_e; ++it)
        (*it)->Update();

    std::sort(it, it_e, predicate_sort_stat);

    while (!m_custom_statics.empty() && !m_custom_statics.back()->IsActual()) {
        delete_data(m_custom_statics.back());
        m_custom_statics.pop_back();
    }

    if (g_b_ClearGameCaptions) {
        delete_data(m_custom_statics);
        g_b_ClearGameCaptions = false;
    }
    m_window->Update();

    // update windows
    if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
        UIMainIngameWnd->Update();

    m_pMessagesWnd->Update();

    UpdatePdaHudAnimation();
    UpdateInventoryHudAnimation();
}

void CUIGameCustom::Render() {
    st_vec_it it = m_custom_statics.begin();
    st_vec_it it_e = m_custom_statics.end();
    for (; it != it_e; ++it)
        (*it)->Draw();

    m_window->Draw();

    CEntity* pEntity = smart_cast<CEntity*>(Level().CurrentEntity());
    if (pEntity) {
        CActor* pActor = smart_cast<CActor*>(pEntity);
        if (pActor && pActor->HUDview() && pActor->g_Alive() &&
            psHUD_Flags.is(HUD_WEAPON | HUD_WEAPON_RT | HUD_WEAPON_RT2)) {
            u16 ISlot = pActor->inventory().FirstSlot();
            u16 ESlot = pActor->inventory().LastSlot();

            for (; ISlot <= ESlot; ++ISlot) {
                PIItem itm = pActor->inventory().ItemFromSlot(ISlot);
                if (itm && itm->render_item_ui_query())
                    itm->render_item_ui();
            }
        }

        if (GameIndicatorsShown() && psHUD_Flags.is(HUD_DRAW | HUD_DRAW_RT))
            UIMainIngameWnd->Draw();
    }

    m_pMessagesWnd->Draw();

    infernis_spawner::runtime::render();
    DoRenderDialogs();
}

SDrawStaticStruct* CUIGameCustom::AddCustomStatic(LPCSTR id, bool bSingleInstance) {
    if (bSingleInstance) {
        st_vec::iterator it =
            std::find_if(m_custom_statics.begin(), m_custom_statics.end(), predicate_find_stat(id));
        if (it != m_custom_statics.end())
            return (*it);
    }

    CUIXmlInit xml_init;
    m_custom_statics.push_back(xr_new<SDrawStaticStruct>());
    SDrawStaticStruct* sss = m_custom_statics.back();

    sss->m_static = xr_new<CUIStatic>();
    sss->m_name = id;
    xml_init.InitStatic(*m_msgs_xml, id, 0, sss->m_static);
    float ttl = m_msgs_xml->ReadAttribFlt(id, 0, "ttl", -1);
    if (ttl > 0.0f)
        sss->m_endTime = Device.fTimeGlobal + ttl;

    return sss;
}

SDrawStaticStruct* CUIGameCustom::GetCustomStatic(LPCSTR id) {
    st_vec::iterator it =
        std::find_if(m_custom_statics.begin(), m_custom_statics.end(), predicate_find_stat(id));
    if (it != m_custom_statics.end())
        return (*it);

    return NULL;
}

void CUIGameCustom::RemoveCustomStatic(LPCSTR id) {
    st_vec::iterator it =
        std::find_if(m_custom_statics.begin(), m_custom_statics.end(), predicate_find_stat(id));
    if (it != m_custom_statics.end()) {
        delete_data(*it);
        m_custom_statics.erase(it);
    }
}

void CUIGameCustom::OnInventoryAction(PIItem item, u16 action_type) {
    if (m_ActorMenu->IsShown())
        m_ActorMenu->OnInventoryAction(item, action_type);
}

#include "ui/UIGameTutorial.h"

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

bool CUIGameCustom::ShowActorMenu() {
    if (m_ActorMenu->IsShown()) {
        HideActorMenu();
        return true;
    }

    HidePdaMenu();

    if (m_inventory_hud_pending_open)
        return true;

    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    CItemUseController* controller = actor ? actor->GetItemUseController() : NULL;

    // A direct engine/script request must not steal the controller from a
    // consumable, PDA or an inventory sequence that is already closing.
    if (controller && controller->IsActive()) {
        if (m_inventory_hud_animation_active && controller->IsHudAnimationActive())
            return true;

        return false;
    }

    if (m_inventory_hud_animation_active) {
        m_inventory_hud_animation_active = false;
        m_inventory_hud_pending_open = false;
    }

    if (StartInventoryHudAnimation())
        return true;

    // Backward-compatible fallback when neither a backpack-specific nor a
    // global HUD can start.
    return OpenActorInventory();
}

void CUIGameCustom::HideActorMenu() {
    if (m_ActorMenu->IsShown()) {
        m_ActorMenu->HideDialog();
    }

    RequestInventoryHudAnimationHide();
}

bool CUIGameCustom::OpenActorInventory() {
    CInventoryOwner* actor_owner =
        g_pGameLevel ? smart_cast<CInventoryOwner*>(Level().CurrentViewEntity()) : NULL;

    if (!actor_owner || !m_ActorMenu)
        return false;

    m_ActorMenu->SetActor(actor_owner);
    m_ActorMenu->SetMenuMode(mmInventory);
    m_ActorMenu->ShowDialog(true);
    return true;
}

bool CUIGameCustom::StartInventoryHudAnimation() {
    if (!IsGameTypeSingle())
        return false;

    // The switch gates both the global fallback and per-backpack overrides.
    // Missing settings preserve the previous opt-in behavior.
    if (pSettings->section_exist("items_animations") &&
        pSettings->line_exist("items_animations", "enable_backpack_animations") &&
        !pSettings->r_bool("items_animations", "enable_backpack_animations")) {
        return false;
    }

    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());

    if (!actor || !actor->g_Alive())
        return false;

    shared_str hud_section = NULL;

    if (NoirInventorySlots::BackpackEnabled()) {
        CBackpack* backpack =
            smart_cast<CBackpack*>(actor->inventory().ItemFromSlot(BACKPACK_SLOT));

        if (backpack && backpack->HudSection().size()) {
            // An explicit `none` is a per-item opt-out and must not fall back
            // to the global model.
            if (!xr_strcmp(backpack->HudSection().c_str(), "none"))
                return false;

            hud_section = backpack->HudSection();
        }
    }

    // A single global animation also works when the optional backpack slot is
    // disabled or no physical backpack is equipped/configured.
    if (!hud_section.size() && pSettings->section_exist("items_animations") &&
        pSettings->line_exist("items_animations", "backpack_hud")) {
        hud_section = pSettings->r_string("items_animations", "backpack_hud");
    }

    if (!hud_section.size() || !xr_strcmp(hud_section.c_str(), "none"))
        return false;

    if (!pSettings->section_exist(hud_section.c_str())) {
        Msg("! Backpack animation: HUD section [%s] does not exist; opening inventory immediately",
            hud_section.c_str());
        return false;
    }

    CItemUseController* controller = actor->GetItemUseController();

    if (!controller || !controller->StartHudAnimation(hud_section, true))
        return false;

    m_inventory_hud_animation_active = true;
    m_inventory_hud_pending_open = true;

    Msg("* Backpack animation: waiting for show [%s]", hud_section.c_str());
    return true;
}

void CUIGameCustom::RequestInventoryHudAnimationHide() {
    if (!m_inventory_hud_animation_active)
        return;

    m_inventory_hud_pending_open = false;

    CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentViewEntity()) : NULL;
    CItemUseController* controller = actor ? actor->GetItemUseController() : NULL;

    if (controller && controller->IsHudAnimationActive()) {
        controller->RequestHudAnimationHide();
        Msg("* Backpack animation: hide requested");

        // Waiting-for-weapon-hide and a missing anm_hide both finish
        // synchronously. Clear ownership before another UI starts its own
        // controller sequence in the same input event.
        if (!controller->IsHudAnimationActive())
            m_inventory_hud_animation_active = false;

        return;
    }

    m_inventory_hud_animation_active = false;
}

void CUIGameCustom::UpdateInventoryHudAnimation() {
    if (!m_inventory_hud_animation_active || !m_ActorMenu)
        return;

    CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentViewEntity()) : NULL;
    CItemUseController* controller = actor ? actor->GetItemUseController() : NULL;

    if (!controller || !controller->IsHudAnimationActive()) {
        const bool can_open_fallback =
            m_inventory_hud_pending_open && actor && actor->g_Alive();

        if (m_ActorMenu->IsShown())
            m_ActorMenu->HideDialog();

        m_inventory_hud_animation_active = false;
        m_inventory_hud_pending_open = false;

        // A later attach/motion failure must not make the inventory unusable.
        if (can_open_fallback) {
            OpenActorInventory();
            Msg("! Backpack animation: sequence failed; inventory opened immediately");
        }

        return;
    }

    if (m_inventory_hud_pending_open) {
        if (controller->IsHudAnimationIdle()) {
            m_inventory_hud_pending_open = false;
            OpenActorInventory();
            Msg("* Backpack animation: show completed, inventory opened");
        }

        return;
    }

    // The actor menu can close through its hotkey, close button, scripts or
    // generic dialog handling; observing it keeps all paths synchronized.
    if (!m_ActorMenu->IsShown() && controller->IsHudAnimationIdle())
        RequestInventoryHudAnimationHide();
}

void CUIGameCustom::HideMessagesWindow() {
    if (m_pMessagesWnd->IsShown())
        m_pMessagesWnd->Show(false);
}

void CUIGameCustom::ShowMessagesWindow() {
    if (!m_pMessagesWnd->IsShown())
        m_pMessagesWnd->Show(true);
}

bool CUIGameCustom::ShowPdaMenu() {
    HideActorMenu();

    if (m_PdaMenu->IsShown() || m_pda_hud_pending_open)
        return true;

    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    CItemUseController* controller = actor ? actor->GetItemUseController() : NULL;

    // Do not let a scripted PDA request bypass an active consumable or another
    // controller-owned HUD sequence. The regular hotkey is already protected
    // by inventory_disabled(), but this also covers direct engine/script calls.
    if (controller && controller->IsActive()) {
        if (m_pda_hud_animation_active && controller->IsHudAnimationActive())
            return true;

        return false;
    }

    if (m_pda_hud_animation_active) {
        m_pda_hud_animation_active = false;
        m_pda_hud_pending_open = false;
    }

    if (StartPdaHudAnimation())
        return true;

    // Backward-compatible fallback: without a configured/valid HUD section,
    // the original 2D PDA opens immediately.
    m_PdaMenu->ShowDialog(true);
    return true;
}

void CUIGameCustom::HidePdaMenu() {
    if (m_PdaMenu->IsShown()) {
        m_PdaMenu->HideDialog();
    }

    RequestPdaHudAnimationHide();
}

bool CUIGameCustom::StartPdaHudAnimation() {
    if (!IsGameTypeSingle() || !pSettings->section_exist("items_animations"))
        return false;

    if (!pSettings->line_exist("items_animations", "pda_hud"))
        return false;

    LPCSTR hud_section = pSettings->r_string("items_animations", "pda_hud");

    if (!hud_section || !hud_section[0] || !xr_strcmp(hud_section, "none"))
        return false;

    if (!pSettings->section_exist(hud_section)) {
        Msg("! PDA animation: HUD section [%s] does not exist; using original 2D PDA",
            hud_section);
        return false;
    }

    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());

    if (!actor || !actor->g_Alive())
        return false;

    CItemUseController* controller = actor->GetItemUseController();

    // A configured live screen owns its draw/holster animations. The old flag
    // controls only the fullscreen PDA, including the legacy renderer fallback.
    const bool animate2D = READ_IF_EXISTS(pSettings, r_bool, "items_animations", "enable_pda_animations", true);
    if (!animate2D && (!actor->HUDview() || !CPdaScreen::Enabled(hud_section)))
        return false;

    if (!controller || !controller->StartHudAnimation(hud_section))
        return false;

    m_pda_hud_animation_active = true;
    m_pda_hud_pending_open = true;

    Msg("* PDA animation: waiting for show [%s]", hud_section);

    return true;
}

void CUIGameCustom::RequestPdaHudAnimationHide() {
    if (!m_pda_hud_animation_active)
        return;

    m_pda_hud_pending_open = false;

    CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentViewEntity()) : NULL;
    CItemUseController* controller = actor ? actor->GetItemUseController() : NULL;

    if (controller && controller->IsHudAnimationActive()) {
        controller->RequestHudAnimationHide();
        Msg("* PDA animation: hide requested");

        if (!controller->IsHudAnimationActive())
            m_pda_hud_animation_active = false;

        return;
    }

    m_pda_hud_animation_active = false;
}

void CUIGameCustom::UpdatePdaHudAnimation() {
    if (!m_pda_hud_animation_active || !m_PdaMenu)
        return;

    CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentViewEntity()) : NULL;
    CItemUseController* controller = actor ? actor->GetItemUseController() : NULL;

    // Death, level teardown or an explicit controller cancellation must never
    // leave the PDA dialog open or a pending request alive.
    if (!controller || !controller->IsHudAnimationActive()) {
        const bool can_open_fallback =
            m_pda_hud_pending_open && actor && actor->g_Alive();

        if (m_PdaMenu->IsShown())
            m_PdaMenu->HideDialog();

        m_pda_hud_animation_active = false;
        m_pda_hud_pending_open = false;

        // StartHudAnimation() returns before the weapon finishes hiding. If a
        // later attach/motion step fails, preserve vanilla usability instead
        // of silently swallowing the PDA request.
        if (can_open_fallback) {
            m_PdaMenu->ShowDialog(true);
            Msg("! PDA animation: sequence failed; original 2D PDA opened");
        }

        return;
    }

    if (m_pda_hud_pending_open) {
        if (controller->IsHudAnimationIdle()) {
            m_pda_hud_pending_open = false;
            const bool projected = actor->HUDview() && g_player_hud && g_player_hud->open_pda_screen();
            m_PdaMenu->ShowDialog(true);
            Msg("* PDA animation: show completed, %s", projected ? "live HUD screen" : "2D PDA opened");
        }

        return;
    }

    // CUIPdaWnd can be closed by its hotkey, close button, scripts or generic
    // dialog handling. Observing IsShown() keeps every close path synchronized
    // without coupling the PDA window itself to the animation controller.
    if (!m_PdaMenu->IsShown() && controller->IsHudAnimationIdle())
        RequestPdaHudAnimationHide();
}

void CUIGameCustom::SetClGame(game_cl_GameState* g) { g->SetGameUI(this); }

void CUIGameCustom::UnLoad() {
    DestroyWeatherEditor();
    DestroyLuaWorkbench();
    m_pda_hud_animation_active = false;
    m_pda_hud_pending_open = false;
    m_inventory_hud_animation_active = false;
    m_inventory_hud_pending_open = false;

    xr_delete(m_msgs_xml);
    xr_delete(m_ActorMenu);
    xr_delete(m_PdaMenu);
    xr_delete(m_window);
    xr_delete(UIMainIngameWnd);
    xr_delete(m_pMessagesWnd);
}

void CUIGameCustom::Load() {
    if (g_pGameLevel) {
        R_ASSERT(NULL == m_msgs_xml);
        m_msgs_xml = xr_new<CUIXml>();
        m_msgs_xml->Load(CONFIG_PATH, UI_PATH, "ui_custom_msgs.xml");

        R_ASSERT(NULL == m_ActorMenu);
        m_ActorMenu = xr_new<CUIActorMenu>();

        R_ASSERT(NULL == m_PdaMenu);
        m_PdaMenu = xr_new<CUIPdaWnd>();

        R_ASSERT(NULL == m_window);
        m_window = xr_new<CUIWindow>();

        R_ASSERT(NULL == UIMainIngameWnd);
        UIMainIngameWnd = xr_new<CUIMainIngameWnd>();
        UIMainIngameWnd->Init();

        R_ASSERT(NULL == m_pMessagesWnd);
        m_pMessagesWnd = xr_new<CUIMessagesWindow>();

        Init(0);
        Init(1);
        Init(2);
    }
}

void CUIGameCustom::OnConnected() {
    if (g_pGameLevel) {
        if (!UIMainIngameWnd)
            Load();

        UIMainIngameWnd->OnConnected();
    }
}

void CUIGameCustom::CommonMessageOut(LPCSTR text) { m_pMessagesWnd->AddLogMessage(text); }
void CUIGameCustom::UpdatePda() { PdaMenu().UpdatePda(); }

void CUIGameCustom::update_fake_indicators(u8 type, float power) {
    UIMainIngameWnd->get_hud_states()->FakeUpdateIndicatorType(type, power);
}

void CUIGameCustom::enable_fake_indicators(bool enable) {
    UIMainIngameWnd->get_hud_states()->EnableFakeIndicators(enable);
}

SDrawStaticStruct::SDrawStaticStruct() {
    m_static = NULL;
    m_endTime = -1.0f;
}

void SDrawStaticStruct::destroy() { delete_data(m_static); }

bool SDrawStaticStruct::IsActual() const {
    if (m_endTime < 0)
        return true;
    return (Device.fTimeGlobal < m_endTime);
}

void SDrawStaticStruct::SetText(LPCSTR text) {
    m_static->Show(text != NULL);
    if (text) {
        m_static->TextItemControl()->SetTextST(text);
        m_static->ResetColorAnimation();
    }
}

void SDrawStaticStruct::Draw() {
    if (m_static->IsShown())
        m_static->Draw();
}

void SDrawStaticStruct::Update() {
    if (IsActual() && m_static->IsShown())
        m_static->Update();
}

CMapListHelper gMapListHelper;
xr_token game_types[];

void CMapListHelper::LoadMapInfo(LPCSTR map_cfg_fn, const xr_string& map_name, LPCSTR map_ver) {
    CInifile ini(map_cfg_fn);

    shared_str _map_name = map_name.substr(0, map_name.find('\\')).c_str();
    shared_str _map_ver = map_ver;

    if (ini.section_exist("map_usage")) {
        if (ini.line_exist("map_usage", "ver") && !map_ver)
            _map_ver = ini.r_string("map_usage", "ver");

        CInifile::Sect S = ini.r_section("map_usage");
        auto si = S.Data.cbegin();
        auto si_e = S.Data.cend();
        for (; si != si_e; ++si) {
            const shared_str& game_type = (*si).first;

            if (game_type == "ver")
                continue;

            SGameTypeMaps* M = GetMapListInt(game_type);
            if (!M) {
                Msg("--unknown game type-%s", game_type.c_str());
                m_storage.resize(m_storage.size() + 1);
                SGameTypeMaps& Itm = m_storage.back();
                Itm.m_game_type_name = game_type;
                Itm.m_game_type_id = ParseStringToGameType(game_type.c_str());
                M = &m_storage.back();
            }

            SGameTypeMaps::SMapItm Itm;
            Itm.map_name = _map_name;
            Itm.map_ver = _map_ver;

            if (M->m_map_names.end() !=
                std::find(M->m_map_names.begin(), M->m_map_names.end(), Itm)) {
                Msg("! duplicate map found [%s] [%s]", _map_name.c_str(), _map_ver.c_str());
            } else {
#ifndef MASTER_GOLD
                Msg("added map [%s] [%s]", _map_name.c_str(), _map_ver.c_str());
#endif // #ifndef MASTER_GOLD
                M->m_map_names.push_back(Itm);
            }
        }
    }
}

void CMapListHelper::Load() {
    string_path fn;
    FS.update_path(fn, "$game_config$", "mp\\map_list.ltx");
    CInifile map_list_cfg(fn);

    // read weathers set
    CInifile::Sect w = map_list_cfg.r_section("weather");
    auto wi = w.Data.cbegin();
    auto wi_e = w.Data.cend();
    for (; wi != wi_e; ++wi) {
        m_weathers.resize(m_weathers.size() + 1);
        SGameWeathers& gw = m_weathers.back();
        gw.m_weather_name = (*wi).first;
        gw.m_start_time = (*wi).second;
    }

    // scan for additional maps
    FS_FileSet fset;
    FS.file_list(fset, "$game_levels$", FS_ListFiles, "*level.ltx");

    auto fit = fset.begin();
    auto fit_e = fset.end();

    for (; fit != fit_e; ++fit) {
        string_path map_cfg_fn;
        FS.update_path(map_cfg_fn, "$game_levels$", (*fit).name.c_str());
        LoadMapInfo(map_cfg_fn, (*fit).name);
    }
    // scan all not laoded archieves
    LPCSTR tmp_entrypoint = "temporary_gamedata\\";
    FS_Path* game_levels = FS.get_path("$game_levels$");
    xr_string prev_root = game_levels->m_Root;
    game_levels->_set_root(tmp_entrypoint);

    auto it = FS.m_archives.begin();
    auto it_e = FS.m_archives.end();

    for (; it != it_e; ++it) {
        CLocatorAPI::archive& A = *it;
        if (A.hSrcFile)
            continue;

        LPCSTR ln = A.header->r_string("header", "level_name");
        LPCSTR lv = A.header->r_string("header", "level_ver");
        FS.LoadArchive(A, tmp_entrypoint);

        string_path map_cfg_fn;
        FS.update_path(map_cfg_fn, "$game_levels$", ln);

        xr_strcat(map_cfg_fn, "\\level.ltx");
        LoadMapInfo(map_cfg_fn, ln, lv);
        FS.unload_archive(A);
    }
    game_levels->_set_root(prev_root.c_str());

    R_ASSERT2(m_storage.size(), "unable to fill map list");
    R_ASSERT2(m_weathers.size(), "unable to fill weathers list");
}

const SGameTypeMaps& CMapListHelper::GetMapListFor(const shared_str& game_type) {
    if (!m_storage.size())
        Load();

    return *GetMapListInt(game_type);
}

SGameTypeMaps* CMapListHelper::GetMapListInt(const shared_str& game_type) {

    TSTORAGE_CIT it = m_storage.begin();
    TSTORAGE_CIT it_e = m_storage.end();
    for (; it != it_e; ++it) {
        if (game_type == (*it).m_game_type_name)
            return &(*it);
    }
    return NULL;
}

const SGameTypeMaps& CMapListHelper::GetMapListFor(const EGameIDs game_id) {
    if (!m_storage.size()) {
        Load();
        R_ASSERT2(m_storage.size(), "unable to fill map list");
    }
    TSTORAGE_CIT it = m_storage.begin();
    TSTORAGE_CIT it_e = m_storage.end();
    for (; it != it_e; ++it) {
        if (game_id == (*it).m_game_type_id)
            return (*it);
    }
    return m_storage[0];
}

const GAME_WEATHERS& CMapListHelper::GetGameWeathers() {
    if (!m_weathers.size())
        Load();

    return m_weathers;
}
