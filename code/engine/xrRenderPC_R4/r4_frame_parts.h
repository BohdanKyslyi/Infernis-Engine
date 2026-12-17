#pragma once
// Written by Ivan Danko, 2026-11-14: item 9 "full measurement" - the render parts of a frame for
// "cpu_frame_stats 1" ( DX11 only ). CRender::Calculate opens a view ( the main one or the 3D
// scope's lens ), each mark ends a part: the work since the boundary before belongs to it - its CPU
// time and a GPU timestamp are taken there ( xrRenderCommon\dxRenderDeviceRender.cpp ). The end of
// CRender::Render counts the view's parts; a view that returned early ( the menu, no level ) is not
// counted. The lens view is one part, its own marks do nothing.
// Створено (Ivan Danko, 2026-11-14): пункт 9 "повний замір" - частини рендеру кадру для
// "cpu_frame_stats 1" ( тільки DX11 ). CRender::Calculate відкриває вид ( основний або лінзи 3D
// прицілу ), кожна позначка завершує частину: робота від попередньої межі належить їй - там
// беруться її час процесора й мітка часу відеокарти ( xrRenderCommon\dxRenderDeviceRender.cpp ).
// Кінець CRender::Render зараховує частини виду; вид, що завершився раніше ( меню, немає рівня ),
// не зараховується. Вид лінзи - одна частина, його власні позначки нічого не роблять.

enum r4_frame_part : u32 {
    R4P_VISIBILITY,  // visibility, HOM, the z-prefill, the main calc
    R4P_GPU_WAIT,    // the wait for the GPU ( the sync point )
    R4P_SCENE,       // the scene into the G-buffer, the light tests, the wallmarks, the rain
    R4P_GRASS,       // the grass ( Details )
    R4P_SSS,         // Screen Space Shaders' contact shadows
    R4P_SUN,         // the sun and its shadows
    R4P_EMISSIVE,    // the emissive geometry
    R4P_LIGHTS,      // the lights and the volumetric blur
    R4P_AO_IL,       // the ambient occlusion and the indirect light
    R4P_COMBINE,     // the combine, the reflections and the water
    R4P_TRANSPARENT, // the forward ( transparent ) geometry
    R4P_POST,        // the post-process
    R4P_LENS,        // the 3D scope's lens view, whole
    R4P_COUNT
};

void r4_frame_parts_pass_begin();   // CRender::Calculate: a view starts
void r4_frame_parts_mark(u32 part); // a part ends here
void r4_frame_parts_pass_end();     // CRender::Render reached its end

// Written by Ivan Danko, 2026-12-03: plan step 3 "visibility on all cores + culling", part 3.1 "the
// measurement" - where the search for what a view shows spends the main thread's time ( "cpu_frame_stats
// 1": r4_R_render.cpp prints it every 5 s, per frame, the main view and the 3D scope lens view apart ).
// Only measured: the work is the same.
// Створено (Ivan Danko, 2026-12-03): крок 3 плану "видимість на всіх ядрах + відсікання", частина 3.1
// "замір" - на що пошук того, що показує вид, витрачає час головного потоку ( "cpu_frame_stats 1":
// r4_R_render.cpp друкує це кожні 5 с, на кадр, окремо основний вид і вид лінзи 3D-прицілу ). Лише
// замір: робота та сама.
enum r4_vis_part : u32 {
    R4V_CALC,  // CRender::Calculate ( r2_R_calculate.cpp )
    R4V_HOM,   // the wait for the frame's occlusion buffer, or its build on this thread ( HOM.cpp )
    R4V_ZFILL, // the z-prefill's search, whole
    R4V_SUN,   // the sun cascades' searches; count = the cascades ( r2_R_sun.cpp )
    R4V_LAMPS, // the shadowed lamps' searches; count = the lamps ( r2_R_lights.cpp )
    R4V_D,     // the deferred pass's search: R4V_D + r4_vis_k
    R4V_T = R4V_D + 8, // the transparent pass's search: R4V_T + r4_vis_k
    // Written by Ivan Danko, 2026-12-08: ruler 2-0 ( culling stage 2 ) - the static meshes of the searches split into
    // the walk and the inserts, the shadow views into the search and the drawing ( r4_vis_split_begin below ). Count:
    // the inserts = the calls of r_dsgraph_insert_static, the static meshes = the searches, the drawing = the
    // cascades / the lamps. R4V_COUNT moves after these parts.
    // Створено (Ivan Danko, 2026-12-08): замір 2-0 ( етап 2 відсікання ) - статичні меші пошуків діляться на обхід
    // і вставки, тіньові види - на пошук і малювання ( r4_vis_split_begin нижче ). Кількість: вставки = виклики
    // r_dsgraph_insert_static, статичні меші = пошуки, малювання = каскади / лампи. R4V_COUNT переходить за ці
    // ділянки.
    R4V_D_INS = R4V_T + 8, // of the deferred pass's static meshes ( R4V_D + R4VK_STATIC ): the inserts
    R4V_T_INS,             // of the transparent pass's static meshes ( R4V_T + R4VK_STATIC ): the inserts
    R4V_SUN_STATIC,        // of the sun cascades' searches ( R4V_SUN ): the static meshes, walk + inserts
    R4V_SUN_INS,           // of R4V_SUN_STATIC: the inserts
    R4V_SUN_DRAW,          // the sun cascades' drawing, the CPU side ( r2_R_sun.cpp )
    R4V_LAMPS_STATIC,      // of the shadowed lamps' searches ( R4V_LAMPS ): the static meshes, walk + inserts
    R4V_LAMPS_INS,         // of R4V_LAMPS_STATIC: the inserts
    R4V_LAMPS_DRAW,        // the shadowed lamps' drawing, the CPU side ( r2_R_lights.cpp )
    // Written by Ivan Danko, 2026-12-08: plan step 3 "the lamps on the GPU", the measurement - the CPU side of the
    // lamps' lighting ( r2_R_lights.cpp render_lights, r4_R_render.cpp ). Count: the lamps or the draws named;
    // R4V_LAMPS_TEXELS = the texels of the shadow maps drawn. R4V_COUNT moves after these parts.
    // Створено (Ivan Danko, 2026-12-08): крок плану 3 "лампи на відеокарті", замір - бік CPU освітлення ламп
    // ( r2_R_lights.cpp render_lights, r4_R_render.cpp ). Кількість: названі лампи або малювання;
    // R4V_LAMPS_TEXELS = текселі намальованих карт тіней. R4V_COUNT переходить за ці ділянки.
    R4V_LAMPS_NORMAL,      // render_lights ( LP_normal: not tested this frame ), whole; count = its shadowed lamps
    R4V_LAMPS_PENDING,     // render_lights ( LP_pending: tested this frame ), whole; count = its shadowed lamps
    R4V_LAMPS_WAIT,        // the reads of the lamps' tests ( the CPU waits for the GPU there ); count = the reads
    R4V_LAMPS_ATLAS,       // count = the shadow map atlases
    R4V_LAMPS_SMAP,        // count = the shadowed lamps drawn into them ( the others had nothing to draw )
    R4V_LAMPS_TEXELS,      // count = the texels of their shadow maps
    R4V_LAMPS_LIT,         // count = the lamps without shadows lit
    R4V_LAMPS_VOLUME,      // count = the volumetric light draws
    // Written by Ivan Danko, 2026-12-09: ruler 2-1 ( culling stage 2b / 2c ) - the "rest" of the shadow views' searches
    // ( r_dsgraph_render_subspace ): the sectors and portals ( count = the searches ), the object list ( q_frustum;
    // count = the objects found ), the dynamic objects ( count = the objects' own calls, renderable_Render ). The sun's
    // three parts and the lamps' three parts go in this order ( r4_vis_split_end ). R4V_COUNT moves after these parts.
    // Створено (Ivan Danko, 2026-12-09): лінійка 2-1 ( етап 2b / 2c відсікання ) - "rest" пошуків видів тіней
    // ( r_dsgraph_render_subspace ): сектори й портали ( кількість = пошуки ), список об'єктів ( q_frustum; кількість =
    // знайдені об'єкти ), динамічні об'єкти ( кількість = власні виклики об'єктів, renderable_Render ). Три частини
    // сонця й три частини ламп ідуть у цьому порядку ( r4_vis_split_end ). R4V_COUNT зсувається після цих частин.
    R4V_SUN_PORTALS,       // of R4V_SUN: the sectors and portals
    R4V_SUN_LIST,          // of R4V_SUN: the object list
    R4V_SUN_DYN,           // of R4V_SUN: the dynamic objects
    R4V_LAMPS_PORTALS,     // of R4V_LAMPS: the sectors and portals
    R4V_LAMPS_LIST,        // of R4V_LAMPS: the object list
    R4V_LAMPS_DYN,         // of R4V_LAMPS: the dynamic objects
    // Written by Ivan Danko, 2026-12-09: ruler 2-2 ( culling stage 2c ) - the dynamic objects of the shadow views'
    // searches split ( r4_vis_split_end ): the objects' own calls ( count = the repeated calls: an object called again
    // in the same search, as its sector has several frusta its sphere passes ), the repeated calls ( count = the
    // visuals new to the search they reached ), the dynamic inserts ( r_dsgraph_insert_dynamic; count = the calls );
    // then the objects called in the frame, each once ( count only ): the sun's, the lamps', both. R4V_COUNT moves
    // after these parts.
    // Створено (Ivan Danko, 2026-12-09): замір 2-2 ( етап 2c відсікання ) - динамічні об'єкти пошуків тіньових
    // видів поділено ( r4_vis_split_end ): власні виклики об'єктів ( кількість = повторні виклики: об'єкт викликано знову
    // в тому самому пошуку, бо його сектор має кілька фрустумів, які проходить його сфера ), повторні виклики ( кількість
    // = нові для пошуку візуали, до яких вони дійшли ), динамічні вставки ( r_dsgraph_insert_dynamic; кількість =
    // виклики ); далі об'єкти, викликані за кадр, кожен один раз ( лише кількість ): сонця, ламп, обох. R4V_COUNT
    // зсувається після цих частин.
    R4V_SUN_CALLS,         // of R4V_SUN_DYN: the objects' own calls
    R4V_SUN_REPEAT,        // of R4V_SUN_CALLS: the repeated calls
    R4V_SUN_DINS,          // of R4V_SUN_CALLS: the dynamic inserts
    R4V_LAMPS_CALLS,       // of R4V_LAMPS_DYN: the objects' own calls
    R4V_LAMPS_REPEAT,      // of R4V_LAMPS_CALLS: the repeated calls
    R4V_LAMPS_DINS,        // of R4V_LAMPS_CALLS: the dynamic inserts
    R4V_SUN_OBJS,          // count = the objects the sun cascades' searches called in the frame
    R4V_LAMPS_OBJS,        // count = the objects the shadowed lamps' searches called in the frame
    R4V_SHADOW_OBJS,       // count = the objects both called in the frame
    // Written by Ivan Danko, 2026-12-09: ruler 2-3 ( culling stage 2c ) - the shadow views' own calls split ( r4_vis_split_end ): the
    // later calls ( not an object's first call in the frame's shadow searches; count = the later calls ), add_Visual's
    // time in all calls ( count = its calls ), add_Visual's time in the later calls ( count unused ). R4V_COUNT moves
    // after these parts.
    // Створено (Ivan Danko, 2026-12-09): замір 2-3 ( етап 2c відсікання ) - власні виклики тіньових видів поділено
    // ( r4_vis_split_end ): пізніші виклики ( не перший виклик об'єкта в тіньових пошуках кадру; кількість = пізніші
    // виклики ), час add_Visual в усіх викликах ( кількість = його виклики ), час add_Visual у пізніших викликах
    // ( кількість не вживається ). R4V_COUNT зсувається після цих частин.
    R4V_SUN_LATER,         // of R4V_SUN_CALLS: the later calls
    R4V_SUN_ADDV,          // of R4V_SUN_CALLS: add_Visual
    R4V_SUN_LADDV,         // of R4V_SUN_LATER: add_Visual
    R4V_LAMPS_LATER,       // of R4V_LAMPS_CALLS: the later calls
    R4V_LAMPS_ADDV,        // of R4V_LAMPS_CALLS: add_Visual
    R4V_LAMPS_LADDV,       // of R4V_LAMPS_LATER: add_Visual
    // Written by Ivan Danko, 2026-12-09: ruler 2-4 ( culling stage 2c ) - add_Visual of the shadow views split by the visual's kind
    // ( count = its calls ): the skeletons, of them CalculateBones in add_leafs_Dynamic ( count = its calls ), the
    // particles ( a group or an effect ). R4V_COUNT moves after these parts.
    // Створено (Ivan Danko, 2026-12-09): замір 2-4 ( етап 2c відсікання ) - add_Visual тіньових видів поділено за видом
    // візуала ( кількість = його виклики ): скелети, з них CalculateBones в add_leafs_Dynamic ( кількість = його
    // виклики ), частинки ( група або ефект ). R4V_COUNT зсувається після цих частин.
    R4V_SUN_ASKEL,         // of R4V_SUN_ADDV: the skeletons
    R4V_SUN_APART,         // of R4V_SUN_ADDV: the particles
    R4V_SUN_BONES,         // of R4V_SUN_ASKEL: CalculateBones
    R4V_LAMPS_ASKEL,       // of R4V_LAMPS_ADDV: the skeletons
    R4V_LAMPS_APART,       // of R4V_LAMPS_ADDV: the particles
    R4V_LAMPS_BONES,       // of R4V_LAMPS_ASKEL: CalculateBones
    R4V_COUNT
};
enum r4_vis_k : u32 {
    R4VK_ALL,       // the whole search
    R4VK_LIST,      // the object list ( frustum query, sort, light track ); count = the objects found
    R4VK_PORTALS,   // the sectors and portals; count = the sectors reached
    R4VK_STATIC,    // the static meshes
    R4VK_DYNAMIC,   // the dynamic objects, lamps and their occlusion tests
    R4VK_OBJECTS,   // of R4VK_DYNAMIC: the objects' own calls ( renderable_Render ); count = the objects
    R4VK_PARTICLES, // the particle effects' batch and calls; count = the effects
    R4VK_HUD        // the HUD ( Render_Last )
};
u64 r4_vis_now();                                // the time now; 0 while "cpu_frame_stats" is off
void r4_vis_add(u32 part, u64 start, u32 count); // add the time since start ( nothing when start is 0 )
void r4_vis_hom_wait(u64 start);                 // add a wait for the occlusion buffer ( any thread )
void r4_vis_view_begin();                        // CRender::Calculate: a view starts
void r4_vis_view_end(bool lens);                 // CRender::Render reached its end

// Written by Ivan Danko, 2026-12-08: ruler 2-0 ( culling stage 2 ) - the static meshes' split of one search
// ( "cpu_frame_stats 1" ). r4_vis_split_begin opens the window ( only while the measurement is on ); in it
// r_dsgraph_insert_static adds the time of each call ( r4_vis_insert_timer ) and r_dsgraph_render_subspace the time
// of its static tree walk; r4_vis_split_end puts both into this view's parts ( u32(-1) = dropped ) and closes the
// window. Only measured: the work is the same.
// Створено (Ivan Danko, 2026-12-08): замір 2-0 ( етап 2 відсікання ) - поділ статичних мешів одного пошуку
// ( "cpu_frame_stats 1" ). r4_vis_split_begin відкриває вікно ( лише коли замір увімкнено ); у ньому
// r_dsgraph_insert_static додає час кожного виклику ( r4_vis_insert_timer ), а r_dsgraph_render_subspace - час
// свого обходу статичного дерева; r4_vis_split_end кладе обидва до ділянок цього виду ( u32(-1) = відкинути ) і
// закриває вікно. Лише замір: робота та сама.
#include "xrEngine/frame_parts.h"
extern bool r4_vis_split_on;    // the window is open
extern u64 r4_vis_split_ins;    // the inserts' time in the window
extern u32 r4_vis_split_n;      // the inserts in the window
extern u64 r4_vis_split_static; // the static tree walks' time in the window
// Written by Ivan Danko, 2026-12-09: ruler 2-1 - the window's "rest" ( r_dsgraph_render_subspace adds, r4_vis_split_end puts them into
// the parts of the sun ( static_part R4V_SUN_STATIC ) or of the lamps ( R4V_LAMPS_STATIC ) )
// Створено (Ivan Danko, 2026-12-09): лінійка 2-1 - "rest" вікна ( r_dsgraph_render_subspace додає, r4_vis_split_end кладе їх до
// частин сонця ( static_part R4V_SUN_STATIC ) або ламп ( R4V_LAMPS_STATIC ) )
extern u64 r4_vis_split_portals; // the sectors and portals' time in the window
extern u64 r4_vis_split_list;    // the object lists' time in the window
extern u32 r4_vis_split_found;   // the objects the lists found
extern u64 r4_vis_split_dyn;     // the dynamic objects' time in the window
extern u32 r4_vis_split_calls;   // the objects' own calls ( renderable_Render ) in the window
// Written by Ivan Danko, 2026-12-09: ruler 2-2 - the window's dynamic objects ( r_dsgraph_render_subspace adds, r4_vis_split_end puts
// them into the parts of the sun or of the lamps ); r4_vis_split_object names an object at its first call in the search
// Створено (Ivan Danko, 2026-12-09): замір 2-2 - динамічні об'єкти вікна ( r_dsgraph_render_subspace додає, r4_vis_split_end кладе
// їх у частини сонця або ламп ); r4_vis_split_object називає об'єкт під час його першого виклику в пошуку
extern u64 r4_vis_split_call_t;   // the objects' own calls' time in the window
extern u64 r4_vis_split_rep_t;    // of it: the repeated calls' time
extern u32 r4_vis_split_rep;      // the repeated calls
extern u32 r4_vis_split_rep_new;  // the visuals new to the search the repeated calls reached
extern u64 r4_vis_split_dins_t;   // the dynamic inserts' time in the window
extern u32 r4_vis_split_dins;     // the dynamic inserts' calls
extern u32 r4_vis_split_dins_new; // of them: a visual new to the search
void r4_vis_split_object(const void* renderable);
// Written by Ivan Danko, 2026-12-09: ruler 2-3 - the window's later calls and add_Visual's time ( r_dsgraph_render_subspace and
// CRender::add_Visual add, r4_vis_split_end puts them into the parts of the sun or of the lamps ); r4_vis_split_first
// = an object's first call in the frame's shadow searches ( it remembers the object )
// Створено (Ivan Danko, 2026-12-09): замір 2-3 - пізніші виклики вікна і час add_Visual ( r_dsgraph_render_subspace і
// CRender::add_Visual додають, r4_vis_split_end кладе їх у частини сонця або ламп ); r4_vis_split_first = перший
// виклик об'єкта в тіньових пошуках кадру ( запам'ятовує об'єкт )
extern u64 r4_vis_split_later_t;  // the later calls' time in the window
extern u32 r4_vis_split_later;    // the later calls
extern u64 r4_vis_split_addv_t;   // add_Visual's time in the window
extern u32 r4_vis_split_addv;     // add_Visual's calls
extern u64 r4_vis_split_laddv_t;  // add_Visual's time in the later calls
bool r4_vis_split_first(const void* renderable);
// Written by Ivan Danko, 2026-12-09: ruler 2-4 - add_Visual's time by the visual's kind and CalculateBones' time in the window
// ( CRender::add_Visual and add_leafs_Dynamic add, r4_vis_split_end puts them into the parts of the sun or the lamps )
// Створено (Ivan Danko, 2026-12-09): замір 2-4 - час add_Visual за видом візуала і час CalculateBones у вікні
// ( CRender::add_Visual і add_leafs_Dynamic додають, r4_vis_split_end кладе їх у частини сонця або ламп )
extern u64 r4_vis_split_askel_t;  // add_Visual's time for the skeletons
extern u32 r4_vis_split_askel;    // its calls
extern u64 r4_vis_split_apart_t;  // add_Visual's time for the particles
extern u32 r4_vis_split_apart;    // its calls
extern u64 r4_vis_split_bones_t;  // CalculateBones' time in add_leafs_Dynamic
extern u32 r4_vis_split_bones;    // its calls
void r4_vis_split_begin();
void r4_vis_split_end(u32 ins_part, u32 static_part);
inline u64 r4_vis_split_now() { return r4_vis_split_on ? frame_part_now() : 0; } // 0 = the window is closed
struct r4_vis_insert_timer { // the time of one r_dsgraph_insert_static call
    u64 start;
    r4_vis_insert_timer() : start(r4_vis_split_now()) {}
    ~r4_vis_insert_timer() {
        if (start) {
            r4_vis_split_ins += frame_part_now() - start;
            ++r4_vis_split_n;
        }
    }
    r4_vis_insert_timer(const r4_vis_insert_timer&) = delete;
    r4_vis_insert_timer& operator=(const r4_vis_insert_timer&) = delete;
};

// Written by Ivan Danko, 2026-12-09: ruler 2-2 - the time of one r_dsgraph_insert_dynamic call; fresh = its visual is new to the search
// Створено (Ivan Danko, 2026-12-09): замір 2-2 - час одного виклику r_dsgraph_insert_dynamic; fresh = його візуал новий для пошуку
struct r4_vis_dyn_insert_timer {
    u64 start;
    bool fresh;
    explicit r4_vis_dyn_insert_timer(bool is_fresh) : start(r4_vis_split_now()), fresh(is_fresh) {}
    ~r4_vis_dyn_insert_timer() {
        if (start) {
            r4_vis_split_dins_t += frame_part_now() - start;
            ++r4_vis_split_dins;
            if (fresh)
                ++r4_vis_split_dins_new;
        }
    }
    r4_vis_dyn_insert_timer(const r4_vis_dyn_insert_timer&) = delete;
    r4_vis_dyn_insert_timer& operator=(const r4_vis_dyn_insert_timer&) = delete;
};

// Written by Ivan Danko, 2026-12-09: ruler 2-3 - the time of one CRender::add_Visual call ( r4.cpp )
// Створено (Ivan Danko, 2026-12-09): замір 2-3 - час одного виклику CRender::add_Visual ( r4.cpp )
struct r4_vis_addv_timer {
    u64 start;
    r4_vis_addv_timer() : start(r4_vis_split_now()) {}
    ~r4_vis_addv_timer() {
        if (start) {
            r4_vis_split_addv_t += frame_part_now() - start;
            ++r4_vis_split_addv;
        }
    }
    r4_vis_addv_timer(const r4_vis_addv_timer&) = delete;
    r4_vis_addv_timer& operator=(const r4_vis_addv_timer&) = delete;
};

// Written by Ivan Danko, 2026-12-09: ruler 2-4 - add_Visual's time by the visual's kind ( 1 = a skeleton, 2 = particles, 0 = not
// measured ), and the time of one CalculateBones call in add_leafs_Dynamic
// Створено (Ivan Danko, 2026-12-09): замір 2-4 - час add_Visual за видом візуала ( 1 = скелет, 2 = частинки, 0 = не
// вимірюється ), і час одного виклику CalculateBones в add_leafs_Dynamic
struct r4_vis_kind_timer {
    u64 start;
    u32 kind;
    explicit r4_vis_kind_timer(u32 k) : start(k ? r4_vis_split_now() : 0), kind(k) {}
    ~r4_vis_kind_timer() {
        if (start) {
            const u64 t = frame_part_now() - start;
            if (kind == 1) {
                r4_vis_split_askel_t += t;
                ++r4_vis_split_askel;
            } else {
                r4_vis_split_apart_t += t;
                ++r4_vis_split_apart;
            }
        }
    }
    r4_vis_kind_timer(const r4_vis_kind_timer&) = delete;
    r4_vis_kind_timer& operator=(const r4_vis_kind_timer&) = delete;
};
struct r4_vis_bones_timer {
    u64 start;
    r4_vis_bones_timer() : start(r4_vis_split_now()) {}
    ~r4_vis_bones_timer() {
        if (start) {
            r4_vis_split_bones_t += frame_part_now() - start;
            ++r4_vis_split_bones;
        }
    }
    r4_vis_bones_timer(const r4_vis_bones_timer&) = delete;
    r4_vis_bones_timer& operator=(const r4_vis_bones_timer&) = delete;
};

// Written by Ivan Danko, 2026-12-06: the new frame system, stage 1 "the measurement by group" ( "cpu_frame_stats 1",
// the main view only ). A sub-part mark splits the GPU time of the part it stands in: the work since the boundary
// before ( a part's or a sub-part's ) belongs to the mark's label. r__dsgraph_render.cpp marks the end of each pixel
// shader group of the scene graph while r4_gpu_groups is on; the group's label is "s:" ( static meshes ) or "d:"
// ( dynamic objects ) + "vertex shader / pixel shader". Every 5 s xrRenderCommon\dxRenderDeviceRender.cpp prints each
// part's sub-parts, avg ms a frame; "rest" = the part's GPU time that no sub-part took. Only measured: the work is the
// same.
// Створено (Ivan Danko, 2026-12-06): нова система кадру, етап 1 "замір за групами" ( "cpu_frame_stats 1", лише
// основний вид ). Мітка підчастини ділить час відеокарти частини, в якій вона стоїть: робота від попередньої межі
// ( частини або підчастини ) належить назві мітки. r__dsgraph_render.cpp позначає кінець кожної групи піксельного
// шейдера графа сцени, поки r4_gpu_groups увімкнено; назва групи - "s:" ( статичні меші ) або "d:" ( динамічні
// об'єкти ) + "вершинний шейдер / піксельний шейдер". Кожні 5 с xrRenderCommon\dxRenderDeviceRender.cpp друкує
// підчастини кожної частини, сер. мс за кадр; "rest" = час відеокарти частини, який не взяла жодна підчастина. Лише
// замір: робота та сама.
struct SVS;
void r4_gpu_sub_mark(const char* label); // a sub-part ends here ( label: a string literal )
void r4_gpu_groups(bool on);             // the scene graph's shader groups are measured while on
void r4_gpu_group_mark(SVS* vs, ID3DPixelShader* ps, bool dynamic); // a shader group of the scene graph ends here

// Written by Ivan Danko, 2026-12-10: Crowd rulers C-3 and C-4 ( plan step 3c, the FPS with
// many NPC; "cpu_frame_stats 1" only; counted, nothing changed ).
// C-3 ( r2_R_lights.cpp ): the shadowed lamps by kind - level lamps, lamps on for less than
// 1 s ( shots, explosions ), lamps on for 1 s or more ( torches, fires ) - and by shape ( a
// spot / a point light's face ): searched, drawn, time.
// C-4 ( ParticleEffect.cpp ): the particle effects of the shadow maps' searches - reached, into
// the passes, into the strict-sorted list, into the heat haze list, drawn - and the shadow views
// with the transparent shadow pass.
// The lines come every 5 s: C-3 after the lamps' line, C-4 after the part B line.
// Створено (Ivan Danko, 2026-12-10): лінійки Crowd C-3 і C-4 ( крок 3в плану, FPS з багатьма
// NPC; лише "cpu_frame_stats 1"; лічиться, нічого не змінюється ).
// C-3 ( r2_R_lights.cpp ): лампи з тінню за видом - лампи рівня, лампи, увімкнені менше 1 с
// ( постріли, вибухи ), лампи, увімкнені 1 с і довше ( ліхтарі, вогнища ) - і за формою
// ( прожектор / грань точкового світла ): знайдено, намальовано, час.
// C-4 ( ParticleEffect.cpp ): ефекти частинок у пошуках карт тіней - дійшли, у проходи, у
// строго відсортований список, у список марева, намальовано - і види тіней з прозорим
// проходом тіні.
// Рядки - кожні 5 с: C-3 після рядка ламп, C-4 після рядка частини B.
class light;
void r4_lamp_kind_add(light* L, u64 ticks, bool drawn); // a lamp's search + drawing ( r2_R_lights.cpp )
void r4_lamp_kind_print(double frames); // the C-3 line, then the window is emptied ( r4_R_render.cpp )
void r4_lamp_kind_reset();              // "cpu_frame_stats 0": the window is emptied
void r4_ps_smap_note(u32 what); // a shadow search's particle effect: 0 reached, 1 passes, 2 sorted, 3 haze
void r4_ps_smap_view(bool lamp, bool drawn, bool special, bool sorted_only); // a shadow view's map is done
