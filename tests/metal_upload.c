/* Texture updates through SDL's Metal renderer: every picture has to arrive although the staging
 * memory of earlier updates is reused, and the time of a full screen update is printed. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 2304
#define HEIGHT 1440
#define TARGETS 6

static Uint32 pixel(int frame, int x, int y)
{
	const Uint32 v = (Uint32)(x * 7 + y * 13 + frame * 101);
	return 0xFF000000u | ((v & 0xFF) << 16) | (((v >> 3) & 0xFF) << 8) |
	       ((Uint32)(frame * 37) & 0xFF);
}

static void paint(SDL_Surface* s, int frame, const SDL_Rect* r)
{
	for (int y = r->y; y < r->y + r->h; y++)
	{
		Uint32* row = (Uint32*)((Uint8*)s->pixels + (size_t)y * (size_t)s->pitch);
		for (int x = r->x; x < r->x + r->w; x++)
			row[x] = pixel(frame, x, y);
	}
}

static bool update(SDL_Texture* t, SDL_Surface* s, const SDL_Rect* r)
{
	const Uint8* p = (const Uint8*)s->pixels + (size_t)r->y * (size_t)s->pitch + (size_t)r->x * 4;
	return SDL_UpdateTexture(t, r, p, s->pitch);
}

/* Compare a render target with what the texture held when it was drawn */
static bool matches(SDL_Renderer* renderer, SDL_Texture* target, SDL_Surface* expected)
{
	bool same = false;
	if (!SDL_SetRenderTarget(renderer, target))
		return false;
	SDL_Surface* raw = SDL_RenderReadPixels(renderer, NULL);
	SDL_Surface* got = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_BGRA32) : NULL;
	if (got && (got->w == expected->w) && (got->h == expected->h))
	{
		same = true;
		for (int y = 0; same && (y < got->h); y++)
			same = memcmp((Uint8*)got->pixels + y * got->pitch,
			              (Uint8*)expected->pixels + y * expected->pitch, (size_t)got->w * 4) == 0;
	}
	SDL_DestroySurface(got);
	SDL_DestroySurface(raw);
	return same;
}

static int fail(const char* what)
{
	SDL_Log("FAIL: %s: %s", what, SDL_GetError());
	return 1;
}

int main(int argc, char* argv[])
{
	(void)argc;
	(void)argv;
	SDL_Window* window = NULL;
	if (!SDL_Init(SDL_INIT_VIDEO))
		return fail("SDL_Init");
	window = SDL_CreateWindow("upload", 640, 400, SDL_WINDOW_HIDDEN);
	SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, "metal") : NULL;
	if (!renderer)
		return fail("Metal renderer");

	SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGRA32,
	                                         SDL_TEXTUREACCESS_STREAMING, WIDTH, HEIGHT);
	SDL_Texture* target[TARGETS];
	SDL_Surface* expected[TARGETS];
	SDL_Surface* picture = SDL_CreateSurface(WIDTH, HEIGHT, SDL_PIXELFORMAT_BGRA32);
	const SDL_Rect all = { 0, 0, WIDTH, HEIGHT };
	if (!texture || !picture || !SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE))
		return fail("texture");
	for (int x = 0; x < TARGETS; x++)
	{
		target[x] = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGRA32, SDL_TEXTUREACCESS_TARGET,
		                              WIDTH, HEIGHT);
		expected[x] = SDL_CreateSurface(WIDTH, HEIGHT, SDL_PIXELFORMAT_BGRA32);
		if (!target[x] || !expected[x])
			return fail("render target");
	}
	paint(picture, 0, &all);
	if (!update(texture, picture, &all))
		return fail("first update");

	SDL_srand(1);
	int frame = 0;
	for (int round = 0; round < 12; round++)
	{
		/* several updates in flight, each drawn before the next one overwrites the texture */
		for (int x = 0; x < TARGETS; x++)
		{
			const int rects = (round % 3 == 0) ? 1 : 1 + SDL_rand(4);
			for (int i = 0; i < rects; i++)
			{
				SDL_Rect r = all;
				if (round % 3 != 0)
				{
					r.w = 1 + SDL_rand(WIDTH);
					r.h = 1 + SDL_rand(HEIGHT);
					r.x = SDL_rand(WIDTH - r.w + 1);
					r.y = SDL_rand(HEIGHT - r.h + 1);
				}
				paint(picture, ++frame, &r);
				if (!update(texture, picture, &r))
					return fail("update");
			}
			SDL_memcpy(expected[x]->pixels, picture->pixels, (size_t)picture->pitch * HEIGHT);
			if (!SDL_SetRenderTarget(renderer, target[x]) ||
			    !SDL_RenderTexture(renderer, texture, NULL, NULL))
				return fail("draw");
		}
		for (int x = 0; x < TARGETS; x++)
		{
			if (!matches(renderer, target[x], expected[x]))
			{
				SDL_Log("FAIL: round %d, picture %d is not what was uploaded", round, x);
				return 1;
			}
		}
	}

	/* the cost of a full screen update, as a video causes it */
	Uint64 spent = 0;
	const int count = 240;
	for (int x = 0; x < count; x++)
	{
		const Uint64 start = SDL_GetTicksNS();
		if (!update(texture, picture, &all))
			return fail("timed update");
		spent += SDL_GetTicksNS() - start;
		if (!SDL_SetRenderTarget(renderer, target[0]) ||
		    !SDL_RenderTexture(renderer, texture, NULL, NULL) || !SDL_FlushRenderer(renderer))
			return fail("draw");
		SDL_Delay(4);
	}
	SDL_Log("ok: %d updates verified, full screen update %.2f ms", frame,
	        (double)spent / 1e6 / count);
	SDL_Quit();
	return 0;
}
