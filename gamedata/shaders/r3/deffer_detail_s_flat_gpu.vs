// Written by Ivan Danko, 2026-12-07: the new grass system ( "r__grass_gpu 1" ) - the GPU copy of
// deffer_detail_s_flat.vs ( the still grass, both versions: with and without Screen Space Shaders ). Only the blade
// fetch differs: the blade comes from the lists the compute passes wrote ( grass_gpu.h, by SV_InstanceID ) instead of
// the constant array "array". Every other line is deffer_detail_s_flat.vs as it is. The engine takes this file
// instead of deffer_detail_s_flat.vs only for the grass the new system draws ( xrRenderPC_R4\r4_grass_gpu.cpp ).
// Створено (Ivan Danko, 2026-12-07): нова система трави ( "r__grass_gpu 1" ) - GPU-копія deffer_detail_s_flat.vs
// ( нерухома трава, обидві версії: зі Screen Space Shaders і без ). Відрізняється лише вибірка травинки: травинка
// береться зі списків, які записали обчислювальні проходи ( grass_gpu.h, за SV_InstanceID ), замість масиву
// констант "array". Кожен інший рядок - deffer_detail_s_flat.vs як є. Рушій бере цей файл замість
// deffer_detail_s_flat.vs лише для трави, яку малює нова система ( xrRenderPC_R4\r4_grass_gpu.cpp ).
// Screen Space Shaders on / off ( ssfx_enable ): with SSS on the DX11 renderer defines
// IE_SSFX_ENABLED and the SSS version is compiled; with SSS off, and on DX10, the game's
// own version after #else. Both are copied unchanged ( _ssfx_work\transfer_shaders.py ).
#ifdef IE_SSFX_ENABLED
#include "common.h"

#include "screenspace_mvectors.h"

// Written by Ivan Danko, 2026-12-07: the blade fetch of the new grass system / вибірка травинки нової системи трави
#include "grass_gpu.h"

uniform float4 		consts; // {1/quant,1/quant,diffusescale,ambient}
//uniform float4 		array	[200] : register(c12);
//tbuffer DetailsData
//{
// Edited by Ivan Danko, 2026-12-07: "array[61*4]" is gone - the blade comes from grass_gpu.h
// Змінено (Ivan Danko, 2026-12-07): "array[61*4]" прибрано - травинка береться з grass_gpu.h
//}

// Edited by Ivan Danko, 2026-12-07: the instance number picks the blade ( was v.misc.w into "array" )
// Змінено (Ivan Danko, 2026-12-07): номер екземпляра вибирає травинку ( було v.misc.w в "array" )
v2p_flat 	main (v_detail v, uint iid : SV_InstanceID)
{
	v2p_flat 		O;
	// Edited by Ivan Danko, 2026-12-07: the same m0, m1, m2, c0 as array[ i + 0 .. 3 ]
	// Змінено (Ivan Danko, 2026-12-07): ті самі m0, m1, m2, c0, що array[ i + 0 .. 3 ]
	float4 m0, m1, m2, c0, data;
	grass_gpu_fetch(iid, m0, m1, m2, c0, data);

	// Transform pos to world coords
	float4 	pos;
 	pos.x 		= dot	(m0, v.pos);
 	pos.y 		= dot	(m1, v.pos);
 	pos.z 		= dot	(m2, v.pos);
	pos.w 		= 1;

	// Normal in world coords
	float3 	norm;
		norm.x 	= pos.x - m0.w	;
		norm.y 	= pos.y - m1.w	+ .75f;	// avoid zero
		norm.z	= pos.z - m2.w	;

	// Final out
	float4	Pp 	= mul		(m_WVP,	pos				);
	O.hpos 		= Pp;
	float3 orig		= mul		(m_WV,  normalize(norm)	);

	// TAA Jitter
	O.hpos.xy = ssfx_taa_jitter(O.hpos);

O.N = lerp(orig, mul((float3x3)m_WV,  v.pos), 0.25);
	float3	Pe	= mul		(m_WV,  pos				);
	O.tcdh 		= float4	((v.misc * consts).xyyy	);

# if defined(USE_R2_STATIC_SUN)
	O.tcdh.w	= c0.x;								// (,,,dir-occlusion)
# endif

	O.position	= float4	(Pe, 		c0.w		);

	return O;
}
FXVS;
#else
#include "common.h"

// Written by Ivan Danko, 2026-12-07: the blade fetch of the new grass system / вибірка травинки нової системи трави
#include "grass_gpu.h"

uniform float4 		consts; // {1/quant,1/quant,diffusescale,ambient}
//uniform float4 		array	[200] : register(c12);
//tbuffer DetailsData
//{
// Edited by Ivan Danko, 2026-12-07: "array[61*4]" is gone - the blade comes from grass_gpu.h
// Змінено (Ivan Danko, 2026-12-07): "array[61*4]" прибрано - травинка береться з grass_gpu.h
//}

// Edited by Ivan Danko, 2026-12-07: the instance number picks the blade ( was v.misc.w into "array" )
// Змінено (Ivan Danko, 2026-12-07): номер екземпляра вибирає травинку ( було v.misc.w в "array" )
v2p_flat 	main (v_detail v, uint iid : SV_InstanceID)
{
	v2p_flat 		O;
	// Edited by Ivan Danko, 2026-12-07: the same m0, m1, m2, c0 as array[ i + 0 .. 3 ]
	// Змінено (Ivan Danko, 2026-12-07): ті самі m0, m1, m2, c0, що array[ i + 0 .. 3 ]
	float4 m0, m1, m2, c0, data;
	grass_gpu_fetch(iid, m0, m1, m2, c0, data);

	// Transform pos to world coords
	float4 	pos;
 	pos.x 		= dot	(m0, v.pos);
 	pos.y 		= dot	(m1, v.pos);
 	pos.z 		= dot	(m2, v.pos);
	pos.w 		= 1;

	// Normal in world coords
	float3 	norm;
		norm.x 	= pos.x - m0.w	;
		norm.y 	= pos.y - m1.w	+ .75f;	// avoid zero
		norm.z	= pos.z - m2.w	;

	// Final out
	float4	Pp 	= mul		(m_WVP,	pos				);
	O.hpos 		= Pp;
	O.N 		= mul		(m_WV,  normalize(norm)	);
	float3	Pe	= mul		(m_WV,  pos				);
	O.tcdh 		= float4	((v.misc * consts).xyyy	);

# if defined(USE_R2_STATIC_SUN)
	O.tcdh.w	= c0.x;								// (,,,dir-occlusion)
# endif

	O.position	= float4	(Pe, 		c0.w		);

	return O;
}
FXVS;
#endif
