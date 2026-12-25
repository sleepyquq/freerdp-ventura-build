/* avc444_sequence encode FILE | decode FILE
 * Encodes a moving picture as AVC444 v1 and v2, and prints a hash of every decoded frame for
 * several layouts of updated regions. Two decoders are equivalent if they print the same. The time
 * spent goes to stderr. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winpr/sysinfo.h>

#include <freerdp/codec/color.h>
#include <freerdp/codec/h264.h>

#define WIDTH 1280u
#define HEIGHT 720u
#define FRAMES 16
#define LAYOUTS 6

typedef struct
{
	UINT32 op;
	UINT32 size[2];
} FRAME_HEADER;

static UINT64 hash(const BYTE* data, size_t size)
{
	UINT64 h = 1469598103934665603ull;
	for (size_t x = 0; x < size; x++)
		h = (h ^ data[x]) * 1099511628211ull;
	return h;
}

static void draw(BYTE* image, UINT32 frame)
{
	for (UINT32 y = 0; y < HEIGHT; y++)
	{
		for (UINT32 x = 0; x < WIDTH; x++)
		{
			BYTE* p = &image[(y * WIDTH + x) * 4];
			const UINT32 c = ((x + 5 * frame) / 7 + (y + 3 * frame) / 5) % 6;
			p[0] = (BYTE)((c & 1) ? 255 - frame * 3 : x * 255 / WIDTH);
			p[1] = (BYTE)((c & 2) ? 200 : y * 255 / HEIGHT);
			p[2] = (BYTE)((c & 4) ? 255 : (x ^ y) + frame);
			p[3] = 0;
		}
	}
}

static int encode(FILE* file, BYTE* image)
{
	const RECTANGLE_16 full = { 0, 0, WIDTH, HEIGHT };
	for (BYTE version = 1; version <= 2; version++)
	{
		H264_CONTEXT* h264 = h264_context_new(TRUE);
		if (!h264 || !h264_context_reset(h264, WIDTH, HEIGHT))
			return 1;
		for (UINT32 frame = 0; frame < FRAMES; frame++)
		{
			BYTE op = 0;
			BYTE* data[2] = { NULL, NULL };
			FRAME_HEADER header = { 0 };
			RDPGFX_H264_METABLOCK meta = { 0 };
			RDPGFX_H264_METABLOCK auxMeta = { 0 };
			draw(image, frame);
			if (avc444_compress(h264, image, PIXEL_FORMAT_BGRX32, WIDTH * 4, WIDTH, HEIGHT, version,
			                    &full, &op, &data[0], &header.size[0], &data[1], &header.size[1],
			                    &meta, &auxMeta) < 0)
				return 1;
			header.op = op;
			fwrite(&header, sizeof(header), 1, file);
			fwrite(data[0], 1, header.size[0], file);
			fwrite(data[1], 1, header.size[1], file);
			free_h264_metablock(&meta);
			free_h264_metablock(&auxMeta);
		}
		h264_context_free(h264);
	}
	return 0;
}

static int decode(FILE* file, BYTE* image, int layout)
{
	const RECTANGLE_16 full = { 0, 0, WIDTH, HEIGHT };
	const RECTANGLE_16 quarters[] = { { 0, 0, WIDTH / 2, HEIGHT / 2 },
		                              { WIDTH / 2, 0, WIDTH, HEIGHT / 2 },
		                              { 0, HEIGHT / 2, WIDTH / 2, HEIGHT },
		                              { WIDTH / 2, HEIGHT / 2, WIDTH, HEIGHT } };
	const RECTANGLE_16 inside[] = { { 32, 32, WIDTH / 2 - 32, HEIGHT / 2 - 24 },
		                            { WIDTH / 2 + 16, HEIGHT / 2 + 40, WIDTH - 16, HEIGHT - 16 } };
	const RECTANGLE_16 part = { 0, 0, WIDTH / 2 + 48, HEIGHT };
	const RECTANGLE_16 crossing[] = { { 0, 0, WIDTH / 2 + 32, HEIGHT },
		                              { WIDTH / 2, 0, WIDTH, HEIGHT } };
	const struct
	{
		const RECTANGLE_16* rects[2];
		UINT32 count[2];
	} layouts[LAYOUTS] = {
		{ { &full, &full }, { 1, 1 } },       { { quarters, &full }, { 4, 1 } },
		{ { quarters, quarters }, { 4, 4 } }, { { inside, quarters }, { 2, 4 } },
		{ { &full, &part }, { 1, 1 } },       { { quarters, crossing }, { 4, 2 } }
	};

	for (int version = 1; version <= 2; version++)
	{
		UINT64 spent = 0;
		H264_CONTEXT* h264 = h264_context_new(FALSE);
		if (!h264 || !h264_context_reset(h264, WIDTH, HEIGHT))
			return 1;
		memset(image, 0x55, (size_t)WIDTH * HEIGHT * 4);
		for (int frame = 0; frame < FRAMES; frame++)
		{
			FRAME_HEADER header = { 0 };
			if (fread(&header, sizeof(header), 1, file) != 1)
				return 1;
			BYTE* data[2] = { malloc(header.size[0] + 64ull), malloc(header.size[1] + 64ull) };
			if (!data[0] || !data[1] ||
			    (fread(data[0], 1, header.size[0], file) != header.size[0]) ||
			    (fread(data[1], 1, header.size[1], file) != header.size[1]))
				return 1;
			const UINT64 start = winpr_GetTickCount64NS();
			const INT32 rc = avc444_decompress(
			    h264, (BYTE)header.op, layouts[layout].rects[0], layouts[layout].count[0], data[0],
			    header.size[0], layouts[layout].rects[1], layouts[layout].count[1], data[1],
			    header.size[1], image, PIXEL_FORMAT_BGRX32, WIDTH * 4, WIDTH, HEIGHT,
			    (version == 1) ? RDPGFX_CODECID_AVC444 : RDPGFX_CODECID_AVC444v2);
			spent += winpr_GetTickCount64NS() - start;
			if (rc < 0)
			{
				printf("FAIL: decode %d\n", rc);
				return 1;
			}
			printf("layout %d v%d frame %d op %u %016llx\n", layout, version, frame, header.op,
			       (unsigned long long)hash(image, (size_t)WIDTH * HEIGHT * 4));
			free(data[0]);
			free(data[1]);
		}
		if (layout == 0)
			fprintf(stderr, "AVC444v%d: %.2f ms per frame\n", version,
			        (double)spent / 1e6 / FRAMES);
		h264_context_free(h264);
	}
	return 0;
}

int main(int argc, char* argv[])
{
	if (argc != 3)
		return 2;
	const BOOL encoding = strcmp(argv[1], "encode") == 0;
	BYTE* image = malloc((size_t)WIDTH * HEIGHT * 4);
	FILE* file = fopen(argv[2], encoding ? "wb" : "rb");
	int rc = (image && file) ? 0 : 1;
	if (encoding)
		rc = rc || encode(file, image);
	for (int layout = 0; !encoding && !rc && (layout < LAYOUTS); layout++)
	{
		rewind(file);
		rc = decode(file, image, layout);
	}
	if (file)
		fclose(file);
	free(image);
	return rc;
}
