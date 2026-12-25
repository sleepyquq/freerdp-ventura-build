/* An update may come as one rectangle or as one for each block that changed. The result has to be
 * the same as that of the generic C routines applied to one rectangle after the other, and an
 * update cut into pieces must not take much longer than a whole one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winpr/sysinfo.h>

#include <freerdp/codec/color.h>
#include <freerdp/codec/yuv.h>
#include <freerdp/primitives.h>
#include <freerdp/settings.h>

#define MAX_RECTS 40000

typedef struct
{
	UINT32 width;
	UINT32 height;
	UINT32 step[3];
	BYTE* src[3];
	UINT32 yuvStep[3];
	size_t yuvSize;
	BYTE* yuv[2][3]; /* of the reference and of the tested code */
	UINT32 rgbStep;
	size_t rgbSize;
	BYTE* rgb[2];
} FRAME;

static RECTANGLE_16 rects[MAX_RECTS];
static unsigned state = 1;

static unsigned rnd(unsigned limit)
{
	state = state * 1103515245u + 12345u;
	return ((state >> 8) & 0x7FFFFF) % limit;
}

static BYTE* noise(size_t size)
{
	BYTE* data = malloc(size);
	for (size_t x = 0; data && (x < size); x++)
		data[x] = (BYTE)rnd(256);
	return data;
}

static BYTE* clone(const BYTE* data, size_t size)
{
	BYTE* copy = malloc(size);
	if (data && copy)
		memcpy(copy, data, size);
	return copy;
}

static BOOL frame_init(FRAME* f, UINT32 width, UINT32 height)
{
	memset(f, 0, sizeof(*f));
	f->width = width;
	f->height = height;
	const UINT32 aligned = (width + 31) / 32 * 32;
	const UINT32 rows = (height + 15) / 16 * 16;
	const UINT32 step[3] = { aligned, aligned, aligned };
	BOOL ok = TRUE;
	f->yuvSize = (size_t)(aligned + 32) * (rows + 2);
	f->rgbStep = 4 * (width + 8);
	f->rgbSize = (size_t)f->rgbStep * (height + 2);
	for (int x = 0; x < 3; x++)
	{
		f->step[x] = step[x];
		f->yuvStep[x] = aligned + 32;
		f->src[x] = noise((size_t)step[x] * (rows + 2));
		f->yuv[0][x] = noise(f->yuvSize);
		f->yuv[1][x] = clone(f->yuv[0][x], f->yuvSize);
		ok = ok && f->src[x] && f->yuv[0][x] && f->yuv[1][x];
	}
	f->rgb[0] = noise(f->rgbSize);
	f->rgb[1] = clone(f->rgb[0], f->rgbSize);
	return ok && f->rgb[0] && f->rgb[1];
}

static void frame_free(FRAME* f)
{
	for (int x = 0; x < 3; x++)
	{
		free(f->src[x]);
		free(f->yuv[0][x]);
		free(f->yuv[1][x]);
	}
	free(f->rgb[0]);
	free(f->rgb[1]);
}

static BOOL decode(YUV_CONTEXT* yuv, FRAME* f, int target, int type, BOOL nv12, UINT32 count)
{
	const BYTE* planes[3] = { f->src[0], f->src[1], f->src[2] };
	const BYTE* pairs[2] = { f->src[0], f->src[1] };
	if (nv12)
		return yuv444_context_decode_nv12(yuv, (BYTE)type, pairs, f->step, f->height,
		                                  f->yuv[target], f->yuvStep, PIXEL_FORMAT_BGRX32,
		                                  f->rgb[target], f->rgbStep, rects, count);
	return yuv444_context_decode(yuv, (BYTE)type, planes, f->step, f->height, f->yuv[target],
	                             f->yuvStep, PIXEL_FORMAT_BGRX32, f->rgb[target], f->rgbStep, rects,
	                             count);
}

/* One rectangle after the other, both steps with the generic routines */
static BOOL reference(primitives_t* generic, FRAME* f, int type, BOOL nv12, UINT32 count)
{
	const UINT32 width = (f->width + 31) / 32 * 32;
	const UINT32 height = (f->height + 15) / 16 * 16;
	const BYTE* planes[3] = { f->src[0], f->src[1], f->src[2] };
	const BYTE* pairs[2] = { f->src[0], f->src[1] };
	pstatus_t rc = PRIMITIVES_SUCCESS;
	for (UINT32 x = 0; x < count; x++)
	{
		if (nv12)
			rc |= generic->NV12CombineToYUV444(type, pairs, f->step, width, height, f->yuv[0],
			                                   f->yuvStep, &rects[x]);
		else
			rc |= generic->YUV420CombineToYUV444(type, planes, f->step, width, height, f->yuv[0],
			                                     f->yuvStep, &rects[x]);
	}
	for (UINT32 x = 0; x < count; x++)
	{
		const RECTANGLE_16* r = &rects[x];
		const prim_size_t roi = { (UINT32)(r->right - r->left), (UINT32)(r->bottom - r->top) };
		const BYTE* src[3];
		for (int p = 0; p < 3; p++)
			src[p] = f->yuv[0][p] + (size_t)r->top * f->yuvStep[p] + r->left;
		rc |= generic->YUV444ToRGB_8u_P3AC4R(
		    src, f->yuvStep, f->rgb[0] + (size_t)r->top * f->rgbStep + (size_t)r->left * 4,
		    f->rgbStep, PIXEL_FORMAT_BGRX32, &roi);
	}
	return rc == PRIMITIVES_SUCCESS;
}

/* Cut the frame into blocks, join some of them, take a part of the result in any order */
static UINT32 cut(UINT32 width, UINT32 height, UINT32 blockX, UINT32 blockY, unsigned percent)
{
	UINT32 count = 0;
	for (UINT32 top = 0; top < height;)
	{
		const UINT32 rows = blockY * (1 + rnd(4));
		const UINT32 bottom = MIN(height, top + rows);
		for (UINT32 left = 0; left < width;)
		{
			const UINT32 columns = blockX * (1 + rnd(6));
			const UINT32 right = MIN(width, left + columns);
			if ((rnd(100) < percent) && (count < MAX_RECTS))
			{
				const RECTANGLE_16 r = { (UINT16)left, (UINT16)top, (UINT16)right, (UINT16)bottom };
				rects[count++] = r;
			}
			left = right;
		}
		top = bottom;
	}
	for (UINT32 x = 1; x < count; x++)
	{
		const UINT32 other = rnd(x + 1);
		const RECTANGLE_16 swap = rects[x];
		rects[x] = rects[other];
		rects[other] = swap;
	}
	return count;
}

static BOOL testExact(int rounds)
{
	primitives_t* generic = primitives_get_by_type(PRIMITIVES_PURE_SOFT);
	UINT32 most = 0;
	for (int round = 0; round < rounds; round++)
	{
		state = (unsigned)round * 7919 + 1;
		FRAME f;
		const UINT32 width = 4 * (1 + rnd(150));
		const UINT32 height = 2 * (1 + rnd(150));
		YUV_CONTEXT* yuv =
		    yuv_context_new(FALSE, (round % 4 == 0) ? THREADING_FLAGS_DISABLE_THREADS : 0);
		if (!yuv || !yuv_context_reset(yuv, width, height) || !frame_init(&f, width, height))
			return FALSE;

		/* several updates with one context, each on top of the last one */
		for (int update = 0; update < 6; update++)
		{
			const int type = (int)rnd(3);
			const BOOL nv12 = rnd(2) == 0;
			const BOOL blocks = (type == AVC444_CHROMAv1) || (rnd(2) == 0);
			const UINT32 count = cut(width, height, blocks ? 16 : 4, blocks ? 16 : 2,
			                         (rnd(3) == 0) ? 100 : 5 + rnd(90));
			most = MAX(most, count);
			if (!reference(generic, &f, type, nv12, count) ||
			    !decode(yuv, &f, 1, type, nv12, count))
			{
				printf("FAIL: round %d update %d: not processed\n", round, update);
				return FALSE;
			}
			BOOL same = memcmp(f.rgb[0], f.rgb[1], f.rgbSize) == 0;
			for (int x = 0; x < 3; x++)
				same = same && (memcmp(f.yuv[0][x], f.yuv[1][x], f.yuvSize) == 0);
			if (!same)
			{
				printf(
				    "FAIL: round %d update %d: %ux%u type %d nv12 %d with %u rectangles differs\n",
				    round, update, width, height, type, nv12, count);
				return FALSE;
			}
		}
		frame_free(&f);
		yuv_context_free(yuv);
	}
	printf("ok: %d updates of up to %u rectangles are identical\n", rounds * 6, most);
	return TRUE;
}

static BOOL testTime(void)
{
	static const struct
	{
		const char* name;
		UINT32 block;
		unsigned percent;
	} layouts[] = { { "one rectangle", 0, 100 },           { "64x64 blocks", 64, 100 },
		            { "48x48 blocks", 48, 100 },           { "16x16 blocks", 16, 100 },
		            { "every other 32x32 block", 32, 50 }, { "every tenth 16x16 block", 16, 10 } };
	FRAME f;
	YUV_CONTEXT* yuv = yuv_context_new(FALSE, 0);
	if (!yuv || !yuv_context_reset(yuv, 2304, 1440) || !frame_init(&f, 2304, 1440))
		return FALSE;
	for (size_t l = 0; l < ARRAYSIZE(layouts); l++)
	{
		UINT32 count = 0;
		const UINT32 block = layouts[l].block;
		if (block == 0)
		{
			const RECTANGLE_16 full = { 0, 0, 2304, 1440 };
			rects[count++] = full;
		}
		for (UINT32 y = 0; (block > 0) && (y < 1440); y += block)
		{
			for (UINT32 x = 0; x < 2304; x += block)
			{
				const RECTANGLE_16 r = { (UINT16)x, (UINT16)y, (UINT16)(x + block),
					                     (UINT16)MIN(y + block, 1440) };
				if (rnd(100) < layouts[l].percent)
					rects[count++] = r;
			}
		}
		double ms[2] = { 0 };
		for (int chroma = 0; chroma < 2; chroma++)
		{
			const int type = chroma ? AVC444_CHROMAv2 : AVC444_LUMA;
			for (int x = 0; x < 32; x++)
			{
				const UINT64 start = winpr_GetTickCount64NS();
				if (!decode(yuv, &f, 1, type, FALSE, count))
					return FALSE;
				if (x >= 2)
					ms[chroma] += (double)(winpr_GetTickCount64NS() - start) / 1e6 / 30;
			}
		}
		printf("%-24s %5u rectangles: luma %5.2f ms, chroma %5.2f ms\n", layouts[l].name, count,
		       ms[0], ms[1]);
	}
	frame_free(&f);
	yuv_context_free(yuv);
	return TRUE;
}

int main(int argc, char* argv[])
{
	const BOOL timeOnly = (argc > 1) && (strcmp(argv[1], "time") == 0);
	return ((timeOnly || testExact(1500)) && testTime()) ? 0 : 1;
}
