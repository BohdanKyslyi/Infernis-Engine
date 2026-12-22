// DetailManager.cpp: implementation of the CDetailManager class.
#include "stdafx.h"
#include "DetailManager.h"
#include "cl_intersect.h"
#include "xrEngine/igame_persistent.h"
#include "xrEngine/environment.h"
#include "xrEngine/ssfx_console_vars.h"
#include <xmmintrin.h>
#if RENDER == R_R4
// Edited by Ivan Danko, 2026-11-18: FPS plan step 3 "grass on all cores" - the grass parts of
// "cpu_frame_stats 1" ( FP_GRASS_WAIT in Render below )
// Змінено (Ivan Danko, 2026-11-18): крок 3 плану FPS "трава на всіх ядрах" - частини трави для
// "cpu_frame_stats 1" ( FP_GRASS_WAIT у Render нижче )
#include "xrEngine/frame_parts.h"
#endif

const float dbgOffset = 0.f;
const int dbgItems = 128;

//--------------------------------------------------- Decompression
static int magic4x4[4][4] = {
    { 0, 14, 3, 13 }, { 11, 5, 8, 6 }, { 12, 2, 15, 1 }, { 7, 9, 4, 10 }
};

void bwdithermap(int levels, int magic[16][16]) {
    const float N = 255.0f / (levels - 1);
    const float magicfact = (N - 1) / 16.f;
    
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            for (int k = 0; k < 4; k++) {
                for (int l = 0; l < 4; l++) {
                    magic[4 * k + i][4 * l + j] = static_cast<int>(
                        0.5f + magic4x4[i][j] * magicfact + (magic4x4[k][l] / 16.f) * magicfact
                    );
                }
            }
        }
    }
}
//--------------------------------------------------- Decompression

void CDetailManager::SSwingValue::lerp(const SSwingValue& A, const SSwingValue& B, float f) {
    const float fi = 1.f - f;
    amp1 = fi * A.amp1 + f * B.amp1;
    amp2 = fi * A.amp2 + f * B.amp2;
    rot1 = fi * A.rot1 + f * B.rot1;
    rot2 = fi * A.rot2 + f * B.rot2;
    speed = fi * A.speed + f * B.speed;
}
//---------------------------------------------------

CDetailManager::CDetailManager() {
    dtFS = nullptr;
    dtSlots = nullptr;
    soft_Geom = nullptr;
    hw_Geom = nullptr;
    hw_BatchSize = 0;
    hw_VB = nullptr;
    hw_IB = nullptr;
    m_time_rot_1 = 0;
    m_time_rot_2 = 0;
    m_time_pos = 0;
    m_global_time_old = 0;
}

CDetailManager::~CDetailManager() {}

#ifndef _EDITOR
void CDetailManager::Load() {
    if (!FS.exist("$level$", "level.details")) {
        dtFS = nullptr;
        return;
    }

    string_path fn;
    FS.update_path(fn, "$level$", "level.details");
    dtFS = FS.r_open(fn);

    dtFS->r_chunk_safe(0, &dtH, sizeof(dtH));
    R_ASSERT(dtH.version == DETAIL_VERSION);
    u32 m_count = dtH.object_count;

    IReader* m_fs = dtFS->open_chunk(1);
    for (u32 m_id = 0; m_id < m_count; m_id++) {
        CDetail* dt = xr_new<CDetail>();
        IReader* S = m_fs->open_chunk(m_id);
        dt->Load(S);
        objects.push_back(dt);
        S->close();
    }
    m_fs->close();

    IReader* m_slots = dtFS->open_chunk(2);
    dtSlots = (DetailSlot*)m_slots->pointer();
    m_slots->close();

    for (u32 i = 0; i < 3; ++i)
        m_visibles[i].resize(objects.size());
    cache_Initialize();
#if RENDER == R_R4
    m_density_laid = ps_r__Detail_density; // the density the queued slots will be unpacked with
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b - a shadow pass's own lists, one per grass type, as m_visibles
    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - власні списки проходу тіні, по одному на тип трави, як m_visibles
    for (u32 i = 0; i < 3; ++i)
        m_shadow_lists[i].resize(objects.size());
    m_shadow_recs.clear();
    m_shadow_recs_frame = 0;
    m_draw_lists = m_visibles;
#endif

    bwdithermap(2, dither);

    if (UseVS())
        hw_Load();
    else
        soft_Load();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" - its GPU side for this level
    // ( xrRenderPC_R4\r4_grass_gpu.cpp; only with r__grass_gpu 1, DirectX 11 and every shader file in place )
    // Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" - її частина на GPU для цього рівня
    // ( xrRenderPC_R4\r4_grass_gpu.cpp; лише з r__grass_gpu 1, DirectX 11 і всіма файлами шейдерів на місці )
    gpu_Load();
#endif

    swing_desc[0].amp1 = pSettings->r_float("details", "swing_normal_amp1");
    swing_desc[0].amp2 = pSettings->r_float("details", "swing_normal_amp2");
    swing_desc[0].rot1 = pSettings->r_float("details", "swing_normal_rot1");
    swing_desc[0].rot2 = pSettings->r_float("details", "swing_normal_rot2");
    swing_desc[0].speed = pSettings->r_float("details", "swing_normal_speed");
    
    swing_desc[1].amp1 = pSettings->r_float("details", "swing_fast_amp1");
    swing_desc[1].amp2 = pSettings->r_float("details", "swing_fast_amp2");
    swing_desc[1].rot1 = pSettings->r_float("details", "swing_fast_rot1");
    swing_desc[1].rot2 = pSettings->r_float("details", "swing_fast_rot2");
    swing_desc[1].speed = pSettings->r_float("details", "swing_fast_speed");
}
#endif

void CDetailManager::Unload() {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" - its GPU side goes with the level
    // Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" - її частина на GPU йде разом із рівнем
    gpu_Unload();
#endif
    if (UseVS()) hw_Unload();
    else soft_Unload();

    for (auto* obj : objects) {
        obj->Unload();
        xr_delete(obj);
    }
    objects.clear();
    
    for (int i = 0; i < 3; ++i) {
        m_visibles[i].clear();
    }
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b - the shadow passes' records and lists go with the level
    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - записи й списки проходів тіней ідуть разом із рівнем
    for (int i = 0; i < 3; ++i)
        m_shadow_lists[i].clear();
    m_shadow_recs.clear();
    m_shadow_recs_frame = 0;
    m_draw_lists = m_visibles;
#endif
    
    if (dtFS) FS.r_close(dtFS);
}

extern ECORE_API float r_ssaDISCARD;
extern ECORE_API float ps_r__Detail_radius;

#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-06: FPS plan step 8c - the far grass thinning ( xrRender_console.cpp )
// Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - проріджування далекої трави ( xrRender_console.cpp )
extern ECORE_API float ps_r__detail_far_start;
extern ECORE_API float ps_r__detail_far_density;
extern ECORE_API float ps_r__detail_far_comp;
// Written by Ivan Danko, 2026-12-06: FPS plan step 8b - the grass in the shadow passes ( xrRender_console.cpp )
// Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - трава в проходах тіней ( xrRender_console.cpp )
extern ECORE_API int ps_r__detail_shadow_cull;

namespace {
// Written by Ivan Danko, 2026-12-06: FPS plan step 8c - a blade's own fixed number 0 .. 1 from its place ( a
// spatial hash of its position on a 1/16 m grid, then the MurmurHash3 finaliser ). The same blade gets the same
// number in every frame and after every unpack, so the thinning always takes the blades in one order ( no
// flicker ), and the numbers spread evenly over a field.
// Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - стале число травинки 0 .. 1 з її місця ( просторовий хеш
// її позиції на сітці 1/16 м, потім фіналізатор MurmurHash3 ). Та сама травинка має те саме число в кожному кадрі
// й після кожного розпакування, тож проріджування завжди бере травинки в одному порядку ( без мерехтіння ), а
// числа рівномірно розподілені по полю.
float far_blade_rand(float x, float z) {
    u32 h = (u32(iFloor(x * 16.f)) * 73856093u) ^ (u32(iFloor(z * 16.f)) * 19349663u);
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return float(h >> 8) * (1.f / 16777216.f);
}
} // namespace
#endif

void CDetailManager::UpdateVisibleM() {
    Fvector EYE = RDEVICE.vCameraPosition_saved;

    CFrustum View;
    View.CreateFromMatrix(RDEVICE.mFullTransform_saved, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    // Кешування констант для зменшення навантаження у циклі
    // Screen Space Shaders: grass draw distance ( r__detail_radius ).
    // The cache geometry is fixed at compile time ( dm_size in DetailManager.h ), so this can only
    // shorten the radius the cache already holds, never extend it - hence the clamp to dm_fade.
    // Slots past it take the "hidden" branch below, so their blades fade back in when the player
    // walks closer instead of popping into view. fade_range follows fade_limit, which means the
    // shrink curve stretches to whatever radius is set: at the full 152 m a blade stays tall far
    // out, at 48 m it shrinks as fast as stock Call of Pripyat did.
#if RENDER == R_R4
    // With SSS switched off ( ssfx_session_enable ) the game's own distance: Infernis built its
    // grass cache for 48 m ( dm_size 24, DetailManager.h:25 ) and faded a blade over all of it.
    float _detail_radius = ssfx_session_enable ? ps_r__Detail_radius : 2 * 24 - 0.5f;
    clamp(_detail_radius, 8.0f, dm_fade);
    const float fade_limit = _detail_radius * _detail_radius;
#else
    // The other renderers: the game's own line, Infernis DetailManager.cpp:141 ( dm_size is the
    // game's 24 there, DetailManager.h ).
    const float fade_limit = dm_fade * dm_fade;
#endif
    const float fade_start = 1.f; // 1.f * 1.f
    const float fade_range = fade_limit - fade_start;
    const float r_ssaCHEAP = 16.f * r_ssaDISCARD;
    const u32 dwCC = dm_cache1_count * dm_cache1_count;
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8c "far grass thinning" ( our own culling design, his "да"
    // 2026-12-06 ). From r__detail_far_start to the edge of the grass radius the share of the blades kept falls
    // smoothly ( smoothstep ) from all of them to r__detail_far_density. Each blade has its own fixed number
    // ( far_blade_rand ); a slot keeps the blades whose number is below its limit, so the same blades always go
    // first and nothing flickers. A blade near the limit shrinks to nothing before it goes ( over far_band ), so
    // none pops. The kept far blades are drawn wider ( r__detail_far_comp, SlotItem::width_k ), not taller: the
    // gaps close and the far grass hides no more of an NPC than before. Fewer blades in every pass that draws
    // these lists ( the main view, the sun and lamp shadow maps, the 3D scope lens ). While the 3D scope lens draws
    // the grass the thinning is off ( his choice "б" ): the lens shows the far grass magnified. Works with and
    // without SSS ( without SSS the grass radius is 47.5 m, so little changes there ). The limit is worked out only
    // when a slot is ( every 15 .. 30 frames ); another state or value works every slot out again at once.
    // Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS "проріджування далекої трави" ( наша власна система
    // відсікання, його "да" 2026-12-06 ). Від r__detail_far_start до краю радіуса трави частка травинок, що
    // лишаються, плавно ( smoothstep ) падає від усіх до r__detail_far_density. Кожна травинка має своє стале
    // число ( far_blade_rand ); комірка лишає травинки, чиє число менше за її межу, тож першими завжди йдуть ті самі
    // травинки й нічого не мерехтить. Травинка біля межі зменшується до нуля, перш ніж зникнути ( у смузі
    // far_band ), тож жодна не з'являється різко. Далекі травинки, що лишилися, малюються ширшими
    // ( r__detail_far_comp, SlotItem::width_k ), а не вищими: проміжки закриваються, а далека трава ховає NPC не
    // більше, ніж раніше. Менше травинок у кожному проході, що малює ці списки ( основний вид, карти тіней сонця й
    // ламп, лінза 3D-прицілу ). Поки лінза 3D-прицілу малює траву, проріджування вимкнене ( його вибір "б" ):
    // лінза показує далеку траву збільшеною. Працює з SSS і без нього ( без SSS радіус трави 47,5 м, тож там
    // змінюється мало ). Межа рахується лише тоді, коли рахується комірка ( кожні 15 .. 30 кадрів ); інший стан або
    // значення одразу перераховує всі комірки.
    const u32 far_lens_frame = m_far_lens_frame.load(std::memory_order_relaxed);
    const bool far_lens = far_lens_frame && RDEVICE.dwFrame - far_lens_frame <= 2;
    const float far_start = ps_r__detail_far_start;
    const float far_density = ps_r__detail_far_density;
    const float far_comp = ps_r__detail_far_comp;
    const bool far_on = !far_lens && far_density < 1.f && far_start < _detail_radius;
    if (far_on != m_far_on ||
        (far_on && (far_start != m_far_used[0] || far_density != m_far_used[1] || far_comp != m_far_used[2]))) {
        m_far_on = far_on;
        m_far_used[0] = far_start;
        m_far_used[1] = far_density;
        m_far_used[2] = far_comp;
        for (Slot& slot : cache_pool)
            slot.frame = 0; // every slot is worked out again when it is next seen
    }
    const float far_range_rcp = far_on ? 1.f / (_detail_radius - far_start) : 0.f;
    constexpr float far_band = 0.1f; // the share over which a blade near the limit shrinks to nothing

    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b "grass in the shadow passes" - this frame's records for the
    // shadow passes ( DetailManager.h, m_shadow_recs ): written only while a shadow pass can draw grass ( SSS on,
    // r__enable_grass_shadow on ) and r__detail_shadow_cull is 1; otherwise there are none and every pass takes m_visibles
    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS "трава в проходах тіней" - записи цього кадру для проходів
    // тіней ( DetailManager.h, m_shadow_recs ): пишуться лише тоді, коли прохід тіні може малювати траву ( SSS увімкнено,
    // r__enable_grass_shadow увімкнено ) і r__detail_shadow_cull = 1; інакше їх немає, і кожен прохід бере m_visibles
    const bool shadow_recs =
        ps_r__detail_shadow_cull && ssfx_session_enable && psDeviceFlags2.test(rsGrassShadow);
    m_shadow_recs.clear();
    m_shadow_recs_frame = 0;
    m_shadow_recs_far = 0.f;
#endif

    RDEVICE.Statistic->RenderDUMP_DT_VIS.Begin();
    
    for (int _mz = 0; _mz < dm_cache1_line; _mz++) {
        for (int _mx = 0; _mx < dm_cache1_line; _mx++) {
            CacheSlot1& MS = cache_level1[_mz][_mx];
            if (MS.empty) continue;
            
            u32 mask = 0xff;
            u32 res = View.testSAABB(MS.vis.sphere.P, MS.vis.sphere.R, MS.vis.box.data(), mask);
            if (fcvNone == res) continue; 

            for (u32 _i = 0; _i < dwCC; _i++) {
                Slot& S = *(*MS.slots[_i]);

                if (S.empty) continue;

                if (fcvPartial == res) {
                    u32 _mask = mask;
                    if (fcvNone == View.testSAABB(S.vis.sphere.P, S.vis.sphere.R, S.vis.box.data(), _mask)) {
                        continue; 
                    }
                }
#ifndef _EDITOR
                if (!RImplementation.HOM.visible(S.vis)) continue; 
#endif

                if (RDEVICE.dwFrame > S.frame) {
                    float dist_sq = EYE.distance_to_sqr(S.vis.sphere.P);
#if RENDER == R_R4
                    // Screen Space Shaders. Monolith DetailManager.cpp:353-357: a slot that leaves
                    // fade range is marked, so its blades fade back in from nothing when it returns
                    // instead of popping into view at full opacity.
                    if (dist_sq > fade_limit) {
                        S.hidden = true;
                        continue;
                    }
#else
                    if (dist_sq > fade_limit) continue;
#endif

                    float alpha = (dist_sq < fade_start) ? 0.f : (dist_sq - fade_start) / fade_range;
                    float alpha_i = 1.f - alpha;
                    float dist_sq_rcp = 1.f / dist_sq;
#if RENDER == R_R4
                    // Written by Ivan Danko, 2026-12-06: FPS plan step 8c - this slot's share of the blades kept
                    // ( far_keep ), the number a blade must stay below ( far_limit ) and the width of the kept
                    // ones ( far_width ); far_limit 2 = above every blade's number: all of them kept
                    // Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - частка травинок цієї комірки, що
                    // лишаються ( far_keep ), число, нижче за яке має бути травинка ( far_limit ), і ширина тих,
                    // що лишилися ( far_width ); far_limit 2 = вище за число будь-якої травинки: лишаються всі
                    float far_limit = 2.f, far_width = 1.f;
                    if (far_on) {
                        float t = (std::sqrt(dist_sq) - far_start) * far_range_rcp;
                        if (t > 0.f) {
                            if (t > 1.f)
                                t = 1.f;
                            const float far_keep = 1.f - t * t * (3.f - 2.f * t) * (1.f - far_density);
                            far_limit = far_keep * (1.f + far_band);
                            far_width = 1.f + far_comp * (1.f / far_keep - 1.f);
                        }
                    }
#endif

                    S.frame = RDEVICE.dwFrame + Random.randI(15, 30);
#if RENDER == R_R4
                    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b - every blade kept below gets this distance as
                    // its "distance"; the shadow passes' records read it from here ( Slot::dist_laid )
                    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - кожна травинка, що лишається нижче, отримує
                    // цю відстань як свою "distance"; записи для проходів тіней читають її звідси ( Slot::dist_laid )
                    S.dist_laid = dist_sq;
#endif
                    
                    for (int sp_id = 0; sp_id < dm_obj_in_slot; sp_id++) {
                        SlotPart& sp = S.G[sp_id];
                        if (sp.id == DetailSlot::ID_Empty) continue;

                        // The donor calls clear_not_free() here; in this engine xr_vector is
                        // std::vector, whose clear() already keeps the capacity, so clear() is the
                        // same operation under a different name.
                        sp.r_items[0].clear();
                        sp.r_items[1].clear();
                        sp.r_items[2].clear();

                        const float R = objects[sp.id]->bv_sphere.R;
                        const float Rq_drcp = R * R * dist_sq_rcp;

                        // Screen Space Shaders. The body of this loop is the donor's - Monolith
                        // DetailManager.cpp:376-403. It records the distance and the slot centre
                        // that the grass shader fades a blade against, drives the blade's own
                        // opacity, and honours r__no_scale_on_fade. The range-based form around it
                        // is this engine's and does exactly what the donor's pointer walk does.
                        for (auto* item : sp.items) {
                            SlotItem& Item = *item;
                            // Screen Space Shaders: grass height ( r__detail_height ).
                            // See the note in DetailManager_Decompress.cpp for why it is applied
                            // here and not where the donor applies it. The only thing left behind
                            // is the slot bounding box, which the decompressor still builds for
                            // height 1.0 - about a metre of slack on a 2x2 m patch of grass, far
                            // too little to change what the frustum or the occluder culls. ssa
                            // below is computed from this scale, so taller blades survive the
                            // distance cull exactly as they should.
#if RENDER == R_R4
                            // With SSS switched off ( ssfx_session_enable ) the game's own two
                            // lines, Infernis DetailManager.cpp:196-197: no grass height, and a
                            // blade always shrinks as it fades ( no r__no_scale_on_fade ).
                            float scale, ssa;
                            if (ssfx_session_enable) {
                                scale = psDeviceFlags2.test(rsNoScale)
                                            ? (Item.scale_calculated =
                                                   Item.scale * ps_r__Detail_height)
                                            : (Item.scale_calculated =
                                                   Item.scale * ps_r__Detail_height * alpha_i);
                                ssa = psDeviceFlags2.test(rsNoScale) ? scale
                                                                     : scale * scale * Rq_drcp;
                            } else {
                                scale = Item.scale_calculated = Item.scale * alpha_i;
                                ssa = scale * scale * Rq_drcp;
                            }
#else
                            // The other renderers: the game's own two lines, Infernis
                            // DetailManager.cpp:196-197.
                            float scale = Item.scale_calculated = Item.scale * alpha_i;
                            float ssa = scale * scale * Rq_drcp;
#endif
                            if (ssa < r_ssaDISCARD) {
                                Item.alpha_target = 0;
                                continue;
                            }
#if RENDER == R_R4
                            // Written by Ivan Danko, 2026-12-06: FPS plan step 8c - a blade whose own number is
                            // not below the slot's limit is not drawn; one just below it shrinks; the kept ones
                            // get the slot's width
                            // Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - травинка, чиє число не менше
                            // за межу комірки, не малюється; та, що трохи нижче, зменшується; ті, що лишилися,
                            // отримують ширину комірки
                            Item.width_k = 1.f;
                            if (far_limit < 2.f) {
                                const float far_left =
                                    (far_limit - far_blade_rand(Item.mRotY._41, Item.mRotY._43)) *
                                    (1.f / far_band);
                                if (far_left <= 0.f) {
                                    Item.alpha_target = 0;
                                    continue;
                                }
                                if (far_left < 1.f)
                                    Item.scale_calculated *= far_left;
                                Item.width_k = far_width;
                            }
#endif
                            u32 vis_id = 0;
                            if (ssa > r_ssaCHEAP)
                                vis_id = Item.vis_ID;

                            sp.r_items[vis_id].push_back(item);

                            if (S.hidden) {
                                Item.alpha = 0;
                                S.hidden = false;
                            }
                            Item.alpha_target = 1;
                            Item.distance = dist_sq;
                            Item.position = S.vis.sphere.P;
                        }
                    }
                }
                
                for (int sp_id = 0; sp_id < dm_obj_in_slot; sp_id++) {
                    SlotPart& sp = S.G[sp_id];
                    if (sp.id == DetailSlot::ID_Empty) continue;
                    
                    if (!sp.r_items[0].empty()) m_visibles[0][sp.id].push_back(&sp.r_items[0]);
                    if (!sp.r_items[1].empty()) m_visibles[1][sp.id].push_back(&sp.r_items[1]);
                    if (!sp.r_items[2].empty()) m_visibles[2][sp.id].push_back(&sp.r_items[2]);
#if RENDER == R_R4
                    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b - a record for each list just given to the main
                    // view, in the same order ( shadow_recs above )
                    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - запис для кожного списку, щойно відданого
                    // основному виду, у тому самому порядку ( shadow_recs вище )
                    if (shadow_recs) {
                        for (u32 v = 0; v < 3; ++v) {
                            if (sp.r_items[v].empty())
                                continue;
                            m_shadow_recs.push_back(
                                {&sp.r_items[v], v, sp.id, S.dist_laid, S.vis.sphere.P.x, S.vis.sphere.P.z});
                            if (S.dist_laid > m_shadow_recs_far)
                                m_shadow_recs_far = S.dist_laid;
                        }
                    }
#endif
                }
            }
        }
    }
    RDEVICE.Statistic->RenderDUMP_DT_VIS.End();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8b - the records belong to this frame ( hw_Render checks it )
    // Створено (Ivan Danko, 2026-12-06): крок 8б плану FPS - записи належать цьому кадру ( hw_Render це перевіряє )
    if (shadow_recs)
        m_shadow_recs_frame = RDEVICE.dwFrame;
#endif
}

// Screen Space Shaders. Monolith DetailManager.cpp:490-512. Called once at the end of the frame:
// it puts the fade distance back to "no fade" after a shadow pass has moved it, and, when grass
// shadows are on, empties the visibility lists that the shadow passes deliberately left filled so
// the same blades could be drawn again into each shadow map.
void CDetailManager::details_clear() {
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" - the end of the frame for its GPU
    // side ( the blades drawn, for "cpu_frame_stats 1" )
    // Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" - кінець кадру для її частини на GPU
    // ( намальовані травинки для "cpu_frame_stats 1" )
    gpu_FrameEnd();
#endif
    // Disable fade, next render will be scene
    fade_distance = 99999;

#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-12-07: with SSS the lists are emptied here for ssfx_grass_shadows.x <= 0 too. With SSS
    // r2_sun_details no longer counts ( dx10DetailManager_VS.cpp ): while the sun is on the main view keeps the lists,
    // and only a pass that draws grass into the sun's shadow empties them. When none does ( the old sun mode
    // r2_shadow_cascede_old draws grass only with r2_sun_details on, r2_R_sun.cpp:997-998; a sun cascade with nothing
    // to draw skips it, r2_R_sun.cpp:1351 ), UpdateVisibleM would add the next frame's lists to the old ones
    // ( push_back, DetailManager.cpp:459-461 ) every frame. Lists already empty: nothing changes.
    // Змінено (Ivan Danko, 2026-12-07): з SSS списки спорожнюються тут і для ssfx_grass_shadows.x <= 0. З SSS
    // r2_sun_details більше не враховується ( dx10DetailManager_VS.cpp ): поки сонце є, основний вид лишає списки,
    // і спорожнює їх лише прохід, що малює траву в тінь сонця. Коли такого немає ( старий режим сонця
    // r2_shadow_cascede_old малює траву лише з увімкненим r2_sun_details, r2_R_sun.cpp:997-998; каскад сонця, якому
    // нічого малювати, пропускає її, r2_R_sun.cpp:1351 ), UpdateVisibleM щокадру додавав би списки наступного кадру
    // до старих ( push_back, DetailManager.cpp:459-461 ). Списки вже порожні: нічого не змінюється.
    if (ps_ssfx_grass_shadows.x <= 0 && !ssfx_session_enable)
        return;
#else
    if (ps_ssfx_grass_shadows.x <= 0)
        return;
#endif

    for (u32 x = 0; x < 3; x++) {
        vis_list& list = m_visibles[x];

        for (u32 O = 0; O < objects.size(); O++) {
            xr_vector<SlotItemVec*>& vis = list[O];
            if (!vis.empty()) {
                // Donor: clear_not_free(). Here xr_vector is std::vector and clear() keeps the
                // capacity, which is what that name means.
                vis.clear();
            }
        }
    }
}

void CDetailManager::Render() {
#ifndef _EDITOR
    if (!dtFS || !psDeviceFlags.is(rsDetails)) return;
#endif

#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-18: FPS plan step 3 "grass on all cores" - "cpu_frame_stats 1":
    // the wait for the grass calculation ( MT_CALC: done on the second thread, or here )
    // Змінено (Ivan Danko, 2026-11-18): крок 3 плану FPS "трава на всіх ядрах" - "cpu_frame_stats 1":
    // очікування розрахунку трави ( MT_CALC: виконаний у другому потоці або тут )
    // Written by Ivan Danko, 2026-12-06: FPS plan step 8c - the 3D scope lens draws the grass in this frame: the
    // far grass thinning is off while it does ( UpdateVisibleM, his choice "б" ); set before MT_SYNC, so a
    // calculation that runs here already knows it
    // Створено (Ivan Danko, 2026-12-06): крок 8в плану FPS - лінза 3D-прицілу малює траву в цьому кадрі: поки вона
    // це робить, проріджування далекої трави вимкнене ( UpdateVisibleM, його вибір "б" ); задано перед MT_SYNC, тож
    // розрахунок, що виконується тут, уже це знає
    if (RDEVICE.scopeLensPass)
        m_far_lens_frame.store(RDEVICE.dwFrame, std::memory_order_relaxed);
    const u64 mt_wait = frame_part_begin();
    MT_SYNC();
    if (mt_wait)
        frame_part_add(FP_GRASS_WAIT, frame_part_now() - mt_wait);
#else
    MT_SYNC();
#endif

    RDEVICE.Statistic->RenderDUMP_DT_Render.Begin();

#ifndef _EDITOR
    float factor = g_pGamePersistent->Environment().wind_strength_factor;
#else
    float factor = 0.3f;
#endif
    swing_current.lerp(swing_desc[0], swing_desc[1], factor);

    RCache.set_CullMode(CULL_NONE);
    RCache.set_xform_world(Fidentity);
    
    if (UseVS()) hw_Render();
    else soft_Render();
    
    RCache.set_CullMode(CULL_CCW);
    RDEVICE.Statistic->RenderDUMP_DT_Render.End();
    
    m_frame_rendered.store(RDEVICE.dwFrame, std::memory_order_release);
}

void __stdcall CDetailManager::MT_CALC() {
#ifndef _EDITOR
    if (!RImplementation.Details || !dtFS || !psDeviceFlags.is(rsDetails)) return;
#endif

    std::lock_guard<std::recursive_mutex> lock(MT);
    
    if (m_frame_calc.load(std::memory_order_acquire) != RDEVICE.dwFrame) {
        if ((m_frame_rendered.load(std::memory_order_acquire) + 1) == RDEVICE.dwFrame) {
            Fvector EYE = RDEVICE.vCameraPosition_saved;

            int s_x = iFloor(EYE.x / dm_slot_size + 0.5f);
            int s_z = iFloor(EYE.z / dm_slot_size + 0.5f);

            RDEVICE.Statistic->RenderDUMP_DT_Cache.Begin();
#if RENDER == R_R4
            // Grass density at once, as the grass height ( user 2026-11-04; beyond the donor, which
            // takes r__detail_density at the next level load only, its DetailManager.cpp:100 ):
            // with SSS another slider value lays the cached grass out again, the way Load() does,
            // under the lock cache_Update runs under. Without SSS it waits for the next level load.
            if (ssfx_session_enable && m_density_laid != ps_r__Detail_density) {
                m_density_laid = ps_r__Detail_density;
                cache_Initialize();
            }
#endif
            cache_Update(s_x, s_z, EYE, dm_max_decompress);
            RDEVICE.Statistic->RenderDUMP_DT_Cache.End();
#if RENDER == R_R4
            // Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU"
            // ( xrRenderPC_R4\r4_grass_gpu.cpp ). The cache is updated as before ( the slots tasked and unpacked
            // above are marked for the GPU side ). On the GPU way the visibility below is not worked out on the CPU:
            // the compute passes of each pass of the frame do it.
            // Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU"
            // ( xrRenderPC_R4\r4_grass_gpu.cpp ). Кеш оновлюється як раніше ( комірки, взяті в роботу й розпаковані
            // вище, позначаються для частини на GPU ). На шляху GPU видимість нижче не рахується на CPU: це роблять
            // обчислювальні проходи кожного проходу кадру.
            gpu_Mode();
            if (m_gpu_mode) {
                m_frame_calc.store(RDEVICE.dwFrame, std::memory_order_release);
                return;
            }
#endif

#if RENDER == R_R4
            // Written by Ivan Danko, 2026-11-18: FPS plan step 3 "grass on all cores" - did the
            // visibility lists keep entries since the last frame? They are emptied after each draw or
            // at the frame's end ( dx10DetailManager_VS.cpp, details_clear ); a list left in them would
            // stand in them twice after the fill below, so such a frame is drawn the old way
            // ( m_mt_lists_stale, DetailManager.h ).
            // Створено (Ivan Danko, 2026-11-18): крок 3 плану FPS "трава на всіх ядрах" - чи лишилися
            // в списках видимості записи з минулого кадру? Вони спорожняються після кожного малювання
            // або в кінці кадру ( dx10DetailManager_VS.cpp, details_clear ); список, що лишився в них,
            // стояв би там двічі після заповнення нижче, тож такий кадр малюється по-старому
            // ( m_mt_lists_stale, DetailManager.h ).
            m_mt_lists_stale = false;
            for (u32 v = 0; v < 3 && !m_mt_lists_stale; ++v)
                for (const auto& vis : m_visibles[v])
                    if (!vis.empty()) {
                        m_mt_lists_stale = true;
                        break;
                    }
#endif
            UpdateVisibleM();
            m_frame_calc.store(RDEVICE.dwFrame, std::memory_order_release);
        }
    }
}