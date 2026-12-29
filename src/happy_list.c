// What the launcher (happyscreen/main.lua) shows: the game files in the plugin's
// folder, the game to continue in each, and their title pictures as PNG files.
#include "happy_list.h"

#include "happyapp.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define MOST_GAMES 12
#define MOST_LUMPS 65536
#define TITLE_W 320
#define TITLE_H 200
#define SHOWN_H 240  // its pixels are a bit higher than wide

typedef struct { uint32_t at, size; char name[8]; } lump_t;

static uint32_t le32(const unsigned char *p) {
  return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static const lump_t *find(const lump_t *lumps, int count, const char *name) {
  for (int i = count - 1; i >= 0; i--) {
    if (strncasecmp(lumps[i].name, name, 8) == 0) return &lumps[i];
  }
  return NULL;
}

static unsigned char *read_lump(FILE *wad, const lump_t *lump, uint32_t least) {
  if (lump == NULL || lump->size < least || lump->size > 1 << 20) return NULL;
  unsigned char *data = malloc(lump->size);
  if (data != NULL && (fseek(wad, lump->at, SEEK_SET) != 0 || fread(data, lump->size, 1, wad) != 1)) {
    free(data);
    data = NULL;
  }
  return data;
}

// The directory of a game file, NULL for anything else. Mods (PWAD) need a game too,
// and M_DOOM is what Heretic and Hexen do not have.
static lump_t *read_directory(FILE *wad, int *count) {
  unsigned char head[12];
  if (fread(head, sizeof(head), 1, wad) != 1 || memcmp(head, "IWAD", 4) != 0) return NULL;
  const uint32_t n = le32(head + 4);
  if (n == 0 || n > MOST_LUMPS || fseek(wad, le32(head + 8), SEEK_SET) != 0) return NULL;
  lump_t *lumps = malloc(n * sizeof(lump_t));
  if (lumps == NULL) return NULL;
  for (uint32_t i = 0; i < n; i++) {
    unsigned char entry[16];
    if (fread(entry, sizeof(entry), 1, wad) != 1) {
      free(lumps);
      return NULL;
    }
    lumps[i].at = le32(entry);
    lumps[i].size = le32(entry + 4);
    memcpy(lumps[i].name, entry + 8, 8);
  }
  *count = (int)n;
  if (find(lumps, *count, "M_DOOM") == NULL) {
    free(lumps);
    return NULL;
  }
  return lumps;
}

// ---- the title picture

static uint32_t crc_of(uint32_t crc, const unsigned char *data, size_t size) {
  while (size--) {
    crc ^= *data++;
    for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
  }
  return crc;
}

static unsigned char *be32(unsigned char *p, uint32_t v) {
  p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
  return p + 4;
}

static void write_chunk(FILE *png, const char *type, const unsigned char *data, uint32_t size) {
  unsigned char number[4];
  be32(number, size);
  fwrite(number, 4, 1, png);
  fwrite(type, 4, 1, png);
  if (size > 0) fwrite(data, size, 1, png);
  be32(number, ~crc_of(crc_of(~0u, (const unsigned char *)type, 4), data, size));
  fwrite(number, 4, 1, png);
}

// Not compressed: it is written once and read from the same disk
static int write_png(const char *path, const unsigned char *rows, uint32_t row_size) {
  char half[320];
  snprintf(half, sizeof(half), "%s.new", path);
  unsigned char *data = malloc(2 + SHOWN_H * (5 + row_size) + 4), *p = data;
  FILE *png = data == NULL ? NULL : fopen(half, "wb");
  if (png == NULL) {
    free(data);
    return 0;
  }
  uint32_t a = 1, b = 0;
  *p++ = 0x78; *p++ = 0x01;
  for (int y = 0; y < SHOWN_H; y++, rows += row_size) {  // each a stored block
    *p++ = y == SHOWN_H - 1;
    *p++ = row_size & 255; *p++ = row_size >> 8;
    *p++ = ~row_size & 255; *p++ = ~row_size >> 8 & 255;
    memcpy(p, rows, row_size);
    p += row_size;
    for (uint32_t i = 0; i < row_size; i++) {
      a = (a + rows[i]) % 65521;
      b = (b + a) % 65521;
    }
  }
  p = be32(p, b << 16 | a);
  unsigned char head[13] = {0, 0, 0, 0, 0, 0, 0, 0, 8, 2, 0, 0, 0};  // 8 bit RGB
  be32(be32(head, TITLE_W), SHOWN_H);
  fwrite("\x89PNG\r\n\x1a\n", 8, 1, png);
  write_chunk(png, "IHDR", head, sizeof(head));
  write_chunk(png, "IDAT", data, (uint32_t)(p - data));
  write_chunk(png, "IEND", NULL, 0);
  free(data);
  const int whole = !ferror(png);
  return fclose(png) == 0 && whole && rename(half, path) == 0;
}

// Doom's pictures are columns of posts: where it starts, how long, a byte, the pixels, a byte
static int draw_title(const unsigned char *pic, uint32_t size, unsigned char *to) {
  if ((pic[0] | pic[1] << 8) != TITLE_W || (pic[2] | pic[3] << 8) != TITLE_H) return 0;
  for (int x = 0; x < TITLE_W; x++) {
    uint32_t at = le32(pic + 8 + 4 * x);
    while (at < size && pic[at] != 255) {
      if (at + 3 >= size || at + 4u + pic[at + 1] > size) return 0;
      const int top = pic[at], length = pic[at + 1];
      for (int i = 0; i < length && top + i < TITLE_H; i++) to[(top + i) * TITLE_W + x] = pic[at + 3 + i];
      at += length + 4u;
    }
  }
  return 1;
}

static int make_title(FILE *wad, const lump_t *lumps, int count, const char *path) {
  const lump_t *title = find(lumps, count, "TITLEPIC");
  unsigned char *pic = read_lump(wad, title, 8 + 4 * TITLE_W);
  unsigned char *palette = read_lump(wad, find(lumps, count, "PLAYPAL"), 768);
  unsigned char *pixels = calloc(TITLE_H, TITLE_W);
  const uint32_t row_size = 1 + 3 * TITLE_W;
  unsigned char *rows = calloc(SHOWN_H, row_size);
  int made = 0;
  if (pic != NULL && palette != NULL && pixels != NULL && rows != NULL && draw_title(pic, title->size, pixels)) {
    for (int y = 0; y < SHOWN_H; y++) {
      const int from = y * (TITLE_H - 1) * 256 / (SHOWN_H - 1), part = from & 255;
      const unsigned char *above = pixels + (from >> 8) * TITLE_W;
      const unsigned char *below = (from >> 8) + 1 < TITLE_H ? above + TITLE_W : above;
      unsigned char *to = rows + y * row_size + 1;  // after the row's filter: none
      for (int x = 0; x < TITLE_W; x++) {
        for (int c = 0; c < 3; c++) {
          *to++ = (palette[3 * above[x] + c] * (256 - part) + palette[3 * below[x] + c] * part) >> 8;
        }
      }
    }
    made = write_png(path, rows, row_size);
  }
  free(pic); free(palette); free(pixels); free(rows);
  return made;
}

// ---- the list

void happy_game_folder(char *to, size_t size, const char *data, const char *file) {
  const char *name = strrchr(file, '/');
  name = name == NULL ? file : name + 1;
  snprintf(to, size, "%s/%.*s", data, (int)strcspn(name, "."), name);
}

static const char *title_of(const char *file) {
  static const char *const known[][2] = {
    {"freedoom1.wad", "Freedoom: Phase 1"}, {"freedoom2.wad", "Freedoom: Phase 2"}, {"freedm.wad", "FreeDM"},
    {"doom1.wad", "Doom Shareware"}, {"doom.wad", "Doom"}, {"doom2.wad", "Doom II"},
    {"tnt.wad", "TNT: Evilution"}, {"plutonia.wad", "The Plutonia Experiment"}, {"chex.wad", "Chex Quest"},
  };
  for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
    if (strcasecmp(file, known[i][0]) == 0) return known[i][1];
  }
  return file;
}

// a name that needs nothing escaped, neither in JSON nor as a folder
static int is_game_name(const char *name) {
  const size_t length = strlen(name);
  if (length < 5 || length > 100 || name[0] == '.' || strcasecmp(name + length - 4, ".wad") != 0) return 0;
  for (const char *c = name; *c; c++) {
    if (!isalnum((unsigned char)*c) && strchr(" ._-+()", *c) == NULL) return 0;
  }
  return 1;
}

static int by_name(const void *a, const void *b) {
  return strcasecmp(a, b);
}

static size_t describe(char *to, size_t size, const char *data, const char *file) {
  FILE *wad = fopen(file, "rb");
  int count = 0;
  lump_t *lumps = wad == NULL ? NULL : read_directory(wad, &count);
  if (lumps == NULL) {
    if (wad != NULL) fclose(wad);
    return 0;
  }
  int episodes = 0;  // none in Doom II and what came after
  for (char map[] = "E1M1"; map[1] < '5' && find(lumps, count, map) != NULL; map[1]++) episodes++;
  size_t n = (size_t)snprintf(to, size, "{\"file\":\"%s\",\"title\":\"%s\",\"episodes\":%d", file, title_of(file), episodes);

  char path[1024];
  snprintf(path, sizeof(path), "title-%.*s.png", (int)strlen(file) - 4, file);
  if (access(path, R_OK) == 0 || make_title(wad, lumps, count, path)) {
    n += (size_t)snprintf(to + n, size - n, ",\"picture\":\"%s\"", path);
  }
  free(lumps);
  fclose(wad);

  char folder[900];
  happy_game_folder(folder, sizeof(folder), data, file);
  snprintf(path, sizeof(path), "%s/.savegame/doomsav%d.dsg", folder, HAPPY_CONTINUE_SLOT);
  FILE *save = fopen(path, "rb");
  unsigned char head[24 + 16 + 3];  // what it is called, Doom's version, then these three
  if (save != NULL) {
    if (fread(head, sizeof(head), 1, save) == 1) {
      n += (size_t)snprintf(to + n, size - n, ",\"save\":{\"skill\":%d,\"episode\":%d,\"map\":%d}",
                            head[40] + 1, head[41], head[42]);
    }
    fclose(save);
  }
  n += (size_t)snprintf(to + n, size - n, "}");
  return n;
}

int happy_list(void) {
  static happy_app app;
  static char names[MOST_GAMES][104], text[MOST_GAMES * 512 + 64];
  if (happy_connect(&app) != 0) {
    fprintf(stderr, "HappyScreen has to start this\n");
    return 1;
  }
  int count = 0;
  DIR *folder = opendir(".");
  for (const struct dirent *entry; folder != NULL && count < MOST_GAMES && (entry = readdir(folder)) != NULL;) {
    if (is_game_name(entry->d_name)) strcpy(names[count++], entry->d_name);
  }
  if (folder != NULL) closedir(folder);
  qsort(names, (size_t)count, sizeof(names[0]), by_name);

  size_t n = (size_t)snprintf(text, sizeof(text), "{\"sound\":%s,\"games\":[", access("/dev/jz_pwm", W_OK) == 0 ? "true" : "false");
  for (int i = 0, listed = 0; i < count; i++) {
    const size_t more = describe(text + n + (listed > 0), 512, app.data, names[i]);
    if (more == 0) continue;
    if (listed++ > 0) text[n++] = ',';
    n += more;
  }
  strcpy(text + n, "]}");
  happy_send(&app, text);
  return 0;
}
