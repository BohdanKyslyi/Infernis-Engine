// Written by Ivan Danko, 2026-12-07: the new grass system, pass 2 of 3 - the blades of the slots pass 1 took. A group
// of 64 threads a slot. Each blade gets the old code's decisions ( DetailManager.cpp::UpdateVisibleM: its size by the
// distance, the cut of the tiny ones, the far grass thinning, its wave variant, the fade-in of a slot that comes back;
// dx10DetailManager_VS.cpp::hw_Render_dump: its opacity step and its shrink in a shadow map ), and a drawn blade is
// written into the list of its grass type and variant ( the instance the vertex shader reads, grass_gpu.h ).
// Створено (Ivan Danko, 2026-12-07): нова система трави, прохід 2 з 3 - травинки комірок, які взяв прохід 1. Група
// з 64 потоків на комірку. Кожна травинка отримує рішення старого коду ( DetailManager.cpp::UpdateVisibleM: її
// розмір за відстанню, відкидання дрібних, проріджування далекої трави, її варіант хвилі, поява комірки, що
// повертається; dx10DetailManager_VS.cpp::hw_Render_dump: крок її непрозорості та зменшення в карті тіні ), а
// намальована травинка пишеться до списку її типу трави й варіанта ( екземпляр, який читає вершинний шейдер, grass_gpu.h ).
#include "grass_gpu_common.h"

ByteAddressBuffer grass_gpu_records : register(t0);   // the slots / комірки
ByteAddressBuffer grass_gpu_blades : register(t1);    // the blades / травинки
ByteAddressBuffer grass_gpu_objs : register(t2);      // the grass types / типи трави
ByteAddressBuffer grass_gpu_bases : register(t3);     // the first instance of each list / перший екземпляр списку
RWByteAddressBuffer grass_gpu_state : register(u0);   // ( hidden, -, main-visible frame, - ) a slot
RWByteAddressBuffer grass_gpu_alpha : register(u1);   // the opacity of each blade / непрозорість травинки
RWByteAddressBuffer grass_gpu_inst : register(u2);    // the instances / екземпляри
RWByteAddressBuffer grass_gpu_cursors : register(u3); // the instances taken in each list / зайняті в списку
RWByteAddressBuffer grass_gpu_vis : register(u4);     // pass 1's list of slots / список комірок проходу 1

groupshared uint g_first;     // the first laid blade of a hidden slot / перша покладена травинка
groupshared uint g_count[12]; // the drawn blades by ( part, variant ) / намальовані травинки
groupshared uint g_base[12];  // their first place in their list / їхнє перше місце в списку
groupshared uint g_fill[12];  // the places taken / зайняті місця

// one blade: laid? ( UpdateVisibleM ), then drawn in this pass? ( hw_Render_dump ); the values for its instance
// одна травинка: покладена? ( UpdateVisibleM ), далі намальована в цьому проході? ( hw_Render_dump ); значення
bool grass_gpu_blade(uint b, uint o, float alpha_i, float d2r, float2 far, bool pass_test, bool reset,
	float kf, out uint slot_var, out float sp, out float width, out float a)
{
	slot_var = 0;
	sp = 0.0;
	width = 1.0;
	a = 0.0;
	float sc = asfloat(grass_gpu_blades.Load(b * 64 + 60));
	uint objw = grass_gpu_objs.Load(o * 32 + 4);
	// the sign bit: a scale of -0.0 is variant 2 too / біт знака: масштаб -0.0 - теж варіант 2
	uint vis_id = (objw & GGO_WAVING) ? ((asuint(sc) >> 31) ? 2 : 1) : 0;
	float item = abs(sc);
	float R = asfloat(grass_gpu_objs.Load(o * 32));
	float rq = R * R * d2r;
	float scale, ssa;
	if (GG_FLAGS & GGF_SSS)
	{
		scale = (GG_FLAGS & GGF_NOSCALE) ? item * GG_HEIGHT : item * GG_HEIGHT * alpha_i;
		ssa = (GG_FLAGS & GGF_NOSCALE) ? scale : scale * scale * rq;
	}
	else
	{
		scale = item * alpha_i;
		ssa = scale * scale * rq;
	}
	if (ssa < GG_DISCARD)
		return false;
	if (far.x < 2.0)
	{
		float left = (far.x - grass_gpu_rand(asfloat(grass_gpu_blades.Load(b * 64 + 12)),
			asfloat(grass_gpu_blades.Load(b * 64 + 44)))) * 10.0;
		if (left <= 0.0)
			return false;
		if (left < 1.0)
			scale *= left;
		width = far.y;
	}
	uint v = ssa > GG_CHEAP ? vis_id : 0;
	slot_var = v;
	if (!pass_test)
		return true; // laid / покладена
	uint inmask = (o < 32) ? ((GG_MASK_LO >> o) & 1) : ((GG_MASK_HI >> (o - 32)) & 1);
	if (!inmask || !(objw & (v ? GGO_E0 : GGO_E1)))
		return false;
	if (GG_FLAGS & GGF_SSS)
	{
		a = grass_gpu_alpha_step(reset ? 0.0 : asfloat(grass_gpu_alpha.Load(b * 4)));
		sp = scale * kf;
		if (sp <= 0.0 || a <= 0.0)
			return false;
	}
	else
		sp = scale;
	return true;
}

[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	uint slot = grass_gpu_vis.Load(gid.x * 4);
	uint4 info = grass_gpu_records.Load4(slot * 64 + 48);
	float3 P = asfloat(grass_gpu_records.Load3(slot * 64));
	uint n0 = info.y & 0xffff;
	uint n1 = info.y >> 16;
	uint n2 = info.z & 0xffff;
	uint off1 = n0;
	uint off2 = n0 + n1;
	uint off3 = off2 + n2;
	uint total = off3 + (info.z >> 16);
	bool hidden = grass_gpu_state.Load(slot * 16) != 0;
	float3 dv = GG_EYE - P;
	float d2 = dot(dv, dv);
	float alpha_i = 1.0 - ((d2 < 1.0) ? 0.0 : (d2 - 1.0) / GG_FADE_RANGE);
	float d2r = 1.0 / d2;
	float2 far = grass_gpu_far(d2);
	float kf = grass_gpu_shadow_k(d2, P);
	// Written by Ivan Danko, 2026-12-08: design G1 - no bender reaches a vertex of this slot: its instances get
	// bit 31 of the slot word ( grass_gpu.h ), and deffer_grass_gpu.vs skips both bender loops for them. The
	// reach: the slot's sphere + the farthest vertex ( x far.y: the kept far blades are wider ) + the grass
	// align shift + the wind shift.
	// Створено (Ivan Danko, 2026-12-08): проєкт G1 - жоден згинач не дістає вершини цієї комірки: її екземпляри
	// отримують біт 31 слова комірки ( grass_gpu.h ), і deffer_grass_gpu.vs пропускає для них обидва цикли
	// згиначів. Досяжність: сфера комірки + найдальша вершина ( x far.y: далекі травинки ширші ) + зсув
	// вирівнювання трави + зсув вітру.
	float sr = asfloat(grass_gpu_records.Load(slot * 64 + 12));
	uint nobend = grass_gpu_bend_none(P.xz, sr + GG_BEND_GROW * (max(far.y, 1.0) + GG_BEND_ALIGN) + GG_BEND_WIND)
		? 0x80000000u : 0u;

	if (gi == 0)
		g_first = 0xffffffff;
	if (gi < 12)
	{
		g_count[gi] = 0;
		g_fill[gi] = 0;
	}
	GroupMemoryBarrierWithGroupSync();

	uint sv, pt;
	float sp, width, a;
	// loop 0: a slot back in range - its first laid blade starts from nothing ( UpdateVisibleM, "hidden" )
	// цикл 0: комірка повернулася в радіус - її перша покладена травинка починає з нуля ( "hidden" )
	for (uint j0 = gi; j0 < total; j0 += 64)
	{
		if (!hidden)
			break;
		pt = j0 < off1 ? 0 : (j0 < off2 ? 1 : (j0 < off3 ? 2 : 3));
		if (grass_gpu_blade(info.x + j0, (info.w >> (pt * 8)) & 0xff, alpha_i, d2r, far, false, false, kf, sv, sp,
			width, a))
			InterlockedMin(g_first, j0);
	}
	GroupMemoryBarrierWithGroupSync();
	uint first = hidden ? g_first : 0xffffffff;

	// loop 1: count the drawn blades by ( part, variant ) / цикл 1: лічба намальованих травинок
	for (uint j1 = gi; j1 < total; j1 += 64)
	{
		pt = j1 < off1 ? 0 : (j1 < off2 ? 1 : (j1 < off3 ? 2 : 3));
		if (grass_gpu_blade(info.x + j1, (info.w >> (pt * 8)) & 0xff, alpha_i, d2r, far, true, j1 == first, kf, sv,
			sp, width, a))
			InterlockedAdd(g_count[pt * 3 + sv], 1);
	}
	GroupMemoryBarrierWithGroupSync();

	// their places in the lists ( list = variant * 64 + grass type ) / їхні місця в списках
	if (gi < 12)
	{
		uint got = 0;
		if (g_count[gi])
			grass_gpu_cursors.InterlockedAdd((((gi % 3) * 64) + ((info.w >> ((gi / 3) * 8)) & 0xff)) * 4, g_count[gi], got);
		g_base[gi] = got;
	}
	GroupMemoryBarrierWithGroupSync();

	// loop 2: the same decisions, the instances and the opacity written / цикл 2: ті самі рішення, запис
	for (uint j2 = gi; j2 < total; j2 += 64)
	{
		pt = j2 < off1 ? 0 : (j2 < off2 ? 1 : (j2 < off3 ? 2 : 3));
		uint o = (info.w >> (pt * 8)) & 0xff;
		uint b = info.x + j2;
		if (!grass_gpu_blade(b, o, alpha_i, d2r, far, true, j2 == first, kf, sv, sp, width, a))
		{
			// the reset of a slot back in range stays on its blade when this pass does not draw it ( UpdateVisibleM
			// sets Item.alpha = 0 for the frame, whatever pass draws it )
			// скидання комірки, що повернулася, лишається на травинці, коли цей прохід її не малює ( UpdateVisibleM
			// задає Item.alpha = 0 для кадру, хоч би який прохід її малював )
			if (j2 == first && (GG_FLAGS & GGF_SSS))
				grass_gpu_alpha.Store(b * 4, 0);
			continue;
		}
		uint k = pt * 3 + sv;
		uint local;
		InterlockedAdd(g_fill[k], 1, local);
		uint list = sv * 64 + o;
		uint dst = grass_gpu_bases.Load(list * 4) + g_base[k] + local;
		if (dst < grass_gpu_bases.Load(list * 4 + 4))
			// Edited by Ivan Danko, 2026-12-08: design G1 - slot | nobend ( bit 31, above )
			// Змінено (Ivan Danko, 2026-12-08): проєкт G1 - slot | nobend ( біт 31, вище )
			grass_gpu_inst.Store4(dst * 16, uint4(b, slot | nobend, asuint(sp), asuint(sp * width)));
		if (GG_FLAGS & GGF_SSS)
			grass_gpu_alpha.Store(b * 4, asuint(a));
	}
	if (gi == 0 && first != 0xffffffff)
		grass_gpu_state.Store(slot * 16, 0);
}
