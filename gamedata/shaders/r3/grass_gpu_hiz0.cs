// Written by Ivan Danko, 2026-12-07: the new grass system - the first level of the Hi-Z pyramid. The main view
// draws the grass after the scene, so the depth buffer already holds this very frame's terrain, buildings, trees and
// LODs; the CPU copies it ( xrRenderPC_R4\r4_grass_gpu.cpp ) and this pass writes the farthest depth of each 2 x 2
// pixels into level 0 of the atlas ( half the size of the screen, rounded up ). Pass 1 ( grass_gpu_slots.cs ) then
// skips a slot that lies behind all of them. A thread a texel of level 0, 8 x 8 a group.
// Створено (Ivan Danko, 2026-12-07): нова система трави - перший рівень піраміди Hi-Z. Основний вид малює траву
// після сцени, тож буфер глибини вже містить ґрунт, будівлі, дерева й LOD саме цього кадру; CPU копіює його
// ( xrRenderPC_R4\r4_grass_gpu.cpp ), а цей прохід пише найдальшу глибину кожних 2 x 2 пікселів у рівень 0 атласу
// ( половина розміру екрана, з округленням угору ). Прохід 1 ( grass_gpu_slots.cs ) потім пропускає комірку, що лежить
// за ними всіма. Потік на тексель рівня 0, 8 x 8 у групі.
#include "grass_gpu_common.h"

Texture2D<float> grass_gpu_depth : register(t5);       // the copy of the depth buffer / копія буфера глибини
RWTexture2D<float> grass_gpu_hiz_out : register(u0);   // the Hi-Z atlas / атлас Hi-Z

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	float4 r = gg[GG_HIZ_RECT]; // level 0: ( x, y, w, h ) in the atlas / рівень 0 в атласі
	if (id.x >= (uint)r.z || id.y >= (uint)r.w)
		return;
	uint2 last = (uint2)GG_DEPTH_SIZE - 1;
	uint2 p = id.xy * 2;
	float z = max(max(grass_gpu_depth.Load(int3(min(p, last), 0)), grass_gpu_depth.Load(int3(min(p + uint2(1, 0), last), 0))),
		max(grass_gpu_depth.Load(int3(min(p + uint2(0, 1), last), 0)), grass_gpu_depth.Load(int3(min(p + 1, last), 0))));
	grass_gpu_hiz_out[(uint2)r.xy + id.xy] = z;
}
