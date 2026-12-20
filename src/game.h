/* Portable game core: state and one fixed-rate tick. */
#ifndef X2_GAME_H
#define X2_GAME_H

#include <stdint.h>

#define X2_SHIP_BOX        14    /* collision silhouette starts 14 pixels up and left of the ship position */
#define X2_SHIP_MASK_ROWS  25
#define X2_SHIP_MIN_X      14
#define X2_SHIP_MAX_X      302   /* silhouette is 32 wide: 302 - 14 + 32 = 320 */
#define X2_SHIP_MIN_Y      14
#define X2_SHIP_MAX_Y      180
#define X2_SHIP_SPEED      4     /* pixels per tick, provisional */

struct x2_game_state
{
	uint16_t scroll_y;        /* map pixel row at the top of the screen; counts down to 0 */
	int16_t  ship_x, ship_y;  /* ship position (its sprite hotspot) in screen pixels */
};

extern struct x2_game_state x2_game;

void    game_start_level(uint8_t level);
void    game_tick(uint8_t pad);
uint8_t game_ship_hits_background(int16_t x, int16_t y);

#endif
