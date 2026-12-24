/* Xenon 2 port - the front end's screens, from the main program:
 *   $82D2  title: the logo zooms in, the credits zoom past in pairs (with two pairs
 *          of the port's own after the original's six), the high scores
 *   $8CAA  select: one or two players, music on or off
 *   $8C6C  "LOADING LEVEL n" while a level is fetched
 *   $84C4  a line that zooms in at the middle of the screen, stays and zooms out:
 *          "GET READY PLAYER 1" (waits for fire) and "GAME OVER"
 *   $8A36  a place in the high-score table and the three letters that go with it
 *   $8E7C  "CONTINUE GAME" with its count from 9
 * all over the star field of $85B4.  A screen is a loop that draws a frame and waits
 * for the display, as in the original; fire is the latch of $A01 (set when the button
 * goes down, cleared by whoever acts on it). */
#include "front.h"
#include "platform.h"
#include "sound.h"
#include "gen_title.h"

#define FRONT_LEFT_RIGHT   (X2_PAD_LEFT | X2_PAD_RIGHT)
#define FRONT_TOP_LINE     12        /* headings end up here */
#define FRONT_LINE(n)      x2_front_lines[n]
#define FRONT_SMALL_CHARS  ((uint8_t)(sizeof(x2_front_small_chars) - 1))
#define FRONT_SHOW         (x2_front_seq_title + X2_FRONT_SEQ_SHOW)

/* The title's credits: the original's six pairs of lines, then the port's own. */
#define FRONT_ORIGINAL_LINES  (X2_TEXT_GET_READY - X2_TEXT_CREDIT)
#define FRONT_OWN_LINES       4
static const char front_own_credits[FRONT_OWN_LINES][X2_FRONT_LINE] = {
	"     PORTED BY      ",
	"  CHARLES SIBBALD   ",
	" ALL RIGHTS REMAIN  ",
	"WITH BITMAP BROTHERS",
};

/* (No first values here: main.c reads these too, and in the F256 build a variable with a
 * first value is kept in the front end's own block, where main.c cannot see it.  The
 * music line starts as "on": main() says so.) */
uint8_t front_music, front_players, front_credits;

/* (The arrays here and in front_draw.c have a first value so that the F256 build keeps
 * them with the front end's own data, in its block, and not in the main region.) */
static int16_t  front_star_x[X2_STARS] = {0}, front_star_y[X2_STARS] = {0}, front_star_z[X2_STARS] = {0};
static uint16_t front_seed = 0x2f6b;
static uint8_t  front_shown;
static uint8_t  front_pad, front_fire;                       /* $A00, $A01 */
static uint8_t  front_pressed;                               /* directions that went down this frame */
static char     front_buffer[X2_FRONT_LINE];
static char     front_score_rows[10][X2_FRONT_SCORE_ROW] = {{0}};    /* $8966 */
static uint32_t front_scores[10] = {0};                      /* $893E */
static uint8_t  front_scores_set;

static int16_t front_random(void)
{
	front_seed ^= front_seed << 7;
	front_seed ^= front_seed >> 9;
	front_seed ^= front_seed << 8;
	return (int16_t)front_seed;
}

/* $85B4: every star comes a step nearer; one that is too near or would be off the
 * screen starts again far away.  Its colour goes by its distance. */
static void front_stars(void)
{
	uint8_t i;
	int16_t x, y, z;

	for (i = 0; i < X2_STARS; i++)
	{
		z = (front_star_z[i] & 0x7fff) - 0x200;
		for (;;)
		{
			if (z > 0x200)
			{
				x = (int16_t)((int32_t)front_star_x[i] * 16 / z) + 160;
				y = (int16_t)((int32_t)front_star_y[i] * 16 / z) + 100;
				if ((uint16_t)x < 320 && (uint16_t)y < 200)
					break;
			}
			front_star_y[i] = front_random();
			front_star_x[i] = front_random();
			z = 0x1fff;
		}
		front_star_z[i] = z;
		fd_star(x, y, x2_front_star_colours[(z >> 10) & 7]);
		if ((i & 7) == 7)
			plat_sound_poll();                   /* (the divisions take their time on a 6502) */
	}
}

/* $85B4 and $28D4: the stars go on last, then the frame is shown. */
static void front_frame(void)
{
	uint8_t pad;

	front_stars();
	plat_wait_frames(X2_FRAMES_PER_TICK);
	pad = plat_read_pad();
	front_pressed = pad & (uint8_t)~front_pad;
	front_pad = pad;
	if (front_pressed & X2_PAD_FIRE)
		front_fire = 1;
	fd_stars_off();
}

static void front_begin(void)
{
	if (front_shown)
		return;
	front_shown = 1;
	fd_clear();
	plat_front_show(1);
	plat_front_colours(x2_front_palette, 0);
	front_pad = plat_read_pad();         /* a button held since play is not a press */
	front_fire = 0;
}

void front_leave(void)
{
	front_shown = 0;
	plat_front_show(0);
}

/* $84DC: an empty screen and a new star field. */
static void front_screen(void)
{
	uint8_t i;

	front_begin();
	fd_clear();
	for (i = 0; i < X2_STARS; i++)
	{
		front_star_x[i] = front_random();
		front_star_y[i] = front_random();
		front_star_z[i] = front_random() & 0x1fff;
	}
}

/* $8530: a line of text goes through a run of scales, one a frame.  A line meant for
 * `line` is as far from the middle of the screen as its scale: it grows out towards
 * its place.  With `wait` the run stops at its 17 until fire is pressed. */
static void front_present(const char *text, int16_t line, const int8_t *seq, uint8_t wait)
{
	int16_t off;
	int8_t s;

	for (;;)
	{
		s = *seq;
		if (!wait || s != 17)
			seq++;
		else if (front_fire)
		{
			front_fire = 0;
			seq++;
		}
		if (s < 0)
			return;
		off = (line - 100) * s;
		fd_text(0, text, 100 + (off >= 0 ? off >> 4 : -((15 - off) >> 4)), (uint8_t)s);
		front_frame();
	}
}

/* $84C4 */
static void front_message(const char *text, uint8_t wait)
{
	front_screen();
	front_present(text, 100, FRONT_SHOW, wait);
}

/* $8F4A */
static void front_show_credits(void)
{
	char text[sizeof(x2_front_credits_text) - 1];
	uint8_t i;

	for (i = 0; i < sizeof(text) - 1; i++)
		text[i] = x2_front_credits_text[i];
	text[i] = (char)('0' + front_credits);
	fd_small(text, sizeof(text), 176, 184);
}

/* $8B40: the heading and the table, for one frame. */
static void front_show_scores(void)
{
	uint8_t i;

	fd_text(0, FRONT_LINE(X2_TEXT_HIGH_SCORE), FRONT_TOP_LINE, 16);
	for (i = 0; i < 10; i++)
		fd_small(front_score_rows[i], X2_FRONT_SCORE_ROW, 32, 38 + 16 * i);
	front_frame();
}

static void front_scores_init(void)
{
	uint8_t i, k;

	if (front_scores_set)
		return;
	front_scores_set = 1;
	for (i = 0; i < 10; i++)
		for (k = 0; k < X2_FRONT_SCORE_ROW; k++)
			front_score_rows[i][k] = x2_front_score_rows[i][k];
}

/* $89FC: fire cuts it short. */
static void front_high_scores(void)
{
	uint8_t n;

	front_scores_init();
	front_present(FRONT_LINE(X2_TEXT_HIGH_SCORE), FRONT_TOP_LINE, x2_front_seq_in, 0);
	for (n = 85; n; n--)
	{
		front_show_scores();
		fd_still = 1;                            /* (they stay as they are) */
		if (front_fire)
			break;
	}
	fd_still = 0;
	if (n)
		return;
	fd_clear_below(30);
	front_present(FRONT_LINE(X2_TEXT_HIGH_SCORE), FRONT_TOP_LINE, x2_front_seq_out, 0);
}

/* $8242: stars alone for a while, then the logo grows to its place.  1 = fire. */
static uint8_t front_logo_in(void)
{
	uint8_t n;

	for (n = 34; n && !front_fire; n--)
		front_frame();
	for (n = 1; n < 16 && !front_fire; n++)
	{
		fd_logo(n);
		front_frame();
	}
	return front_fire;
}

/* $829C */
static void front_logo_out(void)
{
	uint8_t n;

	for (n = 16; n && !front_fire; n--)
	{
		fd_logo(n);
		front_frame();
	}
	fd_logo(0);
}

static const char *front_credit(uint8_t n)
{
	return n < FRONT_ORIGINAL_LINES ? FRONT_LINE(X2_TEXT_CREDIT + n) : front_own_credits[n - FRONT_ORIGINAL_LINES];
}

/* $82D2.  Each pair of credit lines goes through the three parts of the title's run
 * of scales: the heading zooms in at line 120; it stays while the name zooms in at
 * line 150, holds and zooms out; the heading zooms out.  (In the first frame of the
 * third part the original draws the heading twice, at full size and at 15 sixteenths
 * on top of it; here it is drawn once, at 15.) */
void front_title(void)
{
	uint8_t pair = 0, part = 0, at = 0;
	int8_t s;

	front_screen();
	sound_music(X2_MUSIC_LOUD);                  /* $82E2 */
	front_fire = 0;
	if (!front_logo_in())
		for (;;)
		{
			if (front_fire)                      /* $86D0: the tune dies away and the logo leaves first */
			{
				sound_fade();
				front_fire = 0;
				fd_clear_below(100);
				front_logo_out();
				break;
			}
			s = x2_front_seq_title[at++];
			if (s < 0)
			{
				if (++part != 3)
					continue;
				part = 0;
				at = 0;
				pair += 2;
				if (pair != FRONT_ORIGINAL_LINES + FRONT_OWN_LINES)
					continue;
				front_logo_out();
				if (front_fire)
					break;
				front_high_scores();
				if (front_fire || front_logo_in())
					break;
				pair = 0;
				continue;
			}
			fd_logo(16);
			if (part == 1)
			{
				fd_text(0, front_credit(pair), 120, 16);
				fd_text(1, front_credit(pair + 1), 150, (uint8_t)s);
			}
			else
				fd_text(0, front_credit(pair), 120, (uint8_t)s);
			front_frame();
		}
	sound_fade();
	front_fire = 0;
}

/* $8CAA: up and down move the marker, fire takes the line it is on. */
void front_select(void)
{
	uint8_t sel = 0;

	front_screen();
	front_credits = X2_FRONT_CREDITS;
	front_present(FRONT_LINE(X2_TEXT_SELECT), FRONT_TOP_LINE, x2_front_seq_in, 0);
	front_fire = 0;
	for (;;)
	{
		fd_text(0, FRONT_LINE(X2_TEXT_SELECT), FRONT_TOP_LINE, 16);
		fd_text(1, FRONT_LINE(X2_TEXT_SELECT + 1 + (sel == 0)), 60, 16);
		fd_text(2, FRONT_LINE(X2_TEXT_SELECT + 3 + (sel == 1)), 84, 16);
		fd_text(3, FRONT_LINE(X2_TEXT_SELECT + (front_music ? 5 : 7) + (sel == 2)), 108, 16);
		front_show_credits();
		front_frame();
		if (front_pressed & (X2_PAD_UP | X2_PAD_DOWN))
			sound_effect(X2_FX_MOVE, 0);             /* $8D54, $8D74 */
		if (front_pressed & X2_PAD_UP)
			sel = sel ? sel - 1 : 2;
		else if (front_pressed & X2_PAD_DOWN)
			sel = sel < 2 ? sel + 1 : 0;
		else if (front_fire)
		{
			sound_effect(X2_FX_SELECT, 0);           /* $8D96 */
			front_fire = 0;
			if (sel != 2)
				break;
			front_music = !front_music;
		}
	}
	front_players = sel + 1;
	fd_clear_below(30);
	front_present(FRONT_LINE(X2_TEXT_SELECT), FRONT_TOP_LINE, x2_front_seq_out, 0);
}

static void front_copy_line(uint8_t n)
{
	uint8_t i;

	for (i = 0; i < X2_FRONT_LINE; i++)
		front_buffer[i] = FRONT_LINE(n)[i];
}

/* $8C6C, $8C94: the line zooms in, the level is fetched, the line zooms out. */
void front_loading(uint8_t level, uint8_t done)
{
	if (!done)
	{
		front_screen();
		front_copy_line(X2_TEXT_LOADING);
		front_buffer[17] = (char)('0' + level);          /* $8C57 */
	}
	front_present(front_buffer, FRONT_TOP_LINE, done ? x2_front_seq_out : x2_front_seq_in, 0);
}

/* $7622 */
void front_get_ready(uint8_t player)
{
	front_copy_line(X2_TEXT_GET_READY);
	front_buffer[18] = (char)('0' + player);
	front_message(front_buffer, 1);
}

#ifdef X2_LAST_LEVEL
/* Not the original's: where a build for testing stops. */
void front_level_end(void)
{
	static const char text[X2_FRONT_LINE] = "   END OF LEVEL 1   ";
	uint8_t i;

	for (i = 0; i < X2_FRONT_LINE; i++)
		front_buffer[i] = text[i];
	front_buffer[16] = (char)('0' + X2_LAST_LEVEL);
	front_message(front_buffer, 1);
}
#endif

/* $8A36: a score better than the table's last takes its place in it; left and right
 * go through the small font for each of three letters, fire takes one. */
static void front_enter_score(uint32_t score)
{
	uint8_t k, i, n, at, dir, letter = 0;
	char *row;

	front_scores_init();
	if (score <= front_scores[9])
		return;
	front_screen();
	front_present(FRONT_LINE(X2_TEXT_HIGH_SCORE), FRONT_TOP_LINE, x2_front_seq_in, 0);
	for (k = 9; k && score > front_scores[k - 1]; k--)
	{
		front_scores[k] = front_scores[k - 1];
		for (i = 4; i < X2_FRONT_SCORE_ROW; i++)     /* not the place number in front */
			front_score_rows[k][i] = front_score_rows[k - 1][i];
	}
	front_scores[k] = score;
	row = front_score_rows[k];
	row[12] = row[13] = row[14] = ':';
	for (i = 10; i >= 4; i--, score /= 10)
		row[i] = (char)('0' + score % 10);
	front_fire = 0;
	for (at = 12; at < X2_FRONT_SCORE_ROW; at++)
	{
		row[at] = x2_front_small_chars[letter];
		for (;;)
		{
			front_show_scores();
			if (front_fire)
				break;
			dir = front_pad & FRONT_LEFT_RIGHT;
			if (!dir)
				continue;
			do                                   /* $8AE8: a step, then four frames before the next */
			{
				if (dir & X2_PAD_LEFT)
					letter = letter ? letter - 1 : FRONT_SMALL_CHARS - 1;
				else
					letter = letter < FRONT_SMALL_CHARS - 1 ? letter + 1 : 0;
				for (n = 4; n; n--)
				{
					row[at] = x2_front_small_chars[letter];
					front_show_scores();
					if (front_fire || (front_pad & FRONT_LEFT_RIGHT) != dir)
						break;
				}
			}
			while (!n);
			if (front_fire)
				break;
		}
		front_fire = 0;
	}
	for (n = 17; n; n--)
		front_show_scores();
	fd_clear_below(30);
	front_present(FRONT_LINE(X2_TEXT_HIGH_SCORE), FRONT_TOP_LINE, x2_front_seq_out, 0);
}

/* $8E7C: about five seconds to press fire.  1 = the game goes on. */
static uint8_t front_offer(void)
{
	uint8_t n = 79, yes;

	front_screen();
	front_present(FRONT_LINE(X2_TEXT_CONTINUE), 80, x2_front_seq_in, 0);
	front_fire = 0;
	front_copy_line(X2_TEXT_CONTINUE + 1);
	do
	{
		fd_text(0, FRONT_LINE(X2_TEXT_CONTINUE), 80, 16);
		front_buffer[9] = (char)('0' + n / 8);           /* $8F3F */
		fd_text(1, front_buffer, 120, 16);
		front_show_credits();
		front_frame();
	}
	while (!front_fire && --n);
	yes = front_fire;
	front_fire = 0;
	fd_clear_below(100);
	front_present(FRONT_LINE(X2_TEXT_CONTINUE), 80, x2_front_seq_out, 0);
	return yes;
}

/* $7C7C: the last life is gone. */
uint8_t front_game_end(uint32_t score)
{
	front_begin();
	front_enter_score(score);
	if (--front_credits && front_offer())
		return 1;
	front_message(FRONT_LINE(X2_TEXT_GAME_OVER), 0);
	return 0;
}
