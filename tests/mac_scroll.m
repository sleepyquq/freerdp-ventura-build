/* mac_scroll [report]: a flick on the trackpad, from the system's event queue to SDL's wheel events.
 *
 * Posts the events of two fingers that move and lift, and the momentum macOS adds, then adds up what
 * arrives. Fails if the momentum is missing or the distance is wrong. With report it only prints, to
 * compare other versions of SDL. Exits with 77 where posting events is not allowed. */
#import <AppKit/AppKit.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <math.h>

#define POINTS_PER_NOTCH 80.0

static CGPoint center;
static int seenDirect;
static int seenMomentum;

static void post(int phase, int momentum, double dy)
{
	CGEventRef event = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 1, (int32_t)lround(dy));
	CGEventSetLocation(event, center);
	CGEventSetIntegerValueField(event, kCGScrollWheelEventIsContinuous, 1);
	CGEventSetIntegerValueField(event, kCGScrollWheelEventScrollPhase, phase);
	CGEventSetIntegerValueField(event, kCGScrollWheelEventMomentumPhase, momentum);
	CGEventPost(kCGHIDEventTap, event);
	CFRelease(event);
}

static double pump(Uint32 ms, int* events)
{
	double sum = 0.0;
	const Uint64 end = SDL_GetTicks() + ms;
	do
	{
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
			if (event.type == SDL_EVENT_MOUSE_WHEEL)
			{
				sum += event.wheel.y;
				(*events)++;
			}
		}
		SDL_Delay(1);
	} while (SDL_GetTicks() < end);
	return sum;
}

int main(int argc, char* argv[])
{
	const bool report = (argc > 1) && (SDL_strcmp(argv[1], "report") == 0);
	SDL_Window* window = NULL;
	if (!SDL_Init(SDL_INIT_VIDEO) || !(window = SDL_CreateWindow("scroll", 600, 400, SDL_WINDOW_ALWAYS_ON_TOP)))
	{
		printf("FAIL: %s\n", SDL_GetError());
		return 1;
	}
	SDL_RaiseWindow(window);
	int events = 0;
	(void)pump(1500, &events);

	int x = 0;
	int y = 0;
	SDL_GetWindowPosition(window, &x, &y);
	center = CGPointMake(x + 300, y + 200);
	CGWarpMouseCursorPosition(center);
	(void)pump(300, &events);
	[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskScrollWheel
	                                      handler:^NSEvent*(NSEvent* e) {
		                                      if (e.momentumPhase != NSEventPhaseNone)
			                                      seenMomentum++;
		                                      else
			                                      seenDirect++;
		                                      return e;
	                                      }];
	printf("momentum setting %d, may post events %d\n",
	       (int)[NSUserDefaults.standardUserDefaults boolForKey:@"AppleMomentumScrollSupported"],
	       (int)CGPreflightPostEventAccess());

	/* fingers: began 1, changed 2, ended 4 */
	double direct = 0.0;
	double posted = 0.0;
	int directEvents = 0;
	int momentumEvents = 0;
	for (int i = 0; i < 12; i++)
	{
		post(i == 0 ? 1 : 2, 0, 24);
		posted += 24;
		direct += pump(16, &directEvents);
	}
	post(4, 0, 0);
	direct += pump(8, &directEvents);
	const double postedDirect = posted;

	/* momentum: begin 1, continue 2, end 3 */
	double glide = 0.0;
	double postedGlide = 0.0;
	for (int i = 0; i < 40; i++)
	{
		const double dy = round(24.0 * pow(0.92, i));
		post(0, i == 0 ? 1 : 2, dy);
		postedGlide += dy;
		glide += pump(16, &momentumEvents);
	}
	post(0, 3, 0);
	glide += pump(300, &momentumEvents);

	printf("fingers:  posted %.0f points, AppKit delivered %d events, SDL %d with %.0f points\n", postedDirect,
	       seenDirect, directEvents, direct * POINTS_PER_NOTCH);
	printf("momentum: posted %.0f points, AppKit delivered %d events, SDL %d with %.0f points\n", postedGlide,
	       seenMomentum, momentumEvents, glide * POINTS_PER_NOTCH);
	SDL_Quit();

	if (report)
		return 0;
	if (seenDirect == 0)
	{
		printf("skipped: no event arrived\n");
		return 77;
	}
	if ((momentumEvents < 20) || (fabs(direct * POINTS_PER_NOTCH - postedDirect) > 1.0) ||
	    (fabs(glide * POINTS_PER_NOTCH - postedGlide) > 1.0))
	{
		printf("FAIL: the gesture is not complete\n");
		return 1;
	}
	printf("ok: the momentum arrives, the distance is that of macOS\n");
	return 0;
}
