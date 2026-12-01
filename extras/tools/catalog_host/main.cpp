// SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
//
// SPDX-License-Identifier: MIT

// Host harness for src/catalog: the same scanner and gamelist reader the
// board runs, compiled natively.
//
//   catalog_host --test                 build a fixture card in a temp dir and
//                                       check every rule; exit 1 on failure
//   catalog_host <card root>            scan a real card (read-only) and print
//                                       a summary, e.g. /Volumes/RETMET1
//   catalog_host <card root> <system>   ...and list that system's games as a tree

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "catalog/rm_catalog.h"
#include "catalog/rm_gamelist.h"

static void log_line(const char *line) { printf("%s\n", line); }

// ---- Real card --------------------------------------------------------------

static void print_tree(const rm_system_t *s, uint32_t first, uint32_t count, int indent) {
  for (uint32_t i = first; i < first + count; i++) {
    const rm_entry_t *e = &s->entries[i];
    if (e->is_folder) {
      printf("%*s[%s]  (%u games)\n", indent, "", e->name, (unsigned)e->game_count);
      print_tree(s, e->first_child, e->child_count, indent + 2);
    } else {
      printf("%*s%s", indent, "", e->name);
      if (strcmp(e->name, e->file)) printf("   <- %s", e->file);
      if (*e->thumbnail || *e->image) printf("   [art]");
      printf("\n");
      if (e->in_gamelist) {
        int year = rm_release_year(e->release);
        printf("%*s  %d | %s | %s | %s players", indent, "", year, e->developer, e->genre, e->players);
        if (e->rating >= 0) printf(" | rating %.1f", e->rating);
        if (e->favorite) printf(" | favorite");
        printf("\n%*s  desc: %.70s%s\n", indent, "", e->desc, strlen(e->desc) > 70 ? "..." : "");
        const char *art[][2] = {{"cover", e->thumbnail}, {"image", e->image},
                                {"marquee", e->marquee}, {"video", e->video}};
        for (auto &a : art) {
          if (!*a[1]) continue;
          struct stat st;
          printf("%*s  %-7s %s%s\n", indent, "", a[0], a[1], stat(a[1], &st) ? "  (MISSING)" : "");
        }
      }
    }
  }
}

static int scan_card(const char *root, const char *only) {
  size_t n = rm_catalog_scan(root, log_line);
  if (!n) {
    printf("FAILED: %s\n", rm_catalog_error());
    return 1;
  }
  if (!only) return 0;
  for (size_t i = 0; i < n; i++) {
    const rm_system_t *s = rm_catalog_system(i);
    if (strcasecmp(s->info->id, only)) continue;
    printf("\n%s (%s): %u games\n", s->info->name, s->dir, (unsigned)s->game_count);
    print_tree(s, 0, s->top_count, 2);
    return 0;
  }
  printf("no system \"%s\" with games on this card\n", only);
  return 1;
}

// ---- Tests ------------------------------------------------------------------

static int g_fail, g_pass;

#define CHECK(cond)                                                         \
  do {                                                                      \
    if (cond) g_pass++;                                                     \
    else {                                                                  \
      g_fail++;                                                             \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
    }                                                                       \
  } while (0)

#define CHECK_STR(a, b)                                                     \
  do {                                                                      \
    std::string as_(a), bs_(b);                                        \
    if (as_ == bs_) g_pass++;                                             \
    else {                                                                  \
      g_fail++;                                                             \
      printf("FAIL %s:%d: %s\n  got:  \"%s\"\n  want: \"%s\"\n", __FILE__,  \
             __LINE__, #a, as_.c_str(), bs_.c_str());                                         \
    }                                                                       \
  } while (0)

static std::string g_root;

static void put_file(const std::string &rel, const char *text = "") {
  std::string p = g_root + "/" + rel;
  for (size_t i = g_root.size() + 1; (i = p.find('/', i)) != std::string::npos; i++) {
    mkdir(p.substr(0, i).c_str(), 0755);
  }
  FILE *f = fopen(p.c_str(), "wb");
  if (!f) {
    perror(p.c_str());
    exit(2);
  }
  fputs(text, f);
  fclose(f);
}

static const char *NES_GAMELIST =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!-- a comment with <game><path>./Beta (USA).nes</path></game> inside -->\n"
    "<!DOCTYPE gameList>\n"
    "<gameList>\n"
    "  <provider><System>NES</System><software>Skyscraper</software></provider>\n"
    "  <game id=\"1\" source='Screen>Scraper'>\n"
    "    <path>./Alpha (USA).nes</path>\n"
    "    <name>Alpha &amp; Omega &#233;dition &#x2605; &bogus; R&D</name>\n"
    "    <desc><![CDATA[Fight <bosses> & win]]> and more</desc>\n"
    "    <image>./media/screenshots/alpha-shot.png</image>\n"
    "    <rating>0.8</rating>\n"
    "    <releasedate>19870101T000000</releasedate>\n"
    "    <developer>  Studio\n  </developer>\n"
    "    <players>1-2</players>\n"
    "    <favorite>true</favorite>\n"
    "  </game>\n"
    "  <game><path>./Secret.nes</path><hidden>true</hidden></game>\n"
    "  <game><path>./Missing.nes</path><name>Not here</name></game>\n"
    "  <folder><path>./Shooters/</path><name>Shoot 'em Ups</name><desc>Pew</desc></folder>\n"
    "  <game><path>./shooters/delta (usa).nes</path><name>Delta Force</name></game>\n"
    "  <game><path>./Alpha (USA).nes</path><name>Duplicate entry</name></game>\n"
    "  <game/>\n"
    "  <folder><path>./Hidden Folder</path><hidden>yes</hidden></folder>\n"
    "</gameList>\n";

static const char *SNES_GAMELIST =
    "<gameList>\n"
    "<game><path>/home/pi/RetroPie/roms/snes/Zeta (USA).sfc</path><name>Zeta</name>\n"
    "  <image>/home/pi/RetroPie/roms/snes/media/zeta.png</image>\n"
    "  <thumbnail>~/.emulationstation/downloaded_images/snes/zeta.png</thumbnail></game>\n"
    "<game><path>Omega.smc</path><name>Omega</name></game>\n"
    "</gameList>";

static void build_fixture() {
  const char *tmp = getenv("TMPDIR");
  std::string t = std::string(tmp && *tmp ? tmp : "/tmp") + "/catalog_host_XXXXXX";
  std::vector<char> tmpl(t.begin(), t.end());
  tmpl.push_back(0);
  if (!mkdtemp(tmpl.data())) {
    perror("mkdtemp");
    exit(2);
  }
  g_root = tmpl.data();
  while (g_root.find("//") != std::string::npos) g_root.replace(g_root.find("//"), 2, "/");
  put_file("roms/nes/Alpha (USA).nes");
  put_file("roms/nes/Beta (Japan).nes");
  put_file("roms/nes/Beta (USA).nes");
  put_file("roms/nes/Gamma [!].NES");                     // upper-case extension
  put_file("roms/nes/._Alpha (USA).nes");                 // macOS AppleDouble
  put_file("roms/nes/.hidden.nes");
  put_file("roms/nes/readme.txt");                        // skipped
  put_file("roms/nes/Secret.nes");                        // hidden by gamelist
  put_file("roms/nes/Shooters/Delta (USA).nes");
  put_file("roms/nes/Shooters/Deep/Epsilon.zip");
  put_file("roms/nes/Empty/notes.txt");                   // skipped; folder pruned
  put_file("roms/nes/Hidden Folder/Theta.nes");           // folder hidden by gamelist
  put_file("roms/nes/media/covers/Alpha (USA).png");
  put_file("roms/nes/media/covers/Gamma [!].jpg");
  put_file("roms/nes/media/screenshots/Gamma [!].png");
  put_file("roms/nes/media/marquees/Nope.png");
  put_file("roms/nes/gamelist.xml", NES_GAMELIST);
  put_file("roms/GENESIS/Sonic.md");                      // alias, upper case
  put_file("roms/ports/doom/doom1.wad");
  put_file("roms/n64/Mario.z64");                         // unsupported system
  put_file("roms/gb/Tetris (JUE) (V1.1) [!].zip");
  put_file("roms/gb/ignored.gba");                        // wrong system
  put_file("roms/snes/Zeta (USA).sfc");
  put_file("roms/snes/Omega.smc");
  put_file("roms/snes/gamelist.xml", SNES_GAMELIST);
  put_file("roms/pcengine/notes.txt");                    // a system with no games
}

static const rm_system_t *sys(const char *id) {
  for (size_t i = 0; i < rm_catalog_system_count(); i++) {
    if (!strcmp(rm_catalog_system(i)->info->id, id)) return rm_catalog_system(i);
  }
  return nullptr;
}

static void test_titles() {
  char t[256];
  struct { const char *in, *out; } cases[] = {
    {"Tetris (JUE) (V1.1) [!].zip", "Tetris"},
    {"Bug's Life, A (USA) (SGB Enhanced) (GB Compatible).gbc", "Bug's Life, A"},
    {"Super Mario Bros. 3.nes", "Super Mario Bros. 3"},
    {"Mr. Do!.nes", "Mr. Do!"},
    {"(Prototype).nes", "(Prototype)"},
    {"Name (unbalanced.nes", "Name (unbalanced"},
    {"Nested (a (b)) [c].sfc", "Nested"},
    {"NoExtension", "NoExtension"},
  };
  for (auto &c : cases) {
    rm_title_from_file(c.in, t, sizeof(t));
    CHECK_STR(t, c.out);
  }
  rm_title_from_file("Tetris (JUE).zip", t, 4);  // truncation
  CHECK_STR(t, "Tet");
  CHECK(rm_release_year("19870101T000000") == 1987);
  CHECK(rm_release_year("") == 0);
  CHECK(rm_release_year("19xx") == 0);
}

static bool count_cb(const rm_gamelist_entry_t *e, void *ctx) {
  rm_gamelist_entry_t *out = (rm_gamelist_entry_t *)ctx;
  *out = *e;
  return true;
}

static void test_long_desc() {
  // 3000 two-byte characters: must be cut to whole characters under the cap.
  std::string xml = "<gameList><game><path>./x.nes</path><desc>";
  for (int i = 0; i < 3000; i++) xml += "\xC3\xA9";
  xml += "</desc></game></gameList>";
  put_file("long.xml", xml.c_str());
  rm_gamelist_entry_t *e = (rm_gamelist_entry_t *)calloc(1, sizeof(*e));
  int n = rm_gamelist_parse((g_root + "/long.xml").c_str(), count_cb, e);
  CHECK(n == 1);
  CHECK(e->truncated);
  size_t len = strlen(e->desc);
  CHECK(len < RM_GAMELIST_DESC_MAX && len % 2 == 0 && len >= RM_GAMELIST_DESC_MAX - 2);
  CHECK(rm_gamelist_parse((g_root + "/nope.xml").c_str(), count_cb, e) == -1);
  free(e);
}

static void test_catalog() {
  size_t n = rm_catalog_scan(g_root.c_str(), log_line);
  // nes, gb, megadrive, snes, doom -- in RM_SYSTEMS order; pcengine has none.
  CHECK(n == 5);
  const char *order[] = {"nes", "snes", "gb", "megadrive", "doom"};
  for (size_t i = 0; i < 5 && i < n; i++) CHECK_STR(rm_catalog_system(i)->info->id, order[i]);
  CHECK(sys("pcengine") == nullptr);

  const rm_system_t *s = sys("nes");
  CHECK(s != nullptr);
  if (!s) return;
  CHECK(s->game_count == 6);           // Alpha, Beta x2, Gamma, Delta, Epsilon
  CHECK(s->hidden == 2);               // Secret, Theta (inside the hidden folder)
  CHECK(s->skipped_files == 2);        // readme.txt, Empty/notes.txt
  CHECK(s->gamelist_entries == 8);
  CHECK(s->gamelist_matched == 5);     // Alpha, Secret, Shooters, delta, Hidden Folder
  CHECK(s->gamelist_missing == 2);     // Missing.nes, the empty <game/>
  CHECK(s->media_by_name == 2);        // Alpha's cover, Gamma's cover + screenshot

  // Top level: the folder first, then games by name.
  CHECK(s->top_count == 5);
  const rm_entry_t *e = s->entries;
  CHECK(e[0].is_folder);
  CHECK_STR(e[0].name, "Shoot 'em Ups");
  CHECK_STR(e[0].desc, "Pew");
  CHECK(e[0].game_count == 2);
  CHECK_STR(e[1].name, "Alpha & Omega \xC3\xA9" "dition \xE2\x98\x85 &bogus; R&D");
  CHECK_STR(e[1].desc, "Fight <bosses> & win and more");
  CHECK_STR(e[1].developer, "Studio");
  CHECK_STR(e[1].players, "1-2");
  CHECK(e[1].rating > 0.79f && e[1].rating < 0.81f);
  CHECK(e[1].favorite);
  CHECK(e[1].in_gamelist);
  CHECK(rm_release_year(e[1].release) == 1987);
  CHECK_STR(e[1].image, (g_root + "/roms/nes/media/screenshots/alpha-shot.png").c_str());
  CHECK_STR(e[1].thumbnail, (g_root + "/roms/nes/media/covers/Alpha (USA).png").c_str());
  // Duplicate cleaned names fall back to the file name.
  CHECK_STR(e[2].name, "Beta (Japan)");
  CHECK_STR(e[3].name, "Beta (USA)");
  CHECK_STR(e[4].name, "Gamma");
  CHECK_STR(e[4].file, "Gamma [!].NES");
  CHECK_STR(e[4].thumbnail, (g_root + "/roms/nes/media/covers/Gamma [!].jpg").c_str());
  CHECK_STR(e[4].image, (g_root + "/roms/nes/media/screenshots/Gamma [!].png").c_str());
  CHECK_STR(e[4].marquee, "");
  CHECK(e[4].rating < 0);
  for (uint32_t i = 0; i < s->entry_count; i++) {
    CHECK(strcmp(s->entries[i].file, "Secret.nes") != 0);
    CHECK(strcmp(s->entries[i].file, "Empty") != 0);
    CHECK(strcmp(s->entries[i].file, "Theta.nes") != 0);
  }

  // Inside "Shooters": the "Deep" folder, then Delta.
  const rm_entry_t *sh = &e[0];
  CHECK(sh->child_count == 2);
  const rm_entry_t *deep = &e[sh->first_child];
  CHECK(deep->is_folder);
  CHECK_STR(deep->name, "Deep");
  CHECK(deep->parent == 0);
  const rm_entry_t *delta = &e[sh->first_child + 1];
  CHECK_STR(delta->name, "Delta Force");
  CHECK_STR(delta->path, "Shooters/Delta (USA).nes");
  CHECK(deep->child_count == 1);
  const rm_entry_t *eps = &e[deep->first_child];
  CHECK_STR(eps->name, "Epsilon");
  char path[512];
  CHECK(rm_catalog_entry_path(s, eps, path, sizeof(path)));
  CHECK_STR(path, (g_root + "/roms/nes/Shooters/Deep/Epsilon.zip").c_str());
  CHECK(!rm_catalog_entry_path(s, eps, path, 8));

  // Absolute RetroPie paths in snes/gamelist.xml.
  s = sys("snes");
  CHECK(s && s->game_count == 2 && s->gamelist_matched == 2);
  if (s) {
    CHECK_STR(s->entries[0].name, "Omega");
    CHECK_STR(s->entries[1].name, "Zeta");
    CHECK_STR(s->entries[1].image, (g_root + "/roms/snes/media/zeta.png").c_str());
    CHECK_STR(s->entries[1].thumbnail, "");  // ~/.emulationstation path: not on the card
  }

  s = sys("megadrive");
  CHECK(s && s->game_count == 1);
  if (s) CHECK(strstr(s->dir, "/GENESIS") != nullptr);
  s = sys("gb");
  CHECK(s && s->game_count == 1 && s->skipped_files == 1);
  if (s) CHECK_STR(s->entries[0].name, "Tetris");
  s = sys("doom");
  CHECK(s && s->game_count == 1);

  rm_catalog_free();
  CHECK(rm_catalog_system_count() == 0);
  CHECK(rm_catalog_scan("/nonexistent", nullptr) == 0);
  CHECK(strstr(rm_catalog_error(), "no roms folder") != nullptr);
}

static int run_tests() {
  build_fixture();
  printf("fixture card: %s\n\n", g_root.c_str());
  test_titles();
  test_long_desc();
  test_catalog();
  std::string cmd = "rm -rf '" + g_root + "'";
  if (system(cmd.c_str()) != 0) printf("(could not remove %s)\n", g_root.c_str());
  printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
  if (argc >= 2 && !strcmp(argv[1], "--test")) return run_tests();
  if (argc >= 2) return scan_card(argv[1], argc >= 3 ? argv[2] : nullptr);
  fprintf(stderr, "usage: %s --test | <card root> [system]\n", argv[0]);
  return 2;
}
