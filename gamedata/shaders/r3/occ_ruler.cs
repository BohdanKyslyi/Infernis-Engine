// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-0 ( plan 8d; engine xrRenderPC_R4\r4_occ_ruler.h ) - a
// thread a visual of the main view's deferred search: is its box fully behind the depth of this frame ( the grass
// Hi-Z, built just before )? Counts only ( "r__occ_ruler 1" ); the test is the one of grass_gpu_occluded
// ( grass_gpu_slots.cs ).
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-0 ( план 8d; рушій xrRenderPC_R4\r4_occ_ruler.h ) - один
// потік на візуал відкладеного пошуку головного виду: чи лежить його рамка цілком за глибиною цього кадру ( Hi-Z
// трави, побудований щойно )? Лише підрахунок ( "r__occ_ruler 1" ); перевірка та сама, що в grass_gpu_occluded
// ( grass_gpu_slots.cs ).
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a ( engine
// xrRenderPC_R4\r4_occ_fine_ruler.cpp, "r__occ_ruler 2" ): 24 counts ( were 8 ): a visual the CPU occlusion buffers
// tested ( flag 32 ) is also tested by occ_hidden_fine and counted as caught / false for HOM's buffer now ( flag 4 ),
// the buffer (a) ( flag 8 ) and the buffer (a)+(b) ( flag 16 ).
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a ( рушій
// xrRenderPC_R4\r4_occ_fine_ruler.cpp, "r__occ_ruler 2" ): 24 лічильники ( було 8 ): візуал, який перевірили буфери
// затуляння CPU ( прапорець 32 ), ще перевіряє occ_hidden_fine, і він рахується як впійманий / хибний для буфера HOM
// зараз ( прапорець 4 ), буфера (a) ( прапорець 8 ) і буфера (a)+(b) ( прапорець 16 ).
// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b ( engine xrRenderPC_R4\r4_occ_ruler.h ): each tested
// visual also gets a verdict, 4 bytes at 96 + its index x 4: 1 = hidden by occ_hidden_fine, 2 = by occ_hidden, 4 =
// written; a false one ( hidden by a CPU buffer, not by occ_hidden_fine ) also gets occ_exact.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b ( рушій xrRenderPC_R4\r4_occ_ruler.h ): кожен
// перевірений візуал також отримує вердикт, 4 байти за адресою 96 + його індекс x 4: 1 = схований occ_hidden_fine,
// 2 = occ_hidden, 4 = записано; хибний ( схований буфером CPU, не occ_hidden_fine ) також отримує occ_exact.
// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c ( engine xrRenderPC_R4\r4_occ_ruler.h ): occ_exact
// one Hi-Z level finer ( up to 65 texels a side ); its bits 20..31 = the texels farther than the box that are not on
// the rectangle's edge ( were: all its texels ); a visual beyond the far plane or off the screen comes without flag 32
// ( r4_occ_fine_flags 64 / 128: not tested here ).
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c ( рушій xrRenderPC_R4\r4_occ_ruler.h ): occ_exact
// на один рівень Hi-Z дрібніше ( до 65 текселів на бік ); його біти 20..31 = тексели, далі за рамку, не на краю
// прямокутника ( було: усі його тексели ); візуал за дальньою площиною або поза екраном приходить без прапорця 32
// ( r4_occ_fine_flags 64 / 128: тут не перевіряється ).
#include "grass_gpu_common.h"

ByteAddressBuffer occ_items : register(t0);    // 32 bytes a visual: min, triangles, max, flags / 32 байти на візуал
Texture2D<float> grass_gpu_hiz : register(t4); // the Hi-Z atlas / атлас Hi-Z
RWByteAddressBuffer occ_out : register(u0);    // the counts / лічильники

// the box behind the depth of this frame? / рамка за глибиною цього кадру?
bool occ_hidden(float3 bmin, float3 bmax)
{
	float2 lo = float2(1e30, 1e30);
	float2 hi = float2(-1e30, -1e30);
	float zmin = 1.0;
	[unroll] for (uint c = 0; c < 8; ++c)
	{
		float4 p = float4((c & 1) ? bmax.x : bmin.x, (c & 2) ? bmax.y : bmin.y, (c & 4) ? bmax.z : bmin.z, 1.0);
		float4 h = float4(dot(p, gg[GG_VP + 0]), dot(p, gg[GG_VP + 1]), dot(p, gg[GG_VP + 2]), dot(p, gg[GG_VP + 3]));
		if (h.w <= 1e-4)
			return false; // the box reaches the camera / рамка сягає камери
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
		return false; // off the screen / поза екраном
	pmin = clamp(pmin, 0.0, size - 1.0);
	pmax = clamp(pmax, 0.0, size - 1.0);
	uint2 a = (uint2)pmin;
	uint2 b = (uint2)pmax;
	uint ext = max(b.x - a.x, b.y - a.y);
	uint k = ext ? firstbithigh(ext) : 0; // a texel of level k covers 2^( k + 1 ) pixels / тексель рівня k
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

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the test of occ_hidden at a finer
// Hi-Z level: 3 levels below occ_hidden's ( up to 9 texels a side ), every texel of the rectangle read = a tighter
// "hidden", to tell the false hides of the CPU buffers from the coarseness of occ_hidden
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - перевірка occ_hidden на дрібнішому
// рівні Hi-Z: на 3 рівні нижче, ніж у occ_hidden ( до 9 текселів на бік ), прочитано кожен тексель прямокутника =
// точніше "сховано", щоб відрізнити хибні сховання буферів CPU від грубості occ_hidden
bool occ_hidden_fine(float3 bmin, float3 bmax)
{
	float2 lo = float2(1e30, 1e30);
	float2 hi = float2(-1e30, -1e30);
	float zmin = 1.0;
	[unroll] for (uint c = 0; c < 8; ++c)
	{
		float4 p = float4((c & 1) ? bmax.x : bmin.x, (c & 2) ? bmax.y : bmin.y, (c & 4) ? bmax.z : bmin.z, 1.0);
		float4 h = float4(dot(p, gg[GG_VP + 0]), dot(p, gg[GG_VP + 1]), dot(p, gg[GG_VP + 2]), dot(p, gg[GG_VP + 3]));
		if (h.w <= 1e-4)
			return false; // the box reaches the camera / рамка сягає камери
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
		return false; // off the screen / поза екраном
	pmin = clamp(pmin, 0.0, size - 1.0);
	pmax = clamp(pmax, 0.0, size - 1.0);
	uint2 a = (uint2)pmin;
	uint2 b = (uint2)pmax;
	uint ext = max(b.x - a.x, b.y - a.y);
	uint k = ext ? firstbithigh(ext) : 0;
	if (k >= GG_LEVELS)
		return false;
	uint kf = k >= 3 ? k - 3 : 0; // a texel of level kf covers 2^( kf + 1 ) pixels / тексель рівня kf
	float4 r = gg[GG_HIZ_RECT + kf];
	uint2 last = uint2(r.zw) - 1;
	uint2 ta = min(a >> (kf + 1), last);
	uint2 tb = min(b >> (kf + 1), last);
	int2 o = int2(r.xy);
	float z = 0.0;
	[loop] for (uint y = ta.y; y <= tb.y; ++y)
	{
		[loop] for (uint x = ta.x; x <= tb.x; ++x)
			z = max(z, grass_gpu_hiz.Load(int3(o + int2(x, y), 0)));
	}
	return zmin > z;
}

// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b - for a false hide only ( hidden by a CPU buffer,
// not by occ_hidden_fine ): the box's rectangle WITHOUT occ_hidden's 2-pixel margin, at the Hi-Z level that gives up
// to 33 texels a side ( 5 levels below occ_hidden's, level 0 at least ); counts the texels whose farthest depth is not
// in front of the box's nearest point ( = where the depth may show the box ). Returns bits 3..7 = the level ( 29 = the
// box reaches the eye, 30 = off the screen, 31 = too big: no texel read ), bits 8..19 = those texels, bits 20..31 =
// all texels of the rectangle. 0 of them = the box is behind the depth = the false hide is the test's margin.
// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b - лише для хибного сховання ( схований буфером CPU,
// не occ_hidden_fine ): прямокутник рамки БЕЗ 2-піксельного запасу occ_hidden, на рівні Hi-Z, що дає до 33 текселів
// на бік ( на 5 рівнів нижче, ніж у occ_hidden, щонайменше рівень 0 ); рахує тексели, чия найдальша глибина не перед
// найближчою точкою рамки ( = де глибина може показати рамку ). Повертає біти 3..7 = рівень ( 29 = рамка сягає ока,
// 30 = поза екраном, 31 = завелика: жоден тексель не прочитано ), біти 8..19 = ці тексели, біти 20..31 = усі
// тексели прямокутника. 0 із них = рамка за глибиною = хибне сховання - це запас перевірки.
// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: one level finer ( ke = k - 6: up to 65 texels a
// side ), bits 20..31 = the shown texels not on the rectangle's edge ( an edge texel also covers pixels outside the
// box's rectangle: its farther depth may lie beside the box )
// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: на рівень дрібніше ( ke = k - 6: до 65 текселів
// на бік ), біти 20..31 = видимі тексели не на краю прямокутника ( крайній тексель покриває й пікселі поза
// прямокутником рамки: його дальша глибина може бути поруч із рамкою )
uint occ_exact(float3 bmin, float3 bmax)
{
	float2 lo = float2(1e30, 1e30);
	float2 hi = float2(-1e30, -1e30);
	float zmin = 1.0;
	[unroll] for (uint c = 0; c < 8; ++c)
	{
		float4 p = float4((c & 1) ? bmax.x : bmin.x, (c & 2) ? bmax.y : bmin.y, (c & 4) ? bmax.z : bmin.z, 1.0);
		float4 h = float4(dot(p, gg[GG_VP + 0]), dot(p, gg[GG_VP + 1]), dot(p, gg[GG_VP + 2]), dot(p, gg[GG_VP + 3]));
		if (h.w <= 1e-4)
			return 29u << 3; // the box reaches the camera / рамка сягає камери
		float3 n = h.xyz / h.w;
		lo = min(lo, n.xy);
		hi = max(hi, n.xy);
		zmin = min(zmin, n.z);
	}
	if (zmin <= 0.0)
		return 29u << 3;
	float2 size = GG_DEPTH_SIZE;
	float2 pmin = float2((lo.x * 0.5 + 0.5) * size.x, (0.5 - hi.y * 0.5) * size.y);
	float2 pmax = float2((hi.x * 0.5 + 0.5) * size.x, (0.5 - lo.y * 0.5) * size.y);
	if (pmax.x < 0.0 || pmax.y < 0.0 || pmin.x >= size.x || pmin.y >= size.y)
		return 30u << 3; // off the screen / поза екраном
	pmin = clamp(pmin, 0.0, size - 1.0);
	pmax = clamp(pmax, 0.0, size - 1.0);
	uint2 a = (uint2)pmin;
	uint2 b = (uint2)pmax;
	uint ext = max(b.x - a.x, b.y - a.y);
	uint k = ext ? firstbithigh(ext) : 0;
	if (k >= GG_LEVELS)
		return 31u << 3; // too big / завелика
	uint ke = k >= 6 ? k - 6 : 0; // a texel of level ke: 2^( ke + 1 ) pixels / тексель рівня ke: 2^( ke + 1 ) пікселів
	float4 r = gg[GG_HIZ_RECT + ke];
	uint2 last = uint2(r.zw) - 1;
	uint2 ta = min(a >> (ke + 1), last);
	uint2 tb = min(b >> (ke + 1), last);
	int2 o = int2(r.xy);
	// Edited by Ivan Danko, 2026-12-10: culling stage 5, ruler 8d-2c: + inner
	// Змінено (Ivan Danko, 2026-12-10): етап 5 відсікання, замір 8d-2c: + inner
	uint shown = 0, inner = 0;
	[loop] for (uint y = ta.y; y <= tb.y; ++y)
	{
		[loop] for (uint x = ta.x; x <= tb.x; ++x)
		{
			if (zmin > grass_gpu_hiz.Load(int3(o + int2(x, y), 0)))
				continue;
			++shown;
			if (x != ta.x && x != tb.x && y != ta.y && y != tb.y)
				++inner;
		}
	}
	return (ke << 3) | (min(shown, 4095u) << 8) | (min(inner, 4095u) << 20);
}

// the counts ( bytes ): 0 visuals, 4 triangles, 8 hidden static, 12 hidden dynamic, 16 hidden static tested by HOM this
// frame, 20 hidden static passed by HOM's delay, 24 hidden triangles, 28 dynamic visuals
// лічильники ( байти ): 0 візуали, 4 трикутники, 8 сховані статичні, 12 сховані динамічні, 16 сховані статичні, що їх
// HOM перевірив у цьому кадрі, 20 сховані статичні, пропущені затримкою HOM, 24 сховані трикутники, 28 динамічні візуали
// Edited by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2a - the visuals with flag 32 only: 32 visuals, 36 their
// triangles, 40 / 44 hidden by the depth ( occ_hidden_fine; visuals / triangles ), 48 / 52 caught by HOM now ( flag 4 ),
// 56 / 60 caught by (a) ( flag 8 ), 64 / 68 caught by (a)+(b) ( flag 16 ), 72 / 76 / 80 false ( hidden by the buffer,
// shown by the depth ) by HOM now / (a) / (a)+(b), 84 the triangles of the false (a)+(b), 88 the dynamic false (a)+(b),
// 92 hidden by occ_hidden
// Змінено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2a - лише візуали з прапорцем 32: 32 візуали, 36 їхні
// трикутники, 40 / 44 сховані глибиною ( occ_hidden_fine; візуали / трикутники ), 48 / 52 впіймані HOM зараз
// ( прапорець 4 ), 56 / 60 впіймані (a) ( прапорець 8 ), 64 / 68 впіймані (a)+(b) ( прапорець 16 ), 72 / 76 / 80 хибні
// ( сховані буфером, показані глибиною ) HOM зараз / (a) / (a)+(b), 84 трикутники хибних (a)+(b), 88 динамічні хибні
// (a)+(b), 92 сховані occ_hidden
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint4 a = occ_items.Load4(id.x * 32);
	uint4 b = occ_items.Load4(id.x * 32 + 16);
	if (b.w & 0x80000000u)
		return; // the padding / доповнення
	bool dyn = (b.w & 1u) != 0;
	uint was; // not read / не читається
	occ_out.InterlockedAdd(0, 1u, was);
	occ_out.InterlockedAdd(4, a.w, was);
	if (dyn)
		occ_out.InterlockedAdd(28, 1u, was);
	bool hc = occ_hidden(asfloat(a.xyz), asfloat(b.xyz));
	if (hc)
	{
		occ_out.InterlockedAdd(dyn ? 12 : 8, 1u, was);
		if (!dyn)
			occ_out.InterlockedAdd((b.w & 2u) ? 16 : 20, 1u, was);
		occ_out.InterlockedAdd(24, a.w, was);
	}
	if ((b.w & 32u) == 0)
		return; // not tested by the CPU buffers / не перевірено буферами CPU
	bool hf = occ_hidden_fine(asfloat(a.xyz), asfloat(b.xyz));
	occ_out.InterlockedAdd(32, 1u, was);
	occ_out.InterlockedAdd(36, a.w, was);
	if (hc)
		occ_out.InterlockedAdd(92, 1u, was);
	if (hf)
	{
		occ_out.InterlockedAdd(40, 1u, was);
		occ_out.InterlockedAdd(44, a.w, was);
	}
	[unroll] for (uint v = 0; v < 3; ++v)
	{
		if ((b.w & (4u << v)) == 0)
			continue;
		if (hf)
		{
			occ_out.InterlockedAdd(48 + v * 8, 1u, was);
			occ_out.InterlockedAdd(52 + v * 8, a.w, was);
		}
		else
			occ_out.InterlockedAdd(72 + v * 4, 1u, was);
	}
	if ((b.w & 16u) != 0 && !hf)
	{
		occ_out.InterlockedAdd(84, a.w, was);
		if (dyn)
			occ_out.InterlockedAdd(88, 1u, was);
	}
	// Written by Ivan Danko, 2026-12-09: culling stage 5, ruler 8d-2b: the verdict ( r4_occ_verdicts )
	// Створено (Ivan Danko, 2026-12-09): етап 5 відсікання, замір 8d-2b: вердикт ( r4_occ_verdicts )
	uint vd = 4u | (hf ? 1u : 0u) | (hc ? 2u : 0u);
	if ((b.w & 28u) != 0 && !hf)
		vd |= occ_exact(asfloat(a.xyz), asfloat(b.xyz));
	occ_out.Store(96 + id.x * 4, vd);
}
