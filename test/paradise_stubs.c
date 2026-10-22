#include <plugin_rows.h>

// catalog.c reports a download's progress through plugin_rows.c, which
// carries the plugin list with it. These tests download nothing, so a bar
// that is always busy stands in.

int plugin_download_progress(xa_i64 got, xa_i64 total, xa_bool installing)
{
    (void)got;
    (void)total;
    (void)installing;
    return PLUGIN_PROGRESS_BUSY;
}
