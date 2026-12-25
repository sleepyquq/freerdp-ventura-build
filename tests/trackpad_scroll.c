/* The filter between AppKit's precise scroll events and SDL's wheel events. */
#include "NativeRDP_scroll.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition)                                               \
	do                                                                 \
	{                                                                  \
		if (!(condition))                                              \
		{                                                              \
			printf("FAIL: line %d: %s\n", __LINE__, #condition);       \
			exit(1);                                                   \
		}                                                              \
	} while (0)

static NativeRDPScroll state;
static double now = 100.0;
static double sumX;
static double sumY;

static void event(double dt, bool began, bool momentum, bool modifier, double dx, double dy)
{
	now += dt;
	NativeRDP_FilterScroll(&state, now, began, momentum, modifier, &dx, &dy);
	sumX += dx;
	sumY += dy;
}

/* half a second at a constant speed in points per second */
static void drag(int hz, double vx, double vy, bool began)
{
	for (int i = 0; i < hz / 2; i++)
		event(1.0 / hz, began && (i == 0), false, false, vx / hz, vy / hz);
}

static double momentum(double dx, double dy, int count, int modifierAt)
{
	double expected = 0.0;
	for (int i = 0; i < count; i++)
	{
		const double f = pow(0.93, i);
		event(1.0 / 60, false, true, i == modifierAt, dx * f, dy * f);
		expected += dy * f;
	}
	return expected;
}

static void reset(void)
{
	now += 1.0;
	sumX = sumY = 0.0;
}

int main(void)
{
	for (int hz = 60; hz <= 120; hz += 60)
	{
		/* a vertical gesture that drifts: exactly the vertical distance, slow or fast */
		reset();
		drag(hz, 12.0, 60.0, true);
		CHECK(sumX == 0.0 && fabs(sumY - 30.0) < 1e-9);
		reset();
		drag(hz, -500.0, 3000.0, true);
		CHECK(sumX == 0.0 && fabs(sumY - 1500.0) < 1e-6);

		/* the end of the contact has no distance, the momentum decays unchanged and stays vertical */
		event(1.0 / hz, false, false, false, 0.0, 0.0);
		sumY = 0.0;
		const double expected = momentum(8.0, 40.0, 60, -1);
		CHECK(sumX == 0.0 && fabs(sumY - expected) < 1e-9);

		/* sideways */
		reset();
		drag(hz, 400.0, -60.0, true);
		CHECK(sumY == 0.0 && fabs(sumX - 200.0) < 1e-9);

		/* on purpose in both directions */
		reset();
		drag(hz, 300.0, 280.0, true);
		CHECK(fabs(sumX - 150.0) < 1e-9 && fabs(sumY - 140.0) < 1e-9);

		/* turning without lifting the fingers */
		reset();
		drag(hz, 0.0, 300.0, true);
		sumX = sumY = 0.0;
		drag(hz, 300.0, 0.0, false);
		CHECK(sumX > 100.0 && sumY == 0.0);

		/* the opposite direction at once */
		reset();
		drag(hz, 0.0, 300.0, true);
		sumY = 0.0;
		event(1.0 / hz, false, false, false, 0.0, -7.0);
		CHECK(sumY == -7.0);
	}

	/* a modifier stops the momentum for good, the next gesture is not affected */
	reset();
	drag(60, 0.0, 600.0, true);
	sumY = 0.0;
	momentum(0.0, 10.0, 30, 3);
	CHECK(fabs(sumY - 10.0 * (1.0 + 0.93 + 0.93 * 0.93)) < 1e-9);
	event(0.05, true, false, true, 0.0, 5.0);
	CHECK(state.stopped == false && state.axis == NATIVERDP_SCROLL_VERTICAL);
	sumY = 0.0;
	momentum(0.0, 10.0, 2, -1);
	CHECK(fabs(sumY - 19.3) < 1e-9);

	printf("ok: distances, directions and momentum of trackpad gestures\n");
	return 0;
}
