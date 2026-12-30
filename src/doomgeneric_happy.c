// Doom as an app inside of HappyScreen: the picture goes to its page, and the fingers
// on that come from there. The standalone version is doomgeneric_c5.c, the sound of
// both is i_c5sound.c. See ../README.md.
#include "doomgeneric.h"

#include "happyapp.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "doomkeys.h"
#include "doomstat.h"
#include "doomtype.h"
#include "g_game.h"
#include "happy_list.h"
#include "i_system.h"
#include "i_video.h"

// The game's own picture. HappyScreen makes it as large as the screen, on a Creator 5
// with its 2D engine, so all of it is drawn at this size. Each pixel is the number of one
// of the 256 colours, as the game has them: that engine makes colours of them too.
#define SCREEN_W DOOMGENERIC_RESX
#define SCREEN_H DOOMGENERIC_RESY
#define MAX_FINGERS 10
#define KEY_QUEUE 64

// The movement cross: a 3x3 grid, so its corners press two directions at once
#define CROSS_X 2
#define CROSS_Y 104
#define CROSS_CELL 30

typedef struct {
  int x, y, w, h;
  const char *label;
  unsigned char key;
  int held;
} button_t;

enum { UI_UP, UI_DOWN, UI_LEFT, UI_RIGHT,
       UI_MENU, UI_MAP, UI_YES, UI_OK, UI_WPN, UI_USE, UI_FIRE, UI_COUNT };

static button_t buttons[UI_COUNT] = {
  [UI_UP]    = {CROSS_X + CROSS_CELL,     CROSS_Y,                  CROSS_CELL, CROSS_CELL, NULL, KEY_UPARROW, 0},
  [UI_DOWN]  = {CROSS_X + CROSS_CELL,     CROSS_Y + 2 * CROSS_CELL, CROSS_CELL, CROSS_CELL, NULL, KEY_DOWNARROW, 0},
  [UI_LEFT]  = {CROSS_X,                  CROSS_Y + CROSS_CELL,     CROSS_CELL, CROSS_CELL, NULL, KEY_LEFTARROW, 0},
  [UI_RIGHT] = {CROSS_X + 2 * CROSS_CELL, CROSS_Y + CROSS_CELL,     CROSS_CELL, CROSS_CELL, NULL, KEY_RIGHTARROW, 0},
  [UI_MENU]  = {227,   3,  29,  21, "MENU", KEY_ESCAPE, 0},
  [UI_MAP]   = {258,   3,  29,  21, "MAP",  KEY_TAB, 0},
  [UI_YES]   = {289,   3,  29,  21, "YES",  'y', 0},
  [UI_OK]    = {227, 125,  29,  29, "OK",   KEY_ENTER, 0},
  [UI_WPN]   = {258, 125,  29,  29, "WPN",  '1', 0},
  [UI_USE]   = {289, 125,  29,  29, "USE",  KEY_USE, 0},
  [UI_FIRE]  = {227, 156,  91,  40, "FIRE", KEY_FIRE, 0},
};

static happy_app app;
static int asked;  // for a picture
static int playing;
static struct { int down, x, y; } fingers[MAX_FINGERS];
static struct { unsigned char key, pressed; } key_queue[KEY_QUEUE];
static unsigned key_head, key_tail;
static int weapon;

// 5x7 letters for the button labels: one byte per row, low 5 bits
static const struct { char c; unsigned char rows[7]; } font[] = {
  {'A', {14, 17, 17, 31, 17, 17, 17}}, {'E', {31, 16, 16, 30, 16, 16, 31}},
  {'F', {31, 16, 16, 30, 16, 16, 16}}, {'I', {14, 4, 4, 4, 4, 4, 14}},
  {'K', {17, 18, 20, 24, 20, 18, 17}}, {'M', {17, 27, 21, 21, 17, 17, 17}},
  {'N', {17, 25, 21, 19, 17, 17, 17}}, {'O', {14, 17, 17, 17, 17, 17, 14}},
  {'P', {30, 17, 17, 30, 16, 16, 16}}, {'R', {30, 17, 17, 30, 20, 18, 17}},
  {'S', {15, 16, 16, 14, 1, 1, 30}},   {'U', {17, 17, 17, 17, 17, 17, 14}},
  {'W', {17, 17, 17, 21, 21, 27, 17}}, {'Y', {17, 17, 10, 4, 4, 4, 4}},
};

static uint8_t *picture;  // SCREEN_W * SCREEN_H, what is being drawn
static uint32_t palette[256];
// The numbers for the buttons: white, and what each colour turns into under them
static uint8_t white, under_fill[2][256], under_edge[256];

static inline uint8_t *pixel(int x, int y) {
  return picture + y * SCREEN_W + x;
}

static uint8_t nearest(uint32_t colour) {
  int best = 0, least = 1 << 30;
  for (int i = 0; i < 256 && least; i++) {
    const int r = (int)(palette[i] >> 16) - (int)(colour >> 16), g = (int)(palette[i] >> 8 & 255) - (int)(colour >> 8 & 255),
              b = (int)(palette[i] & 255) - (int)(colour & 255), far = r * r + g * g + b * b;
    if (far < least) least = far, best = i;
  }
  return (uint8_t)best;
}

// The game has others for each step of a flash
static void take_palette(void) {
  static const uint32_t fill[2] = {0x303030, 0xe03020}, edge = 0xc0c0c0;
  for (int i = 0; i < 256; i++) palette[i] = (uint32_t)colors[i].r << 16 | (uint32_t)colors[i].g << 8 | colors[i].b;
  white = nearest(0xffffff);
  for (int i = 0; i < 256; i++) {
    const uint32_t half = palette[i] >> 1 & 0x7f7f7f;
    under_fill[0][i] = nearest(half + (fill[0] >> 1 & 0x7f7f7f));
    under_fill[1][i] = nearest(half + (fill[1] >> 1 & 0x7f7f7f));
    under_edge[i] = nearest(half + (edge >> 1 & 0x7f7f7f));
  }
  if (app.palette != NULL) memcpy(app.palette, palette, sizeof(palette));
}

static void draw_char(char c, int x, int y) {
  for (size_t f = 0; f < sizeof(font) / sizeof(font[0]); f++) {
    if (font[f].c != c) continue;
    for (int row = 0; row < 7; row++) {
      for (int col = 0; col < 5; col++) {
        if (font[f].rows[row] & (16 >> col)) *pixel(x + col, y + row) = white;
      }
    }
    return;
  }
}

// An arrow pointing away from the middle of the cross
static void draw_arrow(int which, const button_t *b) {
  const int cx = b->x + b->w / 2, cy = b->y + b->h / 2;
  for (int along = -6; along <= 6; along++) {
    const int half = (6 - along) * 3 / 4;
    for (int across = -half; across <= half; across++) {
      switch (which) {
        case UI_UP:    *pixel(cx + across, cy - along) = white; break;
        case UI_DOWN:  *pixel(cx + across, cy + along) = white; break;
        case UI_LEFT:  *pixel(cx - along, cy + across) = white; break;
        default:       *pixel(cx + along, cy + across) = white; break;
      }
    }
  }
}

// The buttons sit over the game, half see-through
static void draw_button(int which) {
  const button_t *b = &buttons[which];
  const uint8_t *fill = under_fill[b->held != 0];
  for (int y = 0; y < b->h; y++) {
    uint8_t *p = pixel(b->x, b->y + y);
    const int whole = y == 0 || y == b->h - 1;
    for (int x = 0; x < b->w; x++) {
      p[x] = (whole || x == 0 || x == b->w - 1 ? under_edge : fill)[p[x]];
    }
  }
  if (b->label == NULL) {
    draw_arrow(which, b);
    return;
  }
  int x = b->x + (b->w - ((int)strlen(b->label) * 6 - 1)) / 2;
  for (const char *c = b->label; *c; c++, x += 6) draw_char(*c, x, b->y + (b->h - 7) / 2);
}

static void queue_key(unsigned char key, int pressed) {
  if (key_head - key_tail >= KEY_QUEUE) return;
  key_queue[key_head % KEY_QUEUE].key = key;
  key_queue[key_head % KEY_QUEUE].pressed = (unsigned char)pressed;
  key_head++;
}

static void press_at(int x, int y, int *held) {
  if (x >= CROSS_X && x < CROSS_X + 3 * CROSS_CELL && y >= CROSS_Y && y < CROSS_Y + 3 * CROSS_CELL) {
    const int col = (x - CROSS_X) / CROSS_CELL, row = (y - CROSS_Y) / CROSS_CELL;
    if (row == 0) held[UI_UP] = 1;
    if (row == 2) held[UI_DOWN] = 1;
    if (col == 0) held[UI_LEFT] = 1;
    if (col == 2) held[UI_RIGHT] = 1;
    return;
  }
  for (int i = UI_MENU; i < UI_COUNT; i++) {
    const button_t *b = &buttons[i];
    if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) held[i] = 1;
  }
}

static void update_buttons(void) {
  int held[UI_COUNT] = {0};
  for (int f = 0; f < MAX_FINGERS; f++) {
    if (fingers[f].down) press_at(fingers[f].x, fingers[f].y, held);
  }
  for (int i = 0; i < UI_COUNT; i++) {
    button_t *b = &buttons[i];
    if (held[i] == b->held) continue;
    if (i == UI_WPN && held[i]) {  // each press picks the next weapon slot, 1 to 7
      b->key = (unsigned char)('1' + weapon);
      weapon = (weapon + 1) % 7;
    }
    b->held = held[i];
    queue_key(b->key, held[i]);
  }
}

void c5_sound_silence(void);
// g_game.c's, which its header leaves out
extern gameaction_t gameaction;
extern boolean sendsave;
void G_DoSaveGame(void);

// In a level that can be gone on with, neither a demo nor dead
static int in_level(void) {
  return gamestate == GS_LEVEL && usergame && !demoplayback && gameaction == ga_nothing &&
         players[consoleplayer].playerstate == PST_LIVE;
}

// For the launcher's Continue
static void save_progress(void) {
  if (!in_level()) return;
  vanilla_savegame_limit = 0;  // large levels do not fit in it, which would end the game
  G_SaveGame(HAPPY_CONTINUE_SLOT, "CONTINUE");
  G_DoSaveGame();
  sendsave = false;  // it is done already
  players[consoleplayer].message = NULL;
}

// Quit Game ends here too, after it has saved
static void end(void) {
  exit(0);
}

// The page was closed, or a print has begun: the printer needs its processor and buzzer
static void leave(void) {
  I_Quit();
}

static void take_events(void) {
  happy_event event;
  int there;
  while ((there = happy_next(&app, &event, 0)) == 1) {
    if (event.kind == HAPPY_DRAW) {
      asked = 1;
    } else if (event.kind == HAPPY_TOUCH && event.finger >= 0 && event.finger < MAX_FINGERS) {
      fingers[event.finger].down = event.down;
      fingers[event.finger].x = event.x;
      fingers[event.finger].y = event.y;
      update_buttons();
    }
    if (app.printing) leave();
  }
  if (there < 0) leave();
}

void DG_Init(void) {
  I_AtExit(end, true);  // the first is called last: settings are saved before
}

void DG_DrawFrame(void) {
  static int time_before = 1 << 30;
  if (!playing) {
    playing = 1;
    I_AtExit(save_progress, false);  // the last is called first: D_Endoom ends the program
  }
  if (in_level()) {  // at the start of each level too: who dies goes on from there
    if (leveltime < time_before) save_progress();
    time_before = leveltime;
  }
  take_events();
  if (!asked) return;  // the screen has not shown the last one yet
  asked = 0;
  if (palette_changed) take_palette();
  palette_changed = false;
  // before 0.9.3 HappyScreen takes only colours
  picture = app.numbers != NULL ? app.numbers : (uint8_t *)DG_ScreenBuffer;
  if (app.numbers != NULL) memcpy(app.numbers, DG_ScreenBuffer, SCREEN_W * SCREEN_H);
  for (int i = 0; i < UI_COUNT; i++) draw_button(i);
  if (app.pixels != NULL) {
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) app.pixels[i] = palette[picture[i]];
  }
  happy_show(&app);
}

void DG_SleepMs(uint32_t ms) {
  usleep(ms * 1000);
}

uint32_t DG_GetTicksMs(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void c5_keyboard_poll(void (*emit)(unsigned char key, int pressed));

int DG_GetKey(int *pressed, unsigned char *key) {
  take_events();
  c5_keyboard_poll(queue_key);
  if (key_tail == key_head) return 0;
  *key = key_queue[key_tail % KEY_QUEUE].key;
  *pressed = key_queue[key_tail % KEY_QUEUE].pressed;
  key_tail++;
  return 1;
}

void DG_SetWindowTitle(const char *title) {
  (void)title;
}

static void handle_signal(int sig) {
  (void)sig;
  exit(0);
}

// doom-mips GAME_FILE [Doom's own options], or --list: started by main.lua, in the plugin's folder
int main(int argc, char **argv) {
  static char game[1024], folder[1024];
  if (argc == 2 && strcmp(argv[1], "--list") == 0) return happy_list();
  if (happy_connect(&app) != 0) {
    fprintf(stderr, "HappyScreen has to start this\n");
    return 1;
  }
  if (app.printing) return 0;
  if (app.width != SCREEN_W || app.height != SCREEN_H) {
    fprintf(stderr, "its area has to be %dx%d\n", SCREEN_W, SCREEN_H);
    return 1;
  }
  if (argc < 2 || realpath(argv[1], game) == NULL || access(game, R_OK) != 0) {
    fprintf(stderr, "no game file %s\n", argc < 2 ? "given" : argv[1]);
    return 1;
  }
  // saved games and settings are kept over updates, for each game file; all of it is written from here
  happy_game_folder(folder, sizeof(folder), app.data, argv[1]);
  mkdir(folder, 0755);
  setenv("HOME", folder, 1);
  if (chdir(folder) != 0) perror(folder);
  signal(SIGTERM, handle_signal);
  atexit(c5_sound_silence);
  char *args[32] = {argv[0], "-iwad", game};
  int count = 3;
  for (int i = 2; i < argc && count < 31; i++) args[count++] = argv[i];
  doomgeneric_Create(count, args);
  for (;;) doomgeneric_Tick();
}
