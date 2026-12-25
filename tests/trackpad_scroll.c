#include "NativeRDP_scroll_curve.h"
#include <assert.h>
#include <stdio.h>

static double run_gesture(NativeRDPScrollCurve *state, double start, double rate, int hz)
{
    double gain = 1.0;
    for (int i = 0; i < hz / 2; ++i) {
        gain = NativeRDP_ScrollCurveUpdate(state, start + (double)i / hz,
                                          0.0, rate / hz, i == 0, false, false);
    }
    return gain;
}

int main(void)
{
    NativeRDPScrollCurve state = { 0 };
    assert(NativeRDP_ScrollGain(0) == 1.0);
    assert(NativeRDP_ScrollGain(150) == 1.0);
    assert(fabs(NativeRDP_ScrollGain(1200) - 1.45) < 1e-9);
    assert(fabs(NativeRDP_ScrollGain(10000) - 1.45) < 1e-9);
    double gentle = run_gesture(&state, 1.0, 100.0, 60);
    assert(gentle == 1.0);
    double faster = run_gesture(&state, 2.0, 700.0, 60);
    assert(faster > gentle && faster < 1.45);
    double fast = run_gesture(&state, 3.0, 1400.0, 60);
    assert(fabs(fast - 1.45) < 1e-9);
    double end = state.timestamp + 1.0 / 60.0;
    assert(NativeRDP_ScrollCurveUpdate(&state, end, 0, 0, false, false, false) == 1.0);
    for (int i = 0; i < 30; ++i) {
        double delta = 10.0 * pow(0.93, i);
        double gain = NativeRDP_ScrollCurveUpdate(&state, end+(i+1)/60.0, 0, delta, false, true, false);
        assert(fabs(gain-fast) < 1e-9);
    }
    assert(NativeRDP_ScrollCurveUpdate(&state, state.timestamp+0.01, 0, -1, true, false, false) == 1.0);
    assert(NativeRDP_ScrollCurveUpdate(&state, state.timestamp+0.01, 0, 0, false, false, true) == 1.0);
    assert(!state.active);
    double sixty = run_gesture(&state, 5.0, 700.0, 60);
    double one_twenty = run_gesture(&state, 6.0, 700.0, 120);
    assert(fabs(sixty - one_twenty) < 0.002);
    assert(NativeRDP_ScrollCurveUpdate(&state, 8.0, 0, 1, false, false, false) == 1.0);
    printf("Adaptive scroll: slow %.3f, medium %.3f, fast %.3f; native momentum, reversal, cancel, idle and event rate checks passed\n", gentle, faster, fast);
    return 0;
}
