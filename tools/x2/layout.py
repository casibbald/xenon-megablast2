"""Where everything lives on the F256 (512 KB of RAM is enough; nothing is above $7FFFF),
and what the files on the SD card are called.  One layout for every level: each region
is as big as the level that needs most of it, and the tools refuse data that does not
fit.  src/gen_layout.h is written from this.

The program itself is the low 64 KB: $0280-$9FFF in MMU slots 0-4, with slot 5
($A000-$BFFF) a window on one 8 KB block at a time - a block of tables, or the front
end's code in RAM block 5.

    $10000  tiles of the level           11 blocks   (two Vicky tile sets: $10000, $20000)
            (before the first level: the intro's pictures, and at $1A000 its code)
    $26000  the level's map, and at $29000 the small second map of the end creature
    $2A000  the level's sprites          13 blocks
    $44000  the sprites every level uses  9 blocks
    $56000  tables: main, paths, solid    3 blocks, one at a time in slot 5
    $5C000  the level's map as it was loaded (play changes the one at $26000)
    $60000  the front end's picture      320 x 240
    $72C00  big font, small font, logo
    $7B700  work space of the front end
"""
BLOCK = 0x2000
RAM_END = 0x80000

TILES_ADDR, TILES_SIZE = 0x10000, 11 * BLOCK
MAP_ADDR, MAP_SIZE = 0x26000, 300 * 20 * 2
BLOCK_MAP_ADDR = 0x29000
LEVEL_SPRITES_ADDR, LEVEL_SPRITES_SIZE = 0x2A000, 8 * BLOCK
ARMS_CODE_ADDR = 0x3A000                    # the weapons' code (src/arms.c): reads as $A000 through the slot; loaded with x2game.bin
                                            # ($3C000: a block to spare)
MUSIC_ADDR, MUSIC_SIZE = 0x3E000, 3 * BLOCK                # the tune's three tracks (tools/x2/sound.py), loaded with the front end
MAIN_SPRITES_ADDR, MAIN_SPRITES_SIZE = 0x44000, 9 * BLOCK   # grows with the weapons the game gets
TABLES_MAIN_ADDR, TABLES_PATHS_ADDR, TABLES_SOLID_ADDR = 0x56000, 0x58000, 0x5A000
MAP_COPY_ADDR = 0x5C000                     # 12,000 bytes; the rest of its two blocks is free
FRONT_BITMAP_ADDR = 0x60000                 # 320 x 240, one byte a pixel
FRONT_FONT_ADDR, FRONT_SMALL_ADDR, FRONT_LOGO_ADDR = 0x72C00, 0x76500, 0x78B00
FRONT_STRIP_ADDR, FRONT_TEMP_ADDR = 0x7B700, 0x7D300
FRONT_CODE_ADDR = 0xA000                    # RAM block 5

# The intro runs before anything else is loaded, so it has the levels' memory to itself:
# its code is a block of the program that reads through slot 5 like the tables (it is
# overwritten by the first level's tiles, by which time it is never wanted again), and
# its pictures are either side of that.
INTRO_FONT_ADDR = 0x10000                   # 28 glyphs of 16 x 16
INTRO_SMALL_ADDR = 0x11C00                  # the four logos as they are scaled, one after another
INTRO_CODE_ADDR = 0x1A000
INTRO_FULL_ADDR = 0x1C000                   # the four logos at full size
INTRO_PICTURE_ADDR = 0x24000                # 320 x 94
INTRO_LOGO_SIZES = ((64, 133), (80, 103), (80, 81), (96, 75))

# The shop is loaded over the level's tiles, which are read again from the level's file
# when it is left: its code is a block read through slot 5, its pictures fill the rest,
# and its screen goes straight into the front end's picture.  The shopkeeper's window is
# kept in the front end's work space while his doors are over it.
SHOP_CODE_ADDR = 0x1A000
SHOP_LINK_ADDR = 0x2A000                    # what oscar64 links it for: the intro has $1A000; it reads the same through the slot
FRONT_TOP = 20                              # the picture's 200 lines are in the middle of the display's 240
SHOP_DATA = ((0x10000, 0x1A000), (0x1C000, 0x26000), (FRONT_STRIP_ADDR, FRONT_TEMP_ADDR))   # the last: the front end's strip, idle meanwhile
SHOP_NOISE_ROWS = 60                        # rows of interference to take 28 from
SHOP_WINDOW = 96 * 96

TABLES_SLOT = 5
SLOT_ADDR = TABLES_SLOT * BLOCK             # $A000: where a table block is read

# The main block: what the level's tables are compiled to (src/f256k_level.c).  The
# program finds the first two at these places; everything else through the first.
MAIN_HEAD, MAIN_HEAD_SIZE = SLOT_ADDR, 0x80             # struct x2_level_data
MAIN_FRAMES, MAIN_FRAMES_SIZE = SLOT_ADDR + 0x80, 0xC80  # x2_main_frames: room for 213
MAIN_REST = SLOT_ADDR + 0xD00                           # the level's own tables
# The paths block is compiled at an address of its own that reads the same through the
# slot (oscar64 keeps the low 16 bits of an address for pointers).
PATHS_LINK = 0x10000 + SLOT_ADDR
# The solid block is plain bytes at fixed places.
SOLID_SHIP_MASK = SLOT_ADDR                 # 25 rows x 4 bytes
SOLID_PALETTE = SLOT_ADDR + 0x80            # 17 x 4 bytes: blue, green, red, alpha
SOLID_INDEX, SOLID_INDEX_SIZE = SLOT_ADDR + 0x100, 0x200    # a byte per tile: which mask
SOLID_MASKS = SLOT_ADDR + 0x300             # 32 bytes each

# Files on the SD card, beside xenon2.pgz.
FILE_INTRO = "x2intro.bin"                  # the intro's font, logos and title picture
FILE_FRONT = "x2front.bin"                  # fonts and logo of the front end
FILE_GAME = "x2game.bin"                    # the sprites every level uses
FILE_LEVEL = "x2lev%d.bin"                  # tiles, map, sprites and tables of a level
FILE_SHOP = "x2shop.bin"                    # the shop: its code, its screen and what moves on it
PACK_MAGIC = b"X2P1"


def check():
    """Nothing overlaps and nothing is beyond 512 KB."""
    spans = sorted([
        (TILES_ADDR, TILES_SIZE, "tiles"), (MAP_ADDR, MAP_SIZE, "map"), (BLOCK_MAP_ADDR, 22 * 28 * 2, "block map"),
        (LEVEL_SPRITES_ADDR, LEVEL_SPRITES_SIZE, "level sprites"), (ARMS_CODE_ADDR, BLOCK, "weapons code"), (MUSIC_ADDR, MUSIC_SIZE, "music"),
        (MAIN_SPRITES_ADDR, MAIN_SPRITES_SIZE, "main sprites"),
        (TABLES_MAIN_ADDR, BLOCK, "main tables"), (TABLES_PATHS_ADDR, BLOCK, "paths tables"),
        (TABLES_SOLID_ADDR, BLOCK, "solid tables"), (MAP_COPY_ADDR, MAP_SIZE, "map copy"),
        (FRONT_BITMAP_ADDR, 320 * 240, "picture"),
        (FRONT_FONT_ADDR, 41 * 16 * 22, "font"), (FRONT_SMALL_ADDR, 38 * 16 * 16, "small font"),
        (FRONT_LOGO_ADDR, 208 * 54, "logo"), (FRONT_STRIP_ADDR, 320 * 22, "strip"), (FRONT_TEMP_ADDR, 208 * 54, "temp")])
    for (a, n, name), (b, _, other) in zip(spans, spans[1:]):
        if a + n > b:
            raise ValueError(f"layout: {name} at 0x{a:x} runs into {other} at 0x{b:x}")
    a, n, name = spans[-1]
    if a + n > RAM_END:
        raise ValueError(f"layout: {name} ends beyond 512 KB")
    logos = sum(w * h for w, h in INTRO_LOGO_SIZES)
    if (INTRO_FONT_ADDR + 28 * 256 > INTRO_SMALL_ADDR or INTRO_SMALL_ADDR + logos > INTRO_CODE_ADDR
            or INTRO_CODE_ADDR + BLOCK > INTRO_FULL_ADDR or INTRO_FULL_ADDR + logos > INTRO_PICTURE_ADDR
            or INTRO_PICTURE_ADDR + 320 * 94 > TABLES_MAIN_ADDR or INTRO_CODE_ADDR % 0x10000 != SLOT_ADDR):
        raise ValueError("layout: the intro's pieces do not fit")
    if (SHOP_CODE_ADDR % 0x10000 != SLOT_ADDR or SHOP_LINK_ADDR % 0x10000 != SLOT_ADDR or SHOP_LINK_ADDR == INTRO_CODE_ADDR or SHOP_DATA[0][0] < TILES_ADDR or SHOP_DATA[0][1] > SHOP_CODE_ADDR
            or SHOP_DATA[1][0] < SHOP_CODE_ADDR + BLOCK or SHOP_DATA[1][1] > TILES_ADDR + TILES_SIZE or SHOP_WINDOW > 208 * 54):
        raise ValueError("layout: the shop's pieces do not fit")
    if ARMS_CODE_ADDR % 0x10000 != SLOT_ADDR:
        raise ValueError("layout: the weapons' code does not read as the slot's address")
    for addr in (TABLES_MAIN_ADDR, TABLES_PATHS_ADDR, TABLES_SOLID_ADDR):
        if addr % BLOCK:
            raise ValueError("layout: a table block is not on a block boundary")


def write_header(path):
    check()
    d = lambda name, value, note="": f"#define {name:<26} {value}" + (f"   /* {note} */" if note else "")
    a = lambda v: f"0x{v:x}ul"
    lines = [
        "/* Generated by tools/export_assets.py from tools/x2/layout.py - do not edit, do not commit. */",
        "#ifndef X2_GEN_LAYOUT_H", "#define X2_GEN_LAYOUT_H", "",
        d("X2_TILES_ADDR", a(TILES_ADDR)), d("X2_MAP_ADDR", a(MAP_ADDR)),
        d("X2_MAP_COPY_ADDR", a(MAP_COPY_ADDR), "the map as loaded; copied to X2_MAP_ADDR when a level is entered"),
        d("X2_MAP_BYTES", MAP_SIZE),
        d("X2_BLOCK_MAP_ADDR", a(BLOCK_MAP_ADDR), "a small second tile map"),
        d("X2_LEVEL_SPRITES_ADDR", a(LEVEL_SPRITES_ADDR)), d("X2_MAIN_SPRITES_ADDR", a(MAIN_SPRITES_ADDR)),
        d("X2_MUSIC_ADDR", a(MUSIC_ADDR), "the tune's tracks (gen_sound.h)"), "",
        "/* read-only tables in 8 KB blocks, one at a time in an MMU slot (platform.h) */",
        d("X2_TABLES_SLOT", TABLES_SLOT),
        d("X2_TABLES_MAIN_BLOCK", f"0x{TABLES_MAIN_ADDR // BLOCK:x}"), d("X2_TABLES_PATHS_BLOCK", f"0x{TABLES_PATHS_ADDR // BLOCK:x}"),
        d("X2_TABLES_SOLID_BLOCK", f"0x{TABLES_SOLID_ADDR // BLOCK:x}"), d("X2_TABLES_FRONT_BLOCK", f"0x{FRONT_CODE_ADDR // BLOCK:x}"),
        "/* the main block, as src/f256k_level.c is compiled */",
        d("X2_MAIN_HEAD_ADDR", f"0x{MAIN_HEAD:x}", "struct x2_level_data"), d("X2_MAIN_HEAD_END", f"0x{MAIN_HEAD + MAIN_HEAD_SIZE:x}"),
        d("X2_MAIN_FRAMES_ADDR", f"0x{MAIN_FRAMES:x}", "x2_main_frames"), d("X2_MAIN_FRAMES_END", f"0x{MAIN_FRAMES + MAIN_FRAMES_SIZE:x}"),
        d("X2_MAIN_REST_ADDR", f"0x{MAIN_REST:x}"), d("X2_MAIN_REST_END", f"0x{SLOT_ADDR + BLOCK:x}"),
        d("X2_PATHS_LINK_ADDR", f"0x{PATHS_LINK:x}", "reads the same through the slot"), d("X2_PATHS_LINK_END", f"0x{PATHS_LINK + BLOCK:x}"),
        "/* the solid block: plain bytes */",
        d("X2_SOLID_SHIP_MASK", f"0x{SOLID_SHIP_MASK:x}"), d("X2_SOLID_PALETTE", f"0x{SOLID_PALETTE:x}", "17 x blue, green, red, alpha"),
        d("X2_SOLID_INDEX", f"0x{SOLID_INDEX:x}", "a byte per tile"), d("X2_SOLID_MASKS", f"0x{SOLID_MASKS:x}", "32 bytes each"), "",
        "/* the intro: its pictures are where a level's will be, its code is a block of the program */",
        d("X2_INTRO_FONT_ADDR", a(INTRO_FONT_ADDR)), d("X2_INTRO_SMALL_ADDR", a(INTRO_SMALL_ADDR), "the logos as they are scaled"),
        d("X2_INTRO_FULL_ADDR", a(INTRO_FULL_ADDR), "the logos at full size"), d("X2_INTRO_PICTURE_ADDR", a(INTRO_PICTURE_ADDR)),
        d("X2_INTRO_CODE_ADDR", f"0x{INTRO_CODE_ADDR:x}"), d("X2_INTRO_CODE_END", f"0x{INTRO_CODE_ADDR + BLOCK:x}"),
        d("X2_TABLES_INTRO_BLOCK", f"0x{INTRO_CODE_ADDR // BLOCK:x}"), "",
        d("X2_ARMS_CODE_ADDR", f"0x{ARMS_CODE_ADDR:x}", "the weapons' code"), d("X2_ARMS_CODE_END", f"0x{ARMS_CODE_ADDR + BLOCK:x}"),
        d("X2_TABLES_ARMS_BLOCK", f"0x{ARMS_CODE_ADDR // BLOCK:x}"), "",
        "/* the front end */",
        d("X2_FRONT_BITMAP_ADDR", a(FRONT_BITMAP_ADDR), "320 x 240, one byte a pixel"),
        d("X2_FRONT_FONT_ADDR", a(FRONT_FONT_ADDR)), d("X2_FRONT_SMALL_ADDR", a(FRONT_SMALL_ADDR)), d("X2_FRONT_LOGO_ADDR", a(FRONT_LOGO_ADDR)),
        d("X2_FRONT_STRIP_ADDR", a(FRONT_STRIP_ADDR), "work space: a line of text at full size"),
        d("X2_FRONT_TEMP_ADDR", a(FRONT_TEMP_ADDR), "work space: the rows of a picture being scaled"), "",
        "/* the shop: over the level's tiles, which are read again afterwards */",
        d("X2_SHOP_LINK_ADDR", f"0x{SHOP_LINK_ADDR:x}", "the address its code is linked for"), d("X2_SHOP_LINK_END", f"0x{SHOP_LINK_ADDR + BLOCK:x}"),
        d("X2_FRONT_TOP", FRONT_TOP, "display lines above the picture's 200"),
        d("X2_TABLES_SHOP_BLOCK", f"0x{SHOP_CODE_ADDR // BLOCK:x}"),
        d("X2_SHOP_WINDOW_ADDR", a(FRONT_TEMP_ADDR), "the shopkeeper's window, 96 x 96, while his doors are over it"), "",
        "/* files on the SD card, beside the program */",
        d("X2_FILE_INTRO", f'"{FILE_INTRO}"'), d("X2_FILE_FRONT", f'"{FILE_FRONT}"'), d("X2_FILE_GAME", f'"{FILE_GAME}"'),
        d("X2_FILE_LEVEL", f'"{FILE_LEVEL % 0}"', "the digit at X2_FILE_LEVEL_DIGIT is the level"),
        d("X2_FILE_LEVEL_DIGIT", FILE_LEVEL.index("%")), d("X2_FILE_SHOP", f'"{FILE_SHOP}"'),
        d("X2_PACK_MAGIC", '"' + PACK_MAGIC.decode() + '"'), "", "#endif"]
    with open(path, "w") as fh:
        fh.write("\n".join(lines) + "\n")
