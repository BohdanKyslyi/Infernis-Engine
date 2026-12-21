#pragma once
// Written by Ivan Danko, 2026-12-07: the new grass system "grass on the GPU" ( console r__grass_gpu 0/1, the code in
// r4_grass_gpu.cpp, the members in xrRenderCommon\DetailManager.h ). The blades of the grass cache live in GPU memory
// ( uploaded once when a slot is unpacked ), compute shaders cut them for every pass of the frame ( the main view with
// a depth pyramid of this frame, the 3D scope lens, the sun cascades, the lamps ) with the formulas of the old code,
// and each grass type is drawn with one indirect draw a variant. DirectX 11 ( feature level 11_0 ) only; otherwise,
// and with "r__grass_gpu 0", the old way.
// Створено (Ivan Danko, 2026-12-07): нова система трави "трава на GPU" ( консоль r__grass_gpu 0/1, код у
// r4_grass_gpu.cpp, члени в xrRenderCommon\DetailManager.h ). Травинки кешу трави живуть у пам'яті GPU ( завантажуються
// один раз, коли комірку розпаковано ), обчислювальні шейдери відсікають їх для кожного проходу кадру ( основний вид з
// пірамідою глибини цього кадру, лінза 3D-прицілу, каскади сонця, лампи ) за формулами старого коду, і кожен тип трави
// малюється одним непрямим викликом на варіант. Лише DirectX 11 ( рівень можливостей 11_0 ); інакше, і з
// "r__grass_gpu 0", - старим шляхом.

// While CDetailManager::gpu_Load makes the GPU twins of the grass shaders: the name of the GPU copy of a grass vertex
// shader ( deffer_grass -> deffer_grass_gpu, deffer_detail_w_flat -> deffer_detail_w_flat_gpu, deffer_detail_s_flat ->
// deffer_detail_s_flat_gpu ). At any other time, and for any other shader, the name itself. Called by
// CBlender_Compile::r_Pass ( xrRenderCommon\Blender_Recorder_R2.cpp and xrRenderDX10\Blender_Recorder_R3.cpp ).
// Поки CDetailManager::gpu_Load робить GPU-двійників шейдерів трави: ім'я GPU-копії вершинного шейдера трави
// ( deffer_grass -> deffer_grass_gpu, deffer_detail_w_flat -> deffer_detail_w_flat_gpu, deffer_detail_s_flat ->
// deffer_detail_s_flat_gpu ). У будь-який інший час і для будь-якого іншого шейдера - саме ім'я. Викликає
// CBlender_Compile::r_Pass ( xrRenderCommon\Blender_Recorder_R2.cpp і xrRenderDX10\Blender_Recorder_R3.cpp ).
LPCSTR grass_gpu_twin_vs(LPCSTR vs);

// Written by Ivan Danko, 2026-12-07: the shadow twins of the grass ( r4_grass_gpu.cpp, grass_gpu::init ). The sun
// cascades and the lamps drew the grass with its full G-buffer pixel shader, while a shadow map keeps only depth. While
// CDetailManager::gpu_Load makes the shadow twins: the shadow pixel shader of a grass pass ( deffer_grass + deffer_grass
// -> grass_gpu_shadow; deffer_detail_w_flat or deffer_detail_s_flat + deffer_base_aref_flat -> grass_gpu_shadow_flat );
// at any other time, and for any other pass, the pixel shader itself. Called by CBlender_Compile::r_Pass ( the names of
// the pass's vertex and pixel shaders ).
// Створено (Ivan Danko, 2026-12-07): тіньові двійники трави ( r4_grass_gpu.cpp, grass_gpu::init ). Каскади сонця й
// лампи малювали траву її повним піксельним шейдером G-буфера, а карта тіней зберігає лише глибину. Поки
// CDetailManager::gpu_Load робить тіньових двійників: тіньовий піксельний шейдер проходу трави ( deffer_grass +
// deffer_grass -> grass_gpu_shadow; deffer_detail_w_flat або deffer_detail_s_flat + deffer_base_aref_flat ->
// grass_gpu_shadow_flat ); у будь-який інший час і для будь-якого іншого проходу - сам піксельний шейдер. Викликає
// CBlender_Compile::r_Pass ( назви вершинного й піксельного шейдерів проходу ).
LPCSTR grass_gpu_twin_ps(LPCSTR ps, LPCSTR vs);

// Written by Ivan Danko, 2026-12-07: true for a pass whose pixel shader grass_gpu_twin_ps swaps; then
// CBlender_Compile::r_Pass switches the pass's colour writes off ( as the shadow elements of the game's shaders do,
// blender_deffer_aref.cpp ).
// Створено (Ivan Danko, 2026-12-07): true для проходу, чий піксельний шейдер замінює grass_gpu_twin_ps; тоді
// CBlender_Compile::r_Pass вимикає проходу запис кольору ( як це роблять тіньові елементи шейдерів гри,
// blender_deffer_aref.cpp ).
bool grass_gpu_twin_shadow(LPCSTR vs, LPCSTR ps);
