/* A test for the real machine: does Vicky's DMA stop the CPU for good?
 *
 * It fills and copies small rectangles as the front end does, without end, with the kernel's interrupts running,
 * and counts the rounds on the screen, in hex.  When the count stands still, the CPU has stopped.
 *   -dDMA_WAY=0  the DMA started like any other register       (F256K2, kernel of 19/02/25: stopped at round $219)
 *   -dDMA_WAY=1  interrupts held off and six NOPs, as f256lib's dma2dFill() has it   (the same: at round 1)
 *   -dDMA_WAY=2  no DMA: the CPU copies as src/f256k_main.c does, through slots 5 and 7; what it wrote is checked,
 *                and mistakes are counted beside the rounds (then: a byte read back, what it should be, and one that should be 00) */
#include "f256lib.h"

#ifndef DMA_WAY
#define DMA_WAY 1
#endif

static byte sink[16];

#if DMA_WAY == 2
#include "f256k_draw.c"
#else

static void run(byte mode)
{
#if DMA_WAY == 1
	__asm volatile { sei }
#endif
	POKE(DMA_CTRL, mode | DMA_CTRL_START);
#if DMA_WAY == 1
	__asm volatile { nop }
	__asm volatile { nop }
	__asm volatile { nop }
	__asm volatile { nop }
	__asm volatile { nop }
	__asm volatile { nop }
#endif
	while (PEEK(DMA_STATUS) & DMA_STAT_BUSY)
		;
	POKE(DMA_CTRL, 0);
#if DMA_WAY == 1
	__asm volatile { cli }
#endif
}

static void copy(uint32_t from, uint32_t to, uint16_t w, uint16_t h)
{
	POKE(DMA_CTRL, DMA_CTRL_2D | DMA_CTRL_ENABLE);
	POKEA(DMA_SRC_ADDR, from);
	POKEA(DMA_DST_ADDR, to);
	POKEW(DMA_WIDTH, w);
	POKEW(DMA_HEIGHT, h);
	POKEW(DMA_STRIDE_SRC, 320);
	POKEW(DMA_STRIDE_DST, 320);
	run(DMA_CTRL_2D | DMA_CTRL_ENABLE);
}

static void fill(uint32_t to, uint16_t w, uint16_t h)
{
	POKE(DMA_CTRL, DMA_CTRL_2D | DMA_CTRL_FILL | DMA_CTRL_ENABLE);
	POKE(DMA_FILL_VAL, 0);
	POKEA(DMA_DST_ADDR, to);
	POKEW(DMA_WIDTH, w);
	POKEW(DMA_HEIGHT, h);
	POKEW(DMA_STRIDE_DST, 320);
	run(DMA_CTRL_2D | DMA_CTRL_FILL | DMA_CTRL_ENABLE);
}

#endif

#if DMA_WAY == 2
static void copy(uint32_t from, uint32_t to, uint16_t w, uint16_t h) { copy_rows(from, to, w, h, 320, 320); }
static void fill(uint32_t to, uint16_t w, uint16_t h) { fill_rows(to, w, h, 320, 0); }
#endif

int main(int argc, char *argv[])
{
	static const char digits[] = "0123456789ABCDEF";
	uint32_t count = 0, from, to;
	byte i, k, bad = 0, got, want, below;

	textPrint("\n\n\nDMA test, way ");
	#if DMA_WAY == 0
	textPrint("0: DMA as the game did it");
#elif DMA_WAY == 1
	textPrint("1: DMA, interrupts held off, NOPs");
#else
	textPrint("2: no DMA, and what was written is checked");
	for (i = 0; i < 160; i++)
		for (k = 0; k < 22; k++)
			FAR_POKE(0x72c00ul + (uint16_t)k * 320 + i * 2, (byte)(i ^ (k * 7)) | 1);
#endif
	textPrint("\n\nRounds (24 rectangles each), in hex:\n\n");
	for (;;)
	{
		fill(0x60000ul, 320, 200);
		from = 0x72c00ul;                     /* (worked out from i in the call, oscar64 put `to` at $50000) */
		to = 0x60000ul;
		for (i = 0; i < 20; i++)
		{
			copy(from, to, 16, 22);
			from += 16;
			to += 16;
			sink[i & 15] = i;
		}
		for (i = 0; i < 3; i++)
			copy(0x60000ul, 0x68000ul, 100, 7);
#if DMA_WAY == 2
		i = (byte)count % 160;
		k = (byte)(count >> 3) % 22;
		got = FAR_PEEK(0x60000ul + (uint16_t)k * 320 + i * 2);
		want = FAR_PEEK(0x72c00ul + (uint16_t)k * 320 + i * 2);
		below = FAR_PEEK(0x60000ul + 30u * 320 + i);
		if (got != want)
			bad++;
		if (!want)
			bad++;
		if (below)
			bad++;
		POKE(MMU_IO_CTRL, 2);
		POKE(0xc000 + 80 * 12 + 20, digits[got >> 4]);
		POKE(0xc000 + 80 * 12 + 21, digits[got & 15]);
		POKE(0xc000 + 80 * 12 + 23, digits[want >> 4]);
		POKE(0xc000 + 80 * 12 + 24, digits[want & 15]);
		POKE(0xc000 + 80 * 12 + 26, digits[below >> 4]);
		POKE(0xc000 + 80 * 12 + 27, digits[below & 15]);
		POKE(0xc000 + 80 * 12 + 10, digits[bad >> 4]);
		POKE(0xc000 + 80 * 12 + 11, digits[bad & 15]);
		POKE(MMU_IO_CTRL, 0);
#endif
		count++;
		POKE(MMU_IO_CTRL, 2);
		for (k = 0; k < 6; k++)
			POKE(0xc000 + 80 * 12 + 5 - k, digits[(byte)(count >> (k * 4)) & 15]);
		POKE(MMU_IO_CTRL, 0);
		if (!(count & 15))
			kernelNextEvent();
	}
	return 0;
}
