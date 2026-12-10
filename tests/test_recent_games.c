/* Host test for recent_games.c. Build and run from the repository root:
 *
 *   cc -Wall -DHISTORY_FILE='"/tmp/frogui_history_test.txt"' \
 *      -o /tmp/test_recent_games tests/test_recent_games.c recent_games.c \
 *      && /tmp/test_recent_games
 *
 * Cross-build and run as mipsel under qemu-user:
 *
 *   mipsel-linux-gnu-gcc -mips32r2 -mhard-float -EL -Wall \
 *      -DHISTORY_FILE='"/tmp/frogui_history_test.txt"' \
 *      -o /tmp/test_recent_games_mips tests/test_recent_games.c recent_games.c
 *   qemu-mipsel-static -cpu 74Kf -L /usr/mipsel-linux-gnu /tmp/test_recent_games_mips
 */
#include "../recent_games.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>

#define CORE "/mnt/sdcard/cubegm/cores/fceumm_libretro.so"

int main(void) {
    remove(HISTORY_FILE);
    recent_games_init();
    assert(recent_games_get_count() == 0);

    /* A played game and its path survive a reload. */
    recent_games_add(CORE, "Zelda", "/mnt/sdcard/Roms/NES/Zelda.nes");
    recent_games_load();
    assert(recent_games_get_count() == 1);
    assert(strcmp(recent_games_get_list()[0].game_name, "Zelda") == 0);
    assert(strcmp(recent_games_get_list()[0].full_path,
                  "/mnt/sdcard/Roms/NES/Zelda.nes") == 0);

    /* The structs hold a 255 character name and a 511 character path, and
     * a FAT file name may be that long, so recent_games_save() can write a
     * line of over 800 bytes. It must read back whole, with its path. */
    char name[256], path[512];
    memset(name, 'N', 230);
    name[230] = '\0';
    snprintf(path, sizeof path, "/mnt/sdcard/Roms/NES/%s.nes", name);
    recent_games_add(CORE, name, path);
    recent_games_add(CORE, "Metroid", "/mnt/sdcard/Roms/NES/Metroid.nes");

    recent_games_load();
    if (recent_games_get_count() != 3 ||
        strcmp(recent_games_get_list()[1].full_path, path) != 0)
        printf("after reload: %d games, long path is %zu bytes (want %zu)\n",
               recent_games_get_count(),
               recent_games_get_count() > 1 ? strlen(recent_games_get_list()[1].full_path) : (size_t)0,
               strlen(path));
    assert(recent_games_get_count() == 3);
    assert(strcmp(recent_games_get_list()[0].game_name, "Metroid") == 0);
    assert(strcmp(recent_games_get_list()[1].game_name, name) == 0);
    assert(strcmp(recent_games_get_list()[1].full_path, path) == 0);
    assert(strcmp(recent_games_get_list()[2].game_name, "Zelda") == 0);

    /* Playing a game again moves it to the top and makes the entry point at
     * the file that was just launched, so A on the Recents entry starts what
     * the player played last (another folder, or another file with the same
     * base name such as Game.cue and Game.bin). */
    remove(HISTORY_FILE);
    recent_games_init();
    recent_games_add(CORE, "Tetris", "/mnt/sdcard/Roms/GB/Tetris.gb");
    recent_games_add(CORE, "Metroid", "/mnt/sdcard/Roms/NES/Metroid.nes");
    recent_games_add(CORE, "Tetris", "/mnt/sdcard/Roms/GB/Hacks/Tetris.gb");
    recent_games_load();
    assert(recent_games_get_count() == 2);
    assert(strcmp(recent_games_get_list()[0].game_name, "Tetris") == 0);
    if (strcmp(recent_games_get_list()[0].full_path,
               "/mnt/sdcard/Roms/GB/Hacks/Tetris.gb") != 0)
        printf("replayed entry keeps path %s\n", recent_games_get_list()[0].full_path);
    assert(strcmp(recent_games_get_list()[0].full_path,
                  "/mnt/sdcard/Roms/GB/Hacks/Tetris.gb") == 0);

    /* An entry from the old "core|game" file format has no path. Playing it
     * again must fill the path in. */
    FILE *f = fopen(HISTORY_FILE, "w");
    assert(f);
    fprintf(f, "%s|Tetris\n", CORE);
    fclose(f);
    recent_games_load();
    assert(recent_games_get_count() == 1);
    assert(recent_games_get_list()[0].full_path[0] == '\0');
    recent_games_add(CORE, "Tetris", "/mnt/sdcard/Roms/GB/Tetris.gb");
    recent_games_load();
    assert(recent_games_get_count() == 1);
    if (recent_games_get_list()[0].full_path[0] == '\0')
        printf("replayed old-format entry still has no path\n");
    assert(strcmp(recent_games_get_list()[0].full_path,
                  "/mnt/sdcard/Roms/GB/Tetris.gb") == 0);

    /* A save that fails part-way (full card, I/O error) must leave the
     * previous file in place instead of a truncated one. Make the write
     * fail by lowering the file size limit: it stops with EFBIG after 300
     * bytes, while the 10 entries below take about 850. */
    remove(HISTORY_FILE);
    recent_games_init();
    for (int i = 0; i < MAX_RECENT_GAMES; i++) {
        snprintf(name, sizeof name, "Game %02d", i);
        snprintf(path, sizeof path, "/mnt/sdcard/Roms/NES/%s.nes", name);
        recent_games_add(CORE, name, path);
    }

    struct rlimit old, lim;
    signal(SIGXFSZ, SIG_IGN);
    assert(getrlimit(RLIMIT_FSIZE, &old) == 0);
    lim = old;
    lim.rlim_cur = 300;
    assert(setrlimit(RLIMIT_FSIZE, &lim) == 0);
    recent_games_add(CORE, "New Game", "/mnt/sdcard/Roms/NES/New Game.nes");
    assert(setrlimit(RLIMIT_FSIZE, &old) == 0);

    recent_games_load();
    if (recent_games_get_count() != MAX_RECENT_GAMES)
        printf("after the failed save: %d games on disk, want %d\n",
               recent_games_get_count(), MAX_RECENT_GAMES);
    assert(recent_games_get_count() == MAX_RECENT_GAMES);
    assert(strcmp(recent_games_get_list()[0].game_name, "Game 09") == 0);
    assert(strcmp(recent_games_get_list()[MAX_RECENT_GAMES - 1].game_name, "Game 00") == 0);

    /* With the limit gone, saving works again. */
    recent_games_add(CORE, "New Game", "/mnt/sdcard/Roms/NES/New Game.nes");
    recent_games_load();
    assert(recent_games_get_count() == MAX_RECENT_GAMES);
    assert(strcmp(recent_games_get_list()[0].game_name, "New Game") == 0);
    assert(strcmp(recent_games_get_list()[MAX_RECENT_GAMES - 1].game_name, "Game 01") == 0);

    remove(HISTORY_FILE);
    puts("recent_games: ok");
    return 0;
}
