/* Rectangles of pixels, drawn by the CPU: the routines of src/f256k_main.c, for f256k_dma.c.
 *
 * What is read is seen through slot 5, whose tables are put back afterwards; what is written through slot 7,
 * where the kernel is, so interrupts wait for the length of a line. */
#define PIC_BLOCK       0x2000u
#define PIC_PIECE       240      /* the most a line routine takes at once */

__zeropage byte *pic_s, *pic_d;
static byte pic_n, pic_block;    /* bytes to write, and the block they go to */
static byte fill_with;

/* From pic_s to pic_d (in slot 7), pic_n bytes, not none. */
static void line_copy(void)
{
	byte kernel = PEEK(MMU_MEM_BANK_7);

	__asm volatile { sei }
	POKE(MMU_MEM_BANK_7, pic_block);
	__asm volatile
	{
		ldy #0
		lda pic_n
		and #7
		beq cm
		tax
	cs:	lda (pic_s), y
		sta (pic_d), y
		iny
		dex
		bne cs
	cm:	lda pic_n
		lsr
		lsr
		lsr
		beq ce
		tax
	cl:	lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		lda (pic_s), y
		sta (pic_d), y
		iny
		dex
		bne cl
	ce:
	}
	POKE(MMU_MEM_BANK_7, kernel);
	__asm volatile { cli }
}

static void line_fill(void)
{
	byte kernel = PEEK(MMU_MEM_BANK_7);

	__asm volatile { sei }
	POKE(MMU_MEM_BANK_7, pic_block);
	__asm volatile
	{
		ldy pic_n
		lda fill_with
		jmp fb
	fl:	sta (pic_d), y
	fb:	dey
		bne fl
		sta (pic_d), y
	}
	POKE(MMU_MEM_BANK_7, kernel);
	__asm volatile { cli }
}

/* `copy`: rectangles from one place to another; otherwise one is filled. */
static void pic_rows(byte copy, uint32_t from, uint32_t to, uint16_t width, uint16_t height, uint16_t from_stride, uint16_t to_stride)
{
	byte sb = (byte)(from >> 13), db = (byte)(to >> 13), slot = PEEK(MMU_MEM_BANK_5), b;
	uint16_t so = (uint16_t)from & (PIC_BLOCK - 1), d = (uint16_t)to & (PIC_BLOCK - 1), left, s, t, n;

	if (!width)
		return;
	for (; height; height--)
	{
		s = so;
		t = d;
		b = sb;
		pic_block = db;
		for (left = width; left; left -= n)
		{
			if (s >= PIC_BLOCK)
			{
				s -= PIC_BLOCK;
				b++;
			}
			if (t >= PIC_BLOCK)
			{
				t -= PIC_BLOCK;
				pic_block++;
			}
			n = left < PIC_PIECE ? left : PIC_PIECE;
			if (n > PIC_BLOCK - t)
				n = PIC_BLOCK - t;
			if (copy && n > PIC_BLOCK - s)
				n = PIC_BLOCK - s;
			pic_n = (byte)n;
			pic_d = (byte *)(0xe000u + t);
			if (copy)
			{
				POKE(MMU_MEM_BANK_5, b);
				pic_s = (byte *)(0xa000u + s);
				line_copy();
				s += n;
			}
			else
				line_fill();
			t += n;
		}
		so += from_stride;
		if (so >= PIC_BLOCK)
		{
			so -= PIC_BLOCK;
			sb++;
		}
		d += to_stride;
		if (d >= PIC_BLOCK)
		{
			d -= PIC_BLOCK;
			db++;
		}
	}
	POKE(MMU_MEM_BANK_5, slot);
}

static void copy_rows(uint32_t from, uint32_t to, uint16_t width, uint16_t height, uint16_t from_stride, uint16_t to_stride)
{
	pic_rows(1, from, to, width, height, from_stride, to_stride);
}

static void fill_rows(uint32_t to, uint16_t width, uint16_t height, uint16_t stride, byte colour)
{
	fill_with = colour;
	pic_rows(0, 0, to, width, height, 0, stride);
}
