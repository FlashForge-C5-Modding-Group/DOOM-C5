/* A native app inside of HappyScreen: messages with its plugin's Lua code, and an
 * area of the touchscreen to draw in. Only this file, for C and C++.
 *
 *   #include "happyapp.h"
 *
 *   int main(void) {
 *     happy_app app;
 *     happy_event event;
 *     if (happy_connect(&app) != 0) return 1;
 *     while (happy_next(&app, &event, -1) == 1) {
 *       if (event.kind == HAPPY_DRAW) {          // the screen is ready for a picture
 *         app.pixels[0] = 0xff8800;              // 0xRRGGBB, app.width in each row
 *         happy_show(&app);
 *       } else if (event.kind == HAPPY_TOUCH) {  // event.x, event.y, event.down
 *       } else if (event.kind == HAPPY_MESSAGE) {  // from Lua: app:send(...)
 *         happy_send(&app, "{\"answer\": 42}");  // to Lua: on_message
 *       }
 *     }
 *   }                                            // the screen wants it to end
 *
 * What it prints is in the screen's log. Link it statically: printers have old and
 * different C libraries.
 */
#ifndef HAPPYAPP_H
#define HAPPYAPP_H

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

enum {
  HAPPY_OTHER,    /* one that this file does not know */
  HAPPY_DRAW,     /* draw the next picture and call happy_show(), now or when there is something new */
  HAPPY_TOUCH,
  HAPPY_MESSAGE,
  HAPPY_OPEN,     /* its page: only for one that runs in the background */
  HAPPY_CLOSE,
  HAPPY_PRINT     /* a print began or ended: see app.printing */
};

typedef struct {
  int kind;
  int x, y, down;     /* a touch, in the picture's pixels */
  int finger;         /* which one: 0, unless the app asked for several */
  const char *json;   /* a message as json, until the next event */
} happy_event;

typedef struct {
  int width, height;
  uint32_t *pixels;   /* 0xRRGGBB, row after row; NULL for an app without a picture */
  /* Instead of them, when Lua has asked for it with "palette = true" and HappyScreen is
   * 0.9.3 or newer: a byte for each pixel, which of the 256 colours 0xRRGGBB it has */
  uint8_t *numbers;
  uint32_t *palette;
  int printing, open;
  char data[512];     /* a folder for the plugin's own files */
  char *in_;
  size_t size_, used_, done_;
} happy_app;

#define HAPPY_TALK_FD_ 3
#define HAPPY_PICTURE_FD_ 4

/* The screen writes an event's keys in the order of the alphabet and a message's
 * value is its last, so the first match is never from inside of one. */
static inline const char *happy_find_(const char *line, const char *key) {
  char look[32];
  snprintf(look, sizeof(look), "\"%s\":", key);
  line = strstr(line, look);
  return line != NULL ? line + strlen(look) : NULL;
}
static inline int happy_int_(const char *line, const char *key) {
  const char *at = happy_find_(line, key);
  return at == NULL ? 0 : *at == 't' ? 1 : atoi(at);
}

/* The next line, or NULL: *why is 0 when none came in time, -1 at the end */
static inline char *happy_line_(happy_app *app, int ms, int *why) {
  if (app->done_ > 0) {  /* the line before */
    app->used_ -= app->done_;
    memmove(app->in_, app->in_ + app->done_, app->used_);
    app->done_ = 0;
  }
  for (;;) {
    char *end = app->used_ > 0 ? (char *)memchr(app->in_, '\n', app->used_) : NULL;
    if (end != NULL) {
      *end = '\0';
      app->done_ = (size_t)(end - app->in_) + 1;
      return app->in_;
    }
    struct pollfd screen = {HAPPY_TALK_FD_, POLLIN, 0};
    const int ready = poll(&screen, 1, ms);
    if (ready == 0 || (ready < 0 && errno == EINTR)) {
      *why = 0;
      return NULL;
    }
    if (app->size_ - app->used_ < 4096) {
      char *more = (char *)realloc(app->in_, app->size_ + 16384);
      if (more == NULL) {
        *why = -1;
        return NULL;
      }
      app->in_ = more;
      app->size_ += 16384;
    }
    const ssize_t n = read(HAPPY_TALK_FD_, app->in_ + app->used_, app->size_ - app->used_);
    if (n <= 0) {
      *why = -1;
      return NULL;
    }
    app->used_ += (size_t)n;
  }
}

/* 1: there is one. 0: none within so many milliseconds (-1: waits for one).
 * -1: the screen wants the app to end. */
static inline int happy_next(happy_app *app, happy_event *event, int ms) {
  static const char *const names[] = {"", "draw", "touch", "message", "open", "close", "print"};
  int why = 0;
  const char *line = happy_line_(app, ms, &why);
  if (line == NULL) {
    return why;
  }
  memset(event, 0, sizeof(*event));
  const char *kind = happy_find_(line, "e");
  for (int i = 1; kind != NULL && i <= HAPPY_PRINT; i++) {
    const size_t length = strlen(names[i]);
    if (strncmp(kind + 1, names[i], length) == 0 && kind[1 + length] == '"') {
      event->kind = i;
    }
  }
  if (event->kind == HAPPY_TOUCH) {
    event->x = happy_int_(line, "x");
    event->y = happy_int_(line, "y");
    event->down = happy_int_(line, "down");
    event->finger = happy_int_(line, "finger");
  } else if (event->kind == HAPPY_MESSAGE) {
    char *value = (char *)happy_find_(line, "value");
    if (value != NULL) {
      value[strlen(value) - 1] = '\0';  /* the event's own } */
    }
    event->json = value != NULL ? value : "null";
  } else if (event->kind == HAPPY_PRINT) {
    app->printing = happy_int_(line, "value");
  } else if (event->kind == HAPPY_OPEN || event->kind == HAPPY_CLOSE) {
    app->open = event->kind == HAPPY_OPEN;
  }
  return 1;
}

/* 0 when it worked. It does not when something else than HappyScreen starts the app. */
static inline int happy_connect(happy_app *app) {
  int why;
  memset(app, 0, sizeof(*app));
  signal(SIGPIPE, SIG_IGN);
  const char *line = happy_line_(app, 5000, &why);
  const char *kind = line != NULL ? happy_find_(line, "e") : NULL;
  if (kind == NULL || strncmp(kind, "\"start\"", 7) != 0) {
    return -1;
  }
  app->width = happy_int_(line, "width");
  app->height = happy_int_(line, "height");
  app->printing = happy_int_(line, "printing");
  app->open = happy_int_(line, "open");
  const char *data = happy_find_(line, "data");
  for (size_t i = 0; data != NULL && data[i + 1] != '"' && data[i + 1] != '\0' && i + 1 < sizeof(app->data); i++) {
    app->data[i] = data[i + 1];
  }
  if (app->width > 0) {
    const size_t pixels = (size_t)app->width * (size_t)app->height;
    const int numbers = happy_int_(line, "palette");
    void *at = mmap(NULL, numbers ? 1024 + pixels : pixels * 4, PROT_READ | PROT_WRITE, MAP_SHARED, HAPPY_PICTURE_FD_, 0);
    if (at == MAP_FAILED) {
      return -1;
    }
    if (numbers) {
      app->palette = (uint32_t *)at;
      app->numbers = (uint8_t *)at + 1024;
    } else {
      app->pixels = (uint32_t *)at;
    }
  }
  return 0;
}

static inline void happy_write_(const char *text) {
  size_t left = strlen(text);
  while (left > 0) {
    const ssize_t n = write(HAPPY_TALK_FD_, text, left);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      return;  /* happy_next() says that it is over */
    }
    text += n;
    left -= (size_t)n;
  }
}

/* The picture is ready. */
static inline void happy_show(happy_app *app) {
  (void)app;
  happy_write_("{\"op\":\"show\"}\n");
}
/* The same, when only that part of it has changed. */
static inline void happy_show_area(happy_app *app, int x, int y, int w, int h) {
  char text[96];
  (void)app;
  snprintf(text, sizeof(text), "{\"op\":\"show\",\"area\":[%d,%d,%d,%d]}\n", x, y, w, h);
  happy_write_(text);
}
/* To Lua's on_message: json, on one line. */
static inline void happy_send(happy_app *app, const char *json) {
  (void)app;
  happy_write_("{\"op\":\"message\",\"value\":");
  happy_write_(json);
  happy_write_("}\n");
}

#endif /* HAPPYAPP_H */
