#pragma once
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( plan 8d; KB culling_system.md "Stage 5 = plan 8d" ).
// The main view's deferred search notes every opaque visual it puts into the G-buffer's draw maps ( its box, its
// triangles, whether HOM tested it this frame ); after the grass Hi-Z pyramid of this frame is built
// ( r4_grass_gpu.cpp ), one compute pass ( gamedata\shaders\r3\occ_ruler.cs ) counts the visuals whose box lies fully
// behind this frame's depth = drawn for nothing; the counts come back 3 dispatches later. Only counted
// ( "r__occ_ruler 1" + "cpu_frame_stats 1" + the grass on the GPU with its Hi-Z ): the same picture. A lower bound: a
// box is bigger than its visual; the weapon in hands counts as cover.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( план 8d; база знань culling_system.md "Stage 5 = plan 8d" ).
// Відкладений пошук головного виду записує кожен непрозорий візуал, який він кладе до карт малювання G-буфера ( його
// рамку, його трикутники, чи перевірив його HOM у цьому кадрі ); коли піраміду Hi-Z трави цього кадру побудовано
// ( r4_grass_gpu.cpp ), один обчислювальний прохід ( gamedata\shaders\r3\occ_ruler.cs ) рахує візуали, чия рамка цілком
// лежить за глибиною цього кадру = намальовані даремно; числа повертаються через 3 запуски. Лише підрахунок
// ( "r__occ_ruler 1" + "cpu_frame_stats 1" + трава на GPU з її Hi-Z ): та сама картинка. Нижня межа: рамка більша за
// свій візуал; зброя в руках рахується як заслін.

class dxRender_Visual;

// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: "r__occ_ruler 2" = the ruler 8d-0 + 8d-2a ( below )
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: "r__occ_ruler 2" = замір 8d-0 + 8d-2a ( нижче )
extern int ps_r__occ_ruler; // xrRender_console.cpp: 0 = off, 1 = counted, 2 = counted + 8d-2a
extern bool r4_occ_collect; // true = the main view's deferred search runs and its visuals are noted

void r4_occ_begin(); // before the main view's deferred search ( r4_R_render.cpp )
void r4_occ_end();   // after it
void r4_occ_static(dxRender_Visual* V);                                           // r_dsgraph_insert_static
void r4_occ_dynamic(dxRender_Visual* V, const Fvector& center, const Fmatrix* xf); // r_dsgraph_insert_dynamic
const void* r4_occ_items(u32& count);  // r4_grass_gpu.cpp: this frame's visuals ( 32 bytes each, padded to 64 )
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a: 24 counts ( were 8; occ_ruler.cs )
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a: 24 лічильники ( було 8; occ_ruler.cs )
void r4_occ_result(const u32* counts); // r4_grass_gpu.cpp: the 24 counts of a frame
void r4_occ_note(u32 what);            // r4_grass_gpu.cpp: 0 = a dispatch, 1 = a result not ready, 2 = no shader
void r4_occ_print(double frames);      // the 5 s line ( r4_R_render.cpp, "cpu_frame_stats 1" )

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( r4_occ_fine_ruler.cpp; "r__occ_ruler 2" + "cpu_frame_stats 1" ):
// two finer CPU occlusion buffers drawn after HOM's own on its thread - (a) the same level.hom triangles, (a)+(b) the
// same + the level's static collision triangles ( level.cform ) - and their verdicts on the visuals the ruler 8d-0
// notes: flag 4 = hidden by HOM's buffer now, 8 = by (a), 16 = by (a)+(b), 32 = tested; occ_ruler.cs counts them
// against this frame's depth ( caught / false ). Measured only: nothing in the picture reads them.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( r4_occ_fine_ruler.cpp; "r__occ_ruler 2" + "cpu_frame_stats 1" ):
// два дрібніші буфери затуляння на CPU, намальовані після власного буфера HOM у його потоці - (a) ті самі трикутники
// level.hom, (a)+(b) ті самі + статичні трикутники зіткнень рівня ( level.cform ) - і їхні вердикти щодо візуалів, які
// записує замір 8d-0: прапорець 4 = схований буфером HOM зараз, 8 = (a), 16 = (a)+(b), 32 = перевірено; occ_ruler.cs
// рахує їх проти глибини цього кадру ( впіймано / хибно ). Лише замір: картинка їх не читає.
class occTri; // xrRenderCommon\occRasterizer.h ( CDB::MODEL, CFrustum: known as in HOM.h )
void r4_occ_fine_frame(CDB::MODEL* hom_model, occTri* hom_tris, CFrustum& base); // HOM.cpp CHOM::Render, its thread
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3c ( r4_occ_fine_ruler.cpp; KB culling_system.md
// "8d-3c" ): HOM.cpp CHOM::Render, its thread, before HOM's own buffer - the real test alone ( "r__occ_fine" > 0
// without the ruler ) hands (a) out here as a task to the task workers; r4_occ_fine_frame waits for it after HOM's own
// buffer
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3c ( r4_occ_fine_ruler.cpp; база знань
// culling_system.md "8d-3c" ): HOM.cpp CHOM::Render, його потік, до власного буфера HOM - сама справжня перевірка
// ( "r__occ_fine" > 0 без заміру ) передає (a) тут задачею робітникам задач; r4_occ_fine_frame чекає на неї після
// власного буфера HOM
void r4_occ_fine_start(CDB::MODEL* hom_model, occTri* hom_tris, CFrustum& base);
bool r4_occ_fine_ready();                                // r4_occ_end: this frame's buffers ready? ( the frame counted )
// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + tris ( counted for a box out of the view );
// + the flags 64 = beyond the far plane, 128 = off the screen ( without 32: not tested )
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + tris ( лічаться для рамки поза видом );
// + прапорці 64 = за дальньою площиною, 128 = поза екраном ( без 32: не перевірено )
u32 r4_occ_fine_flags(const float* mn, const float* mx, u32 tris); // r4_occ_end: the flags 4..128 of one visual's box
void r4_occ_fine_print(const u64* counts, u32 read);     // r4_occ_print: the 8d-2a lines ( "r__occ_ruler 2" only )
// Written by Ivan Danko, 2026-12-10: culling stage 5, 8d-3 ( r4_occ_fine_ruler.cpp; KB culling_system.md "8d-3" ): the
// real test. "r__occ_fine" ( xrRender_console.cpp ) > 0: r4_occ_fine_frame makes buffer (a) every frame ( (b) only
// with the ruler 8d-2a ), and CHOM::visible( vis_data& ) / visible_worker ( HOM.cpp ) test the main view's boxes by
// it: r4_occ_fine_box = -1 not made for this frame ( the stock test ), 0 hidden, 1 visible; r4_occ_fine_now = made
// for this frame ( no sync needed ). The line "* Occlusion 8d-3" ( r4_occ_fine_print ) every 5 s.
// Створено (Ivan Danko, 2026-12-10): етап 5 відсікання, 8d-3 ( r4_occ_fine_ruler.cpp; база знань culling_system.md
// "8d-3" ): справжня перевірка. "r__occ_fine" ( xrRender_console.cpp ) > 0: r4_occ_fine_frame робить буфер (a)
// щокадру ( (b) лише із заміром 8d-2a ), а CHOM::visible( vis_data& ) / visible_worker ( HOM.cpp ) перевіряють ним
// рамки основного виду: r4_occ_fine_box = -1 не зроблено для цього кадру ( стокова перевірка ), 0 сховано, 1 видно;
// r4_occ_fine_now = зроблено для цього кадру ( синхронізація не потрібна ). Рядок "* Occlusion 8d-3"
// ( r4_occ_fine_print ) кожні 5 с.
extern int ps_r__occ_fine;           // xrRender_console.cpp: 0 = the stock test, 1 / 2 = buffer (a)
bool r4_occ_fine_now();              // HOM.cpp: buffer (a) made for this frame?
int r4_occ_fine_box(const Fbox3& B); // HOM.cpp: the box test by buffer (a): -1 / 0 / 1

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b ( "r__occ_ruler 2" ): the false hides by name. Each
// tested visual a CPU buffer hides goes with its ring copy ( r4_occ_keep: its texture, type, box, the eye to its box );
// occ_ruler.cs writes 4 bytes a visual after the 24 counts: 1 = hidden by the depth ( occ_hidden_fine ), 2 = by
// occ_hidden, 4 = written, bits 3..7 = the Hi-Z level of the exact test ( 29 = the box reaches the eye, 30 = off the
// screen, 31 = too big: no depth read ), bits 8..19 = the texels of the box's rectangle farther than the box, bits
// 20..31 = all its texels; r4_occ_verdicts gathers the false ones of the 5 s window, r4_occ_print writes them. The
// flags of r4_occ_fine_flags: bits 8..15 = the game material of the (b) cover + 1, bits 16..22 = its share of the
// cells, %.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b ( "r__occ_ruler 2" ): хибні сховання за назвою.
// Кожен перевірений візуал, якого ховає буфер CPU, іде зі своєю копією кільця ( r4_occ_keep: його текстура, тип,
// рамка, відстань від ока до рамки ); occ_ruler.cs пише 4 байти на візуал після 24 лічильників: 1 = схований
// глибиною ( occ_hidden_fine ), 2 = occ_hidden, 4 = записано, біти 3..7 = рівень Hi-Z точної перевірки ( 29 = рамка
// сягає ока, 30 = поза екраном, 31 = завелика: глибину не прочитано ), біти 8..19 = тексели прямокутника рамки, далі
// за рамку, біти 20..31 = усі його тексели; r4_occ_verdicts збирає хибні у вікні 5 с, r4_occ_print пише їх. Прапорці
// r4_occ_fine_flags: біти 8..15 = ігровий матеріал заслону (b) + 1, біти 16..22 = його частка комірок, %.
// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: occ_exact is one Hi-Z level finer ( up to 65
// texels a side ); the verdict's bits 20..31 = the texels of bits 8..19 that are not on the rectangle's edge ( were:
// all its texels ); the false lines also give the eye of the last false frame. The flags of r4_occ_fine_flags: 64 =
// beyond the far plane, 128 = off the screen ( not tested, counted only ).
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: occ_exact на один рівень Hi-Z дрібніше ( до
// 65 текселів на бік ); біти 20..31 вердикту = тексели бітів 8..19, що не на краю прямокутника ( було: усі його
// тексели ); хибні рядки також дають око останнього хибного кадру. Прапорці r4_occ_fine_flags: 64 = за дальньою
// площиною, 128 = поза екраном ( не перевіряються, лише лічаться ).
const char* r4_occ_fine_mtl(u32 idx);         // r4_occ_fine_ruler.cpp: a game material's name ( "?" = none )
void r4_occ_keep(u32 slot);                   // r4_grass_gpu.cpp occ_dispatch: the hidden visuals -> ring copy "slot"
void r4_occ_verdicts(u32 slot, const u32* v); // r4_grass_gpu.cpp occ_dispatch: the verdicts of ring copy "slot"
