/* The optimised AVC444 routines must equal the generic C ones byte for byte, for regions of any
 * size and place, for every colour, and without touching a byte outside the region. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winpr/sysinfo.h>

#include <freerdp/codec/color.h>
#include <freerdp/primitives.h>

static unsigned state = 1;

static unsigned rnd(void)
{
	state = state * 1103515245u + 12345u;
	return (state >> 12) & 0xFFFFF;
}

/* noise, extremes or nearly flat areas: the chroma filter depends on the difference */
static BYTE* noise(size_t size, int kind)
{
	BYTE* data = malloc(size);
	for (size_t x = 0; data && (x < size); x++)
		data[x] = (BYTE)((kind == 0)   ? rnd()
		                 : (kind == 1) ? ((rnd() & 1) ? 255 : 0)
		                               : 120 + rnd() % 16);
	return data;
}

static BYTE* clone(const BYTE* data, size_t size)
{
	BYTE* copy = malloc(size);
	if (copy)
		memcpy(copy, data, size);
	return copy;
}

static RECTANGLE_16 region(UINT32 width, UINT32 height, BOOL macroblocks)
{
	const UINT32 stepX = macroblocks ? 16 : 4;
	const UINT32 stepY = macroblocks ? 16 : 2;
	const UINT32 left = rnd() % width / stepX * stepX;
	const UINT32 top = rnd() % height / stepY * stepY;
	const UINT32 w = (1 + rnd() % (width - left) + stepX - 1) / stepX * stepX;
	const UINT32 h = (1 + rnd() % (height - top) + stepY - 1) / stepY * stepY;
	const RECTANGLE_16 rect = { (UINT16)left, (UINT16)top, (UINT16)(left + w), (UINT16)(top + h) };
	return rect;
}

static BOOL testRegions(primitives_t* generic, primitives_t* fast, int count)
{
	for (int round = 0; round < count; round++)
	{
		state = (unsigned)round * 7919 + 1;
		const int kind = round % 3;
		const UINT32 width = 32 * (1 + rnd() % 10);
		const UINT32 height = 16 * (1 + rnd() % 8);
		const UINT32 step[3] = { width + 64 * (rnd() % 2), width + 32 * (rnd() % 2),
			                     width + 32 * (rnd() % 2) };
		const UINT32 dstStep[3] = { width + 64, width + 64, width + 64 };
		const size_t size = (size_t)(width + 64) * (height + 16);
		BYTE* src[3];
		BYTE* a[3];
		BYTE* b[3];
		for (int x = 0; x < 3; x++)
		{
			src[x] = noise(size, kind);
			a[x] = noise(size, 0);
			b[x] = clone(a[x], size);
		}
		const RECTANGLE_16 rect = region(width, height, round % 4 != 0);
		const BYTE* planes[3] = { src[0], src[1], src[2] };
		const BYTE* nv12[2] = { src[0], src[1] };
		const UINT32 nv12Step[2] = { step[0], step[1] };

		for (int type = AVC444_LUMA; type <= AVC444_CHROMAv2; type++)
		{
			for (int packed = 0; packed < 2; packed++)
			{
				pstatus_t ra = 0;
				pstatus_t rb = 0;
				if (packed)
				{
					ra = generic->NV12CombineToYUV444(type, nv12, nv12Step, width, height, a,
					                                  dstStep, &rect);
					rb = fast->NV12CombineToYUV444(type, nv12, nv12Step, width, height, b, dstStep,
					                               &rect);
				}
				else
				{
					ra = generic->YUV420CombineToYUV444(type, planes, step, width, height, a,
					                                    dstStep, &rect);
					rb = fast->YUV420CombineToYUV444(type, planes, step, width, height, b, dstStep,
					                                 &rect);
				}
				for (int x = 0; x < 3; x++)
				{
					if ((ra != rb) || (memcmp(a[x], b[x], size) != 0))
					{
						printf("FAIL: round %d type %d nv12 %d plane %d\n", round, type, packed, x);
						return FALSE;
					}
				}
			}
		}

		const UINT32 formats[] = { PIXEL_FORMAT_BGRX32, PIXEL_FORMAT_BGRA32, PIXEL_FORMAT_RGBX32 };
		const prim_size_t roi = { 1 + rnd() % width, 1 + rnd() % height };
		const UINT32 rgbStep = 4 * (width + 8);
		const size_t rgbSize = (size_t)rgbStep * (height + 2);
		BYTE* rgbA = noise(rgbSize, 0);
		BYTE* rgbB = clone(rgbA, rgbSize);
		const pstatus_t ra = generic->YUV444ToRGB_8u_P3AC4R(planes, dstStep, rgbA, rgbStep,
		                                                    formats[round % 3], &roi);
		const pstatus_t rb =
		    fast->YUV444ToRGB_8u_P3AC4R(planes, dstStep, rgbB, rgbStep, formats[round % 3], &roi);
		if ((ra != rb) || (memcmp(rgbA, rgbB, rgbSize) != 0))
		{
			printf("FAIL: round %d RGB %ux%u\n", round, roi.width, roi.height);
			return FALSE;
		}
		free(rgbA);
		free(rgbB);
		for (int x = 0; x < 3; x++)
		{
			free(src[x]);
			free(a[x]);
			free(b[x]);
		}
	}
	return TRUE;
}

static BOOL testColours(primitives_t* generic, primitives_t* fast)
{
	BYTE y[256];
	BYTE u[256];
	BYTE v[256];
	BYTE a[1024];
	BYTE b[1024];
	const BYTE* planes[3] = { y, u, v };
	const UINT32 step[3] = { 256, 256, 256 };
	const prim_size_t row = { 256, 1 };
	memset(a, 7, sizeof(a));
	memset(b, 7, sizeof(b));
	for (int x = 0; x < 256; x++)
		y[x] = (BYTE)x;
	for (int uv = 0; uv < 65536; uv++)
	{
		memset(u, uv >> 8, sizeof(u));
		memset(v, uv & 0xFF, sizeof(v));
		if ((generic->YUV444ToRGB_8u_P3AC4R(planes, step, a, 1024, PIXEL_FORMAT_BGRX32, &row) !=
		     PRIMITIVES_SUCCESS) ||
		    (fast->YUV444ToRGB_8u_P3AC4R(planes, step, b, 1024, PIXEL_FORMAT_BGRX32, &row) !=
		     PRIMITIVES_SUCCESS) ||
		    (memcmp(a, b, sizeof(a)) != 0))
		{
			printf("FAIL: colour U=%d V=%d\n", uv >> 8, uv & 0xFF);
			return FALSE;
		}
	}
	return TRUE;
}

/* The conversion of a full 2304x1440 picture on one core */
static double milliseconds(primitives_t* prims)
{
	enum
	{
		WIDTH = 2304,
		HEIGHT = 1440,
		ROUNDS = 40
	};
	const size_t size = (size_t)WIDTH * HEIGHT;
	const UINT32 step[3] = { WIDTH, WIDTH, WIDTH };
	const prim_size_t roi = { WIDTH, HEIGHT };
	BYTE* planes = noise(3 * size, 2);
	BYTE* rgb = noise(4 * size, 2);
	double result = -1.0;
	if (planes && rgb)
	{
		const BYTE* src[3] = { planes, planes + size, planes + 2 * size };
		pstatus_t rc = PRIMITIVES_SUCCESS;
		const UINT64 start = winpr_GetTickCount64NS();
		for (int x = 0; x < ROUNDS; x++)
			rc |=
			    prims->YUV444ToRGB_8u_P3AC4R(src, step, rgb, WIDTH * 4, PIXEL_FORMAT_BGRX32, &roi);
		if (rc == PRIMITIVES_SUCCESS)
			result = (double)(winpr_GetTickCount64NS() - start) / 1e6 / ROUNDS;
	}
	free(planes);
	free(rgb);
	return result;
}

int main(void)
{
	primitives_t* generic = primitives_get_by_type(PRIMITIVES_PURE_SOFT);
	primitives_t* fast = primitives_get_by_type(PRIMITIVES_ONLY_CPU);
	if (!generic || !fast || (generic->YUV444ToRGB_8u_P3AC4R == fast->YUV444ToRGB_8u_P3AC4R))
	{
		printf("FAIL: no optimised routines on this CPU\n");
		return 1;
	}
	if (!testRegions(generic, fast, 6000) || !testColours(generic, fast))
		return 1;
	printf("ok: 6000 random regions and all 16777216 colours are identical\n");
	printf("AVX2 %s, YUV444 to RGB at 2304x1440: %.2f ms, generic C %.2f ms\n",
	       IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) ? "in use" : "NOT available",
	       milliseconds(fast), milliseconds(generic));
	return 0;
}
