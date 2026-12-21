#include "stdafx.h"

#ifdef DEBUG
ECORE_API BOOL bDebug = FALSE;

#endif

// Video
//. u32			psCurrentMode		= 1024;
u32 psCurrentVidMode[2] = { 1024, 768 };
u32 psCurrentBPP = 32;
// ODE collision spaces are not safe to mutate from the main/render thread while
// the physics worker is traversing them. Keep physics on the main frame sequence;
// sound and networking can still use the secondary thread.
// Edited by Ivan Danko, 2026-11-17: FPS plan step 2b - mtParticles is on by default ( "mt_particles" ); edited
// by Ivan Danko, 2026-12-05: FPS plan step 4e - it switches the DX11 render's particle worker now
// ( xrEngine\xr_ioc_cmd.cpp ).
// Змінено (Ivan Danko, 2026-11-17): крок 2б плану FPS - mtParticles увімкнено за замовчуванням ( "mt_particles" );
// змінено (Ivan Danko, 2026-12-05): крок 4ґ плану FPS - тепер він вмикає потік частинок рендера DX11
// ( xrEngine\xr_ioc_cmd.cpp ).
Flags32 psDeviceFlags = { rsFullscreen | rsDetails | mtSound | mtNetwork |
                          rsDrawStatic | rsDrawDynamic | rsRefresh60hz | mtParticles };

// textures
int psTextureLOD = 1;
