/* avc444_memory FILE WIDTH HEIGHT FRAMES
 *
 * Decodes the AVC444 v1 part of a clip over and over on a thread of its own, as a session does for
 * hours, and fails if the memory of the process keeps growing. The footprint is what the process
 * uses. The resident size, which tools show as RSS, also has pages that are free but were not taken
 * back yet. */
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

#define MAX_FRAMES 16
#define PICTURES 1200
#define LIMIT_MIB 48.0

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

typedef struct
{
	double resident;
	double footprint;
} MEMORY;

static FRAME frames[MAX_FRAMES];
static UINT32 width;
static UINT32 height;
static UINT32 count;
static MEMORY before;
static MEMORY after;
static BOOL finished;

static MEMORY memory(void)
{
	MEMORY m = { -1.0, -1.0 };
#if defined(__APPLE__)
	task_vm_info_data_t info;
	mach_msg_type_number_t size = TASK_VM_INFO_COUNT;
	if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &size) == KERN_SUCCESS)
	{
		m.resident = (double)info.resident_size / 1048576.0;
		m.footprint = (double)info.phys_footprint / 1048576.0;
	}
#else
	unsigned long total = 0;
	unsigned long resident = 0;
	FILE* file = fopen("/proc/self/statm", "r");
	if (file && (fscanf(file, "%lu %lu", &total, &resident) == 2))
		m.resident = (double)resident * (double)sysconf(_SC_PAGESIZE) / 1048576.0;
	m.footprint = m.resident;
	if (file)
		fclose(file);
#endif
	return m;
}

static DWORD WINAPI session(LPVOID arg)
{
	(void)arg;
	const RECTANGLE_16 full = { 0, 0, (UINT16)width, (UINT16)height };
	BYTE* image = calloc(height, width * 4ull);
	H264_CONTEXT* h264 = h264_context_new(FALSE);
	if (!image || !h264 || !h264_context_reset(h264, width, height))
		return 1;
	const UINT32 warmup = PICTURES / 10;
	for (UINT32 x = 0; x < (PICTURES + warmup) / 2; x++)
	{
		if (x == warmup / 2)
			before = memory();
		const FRAME* f = &frames[x % count];
		if (avc444_decompress(h264, (BYTE)f->header.op, &full, 1, f->data[0], f->header.size[0],
		                      &full, 1, f->data[1], f->header.size[1], image, PIXEL_FORMAT_BGRX32,
		                      width * 4, width, height, RDPGFX_CODECID_AVC444) < 0)
			return 1;
	}
	after = memory();
	finished = TRUE;
	h264_context_free(h264);
	free(image);
	return 0;
}

int main(int argc, char* argv[])
{
	FILE* file = (argc == 5) ? fopen(argv[1], "rb") : NULL;
	if (!file)
		return 2;
	width = (UINT32)strtoul(argv[2], NULL, 10);
	height = (UINT32)strtoul(argv[3], NULL, 10);
	count = (UINT32)strtoul(argv[4], NULL, 10);
	if ((count == 0) || (count > MAX_FRAMES))
		return 2;
	for (UINT32 x = 0; x < count; x++)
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
	if (!thread || (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0) || !finished)
		return 1;
	CloseHandle(thread);
	printf("%d pictures of %ux%u: resident %.0f -> %.0f MiB, footprint %.0f -> %.0f MiB\n",
	       PICTURES, width, height, before.resident, after.resident, before.footprint,
	       after.footprint);
	return (after.footprint - before.footprint <= LIMIT_MIB) ? 0 : 1;
}
