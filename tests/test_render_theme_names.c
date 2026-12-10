/* Scheme names longer than 31 characters must keep working end to end.
 *
 * Build (host):
 *   cc -fsanitize=address,undefined -Wall -Wextra tests/test_render_theme_names.c \
 *      render_theme.c -o /tmp/test_render_theme_names && /tmp/test_render_theme_names
 * Build (mipsel, run under qemu-user):
 *   mipsel-linux-gnu-gcc -mips32r2 -mhard-float -EL -static -Wall -Wextra \
 *      tests/test_render_theme_names.c render_theme.c -o /tmp/test_render_theme_names
 *   qemu-mipsel-static -cpu 74Kf -L /usr/mipsel-linux-gnu /tmp/test_render_theme_names
 *
 * The test builds its own schemes/ tree under a temporary directory and
 * changes into it, so it does not depend on the shipped schemes. */
#include "../render_theme.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void make_dir(const char *path) {
    assert(mkdir(path, 0755) == 0);
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f);
    fputs(text, f);
    fclose(f);
}

/* Create schemes/<name>.ini (row_height 40), a screen INI that sets the
 * browser background to `colour`, and a default wallpaper file. */
static void make_scheme(const char *name, const char *colour) {
    char path[512], text[128];
    snprintf(path, sizeof path, "schemes/%s.ini", name);
    write_file(path, "[renderer]\nrow_height = 40\n");
    snprintf(path, sizeof path, "schemes/%s", name);
    make_dir(path);
    snprintf(path, sizeof path, "schemes/%s/640x480", name);
    make_dir(path);
    snprintf(path, sizeof path, "schemes/%s/640x480/scheme", name);
    make_dir(path);
    snprintf(path, sizeof path, "schemes/%s/640x480/image", name);
    make_dir(path);
    snprintf(path, sizeof path, "schemes/%s/640x480/image/wall", name);
    make_dir(path);
    snprintf(path, sizeof path, "schemes/%s/640x480/image/wall/default.png", name);
    write_file(path, "x");
    snprintf(path, sizeof path, "schemes/%s/640x480/scheme/muxplore.ini", name);
    snprintf(text, sizeof text, "[background]\nbackground = %s\n", colour);
    write_file(path, text);
}

/* The theme's own screen INI and wallpaper must be the ones that are used. */
static void check_theme(const char *name, uint16_t background) {
    const RenderTheme *theme;
    char path[256];
    render_theme_load("vertical", name);
    theme = render_theme_current();
    assert(theme->row_height == 40);
    assert(theme->colours[RENDER_COLOUR_BACKGROUND] == background);
    assert(render_theme_asset_path(path, sizeof path, "640x480/image/wall/default.png"));
    assert(strstr(path, name) != NULL);
    assert(render_theme_background(path, sizeof path));
    assert(strstr(path, name) != NULL);
    assert(strcmp(theme->scheme_name, name) == 0);
}

int main(void) {
    char tmpl[] = "/tmp/frogui-names-XXXXXX";
    /* 40 characters; its first 31 are also the name of another theme. */
    const char *long_name = "Retro-Handheld-Collection-Deluxe-Edition";
    const char *prefix_name = "Retro-Handheld-Collection-Delux";
    char too_long[128], path[256];
    const RenderTheme *theme;

    assert(strlen(long_name) > 31);
    assert(strncmp(long_name, prefix_name, strlen(prefix_name)) == 0);
    assert(mkdtemp(tmpl));
    assert(chdir(tmpl) == 0);
    make_dir("schemes");

    /* A long name on its own: the screen INI and the wallpaper live in the
     * directory with the full name. */
    make_scheme(long_name, "ff0000");       /* RGB565 0xf800 */
    check_theme(long_name, 0xf800);

    /* A second theme named like the first 31 characters must not be picked
     * up for the long theme. */
    make_scheme(prefix_name, "00ff00");     /* RGB565 0x07e0 */
    check_theme(long_name, 0xf800);
    check_theme(prefix_name, 0x07e0);

    /* A name that cannot be kept whole is refused, not cut and half loaded. */
    memset(too_long, 'a', 100);
    too_long[100] = '\0';
    make_scheme(too_long, "0000ff");
    render_theme_load("vertical", too_long);
    theme = render_theme_current();
    assert(theme->scheme_name[0] == '\0');
    assert(theme->row_height != 40);
    assert(theme->colours[RENDER_COLOUR_BACKGROUND] == 0);

    assert(chdir("/") == 0);
    snprintf(path, sizeof path, "rm -rf %s", tmpl);
    assert(system(path) == 0);
    return 0;
}
