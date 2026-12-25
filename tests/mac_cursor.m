/* mac_cursor [report]: the cursor of a fullscreen window after another program changed it.
 *
 * The Dock draws its own arrow when the pointer reaches it, also below a window that covers the
 * screen. Moves the pointer there and back, and has a second process set an arrow, as the Dock does.
 * Fails if the arrow stays once the pointer moves on over the window. With report it only prints.
 * Exits with 77 where the pointer cannot be moved. */
#import <AppKit/AppKit.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <spawn.h>
#include <sys/wait.h>

extern char** environ;

/* What lets a program that is not in front set the cursor. Not public, for this test only. */
extern int _CGSDefaultConnection(void);
extern int CGSSetConnectionProperty(int, int, CFStringRef, CFTypeRef);

static int thief(void)
{
	@autoreleasepool
	{
		[NSApplication sharedApplication];
		[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
		CGSSetConnectionProperty(_CGSDefaultConnection(), _CGSDefaultConnection(),
		                         CFSTR("SetsCursorInBackground"), kCFBooleanTrue);
		[[NSCursor pointingHandCursor] set];
		[[NSCursor arrowCursor] set];
		[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
	}
	return 0;
}

static void pump(Uint32 ms)
{
	const Uint64 end = SDL_GetTicks() + ms;
	do
	{
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
		}
		SDL_Delay(2);
	} while (SDL_GetTicks() < end);
}

static void moveTo(CGPoint from, CGPoint to)
{
	for (int i = 1; i <= 20; i++)
	{
		const CGPoint p = CGPointMake(from.x + (to.x - from.x) * i / 20, from.y + (to.y - from.y) * i / 20);
		CGEventRef event = CGEventCreateMouseEvent(NULL, kCGEventMouseMoved, p, kCGMouseButtonLeft);
		CGEventPost(kCGHIDEventTap, event);
		CFRelease(event);
		pump(12);
	}
	pump(150);
}

/* The one on the screen, whoever set it: the test's is mostly magenta */
static bool ours(void)
{
	@autoreleasepool
	{
		NSCursor* cursor = [NSCursor currentSystemCursor];
		NSBitmapImageRep* rep = cursor ? [NSBitmapImageRep imageRepWithData:cursor.image.TIFFRepresentation] : nil;
		if (!rep)
			return false;
		NSColor* c = [[rep colorAtX:rep.pixelsWide / 2 y:rep.pixelsHigh / 2] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
		return c && (c.alphaComponent > 0.9) && (c.redComponent > 0.7) && (c.greenComponent < 0.4) &&
		       (c.blueComponent > 0.7);
	}
}

int main(int argc, char* argv[])
{
	if ((argc > 1) && (SDL_strcmp(argv[1], "thief") == 0))
		return thief();
	const bool report = (argc > 1) && (SDL_strcmp(argv[1], "report") == 0);
	setvbuf(stdout, NULL, _IOLBF, 0);

	/* as the client and its launcher set them */
	SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
	SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_MENU_VISIBILITY, "1");
	SDL_Window* window = NULL;
	SDL_Surface* image = SDL_CreateSurface(32, 32, SDL_PIXELFORMAT_BGRA32);
	if (!SDL_Init(SDL_INIT_VIDEO) || !image ||
	    !(window = SDL_CreateWindow("cursor", 800, 600, SDL_WINDOW_FULLSCREEN)))
	{
		printf("FAIL: %s\n", SDL_GetError());
		return 1;
	}
	SDL_FillSurfaceRect(image, NULL, SDL_MapSurfaceRGBA(image, 255, 0, 255, 255));
	SDL_RaiseWindow(window);
	pump(1500);
	SDL_SetCursor(SDL_CreateColorCursor(image, 0, 0));

	const CGRect screen = CGDisplayBounds(CGMainDisplayID());
	const CGPoint middle = CGPointMake(CGRectGetMidX(screen), CGRectGetMidY(screen));
	const CGPoint aside = CGPointMake(middle.x + 120, middle.y - 90);
	const CGPoint bottom = CGPointMake(middle.x, CGRectGetMaxY(screen) - 1);
	moveTo(aside, middle);
	const bool start = ours();
	printf("over the window:             %s\n", start ? "ours" : "another");
	moveTo(middle, bottom);
	pump(800);
	printf("at the bottom of the screen: %s\n", ours() ? "ours" : "another");
	moveTo(bottom, middle);
	const bool returned = ours();
	printf("back over the window:        %s\n", returned ? "ours" : "another");

	pid_t pid = 0;
	char* args[] = { argv[0], "thief", NULL };
	int status = 0;
	if (posix_spawn(&pid, argv[0], NULL, NULL, args, environ) != 0)
		return 1;
	while (waitpid(pid, &status, WNOHANG) == 0)
		pump(20);
	const bool stolen = !ours();
	printf("after another program:       %s\n", stolen ? "another" : "ours");
	moveTo(middle, aside);
	const bool restored = ours();
	printf("when the pointer moves on:   %s\n", restored ? "ours" : "another");
	SDL_Quit();

	if (report)
		return 0;
	if (!start)
	{
		printf("skipped: the pointer or its image is not available\n");
		return 77;
	}
	if (!returned || !restored)
	{
		printf("FAIL: the cursor of another program stays\n");
		return 1;
	}
	printf("ok: the window's cursor comes back%s\n", stolen ? "" : " (nothing replaced it here)");
	return 0;
}
