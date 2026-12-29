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

// What it is laid out for. HappyScreen scales it to other screens.
#define SCREEN_W 800
#define SCREEN_H 480
#define GAME_W 768                      // 320x200 with the pixels a bit higher than wide, as in 1993
#define GAME_X ((SCREEN_W - GAME_W) / 2)
#define MAX_FINGERS 10
#define KEY_QUEUE 64

// The movement cross: a 3x3 grid, so its corners press two directions at once
#define CROSS_X 20
#define CROSS_Y 250
#define CROSS_CELL 72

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
  [UI_MENU]  = {560,   8,  70,  50, "MENU", KEY_ESCAPE, 0},
  [UI_MAP]   = {634,   8,  70,  50, "MAP",  KEY_TAB, 0},
  [UI_YES]   = {708,   8,  70,  50, "YES",  'y', 0},
  [UI_OK]    = {560, 300,  70,  70, "OK",   KEY_ENTER, 0},
  [UI_WPN]   = {634, 300,  70,  70, "WPN",  '1', 0},
  [UI_USE]   = {708, 300,  70,  70, "USE",  KEY_USE, 0},
  [UI_FIRE]  = {560, 376, 218,  94, "FIRE", KEY_FIRE, 0},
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

static inline uint32_t *pixel(int x, int y) {
  return app.pixels + y * SCREEN_W + x;
}

static void draw_char(char c, int x, int y, int scale) {
  for (size_t f = 0; f < sizeof(font) / sizeof(font[0]); f++) {
    if (font[f].c != c) continue;
    for (int row = 0; row < 7 * scale; row++) {
      for (int col = 0; col < 5 * scale; col++) {
        if (font[f].rows[row / scale] & (16 >> col / scale)) *pixel(x + col, y + row) = 0xffffff;
      }
    }
    return;
  }
}

// An arrow pointing away from the middle of the cross
static void draw_arrow(int which, const button_t *b) {
  const int cx = b->x + b->w / 2, cy = b->y + b->h / 2;
  for (int along = -14; along <= 14; along++) {
    const int half = (14 - along) * 3 / 4;
    for (int across = -half; across <= half; across++) {
      switch (which) {
        case UI_UP:    *pixel(cx + across, cy - along) = 0xffffff; break;
        case UI_DOWN:  *pixel(cx + across, cy + along) = 0xffffff; break;
        case UI_LEFT:  *pixel(cx - along, cy + across) = 0xffffff; break;
        default:       *pixel(cx + along, cy + across) = 0xffffff; break;
      }
    }
  }
}

// The buttons sit over the game, half see-through
static void draw_button(int which) {
  const button_t *b = &buttons[which];
  const uint32_t fill = (b->held ? 0xe03020 : 0x303030) >> 1 & 0x7f7f7f, edge = 0xc0c0c0 >> 1 & 0x7f7f7f;
  for (int y = 0; y < b->h; y++) {
    uint32_t *p = pixel(b->x, b->y + y);
    const int whole = y < 2 || y >= b->h - 2;
    for (int x = 0; x < b->w; x++) {
      p[x] = (p[x] >> 1 & 0x7f7f7f) + (whole || x < 2 || x >= b->w - 2 ? edge : fill);
    }
  }
  if (b->label == NULL) {
    draw_arrow(which, b);
    return;
  }
  const int scale = 2, width = (int)strlen(b->label) * 6 * scale - scale;
  int x = b->x + (b->w - width) / 2;
  for (const char *c = b->label; *c; c++, x += 6 * scale) draw_char(*c, x, b->y + (b->h - 7 * scale) / 2, scale);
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
  static uint16_t columns[GAME_W];
  if (columns[GAME_W - 1] == 0) {
    for (int x = 0; x < GAME_W; x++) columns[x] = (uint16_t)(x * DOOMGENERIC_RESX / GAME_W);
  }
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
  for (int y = 0, before = -1; y < SCREEN_H; y++) {
    const int from = y * DOOMGENERIC_RESY / SCREEN_H;
    uint32_t *to = pixel(GAME_X, y);
    if (from == before) {
      memcpy(to, to - SCREEN_W, GAME_W * sizeof(uint32_t));
    } else {
      const pixel_t *row = DG_ScreenBuffer + from * DOOMGENERIC_RESX;
      for (int x = 0; x < GAME_W; x++) to[x] = row[columns[x]] & 0xffffff;
    }
    before = from;
  }
  for (int i = 0; i < UI_COUNT; i++) draw_button(i);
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
  if (app.width != SCREEN_W || app.height != SCREEN_H || app.pixels == NULL) {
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
