// LCD Racer: a three-lane dodging game in the style of 80s LCD handhelds.
// Up = left lane, Down = right lane, Select = start / pause.
#include <pebble.h>

#define LANES 3
#define ROWS 6               // row 0 is the top, row ROWS-1 is the player's
#define PLAYER_ROW (ROWS - 1)
#define START_LIVES 3
#define STEP_START_MS 650
#define STEP_MIN_MS 170
#define STEP_DEC_MS 12       // speed-up for every car dodged
#define CRASH_BLINKS 8
#define PERSIST_HISCORE 1

typedef enum { ST_TITLE, ST_PLAY, ST_PAUSE, ST_CRASH, ST_OVER } State;

static Window *s_window;
static Layer *s_canvas;
static AppTimer *s_timer;

static State s_state = ST_TITLE;
static bool s_grid[ROWS][LANES];
static int s_player = 1;
static int s_lives = START_LIVES;
static int s_score = 0;
static int s_hiscore = 0;
static int s_step_ms = STEP_START_MS;
static int s_tick = 0;          // animates the roadside markings
static int s_blink = 0;         // blink counter after a crash
static int s_gap = 0;           // forced empty rows after a double row
static bool s_new_record = false;

// ---------------------------------------------------------------- geometry

typedef struct {
  GRect field;     // play area
  int cell_w, cell_h;
  int header_h;
} Geo;

static Geo geo(GRect b) {
  Geo g;
  g.header_h = b.size.h / 7;
  int side = b.size.w / 10;                 // roadsides
  g.field = GRect(side, g.header_h, b.size.w - 2 * side, b.size.h - g.header_h);
  g.cell_w = g.field.size.w / LANES;
  g.cell_h = g.field.size.h / ROWS;
  return g;
}

static GRect cell_rect(const Geo *g, int row, int lane) {
  return GRect(g->field.origin.x + lane * g->cell_w,
               g->field.origin.y + row * g->cell_h,
               g->cell_w, g->cell_h);
}

// ---------------------------------------------------------------- drawing

// Top-down car built from rectangles so it scales with the screen.
// "ghost" = an unlit LCD segment, drawn as a faint dot pattern.
static void fill_px(GContext *ctx, GRect r, bool ghost) {
  if (!ghost) {
    graphics_fill_rect(ctx, r, 0, GCornerNone);
    return;
  }
  // sparse dot grid, like an unlit LCD segment
  for (int y = r.origin.y + (r.origin.y & 1); y < r.origin.y + r.size.h; y += 2) {
    for (int x = r.origin.x + ((y >> 1) & 1); x < r.origin.x + r.size.w; x += 4) {
      graphics_draw_pixel(ctx, GPoint(x, y));
    }
  }
}

static void draw_car(GContext *ctx, GRect cell, bool ghost, bool facing_down) {
  int w = cell.size.w * 6 / 10;
  int h = cell.size.h * 8 / 10;
  int x = cell.origin.x + (cell.size.w - w) / 2;
  int y = cell.origin.y + (cell.size.h - h) / 2;
  int wheel_w = w / 5 > 2 ? w / 5 : 2;
  int wheel_h = h / 4;

  // body
  fill_px(ctx, GRect(x + wheel_w, y, w - 2 * wheel_w, h), ghost);
  // wheels
  fill_px(ctx, GRect(x, y + h / 8, wheel_w, wheel_h), ghost);
  fill_px(ctx, GRect(x + w - wheel_w, y + h / 8, wheel_w, wheel_h), ghost);
  fill_px(ctx, GRect(x, y + h - h / 8 - wheel_h, wheel_w, wheel_h), ghost);
  fill_px(ctx, GRect(x + w - wheel_w, y + h - h / 8 - wheel_h, wheel_w, wheel_h), ghost);

  if (!ghost) {
    // white windscreen shows which way the car faces
    int ww = w - 2 * wheel_w - 4;
    int wh = h / 6 > 2 ? h / 6 : 2;
    int wy = facing_down ? y + h - h / 4 - wh : y + h / 4;
    if (ww > 0) {
      graphics_context_set_fill_color(ctx, GColorWhite);
      graphics_fill_rect(ctx, GRect(x + wheel_w + 2, wy, ww, wh), 0, GCornerNone);
      graphics_context_set_fill_color(ctx, GColorBlack);
    }
  }
}

static void draw_road(GContext *ctx, const Geo *g, GRect b) {
  graphics_context_set_stroke_color(ctx, GColorBlack);
  int top = g->field.origin.y;
  int bottom = b.size.h;
  int left = g->field.origin.x - 2;
  int right = g->field.origin.x + g->field.size.w + 1;
  graphics_draw_line(ctx, GPoint(left, top), GPoint(left, bottom));
  graphics_draw_line(ctx, GPoint(right, top), GPoint(right, bottom));

  // roadside markings that "scroll" downwards
  int seg = g->cell_h / 2;
  int off = (s_tick % 2) * seg;
  for (int y = top - seg + off; y < bottom; y += 2 * seg) {
    int y0 = y < top ? top : y;
    int y1 = y + seg;
    if (y1 <= y0) continue;
    graphics_fill_rect(ctx, GRect(left - 5, y0, 3, y1 - y0), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(right + 3, y0, 3, y1 - y0), 0, GCornerNone);
  }

  // dotted lane dividers
  for (int l = 1; l < LANES; l++) {
    int x = g->field.origin.x + l * g->cell_w;
    for (int y = top + off / 2; y < bottom; y += 6) {
      graphics_draw_line(ctx, GPoint(x, y), GPoint(x, y + 2));
    }
  }
}

static void draw_header(GContext *ctx, const Geo *g, GRect b) {
  graphics_context_set_text_color(ctx, GColorBlack);
  char buf[8];
  snprintf(buf, sizeof(buf), "%03d", s_score);
  graphics_draw_text(ctx, buf, fonts_get_system_font(FONT_KEY_LECO_20_BOLD_NUMBERS),
                     GRect(4, -2, b.size.w / 2, g->header_h), GTextOverflowModeFill,
                     GTextAlignmentLeft, NULL);
  // lives: small squares on the right
  int sz = g->header_h / 3;
  for (int i = 0; i < START_LIVES; i++) {
    GRect r = GRect(b.size.w - 6 - (i + 1) * (sz + 4), (g->header_h - sz) / 2, sz, sz);
    if (i < s_lives) graphics_fill_rect(ctx, r, 0, GCornerNone);
    else graphics_draw_rect(ctx, r);
  }
  graphics_draw_line(ctx, GPoint(0, g->header_h - 1), GPoint(b.size.w, g->header_h - 1));
}

static void draw_box(GContext *ctx, GRect b, const char *title, const char *body) {
  int w = b.size.w - 20;
  int h = b.size.h / 2;
  GRect box = GRect(10, (b.size.h - h) / 2, w, h);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, box, 4, GCornersAll);
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_draw_round_rect(ctx, box, 4);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(box.origin.x, box.origin.y + 2, w, 28), GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, body, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                     GRect(box.origin.x + 4, box.origin.y + 30, w - 8, h - 32),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  graphics_context_set_fill_color(ctx, GColorBlack);
}

static void canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  Geo g = geo(b);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_context_set_stroke_color(ctx, GColorBlack);

  draw_header(ctx, &g, b);
  draw_road(ctx, &g, b);

  // every LCD "segment": dotted when off, solid black when on
  for (int r = 0; r < ROWS; r++) {
    for (int l = 0; l < LANES; l++) {
      GRect c = cell_rect(&g, r, l);
      bool on;
      bool facing_down = true;
      if (r == PLAYER_ROW && l == s_player) {
        on = !(s_state == ST_CRASH && (s_blink & 1));
        facing_down = false;
      } else {
        on = s_grid[r][l];
      }
      draw_car(ctx, c, !on, facing_down);
    }
  }

  char body[64];
  switch (s_state) {
    case ST_TITLE:
      snprintf(body, sizeof(body), "SELECT to start\nBest: %d", s_hiscore);
      draw_box(ctx, b, "LCD RACER", body);
      break;
    case ST_PAUSE:
      draw_box(ctx, b, "PAUSED", "SELECT to resume");
      break;
    case ST_OVER:
      snprintf(body, sizeof(body), "%s%d\nSELECT to retry", s_new_record ? "New best! " : "Score: ",
               s_score);
      draw_box(ctx, b, "GAME OVER", body);
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------- game logic

static void schedule(int ms);

static void clear_grid(void) {
  memset(s_grid, 0, sizeof(s_grid));
  s_gap = 2;
}

static void new_game(void) {
  clear_grid();
  s_player = 1;
  s_lives = START_LIVES;
  s_score = 0;
  s_step_ms = STEP_START_MS;
  s_new_record = false;
  s_state = ST_PLAY;
  schedule(s_step_ms);
}

static void spawn_row(void) {
  for (int l = 0; l < LANES; l++) s_grid[0][l] = false;
  if (s_gap > 0) {
    s_gap--;
    return;
  }
  int roll = rand() % 100;
  int density = 35 + s_score / 3;          // more traffic as the score grows
  if (density > 70) density = 70;
  if (roll >= density) return;             // empty row

  int a = rand() % LANES;
  s_grid[0][a] = true;
  // sometimes two cars, never three, followed by an empty row so it stays passable
  if (s_score > 8 && rand() % 100 < 30) {
    int b2 = (a + 1 + rand() % (LANES - 1)) % LANES;
    s_grid[0][b2] = true;
    s_gap = 1;
  }
}

static void crash(void) {
  s_lives--;
  s_state = ST_CRASH;
  s_blink = CRASH_BLINKS;
  vibes_short_pulse();
  schedule(140);
}

static bool collides(void) { return s_grid[PLAYER_ROW][s_player]; }

static void game_step(void) {
  // cars in the last row leave the screen: one point each
  for (int l = 0; l < LANES; l++) {
    if (s_grid[PLAYER_ROW][l]) {
      s_score++;
      if (s_step_ms > STEP_MIN_MS) s_step_ms -= STEP_DEC_MS;
    }
  }
  for (int r = PLAYER_ROW; r > 0; r--) {
    for (int l = 0; l < LANES; l++) s_grid[r][l] = s_grid[r - 1][l];
  }
  spawn_row();
  s_tick++;

  if (collides()) {
    // the car that hits us does not count as dodged
    crash();
  } else {
    schedule(s_step_ms);
  }
}

static void crash_step(void) {
  if (--s_blink > 0) {
    schedule(140);
  } else if (s_lives <= 0) {
    s_state = ST_OVER;
    if (s_score > s_hiscore) {
      s_hiscore = s_score;
      s_new_record = true;
      persist_write_int(PERSIST_HISCORE, s_hiscore);
    }
    vibes_long_pulse();
  } else {
    clear_grid();
    s_state = ST_PLAY;
    schedule(s_step_ms);
  }
}

static void timer_cb(void *data) {
  s_timer = NULL;
  if (s_state == ST_PLAY) game_step();
  else if (s_state == ST_CRASH) crash_step();
  layer_mark_dirty(s_canvas);
}

static void schedule(int ms) {
  if (s_timer) app_timer_cancel(s_timer);
  s_timer = app_timer_register(ms, timer_cb, NULL);
}

static void move(int dir) {
  if (s_state != ST_PLAY) return;
  int np = s_player + dir;
  if (np < 0 || np >= LANES) return;
  s_player = np;
  if (collides()) crash();
  layer_mark_dirty(s_canvas);
}

// ---------------------------------------------------------------- buttons

static void up_click(ClickRecognizerRef r, void *ctx) { move(-1); }
static void down_click(ClickRecognizerRef r, void *ctx) { move(+1); }

static void select_click(ClickRecognizerRef r, void *ctx) {
  switch (s_state) {
    case ST_TITLE:
    case ST_OVER:
      new_game();
      break;
    case ST_PLAY:
      s_state = ST_PAUSE;
      if (s_timer) { app_timer_cancel(s_timer); s_timer = NULL; }
      break;
    case ST_PAUSE:
      s_state = ST_PLAY;
      schedule(s_step_ms);
      break;
    default:
      break;
  }
  layer_mark_dirty(s_canvas);
}

static void back_click(ClickRecognizerRef r, void *ctx) {
  if (s_state == ST_PLAY) {
    // pause instead of quitting in the middle of a game
    select_click(r, ctx);
  } else {
    window_stack_pop(true);
  }
}

static void click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_UP, up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, down_click);
  window_single_click_subscribe(BUTTON_ID_SELECT, select_click);
  window_single_click_subscribe(BUTTON_ID_BACK, back_click);
}

// ---------------------------------------------------------------- touch

// On touch watches (Pebble Time 2, Pebble Round 2): tap the left or right half
// of the screen to change lane. Outside a game, any tap starts or resumes.
static void touch_handler(const TouchEvent *event, void *context) {
  if (event->type != TouchEvent_Touchdown || event->non_navigational) return;
  if (s_state == ST_PLAY) {
    GRect b = layer_get_bounds(s_canvas);
    move(event->x < b.size.w / 2 ? -1 : +1);
  } else if (s_state != ST_CRASH) {
    select_click(NULL, NULL);
  }
}

// ---------------------------------------------------------------- app

static void focus_handler(bool in_focus) {
  // pause if a notification arrives mid-game
  if (!in_focus && s_state == ST_PLAY) {
    s_state = ST_PAUSE;
    if (s_timer) { app_timer_cancel(s_timer); s_timer = NULL; }
    layer_mark_dirty(s_canvas);
  }
}

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);
}

static void window_unload(Window *window) { layer_destroy(s_canvas); }

static void init(void) {
  srand(time(NULL));
  if (persist_exists(PERSIST_HISCORE)) s_hiscore = persist_read_int(PERSIST_HISCORE);
  clear_grid();
  s_window = window_create();
  window_set_click_config_provider(s_window, click_config);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = window_load,
    .unload = window_unload,
  });
  window_stack_push(s_window, true);
  app_focus_service_subscribe(focus_handler);
  touch_service_subscribe(touch_handler, NULL);
}

static void deinit(void) {
  if (s_timer) app_timer_cancel(s_timer);
  app_focus_service_unsubscribe();
  touch_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
