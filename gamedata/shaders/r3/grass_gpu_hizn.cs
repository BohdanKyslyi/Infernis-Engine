// Written by Ivan Danko, 2026-12-07: the new grass system - the next levels of the Hi-Z pyramid. Level k
// ( GG_HIZ_BUILD, one dispatch a level ) gets the farthest depth of each 2 x 2 texels of level k - 1; both live in
// the same atlas, side by side, so one view of it reads one level and writes the other. A thread a texel of level k,
// 8 x 8 a group.
// Створено (Ivan Danko, 2026-12-07): нова система трави - наступні рівні піраміди Hi-Z. Рівень k ( GG_HIZ_BUILD,
// один запуск на рівень ) отримує найдальшу глибину кожних 2 x 2 текселів рівня k - 1; обидва лежать в одному
// атласі поруч, тож один його вид читає один рівень і пише інший. Потік на тексель рівня k, 8 x 8 у групі.
#include "grass_gpu_common.h"

RWTexture2D<float> grass_gpu_hiz_out : register(u0); // the Hi-Z atlas / атлас Hi-Z

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint k = GG_HIZ_BUILD;
	float4 r = gg[GG_HIZ_RECT + k];     // level k / рівень k
	if (id.x >= (uint)r.z || id.y >= (uint)r.w)
		return;
	float4 s = gg[GG_HIZ_RECT + k - 1]; // level k - 1 / рівень k - 1
	uint2 o = (uint2)s.xy;
	uint2 last = (uint2)s.zw - 1;
	uint2 p = id.xy * 2;
	float z = max(max(grass_gpu_hiz_out[o + min(p, last)], grass_gpu_hiz_out[o + min(p + uint2(1, 0), last)]),
		max(grass_gpu_hiz_out[o + min(p + uint2(0, 1), last)], grass_gpu_hiz_out[o + min(p + 1, last)]));
	grass_gpu_hiz_out[(uint2)r.xy + id.xy] = z;
}
