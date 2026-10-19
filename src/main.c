// Builds the catalog's index from the entries in the repo:
//
//     catalog-index [--check | --verify | --list] [--drafts] [--root DIR]
//                   [--skins DIR] [--commit HEX] [--sequence N]
//                   [--max-total BYTES]
//
// Writes DIR/index.pcat, which follows the one already there, or with --check
// only says whether it could. --verify builds it again with the sequence
// number DIR/index.pcat has and says whether the text comes out the same, for
// checking an index against the entries it was made from. --list checks the
// entries as --check does and prints a line for each: its id, its kind, and
// the skins a variant is for or "-". --drafts reads drafts/ in place of
// entries/, with --check or --list only, since drafts never go in an index.
// --sequence gives the sequence number, where it isn't the one above
// DIR/index.pcat's, as when that is the working copy of an index that was
// committed already. DIR is the repo, the current folder to begin with; --skins
// is paradise-skins, beside it to begin with. --commit says what commit the
// files are at where the repo's .git can't, and --max-total lowers the 1 GiB a
// catalog may hold, for trying the refusal. Each problem is "PATH:LINE: error:
// WHAT" with PATH from DIR, or "error: WHAT" with no file to point at. Exits 1
// when there is one and writes nothing.
//
// Signing is a step of its own, with xo-app's sign tool. This never
// touches a key. Like any xo-app program it needs a display, so headless
// it runs under xvfb-desktop.

#include "index.h"

#include <xo-app/xa_app.h>
#include <xo-app/xa_file.h>
#include <xo-app/xa_memory.h>
#include <xo-app/xa_string.h>

#include <stdio.h>
#include <string.h>

static xa_bool parse_bytes(const char* s, xa_i64* out)
{
    xa_i64 v = 0;

    if (*s == '\0')
    {
        return XA_FALSE;
    }
    for (; *s != '\0'; ++s)
    {
        if (*s < '0' || *s > '9' || v > ((xa_i64)1 << 58))
        {
            return XA_FALSE;
        }
        v = v * 10 + (*s - '0');
    }
    *out = v;
    return XA_TRUE;
}

static void usage(void)
{
    fprintf(stderr, "catalog-index [--check | --verify | --list] [--drafts] "
                    "[--root DIR] [--skins DIR] [--commit HEX] [--sequence N] "
                    "[--max-total BYTES]\n");
}

static int run_in(xa_context* ctx, xa_arena* arena)
{
    index_options opt;
    index_result res;
    xa_bool check = XA_FALSE;
    xa_bool verify = XA_FALSE;
    xa_bool list = XA_FALSE;
    xa_i64 sequence = 0;
    const char* committed = NULL;
    xa_usize committed_size = 0;
    const char* skins = NULL;
    const char* prefix;
    const index_problem* p;
    xa_result r;
    int code = 0;
    int i;

    memset(&opt, 0, sizeof(opt));
    opt.root = ".";
    for (i = 1; i < xa_arg_count(ctx); ++i)
    {
        const char* a = xa_arg(ctx, i);
        const char* v = i + 1 < xa_arg_count(ctx) ? xa_arg(ctx, i + 1) : NULL;

        if (strcmp(a, "--check") == 0)
        {
            check = XA_TRUE;
        }
        else if (strcmp(a, "--verify") == 0)
        {
            verify = XA_TRUE;
        }
        else if (strcmp(a, "--list") == 0)
        {
            list = XA_TRUE;
        }
        else if (strcmp(a, "--drafts") == 0)
        {
            opt.entries = DRAFTS_DIR;
        }
        else if (v != NULL && strcmp(a, "--sequence") == 0 &&
                 parse_bytes(v, &sequence) && sequence > 0 &&
                 sequence < 999999999)
        {
            opt.sequence = (int)sequence;
            i += 1;
        }
        else if (v != NULL && strcmp(a, "--root") == 0)
        {
            opt.root = v;
            i += 1;
        }
        else if (v != NULL && strcmp(a, "--skins") == 0)
        {
            skins = v;
            i += 1;
        }
        else if (v != NULL && strcmp(a, "--commit") == 0)
        {
            opt.commit = v;
            i += 1;
        }
        else if (v != NULL && strcmp(a, "--max-total") == 0 &&
                 parse_bytes(v, &opt.max_total) && opt.max_total > 0)
        {
            i += 1;
        }
        else
        {
            usage();
            return 2;
        }
    }
    if (opt.entries != NULL && ((!check && !list) || verify))
    {
        usage();
        return 2;
    }
    opt.skins = skins != NULL
                    ? skins
                    : xa_path_join(arena, opt.root, "../paradise-skins");
    prefix =
        strcmp(opt.root, ".") == 0 ? "" : xa_str_format(arena, "%s/", opt.root);

    if (verify)
    {
        void* data;
        xa_usize size;
        char err[256];

        r = xa_file_read_all(ctx, xa_path_join(arena, opt.root, INDEX_FILE),
                             arena, &data, &size);
        if (r != XA_OK || !index_read_sequence(arena, (const char*)data, size,
                                               &opt.sequence, err, sizeof(err)))
        {
            printf("%s%s: error: %s\n", prefix, INDEX_FILE,
                   r != XA_OK ? "can't read it" : err);
            return 1;
        }
        committed = (const char*)data;
        committed_size = size;
    }
    r = index_build(ctx, arena, &opt, &res);
    if (r != XA_OK)
    {
        fprintf(stderr, "catalog-index: %s\n", xa_result_string(r));
        return 2;
    }
    for (p = res.problems; p != NULL; p = p->next)
    {
        if (p->path == NULL)
        {
            printf("error: %s\n", p->what);
        }
        else if (p->line > 0)
        {
            printf("%s%s:%d: error: %s\n", prefix, p->path, p->line, p->what);
        }
        else
        {
            printf("%s%s: error: %s\n", prefix, p->path, p->what);
        }
    }
    if (res.problem_count > 0)
    {
        printf("%d problem%s; no index written\n", res.problem_count,
               res.problem_count == 1 ? "" : "s");
        code = 1;
    }
    else if (list)
    {
        for (i = 0; i < res.entry_count; ++i)
        {
            printf("%s %s %s\n", res.listing[i].id,
                   index_kind_name(res.listing[i].kind),
                   res.listing[i].for_ids != NULL ? res.listing[i].for_ids
                                                  : "-");
        }
    }
    else if (verify)
    {
        if (res.size == committed_size &&
            memcmp(res.text, committed, committed_size) == 0)
        {
            printf("%s%s is what the %d entries at %s give\n", prefix,
                   INDEX_FILE, res.entry_count, res.commit);
        }
        else
        {
            printf("%s%s: error: not what the entries at %s give, with "
                   "sequence %d\n",
                   prefix, INDEX_FILE, res.commit, res.sequence);
            code = 1;
        }
    }
    else
    {
        const char* out = xa_path_join(arena, opt.root, INDEX_FILE);

        if (!check)
        {
            r = xa_file_write_all(ctx, out, res.text, res.size);
            if (r != XA_OK)
            {
                fprintf(stderr, "catalog-index: can't write %s: %s\n", out,
                        xa_result_string(r));
                code = 1;
            }
        }
        if (code == 0)
        {
            printf("%d entries, %d files, %lld bytes; sequence %d at %s; %s\n",
                   res.entry_count, res.file_count, res.total, res.sequence,
                   res.commit,
                   check ? "checked, nothing written" : INDEX_FILE " written");
        }
    }
    fflush(stdout);
    return code;
}

static xa_result init(xa_context* ctx, void* user)
{
    xa_arena* arena;
    int code;

    *(xa_bool*)user = XA_TRUE;
    if (xa_arena_create(ctx, 0, &arena) != XA_OK)
    {
        return XA_ERROR_OUT_OF_MEMORY;
    }
    code = run_in(ctx, arena);
    xa_arena_destroy(arena);
    xa_quit(ctx, code);
    return XA_OK;
}

int main(int argc, char** argv)
{
    static xa_bool started;
    xa_app_desc d;
    int r;

    memset(&d, 0, sizeof(d));
    d.app_name = "paradise-plugins";
    d.argc = argc;
    d.argv = argv;
    d.init = init;
    d.user = &started;
    d.keep_running_without_windows = XA_TRUE;
    r = xa_run(&d);
    if (!started)
    {
        // xo-app needs a display even with no windows to open.
        fprintf(stderr, "catalog-index: couldn't start; is there a display?\n");
        return r != 0 ? r : 1;
    }
    return r;
}
