/* The tables of one level, compiled for the Foenix F256 on their own (oscar64
 * -dX2_LEVEL=n): the program does not hold them, it loads them from the SD card with
 * the level.  tools/make_sd.py takes the tables out of the PGZ this makes and puts them
 * in the level's file; the program part of the PGZ is an empty main and is dropped.
 *
 * Everything is compiled for MMU slot 5, where the program reads it (gen_layout.h):
 *   the main block   the level's struct at a fixed place, the main program's sprite
 *                    frames at another, then the level's own tables
 *   the paths block  attack waves and flight paths, at an address of its own that reads
 *                    the same through the slot */
#include <stdint.h>

#pragma region(main, 0x0280, 0x1000, , , {code, data, bss, heap, stack})
#pragma heapsize(0)
#pragma stacksize(64)

#include "x2_formats.h"
#include "gen_layout.h"

/* "packed": otherwise oscar64 moves an array of up to 256 bytes that would cross a page
 * to the next page with 16-bit arithmetic, which throws it out of a region above 64 KB. */
#pragma section(x2lv_head, 0, , , packed)
#pragma region(x2lv_head, X2_MAIN_HEAD_ADDR, X2_MAIN_HEAD_END, , , {x2lv_head})
#pragma section(x2lv_frames, 0, , , packed)
#pragma region(x2lv_frames, X2_MAIN_FRAMES_ADDR, X2_MAIN_FRAMES_END, , , {x2lv_frames})
#pragma section(x2lv_main, 0, , , packed)
#pragma region(x2lv_main, X2_MAIN_REST_ADDR, X2_MAIN_REST_END, , , {x2lv_main})
#pragma section(x2lv_paths, 0, , , packed)
#pragma region(x2lv_paths, X2_PATHS_LINK_ADDR, X2_PATHS_LINK_END, , , {x2lv_paths})

#define X2_BANKED_TABLES
#include "gen_common.h"
#if X2_LEVEL == 1
#include "gen_data1.h"
#elif X2_LEVEL == 2
#include "gen_data2.h"
#elif X2_LEVEL == 3
#include "gen_data3.h"
#elif X2_LEVEL == 4
#include "gen_data4.h"
#else
#include "gen_data5.h"
#endif

int main(void)
{
	return 0;
}
