/* Host test for favorites.c. Build and run from the repository root:
 *
 *   cc -Wall -DFAVORITES_FILE='"/tmp/frogui_favorites_test.txt"' \
 *      -o /tmp/test_favorites tests/test_favorites.c favorites.c \
 *      && /tmp/test_favorites
 *
 * Cross-build and run as mipsel under qemu-user:
 *
 *   mipsel-linux-gnu-gcc -mips32r2 -mhard-float -EL -Wall \
 *      -DFAVORITES_FILE='"/tmp/frogui_favorites_test.txt"' \
 *      -o /tmp/test_favorites_mips tests/test_favorites.c favorites.c
 *   qemu-mipsel-static -cpu 74Kf -L /usr/mipsel-linux-gnu /tmp/test_favorites_mips
 */
#include "../favorites.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>

#ifndef FAVORITES_FILE
#error "build with -DFAVORITES_FILE='\"/tmp/frogui_favorites_test.txt\"'"
#endif

#define CORE "/mnt/sdcard/cubegm/cores/fceumm_libretro.so"

int main(void) {
    remove(FAVORITES_FILE);
    favorites_init();
    assert(favorites_get_count() == 0);

    /* A favourite and its path survive a reload. */
    assert(favorites_toggle(CORE, "Zelda", "/mnt/sdcard/Roms/NES/Zelda.nes"));
    favorites_load();
    assert(favorites_get_count() == 1);
    assert(favorites_is_favorited(CORE, "Zelda"));
    assert(strcmp(favorites_get_list()[0].full_path,
                  "/mnt/sdcard/Roms/NES/Zelda.nes") == 0);

    /* The structs hold a 255 character name and a 511 character path, and
     * a FAT file name may be that long, so favorites_save() can write a
     * line of over 800 bytes. It must read back whole, with its path. */
    char name[256], path[512];
    memset(name, 'N', 230);
    name[230] = '\0';
    snprintf(path, sizeof path, "/mnt/sdcard/Roms/NES/%s.nes", name);
    assert(favorites_toggle(CORE, name, path));
    assert(favorites_toggle(CORE, "Metroid", "/mnt/sdcard/Roms/NES/Metroid.nes"));

    favorites_load();
    if (favorites_get_count() != 3 ||
        strcmp(favorites_get_list()[1].full_path, path) != 0)
        printf("after reload: %d favourites, long path is %zu bytes (want %zu)\n",
               favorites_get_count(),
               favorites_get_count() > 1 ? strlen(favorites_get_list()[1].full_path) : (size_t)0,
               strlen(path));
    assert(favorites_get_count() == 3);
    assert(strcmp(favorites_get_list()[0].game_name, "Zelda") == 0);
    assert(strcmp(favorites_get_list()[1].game_name, name) == 0);
    assert(strcmp(favorites_get_list()[1].full_path, path) == 0);
    assert(strcmp(favorites_get_list()[2].game_name, "Metroid") == 0);

    /* A save that fails part-way (full card, I/O error) must leave the
     * previous file in place instead of a truncated one. Make the write
     * fail by lowering the file size limit: it stops with EFBIG after 500
     * bytes, while the 50 entries below take about 4200. */
    remove(FAVORITES_FILE);
    favorites_init();
    for (int i = 0; i < 50; i++) {
        snprintf(name, sizeof name, "Game %02d", i);
        snprintf(path, sizeof path, "/mnt/sdcard/Roms/NES/%s.nes", name);
        assert(favorites_toggle(CORE, name, path));
    }

    struct rlimit old, lim;
    signal(SIGXFSZ, SIG_IGN);
    assert(getrlimit(RLIMIT_FSIZE, &old) == 0);
    lim = old;
    lim.rlim_cur = 500;
    assert(setrlimit(RLIMIT_FSIZE, &lim) == 0);
    assert(!favorites_toggle(CORE, "Game 10", "/mnt/sdcard/Roms/NES/Game 10.nes"));
    assert(setrlimit(RLIMIT_FSIZE, &old) == 0);

    favorites_load();
    if (favorites_get_count() != 50)
        printf("after the failed save: %d favourites on disk, want 50\n",
               favorites_get_count());
    assert(favorites_get_count() == 50);
    assert(favorites_is_favorited(CORE, "Game 10"));
    assert(strcmp(favorites_get_list()[49].game_name, "Game 49") == 0);

    /* With the limit gone, saving works again. */
    assert(!favorites_toggle(CORE, "Game 10", "/mnt/sdcard/Roms/NES/Game 10.nes"));
    favorites_load();
    assert(favorites_get_count() == 49);
    assert(!favorites_is_favorited(CORE, "Game 10"));

    remove(FAVORITES_FILE);
    puts("favorites: ok");
    return 0;
}
