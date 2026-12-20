/* What this F256 can do for the port, shown on the screen:
 *   1. read a file from the SD card through the kernel (the game's own xenon2.pgz, which
 *      has to be on the card), counting its bytes;
 *   2. find writable memory in the expansion slot - the 256 KB RAM cartridge, MMU blocks
 *      $80-$9F - by mapping each block into slot 5 and writing to it (what was there is
 *      put back).
 * Build with "make probe", copy build/probe.pgz to the card and run it ("/- probe.pgz"),
 * or drop it on an emulator.  The results are also left in probe_result. */
#include "f256lib.h"

#define PROBE_FILE   "xenon2.pgz"
#define SLOT5        ((volatile byte *)0xa000)
#define FIRST_BLOCK  0x80
#define LAST_BLOCK   0x9f

struct probe
{
	byte     done;         /* 1 once every test has run */
	byte     opened;       /* the file could be opened */
	uint32_t bytes;        /* bytes read from it */
	byte     first;        /* its first byte: 'Z' for a PGZ */
	byte     blocks;       /* expansion blocks that kept what was written to them */
	byte     distinct;     /* and of those, how many are memory of their own */
};
struct probe probe_result;

static byte buffer[255];

static void read_file(void)
{
	uint8_t *fd = fileOpen(PROBE_FILE, "r");
	int16_t n;

	if (!fd)
		return;
	probe_result.opened = 1;
	for (;;)
	{
		n = fileRead(buffer, 1, sizeof(buffer), fd);
		if (n <= 0)
			break;
		if (probe_result.bytes == 0)
			probe_result.first = buffer[0];
		probe_result.bytes += (uint16_t)n;
	}
	fileClose(fd);
}

static void probe_expansion(void)
{
	static byte kept[LAST_BLOCK - FIRST_BLOCK + 1];
	byte block, i;

	for (block = FIRST_BLOCK; block <= LAST_BLOCK; block++)    /* write a different value to each */
	{
		POKE(MMU_MEM_BANK_5, block);
		kept[block - FIRST_BLOCK] = SLOT5[1];
		SLOT5[1] = block ^ 0xa5;
	}
	for (block = FIRST_BLOCK; block <= LAST_BLOCK; block++)    /* is each value still there? */
	{
		POKE(MMU_MEM_BANK_5, block);
		i = SLOT5[1];
		if (i == (byte)(block ^ 0xa5))
			probe_result.distinct++;
		SLOT5[1] = 0x3c;
		if (SLOT5[1] == 0x3c)
			probe_result.blocks++;
	}
	for (block = LAST_BLOCK; block >= FIRST_BLOCK; block--)     /* put back what was there */
	{
		POKE(MMU_MEM_BANK_5, block);
		SLOT5[1] = kept[block - FIRST_BLOCK];
	}
	POKE(MMU_MEM_BANK_5, 5);
}

int main(int argc, char *argv[])
{
	(void)argc;
	(void)argv;
	textClear();
	textPrint("Xenon 2 port - what this machine offers\n\nSD card: reading " PROBE_FILE " ...\n");
	read_file();
	if (!probe_result.opened)
		textPrint("  could not be opened\n");
	else
	{
		textPrint("  bytes read: ");
		textPrintUInt(probe_result.bytes);
		textPrint(probe_result.first == 'Z' ? "  (a PGZ)\n" : "  (not a PGZ?)\n");
	}
	textPrint("\nExpansion memory, blocks $80-$9F:\n");
	probe_expansion();
	textPrint("  blocks that can be written: ");
	textPrintUInt(probe_result.blocks);
	textPrint(" of 32, separate: ");
	textPrintUInt(probe_result.distinct);
	textPrint(probe_result.blocks == 32 && probe_result.distinct == 32 ? "\n  a 256 KB RAM cartridge is fitted\n"
	          : probe_result.blocks ? "\n  some memory, but not a whole RAM cartridge\n"
	          : "\n  no RAM cartridge (or a ROM one)\n");
	probe_result.done = 1;
	for (;;)
		kernelNextEvent();
	return 0;
}
