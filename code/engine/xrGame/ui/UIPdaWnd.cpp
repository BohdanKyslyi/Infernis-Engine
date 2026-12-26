#include "stdafx.h"
#include "UIPdaWnd.h"
#include "../Pda.h"
#include "../player_hud.h"
#include "../UICursor.h"
#include "../string_table.h"

#include "xrUIXmlParser.h"
#include "UIXmlInit.h"
#include "UIInventoryUtilities.h"

#include "../level.h"
#include "UIGameCustom.h"

#include "UIStatic.h"
#include "UIFrameWindow.h"
#include "UITabControl.h"
#include "UIMapWnd.h"
#include "UIFrameLineWnd.h"
#include "object_broker.h"
#include "UIMessagesWindow.h"
#include "UIMainIngameWnd.h"
#include "UITabButton.h"
#include "UIAnimatedStatic.h"

#include "UIHelper.h"
#include "UIHint.h"
#include "UIBtnHint.h"
#include "UITaskWnd.h"
#include "UIRankingWnd.h"
#include "UILogsWnd.h"

#define PDA_XML "pda.xml"

u32 g_pda_info_state = 0;

void RearrangeTabButtons(CUITabControl* pTab);

CUIPdaWnd::CUIPdaWnd() {
    pUITaskWnd = NULL;
    //-	pUIFactionWarWnd = NULL;
    pUIRankingWnd = NULL;
    pUILogsWnd = NULL;
    m_hint_wnd = NULL;
    Init();
}

CUIPdaWnd::~CUIPdaWnd() {
    delete_data(pUITaskWnd);
    //-	delete_data( pUIFactionWarWnd );
    delete_data(pUIRankingWnd);
    delete_data(pUILogsWnd);
    delete_data(m_hint_wnd);
    delete_data(UINoice);
}

void CUIPdaWnd::Init() {
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, PDA_XML);

    m_pActiveDialog = NULL;
    m_sActiveSection = "";

    CUIXmlInit::InitWindow(uiXml, "main", 0, this);

    UIMainPdaFrame = UIHelper::CreateStatic(uiXml, "background_static", this);
    m_caption = UIHelper::CreateTextWnd(uiXml, "caption_static", this);
    m_caption_const = (m_caption->GetText());
    m_caption_id = uiXml.Read("caption_static:text", 0, "");
    if (!m_caption_id.size()) m_caption_id = m_caption->GetText();
    m_caption_language = CStringTable::Language();
    m_clock = UIHelper::CreateTextWnd(uiXml, "clock_wnd", this);
    /*
            m_anim_static			= xr_new<CUIAnimatedStatic>();
            AttachChild				(m_anim_static);
            m_anim_static->SetAutoDelete(true);
            CUIXmlInit::InitAnimatedStatic(uiXml, "anim_static", 0, m_anim_static);
    */
    m_btn_close = UIHelper::Create3tButton(uiXml, "close_button", this);
    m_hint_wnd = UIHelper::CreateHint(uiXml, "hint_wnd");

    if (IsGameTypeSingle()) {
        pUITaskWnd = xr_new<CUITaskWnd>();
        pUITaskWnd->hint_wnd = m_hint_wnd;
        pUITaskWnd->Init();

        //-		pUIFactionWarWnd				=
        //xr_new<CUIFactionWarWnd>(); -		pUIFactionWarWnd->hint_wnd		=
        //m_hint_wnd; -		pUIFactionWarWnd->Init			();

        pUIRankingWnd = xr_new<CUIRankingWnd>();
        pUIRankingWnd->Init();

        pUILogsWnd = xr_new<CUILogsWnd>();
        pUILogsWnd->Init();
    }

    UITabControl = xr_new<CUITabControl>();
    UITabControl->SetAutoDelete(true);
    AttachChild(UITabControl);
    CUIXmlInit::InitTabControl(uiXml, "tab", 0, UITabControl);
    UITabControl->SetMessageTarget(this);

    UINoice = xr_new<CUIStatic>();
    UINoice->SetAutoDelete(true);
    CUIXmlInit::InitStatic(uiXml, "noice_static", 0, UINoice);

    //	RearrangeTabButtons		(UITabControl);
}

void CUIPdaWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData) {
    switch (msg) {
    case TAB_CHANGED: {
        if (pWnd == UITabControl) {
            SetActiveSubdialog(UITabControl->GetActiveId());
        }
        break;
    }
    case BUTTON_CLICKED: {
        if (pWnd == m_btn_close) {
            HideDialog();
        }
        break;
    }
    default: {
        R_ASSERT(m_pActiveDialog);
        m_pActiveDialog->SendMessage(pWnd, msg, pData);
    }
    };
}

void CUIPdaWnd::Show(bool status) {
    inherited::Show(status);
    if (status) {
        RefreshLocalization();
        InventoryUtilities::SendInfoToActor("ui_pda");

        if (!m_pActiveDialog) {
            SetActiveSubdialog("eptTasks");
        }
        m_pActiveDialog->Show(true);
    } else {
        if (g_player_hud)
            g_player_hud->pda_screen().Close();
        InventoryUtilities::SendInfoToActor("ui_pda_hide");
        CurrentGameUI()->UIMainIngameWnd->SetFlashIconState_(CUIMainIngameWnd::efiPdaTask, false);
        m_pActiveDialog->Show(false);
        g_btnHint->Discard();
        g_statHint->Discard();
    }
}

void CUIPdaWnd::Update() {
    if (g_player_hud && g_player_hud->pda_screen().Active() && GetHolder() &&
        GetHolder()->TopInputReceiver() == this)
        GetUICursor().Constrain(ScreenBounds());
    inherited::Update();
    RefreshLocalization();
    m_pActiveDialog->Update();
    m_clock->TextItemControl().SetText(
        InventoryUtilities::GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes).c_str());

    Device.seqParallel.push_back(
        fastdelegate::FastDelegate0<>(pUILogsWnd, &CUILogsWnd::PerformWork));
}

void CUIPdaWnd::SetActiveSubdialog(const shared_str& section) {
    if (m_sActiveSection == section)
        return;

    if (m_pActiveDialog) {
        UIMainPdaFrame->DetachChild(m_pActiveDialog);
        m_pActiveDialog->Show(false);
    }

    if (section == "eptTasks") {
        m_pActiveDialog = pUITaskWnd;
    }
    //-	else if ( section == "eptFractionWar" )
    //-	{
    //-		m_pActiveDialog = pUIFactionWarWnd;
    //-	}
    else if (section == "eptRanking") {
        m_pActiveDialog = pUIRankingWnd;
    } else if (section == "eptLogs") {
        m_pActiveDialog = pUILogsWnd;
    }

    R_ASSERT(m_pActiveDialog);
    UIMainPdaFrame->AttachChild(m_pActiveDialog);
    m_pActiveDialog->Show(true);

    if (UITabControl->GetActiveId() != section) {
        UITabControl->SetActiveTab(section);
    }
    m_sActiveSection = section;
    SetActiveCaption();
}

void CUIPdaWnd::RefreshLocalization() {
    if (m_caption_language == CStringTable::Language()) return;
    m_caption_language = CStringTable::Language();
    if (m_caption_id.size())
        m_caption_const = CStringTable().translate(m_caption_id);
    if (pUILogsWnd) pUILogsWnd->RefreshLocalization();
    if (pUIRankingWnd) pUIRankingWnd->RefreshLocalization();
    SetActiveCaption();
}

void CUIPdaWnd::SetActiveCaption() {
    TABS_VECTOR* btn_vec = UITabControl->GetButtonsVector();
    TABS_VECTOR::iterator it_b = btn_vec->begin();
    TABS_VECTOR::iterator it_e = btn_vec->end();
    for (; it_b != it_e; ++it_b) {
        if ((*it_b)->m_btn_id == m_sActiveSection) {
            LPCSTR cur = (*it_b)->TextItemControl()->GetText();
            string256 buf;
            strconcat(sizeof(buf), buf, m_caption_const.c_str(), cur);
            SetCaption(buf);
            return;
        }
    }
}

void CUIPdaWnd::Show_SecondTaskWnd(bool status) {
    if (status) {
        SetActiveSubdialog("eptTasks");
    }
    pUITaskWnd->Show_TaskListWnd(status);
}

void CUIPdaWnd::Show_MapLegendWnd(bool status) {
    if (status) {
        SetActiveSubdialog("eptTasks");
    }
    pUITaskWnd->ShowMapLegend(status);
}

Frect CUIPdaWnd::ScreenBounds() const {
    // Use the display/noise layer from the active XML. The power button can
    // extend past the glass on the standard and widescreen layouts.
    Frect r, button;
    UINoice->GetAbsoluteRect(r);
    m_btn_close->GetAbsoluteRect(button);
    if (!(r.width() > 1.f && r.height() > 1.f))
        return Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT);
    r.x1 = std::max(0.f, std::min(r.x1, button.x1) - 1.f);
    r.y1 = std::max(0.f, std::min(r.y1, button.y1) - 1.f);
    r.x2 = std::min(float(UI_BASE_WIDTH), std::max(r.x2, button.x2) + 1.f);
    r.y2 = std::min(float(UI_BASE_HEIGHT), std::max(r.y2, button.y2) + 1.f);
    return r;
}

bool CUIPdaWnd::OnMouseAction(float x, float y, EUIMessages action) {
    if (g_player_hud && g_player_hud->pda_screen().Active()) {
        auto& screen = g_player_hud->pda_screen();
        if (action == WINDOW_RBUTTON_DOWN || action == WINDOW_RBUTTON_UP)
            screen.Focus(action == WINDOW_RBUTTON_DOWN);
        if (action == WINDOW_LBUTTON_DOWN)
            screen.Click();
    }
    inherited::OnMouseAction(x, y, action);
    return true;
}

void CUIPdaWnd::Draw() {
    if (g_player_hud && g_player_hud->pda_screen().Active()) {
        const Frect r = ScreenBounds();
        Frect uv;
        uv.set(r.x1 / UI_BASE_WIDTH, r.y1 / UI_BASE_HEIGHT,
               r.x2 / UI_BASE_WIDTH, r.y2 / UI_BASE_HEIGHT);
        UI().RenderFont();
        if (g_player_hud->pda_screen().Draw(uv, []() {
                CUIPdaWnd& wnd = CurrentGameUI()->PdaMenu();
                wnd.DrawContents();
                if (CurrentGameUI()->TopInputReceiver() == &wnd)
                    GetUICursor().DrawEmbedded();
                UI().RenderFont();
            }))
            return;
        // A missing camera or an unavailable render target must leave a usable
        // standard dialog, including unrestricted cursor and mouse input.
        g_player_hud->pda_screen().Close();
    }
    DrawContents();
}

void CUIPdaWnd::DrawContents() {
    inherited::Draw();
    DrawHint();
    UINoice->Draw(); // over all
}

void CUIPdaWnd::DrawHint() {
    if (m_pActiveDialog == pUITaskWnd) {
        pUITaskWnd->DrawHint();
    }
    //-	else if ( m_pActiveDialog == pUIFactionWarWnd )
    //-	{
    //		m_hint_wnd->Draw();
    //-	}
    else if (m_pActiveDialog == pUIRankingWnd) {
        pUIRankingWnd->DrawHint();
    } else if (m_pActiveDialog == pUILogsWnd) {
    }
    m_hint_wnd->Draw();
}

void CUIPdaWnd::UpdatePda() {
    pUILogsWnd->UpdateNews();

    if (m_pActiveDialog == pUITaskWnd) {
        pUITaskWnd->ReloadTaskInfo();
    }
}

void CUIPdaWnd::UpdateRankingWnd() { pUIRankingWnd->Update(); }

void CUIPdaWnd::Reset() {
    inherited::ResetAll();

    if (pUITaskWnd)
        pUITaskWnd->ResetAll();
    //-	if ( pUIFactionWarWnd )	pUITaskWnd->ResetAll();
    if (pUIRankingWnd)
        pUIRankingWnd->ResetAll();
    if (pUILogsWnd)
        pUILogsWnd->ResetAll();
}

void CUIPdaWnd::SetCaption(LPCSTR text) { m_caption->SetText(text); }

void RearrangeTabButtons(CUITabControl* pTab) {
    TABS_VECTOR* btn_vec = pTab->GetButtonsVector();
    TABS_VECTOR::iterator it = btn_vec->begin();
    TABS_VECTOR::iterator it_e = btn_vec->end();

    Fvector2 pos;
    pos.set((*it)->GetWndPos());
    float size_x;

    for (; it != it_e; ++it) {
        (*it)->SetWndPos(pos);
        (*it)->AdjustWidthToText();
        size_x = (*it)->GetWndSize().x + 30.0f;
        (*it)->SetWidth(size_x);
        pos.x += size_x - 6.0f;
    }

    pTab->SetWidth(pos.x + 5.0f);
    pos.x = pTab->GetWndPos().x - pos.x;
    pos.y = pTab->GetWndPos().y;
    pTab->SetWndPos(pos);
}

bool CUIPdaWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action) {
    if (is_binded(kACTIVE_JOBS, dik)) {
        if (WINDOW_KEY_PRESSED == keyboard_action)
            HideDialog();

        return true;
    }

    return inherited::OnKeyboardAction(dik, keyboard_action);
}
