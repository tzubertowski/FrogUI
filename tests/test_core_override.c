/* Host test for core_override.c. Build and run from the repository root:
 *
 *   cc -Wall -DOVERRIDE_FILE='"/tmp/frogui_core_overrides_test.txt"' \
 *      -o /tmp/test_core_override tests/test_core_override.c core_override.c \
 *      && /tmp/test_core_override
 *
 * Cross-build and run as mipsel under qemu-user:
 *
 *   mipsel-linux-gnu-gcc -mips32r2 -mhard-float -EL -Wall \
 *      -DOVERRIDE_FILE='"/tmp/frogui_core_overrides_test.txt"' \
 *      -o /tmp/test_core_override_mips tests/test_core_override.c core_override.c
 *   qemu-mipsel-static -cpu 74Kf -L /usr/mipsel-linux-gnu /tmp/test_core_override_mips
 */
#include "../core_override.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifndef OVERRIDE_FILE
#error "build with -DOVERRIDE_FILE='\"/tmp/frogui_core_overrides_test.txt\"'"
#endif

static void write_file(const char *text) {
    FILE *f = fopen(OVERRIDE_FILE, "wb");
    assert(f);
    fputs(text, f);
    fclose(f);
}

static void expect_core(const char *rom, const char *want) {
    const char *got = core_override_lookup(rom, NULL);
    if (!got || strcmp(got, want) != 0)
        printf("lookup(%s): got %s (%zu bytes), want %s (%zu bytes)\n", rom,
               got ? got : "(null)", got ? strlen(got) : (size_t)0,
               want, strlen(want));
    assert(got && strcmp(got, want) == 0);
}

int main(void) {
    remove(OVERRIDE_FILE);

    /* A set survives a reload; a per-game entry wins over a per-folder one. */
    core_override_load();
    core_override_set("/roms/gb/Tetris.gb", "/cores/gambatte_libretro.so");
    core_override_set("/roms/gb", "/cores/tgbdual_libretro.so");
    core_override_load();
    expect_core("/roms/gb/Tetris.gb", "/cores/gambatte_libretro.so");
    assert(strcmp(core_override_lookup("/roms/gb/Other.gb", "/roms/gb"),
                  "/cores/tgbdual_libretro.so") == 0);

    /* The file lives on a FAT card that users edit from a PC, so a text
     * editor on Windows may have saved it with CRLF line endings. The core
     * path must not keep the carriage return: dlopen() on it fails. */
    write_file("/roms/gb/Tetris.gb|/cores/gambatte_libretro.so\r\n"
               "/roms/gba|/cores/mgba_libretro.so\r\n"
               "/roms/nes/Zelda.nes|/cores/fceumm_libretro.so\r");
    core_override_load();
    expect_core("/roms/gb/Tetris.gb", "/cores/gambatte_libretro.so");
    expect_core("/roms/gba", "/cores/mgba_libretro.so");
    expect_core("/roms/nes/Zelda.nes", "/cores/fceumm_libretro.so");

    remove(OVERRIDE_FILE);
    puts("core_override: ok");
    return 0;
}
