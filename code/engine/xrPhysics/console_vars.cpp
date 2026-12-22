#include "stdafx.h"
#include "console_vars.h"

#include "physicscommon.h"

BOOL ph_console::g_bDebugDumpPhysicsStep = 0;
float ph_console::ph_tri_query_ex_aabb_rate = 1.3f;
int ph_console::ph_tri_clear_disable_count = 10;

float ph_console::phBreakCommonFactor = 0.01f;
float ph_console::phRigidBreakWeaponFactor = 1.f;

float ph_console::ph_step_time = fixed_step;

// Written by Ivan Danko, 2026-12-12: step 1.5 (b) - off by default: the old loop ( console "ph_mt_islands" )
// Створено (Ivan Danko, 2026-12-12): крок 1.5 (b) - типово вимкнено: старий цикл ( консоль "ph_mt_islands" )
// Edited by Ivan Danko, 2026-12-12: step 1.5 (b) - ON by default after the A / B ( runs 86-89, the death bursts,
// 10 pairs: the window of the kill - physics -1.7 ms, FPS +3.3 = +8.2 %, better in 10 of 10; the crowd and calm
// windows - no change ). The two lines above this note = the first version's text ( then off ). Off: "ph_mt_islands 0"
// Змінено (Ivan Danko, 2026-12-12): крок 1.5 (b) - типово УВІМКНЕНО після A / B ( прогони 86-89, хвилі смертей,
// 10 пар: вікно смертей - фізика -1.7 мс, FPS +3.3 = +8.2 %, краще в 10 з 10; вікна натовпу і спокою - без змін ).
// Два рядки над цією приміткою - текст першої версії ( тоді вимкнено ). Вимкнути: "ph_mt_islands 0"
int ph_console::ph_mt_islands = 1;