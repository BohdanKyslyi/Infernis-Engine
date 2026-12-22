#include "stdafx.h"
#pragma hdrstop

#include "particle_effect.h"

// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
// donor's lock around the removal of a particle ( particle_effect.h ).
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
// замок донора навколо видалення частинки ( particle_effect.h ).
std::recursive_mutex PAPI::ParticleEffect::mParticleRemoveCS;
