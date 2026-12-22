// Written by Ivan Danko, 2026-12-07: the new grass system ( "r__grass_gpu 1" ) - the GPU copy of deffer_grass.vs
// ( Screen Space Shaders grass, details_blend.s ). Only the blade fetch differs: the blade comes from the lists the
// compute passes wrote ( grass_gpu.h, by SV_InstanceID ) instead of the constant arrays "array" and "exdata". Every
// other line is deffer_grass.vs as it is. The engine takes this file instead of deffer_grass.vs only for the grass
// the new system draws ( xrRenderPC_R4\r4_grass_gpu.cpp, grass_gpu_twin_vs ).
// Створено (Ivan Danko, 2026-12-07): нова система трави ( "r__grass_gpu 1" ) - GPU-копія deffer_grass.vs ( трава
// Screen Space Shaders, details_blend.s ). Відрізняється лише вибірка травинки: травинка береться зі списків, які
// записали обчислювальні проходи ( grass_gpu.h, за SV_InstanceID ), замість масивів констант "array" і "exdata".
// Кожен інший рядок - deffer_grass.vs як є. Рушій бере цей файл замість deffer_grass.vs лише для трави, яку малює
// нова система ( xrRenderPC_R4\r4_grass_gpu.cpp, grass_gpu_twin_vs ).
#define SSFX_WIND_ISGRASS

#include "common.h"
#include "check_screenspace.h"

#include "screenspace_mvectors.h"

// Written by Ivan Danko, 2026-12-07: the blade fetch of the new grass system / вибірка травинки нової системи трави
#include "grass_gpu.h"
// Written by Ivan Danko, 2026-12-08: design G2 - the packed values for the pixel shader / упаковані значення
#include "grass_gpu_io.h"

uniform float4 ssfx_floravariation; // Grass Int, Grass Freq, Foliage Int, Foliage Freq

float4 grass_anim_prev;

float4 benders_prevpos[32]; // Prev Frame
float4 benders_pos[32]; // Current Frame
float4 benders_setup;
// Edited by Ivan Danko, 2026-12-07: "exdata[61]" is gone - the blade comes from grass_gpu.h
// Змінено (Ivan Danko, 2026-12-07): "exdata[61]" прибрано - травинка береться з grass_gpu.h
int grass_align;

float4 consts; // {1/quant,1/quant,diffusescale,ambient}
float4 wave; // cx,cy,cz,tm
float4 dir2D;
// Edited by Ivan Danko, 2026-12-07: "array[61*4]" is gone - the blade comes from grass_gpu.h
// Змінено (Ivan Danko, 2026-12-07): "array[61*4]" прибрано - травинка береться з grass_gpu.h

float4 wind;

#ifdef SSFX_WIND
	#include "screenspace_wind.h"
#endif

// Edited by Ivan Danko, 2026-12-07: the instance number picks the blade ( was v.misc.w into "array" )
// Змінено (Ivan Danko, 2026-12-07): номер екземпляра вибирає травинку ( було v.misc.w в "array" )
// Edited by Ivan Danko, 2026-12-08: design G2 - returns v2p_grass_gpu ( grass_gpu_io.h ); the body fills
// v2p_bumped O as before and grass_gpu_pack packs it at the end
// Змінено (Ivan Danko, 2026-12-08): проєкт G2 - повертає v2p_grass_gpu ( grass_gpu_io.h ); тіло заповнює
// v2p_bumped O, як раніше, і grass_gpu_pack пакує його в кінці
v2p_grass_gpu 	main (v_detail v, uint iid : SV_InstanceID)
{
	v2p_bumped 		O;
	// Edited by Ivan Danko, 2026-12-07: the same m0, m1, m2, c0 and data as array[ i + 0 .. 3 ] and exdata[ i / 4 ]
	// Змінено (Ivan Danko, 2026-12-07): ті самі m0, m1, m2, c0 і data, що array[ i + 0 .. 3 ] і exdata[ i / 4 ]
	float4 m0, m1, m2, c0, data;
	grass_gpu_fetch(iid, m0, m1, m2, c0, data);

	// Transform pos to world coords
	float4 P;
 	P.x = dot(m0, v.pos);
 	P.y = dot(m1, v.pos);
 	P.z = dot(m2, v.pos);
	P.w = 1;

	float H = P.y - m1.w; // height of vertex (scaled)

	// Force grass to go up
	P.xz = P.xz - 0.5f * data.xz * H * grass_align;

	float4 P_prev = 0;

#ifndef SSFX_WIND
	float dp = calc_cyclic(dot(P, wave));
	float frac = v.misc.z * consts.x;	// fractional
	float inten = H * dp;
	float2 result = calc_xz_wave(dir2D.xz * inten, frac);

	float4 pos = float4(P.x + result.x, P.y, P.z + result.y, 1);
#else
	float3	wind_result = ssfx_wind_grass(P.xyz, H, ssfx_wind_setup(), false);
	float4 pos = float4(P.xyz + wind_result.xyz, 1);

	// Prev Position
	P_prev = float4(P.xyz + ssfx_wind_grass(P.xyz, H, ssfx_wind_setup(), true), 1);
#endif

	// INTERACTIVE GRASS - SSS Update 15.4
	// https://www.moddb.com/mods/stalker-anomaly/addons/screen-space-shaders/
#ifdef SSFX_INTER_GRASS
#if SSFX_INT_GRASS > 0
	// Written by Ivan Danko, 2026-12-08: design G1 - both loops run only for a blade whose slot a bender reaches
	// ( grass_gpu.h, grass_gpu_no_bend ); elsewhere they add exactly 0 ( design A: bend = 0 at every step ).
	// Створено (Ivan Danko, 2026-12-08): проєкт G1 - обидва цикли виконуються лише для травинки, до комірки якої
	// дістає згинач ( grass_gpu.h, grass_gpu_no_bend ); деінде вони додають рівно 0 ( проєкт A: bend = 0 ).
	[branch] if (!grass_gpu_no_bend)
	{
	for (int b = 0; b < SSFX_INT_GRASS + 1; b++)
	{
		// Direction, Radius & Bending Strength, Distance and Height Limit
		float3 dir = benders_pos[b + 16].xyz;
		float3 rstr = float3(benders_pos[b].w, benders_pos[b + 16].ww);
		bool non_dynamic = rstr.x <= 0 ? true : false;
		float dist = distance(pos.xz, benders_pos[b].xz);

		// Adjustments ( Fix Radius or Dynamic Radius )
		rstr.x = non_dynamic ? benders_setup.x : rstr.x;
 		rstr.yz *= non_dynamic ? benders_setup.yz : 1.0f;

		// Strength through distance and bending direction.
		float bend = 1.0f - saturate(dist / (rstr.x + 0.001f));
		// Edited by Ivan Danko, 2026-12-08: a vertex out of this bender's reach ( bend = 0 ) skips the rest of the
		// step - there it adds exactly 0 ( dist > 0, so normalize is finite ). The height limit moved in here: it reads
		// rstr.x only for a dynamic bender, whose rstr.x the adjustment above keeps - the same value.
		// Змінено (Ivan Danko, 2026-12-08): вершина поза досяжністю цього згинача ( bend = 0 ) пропускає решту
		// кроку - там вона додає рівно 0 ( dist > 0, тож normalize скінченний ). Обмеження висоти перенесено сюди:
		// воно читає rstr.x лише для динамічного згинача, чий rstr.x коригування вище не змінює, - те саме значення.
		[branch] if (bend > 0)
		{
			float height_limit = 1.0f - saturate(abs(pos.y - benders_pos[b].y) / ( non_dynamic ? 2.0f : rstr.x ));
			height_limit *= H;

			float3 bend_dir = normalize(pos.xyz - benders_pos[b].xyz) * bend;
			float3 dir_limit = dir.y >= -1 ? saturate(dot(bend_dir.xyz, dir.xyz) * 5.0f) : 1.0f; // Limit if nedeed

			// Apply direction limit
			bend_dir.xz *= dir_limit.xz;

			// Apply vertex displacement
			pos.xz += bend_dir.xz * 2.0f * rstr.yy * height_limit; 			// Horizontal
			pos.y -= bend * 0.6f * rstr.z * height_limit * dir_limit.y;		// Vertical
		}
	}

	// Prev Frame
	for (int p = 0; p < SSFX_INT_GRASS + 1; p++)
	{
		// Direction, Radius & Bending Strength, Distance and Height Limit
		float3 dir = benders_prevpos[p + 16].xyz;
		float3 rstr = float3(benders_prevpos[p].w, benders_prevpos[p + 16].ww);
		bool non_dynamic = rstr.x <= 0 ? true : false;
		float dist = distance(P_prev.xz, benders_prevpos[p].xz);

		// Adjustments ( Fix Radius or Dynamic Radius )
		rstr.x = non_dynamic ? benders_setup.x : rstr.x;
 		rstr.yz *= non_dynamic ? benders_setup.yz : 1.0f;

		// Strength through distance and bending direction.
		float bend = 1.0f - saturate(dist / (rstr.x + 0.001f));
		// Edited by Ivan Danko, 2026-12-08: a vertex out of this bender's reach ( bend = 0 ) skips the rest of the
		// step - there it adds exactly 0 ( dist > 0, so normalize is finite ). The height limit moved in here: it reads
		// rstr.x only for a dynamic bender, whose rstr.x the adjustment above keeps - the same value.
		// Змінено (Ivan Danko, 2026-12-08): вершина поза досяжністю цього згинача ( bend = 0 ) пропускає решту
		// кроку - там вона додає рівно 0 ( dist > 0, тож normalize скінченний ). Обмеження висоти перенесено сюди:
		// воно читає rstr.x лише для динамічного згинача, чий rstr.x коригування вище не змінює, - те саме значення.
		[branch] if (bend > 0)
		{
			float height_limit = 1.0f - saturate(abs(P_prev.y - benders_prevpos[p].y) / ( non_dynamic ? 2.0f : rstr.x ));
			height_limit *= H;

			float3 bend_dir = normalize(P_prev.xyz - benders_prevpos[p].xyz) * bend;
			float3 dir_limit = dir.y >= -1 ? saturate(dot(bend_dir.xyz, dir.xyz) * 5.0f) : 1.0f; // Limit if nedeed

			// Apply direction limit
			bend_dir.xz *= dir_limit.xz;

			P_prev.xz += bend_dir.xz * 2.0f * rstr.yy * height_limit; 			// Horizontal
			P_prev.y -= bend * 0.6f * rstr.z * height_limit * dir_limit.y;		// Vertical
		}
	}
	// Written by Ivan Danko, 2026-12-08: design G1 - the end of the block that skips both loops
	// Створено (Ivan Danko, 2026-12-08): проєкт G1 - кінець блоку, що пропускає обидва цикли
	}
#endif
#endif

	// FLORA FIXES & IMPROVEMENTS - SSS Update 22
	// https://www.moddb.com/mods/stalker-anomaly/addons/screen-space-shaders/

	// Use terrain normal [ c0.xyz ]
	float3 N = mul((float3x3)m_WV, data.xyz);

	float3x3 xform = 0;

	// Normal
	xform[0].z = N.x;
	xform[1].z = N.y;
	xform[2].z = N.z;

	// Alpha here
	xform[0].x = data.w;

	// Feed this transform to pixel shader
	O.M1 			= xform[0];
	O.M2 			= xform[1];
	O.M3 			= xform[2];

	// Eye-space pos/normal
	float 	hemi 	= clamp(c0.w, 0.05f, 1.0f); // Some spots are bugged ( Full black ), better if we limit the value till a better solution. // Option -> v_hemi(N);
	float3	Pe		= mul		(m_V,  	pos		);
	O.tcdh 			= float4	((v.misc * consts).xyyy);
	O.hpos 			= mul		(m_VP,	pos		);
	O.position		= float4	(Pe, 	hemi	);

	// Values to calc motion vectors
	O.vel_curr = O.hpos;
	O.vel_prev = mul(m_vp_prev, P_prev);

	O.sss_extra = float4(0, 0, hash12(floor((P.xz + m0.xx * 2.0f) * ssfx_floravariation.y)), H);

	// TAA Jitter
	if (H < 0.1f)
		O.hpos.xy = ssfx_taa_jitter(O.hpos);

#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
	// The donor writes hemi * c_sun.x + c_sun.y here. In this engine c_sun is bound only by
	// FTreeVisual ( R_Backend_tree::set_c_sun ) and never by the detail manager that draws the
	// grass, so the name is not even declared and the shader does not compile. Call of Pripyat's
	// own deffer_detail_w_flat.vs takes the sun occlusion straight out of the instance data, c0.x -
	// the same array[i+3] entry hemi above is read from - so that is what goes in here.
	O.tcdh.w		= c0.x;					// (,,,dir-occlusion)
#endif

	// Edited by Ivan Danko, 2026-12-08: design G2 - packed / упаковано ( grass_gpu_io.h )
	return grass_gpu_pack(O);
}
FXVS;
