/* Xenon 2 port - the front end: what the original shows before, between and after
 * play.  front.c is the sequence of screens, front_draw.c draws them (the boundary a
 * machine with a display of another kind would replace). */
#ifndef X2_FRONT_H
#define X2_FRONT_H

#include <stdint.h>

#define X2_STARS          48     /* $3D1DC */
#define X2_FRONT_ROWS     4      /* lines of big text that can be on screen together */
#define X2_FRONT_CREDITS  3      /* $8CAA: continues a game starts with */

extern uint8_t front_music;      /* $9FC: chosen on the select screen (there is no sound yet) */
extern uint8_t front_players;    /* $422: 1 or 2 (two-player play is not in the port yet) */
extern uint8_t front_credits;    /* $CF0 */

void    front_title(void);                           /* $82D2: logo, credits, high scores, until fire */
void    front_select(void);                          /* $8CAA: players and music */
void    front_loading(uint8_t level, uint8_t done);  /* $8C6C before a level is fetched, $8C94 after */
void    front_get_ready(void);                       /* $7622: waits for fire */
uint8_t front_game_end(uint32_t score);              /* $7C7C: high score, continue or game over; 1 = play on */
void    front_leave(void);                           /* back to the game's display */

/* front_draw.c.  Every frame draws everything it shows again, as the original does on
 * a screen it has just cleared; here nothing is cleared, and what a line or the logo
 * no longer covers is emptied.  A scale is 1..15 sixteenths, 16 or more full size,
 * 0 not there. */
void fd_clear(void);
void fd_clear_below(int16_t y);                      /* everything from that line down goes */
void fd_logo(uint8_t scale);                         /* $8152; at its place when full size ($7F44) */
void fd_text(uint8_t row, const char *text, int16_t line, uint8_t scale);   /* $803A, $7FF2: X2_FRONT_LINE characters */
void fd_small(const char *text, uint8_t count, int16_t x, int16_t y);       /* $1B1E, $8B8A */
void fd_star(int16_t x, int16_t y, uint8_t colour);  /* only where nothing is ($8628) */
void fd_stars_off(void);

/* Where the host build keeps its picture memory; a machine with a layout of its own
 * defines these before front_draw.c. */
#ifndef X2_FRONT_BITMAP_ADDR
#define X2_FRONT_BITMAP_ADDR 0x00000ul
#define X2_FRONT_FONT_ADDR   0x20000ul
#define X2_FRONT_SMALL_ADDR  0x28000ul
#define X2_FRONT_LOGO_ADDR   0x30000ul
#define X2_FRONT_STRIP_ADDR  0x38000ul
#define X2_FRONT_TEMP_ADDR   0x3c000ul
#endif
#ifndef X2_FRONT_TOP
#define X2_FRONT_TOP         0   /* picture rows above the original's 200 */
#endif
#define X2_FRONT_PITCH       320

#ifdef X2_TEST_FRONT             /* the host test is told of every call */
void test_fd(uint8_t what, uint8_t n, const char *text, int16_t x, int16_t y);
#define X2_FD_LOGO  1
#define X2_FD_TEXT  2
#define X2_FD_SMALL 3
#define X2_FD_STAR  4
#define FD_TRACE(what, n, text, x, y) test_fd(what, n, text, x, y)
#else
#define FD_TRACE(what, n, text, x, y)
#endif

#endif
