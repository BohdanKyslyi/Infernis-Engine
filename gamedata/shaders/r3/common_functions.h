// Screen Space Shaders on / off ( ssfx_enable ): with SSS on the DX11 renderer defines
// IE_SSFX_ENABLED and the SSS version is compiled; with SSS off, and on DX10, the game's
// own version after #else. Both are copied unchanged ( _ssfx_work\transfer_shaders.py ), except
// one switch in the SSS half:
// Edited by Ivan Danko, 2026-12-03: the Enhanced Shaders tonemap with a console switch
// ( ssfx_es_tonemap, 0 = as before ); see ssfx_es_tonemap below.
// Змінено (Ivan Danko, 2026-12-03): тонмапінг Enhanced Shaders з перемикачем у консолі
// ( ssfx_es_tonemap, 0 = як раніше ); див. ssfx_es_tonemap нижче.
#ifdef IE_SSFX_ENABLED
#ifndef common_functions_h_included
#define common_functions_h_included

// Screen Space Shaders: motion vector / TAA jitter uniforms ( pack_gbuffer, gbuffer_load_data )
#include "screenspace_mvectors.h"

// Screen Space Shaders: the sRGB <-> linear helpers of the pseudo-PBR module, Enhanced Shaders 1.10.
// The Enhanced Shaders copy of this file includes them in the same place, for every shader. Nothing
// calls them unless SSFX_ENHANCED_SHADERS is on.
#include "srgb.h"

// Screen Space Shaders: two engine constants Anomaly declares in its own common.h and stock Call
// of Pripyat does not. Both are already bound by this engine in Blender_Recorder_StandartBinding
// ( r_Constant("m_inv_V", &binder_inv_v) and r_Constant("screen_res", &binder_screen_res) ), so
// only the declaration was missing. They live here rather than in shared\common.h because every
// shader reaches this file through common.h, while the handful of stock shaders that declare
// screen_res for themselves - hud_crosshair.vs, ssao_blur.ps, ssao_hbao.ps, stub_notransform_*.vs -
// include common_iostructs.h only and never see this, so nothing is redefined.
uniform float3x4 m_inv_V;  // inverse view matrix: view space back to world space
uniform float4 screen_res; // .xy - width/height, .zw - 1/width, 1/height

// Screen Space Shaders: the sun direction in eye space. Monolith keeps it in the static_globals
// cbuffer of shared\common.h; this engine's copy of that file has the line, but inside the /* */
// block that starts at line 52, so it never reaches the compiler. The engine binds it all the same
// ( r_Constant("L_sun_dir_e", &binder_sun0_dir_e) ), so declaring it here is enough. Needed by
// screenspace_shadows.h for the sun contact-shadow ray ( ssfx_sss.ps, ssfx_sss_ext.ps ).
uniform float3 L_sun_dir_e;

// Screen Space Shaders: the weather rain state. Monolith declares it in the same static_globals
// cbuffer ( shared\common.h line 51 ), so every shader sees it; this engine's shared\common.h has
// no such line at all. The engine binds it already ( r_Constant("rain_params",
// &binder_rain_params) ). It has to live here and not in screenspace_common.h, because the flora
// and puddle shaders that read it - deffer_grass.ps, deffer_tree_branch_aref_bump-hq.ps,
// deffer_terrain_high_flat_d.ps - include check_screenspace.h only and never pull in
// screenspace_common.h.
uniform float4 rain_params; // .x - rain density, .y - wetness accumulator, .zw = 0

// Screen Space Shaders: hash and colour helpers SSFX expects from Anomaly's common_functions.h.
// Taken from the Monolith base set unchanged, so the noise patterns match the reference exactly.
float3 vibrance( float3 img, float val )
{
    float luminance = dot( float3( img.rgb ), LUMINANCE_VECTOR );
    return float3( lerp( luminance, float3( img.rgb ), val ));
}

float hash12(float2 p)
{
	float3 p3  = frac(float3(p.xyx) * .1031);
    p3 += dot(p3, p3.yzx + 19.19);
    return frac((p3.x + p3.y) * p3.z);
}

float2 hash22(float2 p)
{
	float3 p3 = frac(float3(p.xyx) * float3(.1031, .1030, .0973));
    p3 += dot(p3, p3.yzx+19.19);
    return frac((p3.xx+p3.yz)*p3.zy);
}

float rand(float n)
{
    return frac(cos(n)*343.42);
}

// noise() is a legacy Direct3D 9 HLSL intrinsic that was never implemented in any shader model, so
// without this definition fxc binds the call to the intrinsic and fails with X4532. Monolith
// declares its own right here, after rand; copied unchanged. Used by pda_overlay.ps and
// screenspace_debanding.h / ssfx_fog_scattering.ps.
float noise(float2 tc)
{
    return frac(sin(dot(tc, float2(12.0, 78.0) + (timers.x) )) * 43758.0)*0.25f;
}

// contrast function
float Contrast(float Input, float ContrastPower)
{
 //piecewise contrast function
 bool IsAboveHalf = Input > 0.5 ;
 float ToRaise = saturate(2*(IsAboveHalf ? 1-Input : Input));
 float Output = 0.5*pow(ToRaise, ContrastPower); 
 Output = IsAboveHalf ? 1-Output : Output;
 return Output;
}

// Written by Ivan Danko, 2026-12-03: the Enhanced Shaders tonemap with a console switch ( decided
// 2026-12-02: both looks in the game, the console picks one ). ssfx_es_tonemap.x comes from the console
// command ssfx_es_tonemap ( xrRender_console.cpp, bound in Blender_Recorder_StandartBinding.cpp, DX11
// only ): 0 = this file's own tonemap, combine_bloom and blend_soft, as before; 1 = the
// Enhanced Shaders ones below ( the default ). With 1 the exposure passes switch too ( main_es in bloom_build.ps,
// bloom_luminance_1.ps, bloom_luminance_2.ps, bloom_luminance_3.ps ).
// Створено (Ivan Danko, 2026-12-03): тонмапінг Enhanced Shaders з перемикачем у консолі ( рішення
// 2026-12-02: обидва вигляди в грі, консоль обирає один ). ssfx_es_tonemap.x задає консольна команда
// ssfx_es_tonemap ( xrRender_console.cpp, прив'язка в Blender_Recorder_StandartBinding.cpp, лише DX11 ):
// 0 = власні tonemap, combine_bloom і blend_soft цього файлу, як раніше; 1 = функції
// Enhanced Shaders нижче ( типово ). При 1 перемикаються й проходи експозиції ( main_es у bloom_build.ps,
// bloom_luminance_1.ps, bloom_luminance_2.ps, bloom_luminance_3.ps ).
// Edited by Ivan Danko, 2026-12-03: the default is 1, chosen after the in-game comparison ( in the
// test the Enhanced Shaders look was better, and with 0 the water flickered ).
// Змінено (Ivan Danko, 2026-12-03): типове значення 1, обране після порівняння в грі ( у перевірці
// вигляд Enhanced Shaders був кращим, а з 0 вода мерехтіла ).
uniform float4 ssfx_es_tonemap; // x: 0 = the game's own tonemap, 1 = Enhanced Shaders

// Ported by Ivan Danko, 2026-12-03, from Enhanced Shaders ( its Monolith copy,
// xray_monolith\Enhanced Shaders_monolith\shaders\r3\common_functions.h; its files name no author ): tonemap,
// blend_soft and combine_bloom, unchanged except the names ( _es ) and the blend_soft call in
// combine_bloom_es. SRGBToLinear, LinearTosRGB and tonemap_sRGB come from srgb.h ( included above ),
// the same file as in Enhanced Shaders.
// Перенесення з Enhanced Shaders ( копія Monolith,
// xray_monolith\Enhanced Shaders_monolith\shaders\r3\common_functions.h; у його файлах автора не вказано ) -
// Ivan Danko, 2026-12-03: tonemap, blend_soft і combine_bloom без змін, крім назв ( _es ) і виклику
// blend_soft у combine_bloom_es. SRGBToLinear, LinearTosRGB і tonemap_sRGB - з srgb.h ( підключений
// вище ), того самого файлу, що й в Enhanced Shaders.
void        tonemap_es (out float4 low, out float4 high, float3 rgb, float scale)
{
	rgb =    	SRGBToLinear(rgb);
	scale =    	SRGBToLinear(scale);
	rgb =    	rgb*scale;
	rgb =    	LinearTosRGB(rgb);

	const float fWhiteIntensity = 11.2;

	low =   float4(tonemap_sRGB(rgb, fWhiteIntensity ), 0);
	high = 	float4(rgb/def_hdr, 0);
}

float3 blend_soft_es(float3 a, float3 b)
{
	//return 1.0 - (1.0 - a) * (1.0 - b);
	
	//gamma correct and inverse tonemap to add bloom
	a = SRGBToLinear(a); //post tonemap render
	a = a / max(0.004, 1-a); //inverse tonemap
	//a = a / max(0.001, 1-a); //inverse tonemap
	b = SRGBToLinear(b); //bloom

	a += b; //bloom add
	
	a = a / (1+a) ; //tonemap
	
	a = LinearTosRGB(a);
	return a;
}

float4 combine_bloom_es(float3 low, float4 high)    
{
	//return	float4(low + high*high.a, 1); //add
	high.rgb  *= high.a;
	return	float4(blend_soft_es(low.rgb, high.rgb),1); //screen
}	

void tonemap( out float4 low, out float4 high, float3 rgb, float scale)
{
 // Edited by Ivan Danko, 2026-12-03: the Enhanced Shaders tonemap when ssfx_es_tonemap.x = 1 ( see
 // above ); the game's own tonemap is the else branch, its lines unchanged ( one exit: an early return
 // makes the compiler warn X4000 )
 // Змінено (Ivan Danko, 2026-12-03): тонмапінг Enhanced Shaders, коли ssfx_es_tonemap.x = 1 ( див.
 // вище ); власний тонмапінг гри - гілка else, її рядки без змін ( один вихід: ранній return дає
 // попередження компілятора X4000 )
 [branch] if (ssfx_es_tonemap.x > 0.5f)
 {
 	tonemap_es(low, high, rgb, scale);
 }
 else
 {
 rgb = rgb*scale;

 const float fWhiteIntensity = 1.7;

 const float fWhiteIntensitySQR = fWhiteIntensity*fWhiteIntensity;

// low = (rgb/(rgb + 1)).xyzz;
 low = ( (rgb*(1+rgb/fWhiteIntensitySQR)) / (rgb+1) ).xyzz;

 high = rgb.xyzz/def_hdr; // 8x dynamic range

/*
 rgb = rgb*scale;

 low = rgb.xyzz;
 high = low/def_hdr; // 8x dynamic range
*/
 }
}

float4 combine_bloom( float3 low, float4 high) 
{
 // Edited by Ivan Danko, 2026-12-03: the Enhanced Shaders bloom add when ssfx_es_tonemap.x = 1 ( see
 // tonemap_es above ); the game's own add is the else branch, its line unchanged but for res ( one
 // exit: an early return makes the compiler warn X4000 )
 // Змінено (Ivan Danko, 2026-12-03): додавання блуму Enhanced Shaders, коли ssfx_es_tonemap.x = 1
 // ( див. tonemap_es вище ); власне додавання гри - гілка else, її рядок без змін, крім res ( один
 // вихід: ранній return дає попередження компілятора X4000 )
 float4 res;
 [branch] if (ssfx_es_tonemap.x > 0.5f)
 	res = combine_bloom_es(low, high);
 else
 	res = float4( low + high*high.a, 1.h );
 return res;
}

float calc_fogging( float4 w_pos ) 
{
 return dot(w_pos,fog_plane); 
}

float2 unpack_tc_base( float2 tc, float du, float dv )
{
 return (tc.xy + float2 (du,dv))*(32.f/32768.f); //!Increase from 32bit to 64bit floating point
}

float3 calc_sun_r1( float3 norm_w ) 
{
 return L_sun_color*saturate(dot((norm_w),-L_sun_dir_w)); 
}

float3 calc_model_hemi_r1( float3 norm_w ) 
{
 return max(0,norm_w.y)*L_hemi_color;
}

float3 calc_model_lq_lighting( float3 norm_w ) 
{
 return L_material.x*calc_model_hemi_r1(norm_w) + L_ambient + L_material.y*calc_sun_r1(norm_w);
}

float3 unpack_normal( float3 v ) { return 2*v-1; }
float3 unpack_bx2( float3 v ) { return 2*v-1; }
float3 unpack_bx4( float3 v ) { return 4*v-2; } //!reduce the amount of stretching from 4*v-2 and increase precision
float2 unpack_tc_lmap( float2 tc ) { return tc*(1.f/32768.f); } // [-1 .. +1 ] 
float4 unpack_color( float4 c ) { return c.bgra; }
float4 unpack_D3DCOLOR( float4 c ) { return c.bgra; }
float3 unpack_D3DCOLOR( float3 c ) { return c.bgr; }

float3 p_hemi( float2 tc )
{
// float3 t_lmh = tex2D (s_hemi, tc);
// float3 t_lmh = s_hemi.Sample( smp_rtlinear, tc);
// return dot(t_lmh,1.h/4.h);
 float4 t_lmh = s_hemi.Sample( smp_rtlinear, tc);
 return t_lmh.a;
}

float get_hemi( float4 lmh)
{
 return lmh.a;
}

float get_sun( float4 lmh)
{
 return lmh.g;
}

float3 v_hemi(float3 n)
{
 return L_hemi_color*(.5f + .5f*n.y); 
}

float3 v_sun(float3 n) 
{
 return L_sun_color*dot(n,-L_sun_dir_w); 
}

float3 calc_reflection( float3 pos_w, float3 norm_w )
{
 return reflect(normalize(pos_w-eye_position), norm_w);
}

// Screen Space Shaders: three helpers SSFX expects from Anomaly's common_functions.h, copied from
// the Monolith base set unchanged and placed where Monolith places them ( right after
// calc_reflection ). blend_soft is used by effects_rain.ps and ssfx_bloom_combine.ps, is_sky by
// ssfx_ao.ps. SKY_WITH_DEPTH is defined nowhere in this shader set, so only the first branch is
// ever compiled; the #else arm is kept verbatim so the file still matches the donor line for line.
float3 blend_soft(float3 a, float3 b)
{
	// Edited by Ivan Danko, 2026-12-03: the Enhanced Shaders soft blend when ssfx_es_tonemap.x = 1 ( see
	// tonemap_es above ); the game's own blend is the else branch, its line unchanged but for res ( one
	// exit: an early return makes the compiler warn X4000 )
	// Змінено (Ivan Danko, 2026-12-03): м'яке змішування Enhanced Shaders, коли ssfx_es_tonemap.x = 1
	// ( див. tonemap_es вище ); власне змішування гри - гілка else, її рядок без змін, крім res ( один
	// вихід: ранній return дає попередження компілятора X4000 )
	float3 res;
	[branch] if (ssfx_es_tonemap.x > 0.5f)
		res = blend_soft_es(a, b);
	else
		res = 1.0 - (1.0 - a) * (1.0 - b);
	return res;
}

// Screen Space Shaders: two more from the same Monolith file, in the same place it keeps them.
// Both belong to the OGSE screen-space sun shafts ( ogse_sunshafts_mask.ps, _blur.ps, _final.ps ).
// Purely additive - no shader in this set declared either name before.
float4 proj_to_screen(float4 proj)
{
	float4 screen = proj;
	screen.x = (proj.x + proj.w);
	screen.y = (proj.w - proj.y);
	screen.xy *= 0.5;
	return screen;
}

float normalize_depth(float depth)
{
	return (saturate(depth/100));
}

#ifndef SKY_WITH_DEPTH
float is_sky(float depth)
{
	return step(depth, SKY_EPS);
}
float is_not_sky(float depth)
{
	return step(SKY_EPS, depth);
}
#else
float is_sky(float depth)
{
	return step(abs(depth - SKY_DEPTH), SKY_EPS);
}
float is_not_sky(float depth)
{
	return step(SKY_EPS, abs(depth - SKY_DEPTH));
}
#endif

#define USABLE_BIT_1 uint(0x00002000)
#define USABLE_BIT_2 uint(0x00004000)
#define USABLE_BIT_3 uint(0x00008000)
#define USABLE_BIT_4 uint(0x00010000)
#define USABLE_BIT_5 uint(0x00020000)
#define USABLE_BIT_6 uint(0x00040000)
#define USABLE_BIT_7 uint(0x00080000)
#define USABLE_BIT_8 uint(0x00100000)
#define USABLE_BIT_9 uint(0x00200000)
#define USABLE_BIT_10 uint(0x00400000)
#define USABLE_BIT_11 uint(0x00800000) // At least two of those four bit flags must be mutually exclusive (i.e. all 4 bits must not be set together)
#define USABLE_BIT_12 uint(0x01000000) // This is because setting 0x47800000 sets all 5 FP16 exponent bits to 1 which means infinity
#define USABLE_BIT_13 uint(0x02000000) // This will be translated to a +/-MAX_FLOAT in the FP16 render target (0xFBFF/0x7BFF), overwriting the 
#define USABLE_BIT_14 uint(0x04000000) // mantissa bits where other bit flags are stored.
#define USABLE_BIT_15 uint(0x80000000)
#define MUST_BE_SET uint(0x40000000) // This flag *must* be stored in the floating-point representation of the bit flag to store

/*
float2 gbuf_pack_normal( float3 norm )
{
 float2 res;

 res = 0.5 * ( norm.xy + float2( 1, 1 ) ) ;
 res.x *= ( norm.z < 0 ? -1.0 : 1.0 );

 return res;
}

float3 gbuf_unpack_normal( float2 norm )
{
 float3 res;

 res.xy = ( 2.0 * abs( norm ) ) - float2(1,1);

 res.z = ( norm.x < 0 ? -1.0 : 1.0 ) * sqrt( abs( 1 - res.x * res.x - res.y * res.y ) );

 return res;
}
*/

// Holger Gruen AMD - I change normal packing and unpacking to make sure N.z is accessible without ALU cost
// this help the HDAO compute shader to run more efficiently
float2 gbuf_pack_normal( float3 norm )
{
 float2 res;

 res.x = norm.z;
 res.y = 0.5f * ( norm.x + 1.0f ) ;
 res.y *= ( norm.y < 0.0f ? -1.0f : 1.0f );

 return res;
}

float3 gbuf_unpack_normal( float2 norm )
{
 float3 res;

 res.z = norm.x;
 res.x = ( 2.0f * abs( norm.y ) ) - 1.0f;
 res.y = ( norm.y < 0 ? -1.0 : 1.0 ) * sqrt( abs( 1 - res.x * res.x - res.z * res.z ) );

 return res;
}

float gbuf_pack_hemi_mtl( float hemi, float mtl )
{
 uint packed_mtl = uint( ( mtl / 1.333333333 ) * 31.0 );
// uint packed = ( MUST_BE_SET + ( uint( hemi * 255.0 ) << 13 ) + ( ( packed_mtl & uint( 31 ) ) << 21 ) );
 // Clamp hemi max value
 uint packed = ( MUST_BE_SET + ( uint( saturate(hemi) * 255.9 ) << 13 ) + ( ( packed_mtl & uint( 31 ) ) << 21 ) );

 if( ( packed & USABLE_BIT_13 ) == 0 )
 packed |= USABLE_BIT_14;

 if( packed_mtl & uint( 16 ) )
 packed |= USABLE_BIT_15;

 return asfloat( packed );
}

float gbuf_unpack_hemi( float mtl_hemi )
{
// return float( ( asuint( mtl_hemi ) >> 13 ) & uint(255) ) * (1.0/255.0);
 return float( ( asuint( mtl_hemi ) >> 13 ) & uint(255) ) * (1.0/254.8);
}

float gbuf_unpack_mtl( float mtl_hemi )
{
 uint packed = asuint( mtl_hemi );
 uint packed_hemi = ( ( packed >> 21 ) & uint(15) ) + ( ( packed & USABLE_BIT_15 ) == 0 ? 0 : 16 );
 return float( packed_hemi ) * (1.0/31.0) * 1.333333333;
}

// ============================================================
// Infernis Engine PBR G-buffer packing
// ============================================================

static const float IE_PBR_GBUFFER_BASE = 16.0f;
static const float IE_PBR_GBUFFER_END = 32.0f;
static const float IE_PBR_GBUFFER_SCALE = 64.0f;

bool gbuf_is_pbr(float packed)
{
    return
        packed >= IE_PBR_GBUFFER_BASE &&
        packed < IE_PBR_GBUFFER_END;
}

float gbuf_pack_pbr(
    float hemiAO,
    float metallic
)
{
    uint h =
        (uint)(saturate(hemiAO) * 31.0f + 0.5f);

    uint m =
        (uint)(saturate(metallic) * 31.0f + 0.5f);

    uint code =
        ((m & 31u) << 5) |
        (h & 31u);

    return
        IE_PBR_GBUFFER_BASE +
        float(code) *
        (1.0f / IE_PBR_GBUFFER_SCALE);
}

void gbuf_unpack_pbr(
    float packed,
    out float hemiAO,
    out float metallic
)
{
    uint code =
        (uint)(
            (packed - IE_PBR_GBUFFER_BASE) *
            IE_PBR_GBUFFER_SCALE +
            0.5f
            );

    code = min(code, 1023u);

    hemiAO =
        float(code & 31u) *
        (1.0f / 31.0f);

    metallic =
        float((code >> 5) & 31u) *
        (1.0f / 31.0f);
}

#ifndef EXTEND_F_DEFFER
f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col )
#else
f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col, uint imask )
#endif
{
 f_deffer res;

 // Screen Space Shaders: no motion unless the shader writes its own motion vectors after packing
 res.velocity = 0;

#ifndef GBUFFER_OPTIMIZATION

 res.position = pos;
 res.Ne = norm;
 res.C = col;

#else

#ifdef USE_PBR

 res.position = float4(
     gbuf_pack_normal(norm.xyz),
     pos.z,
     pos.w
 );

#else

 res.position = float4(
     gbuf_pack_normal(norm.xyz),
     pos.z,
     gbuf_pack_hemi_mtl(
         norm.w,
         pos.w
     )
 );

#endif

 res.C = col;

#endif

#ifdef EXTEND_F_DEFFER
 res.mask = imask;
#endif

 return res;
}

#ifdef GBUFFER_OPTIMIZATION
gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d, int iSample )
{
 gbuffer_data gbd;

 gbd.P = float3(0,0,0);
 gbd.hemi = 0;
 gbd.mtl = 0;
 gbd.C = 0;
 gbd.N = float3(0,0,0);

#ifndef USE_MSAA
 float4 P = s_position.Sample( smp_nofilter, tc );
#else
 float4 P = s_position.Load( int3( pos2d, 0 ), iSample );
#endif

 // 3d view space pos reconstruction math
 // center of the plane (0,0) or (0.5,0.5) at distance 1 is eyepoint(0,0,0) + lookat (assuming |lookat| ==1
 // left/right = (0,0,1) -/+ tan(fHorzFOV/2) * (1,0,0 ) 
 // top/bottom = (0,0,1) +/- tan(fVertFOV/2) * (0,1,0 )
 // lefttop = ( -tan(fHorzFOV/2), tan(fVertFOV/2), 1 )
 // righttop = ( tan(fHorzFOV/2), tan(fVertFOV/2), 1 )
 // leftbottom = ( -tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
 // rightbottom = ( tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )

 // Screen Space Shaders: the G-buffer was rasterized with the TAA jitter, take it out of the
 // reconstruction to avoid shadow flickering and related issues. pos_decompression_params2.xy is
 // the screen resolution ( the donor uses screen_res, bound to the same values ). The loads keep
 // the raw pixel position.
 float2 pos2d_unjittered = pos2d - ssfx_jitter.xy * ( float2( pos_decompression_params2.x, -pos_decompression_params2.y ) * 0.5f );
 gbd.P = float3( P.z * ( pos2d_unjittered * pos_decompression_params.zw - pos_decompression_params.xy ), P.z );

 gbd.N = gbuf_unpack_normal(P.xy);

 // ------------------------------------------------------------
 // Infernis Engine PBR detection
 // ------------------------------------------------------------

 if (gbuf_is_pbr(P.w))
 {
     gbd.pbr = 1.0f;

     gbuf_unpack_pbr(
         P.w,
         gbd.hemi,
         gbd.metallic
     );

     // Temporary fallback for old X-Ray lighting.
     // GGX will replace this later.
     gbd.mtl = 0.5f;
 }
 else
 {
     gbd.pbr = 0.0f;

     gbd.mtl =
         gbuf_unpack_mtl(P.w);

     gbd.hemi =
         gbuf_unpack_hemi(P.w);

     gbd.metallic = 0.0f;
 }

#ifndef USE_MSAA
 float4 C = s_diffuse.Sample( smp_nofilter, tc );
#else
 float4 C = s_diffuse.Load( int3( pos2d, 0 ), iSample );
#endif

 gbd.C = C.xyz;

 if (gbd.pbr > 0.5f)
 {
     gbd.roughness =
         saturate(C.w);

     // Temporary bridge for old lighting.
     gbd.gloss =
         1.0f - gbd.roughness;
 }
 else
 {
     gbd.gloss =
         C.w;

     gbd.roughness =
         1.0f - gbd.gloss;
 }

 return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d )
{
 return gbuffer_load_data( tc, pos2d, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d )
{
 float2 delta = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

 return gbuffer_load_data( OffsetTC, pos2d + delta, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d, uint iSample )
{
 float2 delta = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

 return gbuffer_load_data( OffsetTC, pos2d + delta, iSample );
}

#else // GBUFFER_OPTIMIZATION

gbuffer_data gbuffer_load_data(
    float2 tc : TEXCOORD,
    uint iSample
)
{
    gbuffer_data gbd;

#ifndef USE_MSAA

    float4 P =
        s_position.Sample(
            smp_nofilter,
            tc
        );

    float4 N =
        s_normal.Sample(
            smp_nofilter,
            tc
        );

    float4 C =
        s_diffuse.Sample(
            smp_nofilter,
            tc
        );

#else

    int3 pixelPos =
        int3(
            tc * pos_decompression_params2.xy,
            0
        );

    float4 P =
        s_position.Load(
            pixelPos,
            iSample
        );

    float4 N =
        s_normal.Load(
            pixelPos,
            iSample
        );

    float4 C =
        s_diffuse.Load(
            pixelPos,
            iSample
        );

#endif

    gbd.P = P.xyz;
    gbd.N = N.xyz;

    if (gbuf_is_pbr(P.w))
    {
        gbd.pbr = 1.0f;

        gbuf_unpack_pbr(
            P.w,
            gbd.hemi,
            gbd.metallic
        );

        // Temporary legacy-lighting fallback.
        gbd.mtl = 0.5f;
    }
    else
    {
        gbd.pbr = 0.0f;

        gbd.mtl = P.w;
        gbd.hemi = N.w;

        gbd.metallic = 0.0f;
    }

    gbd.C = C.xyz;

    if (gbd.pbr > 0.5f)
    {
        gbd.roughness =
            saturate(C.w);

        gbd.gloss =
            1.0f - gbd.roughness;
    }
    else
    {
        gbd.gloss =
            C.w;

        gbd.roughness =
            1.0f - gbd.gloss;
    }

    return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD )
{
 return gbuffer_load_data( tc, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, uint iSample )
{
 return gbuffer_load_data( OffsetTC, iSample );
}

#endif // GBUFFER_OPTIMIZATION

//////////////////////////////////////////////////////////////////////////
// Aplha to coverage code
#if ( defined( MSAA_ALPHATEST_DX10_1_ATOC ) || defined( MSAA_ALPHATEST_DX10_1 ) )

#if MSAA_SAMPLES == 2
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
 uint mask;
 uint pos = uint(pos2d.x) | uint( pos2d.y);
 if( alpha < 0.3333 )
 mask = 0;
 else if( alpha < 0.6666 )
 mask = 1 << ( pos & 1 );
 else 
 mask = 3;

 return mask;
}
#endif

#if MSAA_SAMPLES == 4
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
 uint mask;

 float off = float( ( uint(pos2d.x) | uint( pos2d.y) ) & 3 );
 alpha = saturate( alpha - off * ( ( 0.2 / 4.0 ) / 3.0 ) );
 if( alpha < 0.40 )
 {
 if( alpha < 0.20 )
 mask = 0; 
 else if( alpha < 0.40 ) // only one bit set
 mask = 1;
 }
 else
 {
 if( alpha < 0.60 ) // 2 bits set => 1100 0110 0011 1001 1010 0101
 {
 mask = 3;
 }
 else if( alpha < 0.8 ) // 3 bits set => 1110 0111 1011 1101 
 mask = 7;
 else
 mask = 0xf;
 }

 return mask;
}
#endif

#if MSAA_SAMPLES == 8
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
 uint mask;

 float off = float( ( uint(pos2d.x) | uint( pos2d.y) ) & 3 );
 alpha = saturate( alpha - off * ( ( 0.1111 / 8.0 ) / 3.0 ) );
 if( alpha < 0.4444 )
 {
 if( alpha < 0.2222 )
 {
 if( alpha < 0.1111 )
 mask = 0; 
 else // only one bit set 0.2222
 mask = 1;
 }
 else 
 {
 if( alpha < 0.3333 ) // 2 bits set0=> 10000001 + 11000000 .. 00000011 : 8 // 0.2222
 // set1=> 10100000 .. 00000101 + 10000010 + 01000001 : 8
 // set2=> 10010000 .. 00001001 + 10000100 + 01000010 + 00100001 : 8
 // set3=> 10001000 .. 00010001 + 10001000 + 01000100 + 00100010 + 00010001 : 8
 { 
 mask = 3;
 }
 else // 3 bits set0 => 11100000 .. 00000111 + 10000011 + 11000001 : 8 ? 0.4444 // 0.3333
 // set1 => 10110000 .. 00001011 + 10000101 + 11000010 + 01100001: 8
 // set2 => 11010000 .. 00001101 + 10000110 + 01000011 + 10100001: 8
 // set3 => 10011000 .. 00010011 + 10001001 + 11000100 + 01100010 + 00110001 : 8
 // set4 => 11001000 .. 00011001 + 10001100 + 01000110 + 00100011 + 10010001 : 8
 {
 mask = 0x7;
 }
 }
 }
 else
 {
 if( alpha < 0.6666 )
 {
 if( alpha < 0.5555 ) // 4 bits set0 => 11110000 .. 00001111 + 10000111 + 11000011 + 11100001 : 8 // 0.5555
 // set1 => 11011000 .. 00011011 + 10001101 + 11000110 + 01100011 + 10110001 : 8
 // set2 => 11001100 .. 00110011 + 10011001 : 4 make 8
 // set3 => 11000110 + 01100011 + 10110001 + 11011000 + 01101100 + 00110110 + 00011011 + 10001101 : 8
 // set4 => 10111000 .. 00010111 + 10001011 + 11000101 + 11100010 + 01110001 : 8
 // set5 => 10011100 .. 00100111 + 10010011 + 11001001 + 11100100 + 01110010 + 00111001 : 8
 // set6 => 10101010 .. 01010101 : 2 make 8
 // set7 => 10110100 + 01011010 + 00101101 + 10010110 + 01001011 + 10100101 + 11010010 + 01101001 : 8
 // set8 => 10011010 + 01001101 + 10100110 + 01010011 + 10101001 + 11010100 + 01101010 + 00110101 : 8
 {
 mask = 0xf;
 }
 else // 5 bits set0 => 11111000 01111100 00111110 00011111 10001111 11000111 11100011 11110001 : 8 // 0.6666
 // set1 => 10111100 : 8
 // set2 => 10011110 : 8
 // set3 => 11011100 : 8
 // set4 => 11001110 : 8
 // set5 => 11011010 : 8
 // set6 => 10110110 : 8
 {
 mask = 0x1F;
 }
 }
 else
 {
 if( alpha < 0.7777 ) // 6 bits set0 => 11111100 01111110 00111111 10011111 11001111 11100111 11110011 11111001 : 8
 // set1 => 10111110 : 8
 // set2 => 11011110 : 8
 {
 mask = 0x3F;
 }
 else if( alpha < 0.8888 ) // 7 bits set0 => 11111110 :8
 {
 mask = 0x7F;
 }
 else // all 8 bits set
 mask = 0xFF;
 }
 }

 return mask;
}
#endif
#endif



#endif // common_functions_h_included
#else
#ifndef common_functions_h_included
#define common_functions_h_included

// contrast function
float Contrast(float Input, float ContrastPower)
{
 //piecewise contrast function
 bool IsAboveHalf = Input > 0.5 ;
 float ToRaise = saturate(2*(IsAboveHalf ? 1-Input : Input));
 float Output = 0.5*pow(ToRaise, ContrastPower); 
 Output = IsAboveHalf ? 1-Output : Output;
 return Output;
}

void tonemap( out float4 low, out float4 high, float3 rgb, float scale)
{
 rgb = rgb*scale;

 const float fWhiteIntensity = 1.7;

 const float fWhiteIntensitySQR = fWhiteIntensity*fWhiteIntensity;

// low = (rgb/(rgb + 1)).xyzz;
 low = ( (rgb*(1+rgb/fWhiteIntensitySQR)) / (rgb+1) ).xyzz;

 high = rgb.xyzz/def_hdr; // 8x dynamic range

/*
 rgb = rgb*scale;

 low = rgb.xyzz;
 high = low/def_hdr; // 8x dynamic range
*/
}

float4 combine_bloom( float3 low, float4 high) 
{
 return float4( low + high*high.a, 1.h );
}

float calc_fogging( float4 w_pos ) 
{
 return dot(w_pos,fog_plane); 
}

float2 unpack_tc_base( float2 tc, float du, float dv )
{
 return (tc.xy + float2 (du,dv))*(32.f/32768.f); //!Increase from 32bit to 64bit floating point
}

float3 calc_sun_r1( float3 norm_w ) 
{
 return L_sun_color*saturate(dot((norm_w),-L_sun_dir_w)); 
}

float3 calc_model_hemi_r1( float3 norm_w ) 
{
 return max(0,norm_w.y)*L_hemi_color;
}

float3 calc_model_lq_lighting( float3 norm_w ) 
{
 return L_material.x*calc_model_hemi_r1(norm_w) + L_ambient + L_material.y*calc_sun_r1(norm_w);
}

float3 unpack_normal( float3 v ) { return 2*v-1; }
float3 unpack_bx2( float3 v ) { return 2*v-1; }
float3 unpack_bx4( float3 v ) { return 4*v-2; } //!reduce the amount of stretching from 4*v-2 and increase precision
float2 unpack_tc_lmap( float2 tc ) { return tc*(1.f/32768.f); } // [-1 .. +1 ] 
float4 unpack_color( float4 c ) { return c.bgra; }
float4 unpack_D3DCOLOR( float4 c ) { return c.bgra; }
float3 unpack_D3DCOLOR( float3 c ) { return c.bgr; }

float3 p_hemi( float2 tc )
{
// float3 t_lmh = tex2D (s_hemi, tc);
// float3 t_lmh = s_hemi.Sample( smp_rtlinear, tc);
// return dot(t_lmh,1.h/4.h);
 float4 t_lmh = s_hemi.Sample( smp_rtlinear, tc);
 return t_lmh.a;
}

float get_hemi( float4 lmh)
{
 return lmh.a;
}

float get_sun( float4 lmh)
{
 return lmh.g;
}

float3 v_hemi(float3 n)
{
 return L_hemi_color*(.5f + .5f*n.y); 
}

float3 v_sun(float3 n) 
{
 return L_sun_color*dot(n,-L_sun_dir_w); 
}

float3 calc_reflection( float3 pos_w, float3 norm_w )
{
 return reflect(normalize(pos_w-eye_position), norm_w);
}

#define USABLE_BIT_1 uint(0x00002000)
#define USABLE_BIT_2 uint(0x00004000)
#define USABLE_BIT_3 uint(0x00008000)
#define USABLE_BIT_4 uint(0x00010000)
#define USABLE_BIT_5 uint(0x00020000)
#define USABLE_BIT_6 uint(0x00040000)
#define USABLE_BIT_7 uint(0x00080000)
#define USABLE_BIT_8 uint(0x00100000)
#define USABLE_BIT_9 uint(0x00200000)
#define USABLE_BIT_10 uint(0x00400000)
#define USABLE_BIT_11 uint(0x00800000) // At least two of those four bit flags must be mutually exclusive (i.e. all 4 bits must not be set together)
#define USABLE_BIT_12 uint(0x01000000) // This is because setting 0x47800000 sets all 5 FP16 exponent bits to 1 which means infinity
#define USABLE_BIT_13 uint(0x02000000) // This will be translated to a +/-MAX_FLOAT in the FP16 render target (0xFBFF/0x7BFF), overwriting the 
#define USABLE_BIT_14 uint(0x04000000) // mantissa bits where other bit flags are stored.
#define USABLE_BIT_15 uint(0x80000000)
#define MUST_BE_SET uint(0x40000000) // This flag *must* be stored in the floating-point representation of the bit flag to store

/*
float2 gbuf_pack_normal( float3 norm )
{
 float2 res;

 res = 0.5 * ( norm.xy + float2( 1, 1 ) ) ;
 res.x *= ( norm.z < 0 ? -1.0 : 1.0 );

 return res;
}

float3 gbuf_unpack_normal( float2 norm )
{
 float3 res;

 res.xy = ( 2.0 * abs( norm ) ) - float2(1,1);

 res.z = ( norm.x < 0 ? -1.0 : 1.0 ) * sqrt( abs( 1 - res.x * res.x - res.y * res.y ) );

 return res;
}
*/

// Holger Gruen AMD - I change normal packing and unpacking to make sure N.z is accessible without ALU cost
// this help the HDAO compute shader to run more efficiently
float2 gbuf_pack_normal( float3 norm )
{
 float2 res;

 res.x = norm.z;
 res.y = 0.5f * ( norm.x + 1.0f ) ;
 res.y *= ( norm.y < 0.0f ? -1.0f : 1.0f );

 return res;
}

float3 gbuf_unpack_normal( float2 norm )
{
 float3 res;

 res.z = norm.x;
 res.x = ( 2.0f * abs( norm.y ) ) - 1.0f;
 res.y = ( norm.y < 0 ? -1.0 : 1.0 ) * sqrt( abs( 1 - res.x * res.x - res.z * res.z ) );

 return res;
}

float gbuf_pack_hemi_mtl( float hemi, float mtl )
{
 uint packed_mtl = uint( ( mtl / 1.333333333 ) * 31.0 );
// uint packed = ( MUST_BE_SET + ( uint( hemi * 255.0 ) << 13 ) + ( ( packed_mtl & uint( 31 ) ) << 21 ) );
 // Clamp hemi max value
 uint packed = ( MUST_BE_SET + ( uint( saturate(hemi) * 255.9 ) << 13 ) + ( ( packed_mtl & uint( 31 ) ) << 21 ) );

 if( ( packed & USABLE_BIT_13 ) == 0 )
 packed |= USABLE_BIT_14;

 if( packed_mtl & uint( 16 ) )
 packed |= USABLE_BIT_15;

 return asfloat( packed );
}

float gbuf_unpack_hemi( float mtl_hemi )
{
// return float( ( asuint( mtl_hemi ) >> 13 ) & uint(255) ) * (1.0/255.0);
 return float( ( asuint( mtl_hemi ) >> 13 ) & uint(255) ) * (1.0/254.8);
}

float gbuf_unpack_mtl( float mtl_hemi )
{
 uint packed = asuint( mtl_hemi );
 uint packed_hemi = ( ( packed >> 21 ) & uint(15) ) + ( ( packed & USABLE_BIT_15 ) == 0 ? 0 : 16 );
 return float( packed_hemi ) * (1.0/31.0) * 1.333333333;
}

// ============================================================
// Infernis Engine PBR G-buffer packing
// ============================================================

static const float IE_PBR_GBUFFER_BASE = 16.0f;
static const float IE_PBR_GBUFFER_END = 32.0f;
static const float IE_PBR_GBUFFER_SCALE = 64.0f;

bool gbuf_is_pbr(float packed)
{
    return
        packed >= IE_PBR_GBUFFER_BASE &&
        packed < IE_PBR_GBUFFER_END;
}

float gbuf_pack_pbr(
    float hemiAO,
    float metallic
)
{
    uint h =
        (uint)(saturate(hemiAO) * 31.0f + 0.5f);

    uint m =
        (uint)(saturate(metallic) * 31.0f + 0.5f);

    uint code =
        ((m & 31u) << 5) |
        (h & 31u);

    return
        IE_PBR_GBUFFER_BASE +
        float(code) *
        (1.0f / IE_PBR_GBUFFER_SCALE);
}

void gbuf_unpack_pbr(
    float packed,
    out float hemiAO,
    out float metallic
)
{
    uint code =
        (uint)(
            (packed - IE_PBR_GBUFFER_BASE) *
            IE_PBR_GBUFFER_SCALE +
            0.5f
            );

    code = min(code, 1023u);

    hemiAO =
        float(code & 31u) *
        (1.0f / 31.0f);

    metallic =
        float((code >> 5) & 31u) *
        (1.0f / 31.0f);
}

#ifndef EXTEND_F_DEFFER
f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col )
#else
f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col, uint imask )
#endif
{
 f_deffer res;

#ifndef GBUFFER_OPTIMIZATION

 res.position = pos;
 res.Ne = norm;
 res.C = col;

#else

#ifdef USE_PBR

 res.position = float4(
     gbuf_pack_normal(norm.xyz),
     pos.z,
     pos.w
 );

#else

 res.position = float4(
     gbuf_pack_normal(norm.xyz),
     pos.z,
     gbuf_pack_hemi_mtl(
         norm.w,
         pos.w
     )
 );

#endif

 res.C = col;

#endif

#ifdef EXTEND_F_DEFFER
 res.mask = imask;
#endif

 return res;
}

#ifdef GBUFFER_OPTIMIZATION
gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d, int iSample )
{
 gbuffer_data gbd;

 gbd.P = float3(0,0,0);
 gbd.hemi = 0;
 gbd.mtl = 0;
 gbd.C = 0;
 gbd.N = float3(0,0,0);

#ifndef USE_MSAA
 float4 P = s_position.Sample( smp_nofilter, tc );
#else
 float4 P = s_position.Load( int3( pos2d, 0 ), iSample );
#endif

 // 3d view space pos reconstruction math
 // center of the plane (0,0) or (0.5,0.5) at distance 1 is eyepoint(0,0,0) + lookat (assuming |lookat| ==1
 // left/right = (0,0,1) -/+ tan(fHorzFOV/2) * (1,0,0 ) 
 // top/bottom = (0,0,1) +/- tan(fVertFOV/2) * (0,1,0 )
 // lefttop = ( -tan(fHorzFOV/2), tan(fVertFOV/2), 1 )
 // righttop = ( tan(fHorzFOV/2), tan(fVertFOV/2), 1 )
 // leftbottom = ( -tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
 // rightbottom = ( tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
 gbd.P = float3( P.z * ( pos2d * pos_decompression_params.zw - pos_decompression_params.xy ), P.z );

 gbd.N = gbuf_unpack_normal(P.xy);

 // ------------------------------------------------------------
 // Infernis Engine PBR detection
 // ------------------------------------------------------------

 if (gbuf_is_pbr(P.w))
 {
     gbd.pbr = 1.0f;

     gbuf_unpack_pbr(
         P.w,
         gbd.hemi,
         gbd.metallic
     );

     // Temporary fallback for old X-Ray lighting.
     // GGX will replace this later.
     gbd.mtl = 0.5f;
 }
 else
 {
     gbd.pbr = 0.0f;

     gbd.mtl =
         gbuf_unpack_mtl(P.w);

     gbd.hemi =
         gbuf_unpack_hemi(P.w);

     gbd.metallic = 0.0f;
 }

#ifndef USE_MSAA
 float4 C = s_diffuse.Sample( smp_nofilter, tc );
#else
 float4 C = s_diffuse.Load( int3( pos2d, 0 ), iSample );
#endif

 gbd.C = C.xyz;

 if (gbd.pbr > 0.5f)
 {
     gbd.roughness =
         saturate(C.w);

     // Temporary bridge for old lighting.
     gbd.gloss =
         1.0f - gbd.roughness;
 }
 else
 {
     gbd.gloss =
         C.w;

     gbd.roughness =
         1.0f - gbd.gloss;
 }

 return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d )
{
 return gbuffer_load_data( tc, pos2d, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d )
{
 float2 delta = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

 return gbuffer_load_data( OffsetTC, pos2d + delta, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d, uint iSample )
{
 float2 delta = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

 return gbuffer_load_data( OffsetTC, pos2d + delta, iSample );
}

#else // GBUFFER_OPTIMIZATION

gbuffer_data gbuffer_load_data(
    float2 tc : TEXCOORD,
    uint iSample
)
{
    gbuffer_data gbd;

#ifndef USE_MSAA

    float4 P =
        s_position.Sample(
            smp_nofilter,
            tc
        );

    float4 N =
        s_normal.Sample(
            smp_nofilter,
            tc
        );

    float4 C =
        s_diffuse.Sample(
            smp_nofilter,
            tc
        );

#else

    int3 pixelPos =
        int3(
            tc * pos_decompression_params2.xy,
            0
        );

    float4 P =
        s_position.Load(
            pixelPos,
            iSample
        );

    float4 N =
        s_normal.Load(
            pixelPos,
            iSample
        );

    float4 C =
        s_diffuse.Load(
            pixelPos,
            iSample
        );

#endif

    gbd.P = P.xyz;
    gbd.N = N.xyz;

    if (gbuf_is_pbr(P.w))
    {
        gbd.pbr = 1.0f;

        gbuf_unpack_pbr(
            P.w,
            gbd.hemi,
            gbd.metallic
        );

        // Temporary legacy-lighting fallback.
        gbd.mtl = 0.5f;
    }
    else
    {
        gbd.pbr = 0.0f;

        gbd.mtl = P.w;
        gbd.hemi = N.w;

        gbd.metallic = 0.0f;
    }

    gbd.C = C.xyz;

    if (gbd.pbr > 0.5f)
    {
        gbd.roughness =
            saturate(C.w);

        gbd.gloss =
            1.0f - gbd.roughness;
    }
    else
    {
        gbd.gloss =
            C.w;

        gbd.roughness =
            1.0f - gbd.gloss;
    }

    return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD )
{
 return gbuffer_load_data( tc, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, uint iSample )
{
 return gbuffer_load_data( OffsetTC, iSample );
}

#endif // GBUFFER_OPTIMIZATION

//////////////////////////////////////////////////////////////////////////
// Aplha to coverage code
#if ( defined( MSAA_ALPHATEST_DX10_1_ATOC ) || defined( MSAA_ALPHATEST_DX10_1 ) )

#if MSAA_SAMPLES == 2
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
 uint mask;
 uint pos = uint(pos2d.x) | uint( pos2d.y);
 if( alpha < 0.3333 )
 mask = 0;
 else if( alpha < 0.6666 )
 mask = 1 << ( pos & 1 );
 else 
 mask = 3;

 return mask;
}
#endif

#if MSAA_SAMPLES == 4
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
 uint mask;

 float off = float( ( uint(pos2d.x) | uint( pos2d.y) ) & 3 );
 alpha = saturate( alpha - off * ( ( 0.2 / 4.0 ) / 3.0 ) );
 if( alpha < 0.40 )
 {
 if( alpha < 0.20 )
 mask = 0; 
 else if( alpha < 0.40 ) // only one bit set
 mask = 1;
 }
 else
 {
 if( alpha < 0.60 ) // 2 bits set => 1100 0110 0011 1001 1010 0101
 {
 mask = 3;
 }
 else if( alpha < 0.8 ) // 3 bits set => 1110 0111 1011 1101 
 mask = 7;
 else
 mask = 0xf;
 }

 return mask;
}
#endif

#if MSAA_SAMPLES == 8
uint alpha_to_coverage ( float alpha, float2 pos2d )
{
 uint mask;

 float off = float( ( uint(pos2d.x) | uint( pos2d.y) ) & 3 );
 alpha = saturate( alpha - off * ( ( 0.1111 / 8.0 ) / 3.0 ) );
 if( alpha < 0.4444 )
 {
 if( alpha < 0.2222 )
 {
 if( alpha < 0.1111 )
 mask = 0; 
 else // only one bit set 0.2222
 mask = 1;
 }
 else 
 {
 if( alpha < 0.3333 ) // 2 bits set0=> 10000001 + 11000000 .. 00000011 : 8 // 0.2222
 // set1=> 10100000 .. 00000101 + 10000010 + 01000001 : 8
 // set2=> 10010000 .. 00001001 + 10000100 + 01000010 + 00100001 : 8
 // set3=> 10001000 .. 00010001 + 10001000 + 01000100 + 00100010 + 00010001 : 8
 { 
 mask = 3;
 }
 else // 3 bits set0 => 11100000 .. 00000111 + 10000011 + 11000001 : 8 ? 0.4444 // 0.3333
 // set1 => 10110000 .. 00001011 + 10000101 + 11000010 + 01100001: 8
 // set2 => 11010000 .. 00001101 + 10000110 + 01000011 + 10100001: 8
 // set3 => 10011000 .. 00010011 + 10001001 + 11000100 + 01100010 + 00110001 : 8
 // set4 => 11001000 .. 00011001 + 10001100 + 01000110 + 00100011 + 10010001 : 8
 {
 mask = 0x7;
 }
 }
 }
 else
 {
 if( alpha < 0.6666 )
 {
 if( alpha < 0.5555 ) // 4 bits set0 => 11110000 .. 00001111 + 10000111 + 11000011 + 11100001 : 8 // 0.5555
 // set1 => 11011000 .. 00011011 + 10001101 + 11000110 + 01100011 + 10110001 : 8
 // set2 => 11001100 .. 00110011 + 10011001 : 4 make 8
 // set3 => 11000110 + 01100011 + 10110001 + 11011000 + 01101100 + 00110110 + 00011011 + 10001101 : 8
 // set4 => 10111000 .. 00010111 + 10001011 + 11000101 + 11100010 + 01110001 : 8
 // set5 => 10011100 .. 00100111 + 10010011 + 11001001 + 11100100 + 01110010 + 00111001 : 8
 // set6 => 10101010 .. 01010101 : 2 make 8
 // set7 => 10110100 + 01011010 + 00101101 + 10010110 + 01001011 + 10100101 + 11010010 + 01101001 : 8
 // set8 => 10011010 + 01001101 + 10100110 + 01010011 + 10101001 + 11010100 + 01101010 + 00110101 : 8
 {
 mask = 0xf;
 }
 else // 5 bits set0 => 11111000 01111100 00111110 00011111 10001111 11000111 11100011 11110001 : 8 // 0.6666
 // set1 => 10111100 : 8
 // set2 => 10011110 : 8
 // set3 => 11011100 : 8
 // set4 => 11001110 : 8
 // set5 => 11011010 : 8
 // set6 => 10110110 : 8
 {
 mask = 0x1F;
 }
 }
 else
 {
 if( alpha < 0.7777 ) // 6 bits set0 => 11111100 01111110 00111111 10011111 11001111 11100111 11110011 11111001 : 8
 // set1 => 10111110 : 8
 // set2 => 11011110 : 8
 {
 mask = 0x3F;
 }
 else if( alpha < 0.8888 ) // 7 bits set0 => 11111110 :8
 {
 mask = 0x7F;
 }
 else // all 8 bits set
 mask = 0xFF;
 }
 }

 return mask;
}
#endif
#endif



#endif // common_functions_h_included
#endif
