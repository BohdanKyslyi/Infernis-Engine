#pragma once
// Written by Ivan Danko, 2026-12-09: culling stage 2b-1 ( "r__lamp_lists", KB culling_system.md "Stage 2b-1 design" ) -
// the object lists of the shadowed lamps known before their test ( LP_normal ) are found by a task worker while the
// main thread draws the scene ( r2_R_lights.cpp ). A lamp's search takes its list only when the worker built it with
// the same matrix, bit for bit; otherwise the search queries the spatial base as before. "r__lamp_lists 2" = the test:
// the query as before, compared with the worker's list ( "cpu_frame_stats 1" prints the counts every 5 s ).
// Створено (Ivan Danko, 2026-12-09): етап 2b-1 відсікання ( "r__lamp_lists", база culling_system.md "Stage 2b-1 design" ) - списки
// об'єктів ламп з тінню, відомих до їхньої перевірки ( LP_normal ), знаходить робочий потік системи задач, поки
// головний потік малює сцену ( r2_R_lights.cpp ). Пошук лампи бере її список лише тоді, коли робочий потік побудував
// його з тією самою матрицею, біт у біт; інакше пошук робить запит до просторової бази, як раніше. "r__lamp_lists 2" =
// перевірка: запит, як раніше, порівняний зі списком робочого потоку ( "cpu_frame_stats 1" друкує лічильники що 5 с ).
// Written by Ivan Danko, 2026-12-09: culling stage 2b-2 ( "r__lamp_static", KB culling_system.md "Stage 2b-2" ) - the same task also
// goes through each lamp's sectors and portals and walks its static trees ( r2_R_lights.cpp ); the lamp's search puts
// that result into the state its own traversal fills and replays the walk ( r__dsgraph_render.cpp ) when every input is
// the same bit for bit; otherwise the search works as before. "r__lamp_static 2" = the test: the search as before, its
// traversal and the walk of it compared with the worker's.
// Створено (Ivan Danko, 2026-12-09): етап 2b-2 відсікання ( "r__lamp_static", база culling_system.md "Stage 2b-2" ) - та сама задача
// також проходить сектори й портали кожної лампи та обходить її статичні дерева ( r2_R_lights.cpp ); пошук лампи кладе
// цей результат у стан, який заповнює її власний прохід, і повторює обхід ( r__dsgraph_render.cpp ), коли кожен вхід
// той самий біт у біт; інакше пошук працює, як раніше. "r__lamp_static 2" = перевірка: пошук, як раніше, його прохід і
// обхід цього проходу порівняні з тими, що зробив робочий потік.
class light;
void r4_lamp_lists_post(const xr_vector<light*>& lamps); // after the lamp split ( r4_R_render.cpp ): the task
void r4_lamp_lists_end();                                 // after render_lights ( LP_pending ): the task is joined
void r4_lamp_list_arm(light* L);                          // before a lamp's search ( r2_R_lights.cpp )
void r4_lamp_list_disarm();                               // after that search
bool r4_lamp_list_take(xr_vector<ISpatial*>& out, const CFrustum& view); // in the search: true = out holds the list
void r4_lamp_lists_print(double frames);                  // the 5 s lines ( r4_R_render.cpp, "cpu_frame_stats 1" )
bool r4_lamp_static_install(IRender_Sector* sector, Fvector& cop, Fmatrix& xform); // stage 2b-2, in the search before
                                                          // its traversal: true = the worker's traversal is put in
void r4_lamp_static_replay();                             // stage 2b-2: instead of the static walk ( after a true install )
void r4_lamp_static_test(IRender_Sector* sector, Fvector& cop); // "r__lamp_static 2", after the search's traversal
void r4_lamp_static_after();                              // "r__lamp_static 2", after the search's static walk
// Written by Ivan Danko, 2026-12-15: step 2.1 part 3 ( "r__sun_early", r2_R_lights.cpp, r2_R_sun.cpp ) - the searches
// of the sun's cascades are made by task workers while the main thread draws the scene: one task per cascade builds the
// cascade's cull values by the steps of render_sun_cascade ( r4_sun_job_values ) and finds its object list, its
// sectors and portals and the walk of its static trees ( as the lamps' tasks, stages 2b-1 / 2b-2 ). The cascade's
// search takes them only when the values the main thread built are the same bit for bit ( the sector, the frustum, the
// matrix, the position ); otherwise it searches as before. "r__sun_early 2" = the test: the search as before, compared
// with the worker's.
// Створено (Ivan Danko, 2026-12-15): крок 2.1, частина 3 ( "r__sun_early", r2_R_lights.cpp, r2_R_sun.cpp ) - пошуки
// каскадів сонця роблять робочі потоки, поки головний потік малює сцену: одна задача на каскад будує значення
// відсікання каскаду кроками render_sun_cascade ( r4_sun_job_values ) і знаходить його список об'єктів, його сектори й
// портали та обхід його статичних дерев ( як задачі ламп, етапи 2b-1 / 2b-2 ). Пошук каскаду бере їх лише тоді, коли
// значення, які побудував головний потік, ті самі біт у біт ( сектор, піраміда, матриця, позиція ); інакше пошук
// працює, як раніше. "r__sun_early 2" = перевірка: пошук, як раніше, порівняний з тим, що зробив робочий потік.
const u32 R4_SUN_MAX = 4; // the cascades a job takes ( init_cacades makes 3 )
struct r4_sun_in {        // copied by the main thread when the job is handed out
    Fmatrix project, view;    // Device.mProject, Device.mView
    Fvector cam_pos, cam_dir; // Device.vCameraPosition, Device.vCameraDirection
    Fvector sun_pos, sun_dir; // the sun's position and direction
    float size[R4_SUN_MAX];   // m_sun_cascades[ i ].size
    bool reset[R4_SUN_MAX];   // m_sun_cascades[ i ].reset_chain with the sun shafts' rule of render_sun_cascades
    u32 count = 0;            // the cascades
    u32 smapsize = 0;         // RImplementation.o.smapsize
};
struct r4_sun_out {                   // a cascade's cull values ( render_sun_cascade )
    IRender_Sector* sector = nullptr; // cull_sector
    CFrustum frustum;                 // cull_frustum
    Fmatrix xform;                    // cull_xform
    Fvector cop;                      // cull_COP
};
bool r4_sun_job_in(r4_sun_in& in); // r2_R_sun.cpp, the main thread: the inputs; false = no sun cascades this frame
void r4_sun_job_values(const r4_sun_in& in, u32 last, r4_sun_out& out); // r2_R_sun.cpp, a worker: cascade "last"
void r4_sun_arm(u32 cascade, IRender_Sector* sector, const CFrustum& frustum, const Fmatrix& xform,
                const Fvector& cop); // before the cascade's search ( r2_R_sun.cpp )
void r4_sun_disarm();                // after that search
// Written by Ivan Danko, 2026-12-16: step 1.3, "r__mt_bones 2" ( r4_R_render.cpp ) - the bones phase of a sun
// cascade's search: render_sun_cascade marks the search ( r4_mtb_sun_mark ); the search runs the phase of the objects
// it draws, after their list ( r__dsgraph_render.cpp, r4_mtb_sub_phase )
// Створено (Ivan Danko, 2026-12-16): крок 1.3, "r__mt_bones 2" ( r4_R_render.cpp ) - фаза кісток пошуку каскаду
// сонця: render_sun_cascade позначає пошук ( r4_mtb_sun_mark ); пошук виконує фазу об'єктів, які він малює, після
// їхнього списку ( r__dsgraph_render.cpp, r4_mtb_sub_phase )
extern bool r4_mtb_sub_armed;                            // the next search runs the phase ( once )
void r4_mtb_sub_phase(const xr_vector<ISpatial*>& list); // in that search, after its object list
void r4_mtb_sun_mark(bool on);                           // around a cascade's search ( r2_R_sun.cpp )
