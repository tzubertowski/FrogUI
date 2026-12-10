/* A UTF-8 byte order mark at the start of a scheme .ini or a style profile
 * must not make the parser lose the first section or the whole profile.
 *
 * Build (host):
 *   cc -fsanitize=address,undefined -Wall -Wextra tests/test_theme_bom.c \
 *      render_theme.c -o /tmp/test_theme_bom && /tmp/test_theme_bom
 * Build (mipsel, run under qemu-user):
 *   mipsel-linux-gnu-gcc -mips32r2 -mhard-float -EL -static -Wall -Wextra \
 *      tests/test_theme_bom.c render_theme.c -o /tmp/test_theme_bom
 *   qemu-mipsel-static -cpu 74Kf -L /usr/mipsel-linux-gnu /tmp/test_theme_bom
 *
 * theme_profile.c is included so that its static parse() can be called on a
 * buffer; theme_profile_load() only reads /mnt/sdcard. The scheme part builds
 * its own schemes/ tree under a temporary directory. */
#include "../theme_profile.c"
#include "../render_theme.h"

#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

#define BOM "\xEF\xBB\xBF"

static void write_scheme(const char *name, const char *text) {
    char path[128];
    FILE *f;
    snprintf(path, sizeof path, "schemes/%s.ini", name);
    f = fopen(path, "w");
    assert(f);
    fputs(text, f);
    fclose(f);
}

int main(void) {
    char tmpl[] = "/tmp/frogui-bom-XXXXXX", cmd[64];
    const RenderTheme *theme;
    ThemeProfile profile;

    /* Style profile. */
    memset(&profile, 0, sizeof profile);
    assert(parse(BOM "{\"font_size\": 22, \"pillboxes\": true}", &profile));
    assert(profile.has_font_size && profile.font_size == 22);
    assert(profile.has_pillboxes && profile.pillboxes == 1);
    memset(&profile, 0, sizeof profile);
    assert(parse("{\"font_size\": 22}", &profile) && profile.font_size == 22);
    memset(&profile, 0, sizeof profile);
    assert(!parse(BOM, &profile));
    assert(!parse(BOM BOM "{}", &profile));
    assert(!parse("{" BOM "}", &profile));

    /* Scheme .ini: the first section after the mark is kept. */
    assert(mkdtemp(tmpl));
    assert(chdir(tmpl) == 0);
    assert(mkdir("schemes", 0755) == 0);
    write_scheme("Bom", BOM "[renderer]\nrow_height = 40\n[colours]\ntext = ff0000\n");
    write_scheme("BomCrlf", BOM "[renderer]\r\nrow_height = 41\r\n[colours]\r\ntext = 00ff00\r\n");
    write_scheme("BomComment", BOM "; made on Windows\n[renderer]\nrow_height = 42\n");
    write_scheme("Plain", "[renderer]\nrow_height = 43\n");
    write_scheme("Tiny", "\n");
    write_scheme("Empty", "");

    render_theme_load("vertical", "Bom");
    theme = render_theme_current();
    assert(theme->row_height == 40);
    assert(theme->colours[RENDER_COLOUR_TEXT] == 0xf800);
    render_theme_load("vertical", "BomCrlf");
    theme = render_theme_current();
    assert(theme->row_height == 41);
    assert(theme->colours[RENDER_COLOUR_TEXT] == 0x07e0);
    render_theme_load("vertical", "BomComment");
    assert(render_theme_current()->row_height == 42);
    render_theme_load("vertical", "Plain");
    assert(render_theme_current()->row_height == 43);
    /* Files shorter than the mark still load as before. */
    render_theme_load("vertical", "Tiny");
    assert(render_theme_current()->row_height == 32);
    render_theme_load("vertical", "Empty");
    assert(render_theme_current()->row_height == 32);

    assert(chdir("/") == 0);
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmpl);
    assert(system(cmd) == 0);
    return 0;
}
