#include <pebble.h>

#define BACKGROUND_COLOR GColorFromRGB(0, 0, 0)
#define ACCENT_COLOR GColorFromRGB(0, 229, 255)
#define ACCENT_DIM_COLOR GColorFromRGB(0, 110, 130)
#define TEXT_COLOR GColorFromRGB(255, 255, 255)
#define WARNING_COLOR GColorFromRGB(255, 176, 0)
#define TRACK_COLOR GColorFromRGB(60, 60, 60)

#define NUM_STARS 42
#define STAR_LEVELS 5
#define LOW_BATTERY_THRESHOLD 20

typedef struct {
  uint8_t x;
  uint8_t y;
  uint8_t phase;
  uint8_t speed;
  uint8_t cyan;
} Star;

static Window *s_window;
static Layer *s_canvas_layer;

static struct tm s_now;
static uint32_t s_ticks;
static int s_battery_percent = 100;
static bool s_battery_charging = false;

static GFont s_font_display;
static GFont s_font_label;
static GFont s_font_value;

static Star s_stars[NUM_STARS];

static char s_time_text[16];
static char s_date_text[44];
static char s_seconds_text[8];
static char s_battery_text[16];
static char s_steps_text[16];

static uint32_t s_rng_state = 0x5F3A91C7;

static uint32_t next_random(void) {
  s_rng_state = s_rng_state * 1664525 + 1013904223;
  return s_rng_state;
}

static void init_stars(void) {
  for (int i = 0; i < NUM_STARS; i++) {
    s_stars[i].x = next_random() % 200;
    s_stars[i].y = next_random() % 228;
    s_stars[i].phase = next_random() % 8;
    s_stars[i].speed = 1 + next_random() % 3;
    s_stars[i].cyan = (next_random() % 10) >= 7;
  }
}

static int star_level(const Star *star) {
  uint32_t t = (s_ticks / star->speed + star->phase) % 8;
  return t < 4 ? (int)t : 8 - (int)t;
}

static GColor star_color(const Star *star, int level) {
  static const uint8_t cyan_levels[STAR_LEVELS][3] = {
    {0, 40, 50}, {0, 90, 110}, {0, 150, 175}, {0, 200, 225}, {0, 229, 255}
  };
  static const uint8_t gray_levels[STAR_LEVELS] = {40, 90, 150, 210, 255};
  if (star->cyan) {
    return GColorFromRGB(cyan_levels[level][0], cyan_levels[level][1], cyan_levels[level][2]);
  }
  return GColorFromRGB(gray_levels[level], gray_levels[level], gray_levels[level]);
}

static void text_to_upper(char *s) {
  for (; *s; s++) {
    if (*s >= 'a' && *s <= 'z') {
      *s = (char)(*s - ('a' - 'A'));
    }
  }
}

static void format_thousands(int value, char *out, size_t out_size) {
  char digits[16];
  snprintf(digits, sizeof(digits), "%d", value);
  int len = (int)strlen(digits);
  int total = len + (len - 1) / 3;
  if (total >= (int)out_size) {
    snprintf(out, out_size, "%d", value);
    return;
  }
  out[total] = '\0';
  int j = total - 1;
  int count = 0;
  for (int idx = len - 1; idx >= 0; idx--) {
    out[j--] = digits[idx];
    if (++count % 3 == 0 && idx > 0) {
      out[j--] = ',';
    }
  }
}

static void draw_text(GContext *ctx, const char *text, GFont font, GRect box,
                      GColor color, GTextAlignment align) {
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeWordWrap, align, NULL);
}

static void draw_corner_brackets(GContext *ctx, GRect bounds) {
  const int inset = 5;
  const int arm = 14;
  int left = bounds.origin.x + inset;
  int top = bounds.origin.y + inset;
  int right = bounds.origin.x + bounds.size.w - inset - 1;
  int bottom = bounds.origin.y + bounds.size.h - inset - 1;
  graphics_context_set_stroke_color(ctx, ACCENT_DIM_COLOR);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_line(ctx, GPoint(left, top), GPoint(left + arm, top));
  graphics_draw_line(ctx, GPoint(left, top), GPoint(left, top + arm));
  graphics_draw_line(ctx, GPoint(right, top), GPoint(right - arm, top));
  graphics_draw_line(ctx, GPoint(right, top), GPoint(right, top + arm));
  graphics_draw_line(ctx, GPoint(left, bottom), GPoint(left + arm, bottom));
  graphics_draw_line(ctx, GPoint(left, bottom), GPoint(left, bottom - arm));
  graphics_draw_line(ctx, GPoint(right, bottom), GPoint(right - arm, bottom));
  graphics_draw_line(ctx, GPoint(right, bottom), GPoint(right, bottom - arm));
}

static void draw_reticle(GContext *ctx, GPoint center, int radius) {
  graphics_context_set_stroke_color(ctx, ACCENT_COLOR);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, center, radius);
  graphics_draw_line(ctx, GPoint(center.x - radius - 3, center.y),
                     GPoint(center.x + radius + 3, center.y));
  graphics_draw_line(ctx, GPoint(center.x, center.y - radius - 3),
                     GPoint(center.x, center.y + radius + 3));
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, BACKGROUND_COLOR);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  for (int i = 0; i < NUM_STARS; i++) {
    graphics_context_set_fill_color(ctx, star_color(&s_stars[i], star_level(&s_stars[i])));
    graphics_fill_rect(ctx, GRect(s_stars[i].x, s_stars[i].y, 1, 1), 0, GCornerNone);
  }

  draw_corner_brackets(ctx, bounds);

  draw_reticle(ctx, GPoint(18, 20), 6);
  draw_text(ctx, "STARFIELD", s_font_label, GRect(32, 8, 100, 24), ACCENT_COLOR,
            GTextAlignmentLeft);

  snprintf(s_seconds_text, sizeof(s_seconds_text), ":%02d", s_now.tm_sec);
  draw_text(ctx, s_seconds_text, s_font_label, GRect(130, 8, 60, 24), TEXT_COLOR,
            GTextAlignmentRight);

  strftime(s_time_text, sizeof(s_time_text), "%H:%M", &s_now);
  draw_text(ctx, s_time_text, s_font_display, GRect(0, 46, 200, 62), TEXT_COLOR,
            GTextAlignmentCenter);

  strftime(s_date_text, sizeof(s_date_text), "%a %d %b", &s_now);
  text_to_upper(s_date_text);
  draw_text(ctx, s_date_text, s_font_value, GRect(0, 110, 200, 28), ACCENT_COLOR,
            GTextAlignmentCenter);

  graphics_context_set_fill_color(ctx, TRACK_COLOR);
  graphics_fill_rect(ctx, GRect(20, 148, 160, 2), 0, GCornerNone);
  int progress_width = (s_now.tm_sec * 160) / 59;
  if (progress_width > 0) {
    graphics_context_set_fill_color(ctx, ACCENT_COLOR);
    graphics_fill_rect(ctx, GRect(20, 148, progress_width, 2), 0, GCornerNone);
  }

  draw_text(ctx, "BATTERY", s_font_label, GRect(10, 164, 90, 24), ACCENT_COLOR,
            GTextAlignmentLeft);
  draw_text(ctx, "STEPS", s_font_label, GRect(100, 164, 90, 24), ACCENT_COLOR,
            GTextAlignmentRight);

  snprintf(s_battery_text, sizeof(s_battery_text), "%d%%", s_battery_percent);
  GColor battery_color = TEXT_COLOR;
  if (s_battery_charging) {
    battery_color = ACCENT_COLOR;
  } else if (s_battery_percent <= LOW_BATTERY_THRESHOLD) {
    battery_color = WARNING_COLOR;
  }
  draw_text(ctx, s_battery_text, s_font_value, GRect(10, 190, 80, 28), battery_color,
            GTextAlignmentLeft);

  int steps = 0;
#if defined(PBL_HEALTH)
  steps = (int)health_service_sum_today(HealthMetricStepCount);
#endif
  char steps_str[16];
  format_thousands(steps, steps_str, sizeof(steps_str));
  snprintf(s_steps_text, sizeof(s_steps_text), "%s", steps_str);
  draw_text(ctx, s_steps_text, s_font_value, GRect(100, 190, 90, 28), TEXT_COLOR,
            GTextAlignmentRight);
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  (void)units_changed;
  s_now = *tick_time;
  s_ticks++;
  layer_mark_dirty(s_canvas_layer);
}

static void battery_handler(BatteryChargeState state) {
  s_battery_percent = state.charge_percent;
  s_battery_charging = state.is_charging || state.is_plugged;
  layer_mark_dirty(s_canvas_layer);
}

#if defined(PBL_HEALTH)
static void health_handler(HealthEventType event, void *context) {
  (void)context;
  if (event == HealthEventMovementUpdate || event == HealthEventSignificantUpdate) {
    layer_mark_dirty(s_canvas_layer);
  }
}
#endif

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  s_canvas_layer = layer_create(layer_get_bounds(window_layer));
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(window_layer, s_canvas_layer);
}

static void main_window_unload(Window *window) {
  (void)window;
  layer_destroy(s_canvas_layer);
}

static void init(void) {
  s_font_display = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_MARATHONSHAPIRO_WIDE65_54));
  s_font_label = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_KHINTERFERENCE_REGULAR_20));
  s_font_value = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_KHINTERFERENCE_REGULAR_23));

  init_stars();

  time_t now = time(NULL);
  s_now = *localtime(&now);
  BatteryChargeState charge = battery_state_service_peek();
  s_battery_percent = charge.charge_percent;
  s_battery_charging = charge.is_charging || charge.is_plugged;

  s_window = window_create();
  window_set_background_color(s_window, BACKGROUND_COLOR);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = main_window_load,
    .unload = main_window_unload,
  });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(SECOND_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
#if defined(PBL_HEALTH)
  health_service_events_subscribe(health_handler, NULL);
#endif
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
#if defined(PBL_HEALTH)
  health_service_events_unsubscribe();
#endif
  fonts_unload_custom_font(s_font_display);
  fonts_unload_custom_font(s_font_label);
  fonts_unload_custom_font(s_font_value);
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
