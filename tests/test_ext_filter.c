/* Host test for ext_filter.c. Build and run from the repository root:
 *
 *   cc -Wall -DFILTERS_FILE='"/tmp/frogui_ext_filters_test.txt"' \
 *      -o /tmp/test_ext_filter tests/test_ext_filter.c ext_filter.c \
 *      && /tmp/test_ext_filter
 */
#include "../ext_filter.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifndef FILTERS_FILE
#error "build with -DFILTERS_FILE='\"/tmp/frogui_ext_filters_test.txt\"'"
#endif

static int visible(const char *folder, const char *ext) {
    return !ext_filter_should_hide(folder, ext);
}

int main(void) {
    remove(FILTERS_FILE);

    /* Built-in PS1 whitelist: only disc index files are listed. */
    ext_filter_load();
    assert(visible("ps1", "cue"));
    assert(!visible("ps1", "bin"));

    /* Turning the whitelist off keeps working across a reload. */
    ext_filter_set_enabled("ps1", false);
    ext_filter_load();
    assert(visible("ps1", "bin"));
    ext_filter_set_enabled("ps1", true);

    /* Removing every extension means "no filter". That choice must survive a
     * reload instead of the built-in defaults coming back. */
    const char *disc[] = { "cue", "m3u", "pbp", "iso", "chd", "img", "mdf" };
    for (size_t i = 0; i < sizeof disc / sizeof disc[0]; i++)
        ext_filter_toggle_ext("ps1", disc[i]);
    assert(ext_filter_ext_count("ps1") == 0);
    assert(visible("ps1", "bin"));

    ext_filter_load();
    assert(ext_filter_ext_count("ps1") == 0);
    assert(visible("ps1", "bin"));

    /* Adding an extension to the emptied folder starts a whitelist again. */
    assert(ext_filter_toggle_ext("ps1", "cue"));
    ext_filter_load();
    assert(ext_filter_ext_count("ps1") == 1);
    assert(visible("ps1", "cue"));
    assert(!visible("ps1", "bin"));

    /* A folder with no whitelist never hides anything. */
    assert(visible("gba", "gba"));
    assert(visible("gba", "zip"));

    remove(FILTERS_FILE);
    puts("ext_filter: ok");
    return 0;
}
