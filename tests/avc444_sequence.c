/* avc444_sequence encode FILE [WIDTH HEIGHT FRAMES] | decode FILE
 *
 * decode prints a hash of every decoded frame of a clip for several layouts of updated regions. The
 * result of an H.264 decoder is defined bit by bit, so every decoder and every version of the
 * conversion has to print the same. avc444_expected.txt has the output of FreeRDP 3.35.0 without
 * the patches for avc444_clip.bin. avc444_large.bin is for avc444_memory.
 *
 * encode made the clips, a moving picture as AVC444 v1 and v2. It needs a build with an encoder. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <freerdp/codec/color.h>
#include <freerdp/codec/h264.h>

#define LAYOUTS 7

static UINT32 width = 640;
static UINT32 height = 384;
static UINT32 frames = 8;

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

/* Moving stripes and small shapes in full colours over a slow gradient: hard colour edges are what
 * AVC444 is for, and what the chroma filter of the conversion depends on. */
static void draw(BYTE* image, UINT32 frame)
{
	static const BYTE colours[6][3] = { { 255, 32, 0 },  { 0, 200, 40 },  { 24, 24, 232 },
		                                { 255, 255, 0 }, { 200, 0, 200 }, { 16, 16, 16 } };
	for (UINT32 y = 0; y < height; y++)
	{
		for (UINT32 x = 0; x < width; x++)
		{
			BYTE* p = &image[(y * width + x) * 4];
			const UINT32 sx = x + 6 * frame;
			const UINT32 sy = y + 4 * frame;
			const BOOL stripe = (sx / 23) % 5 == 0;
			const BOOL shape = ((sx / 3 * 7 + sy / 3 * 11) % 13 < 3) && ((sy / 24) % 3 == 1);
			const BYTE* c = colours[(sx / 115 + sy / 72) % 6];
			p[0] = (stripe || shape) ? c[0] : (BYTE)(96 + x * 96 / width);
			p[1] = (stripe || shape) ? c[1] : (BYTE)(160 - y * 64 / height);
			p[2] = (stripe || shape) ? c[2] : (BYTE)(128 + frame);
			p[3] = 0;
		}
	}
}

static int encode(FILE* file, BYTE* image)
{
	const RECTANGLE_16 full = { 0, 0, width, height };
	for (BYTE version = 1; version <= 2; version++)
	{
		H264_CONTEXT* h264 = h264_context_new(TRUE);
		if (!h264 || !h264_context_reset(h264, width, height))
			return 1;
		for (UINT32 frame = 0; frame < frames; frame++)
		{
			BYTE op = 0;
			BYTE* data[2] = { NULL, NULL };
			FRAME_HEADER header = { 0 };
			RDPGFX_H264_METABLOCK meta = { 0 };
			RDPGFX_H264_METABLOCK auxMeta = { 0 };
			draw(image, frame);
			if (avc444_compress(h264, image, PIXEL_FORMAT_BGRX32, width * 4, width, height, version,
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
	const RECTANGLE_16 full = { 0, 0, width, height };
	const RECTANGLE_16 quarters[] = { { 0, 0, width / 2, height / 2 },
		                              { width / 2, 0, width, height / 2 },
		                              { 0, height / 2, width / 2, height },
		                              { width / 2, height / 2, width, height } };
	const RECTANGLE_16 inside[] = { { 32, 32, width / 2 - 32, height / 2 - 24 },
		                            { width / 2 + 16, height / 2 + 40, width - 16, height - 16 } };
	const RECTANGLE_16 part = { 0, 0, width / 2 + 48, height };
	const RECTANGLE_16 crossing[] = { { 0, 0, width / 2 + 32, height },
		                              { width / 2, 0, width, height } };
	/* the regions of the first and of the second picture of a frame, and whether each picture comes
	 * in an update of its own, as servers send them while the screen moves */
	const struct
	{
		const RECTANGLE_16* rects[2];
		UINT32 count[2];
		BOOL separate;
	} layouts[LAYOUTS] = {
		{ { &full, &full }, { 1, 1 }, FALSE },       { { quarters, &full }, { 4, 1 }, FALSE },
		{ { quarters, quarters }, { 4, 4 }, FALSE }, { { inside, quarters }, { 2, 4 }, FALSE },
		{ { &full, &part }, { 1, 1 }, FALSE },       { { quarters, crossing }, { 4, 2 }, FALSE },
		{ { &full, quarters }, { 1, 4 }, TRUE }
	};
	const RECTANGLE_16* const* rects = layouts[layout].rects;
	const UINT32* count = layouts[layout].count;

	for (int version = 1; version <= 2; version++)
	{
		H264_CONTEXT* h264 = h264_context_new(FALSE);
		if (!h264 || !h264_context_reset(h264, width, height))
			return 1;
		memset(image, 0x55, (size_t)width * height * 4);
		for (UINT32 frame = 0; frame < frames; frame++)
		{
			FRAME_HEADER header = { 0 };
			if (fread(&header, sizeof(header), 1, file) != 1)
				return 1;
			/* decoders may read a little beyond the end */
			BYTE* data[2] = { calloc(1, header.size[0] + 64ull),
				              calloc(1, header.size[1] + 64ull) };
			if (!data[0] || !data[1] ||
			    (fread(data[0], 1, header.size[0], file) != header.size[0]) ||
			    (fread(data[1], 1, header.size[1], file) != header.size[1]))
				return 1;
			const UINT32 codec = (version == 1) ? RDPGFX_CODECID_AVC444 : RDPGFX_CODECID_AVC444v2;
			INT32 rc = 0;
			if (layouts[layout].separate && (header.op == 0))
			{
				for (int x = 0; (x < 2) && (rc >= 0); x++)
					rc = avc444_decompress(h264, (BYTE)(x + 1), rects[x], count[x], data[x],
					                       header.size[x], NULL, 0, NULL, 0, image,
					                       PIXEL_FORMAT_BGRX32, width * 4, width, height, codec);
			}
			else
				rc = avc444_decompress(h264, (BYTE)header.op, rects[0], count[0], data[0],
				                       header.size[0], rects[1], count[1], data[1], header.size[1],
				                       image, PIXEL_FORMAT_BGRX32, width * 4, width, height, codec);
			free(data[0]);
			free(data[1]);
			if (rc < 0)
			{
				printf("layout %d v%d frame %u: decoding failed with %d\n", layout, version, frame,
				       rc);
				return 1;
			}
			printf("layout %d v%d frame %u op %u %016llx\n", layout, version, frame, header.op,
			       (unsigned long long)hash(image, (size_t)width * height * 4));
		}
		h264_context_free(h264);
	}
	return 0;
}

int main(int argc, char* argv[])
{
	if ((argc != 3) && (argc != 6))
		return 2;
	const BOOL encoding = strcmp(argv[1], "encode") == 0;
	if (argc == 6)
	{
		width = (UINT32)strtoul(argv[3], NULL, 10);
		height = (UINT32)strtoul(argv[4], NULL, 10);
		frames = (UINT32)strtoul(argv[5], NULL, 10);
	}
	BYTE* image = malloc((size_t)width * height * 4);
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
