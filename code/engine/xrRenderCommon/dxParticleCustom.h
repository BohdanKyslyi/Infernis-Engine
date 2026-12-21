//---------------------------------------------------------------------------
#ifndef ParticleCustomH
#define ParticleCustomH

#include "xrRender/ParticleCustom.h"
#include "FBasicVisual.h"
//---------------------------------------------------------------------------
class dxParticleCustom : public dxRender_Visual, public IParticleCustom {
public:
    // geometry-format
    ref_geom geom;
#if RENDER == R_R4
    // Written by Ivan Danko, 2026-11-18: FPS plan step 2b part B - where this effect's vertices lie in the
    // DX11 render's particle vertex buffer ( ParticleEffect.cpp, r4_ps_geom_* ): it is filled once a
    // frame for all the effects at once on all cores, the 3D scope's lens and the main view draw from it.
    // ps_geom_stamp - the buffer's stamp at the fill, 0 = not filled ( every update and move clear it );
    // ps_geom_offset / ps_geom_count - the first vertex and the number of vertices; ps_geom_queued - the
    // frame in which the effect waits in the fill queue.
    // Створено (Ivan Danko, 2026-11-18): крок 2б плану FPS, частина B - де лежать вершини цього ефекту
    // в буфері вершин частинок рендера DX11 ( ParticleEffect.cpp, r4_ps_geom_* ): він заповнюється раз
    // на кадр для всіх ефектів разом на всіх ядрах, лінза 3D-прицілу й основний вид малюють з нього.
    // ps_geom_stamp - позначка буфера під час заповнення, 0 = не заповнено ( кожне оновлення й
    // переміщення скидають її ); ps_geom_offset / ps_geom_count - перша вершина й кількість вершин;
    // ps_geom_queued - кадр, у якому ефект чекає в черзі на заповнення.
    // Edited by Ivan Danko, 2026-12-10: back ( step 4f took part B out on 2026-12-05 ).
    // Змінено (Ivan Danko, 2026-12-10): повернуто ( крок 4д прибрав частину B 2026-12-05 ).
    u32 ps_geom_stamp = 0;
    u32 ps_geom_offset = 0;
    u32 ps_geom_count = 0;
    u32 ps_geom_queued = 0;
#endif

public:
    virtual ~dxParticleCustom() { ; }

    virtual IParticleCustom* dcast_ParticleCustom() { return this; }
};

//---------------------------------------------------------------------------
#endif // ParticleCustomH
