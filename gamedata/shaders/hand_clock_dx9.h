// RG-01. One pair of mask samples for the whole display (DX9 / SM 2.0).
// Glyphs are delta-coded so a single dot product selects a digit on ps_2_0.
// bus_rege_watch_led = RGB when lit (zero if invalid), normalized HP.
uniform float4 bus_rege_watch_time;
uniform float4 bus_rege_watch_life;
uniform float4 bus_rege_watch_led;
sampler2D s_base;
#define RG_MAD(a,b,c) ((a)*(b)+(c))

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    float right = step(0.5,uv.x);
#ifdef HAND_CLOCK_EXO
    float3 panel = tex2D(s_base, uv * float2(1.0,0.625)).rgb;
    float2 clock = RG_MAD(uv, float2(5.688889,2.406015),float2(-0.644444,-0.650376));
    clock.x += right * -2.4;
    float2 life = RG_MAD(uv, float2(16.25397,5.81818),float2(-3.0,-4.36364));
    float low = step(0.71875,uv.y);
    float mask = panel.r + panel.g + panel.b * RG_MAD(0.84,step(uv.x * 2.235808 - 1.021834,bus_rege_watch_led.w),0.14);
#else
    float3 panel = tex2D(s_base, uv * float2(0.5,1.0)).rgb;
    float2 clock = RG_MAD(uv, float2(6.410256,4.115226),float2(-0.935897,-1.144033));
    clock.x += right * -2.538462;
    float2 life = RG_MAD(uv, float2(10.41667,7.24638),float2(-2.958333,-4.173913));
    float low = step(0.55,uv.y);
    float mask = panel.r + panel.g * RG_MAD(0.84,step(uv.x * 1.79649 - 0.392982,bus_rege_watch_led.w),0.14);
#endif
    float2 cell = lerp(clock,life,low);
    float4 digits = lerp(bus_rege_watch_time,bus_rege_watch_life,low);
    float x = lerp(clock.x+2.0*right,life.x,low);
    float id = dot(digits,step(float4(0.0,1.0,2.0,3.0),x));
#ifdef HAND_CLOCK_EXO
    float row = floor(id * 0.125);
    float2 st = RG_MAD(frac(cell) + float2(id-8.0*row,row), float2(0.125,0.1875),float2(0.0,0.625));
#else
    float row = floor(id * 0.25);
    float2 st = RG_MAD(frac(cell) + float2(id-4.0*row,row),float2(0.125,0.25),float2(0.5,0.0));
#endif
    float ink = tex2D(s_base,st).r;
    float2 limit = float2(2.0 + low*2.0,1.0);
    float4 visible = step(0.0,float4(cell,limit-cell));
    mask += ink * step(3.5,dot(visible,1.0));
    return float4(RG_MAD(bus_rege_watch_led.rgb,mask,float3(0.022,0.046,0.041)),1.0);
}
