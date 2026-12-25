/* metal_memory [report]: the memory of texture updates over a session.
 *
 * Presents frames whose updates are cut up like those of a video, a scrolled page and moving text.
 * Counts what SDL's Metal renderer allocates after the first second of each part. The second of its two
 * staging buffers is only made when the GPU falls behind, which can happen at any time: that one may
 * still come, and little else. With report it only prints, to compare other versions of SDL. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <mach/mach.h>
#import <objc/runtime.h>
#include <stdatomic.h>

#define WIDTH 2304
#define HEIGHT 1440
#define FRAMES 200
#define MAX_UPDATES 8
#define BUFFER_SIZE (WIDTH * HEIGHT * 4ull)
#define OTHER_BYTES 8192ull /* each frame, for what is not a staging buffer */

static atomic_ullong allocations;
static atomic_ullong allocated;

/* Counts the buffers and textures the device hands out */
static void count_allocations(id<MTLDevice> device)
{
	Class cls = object_getClass(device);
	SEL bufferSel = @selector(newBufferWithLength:options:);
	Method method = class_getInstanceMethod(cls, bufferSel);
	id (*newBuffer)(id, SEL, NSUInteger, MTLResourceOptions) = (void*)method_getImplementation(method);
	class_replaceMethod(cls, bufferSel,
	                    imp_implementationWithBlock(^id(id self, NSUInteger size, MTLResourceOptions o) {
		                    atomic_fetch_add(&allocations, 1);
		                    atomic_fetch_add(&allocated, size);
		                    return newBuffer(self, bufferSel, size, o);
	                    }),
	                    method_getTypeEncoding(method));
	SEL textureSel = @selector(newTextureWithDescriptor:);
	method = class_getInstanceMethod(cls, textureSel);
	id (*newTexture)(id, SEL, id) = (void*)method_getImplementation(method);
	class_replaceMethod(cls, textureSel,
	                    imp_implementationWithBlock(^id(id self, MTLTextureDescriptor* d) {
		                    atomic_fetch_add(&allocations, 1);
		                    atomic_fetch_add(&allocated, d.width * d.height * 4);
		                    return newTexture(self, textureSel, d);
	                    }),
	                    method_getTypeEncoding(method));
}

static Uint64 slowestUpdate;
static Uint64 slowestPresent;

static void print_memory(const char* phase, id<MTLDevice> device, int frames)
{
	task_vm_info_data_t info;
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) != KERN_SUCCESS)
		return;
	printf("%-12s rss %6.1f  footprint %6.1f  metal %6.1f MiB", phase, info.resident_size / 1048576.0,
	       info.phys_footprint / 1048576.0, device.currentAllocatedSize / 1048576.0);
	if (frames > 0)
		printf("   %5.2f allocations, %6.2f MiB each frame   slowest update %.1f, present %.1f ms",
		       (double)allocations / frames, allocated / 1048576.0 / frames,
		       (double)slowestUpdate / 1e6, (double)slowestPresent / 1e6);
	printf("\n");
}

int main(int argc, char* argv[])
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	const bool report = (argc > 1) && (strcmp(argv[1], "report") == 0);
	/* Without this the delays of a program in the background get longer and longer. */
	id activity = [NSProcessInfo.processInfo
	    beginActivityWithOptions:NSActivityUserInitiated | NSActivityLatencyCritical
	                      reason:@"test"];
	SDL_Window* window = NULL;
	SDL_Renderer* renderer = NULL;
	if (!SDL_Init(SDL_INIT_VIDEO) || !(window = SDL_CreateWindow("memory", 1152, 720, 0)) ||
	    !(renderer = SDL_CreateRenderer(window, "metal")))
	{
		printf("FAIL: %s\n", SDL_GetError());
		return 1;
	}
	id<MTLDevice> device = ((__bridge CAMetalLayer*)SDL_GetRenderMetalLayer(renderer)).device;
	count_allocations(device);

	SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGRA32,
	                                         SDL_TEXTUREACCESS_STREAMING, WIDTH, HEIGHT);
	SDL_Surface* picture = SDL_CreateSurface(WIDTH, HEIGHT, SDL_PIXELFORMAT_BGRA32);
	if (!texture || !picture || !SDL_UpdateTexture(texture, NULL, picture->pixels, picture->pitch))
		return 1;
	print_memory("start", device, 0);

	int result = 0;
	unsigned long long total = 0;
	const char* names[] = { "fullscreen", "scroll", "text", "scroll again" };
	SDL_srand(3);
	for (int phase = 0; phase < 4; phase++)
	{
		for (int frame = -60; frame < FRAMES; frame++)
		{
			SDL_Event event;
			while (SDL_PollEvent(&event))
			{
			}
			if (frame == 0)
			{
				allocations = 0;
				allocated = 0;
				slowestUpdate = 0;
				slowestPresent = 0;
			}
			const Uint64 start = SDL_GetTicksNS();
			const int updates = (phase == 0) ? 1 : 2 + SDL_rand(MAX_UPDATES - 1);
			for (int i = 0; i < updates; i++)
			{
				SDL_Rect r = { 0, 0, WIDTH, HEIGHT };
				if (phase != 0)
				{
					/* a tall column that scrolls and some small areas, or lines of text */
					r.w = (phase == 2) ? 300 + SDL_rand(1700) : (i == 0) ? 1400 + SDL_rand(600) : 40 + SDL_rand(500);
					r.h = (phase == 2) ? 32 + SDL_rand(200) : (i == 0) ? 900 + SDL_rand(500) : 20 + SDL_rand(300);
					r.x = SDL_rand(WIDTH - r.w + 1);
					r.y = SDL_rand(HEIGHT - r.h + 1);
				}
				const Uint8* p = (const Uint8*)picture->pixels + (size_t)r.y * picture->pitch + r.x * 4;
				if (!SDL_UpdateTexture(texture, &r, p, picture->pitch))
					result = 1;
			}
			const Uint64 updated = SDL_GetTicksNS();
			slowestUpdate = SDL_max(slowestUpdate, updated - start);
			if (!SDL_RenderTexture(renderer, texture, NULL, NULL))
				result = 1;
			SDL_RenderPresent(renderer);
			slowestPresent = SDL_max(slowestPresent, SDL_GetTicksNS() - updated);
			SDL_Delay(16);
		}
		print_memory(names[phase], device, FRAMES);
		total += allocated;
	}
	printf("%.1f MiB allocated in all, a staging buffer has %.1f\n", total / 1048576.0, BUFFER_SIZE / 1048576.0);
	if (!report && (total > BUFFER_SIZE + 4 * FRAMES * OTHER_BYTES))
		result = 1;
	if (result != 0)
		printf("FAIL: updates keep allocating memory\n");
	SDL_Quit();
	[NSProcessInfo.processInfo endActivity:activity];
	return result;
}
