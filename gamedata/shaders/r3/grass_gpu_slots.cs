// Written by Ivan Danko, 2026-12-07: the new grass system, pass 1 of 3 - the slots ( 2 x 2 m ) this pass draws.
// A thread a slot of the grass cache. The tests of the old code ( DetailManager.cpp::UpdateVisibleM: the main view,
// the grass radius, the "hidden" mark; dx10DetailManager_VS.cpp: the shrink in a shadow map ) and two new ones: the
// pass's own view and, in the main view, the depth of this very frame ( a Hi-Z pyramid instead of the old occluder
// test ). A slot that passes goes into the list pass 2 takes ( grass_gpu_blades.cs ).
// Створено (Ivan Danko, 2026-12-07): нова система трави, прохід 1 з 3 - комірки ( 2 x 2 м ), які малює цей прохід.
// Потік на комірку кешу трави. Перевірки старого коду ( DetailManager.cpp::UpdateVisibleM: основний вид, радіус
// трави, позначка "hidden"; dx10DetailManager_VS.cpp: зменшення в карті тіні ) і дві нові: власний вид проходу і,
// в основному виді, глибина саме цього кадру ( піраміда Hi-Z замість старої перевірки затулянь ). Комірка, що
// пройшла, іде до списку, який бере прохід 2 ( grass_gpu_blades.cs ).
#include "grass_gpu_common.h"

ByteAddressBuffer grass_gpu_records : register(t0); // the slots / комірки
Texture2D<float> grass_gpu_hiz : register(t4);      // the Hi-Z atlas / атлас Hi-Z
RWByteAddressBuffer grass_gpu_state : register(u0); // ( hidden, -, main-visible frame, - ) a slot
RWByteAddressBuffer grass_gpu_vis : register(u4);   // the list of this pass's slots / список комірок проходу
RWByteAddressBuffer grass_gpu_disp : register(u5);  // ( the list's length, 1, 1 ) = pass 2's dispatch

// covered by the depth of this frame? ( the main view only )
// затулена глибиною цього кадру? ( лише основний вид )
bool grass_gpu_occluded(float3 bmin, float3 bmax)
{
	float2 lo = float2(1e30, 1e30);
	float2 hi = float2(-1e30, -1e30);
	float zmin = 1.0;
	[unroll] for (uint c = 0; c < 8; ++c)
	{
		float4 p = float4((c & 1) ? bmax.x : bmin.x, (c & 2) ? bmax.y : bmin.y, (c & 4) ? bmax.z : bmin.z, 1.0);
		float4 h = float4(dot(p, gg[GG_VP + 0]), dot(p, gg[GG_VP + 1]), dot(p, gg[GG_VP + 2]), dot(p, gg[GG_VP + 3]));
		if (h.w <= 1e-4)
			return false; // the box reaches the camera / коробка сягає камери
		float3 n = h.xyz / h.w;
		lo = min(lo, n.xy);
		hi = max(hi, n.xy);
		zmin = min(zmin, n.z);
	}
	if (zmin <= 0.0)
		return false;
	float2 size = GG_DEPTH_SIZE;
	float2 pmin = float2((lo.x * 0.5 + 0.5) * size.x, (0.5 - hi.y * 0.5) * size.y) - 2.0;
	float2 pmax = float2((hi.x * 0.5 + 0.5) * size.x, (0.5 - lo.y * 0.5) * size.y) + 2.0;
	if (pmax.x < 0.0 || pmax.y < 0.0 || pmin.x >= size.x || pmin.y >= size.y)
		return false; // off the screen: the view planes decide / поза екраном: вирішують площини виду
	pmin = clamp(pmin, 0.0, size - 1.0);
	pmax = clamp(pmax, 0.0, size - 1.0);
	uint2 a = (uint2)pmin;
	uint2 b = (uint2)pmax;
	uint ext = max(b.x - a.x, b.y - a.y);
	uint k = ext ? firstbithigh(ext) : 0; // a texel of level k covers 2^( k + 1 ) pixels: the rect takes 2 x 2
	if (k >= GG_LEVELS)
		return false;
	float4 r = gg[GG_HIZ_RECT + k];
	uint2 last = uint2(r.zw) - 1;
	uint2 ta = min(a >> (k + 1), last);
	uint2 tb = min(b >> (k + 1), last);
	int2 o = int2(r.xy);
	float z = max(max(grass_gpu_hiz.Load(int3(o + int2(ta), 0)), grass_gpu_hiz.Load(int3(o + int2(tb.x, ta.y), 0))),
		max(grass_gpu_hiz.Load(int3(o + int2(ta.x, tb.y), 0)), grass_gpu_hiz.Load(int3(o + int2(tb), 0))));
	return zmin > z;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint i = id.x;
	if (i == 0)
		grass_gpu_disp.Store2(4, uint2(1, 1));
	if (i >= GG_SLOTS)
		return;
	uint4 info = grass_gpu_records.Load4(i * 64 + 48);
	if (((info.y & 0xffff) + (info.y >> 16) + (info.z & 0xffff) + (info.z >> 16)) == 0)
		return;
	float4 sphere = asfloat(grass_gpu_records.Load4(i * 64));
	float3 bmin = asfloat(grass_gpu_records.Load3(i * 64 + 16));
	float3 bmax = asfloat(grass_gpu_records.Load3(i * 64 + 32));
	float3 dv = GG_EYE - sphere.xyz;
	float d2 = dot(dv, dv);

	// the box grows by the reach of a blade ( GG_FAR_GROW ): a slot's box holds its blades at height 1 as they were
	// unpacked, and the grass height, the waves and the benders move a blade out of it; the kept far blades are drawn
	// wider still ( UpdateVisibleM: far.y times as wide ). So no test below drops a slot one of whose blades is seen.
	// коробка росте на виліт травинки ( GG_FAR_GROW ): коробка комірки тримає її травинки на висоті 1, якими їх
	// розпаковано, а висота трави, хвилі й пригинання виводять травинку з неї; далекі травинки, що лишилися, ще ширші
	// ( UpdateVisibleM: у far.y разів ). Тож жодна перевірка нижче не відкидає комірку, чию травинку видно.
	float grow = grass_gpu_far(d2).y * GG_FAR_GROW;
	bmin.xz -= grow;
	bmax += grow;
	float R = sphere.w + grow * 1.7320508; // the sphere around the grown box / сфера навколо більшої коробки

	if (grass_gpu_outside(GG_BASE_PLANES, 5, sphere.xyz, R, bmin, bmax))
		return;
	if ((GG_FLAGS & GGF_HIZ) && grass_gpu_occluded(bmin, bmax))
		return;
	if (d2 > GG_FADE_LIMIT)
	{
		if (GG_FLAGS & GGF_STATE)
			grass_gpu_state.Store(i * 16, 1); // its blades start from nothing when it comes back / з нуля
		return;
	}
	if (GG_FLAGS & GGF_MAIN)
		grass_gpu_state.Store(i * 16 + 8, GG_FRAME);
	else if ((GG_FLAGS & GGF_NEED_MAIN) && grass_gpu_state.Load(i * 16 + 8) != GG_FRAME)
		return;
	if (grass_gpu_outside(GG_PASS_PLANES, 4, sphere.xyz, R, bmin, bmax))
		return;
	if (grass_gpu_shadow_k(d2, sphere.xyz) <= 0.0)
		return;
	uint at;
	grass_gpu_disp.InterlockedAdd(0, 1, at);
	grass_gpu_vis.Store(at * 4, i);
}
