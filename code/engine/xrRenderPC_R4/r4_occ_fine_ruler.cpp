// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( KB culling_system.md "Stage 5 = 8d-2" ) - a
// measurement only ( "r__occ_ruler 2" + "cpu_frame_stats 1" + the ruler 8d-0 ): how many more main view visuals more
// cover would hide, and whether any of them would be a picture change.
// On the HOM thread, right after HOM's own 64 x 64 buffer ( CHOM::Render, xrRenderCommon\HOM.cpp ), two finer CPU
// occlusion buffers ( r4_occ_fine.h = the stock raster code; kFineW cells across, the rows by the screen's aspect ):
// (a) = the same level.hom triangles, every one of them this frame ( HOM's own pass skips some for 3..10 frames ), by
// the stock rules ( facing the eye or two-sided, clipped by the near plane ); (a)+(b) = (a) + the level's static
// collision triangles ( level.cform ) closer than kCformRange along the view, of a material that is cover, facing the
// eye, joined to their neighbours by the shared edges ( HOM joins the level.hom triangles the same way at its load ).
// On the main thread, after the main view's search ( r4_occ_end, r4_grass_gpu.cpp ), each visual the ruler 8d-0 notes
// gets the verdicts of HOM's buffer now ( flag 4 ), of (a) ( flag 8 ) and of (a)+(b) ( flag 16 ), flag 32 = tested;
// the shader occ_ruler.cs counts them against this frame's GPU depth: caught = hidden by the buffer and by the depth;
// false = hidden by the buffer while the depth shows it ( a picture change if the buffer were used ). Nothing in the
// picture or the game reads these buffers; HOM's own buffer and its triangles' skip state are not changed ( their
// raster corners are, as HOM's own pass writes them every frame ).
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( база знань culling_system.md "Stage 5 = 8d-2" ) -
// лише замір ( "r__occ_ruler 2" + "cpu_frame_stats 1" + замір 8d-0 ): скільки ще візуалів головного виду сховав би
// більший заслін і чи був би хоч один із них зміною картинки.
// У потоці HOM, одразу після власного буфера HOM 64 x 64 ( CHOM::Render, xrRenderCommon\HOM.cpp ), два дрібніші буфери
// затуляння на CPU ( r4_occ_fine.h = стоковий код растеризації; kFineW комірок по ширині, рядки за пропорцією екрана ):
// (a) = ті самі трикутники level.hom, усі в цьому кадрі ( власний прохід HOM пропускає деякі на 3..10 кадрів ), за
// стоковими правилами ( лицем до ока або двобічний, обрізаний ближньою площиною ); (a)+(b) = (a) + статичні трикутники
// зіткнень рівня ( level.cform ), ближчі за kCformRange уздовж погляду, з матеріалу, що є заслоном, лицем до ока,
// з'єднані із сусідами спільними ребрами ( HOM так само з'єднує трикутники level.hom під час свого завантаження ).
// У головному потоці, після пошуку головного виду ( r4_occ_end, r4_grass_gpu.cpp ), кожен візуал, який записує замір
// 8d-0, отримує вердикти буфера HOM зараз ( прапорець 4 ), (a) ( прапорець 8 ) і (a)+(b) ( прапорець 16 ), прапорець
// 32 = перевірено; шейдер occ_ruler.cs рахує їх проти глибини GPU цього кадру: впіймано = схований буфером і глибиною;
// хибно = схований буфером, хоча глибина його показує ( зміна картинки, якби буфер використовувався ). Ніщо в картинці
// чи грі не читає цих буферів; власний буфер HOM і стан пропуску його трикутників не змінюються ( змінюються їхні кути
// растеризації, як їх щокадру пише власний прохід HOM ).
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b ( r4_occ_ruler.h ) - (b): glass is no cover
// ( b_keep ); r4_occ_fine_flags also gives the game material of the (b) cover of a visual that (a)+(b) hides and (a)
// does not ( b_cover_of: flags bits 8..22 ); r4_occ_fine_mtl gives a material's name; r4_grass_gpu.cpp writes the
// false hides by name.
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b ( r4_occ_ruler.h ) - (b): скло не є заслоном
// ( b_keep ); r4_occ_fine_flags також дає ігровий матеріал заслону (b) візуала, якого ховає (a)+(b), а (a) ні
// ( b_cover_of: біти 8..22 прапорців ); r4_occ_fine_mtl дає назву матеріалу; r4_grass_gpu.cpp пише хибні сховання
// за назвою.
// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c ( r4_occ_ruler.h ) - r4_occ_fine_flags: a box
// beyond the frame's far plane ( flag 64 ) or off the screen ( flag 128 ) is not tested by the CPU buffers ( no flag
// 32 ) and is counted ( visuals, triangles ): drawn, though out of the view; r4_occ_fine_print: + the far plane and the
// eye of the window.
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c ( r4_occ_ruler.h ) - r4_occ_fine_flags: рамка за
// дальньою площиною кадру ( прапорець 64 ) або поза екраном ( прапорець 128 ) не перевіряється буферами CPU ( без
// прапорця 32 ) і лічиться ( візуали, трикутники ): малюється, хоч поза видом; r4_occ_fine_print: + дальня площина й
// око вікна.
// Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( r4_occ_ruler.h ) - the real test: with "r__occ_fine"
// > 0 r4_occ_fine_frame makes buffer (a) every frame, also without the ruler ( then (a) only: no (b), no B );
// r4_occ_fine_box tests a box of the main view by it ( HOM.cpp ); r4_occ_fine_print: + the line "* Occlusion 8d-3".
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( r4_occ_ruler.h ) - справжня перевірка: з
// "r__occ_fine" > 0 r4_occ_fine_frame робить буфер (a) щокадру, також без заміру ( тоді лише (a): без (b), без B );
// r4_occ_fine_box перевіряє ним рамку основного виду ( HOM.cpp ); r4_occ_fine_print: + рядок "* Occlusion 8d-3".
#include "stdafx.h"
#include "r4_occ_ruler.h"
#include "r4_occ_fine.h"
#include "xrEngine/GameMtlLib.h"
#include "xrEngine/frame_parts.h"
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the task workers draw buffer (a) of the real test
// ( r4_occ_fine_frame )
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: робітники задач малюють буфер (a) справжньої
// перевірки ( r4_occ_fine_frame )
#include "xrCore/xrTasks.h"
#include <algorithm>
#include <atomic>

namespace {
// the sizes and the limits / розміри й межі
constexpr int kFineW = 256;          // the cells across of both buffers ( HOM's own: 64 ) / комірок по ширині ( HOM: 64 )
constexpr float kCformRange = 300.f; // (b): the triangles closer than this along the view, m / ближчі за це уздовж погляду
constexpr u32 kCformMax = 300000;    // (b): the triangles a frame at most ( memory ) / трикутників за кадр щонайбільше
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1 - his test 22:49 kept 0 of ~349 000
// level.cform triangles in range: this mask rejected every material there. flShootable and flTransparent are out: no
// engine code reads or computes them ( they come from gamemtl.xr as they are ), the code does not say what they mean.
// Opaque = fis_zero( fVisTransparencyFactor ), as xrEngine\xr_efflensflare.cpp material_callback: only such a
// level.cform triangle stops the sun ray at once ( xrEngine\GameMtlLib.h: 1 = fully transparent ). The material list
// in the log ( b_keep ) checks the rule.
// (b): a game material that is no cover ( xrEngine\GameMtlLib.h ): passable, liquid, the actor's obstacle, breakable,
// dynamic, a ladder, harmful ( fInjuriousSpeed > 0 ), slowing ( fFlotationFactor < 1 ), and every material the vision
// sees through ( fVisTransparencyFactor > 0; b_keep )
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1 - його тест 22:49 залишив 0 із
// ~349 000 трикутників level.cform у межах: ця маска відкинула кожен матеріал там. flShootable і flTransparent
// прибрано: жоден код рушія їх не читає й не обчислює ( вони приходять із gamemtl.xr як є ), код не каже, що вони
// означають. Непрозорий = fis_zero( fVisTransparencyFactor ), як xrEngine\xr_efflensflare.cpp material_callback: лише
// такий трикутник level.cform одразу зупиняє промінь сонця ( xrEngine\GameMtlLib.h: 1 = повністю прозорий ). Список
// матеріалів у журналі ( b_keep ) перевіряє правило.
// (b): ігровий матеріал, що не є заслоном ( xrEngine\GameMtlLib.h ): прохідний, рідина, перешкода для актора,
// руйнівний, динамічний, драбина, шкідливий ( fInjuriousSpeed > 0 ), сповільнювальний ( fFlotationFactor < 1 ), і
// кожен матеріал, крізь який бачить зір ( fVisTransparencyFactor > 0; b_keep )
constexpr u32 kNoCover = u32(SGameMtl::flPassable) | u32(SGameMtl::flLiquid) | u32(SGameMtl::flActorObstacle) |
                         u32(SGameMtl::flBreakable) | u32(SGameMtl::flDynamic) | u32(SGameMtl::flClimable) |
                         u32(SGameMtl::flInjurious) | u32(SGameMtl::flSlowDown);
constexpr u64 kEmpty = ~u64(0);     // an empty slot of the edge table / порожня клітинка таблиці ребер
constexpr u32 kNone = 0xFFFFFFFFu;  // no second triangle on the edge yet / другого трикутника на ребрі ще немає
constexpr u32 kMulti = 0xFFFFFFFEu; // 3+ triangles on the edge: not joined / 3+ трикутники на ребрі: не з'єднано

// The state. The HOM thread writes it; the main thread reads A, B, xf01 and eye only for the frame g_frame names
// ( r4_occ_fine_ready ): the HOM thread starts the next frame only after the main thread has ended this one.
// Стан. Його пише потік HOM; головний потік читає A, B, xf01 і eye лише для кадру, який називає g_frame
// ( r4_occ_fine_ready ): потік HOM починає наступний кадр лише після того, як головний потік завершив цей.
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: one key of a_prep's order - the squared distance from
// the eye to a found triangle's center and the triangle's place among the found ones
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: один ключ порядку a_prep - квадрат відстані від ока до
// центру знайденого трикутника й місце трикутника серед знайдених
struct a_key {
    float d;
    u32 i;
};

struct fine_state {
    r4_occ_fine A;                // (a)
    r4_occ_fine B;                // (a)+(b)
    Fmatrix xf01;                 // viewport 0..1 x the frame's main view ( = CHOM::m_xform_01 ) / вид кадру
    Fvector eye;                  // the frame's eye ( Device.vCameraPosition_saved ) / око кадру
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: the frame's far plane, m from the eye along
    // the view ( the main thread reads it as eye )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: дальня площина кадру, м від ока вздовж
    // погляду ( головний потік читає її, як eye )
    float far_m = 0.f;
    CDB::COLLIDER* xrc = nullptr; // this thread's queries, made while on / запити цього потоку, поки ввімкнено
    const Fvector* bv = nullptr;  // (b): the vertices of level.cform / вершини level.cform
    xr_vector<occTri> tb;         // (b): this frame's triangles ( their address joins neighbours ) / трикутники кадру
    xr_vector<u32> tv;            // (b): their vertex indices, 3 each / їхні індекси вершин, по 3
    xr_vector<u64> hk;            // (b): the edge table, the key = 2 vertex indices / таблиця ребер, ключ = 2 індекси
    xr_vector<u32> h0, h1;        // (b): the 1st / 2nd triangle edge of a key ( slot x 3 + edge ) / 1-ше / 2-ге ребро
    xr_vector<u8> no_cover;       // (b): 1 = the game material is no cover / 1 = ігровий матеріал не є заслоном
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the game material of each (b) triangle of tb;
    // the main thread reads it with tb's address range ( r4_occ_fine_flags ), as A and B
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: ігровий матеріал кожного трикутника (b) з tb;
    // головний потік читає його разом з діапазоном адрес tb ( r4_occ_fine_flags ), як A і B
    xr_vector<u16> tm;            // (b): = tb, their game materials / = tb, їхні ігрові матеріали
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the real test's triangles of (a) this frame,
    // in order, in A's cell space ( a_prep ); the threads that draw A read them
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: трикутники (a) справжньої перевірки цього кадру,
    // по черзі, у просторі клітинок A ( a_prep ); потоки, що малюють A, читають їх
    xr_vector<r4_occ_fine_tri> ft;
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: a_prep's keys, and the (a) r4_occ_fine_start hands
    // to the task workers ( a_build ): its group, the frame, HOM's model and triangles, the copies of the view it reads
    // ( the frustum, the near clip plane, A's cell space X, the rows H ), the HOM thread and the start's tick
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: ключі a_prep і (a), яке r4_occ_fine_start передає
    // робітникам задач ( a_build ): його група, кадр, модель і трикутники HOM, копії виду, який воно читає
    // ( піраміда, ближня площина, простір клітинок A X, рядки H ), потік HOM і такт запуску
    xr_vector<a_key> keys;
    xrTasks::Group st_group;
    u32 st_frame = 0xFFFFFFFFu;
    CDB::MODEL* st_model = nullptr;
    occTri* st_tris = nullptr;
    CFrustum st_base, st_clip;
    Fmatrix st_X;
    int st_H = 0;
    u32 st_thread = 0;
    u64 st_t0 = 0;
};
fine_state g_fs;
std::atomic<u32> g_frame{0xFFFFFFFFu}; // the frame whose buffers are ready / кадр, чиї буфери готові
std::atomic<int> g_w{0}, g_h{0};       // the buffers' cells, for the log / комірки буферів, для журналу
// the 5 s window: the HOM thread adds, r4_occ_fine_print reads and clears / вікно 5 с: потік HOM додає, друк читає
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: + kBNoCover, kBBack ( b_keep )
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: + kBNoCover, kBBack ( b_keep )
enum {
    kFrames, kTA, kTBQ, kTBJ, kTBR, kTF, kATris, kACells, kBRange, kBNoCover, kBBack, kBKept, kBOver, kBDrawn, kBCells,
    kSums
};
std::atomic<u64> g_sum[kSums];
u32 g_ready = 0, g_not_ready = 0; // the main thread's frames / кадри головного потоку
// Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: the main thread's 5 s window - the far plane
// ( least / most ), the last eye, the visuals beyond the far plane / off the screen and their triangles
// ( r4_occ_fine_ready, r4_occ_fine_flags, r4_occ_fine_print )
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: вікно 5 с головного потоку - дальня площина
// ( найменша / найбільша ), останнє око, візуали за дальньою площиною / поза екраном і їхні трикутники
// ( r4_occ_fine_ready, r4_occ_fine_flags, r4_occ_fine_print )
float g_far_lo = 0.f, g_far_hi = 0.f;
Fvector g_eye_last = {0.f, 0.f, 0.f};
// [ 0 ] = beyond the far plane, [ 1 ] = off the screen / [ 0 ] = за дальньою площиною, [ 1 ] = поза екраном
u64 g_out_n[2] = {}, g_out_t[2] = {};
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: the frame whose buffer (a) is ready for the real test
// ( set also without the ruler; g_frame = the ruler's A and B ) and the real test's 5 s window ( added only with
// "cpu_frame_stats 1": the HOM thread and the threads that test add, r4_occ_fine_print reads and clears )
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: кадр, чий буфер (a) готовий для справжньої
// перевірки ( ставиться й без заміру; g_frame = A і B заміру ), і вікно 5 с справжньої перевірки ( додається лише з
// "cpu_frame_stats 1": потік HOM і потоки, що перевіряють, додають, r4_occ_fine_print читає й очищає )
std::atomic<u32> g_frame_a{0xFFFFFFFFu};
// frames, (a) ticks, level.hom triangles, tests, hidden, of them beyond the far plane, (a) not ready
// кадри, такти (a), трикутники level.hom, перевірки, сховано, з них за дальньою площиною, (a) не готовий
// Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: + the parts of (a) ( kRTPrep / kRTRaster / kRTFinish,
// ticks ), the checks and their cells that differ ( kRChecks / kRCheckDiff )
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: + частини (a) ( kRTPrep / kRTRaster / kRTFinish,
// такти ), перевірки та їхні клітинки, що відрізняються ( kRChecks / kRCheckDiff )
// Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: + kRTOrder ( a_prep's query + order ), kRTOwn
// ( HOM's own buffer, from the start of (a) ), kRTJoin ( then the HOM thread's wait for (a) ); ticks
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: + kRTOrder ( запит + порядок a_prep ), kRTOwn
// ( власний буфер HOM, від запуску (a) ), kRTJoin ( потім очікування потоку HOM на (a) ); такти
enum {
    kRFrames, kRTA, kRTris, kRTests, kRHidden, kRFar, kRNotReady, kRTPrep, kRTRaster, kRTFinish, kRChecks, kRCheckDiff,
    kRTOrder, kRTOwn, kRTJoin, kRSums
};
std::atomic<u64> g_real[kRSums];
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the threads of the last (a) of the real test alone
// ( r4_occ_fine_print ) and the check's request: r4_occ_fine_print sets it every 5 s, the next such (a) takes it
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: потоки останнього (a) самої справжньої перевірки
// ( r4_occ_fine_print ) і запит перевірки: r4_occ_fine_print ставить його кожні 5 с, наступне таке (a) бере його
std::atomic<u32> g_bands{0};
std::atomic<bool> g_check_due{false};

// The ruler off: the big arrays of the frame go ( the two buffers stay, ~1 MB ).
// Замір вимкнено: великі масиви кадру звільнено ( два буфери лишаються, ~1 МБ ).
void fine_free(fine_state& S) {
    if (S.xrc)
        xr_delete(S.xrc);
    S.bv = nullptr;
    xr_vector<occTri>().swap(S.tb);
    xr_vector<u32>().swap(S.tv);
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: + tm
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: + tm
    xr_vector<u16>().swap(S.tm);
    xr_vector<u64>().swap(S.hk);
    xr_vector<u32>().swap(S.h0);
    xr_vector<u32>().swap(S.h1);
}

// (a): the level.hom triangles of this frame into A and B by the stock rules of CHOM::Render_DB ( HOM.cpp: nearest
// first, facing the eye or two-sided, clipped by the near plane, a fan of the clipped polygon ), all of them: no skip
// by T.skip, and T.skip is not written.
// (a): трикутники level.hom цього кадру в A і B за стоковими правилами CHOM::Render_DB ( HOM.cpp: спершу найближчі,
// лицем до ока або двобічний, обрізаний ближньою площиною, віяло обрізаного багатокутника ), усі: без пропуску за
// T.skip, і T.skip не пишеться.
// Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: + with_b ( false = the real test alone: A only )
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: + with_b ( false = лише справжня перевірка: лише A )
void pass_a(fine_state& S, CDB::MODEL* model, occTri* tris, CFrustum& base, const Fmatrix& X, const CFrustum& clip,
            u64& n_tris, u64& n_cells, bool with_b) {
    S.xrc->frustum_options(0);
    S.xrc->frustum_query(model, base);
    const Fvector& COP = S.eye;
    std::sort(S.xrc->r_begin(), S.xrc->r_end(), [tris, &COP](const CDB::RESULT& a, const CDB::RESULT& b) {
        return COP.distance_to_sqr(tris[a.id].center) < COP.distance_to_sqr(tris[b.id].center);
    });
    sPoly src, dst;
    for (CDB::RESULT *it = S.xrc->r_begin(), *end = S.xrc->r_end(); it != end; ++it) {
        occTri& T = tris[it->id];
        if (!(T.flags || (T.plane.classify(S.eye) > 0)))
            continue;
        src.clear();
        dst.clear();
        src.push_back(it->verts[0]);
        src.push_back(it->verts[1]);
        src.push_back(it->verts[2]);
        sPoly* P = clip.ClipPoly(src, dst);
        if (!P)
            continue;
        ++n_tris;
        const int limit = static_cast<int>(P->size()) - 1;
        for (int i = 1; i < limit; ++i) {
            X.transform(T.raster[0], (*P)[0]);
            X.transform(T.raster[1], (*P)[i]);
            X.transform(T.raster[2], (*P)[i + 1]);
            n_cells += S.A.rasterize(&T);
            // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: B only with the ruler ( with_b )
            // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: B лише із заміром ( with_b )
            if (with_b)
                S.B.rasterize(&T);
        }
    }
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: the real test's (a) - the triangles of pass_a ( the
// same query, order, facing rule, near clip and fan ) into S.ft, moved to A's cell space by X; T.raster is not
// written ( the threads that draw A read S.ft ).
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: (a) справжньої перевірки - трикутники pass_a ( той
// самий запит, порядок, правило лицевого боку, відтин ближньою площиною й віяло ) у S.ft, перенесені в простір
// клітинок A матрицею X; T.raster не пишеться ( потоки, що малюють A, читають S.ft ).
// Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: + the order by keys made once ( S.keys: the squared
// distance of each found triangle's center, then the keys sorted - the same nearest-first rule, without the two
// distances made again in each comparison ), + the rows of each fan triangle ( y_lo / y_hi ), + t_order = the tick
// after the order
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: + порядок за ключами, зробленими один раз ( S.keys:
// квадрат відстані до центру кожного знайденого трикутника, потім сортування ключів - те саме правило "ближчі
// першими", без двох відстаней заново в кожному порівнянні ), + рядки кожного трикутника віяла ( y_lo / y_hi ),
// + t_order = такт після порядку
void a_prep(fine_state& S, CDB::MODEL* model, occTri* tris, CFrustum& base, const Fmatrix& X, const CFrustum& clip,
            u64& n_tris, u64& t_order) {
    S.ft.clear();
    S.xrc->frustum_options(0);
    S.xrc->frustum_query(model, base);
    const Fvector& COP = S.eye;
    const CDB::RESULT* r0 = S.xrc->r_begin();
    const u32 nr = u32(S.xrc->r_count());
    S.keys.resize(nr);
    for (u32 k = 0; k < nr; ++k) {
        S.keys[k].d = COP.distance_to_sqr(tris[r0[k].id].center);
        S.keys[k].i = k;
    }
    std::sort(S.keys.begin(), S.keys.end(), [](const a_key& a, const a_key& b) { return a.d < b.d; });
    t_order = frame_part_now();
    sPoly src, dst;
    for (u32 k = 0; k < nr; ++k) {
        const CDB::RESULT* it = r0 + S.keys[k].i;
        occTri& T = tris[it->id];
        if (!(T.flags || (T.plane.classify(S.eye) > 0)))
            continue;
        src.clear();
        dst.clear();
        src.push_back(it->verts[0]);
        src.push_back(it->verts[1]);
        src.push_back(it->verts[2]);
        sPoly* P = clip.ClipPoly(src, dst);
        if (!P)
            continue;
        ++n_tris;
        const int limit = static_cast<int>(P->size()) - 1;
        for (int i = 1; i < limit; ++i) {
            r4_occ_fine_tri f;
            f.T = &T;
            X.transform(f.v[0], (*P)[0]);
            X.transform(f.v[1], (*P)[i]);
            X.transform(f.v[2], (*P)[i + 1]);
            // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: its rows ( r4_occ_fine_tri )
            // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: його рядки ( r4_occ_fine_tri )
            const float lo = std::min(std::min(f.v[0].y, f.v[1].y), f.v[2].y);
            const float hi = std::max(std::max(f.v[0].y, f.v[1].y), f.v[2].y);
            if (lo > -1.e6f && hi < 1.e6f) {
                f.y_lo = iFloor(lo + 2.f) - 1;
                f.y_hi = iFloor(hi + 2.f) + 1;
            } else {
                f.y_lo = -(1 << 30);
                f.y_hi = 1 << 30;
            }
            S.ft.push_back(f);
        }
    }
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the real test's (a) as one task
// ( r4_occ_fine_start ): a_prep, then each thread clears and draws its band of rows ( rasterize_rows ), then
// finishes its strip of columns ( finish_cols ) - as 8d-3b did on the HOM thread; the bands = the threads that can
// take them ( the task's thread and the other workers; + the HOM thread when it runs this task itself in its wait ).
// (a) ready = g_frame_a; its parts go to the 5 s window with "cpu_frame_stats 1".
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: (a) справжньої перевірки однією задачею
// ( r4_occ_fine_start ): a_prep, потім кожен потік очищає й малює свою смугу рядків ( rasterize_rows ), потім
// завершує свою смугу стовпців ( finish_cols ) - як 8d-3b у потоці HOM; смуг = потоків, що можуть їх узяти ( потік
// задачі й інші робітники; + потік HOM, коли він сам виконує цю задачу у своєму очікуванні ). (a) готове =
// g_frame_a; його частини йдуть у вікно 5 с з "cpu_frame_stats 1".
void a_build(fine_state& S) {
    const u64 tb = frame_part_now();
    u64 n_tris = 0, tq = tb;
    a_prep(S, S.st_model, S.st_tris, S.st_base, S.st_X, S.st_clip, n_tris, tq);
    const u64 tp = frame_part_now();
    const r4_occ_fine_tri* ft = S.ft.data();
    const u32 n_ft = u32(S.ft.size());
    const int rows = S.A.rows();
    const u32 slots = xrTasks::Slots();
    const u32 helpers = u32(GetCurrentThreadId()) == S.st_thread ? slots : (slots > 1 ? slots - 1 : 1u);
    const u32 nb = std::max(1u, std::min(helpers, 8u));
    const int band = (rows + int(nb) - 1) / int(nb);
    xrTasks::ParallelFor(nb, 1, [&S, ft, n_ft, rows, band](u32 b, u32 e) {
        for (u32 k = b; k < e; ++k) {
            const int y0 = int(k) * band, y1 = std::min(rows, y0 + band);
            S.A.clear_rows(y0, y1);
            S.A.rasterize_rows(ft, n_ft, y0, y1);
        }
    });
    const u64 tr = frame_part_now();
    const int strip = (kFineW + int(nb) - 1) / int(nb);
    xrTasks::ParallelFor(nb, 1, [&S, strip](u32 b, u32 e) {
        for (u32 k = b; k < e; ++k)
            S.A.finish_cols(int(k) * strip, std::min(kFineW, int(k + 1) * strip));
    });
    const u64 tf = frame_part_now();
    g_w.store(kFineW, std::memory_order_relaxed);
    g_h.store(S.st_H, std::memory_order_relaxed);
    g_bands.store(nb, std::memory_order_relaxed);
    if (ps_cpu_frame_stats) {
        g_real[kRFrames].fetch_add(1, std::memory_order_relaxed);
        g_real[kRTA].fetch_add(tf - S.st_t0, std::memory_order_relaxed);
        g_real[kRTris].fetch_add(n_tris, std::memory_order_relaxed);
        g_real[kRTPrep].fetch_add(tp - tb, std::memory_order_relaxed);
        g_real[kRTOrder].fetch_add(tq - tb, std::memory_order_relaxed);
        g_real[kRTRaster].fetch_add(tr - tp, std::memory_order_relaxed);
        g_real[kRTFinish].fetch_add(tf - tr, std::memory_order_relaxed);
    }
    g_frame_a.store(S.st_frame, std::memory_order_release);
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the check of the 5 s window ( "cpu_frame_stats 1", on
// the HOM thread after (a) is ready ): the same triangles into B the old way ( T.raster + rasterize + finish ), the
// level-0 cells of A and B that differ counted ( must be 0 ) - as in 8d-3b
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: перевірка вікна 5 с ( "cpu_frame_stats 1", у потоці
// HOM після того, як (a) готове ): ті самі трикутники в B старим шляхом ( T.raster + rasterize + finish ), клітинки
// рівня 0, що відрізняються в A і B, рахуються ( має бути 0 ) - як у 8d-3b
void a_check(fine_state& S) {
    if (!ps_cpu_frame_stats || !g_check_due.exchange(false, std::memory_order_relaxed))
        return;
    S.B.resize(kFineW, S.st_H);
    S.B.clear();
    for (const r4_occ_fine_tri& f : S.ft) {
        occTri& T = *f.T;
        T.raster[0] = f.v[0];
        T.raster[1] = f.v[1];
        T.raster[2] = f.v[2];
        S.B.rasterize(&T);
    }
    S.B.finish();
    g_real[kRChecks].fetch_add(1, std::memory_order_relaxed);
    g_real[kRCheckDiff].fetch_add(S.A.diff(S.B), std::memory_order_relaxed);
}

// (b), step 1: the level.cform triangles that stay - closer than kCformRange along the view ( the view's sides + a far
// plane at that range, or the view's own far plane if it is nearer ), of a material that is cover, facing the eye ( the
// stock rule: the normal of Fplane::build( v0, v1, v2 ), the eye on its side ), at most kCformMax.
// (b), крок 1: трикутники level.cform, що лишаються - ближчі за kCformRange уздовж погляду ( бічні площини виду +
// дальня площина на цій відстані або власна дальня площина виду, якщо вона ближча ), з матеріалу, що є заслоном, лицем
// до ока ( стокове правило: нормаль Fplane::build( v0, v1, v2 ), око з її боку ), щонайбільше kCformMax.
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: + n_nocover, n_back
// ( left out by the material / as back-facing )
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: + n_nocover, n_back
// ( відкинуті за матеріалом / як звернені тильним боком )
u32 b_keep(fine_state& S, Fmatrix& FT, u64& n_range, u64& n_nocover, u64& n_back, u64& n_over) {
    S.tb.clear();
    S.tv.clear();
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: + tm
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: + tm
    S.tm.clear();
    S.bv = nullptr;
    CDB::MODEL* M = g_pGameLevel ? g_pGameLevel->ObjectSpace.GetStaticModel() : nullptr;
    if (!M || M->get_tris_count() <= 0)
        return 0;
    const u32 n_mtl = GMLib.CountMaterial();
    if (S.no_cover.size() != n_mtl) {
        // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1:
        // cover = no flag of kNoCover and fis_zero( fVisTransparencyFactor ); each material written to the log once
        // ( the rule's check )
        // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1:
        // заслін = жодного прапорця kNoCover і fis_zero( fVisTransparencyFactor ); кожен матеріал записано в журнал
        // один раз ( перевірка правила )
        S.no_cover.assign(n_mtl, 1);
        u32 n_cover = 0;
        for (u32 i = 0; i < n_mtl; ++i) {
            const SGameMtl* m = GMLib.GetMaterialByIdx(u16(i));
            // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: + not glass ( a name with
            // "glass" ): his test 23:16 - materials\glass has vision transparency 0 ( the AI does not see through
            // it ), the screen does
            // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: + не скло ( назва з
            // "glass" ): його тест 23:16 - materials\glass має прозорість для зору 0 ( ШІ крізь нього не бачить ), а
            // екран показує крізь нього
            const char* mname = m ? m->m_Name.c_str() : nullptr;
            const bool cover = m && !m->Flags.is_any(kNoCover) && fis_zero(m->fVisTransparencyFactor) &&
                               !(mname && strstr(mname, "glass"));
            S.no_cover[i] = u8(cover ? 0 : 1);
            n_cover += cover ? 1u : 0u;
            if (m) {
                const char* name = m->m_Name.c_str();
                Msg("* Occlusion ruler 8d-2a material %u %s: flags 0x%08X, vision transparency %.3f, shoot %.3f, "
                    "flotation %.3f -> %s",
                    i, name ? name : "?", m->Flags.get(), m->fVisTransparencyFactor, m->fShootFactor,
                    m->fFlotationFactor, cover ? "cover" : "no cover");
            }
        }
        Msg("* Occlusion ruler 8d-2a materials: %u, cover %u", n_mtl, n_cover);
    }
    // the far plane moved nearer: its normal stays, so its cached box corner stays right
    // дальню площину посунуто ближче: її нормаль та сама, тож її збережений кут рамки лишається правильним
    CFrustum F;
    F.CreateFromMatrix(FT, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    CFrustum::fplane& far_p = F.planes[F.p_count - 1];
    const float d_range = -far_p.n.dotproduct(S.eye) - kCformRange;
    if (d_range > far_p.d)
        far_p.d = d_range;
    S.xrc->frustum_options(0);
    S.xrc->frustum_query(M, F);
    const CDB::TRI* tris = M->get_tris();
    const u32 n_tab = u32(S.no_cover.size());
    const u32 n_res = u32(S.xrc->r_count());
    n_range += n_res;
    S.tb.reserve(std::min(n_res, kCformMax));
    S.tv.reserve(size_t(std::min(n_res, kCformMax)) * 3);
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: + tm
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: + tm
    S.tm.reserve(std::min(n_res, kCformMax));
    occTri T = {};
    T.adjacent[0] = T.adjacent[1] = T.adjacent[2] = reinterpret_cast<occTri*>(-1); // no neighbour ( HOM.cpp Load )
    for (const CDB::RESULT *it = S.xrc->r_begin(), *end = S.xrc->r_end(); it != end; ++it) {
        const u32 mtl = it->material;
        if (mtl >= n_tab || S.no_cover[mtl]) {
            // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: counted
            // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: пораховано
            ++n_nocover;
            continue;
        }
        Fvector e1, e2, n, to_eye;
        e1.sub(it->verts[0], it->verts[1]);
        e2.sub(it->verts[0], it->verts[2]);
        n.crossproduct(e1, e2);
        to_eye.sub(S.eye, it->verts[0]);
        if (!(n.dotproduct(to_eye) > 0.f)) {
            // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: counted
            // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: пораховано
            ++n_back;
            continue;
        }
        if (S.tb.size() >= kCformMax) {
            ++n_over;
            continue;
        }
        S.tb.push_back(T);
        const CDB::TRI& tri = tris[it->id];
        S.tv.push_back(tri.verts[0]);
        S.tv.push_back(tri.verts[1]);
        S.tv.push_back(tri.verts[2]);
        // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: its game material ( b_cover_of )
        // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: його ігровий матеріал ( b_cover_of )
        S.tm.push_back(u16(mtl));
    }
    S.bv = M->get_verts();
    return u32(S.tb.size());
}

// (b), step 2: two kept triangles that share an edge ( the same 2 vertex indices of level.cform ) become neighbours
// ( adjacent[ the edge ] ), as CDB::Collector::calc_adjacency joins the level.hom triangles at HOM's load; the raster
// code fills the edge cells and the cracks only between neighbours ( r4_occ_fine: shared ). An edge of 3+ kept
// triangles joins none of them; a missing neighbour stays ( occTri* )-1, never nullptr ( nullptr = an empty cell ).
// (b), крок 2: два трикутники, що лишилися і мають спільне ребро ( ті самі 2 індекси вершин level.cform ), стають
// сусідами ( adjacent[ ребро ] ), як CDB::Collector::calc_adjacency з'єднує трикутники level.hom під час завантаження
// HOM; код растеризації заповнює комірки ребер і щілини лише між сусідами ( r4_occ_fine: shared ). Ребро 3+ трикутників
// не з'єднує жодного з них; відсутній сусід лишається ( occTri* )-1, ніколи nullptr ( nullptr = порожня комірка ).
void b_join(fine_state& S, u32 nb) {
    u32 bits = 10;
    while ((size_t(1) << bits) < size_t(nb) * 6) // the table >= 2 x the edges / таблиця >= 2 x ребер
        ++bits;
    const u32 size = 1u << bits, mask = size - 1;
    S.hk.assign(size, kEmpty);
    S.h0.resize(size);
    S.h1.resize(size);
    for (u32 i = 0; i < nb; ++i) {
        for (u32 k = 0; k < 3; ++k) {
            u32 a = S.tv[i * 3 + k], b = S.tv[i * 3 + (k + 1) % 3];
            if (a == b)
                continue;
            if (a > b)
                std::swap(a, b);
            const u64 key = (u64(a) << 32) | u64(b);
            u32 h = u32((key * 0x9E3779B97F4A7C15ull) >> (64 - bits));
            while (S.hk[h] != kEmpty && S.hk[h] != key)
                h = (h + 1) & mask;
            const u32 e = i * 3 + k;
            if (S.hk[h] == kEmpty) {
                S.hk[h] = key;
                S.h0[h] = e;
                S.h1[h] = kNone;
            } else if (S.h1[h] == kNone)
                S.h1[h] = e;
            else
                S.h1[h] = kMulti;
        }
    }
    for (u32 h = 0; h < size; ++h) {
        if (S.hk[h] == kEmpty || S.h1[h] >= kMulti)
            continue;
        const u32 e0 = S.h0[h], e1 = S.h1[h];
        S.tb[e0 / 3].adjacent[e0 % 3] = &S.tb[e1 / 3];
        S.tb[e1 / 3].adjacent[e1 % 3] = &S.tb[e0 / 3];
    }
}

// (b), step 3: the kept triangles into B, clipped by the near plane as in (a); a triangle fully on the plane's inner
// side skips ClipPoly ( it would give the same triangle, or none if two corners are within EPS_S: xrCDB\Frustum.cpp ).
// (b), крок 3: трикутники, що лишилися, у B, обрізані ближньою площиною, як у (a); трикутник цілком із внутрішнього
// боку площини минає ClipPoly ( той дав би той самий трикутник або жодного, якщо два кути ближчі за EPS_S:
// xrCDB\Frustum.cpp ).
void b_raster(fine_state& S, u32 nb, const Fmatrix& X, const CFrustum& clip, u64& n_drawn, u64& n_cells) {
    const Fvector* V = S.bv;
    const Fplane& np = clip.planes[0]; // the near plane, the only one of clip / ближня площина, єдина в clip
    sPoly src, dst;
    for (u32 i = 0; i < nb; ++i) {
        occTri& T = S.tb[i];
        const Fvector& v0 = V[S.tv[i * 3 + 0]];
        const Fvector& v1 = V[S.tv[i * 3 + 1]];
        const Fvector& v2 = V[S.tv[i * 3 + 2]];
        u32 px = 0;
        if (np.classify(v0) < 0.f && np.classify(v1) < 0.f && np.classify(v2) < 0.f) {
            if (v0.similar(v1, EPS_S) || v1.similar(v2, EPS_S) || v2.similar(v0, EPS_S))
                continue;
            X.transform(T.raster[0], v0);
            X.transform(T.raster[1], v1);
            X.transform(T.raster[2], v2);
            px = S.B.rasterize(&T);
        } else {
            src.clear();
            dst.clear();
            src.push_back(v0);
            src.push_back(v1);
            src.push_back(v2);
            sPoly* P = clip.ClipPoly(src, dst);
            if (!P)
                continue;
            const int limit = static_cast<int>(P->size()) - 1;
            for (int k = 1; k < limit; ++k) {
                X.transform(T.raster[0], (*P)[0]);
                X.transform(T.raster[1], (*P)[k]);
                X.transform(T.raster[2], (*P)[k + 1]);
                px += S.B.rasterize(&T);
            }
        }
        if (px) {
            ++n_drawn;
            n_cells += px;
        }
    }
}

// = xrRenderCommon\HOM.cpp xform_b0 / xform_b1 ( X-Ray ), copied: a box corner -> the viewport 0..1 rectangle and the
// nearest depth; TRUE = the corner at or behind the eye ( the box counts as visible ).
// = xrRenderCommon\HOM.cpp xform_b0 / xform_b1 ( X-Ray ), скопійовано: кут рамки -> прямокутник області перегляду 0..1
// і найближча глибина; TRUE = кут на рівні ока або за ним ( рамка вважається видимою ).
inline BOOL fine_b0(Fvector2& min, Fvector2& max, float& minz, const Fmatrix& X, float _x, float _y, float _z) {
    float z = _x * X._13 + _y * X._23 + _z * X._33 + X._43;
    if (z < EPS) return TRUE;
    float iw = 1.f / (_x * X._14 + _y * X._24 + _z * X._34 + X._44);
    min.x = max.x = (_x * X._11 + _y * X._21 + _z * X._31 + X._41) * iw;
    min.y = max.y = (_x * X._12 + _y * X._22 + _z * X._32 + X._42) * iw;
    minz = z * iw;
    return FALSE;
}

inline BOOL fine_b1(Fvector2& min, Fvector2& max, float& minz, const Fmatrix& X, float _x, float _y, float _z) {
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

// = xrRenderCommon\HOM.cpp r4_hom_box_worker ( inside = false ), copied: the rectangle against HOM's own level 0 now
// ( 64 x 64, the stock rounding to the nearest cell ); TRUE = visible.
// = xrRenderCommon\HOM.cpp r4_hom_box_worker ( inside = false ), скопійовано: прямокутник проти власного рівня 0 HOM
// зараз ( 64 x 64, стокове округлення до найближчої комірки ); TRUE = видимий.
BOOL hom_now(const Fvector2& min, const Fvector2& max, float z) {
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

double pct(double part, double all) { return all > 0 ? 100.0 * part / all : 0.0; }
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b - the (b) cover of a box rectangle that B hides and
// A does not ( r4_occ_fine_flags, the main thread, this frame's buffers ): the cells B.test() reads; a cell whose
// triangle ( B.cell ) is one of this frame's (b) triangles ( tb ) counts for its game material ( tm ), up to 4
// materials. Returns ( the material of most cells + 1 ) << 8 | its share of all the rectangle's cells, % << 16; 0 =
// none. For the log of the false hides only.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b - заслін (b) прямокутника рамки, який B ховає, а A
// ні ( r4_occ_fine_flags, головний потік, буфери цього кадру ): комірки, які читає B.test(); комірка, чий трикутник
// ( B.cell ) - один із трикутників (b) цього кадру ( tb ), рахується за його ігровим матеріалом ( tm ), до 4
// матеріалів. Повертає ( матеріал більшості комірок + 1 ) << 8 | його частка всіх комірок прямокутника, % << 16; 0 =
// жодного. Лише для журналу хибних сховань.
u32 b_cover_of(const fine_state& S, const Fvector2& min, const Fvector2& max) {
    int x0, y0, x1, y1;
    if (S.tb.empty() || S.tm.size() != S.tb.size() || !S.B.rect(min.x, min.y, max.x, max.y, x0, y0, x1, y1))
        return 0;
    const uintptr_t t0 = uintptr_t(S.tb.data());
    const uintptr_t t1 = t0 + S.tb.size() * sizeof(occTri);
    u16 m[4] = {};
    u32 c[4] = {};
    u32 used = 0, all = 0;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            ++all;
            const uintptr_t T = uintptr_t(S.B.cell(x, y));
            if (T < t0 || T >= t1)
                continue; // no triangle or not (b) / немає трикутника або не (b)
            const u16 mtl = S.tm[(T - t0) / sizeof(occTri)];
            u32 k = 0;
            while (k < used && m[k] != mtl)
                ++k;
            if (k == used) {
                if (used == 4)
                    continue; // a 5th material: not counted / 5-й матеріал: не пораховано
                m[used++] = mtl;
            }
            ++c[k];
        }
    }
    u32 best = 0;
    for (u32 k = 1; k < used; ++k)
        if (c[k] > c[best])
            best = k;
    if (!used || m[best] > 254)
        return 0;
    return ((u32(m[best]) + 1) << 8) | ((c[best] * 100 / all) << 16);
}

} // namespace

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c ( r4_occ_ruler.h ): the real test alone - (a) handed
// to the task workers before HOM's own buffer ( a_build ). Everything the task reads is set here first ( A's size,
// the view's copies, xf01 / eye / far_m as r4_occ_fine_frame sets them ) or does not change in the frame ( level.hom,
// the triangles' flags / plane / center; Render_DB writes only their raster / skip ); nobody tests by A until
// g_frame_a names this frame. r4_occ_fine_frame waits for it ( the same CHOM::Render ).
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c ( r4_occ_ruler.h ): сама справжня перевірка - (a)
// передається робітникам задач до власного буфера HOM ( a_build ). Усе, що читає задача, ставиться тут спершу
// ( розмір A, копії виду, xf01 / eye / far_m, як їх ставить r4_occ_fine_frame ) або не змінюється в кадрі
// ( level.hom, flags / plane / center трикутників; Render_DB пише лише їхні raster / skip ); ніхто не перевіряє
// буфером A, доки g_frame_a не назве цей кадр. r4_occ_fine_frame чекає на неї ( той самий CHOM::Render ).
void r4_occ_fine_start(CDB::MODEL* hom_model, occTri* hom_tris, CFrustum& base) {
    fine_state& S = g_fs;
    const bool ruler = ps_r__occ_ruler == 2 && ps_cpu_frame_stats;
    if (ruler || ps_r__occ_fine <= 0 || !hom_model || !hom_tris)
        return;
    if (S.bv)
        fine_free(S);
    if (!S.xrc)
        S.xrc = xr_new<CDB::COLLIDER>();
    S.st_t0 = frame_part_now();
    int H = 144;
    if (Device.dwWidth > 0)
        H = iFloor(float(kFineW) * float(Device.dwHeight) / float(Device.dwWidth) + .5f);
    clamp(H, 16, 256);
    S.A.resize(kFineW, H);
    // the frame's main view, as in r4_occ_fine_frame below / основний вид кадру, як у r4_occ_fine_frame нижче
    Fmatrix& FT = Device.mFullTransform_saved;
    const float w2 = float(kFineW) / 2.f, h2 = float(H) / 2.f;
    const Fmatrix vp = {w2, 0.0f, 0.0f, 0.0f, 0.0f, -h2, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, w2, h2, 0.0f, 1.0f};
    const Fmatrix vp01 = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f,
                          0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f, 1.0f};
    S.st_X.mul(vp, FT);
    S.xf01.mul(vp01, FT);
    S.eye = Device.vCameraPosition_saved;
    {
        CFrustum ff;
        ff.CreateFromMatrix(FT, FRUSTUM_P_FAR);
        S.far_m = ff.p_count ? -ff.planes[0].d - ff.planes[0].n.dotproduct(S.eye) : 0.f;
    }
    S.st_clip.CreateFromMatrix(FT, FRUSTUM_P_NEAR);
    S.st_base = base;
    S.st_H = H;
    S.st_model = hom_model;
    S.st_tris = hom_tris;
    S.st_thread = u32(GetCurrentThreadId());
    S.st_frame = Device.dwFrame;
    xrTasks::Run(S.st_group, [] { a_build(g_fs); });
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the frame's buffers, on the HOM thread ( CHOM::Render,
// after HOM's own buffer; r4_occ_ruler.h ). Off ( not "r__occ_ruler 2" or not "cpu_frame_stats 1" ): the big arrays
// are freed, nothing drawn.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - буфери кадру, у потоці HOM ( CHOM::Render, після
// власного буфера HOM; r4_occ_ruler.h ). Вимкнено ( не "r__occ_ruler 2" або не "cpu_frame_stats 1" ): великі масиви
// звільнено, нічого не малюється.
void r4_occ_fine_frame(CDB::MODEL* hom_model, occTri* hom_tris, CFrustum& base) {
    fine_state& S = g_fs;
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the (a) r4_occ_fine_start handed out this frame -
    // waited for first ( nothing below may free or resize what it uses ), then the check; nothing else here
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: (a), яке r4_occ_fine_start передав у цьому кадрі, -
    // спершу чекаємо на нього ( ніщо нижче не може звільнити чи змінити те, що воно використовує ), потім
    // перевірка; більше нічого тут
    if (S.st_frame == Device.dwFrame) {
        const u64 tw = frame_part_now();
        xrTasks::Wait(S.st_group);
        const u64 tj = frame_part_now();
        S.st_frame = 0xFFFFFFFFu;
        if (ps_cpu_frame_stats) {
            g_real[kRTOwn].fetch_add(tw - S.st_t0, std::memory_order_relaxed);
            g_real[kRTJoin].fetch_add(tj - tw, std::memory_order_relaxed);
        }
        a_check(S);
        return;
    }
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: on also for the real test ( "r__occ_fine" > 0 ); the
    // real test alone makes A only, and an earlier ruler's (b) arrays go first ( fine_free; the query object is made
    // again below )
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: увімкнено й для справжньої перевірки
    // ( "r__occ_fine" > 0 ); сама справжня перевірка робить лише A, а масиви (b) попереднього заміру спершу
    // звільняються ( fine_free; об'єкт запитів робиться знову нижче )
    const bool ruler = ps_r__occ_ruler == 2 && ps_cpu_frame_stats;
    if (!ruler && ps_r__occ_fine <= 0) {
        if (S.xrc)
            fine_free(S);
        return;
    }
    if (!ruler && S.bv)
        fine_free(S);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the real test alone is made by r4_occ_fine_start
    // ( waited for above ); not handed out this frame ( "r__occ_fine" turned on between the two ) = the stock test
    // this frame
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: саму справжню перевірку робить r4_occ_fine_start
    // ( на неї чекали вище ); не передано в цьому кадрі ( "r__occ_fine" увімкнено між ними ) = стокова перевірка
    // цього кадру
    if (!ruler)
        return;
    if (!hom_model || !hom_tris)
        return;
    if (!S.xrc)
        S.xrc = xr_new<CDB::COLLIDER>();
    const u64 t0 = frame_part_now();
    int H = 144;
    if (Device.dwWidth > 0)
        H = iFloor(float(kFineW) * float(Device.dwHeight) / float(Device.dwWidth) + .5f);
    clamp(H, 16, 256);
    S.A.resize(kFineW, H);
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: B only with the ruler
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: B лише із заміром
    if (ruler)
        S.B.resize(kFineW, H);
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: A cleared here only with the ruler ( the real
    // test alone clears it by rows on the threads that draw it, below )
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: A очищається тут лише із заміром ( сама справжня
    // перевірка очищає його рядками в потоках, що його малюють, нижче )
    if (ruler) {
        S.A.clear();
        S.B.clear();
    }
    // the frame's main view, as CHOM::Render_DB ( R4: the view the device saved before the drawing started )
    // основний вид кадру, як у CHOM::Render_DB ( R4: вид, який пристрій зберіг до початку малювання )
    Fmatrix& FT = Device.mFullTransform_saved;
    const float w2 = float(kFineW) / 2.f, h2 = float(H) / 2.f;
    const Fmatrix vp = {w2, 0.0f, 0.0f, 0.0f, 0.0f, -h2, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, w2, h2, 0.0f, 1.0f};
    const Fmatrix vp01 = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f, 1.0f};
    Fmatrix X;
    X.mul(vp, FT);
    S.xf01.mul(vp01, FT);
    S.eye = Device.vCameraPosition_saved;
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: the far plane's distance along the view
    // ( CreateFromMatrix: unit planes, the far one's normal points out of the view, as b_keep uses it )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: відстань дальньої площини вздовж погляду
    // ( CreateFromMatrix: одиничні площини, нормаль дальньої дивиться з виду, як її бере b_keep )
    {
        CFrustum ff;
        ff.CreateFromMatrix(FT, FRUSTUM_P_FAR);
        S.far_m = ff.p_count ? -ff.planes[0].d - ff.planes[0].n.dotproduct(S.eye) : 0.f;
    }
    CFrustum clip;
    clip.CreateFromMatrix(FT, FRUSTUM_P_NEAR);

    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: + b_nocover, b_back ( b_keep )
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: + b_nocover, b_back ( b_keep )
    u64 a_tris = 0, a_cells = 0, b_range = 0, b_nocover = 0, b_back = 0, b_over = 0, b_drawn = 0, b_cells = 0;
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: + with_b = the ruler
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: + with_b = замір
    pass_a(S, hom_model, hom_tris, base, X, clip, a_tris, a_cells, ruler);
    const u64 t1 = frame_part_now();
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: the real test alone never comes here
    // ( r4_occ_fine_start / a_build make its (a) ); with the ruler A is finished below, with B
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: сама справжня перевірка сюди не доходить
    // ( її (a) роблять r4_occ_fine_start / a_build ); із заміром A завершується нижче, разом із B
    const u32 nb = b_keep(S, FT, b_range, b_nocover, b_back, b_over);
    const u64 t2 = frame_part_now();
    if (nb)
        b_join(S, nb);
    const u64 t3 = frame_part_now();
    if (nb)
        b_raster(S, nb, X, clip, b_drawn, b_cells);
    const u64 t4 = frame_part_now();
    S.A.finish();
    S.B.finish();
    const u64 t5 = frame_part_now();

    const std::memory_order r = std::memory_order_relaxed;
    g_sum[kFrames].fetch_add(1, r);
    g_sum[kTA].fetch_add(t1 - t0, r);
    g_sum[kTBQ].fetch_add(t2 - t1, r);
    g_sum[kTBJ].fetch_add(t3 - t2, r);
    g_sum[kTBR].fetch_add(t4 - t3, r);
    g_sum[kTF].fetch_add(t5 - t4, r);
    g_sum[kATris].fetch_add(a_tris, r);
    g_sum[kACells].fetch_add(a_cells, r);
    g_sum[kBRange].fetch_add(b_range, r);
    // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: + kBNoCover, kBBack
    // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: + kBNoCover, kBBack
    g_sum[kBNoCover].fetch_add(b_nocover, r);
    g_sum[kBBack].fetch_add(b_back, r);
    g_sum[kBKept].fetch_add(nb, r);
    g_sum[kBOver].fetch_add(b_over, r);
    g_sum[kBDrawn].fetch_add(b_drawn, r);
    g_sum[kBCells].fetch_add(b_cells, r);
    g_w.store(kFineW, r);
    g_h.store(H, r);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: the ruler and the real test together - A is ready
    // for the real test too ( its time = (a) + the finish of A and B )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: замір і справжня перевірка разом - A готовий і
    // для справжньої перевірки ( її час = (a) + завершення A і B )
    if (ps_r__occ_fine > 0) {
        g_real[kRFrames].fetch_add(1, r);
        g_real[kRTA].fetch_add((t1 - t0) + (t5 - t4), r);
        g_real[kRTris].fetch_add(a_tris, r);
        g_frame_a.store(Device.dwFrame, std::memory_order_release);
    }
    g_frame.store(Device.dwFrame, std::memory_order_release);
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the main thread, r4_occ_end: are this frame's
// buffers ready? ( the frame counted as ready / not ready )
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - головний потік, r4_occ_end: чи готові буфери цього
// кадру? ( кадр зараховано як готовий / не готовий )
bool r4_occ_fine_ready() {
    const bool ok = g_frame.load(std::memory_order_acquire) == Device.dwFrame;
    // Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + the far plane and the eye of the window
    // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + дальня площина й око вікна
    if (ok) {
        const float fm = g_fs.far_m;
        g_far_lo = g_ready ? std::min(g_far_lo, fm) : fm;
        g_far_hi = g_ready ? std::max(g_far_hi, fm) : fm;
        g_eye_last = g_fs.eye;
        ++g_ready;
    } else
        ++g_not_ready;
    return ok;
}

// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( r4_occ_ruler.h ) - the real test. r4_occ_fine_now: is
// buffer (a) made for this frame? ( the threads that test read it only then; the HOM thread makes the next frame's
// only after this frame has ended ). r4_occ_fine_box: a box of the main view against it - the 8 corners as HOM.cpp
// _visible ( a corner at or behind the eye = visible ); the nearest depth at or beyond the far plane ( z >= 1: the
// GPU clips the whole box; the stock buffer hides it too ) = hidden; else r4_occ_fine::test ( every cell the
// rectangle touches ). -1 = (a) not made for this frame ( the caller takes the stock test ), 0 = hidden, 1 = visible.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( r4_occ_ruler.h ) - справжня перевірка.
// r4_occ_fine_now: чи зроблено буфер (a) для цього кадру? ( потоки, що перевіряють, читають його лише тоді; потік HOM
// робить буфер наступного кадру лише після кінця цього ). r4_occ_fine_box: рамка основного виду проти нього - 8 кутів,
// як HOM.cpp _visible ( кут на оці або за ним = видно ); найближча глибина на дальній площині або за нею ( z >= 1: GPU
// відтинає всю рамку; стоковий буфер теж її ховає ) = сховано; інакше r4_occ_fine::test ( кожна клітинка, якої
// торкається прямокутник ). -1 = (a) не зроблено для цього кадру ( викликач бере стокову перевірку ), 0 = сховано,
// 1 = видно.
bool r4_occ_fine_now() { return g_frame_a.load(std::memory_order_acquire) == Device.dwFrame; }

int r4_occ_fine_box(const Fbox3& B) {
    const bool stats = ps_cpu_frame_stats != 0;
    if (!r4_occ_fine_now()) {
        if (stats)
            g_real[kRNotReady].fetch_add(1, std::memory_order_relaxed);
        return -1;
    }
    const fine_state& S = g_fs;
    const Fmatrix& X = S.xf01;
    Fvector2 min, max;
    float z;
    int r = 1;
    if (!(fine_b0(min, max, z, X, B.min.x, B.min.y, B.min.z) || fine_b1(min, max, z, X, B.min.x, B.min.y, B.max.z) ||
          fine_b1(min, max, z, X, B.max.x, B.min.y, B.max.z) || fine_b1(min, max, z, X, B.max.x, B.min.y, B.min.z) ||
          fine_b1(min, max, z, X, B.min.x, B.max.y, B.min.z) || fine_b1(min, max, z, X, B.min.x, B.max.y, B.max.z) ||
          fine_b1(min, max, z, X, B.max.x, B.max.y, B.max.z) || fine_b1(min, max, z, X, B.max.x, B.max.y, B.min.z))) {
        if (z >= 1.f) {
            r = 0;
            if (stats)
                g_real[kRFar].fetch_add(1, std::memory_order_relaxed);
        } else if (!S.A.test(min.x, min.y, max.x, max.y, z))
            r = 0;
    }
    if (stats) {
        g_real[kRTests].fetch_add(1, std::memory_order_relaxed);
        if (!r)
            g_real[kRHidden].fetch_add(1, std::memory_order_relaxed);
    }
    return r;
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the main thread, r4_occ_end, after
// r4_occ_fine_ready() == true: the flags of one visual's box - 32 = tested, + 4 = hidden by HOM's buffer now, 8 = by
// (a), 16 = by (a)+(b). The box test of HOM's main view ( HOM.cpp _visible: the 8 corners, a corner at the eye =
// visible ); HOM now = its rounding to the nearest cell, (a) / (a)+(b) = r4_occ_fine::test ( rounded outward ).
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - головний потік, r4_occ_end, після
// r4_occ_fine_ready() == true: прапорці рамки одного візуала - 32 = перевірено, + 4 = схований буфером HOM зараз, 8 =
// (a), 16 = (a)+(b). Перевірка рамки, як в основному виді HOM ( HOM.cpp _visible: 8 кутів, кут на рівні ока =
// видимий ); HOM зараз = його округлення до найближчої комірки, (a) / (a)+(b) = r4_occ_fine::test ( округлення назовні ).
// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + tris ( counted for a box out of the view )
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + tris ( лічаться для рамки поза видом )
u32 r4_occ_fine_flags(const float* mn, const float* mx, u32 tris) {
    const fine_state& S = g_fs;
    Fbox B;
    B.min.set(mn[0], mn[1], mn[2]);
    B.max.set(mx[0], mx[1], mx[2]);
    if (B.contains(S.eye))
        return 32;
    Fvector2 min, max;
    float z;
    const Fmatrix& X = S.xf01;
    if (fine_b0(min, max, z, X, B.min.x, B.min.y, B.min.z) || fine_b1(min, max, z, X, B.min.x, B.min.y, B.max.z) ||
        fine_b1(min, max, z, X, B.max.x, B.min.y, B.max.z) || fine_b1(min, max, z, X, B.max.x, B.min.y, B.min.z) ||
        fine_b1(min, max, z, X, B.min.x, B.max.y, B.min.z) || fine_b1(min, max, z, X, B.min.x, B.max.y, B.max.z) ||
        fine_b1(min, max, z, X, B.max.x, B.max.y, B.max.z) || fine_b1(min, max, z, X, B.max.x, B.max.y, B.min.z))
        return 32;
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: a box fully beyond the far plane ( its
    // nearest depth > 1: every buffer hides it, the GPU clips it ) = flag 64; a box fully off the screen ( its
    // rectangle outside 0..1 ) = flag 128. Such a box is drawn though out of the view ( r__dsgraph_build.cpp
    // add_Static, MT_LOD: the children go in with no test ); the buffers do not test it ( no flag 32 ),
    // r4_occ_fine_print counts it.
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: рамка цілком за дальньою площиною ( її
    // найближча глибина > 1: її ховає кожен буфер, GPU її відсікає ) = прапорець 64; рамка цілком поза екраном ( її
    // прямокутник поза 0..1 ) = прапорець 128. Таку рамку малюють, хоч вона поза видом ( r__dsgraph_build.cpp
    // add_Static, MT_LOD: діти йдуть без перевірки ); буфери її не перевіряють ( без прапорця 32 ), r4_occ_fine_print
    // її лічить.
    if (z > 1.f) {
        ++g_out_n[0];
        g_out_t[0] += tris;
        return 64;
    }
    if (max.x < 0.f || min.x > 1.f || max.y < 0.f || min.y > 1.f) {
        ++g_out_n[1];
        g_out_t[1] += tris;
        return 128;
    }
    u32 f = 32;
    if (!hom_now(min, max, z))
        f |= 4;
    if (!S.A.test(min.x, min.y, max.x, max.y, z))
        f |= 8;
    if (!S.B.test(min.x, min.y, max.x, max.y, z))
        f |= 16;
    // Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: hidden by (a)+(b), not by (a) = (b) hid it:
    // + the game material of its cover ( b_cover_of; the log of the false hides )
    // Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: схований (a)+(b), не (a) = його сховав (b):
    // + ігровий матеріал його заслону ( b_cover_of; журнал хибних сховань )
    if ((f & 24u) == 16u)
        f |= b_cover_of(S, min, max);
    return f;
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the 5 s lines ( r4_occ_print; only "r__occ_ruler 2",
// the window cleared always ). counts = the window's 24 counts of occ_ruler.cs ( r4_grass_gpu.cpp r4_occ_win ), read =
// the results read: 8 tested visuals, 9 their triangles, 10 / 11 hidden by the depth ( the finer GPU test ), 12 / 13,
// 14 / 15, 16 / 17 caught by HOM now / (a) / (a)+(b) ( visuals / triangles ), 18 / 19 / 20 false by HOM now / (a) /
// (a)+(b), 21 the triangles of the false (a)+(b), 22 the dynamic false (a)+(b), 23 hidden by the coarse GPU test.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - рядки кожні 5 с ( r4_occ_print; лише
// "r__occ_ruler 2", вікно очищується завжди ). counts = 24 лічильники вікна occ_ruler.cs ( r4_grass_gpu.cpp r4_occ_win ),
// read = прочитані результати: 8 перевірені візуали, 9 їхні трикутники, 10 / 11 сховані глибиною ( дрібніша перевірка
// GPU ), 12 / 13, 14 / 15, 16 / 17 впіймані HOM зараз / (a) / (a)+(b) ( візуали / трикутники ), 18 / 19 / 20 хибні
// HOM зараз / (a) / (a)+(b), 21 трикутники хибних (a)+(b), 22 динамічні хибні (a)+(b), 23 сховані грубою перевіркою GPU.
void r4_occ_fine_print(const u64* counts, u32 read) {
    u64 s[kSums];
    for (u32 i = 0; i < kSums; ++i)
        s[i] = g_sum[i].exchange(0, std::memory_order_relaxed);
    const u32 ready = g_ready, not_ready = g_not_ready;
    g_ready = g_not_ready = 0;
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: the window's far plane, eye and visuals out
    // of the view, taken and cleared always
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: дальня площина, око й візуали поза видом
    // вікна, взяті й очищені завжди
    const float far_lo = g_far_lo, far_hi = g_far_hi;
    const Fvector eye = g_eye_last;
    u64 out_n[2], out_t[2];
    for (u32 i = 0; i < 2; ++i) {
        out_n[i] = g_out_n[i];
        out_t[i] = g_out_t[i];
        g_out_n[i] = g_out_t[i] = 0;
    }
    // Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3: the line of the real test ( "r__occ_fine" > 0 ); its
    // window is taken and cleared always
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3: рядок справжньої перевірки ( "r__occ_fine" > 0 );
    // її вікно береться й очищається завжди
    u64 rs[kRSums];
    for (u32 i = 0; i < kRSums; ++i)
        rs[i] = g_real[i].exchange(0, std::memory_order_relaxed);
    if (ps_r__occ_fine > 0) {
        const double rms = 1000.0 / double(CPU::qpc_freq);
        const double rn = rs[kRFrames] ? double(rs[kRFrames]) : 1.0;
        // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3b: + the parts of (a) ( the real test alone ),
        // its threads and the check ( the cells of A that differ from the old way, in the checks of the window ); the
        // next (a) makes the next check
        // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3b: + частини (a) ( сама справжня перевірка ), її
        // потоки й перевірка ( клітинки A, що відрізняються від старого шляху, у перевірках вікна ); наступне (a)
        // робить наступну перевірку
        // Edited by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c: (a) = from HOM's start to (a) ready ( it is made
        // in parallel with HOM's own buffer ), + a_prep's query + order, HOM's own buffer and the HOM thread's wait
        // for (a) after it
        // Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c: (a) = від початку HOM до готовності (a) ( воно
        // робиться паралельно з власним буфером HOM ), + запит + порядок a_prep, власний буфер HOM і очікування
        // потоку HOM на (a) після нього
        Msg("* Occlusion 8d-3 ( stage 5; r__occ_fine %d, buffer (a) %d x %d ): (a) %.2f ms a frame from HOM's start "
            "( level.hom triangles %.0f, frames %u ) | box tests %.1f a frame, hidden %.1f ( beyond the far plane %.1f "
            "), (a) not ready %.1f | 8d-3b: (a) = triangles %.2f + draw %.2f + finish %.2f ms, threads %u | check: "
            "cells that differ %llu in %llu checks ( must be 0 ) | 8d-3c: of the triangles query + order %.2f ms | "
            "HOM's own buffer %.2f ms, then the HOM thread waits for (a) %.2f ms",
            ps_r__occ_fine, g_w.load(), g_h.load(), double(rs[kRTA]) * rms / rn, double(rs[kRTris]) / rn,
            u32(rs[kRFrames]), double(rs[kRTests]) / rn, double(rs[kRHidden]) / rn, double(rs[kRFar]) / rn,
            double(rs[kRNotReady]) / rn, double(rs[kRTPrep]) * rms / rn, double(rs[kRTRaster]) * rms / rn,
            double(rs[kRTFinish]) * rms / rn, g_bands.load(), (unsigned long long)rs[kRCheckDiff],
            (unsigned long long)rs[kRChecks], double(rs[kRTOrder]) * rms / rn, double(rs[kRTOwn]) * rms / rn,
            double(rs[kRTJoin]) * rms / rn);
        g_check_due.store(true, std::memory_order_relaxed);
    }
    if (ps_r__occ_ruler != 2)
        return;
    const u64* w = counts;
    const double f = read ? double(read) : 1.0;
    const double tested = double(w[8]), hid = double(w[10]);
    Msg("* Occlusion ruler 8d-2a ( stage 5; CPU buffers %d x %d, (b) = level.cform closer than %.0f m ): visuals tested "
        "%.1f a frame ( triangles %.0f ), hidden behind this frame's depth %.1f = %.1f %% ( the coarse test %.1f ) | "
        "caught of the hidden: HOM now %.1f = %.1f %%, (a) %.1f = %.1f %%, (a)+(b) %.1f = %.1f %% | hidden triangles "
        "%.0f, caught: HOM now %.0f, (a) %.0f, (a)+(b) %.0f | FALSE hides ( the depth shows them ): HOM now %.2f, (a) "
        "%.2f, (a)+(b) %.2f ( dynamic %.2f, triangles %.0f ) a frame",
        g_w.load(), g_h.load(), double(kCformRange), tested / f, double(w[9]) / f, hid / f, pct(hid, tested),
        double(w[23]) / f, double(w[12]) / f, pct(double(w[12]), hid), double(w[14]) / f, pct(double(w[14]), hid),
        double(w[16]) / f, pct(double(w[16]), hid), double(w[11]) / f, double(w[13]) / f, double(w[15]) / f,
        double(w[17]) / f, double(w[18]) / f, double(w[19]) / f, double(w[20]) / f, double(w[22]) / f,
        double(w[21]) / f);
    const double ms = 1000.0 / double(CPU::qpc_freq);
    const double n = s[kFrames] ? double(s[kFrames]) : 1.0;
    Msg("* Occlusion ruler 8d-2a time ( the HOM thread, a frame ): (a) %.2f ms ( level.hom triangles %.0f, cells %.0f ) "
        // Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a fix 1: + not cover, back-facing ( b_keep )
        // Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a, виправлення 1: + 2 лічильники b_keep
        "| (b) query + keep %.2f ms ( in range %.0f, not cover %.0f, back-facing %.0f, kept %.0f, over the cap %.0f ), "
        "joins %.2f ms, raster %.2f ms "
        "( drawn %.0f, cells %.0f ) | finish %.2f ms | buffer frames %u, the main view found them ready %u, not ready %u",
        double(s[kTA]) * ms / n, double(s[kATris]) / n, double(s[kACells]) / n, double(s[kTBQ]) * ms / n,
        double(s[kBRange]) / n, double(s[kBNoCover]) / n, double(s[kBBack]) / n, double(s[kBKept]) / n,
        double(s[kBOver]) / n, double(s[kTBJ]) * ms / n,
        double(s[kTBR]) * ms / n, double(s[kBDrawn]) / n, double(s[kBCells]) / n, double(s[kTF]) * ms / n,
        u32(s[kFrames]), ready, not_ready);
    // Written by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: the far plane, the eye, the visuals out of the
    // view a frame ( r4_occ_fine_flags 64 / 128 )
    // Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: дальня площина, око, візуали поза видом за
    // кадр ( r4_occ_fine_flags 64 / 128 )
    const double fr = ready ? double(ready) : 1.0;
    Msg("* Occlusion ruler 8d-2c ( stage 5 ): the far plane %.1f-%.1f m along the view, the last eye ( %.1f, %.1f, "
        "%.1f ) | drawn though out of the view, not tested by the CPU buffers: beyond the far plane %.2f visuals ( "
        "%.0f triangles ), off the screen %.2f ( %.0f ) a frame",
        far_lo, far_hi, eye.x, eye.y, eye.z, double(out_n[0]) / fr, double(out_t[0]) / fr, double(out_n[1]) / fr,
        double(out_t[1]) / fr);
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b - the name of a game material by its index ( the
// 8d-2b lines, r4_grass_gpu.cpp ); "?" = none
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b - назва ігрового матеріалу за його індексом
// ( рядки 8d-2b, r4_grass_gpu.cpp ); "?" = немає
const char* r4_occ_fine_mtl(u32 idx) {
    const SGameMtl* m = idx < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(u16(idx)) : nullptr;
    const char* name = m ? m->m_Name.c_str() : nullptr;
    return name ? name : "?";
}
