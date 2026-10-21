#include "index.h"

#include <catalog.h>

#include <xo-app/xa_file.h>
#include <xo-app/xa_sign.h>
#include <xo-app/xa_string.h>
#include <xo-app/xa_test.h>

#include <string.h>

// Paradise reads what this tool writes and checks it against the key kept in
// this repo. These run the one through the other, paradise's own catalog.c
// built in beside the tool, where a limit or a key copied into both would
// otherwise be kept alike by hand.

#define COMMIT "0123456789abcdef0123456789abcdef01234567"
#define SHA_ABC                                                            \
    "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192" \
    "992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"

// Run from the repo's root, as the rest of the tests and CI are.
#define PARADISE_KEY "../paradise/assets/catalog.pub"
#define REPO_KEY "catalog.pub"

static char* read_text(xa_test* xa__t, xa_arena* a, const char* path)
{
    void* data = NULL;
    xa_usize size = 0;

    XA_CHECK(xa_file_read_all(XA_CTX, path, a, &data, &size) == XA_OK);
    return data != NULL ? (char*)data : (char*)"";
}

XA_TEST(paradises_key_is_the_one_in_this_repo)
{
    xa_arena* a;

    XA_REQUIRE(xa_arena_create(XA_CTX, 0, &a) == XA_OK);
    XA_CHECK(strlen(read_text(xa__t, a, REPO_KEY)) > 0);
    XA_CHECK_EQ_STR(read_text(xa__t, a, REPO_KEY),
                    read_text(xa__t, a, PARADISE_KEY));
    xa_arena_destroy(a);
}

XA_TEST(the_committed_index_is_signed_and_paradise_reads_it)
{
    xa_arena* a;
    xa_u8 key[XA_SIGN_PUBLIC_SIZE];
    char hex[XA_SIGN_PUBLIC_SIZE * 2 + 1];
    char* text;
    char* sig;
    catalog_index idx;
    char err[256];

    XA_REQUIRE(xa_arena_create(XA_CTX, 0, &a) == XA_OK);
    // The key's hex and a line end.
    memcpy(hex, read_text(xa__t, a, PARADISE_KEY), sizeof(hex) - 1);
    hex[sizeof(hex) - 1] = '\0';
    XA_REQUIRE(xa_sign_unhex(hex, key, sizeof(key)));
    text = read_text(xa__t, a, "index.pcat");
    sig = read_text(xa__t, a, "index.pcat.sig");

    // Paradise's key and paradise's check of the signature.
    XA_CHECK(catalog_signed(XA_CTX, key, text, strlen(text), sig, strlen(sig)));
    memset(&idx, 0, sizeof(idx));
    XA_CHECK(catalog_index_parse(a, text, strlen(text), &idx, err,
                                 sizeof(err)) == XA_OK);
    XA_CHECK(idx.sequence >= 1);
    XA_CHECK(idx.count >= 1);
    xa_arena_destroy(a);
}

// ---------------------------------------------------------------------------
// The limits

typedef enum which
{
    W_ID,
    W_NAME,
    W_AUTHOR,
    W_COMPONENT,
    W_PATH,
    W_DEPTH
} which;

// An entry with one thing made as long as a limit asks: its id, name,
// author, and the path of a file in it.
typedef struct shape
{
    const char* id;
    const char* name;
    const char* author;
    const char* path;
} shape;

static char* repeat(xa_arena* a, char c, int n)
{
    char* s = (char*)xa_arena_alloc(a, (xa_usize)n + 1);

    memset(s, c, (xa_usize)n);
    s[n] = '\0';
    return s;
}

// A path of exactly total bytes in folders deep, no part of it past 64.
static const char* path_of(xa_arena* a, int total, int folders)
{
    char* s = (char*)xa_arena_alloc(a, (xa_usize)total + 1);
    int per = (total - folders) / (folders + 1);
    int extra = (total - folders) - per * (folders + 1);
    int i;
    xa_usize at = 0;

    for (i = 0; i <= folders; ++i)
    {
        int len = per + (i == folders ? extra : 0);

        memset(s + at, 'a', (xa_usize)len);
        at += (xa_usize)len;
        if (i < folders)
        {
            s[at++] = '/';
        }
    }
    s[at] = '\0';
    return s;
}

static shape shape_for(xa_arena* a, which w, int n)
{
    shape s;

    s.id = "limit";
    s.name = "Name";
    s.author = "Author";
    s.path = "x.txt";
    switch (w)
    {
    case W_ID:
        s.id = repeat(a, 'a', n);
        break;
    case W_NAME:
        s.name = repeat(a, 'n', n);
        break;
    case W_AUTHOR:
        s.author = repeat(a, 'u', n);
        break;
    case W_COMPONENT:
        s.path = repeat(a, 'c', n);
        break;
    case W_PATH:
        s.path = path_of(a, n, 8);
        break;
    case W_DEPTH:
        s.path = path_of(a, 3 * n + 3, n);
        break;
    }
    return s;
}

static void put_in(xa_test* xa__t, xa_arena* a, const char* base,
                   const char* rel, const char* text)
{
    const char* path = xa_path_join(a, base, rel);

    XA_REQUIRE(xa_dir_create(XA_CTX, xa_path_dir(a, path)) == XA_OK);
    XA_REQUIRE(xa_file_write_all(XA_CTX, path, text, strlen(text)) == XA_OK);
}

// Whether this tool takes the shape, with the index it wrote in *text.
static xa_bool tool_takes(xa_test* xa__t, xa_arena* a, const shape* s, int tag,
                          const char** text)
{
    index_options o;
    index_result r;
    const char* root =
        xa_path_join(a, XA_TEMP_DIR, xa_str_format(a, "repo%d", tag));
    const char* skins =
        xa_path_join(a, XA_TEMP_DIR, xa_str_format(a, "skins%d", tag));
    const char* entry = xa_str_format(a, "entries/%s", s->id);

    XA_REQUIRE(xa_dir_create(XA_CTX, root) == XA_OK);
    put_in(xa__t, a, skins, "classic/skin.pss", "x");
    put_in(xa__t, a, root, xa_str_format(a, "%s/entry.pcat", entry),
           xa_str_format(a,
                         "paradise_entry 2\nkind skin\nname \"%s\"\n"
                         "version 1\nauthor \"%s\"\nparadise 1.2.0\n"
                         "skin_language 1\n",
                         s->name, s->author));
    put_in(xa__t, a, root, xa_str_format(a, "%s/skin.pss", entry), "abc");
    put_in(xa__t, a, root, xa_str_format(a, "%s/%s", entry, s->path), "abc");
    memset(&o, 0, sizeof(o));
    o.root = root;
    o.skins = skins;
    o.commit = COMMIT;
    XA_REQUIRE(index_build(XA_CTX, a, &o, &r) == XA_OK);
    *text = r.text;
    return r.problem_count == 0;
}

// Whether paradise takes the shape, in text, or in an index written out by
// hand when that is NULL, since this tool won't write one it refuses.
static xa_bool paradise_takes(xa_arena* a, const shape* s, const char* text)
{
    catalog_index idx;
    char err[256];

    if (text == NULL)
    {
        text = xa_str_format(a,
                             "paradise_index 2\nsequence 1\ncommit " COMMIT
                             "\n\nentry %s {\n    kind skin\n"
                             "    name \"%s\"\n    version 1\n"
                             "    author \"%s\"\n    paradise 1.2.0\n"
                             "    skin_language 1\n"
                             "    file %s 3 " SHA_ABC "\n"
                             "    file skin.pss 3 " SHA_ABC "\n}\n",
                             s->id, s->name, s->author, s->path);
    }
    memset(&idx, 0, sizeof(idx));
    return catalog_index_parse(a, text, strlen(text), &idx, err, sizeof(err)) ==
           XA_OK;
}

// At the limit the tool's own index reads in paradise; one over, both refuse.
static void same_limit(xa_test* xa__t, which w, int limit)
{
    xa_arena* a;
    int over;

    XA_REQUIRE(xa_arena_create(XA_CTX, 0, &a) == XA_OK);
    for (over = 0; over <= 1; ++over)
    {
        shape s = shape_for(a, w, limit + over);
        const char* text = NULL;
        xa_bool tool = tool_takes(xa__t, a, &s, (int)w * 2 + over, &text);

        XA_CHECK(tool == (over == 0));
        XA_CHECK(paradise_takes(a, &s, tool ? text : NULL) == tool);
    }
    xa_arena_destroy(a);
}

XA_TEST(an_id_of_48_is_taken_by_both_and_49_by_neither)
{
    same_limit(xa__t, W_ID, 48);
}

XA_TEST(a_name_of_80_is_taken_by_both_and_81_by_neither)
{
    same_limit(xa__t, W_NAME, 80);
}

XA_TEST(an_author_of_120_is_taken_by_both_and_121_by_neither)
{
    same_limit(xa__t, W_AUTHOR, 120);
}

XA_TEST(a_name_part_of_64_is_taken_by_both_and_65_by_neither)
{
    same_limit(xa__t, W_COMPONENT, 64);
}

XA_TEST(a_path_of_160_is_taken_by_both_and_161_by_neither)
{
    same_limit(xa__t, W_PATH, 160);
}

XA_TEST(8_folders_deep_is_taken_by_both_and_9_by_neither)
{
    same_limit(xa__t, W_DEPTH, 8);
}

XA_SUITE(paradise) = {
    XA_SUITE_TEST(paradises_key_is_the_one_in_this_repo),
    XA_SUITE_TEST(the_committed_index_is_signed_and_paradise_reads_it),
    XA_SUITE_TEST(an_id_of_48_is_taken_by_both_and_49_by_neither),
    XA_SUITE_TEST(a_name_of_80_is_taken_by_both_and_81_by_neither),
    XA_SUITE_TEST(an_author_of_120_is_taken_by_both_and_121_by_neither),
    XA_SUITE_TEST(a_name_part_of_64_is_taken_by_both_and_65_by_neither),
    XA_SUITE_TEST(a_path_of_160_is_taken_by_both_and_161_by_neither),
    XA_SUITE_TEST(8_folders_deep_is_taken_by_both_and_9_by_neither),
    XA_SUITE_END,
};
