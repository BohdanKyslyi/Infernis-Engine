// Written by Ivan Danko, 2026-12-07: the new grass system ( grass on the GPU, "r__grass_gpu 1" ). The GPU copies of
// the grass vertex shaders ( deffer_grass_gpu.vs, deffer_detail_w_flat_gpu.vs, deffer_detail_s_flat_gpu.vs ) take a
// blade from here instead of the constant arrays "array" and "exdata": the compute passes ( grass_gpu_*.cs ) wrote
// the blade's instance ( its blade, its slot, its scale and its width ) into a list, and the draw says which list
// ( grass_gpu_draw.x ). The values are the very ones the old code put into "array" and "exdata"
// ( xrRenderDX10\dx10DetailManager_VS.cpp, hw_Render_dump ). Raw buffers ( ByteAddressBuffer ) only: the engine's
// constant parser stops the game at a StructuredBuffer ( its element shows as a constant of an unknown type,
// xrRenderDX10\dx10r_constants.cpp ).
// Створено (Ivan Danko, 2026-12-07): нова система трави ( трава на GPU, "r__grass_gpu 1" ). GPU-копії вершинних
// шейдерів трави ( deffer_grass_gpu.vs, deffer_detail_w_flat_gpu.vs, deffer_detail_s_flat_gpu.vs ) беруть травинку
// звідси замість масивів констант "array" і "exdata": обчислювальні проходи ( grass_gpu_*.cs ) записали екземпляр
// травинки ( її травинку, її комірку, її масштаб і її ширину ) у список, а малювання каже, який список
// ( grass_gpu_draw.x ). Значення ті самі, що старий код клав у "array" і "exdata"
// ( xrRenderDX10\dx10DetailManager_VS.cpp, hw_Render_dump ). Лише сирі буфери ( ByteAddressBuffer ): розбір констант
// рушія зупиняє гру на StructuredBuffer ( його елемент видно як константу невідомого типу,
// xrRenderDX10\dx10r_constants.cpp ).
#ifndef GRASS_GPU_H_INCLUDED
#define GRASS_GPU_H_INCLUDED

// a blade, 64 bytes: the rows of its matrix ( _11 _21 _31 _41 ), ( _12 _22 _32 _42 ), ( _13 _23 _33 _43 ) and
// ( the terrain normal, its scale; a negative scale = its wave variant 2 )
// травинка, 64 байти: рядки її матриці ( _11 _21 _31 _41 ), ( _12 _22 _32 _42 ), ( _13 _23 _33 _43 ) і
// ( нормаль ґрунту, її масштаб; від'ємний масштаб = її варіант хвилі 2 )
ByteAddressBuffer grass_gpu_blades : register(t100); // every blade of the grass cache / кожна травинка кешу трави
// an instance, 16 bytes: ( blade, slot, scale, width ) of a drawn blade / екземпляр, 16 байтів: намальованої травинки
ByteAddressBuffer grass_gpu_inst : register(t101);
// 4 bytes a list: its first instance / 4 байти на список: його перший екземпляр
ByteAddressBuffer grass_gpu_base : register(t102);
// a slot ( 2 x 2 m ), 64 bytes: its sphere, its box with the sun ( + 28 ) and the sky light ( + 44 ) of its blades,
// ( its first blade, the blade counts of its 4 parts, their grass types )
// комірка ( 2 x 2 м ), 64 байти: її сфера, її коробка зі світлом сонця ( + 28 ) і неба ( + 44 ) її травинок,
// ( її перша травинка, кількість травинок її 4 частин, їхні типи трави )
ByteAddressBuffer grass_gpu_slots : register(t103);
// 4 bytes a blade: its opacity / 4 байти на травинку: її непрозорість
ByteAddressBuffer grass_gpu_alpha : register(t104);

float4 grass_gpu_draw; // x = the list of this draw ( variant * 64 + grass type ) / список цього малювання

// the values the old vertex shaders read from array[ i + 0 .. 3 ] ( m0, m1, m2, c0 ) and exdata[ i / 4 ] ( data )
// значення, які старі вершинні шейдери читали з array[ i + 0 .. 3 ] ( m0, m1, m2, c0 ) і exdata[ i / 4 ] ( data )
// Written by Ivan Danko, 2026-12-08: design G1 - true when the cull pass found no bender in reach of this blade's
// slot ( bit 31 of the slot word, grass_gpu_blades.cs ); deffer_grass_gpu.vs then skips both bender loops. Set by
// grass_gpu_fetch.
// Створено (Ivan Danko, 2026-12-08): проєкт G1 - true, коли прохід відбору не знайшов згинача поряд із коміркою
// цієї травинки ( біт 31 слова комірки, grass_gpu_blades.cs ); тоді deffer_grass_gpu.vs пропускає обидва цикли
// згиначів. Задає grass_gpu_fetch.
static bool grass_gpu_no_bend = false;

void grass_gpu_fetch(uint iid, out float4 m0, out float4 m1, out float4 m2, out float4 c0, out float4 data)
{
	uint list = (uint)grass_gpu_draw.x;
	uint4 inst = grass_gpu_inst.Load4((grass_gpu_base.Load(list * 4) + iid) * 16);
	// Written by Ivan Danko, 2026-12-08: design G1 - bit 31 of the slot word taken off ( the flag above )
	// Створено (Ivan Danko, 2026-12-08): проєкт G1 - біт 31 слова комірки знято ( позначка вище )
	grass_gpu_no_bend = (inst.y >> 31) != 0;
	inst.y &= 0x7fffffffu;
	uint at = inst.x * 64;
	float4 r0 = asfloat(grass_gpu_blades.Load4(at));
	float4 r1 = asfloat(grass_gpu_blades.Load4(at + 16));
	float4 r2 = asfloat(grass_gpu_blades.Load4(at + 32));
	float3 n = asfloat(grass_gpu_blades.Load3(at + 48));
	float scale = asfloat(inst.z);
	float width = asfloat(inst.w);
	m0 = float4(r0.x * width, r0.y * scale, r0.z * width, r0.w);
	m1 = float4(r1.x * width, r1.y * scale, r1.z * width, r1.w);
	m2 = float4(r2.x * width, r2.y * scale, r2.z * width, r2.w);
	float sun = asfloat(grass_gpu_slots.Load(inst.y * 64 + 28));
	float sky = asfloat(grass_gpu_slots.Load(inst.y * 64 + 44));
	c0 = float4(sun, sun, sun, sky);                                 // ( sun, sun, sun, sky light )
	data = float4(n, asfloat(grass_gpu_alpha.Load(inst.x * 4)));     // ( terrain normal, opacity )
}

#endif
