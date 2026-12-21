#pragma once
// Written by Ivan Danko, 2026-12-09: ruler N-0 "the spawn split" ( plan "3+"; xrGame\Level_network_spawn.cpp ) - xrEngine ( device.cpp )
// sets this hook while "cpu_frame_stats 1" and clears it when the measurement is off; xrSound calls it from
// CSoundRender_Core::i_create_source: what 0 = one call ( the search, and the load of a new source ), what 1 = of it,
// a new source loaded from its file; ticks = the performance counter ( CPU::QPC ).
// Створено (Ivan Danko, 2026-12-09): замір N-0 "розклад появи" ( план "3+"; xrGame\Level_network_spawn.cpp ) - xrEngine
// ( device.cpp ) ставить цей гачок, поки "cpu_frame_stats 1", і знімає його, коли замір вимкнено; xrSound викликає його
// з CSoundRender_Core::i_create_source: what 0 = один виклик ( пошук і завантаження нового джерела ), what 1 = з нього
// нове джерело, завантажене зі свого файлу; ticks = лічильник продуктивності ( CPU::QPC ).
#include "Sound.h"

XRSOUND_API extern void (*g_snd_source_hook)(u32 what, u64 ticks);
