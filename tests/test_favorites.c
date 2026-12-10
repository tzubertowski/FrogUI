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
#include <stdio.h>
#include <string.h>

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

    remove(FAVORITES_FILE);
    puts("favorites: ok");
    return 0;
}
