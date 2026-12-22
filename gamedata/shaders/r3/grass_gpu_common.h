// Written by Ivan Danko, 2026-12-07: the new grass system ( grass on the GPU, "r__grass_gpu 1" ) - what its compute
// passes share: the constants the CPU writes for each pass ( xrRenderPC_R4\r4_grass_gpu.cpp, grass_gpu::cb_fill )
// and the formulas of the old CPU code ( xrRenderCommon\DetailManager.cpp::UpdateVisibleM,
// xrRenderDX10\dx10DetailManager_VS.cpp::GoToValue and hw_Render_dump ). Raw buffers only ( see grass_gpu.h ).
// Створено (Ivan Danko, 2026-12-07): нова система трави ( трава на GPU, "r__grass_gpu 1" ) - спільне для її
// обчислювальних проходів: константи, які CPU пише для кожного проходу ( xrRenderPC_R4\r4_grass_gpu.cpp,
// grass_gpu::cb_fill ), і формули старого коду CPU ( xrRenderCommon\DetailManager.cpp::UpdateVisibleM,
// xrRenderDX10\dx10DetailManager_VS.cpp::GoToValue і hw_Render_dump ). Лише сирі буфери ( див. grass_gpu.h ).
#ifndef GRASS_GPU_COMMON_H_INCLUDED
#define GRASS_GPU_COMMON_H_INCLUDED

// the constants ( float only: the engine's constant parser takes float, int and bool )
// константи ( лише float: розбір констант рушія приймає float, int і bool )
cbuffer grass_gpu_cb : register(b0)
{
	// Edited by Ivan Danko, 2026-12-08: design G1 - 34 -> 67: gg[34] and the bender table gg[35 .. 66]
	// Змінено (Ivan Danko, 2026-12-08): проєкт G1 - 34 -> 67: gg[34] і таблиця згиначів gg[35 .. 66]
	float4 gg[67];
}

#define GG_EYE gg[0].xyz            // the camera ( Device.vCameraPosition_saved ) / камера
#define GG_FADE_LIMIT gg[0].w       // the grass radius squared / радіус трави в квадраті
#define GG_FADE_RANGE gg[1].x       // fade_limit - 1
#define GG_DISCARD gg[1].y          // r_ssaDISCARD
#define GG_CHEAP gg[1].z            // r_ssaCHEAP = 16 * r_ssaDISCARD
#define GG_HEIGHT gg[1].w           // ps_r__Detail_height
#define GG_FAR_START gg[2].x        // r__detail_far_start
#define GG_FAR_RCP gg[2].y          // 1 / ( radius - far_start )
#define GG_FAR_DENSITY gg[2].z      // r__detail_far_density
#define GG_FAR_COMP gg[2].w         // r__detail_far_comp
#define GG_FLAGS asuint(gg[3].x)
#define GG_FRAME asuint(gg[3].y)    // Device.dwFrame
#define GG_SLOTS asuint(gg[3].z)    // the slots of the cache / комірки кешу
#define GG_KIND asuint(gg[3].w)     // 0 main, 1 sun, 2 lamps, 3 lens
#define GG_FADE_DIST gg[4].x        // CDetailManager::fade_distance
#define GG_DT gg[4].y               // Device.fTimeDelta
#define GG_FAR_GROW gg[4].z         // the reach of the largest blade: 2 x R x max scale x max( 1, height ) / виліт найбільшої травинки
#define GG_LEVELS asuint(gg[4].w)   // the Hi-Z levels / рівні Hi-Z
#define GG_LIGHT gg[5].xyz          // CDetailManager::light_position
#define GG_MASK_LO asuint(gg[6].x)  // the grass types this pass draws, 0 .. 31 / типи трави цього проходу
#define GG_MASK_HI asuint(gg[6].y)  // 32 .. 63
#define GG_BASE_PLANES 7            // 5 planes of the main view / 5 площин основного виду
#define GG_PASS_PLANES 12           // 4 planes of this pass / 4 площини цього проходу
#define GG_VP 16                    // 4 columns of this pass's view-projection / 4 стовпці
#define GG_DEPTH_SIZE gg[20].xy     // the depth buffer size / розмір буфера глибини
#define GG_HIZ_RECT 21              // 12 Hi-Z level rects ( x, y, w, h ) in the atlas / прямокутники рівнів
#define GG_HIZ_BUILD asuint(gg[33].x) // the level being built / рівень, що будується
// Written by Ivan Danko, 2026-12-08: design G1 - the benders ( r4_grass_gpu.cpp, gpu_Cull: the values gpu_Dump
// uploads as benders_pos / benders_prevpos ) and the reach of a blade's vertex
// Створено (Ivan Danko, 2026-12-08): проєкт G1 - згиначі ( r4_grass_gpu.cpp, gpu_Cull: значення, які gpu_Dump
// вивантажує як benders_pos / benders_prevpos ) і досяжність вершини травинки
#define GG_BEND_COUNT asuint(gg[34].x) // the benders in the table, 0 .. 16 ( 0 = none ) / згиначів у таблиці
#define GG_BEND_GROW gg[34].y          // the farthest vertex x the grass height / найдальша вершина x висота
#define GG_BEND_ALIGN gg[34].z         // the grass align shift per GG_BEND_GROW / зсув вирівнювання трави
#define GG_BEND_WIND gg[34].w          // the largest wind shift + 0.05 / найбільший зсув вітру + 0.05
#define GG_BEND_CUR 35                 // 16 benders of this frame ( x, z, radius + 0.051 ) / цього кадру
#define GG_BEND_PREV 51                // 16 benders of the previous frame / попереднього кадру

#define GGF_SSS 1u        // Screen Space Shaders on ( ssfx_session_enable )
#define GGF_NOSCALE 2u    // r__no_scale_on_fade ( rsNoScale )
#define GGF_FAR 4u        // the far grass thinning is on / проріджування далекої трави увімкнене
#define GGF_HIZ 8u        // this pass tests the Hi-Z / цей прохід перевіряє Hi-Z
#define GGF_STATE 16u     // this pass marks the slots out of range ( not a shadow map ) / позначає комірки поза радіусом
#define GGF_NEED_MAIN 32u // this pass takes only the slots the main view took ( a shadow map ) / лише комірки основного виду
#define GGF_MAIN 64u      // this pass is the main view / цей прохід - основний вид
#define GGF_LAMP 128u     // this pass is a lamp's shadow map / цей прохід - карта тіні лампи

#define GGO_WAVING 1u     // the grass type waves ( not DO_NO_WAVING ) / тип трави хитається
#define GGO_E0 2u         // its element 0 ( the waves ) has passes / його елемент 0 ( хвилі ) має проходи
#define GGO_E1 4u         // its element 1 ( the still grass ) has passes / його елемент 1 ( нерухома ) має проходи

// a blade's own fixed number 0 .. 1 from its place: DetailManager.cpp::far_blade_rand, the same bits
// стале число травинки 0 .. 1 з її місця: DetailManager.cpp::far_blade_rand, ті самі біти
float grass_gpu_rand(float x, float z)
{
	uint h = (uint(int(floor(x * 16.0))) * 73856093u) ^ (uint(int(floor(z * 16.0))) * 19349663u);
	h ^= h >> 16;
	h *= 0x85ebca6bu;
	h ^= h >> 13;
	h *= 0xc2b2ae35u;
	h ^= h >> 16;
	return float(h >> 8) * (1.0 / 16777216.0);
}

// the far grass thinning of a slot ( UpdateVisibleM ): x = the number a blade must stay below ( 2 = all kept ),
// y = the width of the kept blades
// проріджування далекої трави комірки ( UpdateVisibleM ): x = число, нижче за яке має бути травинка ( 2 = усі ),
// y = ширина травинок, що лишилися
float2 grass_gpu_far(float d2)
{
	float2 r = float2(2.0, 1.0);
	if (GG_FLAGS & GGF_FAR)
	{
		float t = (sqrt(d2) - GG_FAR_START) * GG_FAR_RCP;
		if (t > 0.0)
		{
			if (t > 1.0)
				t = 1.0;
			float keep = 1.0 - t * t * (3.0 - 2.0 * t) * (1.0 - GG_FAR_DENSITY);
			r.x = keep * 1.1;
			r.y = 1.0 + GG_FAR_COMP * (1.0 / keep - 1.0);
		}
	}
	return r;
}

// GoToValue ( dx10DetailManager_VS.cpp ): one step of a blade's opacity towards 1
// GoToValue ( dx10DetailManager_VS.cpp ): один крок непрозорості травинки до 1
float grass_gpu_alpha_step(float a)
{
	if (abs(a - 1.0) - GG_DT <= 0.0)
		return 1.0;
	return a < 1.0 ? a + GG_DT : a - GG_DT;
}

// the shrink of a slot's blades in a shadow map ( hw_Render_dump, with SSS only ); 1 = none
// зменшення травинок комірки в карті тіні ( hw_Render_dump, лише з SSS ); 1 = немає
float grass_gpu_shadow_k(float d2, float3 P)
{
	if (!(GG_FLAGS & GGF_SSS))
		return 1.0;
	if (GG_FLAGS & GGF_LAMP)
	{
		float2 d = P.xz - GG_LIGHT.xz;
		return 1.0 - dot(d, d) * 0.005;
	}
	if (d2 > GG_FADE_DIST)
		return 1.0 - (d2 - GG_FADE_DIST) * 0.005;
	return 1.0;
}

// a sphere + box against planes ( n.xyz, d; outside when dot( n, p ) + d > 0 ), CFrustum::testSAABB's tests
// сфера + коробка проти площин ( n.xyz, d; зовні, коли dot( n, p ) + d > 0 ), перевірки CFrustum::testSAABB
bool grass_gpu_outside(uint first, uint count, float3 P, float R, float3 bmin, float3 bmax)
{
	for (uint i = 0; i < count; ++i)
	{
		float4 pl = gg[first + i];
		if (dot(pl.xyz, P) + pl.w > R)
			return true;
		float3 c = float3(pl.x > 0.0 ? bmin.x : bmax.x, pl.y > 0.0 ? bmin.y : bmax.y, pl.z > 0.0 ? bmin.z : bmax.z);
		if (dot(pl.xyz, c) + pl.w > 0.0)
			return true;
	}
	return false;
}

// Written by Ivan Danko, 2026-12-08: design G1 - true when no bender of this frame or of the previous one comes
// nearer than reach to the point c ( the xz plane ): then every vertex of the slot is out of every bender's reach,
// and the bender loops of deffer_grass_gpu.vs add exactly 0 there. An empty table ( no interactive grass ) = false.
// Створено (Ivan Danko, 2026-12-08): проєкт G1 - true, коли жоден згинач цього чи попереднього кадру не ближчий
// за reach до точки c ( площина xz ): тоді кожна вершина комірки поза досяжністю кожного згинача, і цикли
// згиначів deffer_grass_gpu.vs додають там рівно 0. Порожня таблиця ( без інтерактивної трави ) = false.
bool grass_gpu_bend_none(float2 c, float reach)
{
	uint n = GG_BEND_COUNT;
	if (n == 0)
		return false;
	for (uint i = 0; i < n; ++i)
	{
		float4 cur = gg[GG_BEND_CUR + i];
		float4 prev = gg[GG_BEND_PREV + i];
		if (distance(c, cur.xy) < reach + cur.z || distance(c, prev.xy) < reach + prev.z)
			return false;
	}
	return true;
}

#endif
