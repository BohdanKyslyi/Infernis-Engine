#include "stdafx.h"
#include "player_hud_backpack.h"

#include "Actor.h"
#include "Inventory.h"
#include "NoirInventorySlots.h"
#include "../xrEngine/bone.h"
#include "../xrEngine/vis_common.h"
#include "xrRender/Kinematics.h"

CBackpackHudVisual::CBackpackHudVisual(LPCSTR visual_line, bool hud_visual)
    : m_visual_line(visual_line), m_hud_visual(hud_visual) {}

CBackpackHudVisual::~CBackpackHudVisual() { Clear(); }

void CBackpackHudVisual::InvalidateBoneMap() {
    m_source = nullptr;
    m_bone_map.clear();
}

void CBackpackHudVisual::Clear() {
    if (m_model) {
        IRenderVisual* visual = m_model->dcast_RenderVisual();
        ::Render->model_Delete(visual);
        m_model = nullptr;
    }
    m_item_section = nullptr;
    m_visual_name = nullptr;
    m_default_visibility = 0;
    InvalidateBoneMap();
}

void CBackpackHudVisual::UpdateModel(CActor* actor) {
    CInventoryItem* item = actor && NoirInventorySlots::BackpackEnabled()
        ? actor->inventory().ItemFromSlot(BACKPACK_SLOT) : nullptr;
    const shared_str section = item ? item->object().cNameSect() : shared_str();
    if (section == m_item_section)
        return;

    Clear();
    m_item_section = section;
    if (!section.size() || !pSettings || !pSettings->line_exist(section, m_visual_line))
        return;

    LPCSTR configured = pSettings->r_string(section, m_visual_line);
    if (!configured || !configured[0] || !stricmp(configured, "none"))
        return;
    if (xr_strlen(configured) + 5 >= sizeof(string_path)) {
        Msg("! Backpack %s: visual path in [%s] is too long", m_visual_line, section.c_str());
        return;
    }

    string_path model_name;
    if (strext(configured))
        xr_strcpy(model_name, configured);
    else
        strconcat(sizeof(model_name), model_name, configured, ".ogf");

    string_path resolved;
    if (!FS.exist(resolved, "$game_meshes$", model_name)) {
        Msg("! Backpack %s: visual [%s] from [%s] was not found", m_visual_line,
            model_name, section.c_str());
        return;
    }

    const bool was_hud_loading = ::Render->hud_loading;
    ::Render->hud_loading = m_hud_visual;
    IRenderVisual* visual = ::Render->model_Create(model_name);
    ::Render->hud_loading = was_hud_loading;
    m_model = visual ? visual->dcast_PKinematics() : nullptr;
    if (!m_model) {
        if (visual)
            ::Render->model_Delete(visual);
        Msg("! Backpack %s: visual [%s] from [%s] is not skeletal", m_visual_line,
            model_name, section.c_str());
        return;
    }

    m_visual_name = model_name;
    m_default_visibility = m_model->LL_GetBonesVisible();
    m_bind_bounds = visual->getVisData().box;
    Msg("* Backpack %s: loaded visual [%s] from [%s]", m_visual_line,
        model_name, section.c_str());
}

bool CBackpackHudVisual::BindSkeleton(IKinematics* source) {
    if (m_source == source)
        return !m_bone_map.empty();

    InvalidateBoneMap();
    m_source = source;
    const u16 count = m_model->LL_BoneCount();
    if (!count || count > 64) {
        Msg("! Backpack %s: visual [%s] has an invalid bone count [%u]",
            m_visual_line, m_visual_name.c_str(), u32(count));
        return false;
    }

    m_bone_map.reserve(count);
    for (u16 bone = 0; bone < count; ++bone) {
        LPCSTR name = m_model->LL_BoneName_dbg(bone);
        const u16 source_bone = name ? source->LL_BoneID(name) : BI_NONE;
        if (source_bone >= source->LL_BoneCount()) {
            m_bone_map.clear();
            Msg("! Backpack %s: bone [%s] from [%s] is missing in the source skeleton",
                m_visual_line, name ? name : "", m_visual_name.c_str());
            return false;
        }
        m_bone_map.push_back(source_bone);
    }
    return true;
}

void CBackpackHudVisual::Render(CActor* actor, IKinematics* source, Fmatrix& transform) {
    UpdateModel(actor);
    if (!m_model || !source || !BindSkeleton(source))
        return;

    // Hidden upper-body branches of the legs must stay hidden on the wearable.
    u64 visibility = m_default_visibility;
    for (u16 bone = 0; bone < m_bone_map.size(); ++bone) {
        if (!source->LL_GetBoneVisible(m_bone_map[bone]))
            visibility &= ~(u64(1) << bone);
    }
    if (!visibility)
        return;
    if (visibility != m_model->LL_GetBonesVisible())
        m_model->LL_SetBonesVisible(visibility);

    // Calculate first so add_Visual() cannot overwrite the copied pose in this
    // frame. Use this wearable's inverse bind matrices for its own geometry.
    m_model->CalculateBones_Invalidate();
    m_model->CalculateBones(TRUE);
    for (u16 bone = 0; bone < m_bone_map.size(); ++bone) {
        CBoneInstance& target = m_model->LL_GetBoneInstance(bone);
        target.mTransform.set(source->LL_GetBoneInstance(m_bone_map[bone]).mTransform);
        target.mRenderTransform.mul_43(target.mTransform, m_model->LL_GetData(bone).m2b_transform);
    }

    vis_data& bounds = m_model->dcast_RenderVisual()->getVisData();
    bounds.box = m_bind_bounds;
    bounds.box.merge(source->dcast_RenderVisual()->getVisData().box);
    bounds.box.getsphere(bounds.sphere.P, bounds.sphere.R);
    ::Render->set_Transform(&transform);
    ::Render->add_Visual(m_model->dcast_RenderVisual());
}
