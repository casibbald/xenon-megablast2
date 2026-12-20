/* Data formats recovered from the Atari ST original (see docs/REVERSE_ENGINEERING.md).
 * All multi-byte values in the original files are big-endian. */
#ifndef X2_FORMATS_H
#define X2_FORMATS_H

#define X2_MAP_COLUMNS   20      /* tiles per map row (20 x 16 = 320 pixels) */
#define X2_MAP_ROWS      300     /* rows per level; play starts at the last row */
#define X2_TILE_SIZE     16
#define X2_VIEW_ROWS     12      /* visible tile rows */
#define X2_STAR_COUNT    48      /* 4 parallax layers of 12 */
#define X2_LEVELS        5

/* A map word: 0 = empty, bit 15 = masked tile, low 15 bits * 16 = offset from tile base */
#define X2_TILE_EMPTY       0x0000u
#define X2_TILE_MASKED      0x8000u
#define X2_TILE_OFFSET(w)   (((unsigned long)((w) & 0x7fffu)) << 4)

/* Sprite frame header; followed by height rows of ((width - 1) / 16 + 1) groups of
 * five words: plane 0..3, mask (mask bit set = transparent). */
struct x2_sprite_header
{
	int hot_x, hot_y;        /* subtracted from the object position before drawing */
	int width;               /* pixels */
	int height_minus_1;
};

/* One entry of the generated frame tables (gen_levelN.h): where the converted sprite
 * cell sits in its sprite block and how it is placed. */
struct x2_frame
{
	unsigned long offset;    /* byte offset of the cell inside the sprite block */
	unsigned char cell;      /* 8, 16, 24 or 32; 0 = larger than one hardware sprite */
	int hot_x, hot_y;
	unsigned char width, height;
};

#endif
