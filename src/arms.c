/* Xenon 2 port - the ship's weapons: what fires, the weapons that are objects of their
 * own, and what is fitted to the ship to draw.
 *
 * This is a part of game.c (which includes it, so everything of game.c's is in reach)
 * kept in a file of its own because the F256 build puts it in a block of code of its
 * own: there it runs with that block in the slot where game.c reads the level's tables
 * (platform.h: X2_TABLES_ARMS).  So game.c calls into here through ARMS(), and what
 * is here calls the three things of game.c that need the tables through far_area_hit(),
 * far_go_off() and far_homing_at(); the rest it calls needs none. */

/* $6990: a shot is an object with a velocity; here a slot in a small pool. */
static void spawn_shot(int8_t dx, int8_t dy, int8_t off_x, int8_t off_y, uint16_t frame, uint8_t level)
{
	uint8_t i;

	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (!x2_game.shots[i].active)
		{
			if (sound_effect_asked(0) == X2_FX_NONE)   /* $6990: unless something else is to sound */
				sound_effect(X2_FX_SHOT, 0);
			x2_game.shots[i].active = 1;
			x2_game.shots[i].frame = frame;
			x2_game.shots[i].kind = X2_SHOT_POINT;
			x2_game.shots[i].age = 0;
			x2_game.shots[i].damage = level + 1;       /* $60E6: power level + $7AF4 */
			x2_game.shots[i].dx = dx;
			x2_game.shots[i].dy = dy;
			x2_game.shots[i].x = x2_game.ship_x + off_x;
			x2_game.shots[i].y = x2_game.ship_y + off_y;
			return;
		}
}

static const int8_t launcher_dx[X2_MAX_LAUNCHERS] = {-26, 26, -44, 44};

static const int8_t launcher_dy[X2_MAX_LAUNCHERS] = {16, 16, 24, 24};

/* What shows of the weapons: n = 0..3 the pods, 4..7 the flames under the cannons
 * ($44E8), 8 the double shot's guns on the nose ($5444), 9 the rear gun ($5ACA), 10 the
 * mine layer ($4BAC). */
static uint8_t arms_fitting(uint8_t n, uint16_t *frame, int16_t *x, int16_t *y)
{
	uint8_t k = n & 3, item, step;

	if (x2_game.dying || x2_game.game_over)
		return 0;
	*x = x2_game.ship_x;
	*y = x2_game.ship_y;
	if (n == 8)
	{
		*frame = x2_nose_frame;
		return x2_game.weapon[X2_SLOT_NOSE] == X2_ITEM_DOUBLE;
	}
	if (n == 9)
	{
		*frame = x2_rear_gun_frames[x2_game.rear_step];
		return x2_game.weapon[X2_SLOT_REAR] == X2_ITEM_REAR_SHOT;
	}
	if (n == 10)                                   /* the mine layer or the electro ball, wherever it is */
	{
		item = x2_game.weapon[X2_SLOT_REAR];
		*x = x2_game.mine_x;
		*y = x2_game.mine_y;
		if (item == X2_ITEM_BALL)
		{
			*frame = x2_ball_frames[x2_game.mine_age];
			return 1;
		}
		if (item == X2_ITEM_DRONE)
		{
			*frame = x2_drone_frames[x2_game.mine_age & 3];
			return 1;
		}
		*frame = x2_mine_frames[(item == X2_ITEM_SUPER_MINES ? 3 : 0) + (x2_game.mine_age >> 1)];
		return item == X2_ITEM_MINES || item == X2_ITEM_SUPER_MINES;
	}
	item = x2_game.weapon[X2_SLOT_SIDE + k];
	step = x2_game.launch_step[k];
	*x += launcher_dx[k];
	*y += launcher_dy[k];
	if (n >= 4)
	{
		*frame = x2_pod_flame_frames[x2_game.flame & 3];
		return item == X2_ITEM_CANNON;
	}
	if (item == X2_ITEM_LASER)
		*frame = x2_laser_frames[x2_game.flame & 7];
	else if (item == X2_ITEM_CANNON)
		*frame = x2_launcher_frames[step];
	else
		*frame = x2_rocket_pod_frames[step < 2 ? 0 : step - 1];
	return item != 0;
}

static struct x2_shot *spawn_from(uint8_t kind, int16_t x, int16_t y, uint16_t frame, uint8_t damage, int8_t dy)
{
	uint8_t j;

	for (j = 0; j < X2_MAX_SHOTS; j++)
		if (!x2_game.shots[j].active)
		{
			x2_game.shots[j].active = 1;
			x2_game.shots[j].kind = kind;
			x2_game.shots[j].age = 0;
			x2_game.shots[j].frame = frame;
			x2_game.shots[j].damage = damage;
			x2_game.shots[j].dx = 0;
			x2_game.shots[j].dy = dy;
			x2_game.shots[j].x = x;
			x2_game.shots[j].y = y;
			x2_game.shots[j].count = 0;
			x2_game.shots[j].aim = 0;
			return &x2_game.shots[j];
		}
	return &spare_shot;                        /* none free: the caller sets up one that is not in play */
}

/* The pods beside the ship.  A press of fire while one is at rest starts its launch
 * frames.  A cannon ($4902) lets a missile go on the second of them, from 11 lines
 * above it, which flies straight up ($4E50).  A missile launcher ($49C8) shows its
 * first one a tick later and lets two small missiles go with it, from 16 lines above
 * and 3 left and 5 right of it; they fly as shots do ($6086). */
/* A drone's shot or a laser's bolt (game.h: struct x2_mark).  The shots have the first
 * X2_MAX_DOTS places, a bolt any. */
static void spawn_mark(int16_t x, int16_t y, int8_t dx, int8_t dy, uint8_t w, uint8_t power)
{
	struct x2_mark *m = x2_game.marks;
	uint8_t i, places = w == 3 ? X2_MAX_DOTS : X2_MAX_MARKS;

	for (i = 0; i < places; i++, m++)
		if (!m->h)
		{
			m->x = x;
			m->y = y;
			m->dx = dx;
			m->dy = dy;
			m->w = w;
			m->h = w == 3 ? 3 : 32;
			m->power = power;
			return;
		}
}

/* $6A1C: a drone's shot goes its way; one that leaves the screen is gone, and so is one
 * that meets a creature, which takes 1 ($7AF2).  $4848: a laser's bolt is a band 32
 * lines high that goes up 32 a tick from its pod and takes its power off everything
 * in it, every tick, until it is above the screen.  (The original's bolt stays with
 * its pod for its first three ticks; this one goes straight up from where it started.) */
static void move_marks(void)
{
	struct x2_mark *m = x2_game.marks;
	uint8_t i;

	for (i = 0; i < X2_MAX_MARKS; i++, m++)
	{
		if (!m->h)
			continue;
		if (m->h == 3)
		{
			m->x += m->dx;
			m->y += m->dy;
			if ((uint16_t)m->x >= 316 || (uint16_t)m->y >= 188 || far_area_hit(m->x, m->y, m->x + 2, m->y + 2, m->power, 1))
				m->h = 0;
			continue;
		}
		if (m->y < -32)
		{
			m->h = 0;
			continue;
		}
		far_area_hit(m->x, m->y < 0 ? 0 : m->y, m->x + m->w - 1, m->y + 31, m->power, 0);
		m->y -= 32;
	}
}

/* The drone ($454A; it has the mine layer's place and variables): it stays behind the
 * ship and, while fire is held, lets go a ring of shots every sixth tick - four, eight
 * or twelve by its level ($45D4, $45F6, $4638: where each starts from the drone and
 * how far it goes a tick). */
static void update_drone(uint8_t pad)
{
	static const int8_t ring8[8][4] = {{6, -2, 8, 0}, {4, 4, 6, 6}, {-2, 6, 0, 8}, {-8, 4, -6, 6},
	                                   {-10, -2, -8, 0}, {-8, -8, -6, -6}, {-2, -10, 0, -8}, {4, -8, 6, -6}};
	static const int8_t ring12[12][4] = {{6, -2, 8, 0}, {5, 2, 7, 4}, {2, 5, 4, 7}, {-2, 6, 0, 8}, {-6, 5, -4, 7}, {-9, 2, -7, 4},
	                                     {-10, -2, -8, 0}, {-9, -6, -7, -4}, {-6, -9, -4, -7}, {-2, -10, 0, -8}, {2, -9, 4, -7},
	                                     {5, -6, 7, -4}};
	const int8_t *r;
	uint8_t i, level = x2_game.power[X2_SLOT_REAR], n = level == 2 ? 12 : 8;

	x2_game.mine_x = x2_game.ship_x;
	x2_game.mine_y = x2_game.ship_y + 25;
	x2_game.mine_age = (x2_game.mine_age + 1) & 3;
	if (x2_game.mine_state)
		x2_game.mine_state--;
	if (!(pad & X2_PAD_FIRE) || x2_game.mine_state)
		return;
	x2_game.mine_state = 6;
	for (i = level ? 0 : 1; i < n; i += level ? 1 : 2)     /* level 0: every other one of the eight */
	{
		r = level == 2 ? ring12[i] : ring8[i];
		spawn_mark(x2_game.mine_x + r[0], x2_game.mine_y + r[1], r[2], r[3], 3, 1);
	}
}

static void update_launchers(uint8_t pressed)
{
	uint8_t i, cannon;
	int16_t x, y;

	x2_game.flame++;
	for (i = 0; i < X2_MAX_LAUNCHERS; i++)
	{
		if (!x2_game.weapon[X2_SLOT_SIDE + i])
			continue;
		if (x2_game.weapon[X2_SLOT_SIDE + i] == X2_ITEM_LASER)     /* $47A8: a bolt, then six ticks to the next */
		{
			if (x2_game.launch_step[i])
				x2_game.launch_step[i]--;
			else if (pressed)
			{
				cannon = x2_game.power[X2_SLOT_SIDE + i];      /* (its level) */
				x2_game.launch_step[i] = 6;
				sound_effect(X2_FX_LASER, 0);
				spawn_mark(x2_game.ship_x + launcher_dx[i] - 3 - 2 * cannon, x2_game.ship_y + launcher_dy[i] - 24, 0, -32,
				           8 + 4 * cannon, 3 * (cannon + 1));  /* $48F0: its level + 1 times $7AF8 */
			}
			continue;
		}
		cannon = x2_game.weapon[X2_SLOT_SIDE + i] == X2_ITEM_CANNON;
		if (x2_game.launch_step[i] && ++x2_game.launch_step[i] == (cannon ? X2_LAUNCH_STEPS : X2_ROCKET_STEPS))
			x2_game.launch_step[i] = 0;
		if (x2_game.launch_step[i] == 2)
		{
			x = x2_game.ship_x + launcher_dx[i];
			y = x2_game.ship_y + launcher_dy[i];
			if (cannon)
				spawn_from(X2_SHOT_MISSILE, x, y - 11, x2_missile_frames[0], X2_MISSILE_DAMAGE, -X2_MISSILE_SPEED);
			else
			{
				spawn_from(X2_SHOT_ROCKET, x - 3, y - 16, x2_rocket_frames[0], 1, -X2_SHOT_SPEED);
				spawn_from(X2_SHOT_ROCKET, x + 5, y - 16, x2_rocket_frames[0], 1, -X2_SHOT_SPEED);
			}
		}
		else if (pressed && x2_game.launch_step[i] == 0)
		{
			x2_game.launch_step[i] = 1;
			if (cannon)
				sound_effect(X2_FX_CANNON, 0);         /* $494E */
		}
	}
}

static uint8_t flying(uint8_t kind)
{
	uint8_t i;

	for (i = 0; i < X2_MAX_SHOTS; i++)
		if (x2_game.shots[i].active && x2_game.shots[i].kind == kind)
			return 1;
	return 0;
}

static int16_t towards(int16_t from, int16_t to)   /* $4DEE: 8 a tick at most */
{
	int16_t d = to - from;

	return from + (d > 8 ? 8 : d < -8 ? -8 : d);
}

static int16_t within(int16_t v, int16_t top)
{
	return v < 0 ? 0 : v > top ? top : v;
}

/* The electro ball ($469A; it uses the mine layer's variables, having its place).  It
 * rides 25 lines behind the ship.  While fire is held it goes four times as far as
 * the ship moves, anywhere on the screen, and the first creature it touches in a tick
 * takes 4 ($7AEC); with fire let go it comes back, 8 a tick at most each way.  (The
 * original docks it and the mine layer where the ship was four ticks ago, $46C; here
 * that is where the ship is.) */
static void update_ball(uint8_t pad)
{
	if (++x2_game.mine_age >= 9)
		x2_game.mine_age = 0;
	if (x2_game.mine_state == 2)
	{
		x2_game.mine_x = towards(x2_game.mine_x, x2_game.ship_x);
		x2_game.mine_y = towards(x2_game.mine_y, x2_game.ship_y + 25);
		if (x2_game.mine_x == x2_game.ship_x && x2_game.mine_y == x2_game.ship_y + 25)
			x2_game.mine_state = 0;
		return;
	}
	if (!(pad & X2_PAD_FIRE))
	{
		if (x2_game.mine_state)
			x2_game.mine_state = 2;
		else
		{
			x2_game.mine_x = x2_game.ship_x;
			x2_game.mine_y = x2_game.ship_y + 25;
		}
		return;
	}
	if (x2_game.mine_state)
	{
		x2_game.mine_x = within(x2_game.mine_x + 4 * (x2_game.ship_x - ship_was_x), 319);
		x2_game.mine_y = within(x2_game.mine_y + 4 * (x2_game.ship_y - ship_was_y), 191);
	}
	x2_game.mine_state = 1;
	if (far_area_hit(x2_game.mine_x - 4, x2_game.mine_y - 4, x2_game.mine_x + 3, x2_game.mine_y + 3, 4, 1))
		sound_effect(X2_FX_BALL, 0);                   /* $46E0 */
}

/* The weapons that are objects of their own.
 *   Bomb ($5E5A): with fire, one at a time and 16 ticks apart, from 12 lines above the
 *   ship; it rises for (its height / 16) + 4 ticks.
 *   Homing missiles ($5F0C): with fire, four at once - up-left, down-left, down-right,
 *   up-right - when none is in flight and 19 ticks after the last.
 *   Mine layer ($4BAC): it sits 25 lines behind the ship.  Held fire sends it up 12 lines
 *   a tick to the top of the screen; from there on the stick moves it, 8 a tick, and it
 *   leaves a mine whenever it is 32 from the last one, ten at most.  With fire let go it
 *   comes back, and the mines go off one after the other. */
static void update_weapons(uint8_t pad, uint8_t fire)
{
	uint8_t rear = x2_game.weapon[X2_SLOT_REAR], extra = x2_game.weapon[X2_SLOT_EXTRA], held = (pad & X2_PAD_FIRE) != 0, i;
	struct x2_shot *s;
	int16_t dx, dy;

	if (x2_game.bomb_wait >= 0)
		x2_game.bomb_wait--;
	if (x2_game.homing_wait >= 0)
		x2_game.homing_wait--;
	if (fire && extra == X2_ITEM_BOMB && x2_game.bomb_wait < 0 && !flying(X2_SHOT_BOMB))
	{
		x2_game.bomb_wait = 15;
		s = spawn_from(X2_SHOT_BOMB, x2_game.ship_x, x2_game.ship_y - 12, x2_bomb_frames[0], 8, 0);
		s->count = -(int8_t)(((uint16_t)s->y >> 4) + 4);
	}
	if (fire && (rear == X2_ITEM_HOMING || extra == X2_ITEM_HOMING) && x2_game.homing_wait < 0 && !flying(X2_SHOT_HOMING))
	{
		x2_game.homing_wait = 18;
		sound_effect(X2_FX_HOMING, 0);                 /* $5F4A */
		for (i = 7; i < 8; i -= 2)
		{
			s = spawn_from(X2_SHOT_HOMING, x2_game.ship_x, x2_game.ship_y, x2_homing_frames[i * 3], 1, 0);
			s->dir = i;
			s->count = 13;
		}
	}
	if (rear == X2_ITEM_BALL)
	{
		update_ball(pad);
		return;
	}
	if (rear == X2_ITEM_DRONE)
	{
		update_drone(pad);
		return;
	}
	if (rear != X2_ITEM_MINES && rear != X2_ITEM_SUPER_MINES)
		return;
	if (++x2_game.mine_age >= 6)
		x2_game.mine_age = 0;
	switch (x2_game.mine_state)
	{
	case 0:
		x2_game.mine_x = x2_game.ship_x;
		x2_game.mine_y = x2_game.ship_y + 25;
		if (held)
			x2_game.mine_state = 1;
		break;
	case 1:
		if (!held)
			x2_game.mine_state = 3;
		else if (x2_game.mine_y > 16)
			x2_game.mine_y -= 12;
		else
			x2_game.mine_state = 2;
		break;
	case 2:
		if (!held)
		{
			x2_game.mine_state = 3;
			break;
		}
		if ((pad & X2_PAD_LEFT) && (x2_game.mine_x -= 8) < 0)
			x2_game.mine_x = 0;
		if ((pad & X2_PAD_RIGHT) && (x2_game.mine_x += 8) > 319)
			x2_game.mine_x = 319;
		if ((pad & X2_PAD_UP) && (x2_game.mine_y -= 8) < 0)
			x2_game.mine_y = 0;
		if ((pad & X2_PAD_DOWN) && (x2_game.mine_y += 8) > 191)
			x2_game.mine_y = 191;
		dx = x2_game.mine_last_x - x2_game.mine_x;
		dy = x2_game.mine_last_y - x2_game.mine_y;
		if (x2_game.mines == X2_MINES_MAX || ((dx < 0 ? -dx : dx) < 32 && (dy < 0 ? -dy : dy) < 32))
			break;
		x2_game.mine_last_x = x2_game.mine_x;
		x2_game.mine_last_y = x2_game.mine_y;
		s = spawn_from(X2_SHOT_MINE, x2_game.mine_x, x2_game.mine_y, 0, 0, 0);
		if (s == &spare_shot)
			break;
		s->age = x2_game.mine_age;
		s->dir = rear == X2_ITEM_SUPER_MINES ? 3 : 0;
		s->frame = x2_mine_frames[s->dir + (s->age >> 1)];
		s->aim = x2_game.power[X2_SLOT_REAR];
		s->count = -4 * (int8_t)++x2_game.mines;   /* so they go off four ticks apart */
		break;
	default:
		x2_game.mine_x = towards(x2_game.mine_x, x2_game.ship_x);
		x2_game.mine_y = towards(x2_game.mine_y, x2_game.ship_y + 25);
		if (x2_game.mine_x == x2_game.ship_x && x2_game.mine_y == x2_game.ship_y + 25)
			x2_game.mine_state = 0;
		break;
	}
}

/* Fire: a volley when it is pressed ($104A) and, while it is held, another whenever a
 * count that goes down by the autofire level each tick runs out ($6C40) - every eighth
 * tick to start with.  Each weapon answers in its own way:
 *   forward shot ($5DC8)  one shot straight up from the nose;
 *   double shot ($43B8)   two, side by side;
 *   rear shot ($5E18)     one straight back;
 *   side shot ($5DE8)     one to the left and one to the right. */
static void fire_gun(uint8_t pad)
{
	uint8_t fire = (pad & X2_PAD_FIRE) && !x2_game.fire_held, p = x2_game.power[X2_SLOT_NOSE];

	if (!(pad & X2_PAD_FIRE))
		x2_game.fire_count = (int8_t)x2_game.fire_period;
	else if ((x2_game.fire_count -= (int8_t)x2_game.autofire) <= 0)
	{
		x2_game.fire_count += (int8_t)x2_game.fire_period;
		fire = 1;
	}
	update_launchers(fire);
	update_weapons(pad, fire);
	if (x2_game.rear_step && ++x2_game.rear_step == X2_REAR_STEPS)
		x2_game.rear_step = 0;
	if (fire)
	{
		x2_game.volleys++;
		if (x2_game.weapon[X2_SLOT_NOSE] == X2_ITEM_DOUBLE)
		{
			spawn_shot(0, -X2_SHOT_SPEED, -5, -12, x2_gun_frames[p], p);
			spawn_shot(0, -X2_SHOT_SPEED, 6, -12, x2_gun_frames[p], p);
		}
		else
			spawn_shot(0, -X2_SHOT_SPEED, 0, -6, x2_gun_frames[p], p);
		if (x2_game.weapon[X2_SLOT_REAR] == X2_ITEM_REAR_SHOT)
		{
			p = x2_game.power[X2_SLOT_REAR];
			spawn_shot(0, X2_SHOT_SPEED, 0, 18, x2_rear_frames[p], p);
			x2_game.rear_step = 1;
		}
		if (x2_game.weapon[X2_SLOT_EXTRA] == X2_ITEM_SIDE_SHOT)
		{
			p = x2_game.power[X2_SLOT_EXTRA];
			spawn_shot(-X2_SHOT_SPEED, 0, -2, -3, x2_left_frames[p], p);
			spawn_shot(X2_SHOT_SPEED, 0, 2, -3, x2_right_frames[p], p);
		}
	}
	x2_game.fire_held = (pad & X2_PAD_FIRE) != 0;
}

/* $4B12: up 6 lines a tick, three ticks' wait, then four big blasts and 8 damage to the
 * first thing within 32. */
static void move_bomb(struct x2_shot *s)
{
	if (++s->age == 6)
		s->age = 0;
	s->frame = x2_bomb_frames[s->age];
	if (s->count < 0)
	{
		s->count++;
		s->y -= 6;
	}
	else if (s->count == 0)
		s->count = 3;
	else if (--s->count == 0)
	{
		far_go_off(s, 4, -20, 40, 1);
		far_area_hit(s->x - 32, s->y - 32, s->x + 31, s->y + 31, s->damage, 1);
	}
}

/* $4BF6: a mine waits while fire is held, then for its turn; three blasts, and damage
 * to everything within 16 (small ones, 4) or 24 (big ones, 6). */
static void move_mine(struct x2_shot *s, uint8_t held)
{
	uint8_t big = s->aim != 0;

	if (++s->age == 6)
		s->age = 0;
	s->frame = x2_mine_frames[s->dir + (s->age >> 1)];
	if (held || ++s->count)
		return;
	x2_game.mines--;
	if (big)
	{
		far_go_off(s, 3, -18, 20, 1);
		far_area_hit(s->x - 24, s->y - 24, s->x + 23, s->y + 23, 6, 0);
	}
	else
	{
		far_go_off(s, 3, -8, 16, 0);
		far_area_hit(s->x - 16, s->y - 16, s->x + 16, s->y + 16, 4, 0);
	}
}

static const int8_t homing_dx[8] = {0, 4, 5, 4, 0, -4, -5, -4};    /* $4340 */

static const int8_t homing_dy[8] = {-5, -4, 0, 4, 5, 4, 0, -4};    /* $4330 */

/* $4210: five ticks out the way it was launched, eight ticks where that got it, then
 * after something picked at random ($2C68): every third tick it turns one eighth
 * towards it.  With nothing to go after it bursts.  Returns 0 when it is gone or has
 * no place to test. */
static uint8_t move_homing(struct x2_shot *s)
{
	uint8_t j, n = 0;
	int16_t x, y;
	int8_t d;

	if (++s->age == 0)
		s->age = 10;
	s->frame = x2_homing_frames[s->dir * 3 + (s->age < 10 ? 0 : 1 + (s->age & 1))];   /* $3102: one for ten ticks, then two in turn */
	if (s->count > 0)
	{
		if (--s->count < 8)
			return 1;
	}
	else
	{
		if (!s->aim || !far_homing_at(s->aim, &x, &y))
		{
			s->aim = 0;
			for (j = 1; j <= HOMING_BODY; j++)         /* each one there is as likely as the next */
				if (far_homing_at(j, &x, &y) && random_below(++n) == 0)
					s->aim = j;
			if (!s->aim)
			{
				far_go_off(s, 1, 0, 1, 0);
				return 0;
			}
			far_homing_at(s->aim, &x, &y);
		}
		if (s->count == 0 || ++s->count == 0)
		{
			d = (int8_t)(aim(x + 2 - s->x, y + 2 - s->y) - s->dir);
			if (d)
			{
				s->dir = (s->dir + ((d & 7) < 4 ? 1 : 7)) & 7;
				s->count = -3;
				s->age = 10;
				s->frame = x2_homing_frames[s->dir * 3 + 1];
			}
		}
	}
	s->y += homing_dy[s->dir];
	s->x += homing_dx[s->dir];
	if ((uint16_t)s->y >= 192 || (uint16_t)s->x >= 320)
		s->active = 0;
	return s->active;
}
