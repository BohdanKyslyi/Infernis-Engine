// HOM.cpp: implementation of the CHOM class.
#include "stdafx.h"
#include "HOM.h"
#include "occRasterizer.h"
#include "xrEngine/GameFont.h"
#include "dxRenderDeviceRender.h"
#include <algorithm> 
#include <cmath>
#if RENDER == R_R4
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - r4_occ_fine_frame ( CHOM::Render )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - r4_occ_fine_frame ( CHOM::Render )
#include "r4_occ_ruler.h"
#endif

float psOSSR = 0.001f;

void __stdcall CHOM::MT_RENDER() {
    std::lock_guard<std::recursive_mutex> lock(MT);
    bool b_main_menu_is_active = (g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive());
    
    // Безпечне атомарне читання
    if (MT_frame_rendered.load(std::memory_order_acquire) != Device.dwFrame && !b_main_menu_is_active) {
        CFrustum ViewBase;
#if RENDER == R_R4
        // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the frame's main view, saved by the
        // device before the drawing starts: this runs on the second thread while the 3D scope lens
        // pass may already have set Device.mFullTransform to the lens view.
        // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - основний вид кадру, збережений
        // пристроєм до початку малювання: це працює в другому потоці, коли прохід лінзи 3D-прицілу
        // може вже встановити в Device.mFullTransform вид лінзи.
        ViewBase.CreateFromMatrix(Device.mFullTransform_saved, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
#else
        ViewBase.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
#endif
        Enable();
        Render(ViewBase);
    }
}

CHOM::CHOM() {
#ifdef DEBUG
    Device.seqRender.Add(this, REG_PRIORITY_LOW - 1000);
#endif
}

CHOM::~CHOM() {
#ifdef DEBUG
    Device.seqRender.Remove(this);
#endif
}

#pragma pack(push, 4)
struct HOM_poly {
    Fvector v1, v2, v3;
    u32 flags;
};
#pragma pack(pop)

inline float Area(const Fvector& v0, const Fvector& v1, const Fvector& v2) {
    const float e1 = v0.distance_to(v1);
    const float e2 = v0.distance_to(v2);
    const float e3 = v1.distance_to(v2);

    const float p = (e1 + e2 + e3) * 0.5f;
    return std::sqrt(p * (p - e1) * (p - e2) * (p - e3));
}

void CHOM::Load() {
    std::lock_guard<std::recursive_mutex> lock(MT);
    string_path fName;
    FS.update_path(fName, "$level$", "level.hom");
    if (!FS.exist(fName)) {
        Msg(" WARNING: Occlusion map '%s' not found.", fName);
        return;
    }
    Msg("* Loading HOM: %s", fName);

    IReader* fs = FS.r_open(fName);
    IReader* S = fs->open_chunk(1);

    CDB::Collector CL;
    while (!S->eof()) {
        HOM_poly P;
        S->r(&P, sizeof(P));
        CL.add_face_packed_D(P.v1, P.v2, P.v3, P.flags, 0.01f);
    }

    xr_vector<u32> adjacency;
    CL.calc_adjacency(adjacency);

    m_pTris = xr_alloc<occTri>(static_cast<u32>(CL.getTS()));
    for (u32 it = 0; it < CL.getTS(); ++it) {
        CDB::TRI& clT = CL.getT()[it];
        occTri& rT = m_pTris[it];
        Fvector& v0 = CL.getV()[clT.verts[0]];
        Fvector& v1 = CL.getV()[clT.verts[1]];
        Fvector& v2 = CL.getV()[clT.verts[2]];
        
        rT.adjacent[0] = (0xffffffff == adjacency[3 * it + 0]) ? reinterpret_cast<occTri*>(-1) : (m_pTris + adjacency[3 * it + 0]);
        rT.adjacent[1] = (0xffffffff == adjacency[3 * it + 1]) ? reinterpret_cast<occTri*>(-1) : (m_pTris + adjacency[3 * it + 1]);
        rT.adjacent[2] = (0xffffffff == adjacency[3 * it + 2]) ? reinterpret_cast<occTri*>(-1) : (m_pTris + adjacency[3 * it + 2]);
        
        rT.flags = clT.dummy;
        rT.area = Area(v0, v1, v2);
        
        if (rT.area < EPS_L) {
            Msg("! Invalid HOM triangle (%f,%f,%f)-(%f,%f,%f)-(%f,%f,%f)", VPUSH(v0), VPUSH(v1), VPUSH(v2));
        }
        rT.plane.build(v0, v1, v2);
        rT.skip = 0;
        rT.center.add(v0, v1).add(v2).div(3.f);
    }

    m_pModel = xr_new<CDB::MODEL>();
    m_pModel->build(CL.getV(), static_cast<int>(CL.getVS()), CL.getT(), static_cast<int>(CL.getTS()));
    bEnabled = TRUE;
    S->close();
    FS.r_close(fs);
}

void CHOM::Unload() {
    // MT_RENDER works on m_pModel/m_pTris in another thread: wait for it before freeing
    std::lock_guard<std::recursive_mutex> lock(MT);
    xr_delete(m_pModel);
    xr_free(m_pTris);
    bEnabled = FALSE;
}

void CHOM::Render_DB(CFrustum& base) {
    const float view_dim = occ_dim_0;
    const Fmatrix m_viewport = {
        view_dim / 2.f, 0.0f, 0.0f, 0.0f, 
        0.0f, -view_dim / 2.f, 0.0f, 0.0f,           
        0.0f, 0.0f, 1.0f, 0.0f, 
        view_dim / 2.f, view_dim / 2.f, 0.0f, 1.0f
    };
    const Fmatrix m_viewport_01 = {
        0.5f, 0.0f, 0.0f, 0.0f, 
        0.0f, -0.5f, 0.0f, 0.0f,      
        0.0f, 0.0f, 1.0f, 0.0f, 
        0.5f, 0.5f, 0.0f, 1.0f
    };
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the frame's main view ( see MT_RENDER )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - основний вид кадру ( див. MT_RENDER )
    m_xform.mul(m_viewport, Device.mFullTransform_saved);
    m_xform_01.mul(m_viewport_01, Device.mFullTransform_saved);
#else
    m_xform.mul(m_viewport, Device.mFullTransform);
    m_xform_01.mul(m_viewport_01, Device.mFullTransform);
#endif

    xrc.frustum_options(0);
    xrc.frustum_query(m_pModel, base);
    if (0 == xrc.r_count()) return;

    CDB::RESULT* it = xrc.r_begin();
    CDB::RESULT* end = xrc.r_end();
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the frame's main view ( see MT_RENDER )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - основний вид кадру ( див. MT_RENDER )
    Fvector COP = Device.vCameraPosition_saved;
#else
    Fvector COP = Device.vCameraPosition;
#endif

    // МАКСИМАЛЬНА ОПТИМІЗАЦІЯ: C++11 Лямбди замість важких функторів
    end = std::remove_if(it, end, [this](const CDB::RESULT& res) {
        return m_pTris[res.id].skip > Device.dwFrame;
    });
    
    std::sort(it, end, [this, &COP](const CDB::RESULT& a, const CDB::RESULT& b) {
        return COP.distance_to_sqr(m_pTris[a.id].center) < COP.distance_to_sqr(m_pTris[b.id].center);
    });

    CFrustum clip;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the frame's main view ( see MT_RENDER )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - основний вид кадру ( див. MT_RENDER )
    clip.CreateFromMatrix(Device.mFullTransform_saved, FRUSTUM_P_NEAR);
#else
    clip.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_NEAR);
#endif
    sPoly src, dst;
    const u32 _frame = Device.dwFrame;
    
#ifdef DEBUG
    tris_in_frame = xrc.r_count();
    tris_in_frame_visible = 0;
#endif

    for (; it != end; ++it) {
        occTri& T = m_pTris[it->id];
        u32 next = _frame + ::Random.randI(3, 10);

        if (!(T.flags || (T.plane.classify(COP) > 0))) {
            T.skip = next;
            continue;
        }

        CDB::TRI& t = m_pModel->get_tris()[it->id];
        Fvector* v = m_pModel->get_verts();
        src.clear();
        dst.clear();
        src.push_back(v[t.verts[0]]);
        src.push_back(v[t.verts[1]]);
        src.push_back(v[t.verts[2]]);
        
        sPoly* P = clip.ClipPoly(src, dst);
        if (!P) {
            T.skip = next;
            continue;
        }

#ifdef DEBUG
        tris_in_frame_visible++;
#endif
        u32 pixels = 0;
        const int limit = static_cast<int>(P->size()) - 1;
        for (int i = 1; i < limit; ++i) {
            m_xform.transform(T.raster[0], (*P)[0]);
            m_xform.transform(T.raster[1], (*P)[i]);
            m_xform.transform(T.raster[2], (*P)[i + 1]);
            pixels += Raster.rasterize(&T);
        }
        
        if (0 == pixels) {
            T.skip = next;
            continue;
        }
    }
}

void CHOM::Render(CFrustum& base) {
    if (!bEnabled) return;

    Device.Statistic->RenderCALC_HOM.Begin();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: (a) of the real test is handed out here to the
    // task workers, in parallel with HOM's own buffer below ( r4_occ_fine_start; it reads nothing this buffer
    // writes ); r4_occ_fine_frame below waits for it
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: (a) справжньої перевірки передається тут робітникам
    // задач, паралельно з власним буфером HOM нижче ( r4_occ_fine_start; воно не читає нічого, що пише цей буфер );
    // r4_occ_fine_frame нижче чекає на нього
    r4_occ_fine_start(m_pModel, m_pTris, base);
#endif
    Raster.clear();
    Render_DB(base);
    Raster.propagade();
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( r4_occ_ruler.h; "r__occ_ruler 2" only ): the same level.hom
    // triangles into two finer CPU buffers + the level's static collision triangles into the 2nd one, for the count
    // only; HOM's own buffer above and the triangles' skip state stay as they are ( the same picture )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( r4_occ_ruler.h; лише "r__occ_ruler 2" ): ті самі трикутники
    // level.hom у два дрібніші буфери CPU + статичні трикутники зіткнень рівня в другий, лише для підрахунку; власний
    // буфер HOM вище і стан пропуску трикутників лишаються як є ( та сама картинка )
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: HOM's own buffer is marked ready here, before (a)
    // ( r4_occ_fine_frame ): the main thread's portals and stock tests go on while this thread makes (a); a test by
    // (a) waits for it ( MT_SYNC_fine ). The stock mark below stays ( the same frame ).
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: власний буфер HOM позначається готовим тут, до (a)
    // ( r4_occ_fine_frame ): портали й стокові перевірки основного потоку йдуть далі, поки цей потік робить (a);
    // перевірка буфером (a) чекає на нього ( MT_SYNC_fine ). Стокова позначка нижче лишається ( той самий кадр ).
    MT_frame_rendered.store(Device.dwFrame, std::memory_order_release);
    r4_occ_fine_frame(m_pModel, m_pTris, base);
#endif
    
    // Атомарний запис
    MT_frame_rendered.store(Device.dwFrame, std::memory_order_release);
    
    Device.Statistic->RenderCALC_HOM.End();
}

inline BOOL xform_b0(Fvector2& min, Fvector2& max, float& minz, const Fmatrix& X, float _x, float _y, float _z) {
    float z = _x * X._13 + _y * X._23 + _z * X._33 + X._43;
    if (z < EPS) return TRUE;
    float iw = 1.f / (_x * X._14 + _y * X._24 + _z * X._34 + X._44);
    min.x = max.x = (_x * X._11 + _y * X._21 + _z * X._31 + X._41) * iw;
    min.y = max.y = (_x * X._12 + _y * X._22 + _z * X._32 + X._42) * iw;
    minz = z * iw;
    return FALSE;
}

inline BOOL xform_b1(Fvector2& min, Fvector2& max, float& minz, const Fmatrix& X, float _x, float _y, float _z) {
    float z = _x * X._13 + _y * X._23 + _z * X._33 + X._43;
    if (z < EPS) return TRUE;
    float iw = 1.f / (_x * X._14 + _y * X._24 + _z * X._34 + X._44);
    
    float t = (_x * X._11 + _y * X._21 + _z * X._31 + X._41) * iw;
    if (t < min.x) min.x = t;
    else if (t > max.x) max.x = t;
    
    t = (_x * X._12 + _y * X._22 + _z * X._32 + X._42) * iw;
    if (t < min.y) min.y = t;
    else if (t > max.y) max.y = t;
    
    t = z * iw;
    if (t < minz) minz = t;
    
    return FALSE;
}

static inline BOOL _visible(const Fbox& B, const Fmatrix& m_xform_01) {
    Fvector2 min, max;
    float z;
    if (xform_b0(min, max, z, m_xform_01, B.min.x, B.min.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.min.x, B.min.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.min.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.min.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.min.x, B.max.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.min.x, B.max.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.max.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.max.y, B.min.z)) return TRUE;
    return Raster.test(min.x, min.y, max.x, max.y, z);
}

#if RENDER == R_R4
// Written by Ivan Danko, 2026-11-15: FPS fix step 1 - this thread draws the 3D scope lens view
// ( CHOM::SetLensView ); the grass thread has its own copy, always off.
// Створено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - цей потік малює вид лінзи
// 3D-прицілу ( CHOM::SetLensView ); потік трави має власну копію, завжди вимкнену.
static thread_local bool hom_view_lens = false;

// The test of _visible, but a box that reaches past the buffer's edge counts as visible: the lens
// view may see past the main view's edges, and those parts are not in the buffer.
// Перевірка _visible, але коробка, що виходить за край буфера, вважається видимою: вид лінзи може
// бачити за краями основного виду, а цих частин у буфері немає.
static inline BOOL _visible_inside(const Fbox& B, const Fmatrix& m_xform_01) {
    Fvector2 min, max;
    float z;
    if (xform_b0(min, max, z, m_xform_01, B.min.x, B.min.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.min.x, B.min.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.min.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.min.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.min.x, B.max.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.min.x, B.max.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.max.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, m_xform_01, B.max.x, B.max.y, B.min.z)) return TRUE;
    if (min.x < 0.f || min.y < 0.f || max.x > 1.f || max.y > 1.f) return TRUE;
    return Raster.test(min.x, min.y, max.x, max.y, z);
}
#endif

BOOL CHOM::visible(const Fbox3& B) {
    if (!bEnabled) return TRUE;
    if (B.contains(Device.vCameraPosition)) return TRUE;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the 3D scope lens view: a box past the
    // buffer's edge counts as visible
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - вид лінзи 3D-прицілу: коробка за
    // краєм буфера вважається видимою
    if (hom_view_lens) return _visible_inside(B, m_xform_01);
#endif
    return _visible(B, m_xform_01);
}

BOOL CHOM::visible(const Fbox2& B, float depth) {
    if (!bEnabled) return TRUE;
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the 3D scope lens view: this rectangle is
    // in the lens view's space, not in the buffer's
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - вид лінзи 3D-прицілу: цей
    // прямокутник у просторі виду лінзи, а не буфера
    if (hom_view_lens) return TRUE;
#endif
    return Raster.test(B.min.x, B.min.y, B.max.x, B.max.y, depth);
}

BOOL CHOM::visible(vis_data& vis) {
    if (Device.dwFrame < vis.hom_frame) return TRUE; 
    if (!bEnabled) return TRUE; 

#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the 3D scope lens view tests against the
    // main view's buffer and keeps the main view's state ( hom_frame / hom_tested )
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - вид лінзи 3D-прицілу
    // перевіряється по буферу основного виду й не змінює стану основного виду ( hom_frame /
    // hom_tested )
    if (hom_view_lens) return _visible_inside(vis.box, m_xform_01);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( "r__occ_fine", r4_occ_ruler.h ): the main view's
    // test by this frame's finer buffer (a) ( r4_occ_fine_box ) in place of the stock 64 x 64 one, after this frame's
    // sync; "visible" is tested again after the stock 10-25 frames ( mode 1 ) or 2 frames ( mode 2; 1 frame =
    // "hidden" for forward_visible ), "hidden" next frame, as below; (a) not made for this frame = the stock test.
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( "r__occ_fine", r4_occ_ruler.h ): перевірка
    // основного виду дрібнішим буфером (a) цього кадру ( r4_occ_fine_box ) замість стокового 64 x 64, після
    // синхронізації кадру; "видно" перевіряється знову через стокові 10-25 кадрів ( режим 1 ) або 2 кадри ( режим 2;
    // 1 кадр = "сховано" для forward_visible ), "сховано" - наступного кадру, як нижче; (a) не зроблено для цього
    // кадру = стокова перевірка.
    if (ps_r__occ_fine > 0) {
        // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the wait of (a) itself ( MT_SYNC returns as
        // soon as HOM's own buffer is ready, before (a) is made )
        // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: очікування самого (a) ( MT_SYNC повертається,
        // щойно власний буфер HOM готовий, ще до (a) )
        MT_SYNC_fine();
        const int fine = r4_occ_fine_box(vis.box);
        if (fine >= 0) {
            const u32 fine_delay = fine ? (ps_r__occ_fine == 1 ? u32(::Random.randI(10, 25)) : 2u) : 1u;
            vis.hom_frame = Device.dwFrame + fine_delay;
            vis.hom_tested = Device.dwFrame;
            return fine ? TRUE : FALSE;
        }
    }
#endif
#ifdef DEBUG
    Device.Statistic->RenderCALC_HOM.Begin();
#endif
    BOOL result = _visible(vis.box, m_xform_01);
    
    u32 delay = result ? ::Random.randI(10, 25) : 1;
    vis.hom_frame = Device.dwFrame + delay;
    vis.hom_tested = Device.dwFrame;
    
#ifdef DEBUG
    Device.Statistic->RenderCALC_HOM.End();
#endif

    return result;
}

BOOL CHOM::visible(const sPoly& P) {
    if (!bEnabled) return TRUE;

    Fvector2 min, max;
    float z;

    if (xform_b0(min, max, z, m_xform_01, P.front().x, P.front().y, P.front().z)) return TRUE;
    for (u32 it = 1; it < P.size(); ++it) {
        if (xform_b1(min, max, z, m_xform_01, P[it].x, P[it].y, P[it].z)) return TRUE;
    }
#if RENDER == R_R4
    // Edited by Ivan Danko, 2026-11-15: FPS fix step 1 - the 3D scope lens view: a portal past the
    // buffer's edge counts as visible
    // Змінено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS - вид лінзи 3D-прицілу: портал за
    // краєм буфера вважається видимим
    if (hom_view_lens && (min.x < 0.f || min.y < 0.f || max.x > 1.f || max.y > 1.f)) return TRUE;
#endif
        
    return Raster.test(min.x, min.y, max.x, max.y, z);
}

void CHOM::Disable() { bEnabled = FALSE; }
void CHOM::Enable() { bEnabled = m_pModel ? TRUE : FALSE; }

#if RENDER == R_R4
// Written by Ivan Danko, 2026-11-15: FPS fix step 1 ( HOM.h )
// Створено (Ivan Danko, 2026-11-15): крок 1 виправлення FPS ( HOM.h )
void CHOM::EnableFrame() {
    MT_SYNC();
    if (m_pModel && MT_frame_rendered.load(std::memory_order_acquire) == Device.dwFrame)
        bEnabled = TRUE;
}

BOOL CHOM::visible_frame(const Fbox3& B) {
    if (!m_pModel || MT_frame_rendered.load(std::memory_order_acquire) != Device.dwFrame)
        return TRUE;
    if (B.contains(Device.vCameraPosition)) return TRUE;
    return _visible_inside(B, m_xform_01);
}

void CHOM::SetLensView(bool on) { hom_view_lens = on; }

// Written by Ivan Danko, 2026-12-08: the culling system, stage 2a-1 ( HOM.h worker_sync / visible_worker ). The
// test of _visible ( inside = false ) or _visible_inside ( inside = true ) and of occRasterizer::test ( test_Level,
// level 0 ) without its MT_SYNC: the workers read the frame's buffer after worker_sync made it ready, and nobody
// writes it until the next frame.
// Створено (Ivan Danko, 2026-12-08): система відсікання, етап 2a-1 ( HOM.h worker_sync / visible_worker ).
// Перевірка _visible ( inside = false ) або _visible_inside ( inside = true ) та occRasterizer::test ( test_Level,
// рівень 0 ) без її MT_SYNC: робочі потоки читають буфер кадру після того, як worker_sync його підготував, і до
// наступного кадру його ніхто не пише.
static inline BOOL r4_hom_box_worker(const Fbox& B, const Fmatrix& X, bool inside) {
    Fvector2 min, max;
    float z;
    if (xform_b0(min, max, z, X, B.min.x, B.min.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.min.x, B.min.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.max.x, B.min.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.max.x, B.min.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.min.x, B.max.y, B.min.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.min.x, B.max.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.max.x, B.max.y, B.max.z)) return TRUE;
    if (xform_b1(min, max, z, X, B.max.x, B.max.y, B.min.z)) return TRUE;
    if (inside && (min.x < 0.f || min.y < 0.f || max.x > 1.f || max.y > 1.f)) return TRUE;
    const occD zt = Raster.df_2_s32up(z) + 1;
    const int dim = occ_dim_0;
    int x0 = iFloor(min.x * dim + .5f);
    clamp(x0, 0, dim - 1);
    int x1 = iFloor(max.x * dim + .5f);
    clamp(x1, x0, dim - 1);
    int y0 = iFloor(min.y * dim + .5f);
    clamp(y0, 0, dim - 1);
    int y1 = iFloor(max.y * dim + .5f);
    clamp(y1, y0, dim - 1);
    const occD* depth = Raster.get_depth_level(0);
    for (int y = y0; y <= y1; y++) {
        const occD* it = depth + y * dim + x0;
        const occD* end = depth + y * dim + x1;
        for (; it <= end; it++)
            if (zt < *it)
                return TRUE;
    }
    return FALSE;
}

void CHOM::worker_sync() {
    if (bEnabled)
        MT_SYNC();
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: and buffer (a) for the workers' tests by it
    // ( visible_worker; before 8d-3b MT_SYNC waited for (a) too )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: і буфер (a) для перевірок ним у робітниках
    // ( visible_worker; до 8d-3b MT_SYNC теж чекав на (a) )
    if (bEnabled && ps_r__occ_fine > 0)
        MT_SYNC_fine();
}

BOOL CHOM::visible_worker(vis_data& vis, bool lens) {
    if (Device.dwFrame < vis.hom_frame) return TRUE;
    if (!bEnabled) return TRUE;
    if (lens) return r4_hom_box_worker(vis.box, m_xform_01, true);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( "r__occ_fine" ): the test of visible( vis_data& ) by
    // buffer (a) here too ( worker_sync made this frame's buffers ready ); "hidden" and the mode 2 "visible" here, the
    // mode 1 "visible" takes the stock delay below; (a) not made for this frame = the stock test.
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( "r__occ_fine" ): перевірка visible( vis_data& )
    // буфером (a) і тут ( worker_sync підготував буфери цього кадру ); "сховано" і "видно" режиму 2 - тут, "видно"
    // режиму 1 бере стокову затримку нижче; (a) не зроблено для цього кадру = стокова перевірка.
    const int fine = ps_r__occ_fine > 0 ? r4_occ_fine_box(vis.box) : -1;
    if (fine == 0 || (fine > 0 && ps_r__occ_fine == 2)) {
        vis.hom_frame = Device.dwFrame + (fine ? 2u : 1u);
        vis.hom_tested = Device.dwFrame;
        return fine ? TRUE : FALSE;
    }
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: the mode 1 "visible" of (a) = no stock test
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: "видно" буфера (a) в режимі 1 = без стокової перевірки
    const BOOL result = fine > 0 ? TRUE : r4_hom_box_worker(vis.box, m_xform_01, false);
    u32 delay = 1;
    if (result) {
        u32 h = (u32(uintptr_t(&vis) >> 4) * 2654435761u) ^ (Device.dwFrame * 2246822519u);
        h ^= h >> 15;
        h *= 2654435761u;
        h ^= h >> 13;
        delay = 10 + h % 15; // the range of ::Random.randI( 10, 25 ) in visible( vis_data& )
    }
    vis.hom_frame = Device.dwFrame + delay;
    vis.hom_tested = Device.dwFrame;
    return result;
}

bool CHOM::LensView() { return hom_view_lens; }

// Written by Ivan Danko, 2026-12-03: plan step 3.1 "visibility measurement" ( HOM.h MT_SYNC ): the
// same work as before; while this frame's buffer is not ready yet, the time this thread waits for it
// ( or builds it itself ) goes to "cpu_frame_stats 1" ( xrRenderPC_R4\r4_R_render.cpp ).
// Створено (Ivan Danko, 2026-12-03): крок 3.1 плану "замір видимості" ( HOM.h MT_SYNC ): та сама
// робота, що й раніше; поки буфер цього кадру ще не готовий, час, який цей потік чекає на нього
// ( або будує його сам ), іде в "cpu_frame_stats 1" ( xrRenderPC_R4\r4_R_render.cpp ).
u64 r4_vis_now();
void r4_vis_hom_wait(u64 start);

void CHOM::MT_SYNC_measured() {
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the buffer marked ready for this frame = no lock
    // ( was MT_RENDER, which found the mark and returned ): the HOM thread may still hold the lock while it makes (a)
    // ( CHOM::Render )
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: буфер позначено готовим для цього кадру = без
    // замка ( було MT_RENDER, який знаходив позначку й повертався ): потік HOM може ще тримати замок, поки робить (a)
    // ( CHOM::Render )
    if (MT_frame_rendered.load(std::memory_order_acquire) == Device.dwFrame)
        return;
    const u64 start = r4_vis_now();
    MT_RENDER();
    r4_vis_hom_wait(start);
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b ( HOM.h ) - the wait of a test by buffer (a). (a)
// made for this frame, or waited for once already this frame = no wait; the main menu = no wait, as MT_SYNC; else
// MT_RENDER: its lock waits until the HOM thread has left MT_RENDER ( it holds the lock until (a) is made ), or this
// thread builds the frame's buffers itself if nobody has started them. After that (a) is made for this frame or will
// not be ( r4_occ_fine_box then takes the stock test ). The time goes to the wait for the occlusion buffer
// ( "cpu_frame_stats 1" ), as in MT_SYNC_measured.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b ( HOM.h ) - очікування перевірки буфером (a). (a)
// зроблено для цього кадру або вже раз чекали в цьому кадрі = без очікування; головне меню = без очікування, як
// MT_SYNC; інакше MT_RENDER: його замок чекає, доки потік HOM не вийде з MT_RENDER ( він тримає замок, доки не
// зробить (a) ), або цей потік сам будує буфери кадру, якщо їх ніхто не почав. Після цього (a) зроблено для цього
// кадру або не буде зроблено ( тоді r4_occ_fine_box бере стокову перевірку ). Час іде в очікування буфера затуляння
// ( "cpu_frame_stats 1" ), як у MT_SYNC_measured.
void CHOM::MT_SYNC_fine() {
    if (r4_occ_fine_now() || MT_fine_frame.load(std::memory_order_relaxed) == Device.dwFrame)
        return;
    if (g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive())
        return;
    const u64 start = r4_vis_now();
    MT_RENDER();
    r4_vis_hom_wait(start);
    MT_fine_frame.store(Device.dwFrame, std::memory_order_relaxed);
}
#endif

#ifdef DEBUG
void CHOM::OnRender() {
    Raster.on_dbg_render();

    if (psDeviceFlags.is(rsOcclusionDraw)) {
        if (m_pModel) {
            using LVec = xr_vector<FVF::L>;
            static LVec poly;
            poly.resize(m_pModel->get_tris_count() * 3);
            static LVec line;
            line.resize(m_pModel->get_tris_count() * 6);
            
            for (int it = 0; it < m_pModel->get_tris_count(); ++it) {
                CDB::TRI* T = m_pModel->get_tris() + it;
                Fvector* verts = m_pModel->get_verts();
                
                poly[it * 3 + 0].set(*(verts + T->verts[0]), 0x80FFFFFF);
                poly[it * 3 + 1].set(*(verts + T->verts[1]), 0x80FFFFFF);
                poly[it * 3 + 2].set(*(verts + T->verts[2]), 0x80FFFFFF);
                
                line[it * 6 + 0].set(*(verts + T->verts[0]), 0xFFFFFFFF);
                line[it * 6 + 1].set(*(verts + T->verts[1]), 0xFFFFFFFF);
                line[it * 6 + 2].set(*(verts + T->verts[1]), 0xFFFFFFFF);
                line[it * 6 + 3].set(*(verts + T->verts[2]), 0xFFFFFFFF);
                line[it * 6 + 4].set(*(verts + T->verts[2]), 0xFFFFFFFF);
                line[it * 6 + 5].set(*(verts + T->verts[0]), 0xFFFFFFFF);
            }
            RCache.set_xform_world(Fidentity);
            
            // draw solid
            Device.SetNearer(TRUE);
            RCache.set_Shader(dxRenderDeviceRender::Instance().m_SelectionShader);
            RCache.dbg_Draw(D3DPT_TRIANGLELIST, poly.data(), poly.size() / 3);
            Device.SetNearer(FALSE);
            
            // draw wire
            if (bDebug) RImplementation.rmNear();
            else        Device.SetNearer(TRUE);
            
            RCache.set_Shader(dxRenderDeviceRender::Instance().m_SelectionShader);
            RCache.dbg_Draw(D3DPT_LINELIST, line.data(), line.size() / 2);
            
            if (bDebug) RImplementation.rmNormal();
            else        Device.SetNearer(FALSE);
        }
    }
}

void CHOM::stats() {
    if (m_pModel) {
        CGameFont& F = *Device.Statistic->Font();
        F.OutNext(" **** HOM-occ ****");
        F.OutNext("  visible:  %2d", tris_in_frame_visible);
        F.OutNext("  frustum:  %2d", tris_in_frame);
        F.OutNext("    total:  %2d", m_pModel->get_tris_count());
    }
}
#endif