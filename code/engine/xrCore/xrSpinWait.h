// Ported by Ivan Danko, 2026-12-05, from Monolith MT (author themrdemonized): FPS plan step 4b - the
// donor's xrSpinWait ( its xrCore\xrSyncronize.h ): a short wait for another thread - 16 processor
// pauses, then on every next call the thread gives its time slice away ( std::this_thread::yield ).
// Header only, so it carries no XRCORE_API.
// Перенесення з Monolith MT (автор themrdemonized) - Ivan Danko, 2026-12-05: крок 4б плану FPS -
// xrSpinWait донора: коротке очікування на інший потік - 16 пауз процесора, потім на кожному
// наступному виклику потік віддає свій квант часу ( std::this_thread::yield ). Лише заголовок, тому
// без XRCORE_API.
#pragma once

#include <intrin.h>
#include <thread>

class xrSpinWait {
    u32 spin_count;
    u32 current_count = 0;

public:
    xrSpinWait(u32 spin_count = 16) : spin_count(spin_count) {}
    ICF void operator()() {
        // Phase 1: Spin briefly (fast reaction if it finishes instantly)
        if (current_count < spin_count) {
            _mm_pause();
            current_count++;
        }
        // Phase 2: Yield CPU (don't burn 100% CPU waiting for a heavy update)
        else
            std::this_thread::yield();
    }

    ICF void reset() { current_count = 0; }
};
