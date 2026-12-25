/* avc444_memory FILE: decodes the clip over and over on a thread of its own, as a session does for
 * hours, and fails if the memory of the process keeps growing. */
#include <stdio.h>
#include <stdlib.h>

#if defined(__APPLE__)
#include <mach/mach.h>
#else
#include <unistd.h>
#endif

#include <winpr/synch.h>
#include <winpr/thread.h>

#include <freerdp/codec/color.h>
#include <freerdp/codec/h264.h>

/* see avc444_sequence.c */
#define WIDTH 640u
#define HEIGHT 384u
#define FRAMES 8
#define WARMUP 40
#define ROUNDS 200
#define LIMIT_MIB 24.0

typedef struct
{
	UINT32 op;
	UINT32 size[2];
} FRAME_HEADER;

typedef struct
{
	FRAME_HEADER header;
	BYTE* data[2];
} FRAME;

static FRAME frames[FRAMES];
static double grown = -1.0;

static double memory(void)
{
#if defined(__APPLE__)
	task_vm_info_data_t info;
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) != KERN_SUCCESS)
		return -1.0;
	return (double)info.phys_footprint / 1048576.0;
#else
	unsigned long total = 0;
	unsigned long resident = 0;
	FILE* file = fopen("/proc/self/statm", "r");
	if (!file || (fscanf(file, "%lu %lu", &total, &resident) != 2))
		return -1.0;
	fclose(file);
	return (double)resident * (double)sysconf(_SC_PAGESIZE) / 1048576.0;
#endif
}

static DWORD WINAPI session(LPVOID arg)
{
	(void)arg;
	const RECTANGLE_16 full = { 0, 0, WIDTH, HEIGHT };
	BYTE* image = calloc(HEIGHT, WIDTH * 4ull);
	H264_CONTEXT* h264 = h264_context_new(FALSE);
	if (!image || !h264 || !h264_context_reset(h264, WIDTH, HEIGHT))
		return 1;
	double start = 0.0;
	for (int round = 0; round < WARMUP + ROUNDS; round++)
	{
		if (round == WARMUP)
			start = memory();
		for (int x = 0; x < FRAMES; x++)
		{
			const FRAME* f = &frames[x];
			if (avc444_decompress(h264, (BYTE)f->header.op, &full, 1, f->data[0], f->header.size[0],
			                      &full, 1, f->data[1], f->header.size[1], image,
			                      PIXEL_FORMAT_BGRX32, WIDTH * 4, WIDTH, HEIGHT,
			                      RDPGFX_CODECID_AVC444) < 0)
				return 1;
		}
	}
	grown = memory() - start;
	h264_context_free(h264);
	free(image);
	return 0;
}

int main(int argc, char* argv[])
{
	FILE* file = (argc == 2) ? fopen(argv[1], "rb") : NULL;
	if (!file)
		return 2;
	for (int x = 0; x < FRAMES; x++)
	{
		FRAME* f = &frames[x];
		if (fread(&f->header, sizeof(f->header), 1, file) != 1)
			return 2;
		for (int p = 0; p < 2; p++)
		{
			f->data[p] = calloc(1, f->header.size[p] + 64ull);
			if (!f->data[p] || (fread(f->data[p], 1, f->header.size[p], file) != f->header.size[p]))
				return 2;
		}
	}
	fclose(file);
	HANDLE thread = CreateThread(NULL, 0, session, NULL, 0, NULL);
	if (!thread || (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0) || (grown < -1000.0))
		return 1;
	CloseHandle(thread);
	printf("%d pictures: memory changed by %.1f MiB, limit %.0f\n", 2 * FRAMES * ROUNDS, grown,
	       LIMIT_MIB);
	return (grown <= LIMIT_MIB) ? 0 : 1;
}
