// Written by Ivan Danko, 2026-12-08: design G2 ( KB grass_gpu.md «Design G» ) - the values deffer_grass_gpu.vs hands
// to the pixel shaders of the GPU grass ( deffer_grass_gpu.ps, grass_gpu_shadow.ps ), packed. v2p_bumped
// ( common_iostructs.h ) carries them in 9 sets, most of them zeros: M1 M2 M3 = 4 values in 9 cells ( the blade's
// alpha M1.x + the terrain normal M1.z M2.z M3.z; deffer_grass_gpu.vs sets the rest to 0 ), sss_extra = 2 values in 4
// ( the colour hash z, the vertex height H w; x y = 0 ), RDrops = never written. Packed: the normal and the alpha in
// one set, the hash and H in the z of the two motion vector sets ( ssfx_mv_calc reads only x, y and w of them ). The
// same values reach the pixel shader: grass_gpu_unpack puts them back into p_bumped as deffer_grass_gpu.vs wrote them.
// Створено (Ivan Danko, 2026-12-08): проєкт G2 - значення, які deffer_grass_gpu.vs передає піксельним шейдерам
// GPU-трави ( deffer_grass_gpu.ps, grass_gpu_shadow.ps ), упаковані. v2p_bumped ( common_iostructs.h ) несе їх у 9
// наборах, здебільшого нулі: M1 M2 M3 = 4 значення в 9 комірках ( альфа травинки M1.x + нормаль ґрунту M1.z M2.z
// M3.z; решту deffer_grass_gpu.vs ставить у 0 ), sss_extra = 2 значення в 4 ( хеш кольору z, висота вершини H w;
// x y = 0 ), RDrops не пишеться ніколи. Упаковано: нормаль і альфа в одному наборі, хеш і H у z двох наборів векторів
// руху ( ssfx_mv_calc читає з них лише x, y і w ). До піксельного шейдера доходять ті самі значення: grass_gpu_unpack
// повертає їх у p_bumped так, як їх писав deffer_grass_gpu.vs.
#ifndef GRASS_GPU_IO_H
#define GRASS_GPU_IO_H

struct v2p_grass_gpu
{
#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
	float4 tcdh : TEXCOORD0; // as v2p_bumped: the texture coordinates, w = the sun occlusion / як у v2p_bumped
#else
	float2 tcdh : TEXCOORD0; // as v2p_bumped: the texture coordinates / як у v2p_bumped
#endif
	float4 position : TEXCOORD1; // as v2p_bumped: the eye-space position + hemi / як у v2p_bumped
	float4 na : TEXCOORD2; // the normal ( M1.z, M2.z, M3.z ) + the blade's alpha ( M1.x ) / нормаль + альфа
	float4 vel_curr : VEL_CURRENT; // x y w as v2p_bumped; z = sss_extra.z ( the hash ) / z = хеш
	float4 vel_prev : VEL_PREVIOUS; // x y w as v2p_bumped; z = sss_extra.w ( H ) / z = H
	float4 hpos : SV_Position;
};

struct p_grass_gpu
{
#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
	float4 tcdh : TEXCOORD0;
#else
	float2 tcdh : TEXCOORD0;
#endif
	float4 position : TEXCOORD1;
	float4 na : TEXCOORD2;
	float4 vel_curr : VEL_CURRENT;
	float4 vel_prev : VEL_PREVIOUS;
};

// deffer_grass_gpu.vs: its v2p_bumped, packed / його v2p_bumped, упакований
v2p_grass_gpu grass_gpu_pack(v2p_bumped O)
{
	v2p_grass_gpu R;
	R.tcdh = O.tcdh;
	R.position = O.position;
	R.na = float4(O.M1.z, O.M2.z, O.M3.z, O.M1.x);
	R.vel_curr = float4(O.vel_curr.xy, O.sss_extra.z, O.vel_curr.w);
	R.vel_prev = float4(O.vel_prev.xy, O.sss_extra.w, O.vel_prev.w);
	R.hpos = O.hpos;
	return R;
}

// the pixel shaders: p_bumped with the values deffer_grass_gpu.vs wrote ( the zeros of M1 M2 M3 and sss_extra as it
// wrote them; RDrops, never written, = 0; vel z: not read by ssfx_mv_calc )
// піксельні шейдери: p_bumped зі значеннями, які писав deffer_grass_gpu.vs ( нулі M1 M2 M3 і sss_extra як він їх
// писав; RDrops, що не пишеться ніколи, = 0; z векторів руху: ssfx_mv_calc його не читає )
p_bumped grass_gpu_unpack(p_grass_gpu G)
{
	p_bumped I;
	I.tcdh = G.tcdh;
	I.position = G.position;
	I.M1 = float3(G.na.w, 0, G.na.x);
	I.M2 = float3(0, 0, G.na.y);
	I.M3 = float3(0, 0, G.na.z);
	I.RDrops = 0;
#ifdef USE_TDETAIL
	I.tcdbump = 0;
#endif
#ifdef USE_LM_HEMI
	I.lmh = 0;
#endif
	I.vel_curr = float4(G.vel_curr.xy, 0, G.vel_curr.w);
	I.vel_prev = float4(G.vel_prev.xy, 0, G.vel_prev.w);
	I.sss_extra = float4(0, 0, G.vel_curr.z, G.vel_prev.z);
	return I;
}

#endif
