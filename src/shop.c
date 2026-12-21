/* Xenon 2 port - the shop ($10520).
 *
 * The screen: twenty monitors on the left that show what is for sale or what the ship
 * carries; top right the shopkeeper behind two doors; under him the window he talks in,
 * behind a shutter; bottom left the cash and the EXIT and SELL or BUY buttons.  The
 * stick moves a mark from monitor to monitor and on to the buttons; fire on a monitor
 * asks about it, fire on it again or on SELL / BUY does the deal.
 *
 * The original clears nothing: it draws monitors, shopkeeper and doors again for every
 * frame.  Here the screen is a picture (pic.h) that comes loaded with everything that
 * stands still; what changes is copied into it when it changes, and what has to lie
 * over other things - the goods on the monitors, his hand, the edges of his doors - are
 * sprites (platform.h).  A frame is as long as one of the game's ticks ($28D4). */
#include "shop.h"
#include "game.h"
#include "pic.h"
#include "platform.h"
#include "sound.h"
#include "gen_shop.h"

#define SH_SLOTS     20
#define SH_COVERED   (-9)        /* $FFF7: a monitor with its cover down */
#define SH_TEXT_X    215         /* the window he talks in */
#define SH_TEXT_Y    114
#define SH_WIN_X     215         /* his own window: 96 x 96 */
#define SH_WIN_Y     9
#define SH_WIN_END   104
#define SH_FACE_X    245         /* where his eyelids and eyebrows are */
#define SH_FACE_Y    35
#define SH_FACE_W    36
#define SH_FACE_H    21
#define SH_HAND      20          /* sprites: after the monitors' */
#define SH_EDGE      21          /* twelve halves of the doors' edges */
#define SH_NONE      0xffu
#ifndef X2_SHOP_WINDOW_ADDR      /* a machine with a layout of its own defines it first */
#define X2_SHOP_WINDOW_ADDR X2_FRONT_TEMP_ADDR
#endif

struct sh_slot
{
	int16_t state;               /* +0: -9 covered .. 0 nothing but interference; above: ticks until it flickers again */
	uint8_t item;                /* +6: 0 nothing, an item, X2_SHOP_OUT_OF_STOCK or X2_SHOP_MORE */
	uint8_t level;               /* of a weapon the ship carries, */
	uint8_t place;               /* and where on the ship it is */
	uint8_t at;                  /* where in x2_shop_anims its picture is */
	uint8_t on;                  /* what the screen has there: 0 interference, 1 a monitor that is on, 2 the cover */
};

static struct sh_slot sh_tv[SH_SLOTS] = {{0}};   /* (a variable named as its struct stops oscar64 dead; a first value keeps it in the shop's block) */
static uint16_t sh_seed;
static uint8_t sh_open, sh_shut;             /* $4EC, $4EE: how far his doors and the shutter are closed */
static uint8_t sh_top, sh_bottom;            /* the lines of his window that show between the doors */
static uint8_t sh_talking, sh_asleep, sh_wink, sh_brow;   /* $4F0, $11789, $1178A, $1178B */
static uint8_t sh_mouth, sh_face, sh_light[7];
static uint8_t sh_selling, sh_page;          /* $11788, $10B16 */
static uint8_t sh_col, sh_row;               /* $4F2, $4F4: the mark; row 4 is the buttons */
static uint8_t sh_text_col, sh_text_y;       /* $4F6 in 4 pixels, $4F8 */
static uint8_t sh_pad, sh_fire, sh_repeat;   /* $A00, $A01, $11644 */
static int16_t sh_offer;                     /* $114A8: the price named, -1 = none */
static uint8_t sh_asked, sh_chosen, sh_last; /* the monitor fire was pressed on; $114AA: the one the price is for; $10C84 */
static char sh_words[X2_SHOP_LONGEST + 1] = {0};   /* what he is saying */

static uint8_t sh_random(void)
{
	sh_seed ^= sh_seed << 7;
	sh_seed ^= sh_seed >> 9;
	sh_seed ^= sh_seed << 8;
	return (uint8_t)sh_seed;
}

static uint8_t sh_rarely(void)               /* $11EB8: once in 64 */
{
	return !(sh_random() & 0x3f);
}

static void sh_put(uint32_t from, int16_t x, int16_t y, uint8_t w, uint8_t h)
{
	plat_pic_copy(from, pic_at(x, y), w, h, w, X2_FRONT_PITCH);
}

/* Into his window: only between the doors. */
static void sh_show(uint32_t from, int16_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t stride)
{
	uint8_t a = y, b = y + h;

	if (a < sh_top)
		a = sh_top;
	if (b > sh_bottom + 1)
		b = sh_bottom + 1;
	if (b > a)
		plat_pic_copy(from + (uint16_t)(a - y) * stride, pic_at(x, a), w, b - a, stride, X2_FRONT_PITCH);
}

static void sh_window(uint8_t x, uint8_t y, uint8_t w, uint8_t h)      /* as it is with nothing moving */
{
	sh_show(X2_SHOP_WINDOW_ADDR + (uint16_t)(y - SH_WIN_Y) * 96 + (x - SH_WIN_X), x, y, w, h, 96);
}

/* ---- the monitors ---- */
static int16_t sh_slot_x(uint8_t i) { return 4 + 41 * (i % 5); }
static int16_t sh_slot_y(uint8_t i) { return 4 + 41 * (i / 5); }

static void sh_set(uint8_t i, uint8_t item, uint8_t level)
{
	sh_tv[i].item = item;
	sh_tv[i].level = level;
	if (item)
		sh_tv[i].at = x2_shop_anim_start[item - 1];
}

/* $11FA8: a monitor with something on it flickers every 20 to 275 frames. */
static void sh_timers(void)
{
	uint8_t i;

	for (i = 0; i < SH_SLOTS; i++)
		if (!sh_tv[i].item)
			sh_tv[i].state = 0;
		else if (--sh_tv[i].state <= 0)
			sh_tv[i].state = 20 + sh_random();
}

static void sh_noise(int16_t x, int16_t y, uint8_t rows)               /* $12232 */
{
	plat_pic_copy(X2_SHOP_NOISE + (uint16_t)(sh_random() & 31) * 48 + ((uint8_t)x & 15), pic_at(x, y), 32, rows, 48,
	              X2_FRONT_PITCH);
}

/* $11FDC */
static void sh_slots(void)
{
	struct sh_slot *s = sh_tv;
	int16_t x, y, st;
	uint8_t i, h, f;

	for (i = 0; i < SH_SLOTS; i++, s++)
	{
		x = sh_slot_x(i);
		y = sh_slot_y(i);
		st = s->state;
		if (st > 2 && s->item)                         /* on: its picture, a frame on */
		{
			if (s->on != 1)
				sh_put(X2_SHOP_BLANK, x, y, 32, 28);
			s->on = 1;
			f = x2_shop_anims[s->at];
			if (f == 0xff)
			{
				s->at = x2_shop_anim_start[s->item - 1];
				f = x2_shop_anims[s->at];
			}
			s->at++;
			if (f & 0x80)
				plat_shop_sprite(i, X2_SHOP_CELLS32 + (uint32_t)(f & 0x7f) * 1024, 32, x, y - 2);
			else
				plat_shop_sprite(i, X2_SHOP_CELLS16 + (uint32_t)f * 256, 16, x + 8, y + 6);
			continue;
		}
		plat_shop_sprite(i, 0, 0, 0, 0);
		if (st == 2 && sound_effects_idle())           /* $12030: about to come on */
			sound_effect(X2_FX_SWITCH, 0);
		if (st == SH_COVERED && s->on == 2)
			continue;
		h = st < 0 ? (uint8_t)(1 - 3 * st) : 0;        /* the cover is 28 high at -9, 4 at -1 */
		if (st > 0 || (st != -8 && h < 28))            /* ($11FEC: at -8 the original leaves the interference out) */
			sh_noise(x, y + h, 28 - h);
		if (h)
			sh_put(x2_shop_tv[st + 9], x, y, 32, h);
		s->on = h == 28 ? 2 : 0;
	}
}

/* ---- the shopkeeper ($11D12) ---- */
static void sh_doors(void)
{
	uint8_t n = 0, top = sh_top, bottom = sh_bottom, i, clipped = 0, size = sh_open ? 16 : 0;
	int16_t y;

	if (sh_open > 8)
		n = sh_open - 8;                               /* lines of each door that show */
	else if (sh_open < 8)
		clipped = 12;                                  /* the edges are half under the bars */
	sh_top = SH_WIN_Y + n;
	sh_bottom = SH_WIN_END - n;
	if (n)
	{
		sh_put(X2_SHOP_DOOR_UP + (uint16_t)(48 - sh_open) * 96, SH_WIN_X, SH_WIN_Y, 96, n);
		sh_put(X2_SHOP_DOOR_DOWN, SH_WIN_X, 113 - sh_open, 96, n);
	}
	if (sh_top < top)                                  /* what the doors have let go of */
	{
		sh_window(SH_WIN_X, sh_top, 96, top - sh_top);
		sh_window(SH_WIN_X, bottom + 1, 96, sh_bottom - bottom);
		sh_mouth = sh_face = SH_NONE;
	}
	/* $11DC8: three pieces under the upper door, three on the lower.  (Written out with
	 * ifs: with ?: in the call, oscar64 fails an assertion in its optimiser.) */
	for (i = 0; i < 12; i++)
	{
		if (i < 6)
			y = sh_open + 1;
		else
			y = 112 - sh_open - x2_shop_edge_up[i >> 1];
		plat_shop_sprite(SH_EDGE + i, X2_SHOP_CELLS16 + (uint32_t)(X2_SHOP_EDGE_CELL + clipped + i) * 256, size,
		                 SH_WIN_X + 16 * (i % 6), y);
	}
}

static void sh_keeper(void)
{
	const struct x2_shop_light *l = x2_shop_lights;
	uint8_t i, m = 0, face;

	if (sh_talking)                                    /* $11D40: his mouth, at random */
	{
		i = sh_random();
		m = (i & 1) ? 0 : ((i & 2) ? 1 : ((i & 4) ? 2 : 3));
	}
	if (m != sh_mouth)
	{
		sh_mouth = m;
		sh_show(x2_shop_mouths[m], X2_SHOP_MOUTH_X, X2_SHOP_MOUTH_Y, X2_SHOP_MOUTH_W, X2_SHOP_MOUTH_H, X2_SHOP_MOUTH_W);
	}
	for (i = 0; i < 7; i++, l++)                       /* $1247A */
	{
		sh_show(l->at + (uint16_t)(sh_light[i] * l->w) * l->h, (int16_t)l->x, l->y, l->w, l->h, l->w);
		if (++sh_light[i] == l->frames)
			sh_light[i] = l->loop;
	}
	/* $11EA4: eyes shut while he sleeps, one shut for a wink, both for a blink now and
	 * then; brows up now and then for nine frames, one up while he works out a price */
	face = sh_asleep ? 3 : (sh_wink ? 1 : (sh_rarely() ? 3 : 0));
	if (sh_wink)
		sh_wink--;
	if (!sh_asleep)
	{
		if (sh_brow == 0xff)
			face |= 4;
		else if (sh_brow)
		{
			sh_brow--;
			face |= 12;
		}
		else if (sh_rarely())
		{
			sh_brow = 8;
			face |= 12;
		}
	}
	if (face != sh_face)
	{
		sh_face = face;
		sh_window(SH_FACE_X, SH_FACE_Y, SH_FACE_W, SH_FACE_H);
		if (face & 2)
			sh_show(x2_shop_eyes[1], 263, 41, 16, 15, 16);
		if (face & 1)
			sh_show(x2_shop_eyes[0], 247, 41, 16, 15, 16);
		if (face & 8)
			sh_show(x2_shop_brows[1], 263, 35, 18, 15, 18);
		if (face & 4)
			sh_show(x2_shop_brows[0], 245, 35, 18, 15, 18);
	}
}

/* $11B74: his hand, with its lower left corner at (x, y), as far as it is inside his
 * window. */
static void sh_hand(uint8_t frame, int16_t x, int16_t y)
{
	uint32_t cell = X2_SHOP_CELLS32 + (uint32_t)(X2_SHOP_HAND_CELL + 3) * 1024;
	int16_t rows = SH_WIN_END + 32 - y;

	if (rows > 32)
		rows = 32;
	if (rows > 0)
	{
		plat_pic_fill(cell, 32, 32, 32);
		plat_pic_copy(X2_SHOP_CELLS32 + (uint32_t)(X2_SHOP_HAND_CELL + frame) * 1024, cell, 32, (uint16_t)rows, 32, 32);
	}
	plat_shop_sprite(SH_HAND, cell, rows > 0 ? 32 : 0, x, y - 31);
}

/* ---- frames ---- */
static void sh_wait(void)                              /* $28D4, and what the original's interrupt does */
{
	uint8_t pad;

	plat_wait_frames(X2_FRAMES_PER_TICK);
	pad = plat_read_pad();
	if ((pad & X2_PAD_FIRE) && !(sh_pad & X2_PAD_FIRE))
		sh_fire = 1;
	sh_pad = pad;
	SH_TRACE(X2_SH_FRAME, 0, 0);
}

static void sh_frame(void)
{
	sh_timers();
	sh_slots();
	sh_keeper();
	sh_wait();
}

static void sh_idle(uint8_t frames)                    /* $10912, $11B9A */
{
	while (frames--)
		sh_frame();
}

static void sh_still(uint8_t frames)                   /* monitors and shopkeeper as they are, with a wait between */
{
	while (frames--)
	{
		sh_slots();
		sh_keeper();
		if (frames)
			sh_wait();
	}
}

/* ---- the window he talks in ---- */
static void sh_hush(void)                              /* $122B0 */
{
	SH_TRACE(X2_SH_HUSH, 0, 0);
	plat_pic_fill(pic_at(SH_TEXT_X, SH_TEXT_Y), 96, 68, X2_FRONT_PITCH);
	sh_text_col = 55;
	sh_text_y = 118;
}

static void sh_line(void)                              /* $12430 */
{
	sh_text_col = 55;
	sh_text_y += 7;
}

static void sh_char(char c)                            /* $12384 */
{
	sh_put(X2_SHOP_FONT + (uint16_t)(c - ' ') * 28, (int16_t)sh_text_col * 4, sh_text_y, 4, 7);
	sh_text_col++;
}

/* $122D0: typed two characters a frame; a word that would pass the right edge starts a
 * new line.  The text is one of those kept with the shop's pictures. */
static void sh_say(uint16_t which)
{
	const char *t = sh_words;
	uint8_t n = 0;
	char c;

	do
		c = sh_words[n] = (char)plat_pic_peek(X2_SHOP_STRINGS + which + n);
	while (c && ++n < X2_SHOP_LONGEST);
	sh_words[X2_SHOP_LONGEST] = 0;
	for (;;)
	{
		sh_talking = 1;
		for (n = 0; t[n] && t[n] != ' ' && t[n] != '\r'; n++)
			;
		if (sh_text_col + n > 75)
			sh_line();
		for (;;)
		{
			c = *t++;
			if (c == ' ')
			{
				sh_text_col++;
				while (*t == ' ')
				{
					t++;
					sh_text_col++;
				}
				if (*t)
					break;
				c = 0;
			}
			if (!c)
			{
				sh_talking = 0;
				return;
			}
			if (c == '\r')
			{
				sh_line();
				break;
			}
			sh_char(c);
			if (sh_text_col & 1)
				sh_frame();
		}
	}
}

static void sh_text(uint8_t which)
{
	SH_TRACE(X2_SH_SAY, which, 0);
	sh_say(x2_shop_texts[which]);
}

static void sh_number(uint16_t n)                      /* $1234E: a digit a frame */
{
	char digit[5];
	uint8_t i = 0;

	SH_TRACE(X2_SH_NUMBER, 0, (int16_t)n);
	do
		digit[i++] = (char)('0' + n % 10);
	while ((n /= 10) != 0);
	while (i)
	{
		sh_talking = 1;
		sh_char(digit[--i]);
		sh_wait();
		sh_timers();
		sh_slots();
		sh_keeper();
		sh_talking = 0;
	}
}

static void sh_cash(void)                              /* $122C2: seven digits */
{
	uint32_t v = x2_game.cash;
	uint8_t i;

	for (i = 7; i-- > 0; v /= 10)
		sh_put(X2_SHOP_DIGITS + (uint16_t)(v % 10) * 64, 136 + 8 * i, 172, 8, 8);
}

/* ---- the mark ($11726 chosen, $1178E not) ---- */
static void sh_mark(uint8_t on)
{
	uint8_t i;

	if (sh_row == 4)
	{
		i = sh_col ? (sh_selling ? 4 : 2) : 0;         /* exit, buy, sell */
		sh_put(x2_shop_buttons[i + on], sh_col ? 45 : 4, 168, 32, 28);
	}
	else
	{
		i = sh_row * 5 + sh_col;
		sh_put(on ? X2_SHOP_MARK_ON : X2_SHOP_MARK_OFF, sh_slot_x(i) + 8, sh_slot_y(i) + 28, 17, 9);
	}
}

/* $11646: the stick moves the mark, a place every five frames while it is held; fire
 * ends it. */
static void sh_choose(void)
{
	sh_fire = 0;
	for (;;)
	{
		SH_TRACE(X2_SH_CHOOSE, sh_repeat, 0);
		if (sh_repeat)
			sh_repeat--;
		else if (sh_fire)
			break;
		else if (sh_pad & (X2_PAD_LEFT | X2_PAD_RIGHT | X2_PAD_UP | X2_PAD_DOWN))
		{
			sound_effect(X2_FX_MOVE, 0);               /* $11668 */
			sh_repeat = 4;
			sh_mark(0);
			if (sh_pad & (X2_PAD_LEFT | X2_PAD_RIGHT))
			{
				if (sh_row == 4)
					sh_col = !sh_col;
				else if (sh_pad & X2_PAD_LEFT)
					sh_col = sh_col ? sh_col - 1 : 4;
				else
					sh_col = sh_col == 4 ? 0 : sh_col + 1;
			}
			else if (sh_pad & X2_PAD_UP)
				sh_row = sh_row ? sh_row - 1 : 4;
			else
				sh_row = sh_row == 4 ? 0 : sh_row + 1;
			sh_mark(1);
		}
		sh_keeper();
		sh_timers();
		sh_slots();
		sh_wait();
	}
	sound_effect(X2_FX_SELECT, 0);                     /* $1171E */
	sh_fire = 0;
}

/* ---- his doors and the shutter ---- */
static void sh_shutter(void)                           /* $11F42 */
{
	uint8_t clear = 68 - sh_shut;

	plat_pic_fill(pic_at(SH_TEXT_X, SH_TEXT_Y), 96, clear, X2_FRONT_PITCH);
	if (sh_shut)
		sh_put(X2_SHOP_SHUTTER, SH_TEXT_X, SH_TEXT_Y + clear, 96, sh_shut);
}

static void sh_rollers(void)                           /* $10A46, $10A5E: they turn as the doors and the shutter move */
{
	uint8_t i;

	for (i = 0; i < 3; i++)
	{
		sh_put(x2_shop_rollers[(sh_open >> 2) & 1], 226 + 32 * i + X2_SHOP_ROLLER_DX, 4 + X2_SHOP_ROLLER_DY, 16, 9);
		sh_put(x2_shop_rollers[(sh_shut >> 2) & 1], 226 + 32 * i + X2_SHOP_ROLLER_DX, 109 + X2_SHOP_ROLLER_DY, 16, 9);
	}
}

static void sh_move(void)                              /* $11D04 and the rollers */
{
	sh_slots();
	sh_doors();
	sh_keeper();
	sh_shutter();
	sh_rollers();
}

static void sh_unlock(void)                            /* $109A6 */
{
	do
	{
		sh_wait();
		if (sh_open)
			sh_open -= 4;
		if (sh_shut)
			sh_shut -= 4;
		sh_move();
	}
	while (sh_open || sh_shut);
}

static void sh_lock(void)                              /* $109F4 */
{
	sh_hush();
	do
	{
		sh_wait();
		if (sh_shut != 68)
			sh_shut += 4;
		if (sh_open != 48)
			sh_open += 4;
		sh_move();
	}
	while (sh_shut != 68);
}

/* ---- the monitors come on ($11C50) and go off ($11CAA) ---- */
static void sh_all(int16_t state, int8_t step)
{
	uint8_t i;

	for (i = 0; i < SH_SLOTS; i++)
		sh_tv[i].state = step ? sh_tv[i].state + step : state;
}

static void sh_appear(void)
{
	for (;;)
	{
		sh_wait();
		sh_all(0, 1);
		if (sh_tv[0].state == 0)
			break;
		sh_still(1);
	}
	sh_all(1, 0);
	sh_still(4);
}

static void sh_disappear(void)
{
	sh_all(0, 0);
	for (;;)
	{
		sh_wait();
		sh_all(0, -1);
		if (sh_tv[0].state == SH_COVERED)
			break;
		sh_still(1);
	}
	sh_still(10);
}

/* ---- what is on the monitors ---- */
static uint16_t sh_price(uint8_t item)                 /* half price in the last level's shop ($10B2A) */
{
	uint16_t p = x2_shop_prices[item - 1];

	return x2_game.level == X2_LEVELS ? p >> 1 : p;
}

static uint8_t sh_within_means(uint8_t item)           /* $10B6C */
{
	uint16_t p = sh_price(item);

	return p <= x2_game.price_limit && p <= x2_game.cash;
}

static uint8_t sh_for_sale(uint8_t item)               /* an item, or out of stock */
{
	return sh_within_means(item) && x2_shop_stock[item - 1] ? item : X2_SHOP_OUT_OF_STOCK;
}

/* $10B18: the goods from the second on, nineteen to a page and the "more" sign last. */
static void sh_goods(void)
{
	uint8_t i, item;

	if (sh_price(sh_page + 2) > x2_game.cash)
		sh_page = 0;
	item = sh_page + 2;
	for (i = 0; i < SH_SLOTS - 1; i++, item++)
		sh_set(i, item <= X2_SHOP_ITEMS ? sh_for_sale(item) : 0, 0);
	if (item > X2_SHOP_ITEMS)
		sh_set(i, sh_page ? X2_SHOP_MORE : 0, 0);
	else
		sh_set(i, sh_page || sh_within_means(item) ? X2_SHOP_MORE : X2_SHOP_OUT_OF_STOCK, 0);
}

/* $10C28: after a deal, what the cash no longer reaches is out of stock; and the "more"
 * sign too, if the monitor before it is (the original looks at what that one shows:
 * here it may show "out of stock" for an item the port lacks, so its price is asked). */
static void sh_recount(void)
{
	uint8_t i, item;

	for (i = 0; i < SH_SLOTS; i++)
	{
		item = sh_tv[i].item;
		if (item == X2_SHOP_MORE ? !sh_page && !sh_within_means(SH_SLOTS)
		                         : item && item <= X2_SHOP_ITEMS && sh_price(item) > x2_game.cash)
			sh_set(i, X2_SHOP_OUT_OF_STOCK, 0);
	}
}

static void sh_carried(void)                           /* $111E2 */
{
	uint8_t i, n = 0, item, level;

	for (i = 0; i < SH_SLOTS; i++)
		sh_set(i, 0, 0);
	for (i = 0; i < X2_SLOTS; i++)
		if ((item = game_shop_carried(i, &level)) != 0)
		{
			sh_tv[n].place = i;
			sh_set(n++, item, level);
		}
}

static void sh_name(uint8_t item)                      /* $114CE */
{
	sh_hush();
	SH_TRACE(X2_SH_SAY, 0x80 + item, 0);
	sh_say(x2_shop_names[item - 1]);
}

/* What fire was pressed on: 0 = EXIT, 1 = the deal, 2 = a monitor to ask about. */
static uint8_t sh_pick(void)
{
	uint8_t i;

	sh_choose();
	if (sh_row == 4)
		return sh_col != 0;
	i = sh_row * 5 + sh_col;
	if (i == sh_last)
		return 1;
	sh_asked = i;
	return 2;
}

/* ---- selling ($1122E) ---- */
static void sh_think(void)                             /* $11380: a hand to his chin */
{
	static const uint8_t frames[9] = {0, 1, 0, 2, 0, 1, 0, 2, 0};
	int16_t y;
	uint8_t i, k;

	for (y = 120; y > 104; y -= 2)
	{
		sh_wait();
		sh_keeper();
		sh_timers();
		sh_slots();
		sh_hand(0, 247, y);
	}
	for (i = 0; i < 9; i++)
		for (k = 0; k < 3; k++)
		{
			sh_wait();
			sh_timers();
			sh_slots();
			sh_keeper();
			sh_hand(frames[i], 247, 104);
		}
	for (y = 104; y < 128; y += 2)
	{
		sh_wait();
		sh_keeper();
		sh_timers();
		sh_slots();
		sh_hand(0, 247, y);
	}
}

static void sh_sell(void)
{
	static const uint8_t powers[8] = {1, 19, 18, 8, 10, 14, 9, 13};    /* $114F6: weapons that have a power */
	struct sh_slot *s;
	uint8_t what, i;

	SH_TRACE(X2_SH_PHASE, 1, 0);
	sh_col = sh_row = 0;
	sh_last = SH_NONE;
	sh_mark(1);
	sh_offer = -1;
	while ((what = sh_pick()) != 0)
	{
		if (what == 2)
		{
			s = &sh_tv[sh_asked];
			if (!s->item)
				continue;
			sh_last = sh_chosen = sh_asked;
			sh_brow = 0xff;
			sh_name(s->item);
			for (i = 0; i < sizeof(powers); i++)
				if (powers[i] == s->item)
				{
					sh_text(X2_SHOP_TEXT_POWER);
					sh_number(s->level + 1);
				}
			sh_think();
			sh_text(X2_SHOP_TEXT_PAY);
			sh_offer = (int16_t)((x2_shop_prices[s->item - 1] + s->level * 2000u) >> 1);    /* $1147E */
			sh_number((uint16_t)sh_offer);
			sh_brow = 0;
			plat_shop_sprite(SH_HAND, 0, 0, 0, 0);     /* from here on the original no longer draws it */
			continue;
		}
		sh_last = SH_NONE;
		if (sh_offer < 0)
			continue;
		s = &sh_tv[sh_chosen];
		x2_game.cash += (uint16_t)sh_offer;
		sh_offer = -1;
		sh_cash();
		game_shop_sell(s->place);
		sh_set(sh_chosen, 0, 0);
		sh_hush();
		sh_text(X2_SHOP_TEXT_PAID);
	}
	sh_mark(0);
}

/* ---- buying ($10C88) ---- */
static void sh_advice(uint8_t late)                    /* $10FE0: two pieces for each of a level's shops, then he has had enough */
{
	uint8_t n = x2_game.advice[late]++ % 3;

	sh_wink = 12;
	sh_hush();
	if (n < 2)
		n += late * 2;
	else
		n = 4;
	SH_TRACE(X2_SH_SAY, 0xc0 + n, 0);
	sh_say(n < 4 ? x2_shop_advice[(x2_game.level - 1) * 4 + n] : x2_shop_texts[X2_SHOP_TEXT_ENOUGH]);
	sh_wink = 0;
}

static void sh_buy(uint8_t late)
{
	uint8_t what, item = 0;
	uint16_t due;

	SH_TRACE(X2_SH_PHASE, 2, 0);
	sh_col = sh_row = 0;
	sh_last = SH_NONE;
	sh_mark(1);
	sh_offer = -1;
	while ((what = sh_pick()) != 0)
	{
		if (what == 2)
		{
			item = sh_tv[sh_asked].item;
			if (!item)
				continue;
			sh_offer = -1;
			if (item == X2_SHOP_OUT_OF_STOCK)
			{
				sh_hush();
				sh_text(X2_SHOP_TEXT_NO_STOCK);
			}
			else if (item == X2_SHOP_MORE)             /* $10D2C */
			{
				sh_page = sh_page + 19 < X2_SHOP_ITEMS ? sh_page + 19 : 0;
				sh_goods();
			}
			else
			{
				sh_last = sh_chosen = sh_asked;
				sh_name(item);
				sh_text(X2_SHOP_TEXT_COST);
				sh_offer = (int16_t)sh_price(item);
				sh_number((uint16_t)sh_offer);
			}
			continue;
		}
		sh_last = SH_NONE;
		if (sh_offer < 0)
			continue;
		item = sh_tv[sh_chosen].item;
		sh_hush();
		due = (uint16_t)sh_offer;
		sh_offer = -1;
		if (!game_shop_room(item))
		{
			sh_text(X2_SHOP_TEXT_NO_ROOM);
			continue;
		}
		sh_text(X2_SHOP_TEXT_CASH);
		for (; due >= 100; due -= 100)                 /* $10D8C: counted out a hundred a frame */
		{
			sound_effect(X2_FX_SELECT, 0);
			x2_game.cash -= 100;
			sh_cash();
			sh_keeper();
			sh_timers();
			sh_slots();
			sh_wait();
		}
		x2_game.cash -= due;
		if (item == X2_ITEM_ADVICE)
			sh_advice(late);
		else
			game_shop_buy(item);
		sh_cash();
		sh_recount();
		if (item != X2_ITEM_ADVICE)
			sh_text(X2_SHOP_TEXT_ELSE);
	}
	sh_mark(0);
}

/* ---- $11BB6: a hand comes up and snaps its fingers; he opens his eyes ---- */
static void sh_wake(void)
{
	int16_t x;

	for (x = 262; x <= 284; x += 2)
	{
		sh_wait();
		sh_timers();
		sh_slots();
		sh_keeper();
		sh_hand(0, x, 398 - x);
	}
	sh_hand(2, 284, 114);
	sh_idle(6);
	sh_asleep = 0;
	sh_hand(0, 284, 114);
	sh_idle(6);
	for (x = 284; x > 262; x -= 2)
	{
		sh_wait();
		sh_timers();
		sh_slots();
		sh_keeper();
		sh_hand(0, x, 398 - x);
	}
	plat_shop_sprite(SH_HAND, 0, 0, 0, 0);
}

/* $10800: the screen goes dark but for a spot in the middle, as a television set that
 * has just been turned off. */
static void sh_spot(void)
{
	static const uint8_t spot[12] = {5, 7, 7, 5, 7, 7, 7, 7, 5, 7, 7, 5};
	uint8_t i;

	for (i = 0; i < 64; i++)
		plat_shop_sprite(i, 0, 0, 0, 0);
	plat_pic_fill(pic_at(0, 0), X2_FRONT_PITCH, 200, X2_FRONT_PITCH);
	for (i = 0; i < 12; i++)
		plat_pic_poke(pic_at(172 + (i & 3), 100 + (i >> 2)), spot[i]);
	plat_front_colours(x2_shop_end_palette, 0);
	for (i = 0; i < 150; i++)
		sh_wait();
	plat_pic_fill(pic_at(172, 100), 4, 3, X2_FRONT_PITCH);
	for (i = 0; i < 80; i++)
		sh_wait();
}

void shop_run(uint8_t kind)
{
	uint8_t i, goodbye = kind == X2_SHOP_END && x2_game.level == X2_LEVELS;    /* $7D5C */

	sh_seed ^= x2_game.tick;
	if (!sh_seed)
		sh_seed = 0x2f6b;
	for (i = 0; i < SH_SLOTS; i++)
	{
		sh_tv[i].state = SH_COVERED;
		sh_tv[i].item = 0;
		sh_tv[i].on = 2;                             /* the picture comes with the covers down */
	}
	for (i = 0; i < 7; i++)
		sh_light[i] = 0;
	plat_pic_copy(pic_at(SH_WIN_X, SH_WIN_Y), X2_SHOP_WINDOW_ADDR, 96, 96, X2_FRONT_PITCH, 96);
	sh_open = 48;
	sh_shut = 68;
	sh_top = SH_WIN_Y;
	sh_bottom = SH_WIN_END;
	sh_asleep = sh_selling = 1;
	sh_talking = sh_wink = sh_brow = sh_page = sh_repeat = 0;
	sh_mouth = 0;
	sh_face = 0;
	sh_pad = plat_read_pad();
	sh_col = 1;
	sh_row = 4;
	sh_mark(0);
	sh_cash();
	sh_move();
	plat_front_colours(x2_shop_palette, 0);
	plat_shop_show(1);
	sh_unlock();
	sh_hush();
	if (goodbye)
		for (i = 0; i < SH_SLOTS; i++)                 /* $10C06 */
			sh_set(i, X2_SHOP_OUT_OF_STOCK, 0);
	else
		sh_carried();
	sh_appear();
	sh_wake();
	sh_hush();
	if (goodbye)                                       /* $10792 */
	{
		SH_TRACE(X2_SH_PHASE, 3, 0);
		sh_text(X2_SHOP_TEXT_END1);
		sh_idle(30);
		sh_text(X2_SHOP_TEXT_END2);
		sh_idle(30);
		sh_hush();
		sh_text(X2_SHOP_TEXT_END3);
		sh_idle(17);
	}
	else
	{
		if (x2_game.level == X2_LEVELS)                /* $10680 */
		{
			sh_text(X2_SHOP_TEXT_BASEMENT);
			sh_idle(17);
			sh_hush();
			sh_text(X2_SHOP_TEXT_MUST_GO);
			sh_idle(17);
			sh_hush();
			sh_text(X2_SHOP_TEXT_LAST);
		}
		else
			sh_text(X2_SHOP_TEXT_SELL);
		sh_sell();
		sh_disappear();
		sh_selling = 0;
		sh_col = 1;
		sh_row = 4;
		sh_mark(0);
		sh_goods();
		sh_appear();
		sh_hush();
		sh_text(X2_SHOP_TEXT_BUY);
		sh_buy(kind == X2_SHOP_END);
	}
	sh_disappear();
	sh_lock();
	if (goodbye)
		sh_spot();
	SH_TRACE(X2_SH_PHASE, 0, 0);
	game_shop_done();
}
