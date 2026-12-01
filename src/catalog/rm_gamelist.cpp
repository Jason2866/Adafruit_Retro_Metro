// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "catalog/rm_gamelist.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace {

// Depth of the elements we care about: 1 = <gameList>, 2 = <game>/<folder>,
// 3 = a field. Anything deeper is skipped.
enum { DEPTH_ENTRY = 2, DEPTH_FIELD = 3 };

struct Parser {
  FILE *f;
  char buf[4096];
  size_t len, pos;

  rm_gamelist_entry_t entry;
  int depth;
  bool in_entry;     // depth-2 element is <game> or <folder>
  char *field;       // buffer for the current depth-3 field, or NULL
  size_t field_cap;
  size_t field_len;
  bool field_over;   // current field overflowed

  int get() {
    if (pos == len) {
      len = fread(buf, 1, sizeof(buf), f);
      pos = 0;
      if (len == 0) return EOF;
    }
    return (unsigned char)buf[pos++];
  }

  void put(int c) {
    if (!field) return;
    if (field_len + 1 < field_cap) {
      field[field_len++] = (char)c;
    } else {
      field_over = true;
    }
  }

  void put_utf8(uint32_t cp) {
    if (cp < 0x80) {
      put(cp);
    } else if (cp < 0x800) {
      put(0xC0 | (cp >> 6));
      put(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      put(0xE0 | (cp >> 12));
      put(0x80 | ((cp >> 6) & 0x3F));
      put(0x80 | (cp & 0x3F));
    } else if (cp < 0x110000) {
      put(0xF0 | (cp >> 18));
      put(0x80 | ((cp >> 12) & 0x3F));
      put(0x80 | ((cp >> 6) & 0x3F));
      put(0x80 | (cp & 0x3F));
    }
  }

  // After '&'. Unknown or malformed references are kept literally.
  void entity() {
    char name[12];
    size_t n = 0;
    int c;
    while ((c = get()) != EOF && c != ';' && n < sizeof(name) - 1) {
      if (c == '<' || c == '&' || isspace(c)) break;
      name[n++] = (char)c;
    }
    name[n] = 0;
    if (c == ';') {
      if (!strcmp(name, "amp")) return put('&');
      if (!strcmp(name, "lt")) return put('<');
      if (!strcmp(name, "gt")) return put('>');
      if (!strcmp(name, "quot")) return put('"');
      if (!strcmp(name, "apos")) return put('\'');
      if (name[0] == '#' && n > 1) {
        char *end;
        unsigned long cp = (name[1] == 'x' || name[1] == 'X') ? strtoul(name + 2, &end, 16)
                                                                : strtoul(name + 1, &end, 10);
        if (*end == 0 && cp > 0) return put_utf8((uint32_t)cp);
      }
    }
    // Not a reference we understand: keep the text as written.
    put('&');
    for (size_t i = 0; i < n; i++) put(name[i]);
    if (c == ';') put(';');
    else if (c == '<') pos--;  // let the main loop see the tag; buf still holds it
    else if (c != EOF) put(c);
  }

  // Skip until the terminator string (e.g. "-->"), feeding the skipped text
  // to the field when `keep` (CDATA).
  void skip_until(const char *term, bool keep) {
    size_t tl = strlen(term), m = 0;
    int c;
    while ((c = get()) != EOF) {
      if ((char)c == term[m]) {
        if (++m == tl) return;
        continue;
      }
      if (keep)
        for (size_t i = 0; i < m; i++) put(term[i]);
      // Restart the match; the current char might begin a new one.
      m = ((char)c == term[0]) ? 1 : 0;
      if (keep && m == 0) put(c);
    }
  }

  // Reads a tag name into `out`, returns the char that ended it.
  int read_name(int c, char *out, size_t cap) {
    size_t n = 0;
    while (c != EOF && !isspace(c) && c != '>' && c != '/') {
      if (n + 1 < cap) out[n++] = (char)c;
      c = get();
    }
    out[n] = 0;
    return c;
  }

  // Skips attributes up to '>'; returns true if the tag was self-closing.
  bool finish_tag(int c) {
    bool slash = false;
    int quote = 0;
    while (c != EOF) {
      if (quote) {
        if (c == quote) quote = 0;
      } else if (c == '"' || c == '\'') {
        quote = c;
      } else if (c == '>') {
        return slash;
      } else if (!isspace(c)) {
        slash = (c == '/');
      }
      c = get();
    }
    return false;
  }

  void select_field(const char *tag) {
    struct Map { const char *tag; char *buf; size_t cap; };
    rm_gamelist_entry_t &e = entry;
    const Map map[] = {
      {"path", e.path, sizeof(e.path)},
      {"name", e.name, sizeof(e.name)},
      {"desc", e.desc, sizeof(e.desc)},
      {"image", e.image, sizeof(e.image)},
      {"thumbnail", e.thumbnail, sizeof(e.thumbnail)},
      {"marquee", e.marquee, sizeof(e.marquee)},
      {"video", e.video, sizeof(e.video)},
      {"developer", e.developer, sizeof(e.developer)},
      {"publisher", e.publisher, sizeof(e.publisher)},
      {"genre", e.genre, sizeof(e.genre)},
      {"players", e.players, sizeof(e.players)},
      {"releasedate", e.releasedate, sizeof(e.releasedate)},
      {"rating", e.rating, sizeof(e.rating)},
      {"favorite", e.favorite, sizeof(e.favorite)},
      {"hidden", e.hidden, sizeof(e.hidden)},
    };
    field = NULL;
    for (const Map &m : map) {
      if (!strcmp(tag, m.tag)) {
        field = m.buf;
        field_cap = m.cap;
        break;
      }
    }
    field_len = 0;
    field_over = false;
  }

  void end_field() {
    if (!field) return;
    // Cut back to a UTF-8 boundary if the text overflowed mid-character.
    if (field_over) {
      while (field_len > 0 && ((unsigned char)field[field_len - 1] & 0xC0) == 0x80) field_len--;
      if (field_len > 0 && ((unsigned char)field[field_len - 1] & 0x80)) field_len--;
      entry.truncated = true;
    }
    // Trim.
    size_t s = 0;
    while (s < field_len && isspace((unsigned char)field[s])) s++;
    while (field_len > s && isspace((unsigned char)field[field_len - 1])) field_len--;
    if (s) memmove(field, field + s, field_len - s);
    field[field_len - s] = 0;
    field = NULL;
  }

  void start_element(const char *tag) {
    depth++;
    if (depth == DEPTH_ENTRY) {
      in_entry = !strcmp(tag, "game") || !strcmp(tag, "folder");
      if (in_entry) {
        memset(&entry, 0, sizeof(entry));
        entry.is_folder = !strcmp(tag, "folder");
      }
    } else if (depth == DEPTH_FIELD && in_entry) {
      select_field(tag);
    }
  }

  // Returns false if the callback asked to stop.
  bool end_element(rm_gamelist_cb cb, void *ctx, int *count) {
    bool go = true;
    if (depth == DEPTH_FIELD) {
      end_field();
    } else if (depth == DEPTH_ENTRY && in_entry) {
      (*count)++;
      go = cb(&entry, ctx);
      in_entry = false;
    }
    if (depth > 0) depth--;
    return go;
  }
};

}  // namespace

int rm_gamelist_parse(const char *file, rm_gamelist_cb cb, void *ctx) {
  FILE *f = fopen(file, "rb");
  if (!f) return -1;
  // ~6 KB of state: keep it off the caller's (small) task stack.
  Parser *p = (Parser *)calloc(1, sizeof(Parser));
  if (!p) {
    fclose(f);
    return -1;
  }
  p->f = f;
  int count = 0;
  int c;
  while ((c = p->get()) != EOF) {
    if (c == '&') {
      if (p->depth == DEPTH_FIELD) p->entity();
      continue;
    }
    if (c != '<') {
      if (p->depth == DEPTH_FIELD) p->put(c);
      continue;
    }
    c = p->get();
    if (c == '!') {
      int a = p->get();
      if (a == '-') {
        p->get();  // second '-'
        p->skip_until("-->", false);
      } else if (a == '[') {
        p->skip_until("CDATA[", false);
        p->skip_until("]]>", p->depth == DEPTH_FIELD);
      } else {
        p->skip_until(">", false);  // DOCTYPE
      }
    } else if (c == '?') {
      p->skip_until("?>", false);
    } else if (c == '/') {
      char tag[32];
      c = p->read_name(p->get(), tag, sizeof(tag));
      p->finish_tag(c);
      if (!p->end_element(cb, ctx, &count)) break;
    } else {
      char tag[32];
      c = p->read_name(c, tag, sizeof(tag));
      bool self_closing = p->finish_tag(c);
      p->start_element(tag);
      if (self_closing && !p->end_element(cb, ctx, &count)) break;
    }
  }
  fclose(f);
  free(p);
  return count;
}

bool rm_gamelist_bool(const char *v) {
  return !strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcmp(v, "1");
}
