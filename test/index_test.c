#ifndef _WIN32
#define _POSIX_C_SOURCE 200112L
#include <unistd.h>
#endif

#include "index.h"
#include "lines.h"

#include <xo-app/xa_file.h>
#include <xo-app/xa_sign.h>
#include <xo-app/xa_string.h>
#include <xo-app/xa_test.h>

#include <string.h>

#define COMMIT "0123456789abcdef0123456789abcdef01234567"
#define SHA_ABC                                                            \
    "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192" \
    "992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"
#define SHA_EMPTY                                                          \
    "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0" \
    "d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"
#define SHA_MILLION_A                                                      \
    "e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0f" \
    "f244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b"

#define SKIN_ENTRY                                                   \
    "paradise_entry 2\nkind skin\nname \"Night Shift\"\nversion 3\n" \
    "author \"someone\"\nparadise 1.2.0\nskin_language 1\n"

typedef struct fx
{
    xa_arena* arena;
    const char* root;
    const char* skins;
} fx;

static void put_in(xa_test* xa__t, xa_arena* a, const char* base,
                   const char* rel, const void* data, xa_usize size)
{
    const char* path = xa_path_join(a, base, rel);

    XA_REQUIRE(xa_dir_create(XA_CTX, xa_path_dir(a, path)) == XA_OK);
    XA_REQUIRE(xa_file_write_all(XA_CTX, path, data, size) == XA_OK);
}

static void put(xa_test* xa__t, const fx* f, const char* rel, const char* text)
{
    put_in(xa__t, f->arena, f->root, rel, text, strlen(text));
}

// A repo with no entries, and paradise-skins with classic and simplex in it.
// The caller destroys f->arena.
static void make_fx(xa_test* xa__t, fx* f)
{
    XA_REQUIRE(xa_arena_create(XA_CTX, 0, &f->arena) == XA_OK);
    f->root = xa_path_join(f->arena, XA_TEMP_DIR, "repo");
    f->skins = xa_path_join(f->arena, XA_TEMP_DIR, "skins");
    XA_REQUIRE(xa_dir_create(XA_CTX, f->root) == XA_OK);
    put_in(xa__t, f->arena, f->skins, "classic/skin.pss", "x", 1);
    put_in(xa__t, f->arena, f->skins, "Simplex/skin.pss", "x", 1);
    put_in(xa__t, f->arena, f->skins, "README.md", "x", 1);
}

// entries/<id> as a skin with a skin.pss of "abc".
static void skin(xa_test* xa__t, const fx* f, const char* id)
{
    char path[128];

    xa_format(path, sizeof(path), "entries/%s/entry.pcat", id);
    put(xa__t, f, path, SKIN_ENTRY);
    xa_format(path, sizeof(path), "entries/%s/skin.pss", id);
    put(xa__t, f, path, "abc");
}

static void build(xa_test* xa__t, const fx* f, index_result* r,
                  xa_i64 max_total)
{
    index_options o;

    memset(&o, 0, sizeof(o));
    o.root = f->root;
    o.skins = f->skins;
    o.commit = COMMIT;
    o.max_total = max_total;
    XA_REQUIRE(index_build(XA_CTX, f->arena, &o, r) == XA_OK);
}

// Whether there's a problem at path (any, for NULL) whose text holds what.
static xa_bool says(const index_result* r, const char* path, const char* what)
{
    const index_problem* p;

    for (p = r->problems; p != NULL; p = p->next)
    {
        if ((path == NULL || (p->path != NULL && strcmp(p->path, path) == 0)) &&
            strstr(p->what, what) != NULL)
        {
            return XA_TRUE;
        }
    }
    return XA_FALSE;
}

XA_TEST(no_entries_is_an_index_with_none)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK_EQ_STR(r.text,
                    "paradise_index 2\nsequence 1\ncommit " COMMIT "\n");
    XA_CHECK_EQ_INT(r.size, strlen(r.text));
    XA_CHECK_EQ_INT(r.entry_count, 0);
    XA_CHECK_EQ_INT(r.file_count, 0);

    // An empty entries folder is the same.
    XA_REQUIRE(xa_dir_create(
                   XA_CTX, xa_path_join(f.arena, f.root, "entries")) == XA_OK);
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK_EQ_INT(r.entry_count, 0);
    xa_arena_destroy(f.arena);
}

// The index of the repo the next test makes, in two parts since a string
// literal can't be more than 509 bytes.
static const char* const expect_head = "paradise_index 2\n"
                                       "sequence 1\n"
                                       "commit " COMMIT "\n"
                                       "\n"
                                       "entry aaa-variant {\n"
                                       "    kind variant\n"
                                       "    name \"Dark \\\"Night\\\" \\\\\"\n"
                                       "    version 2\n"
                                       "    author \"A. Person\"\n"
                                       "    for classic\n"
                                       "    paradise 1.2.0\n"
                                       "    skin_language 1\n"
                                       "    file classic/v.txt 3 " SHA_ABC "\n"
                                       "}\n"
                                       "\n";
static const char* const expect_skin =
    "entry night-shift {\n"
    "    kind skin\n"
    "    name \"Night Shift\"\n"
    "    version 3\n"
    "    author \"someone\"\n"
    "    paradise 1.2.0\n"
    "    skin_language 1\n"
    "    file images/empty.png 0 " SHA_EMPTY "\n"
    "    file skin.pss 3 " SHA_ABC "\n"
    "}\n";

XA_TEST(the_index_lists_entries_and_files_with_their_hashes)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "night-shift");
    put(xa__t, &f, "entries/night-shift/images/empty.png", "");
    put(xa__t, &f, "entries/aaa-variant/entry.pcat",
        "paradise_entry 2\nkind variant\nname \"Dark \\\"Night\\\" \\\\\"\n"
        "version 2\nauthor \"A. Person\"\nfor classic\nparadise 1.2.0\n"
        "skin_language 1\n");
    put(xa__t, &f, "entries/aaa-variant/classic/v.txt", "abc");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK_EQ_STR(r.text,
                    xa_str_format(f.arena, "%s%s", expect_head, expect_skin));
    XA_CHECK_EQ_INT(r.entry_count, 2);
    XA_CHECK_EQ_INT(r.file_count, 3);
    XA_CHECK_EQ_INT(r.total, 6);
    XA_CHECK_EQ_STR(r.commit, COMMIT);

    // What it wrote reads back in the same line format.
    {
        lines_node* n = NULL;
        char err[128];
        int seq = 0;

        XA_REQUIRE(lines_parse(f.arena, r.text, r.size, &n, err, sizeof(err)) ==
                   XA_OK);
        XA_REQUIRE(n != NULL && n->next != NULL && n->next->next != NULL);
        n = n->next->next->next;
        XA_REQUIRE(n != NULL && n->has_block);
        XA_CHECK_EQ_STR(n->words[1], "aaa-variant");
        XA_CHECK_EQ_STR(n->kids->next->words[1], "Dark \"Night\" \\");
        XA_CHECK(index_read_sequence(f.arena, r.text, r.size, &seq, err,
                                     sizeof(err)));
        XA_CHECK_EQ_INT(seq, 1);
    }
    xa_arena_destroy(f.arena);
}

XA_TEST(a_big_file_hashes_to_the_known_value)
{
    fx f;
    index_result r;
    char* big;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "big");
    big = (char*)xa_arena_alloc(f.arena, 1000000);
    memset(big, 'a', 1000000);
    put_in(xa__t, f.arena, f.root, "entries/big/a.bin", big, 1000000);
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "    file a.bin 1000000 " SHA_MILLION_A "\n") !=
             NULL);
    xa_arena_destroy(f.arena);
}

XA_TEST(the_listing_names_each_entry_by_id)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "b-skin");
    put(xa__t, &f, "entries/c-addon/entry.pcat",
        "paradise_entry 2\nkind addon\nname x\nversion 1\nauthor a\n"
        "paradise 1.0.0\nskin_language 1\n");
    put(xa__t, &f, "entries/c-addon/c-addon.pxt", "x");
    put(xa__t, &f, "entries/a-var/entry.pcat",
        "paradise_entry 2\nkind variant; name x; version 1; author a\n"
        "for simplex; paradise 1.0.0; skin_language 1\n");
    put(xa__t, &f, "entries/a-var/simplex/v.txt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.listing != NULL);
    XA_CHECK_EQ_INT(r.entry_count, 3);
    XA_CHECK_EQ_STR(r.listing[0].id, "a-var");
    XA_CHECK_EQ_STR(index_kind_name(r.listing[0].kind), "variant");
    XA_CHECK_EQ_STR(r.listing[0].for_ids, "simplex");
    XA_CHECK_EQ_STR(r.listing[1].id, "b-skin");
    XA_CHECK_EQ_STR(index_kind_name(r.listing[1].kind), "skin");
    XA_CHECK(r.listing[1].for_ids == NULL);
    XA_CHECK_EQ_STR(r.listing[2].id, "c-addon");
    XA_CHECK_EQ_STR(index_kind_name(r.listing[2].kind), "addon");
    XA_CHECK(r.listing[2].for_ids == NULL);

    // None while something is wrong.
    skin(xa__t, &f, "classic");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.listing == NULL);
    xa_arena_destroy(f.arena);
}

XA_TEST(an_addon_with_only_its_pxt_is_indexed)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/playing-from/entry.pcat",
        "paradise_entry 2\nkind addon\nname \"Playing from\"\nversion 1\n"
        "author xo\nparadise 1.0.0\nskin_language 1\n");
    put(xa__t, &f, "entries/playing-from/playing-from.pxt",
        "@addon { name: \"Playing from\"; }\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "entry playing-from {\n    kind addon\n") != NULL);
    XA_CHECK(strstr(r.text, "    name \"Playing from\"\n") != NULL);
    XA_CHECK(strstr(r.text, "    file playing-from.pxt ") != NULL);
    xa_arena_destroy(f.arena);
}

// A banner.png at an entry's top is a file like any other: indexed, hashed.
XA_TEST(a_banner_at_a_skins_or_addons_top_is_indexed)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/pf/entry.pcat",
        "paradise_entry 2\nkind addon\nname \"Pf\"\nversion 1\n"
        "author xo\nparadise 1.0.0\nskin_language 1\n");
    put(xa__t, &f, "entries/pf/pf.pxt", "@addon { name: \"Pf\"; }\n");
    put(xa__t, &f, "entries/pf/banner.png", "");
    skin(xa__t, &f, "night-shift");
    put(xa__t, &f, "entries/night-shift/banner.png", "");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "    file banner.png 0 ") != NULL);
    XA_CHECK(strstr(strstr(r.text, "    file banner.png 0 ") + 1,
                    "    file banner.png 0 ") != NULL);
    xa_arena_destroy(f.arena);
}

// An about.txt at an entry's top and the pictures in its about folder are
// files like any other: indexed, hashed, with their folder in the path.
XA_TEST(an_about_and_its_pictures_are_indexed)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/pf/entry.pcat",
        "paradise_entry 2\nkind addon\nname \"Pf\"\nversion 1\n"
        "author xo\nparadise 1.0.0\nskin_language 1\n");
    put(xa__t, &f, "entries/pf/pf.pxt", "@addon { name: \"Pf\"; }\n");
    put(xa__t, &f, "entries/pf/about.txt", "# Pf\nWords.\nimage: a.png\n");
    put(xa__t, &f, "entries/pf/about/a.png", "");
    skin(xa__t, &f, "night-shift");
    put(xa__t, &f, "entries/night-shift/about.txt", "# Night\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "    file about.txt 25 ") != NULL);
    XA_CHECK(strstr(r.text, "    file about/a.png 0 ") != NULL);
    XA_CHECK(strstr(r.text, "    file about.txt 8 ") != NULL);
    xa_arena_destroy(f.arena);
}

XA_TEST(the_same_repo_gives_the_same_index)
{
    fx f;
    index_result a;
    index_result b;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "one");
    skin(xa__t, &f, "two");
    put(xa__t, &f, "entries/one/x/y/z.txt", "z");
    put(xa__t, &f, "entries/one/b.txt", "b");
    put(xa__t, &f, "entries/one/a.txt", "a");
    build(xa__t, &f, &a, 0);
    build(xa__t, &f, &b, 0);
    XA_REQUIRE(a.text != NULL && b.text != NULL);
    XA_CHECK_EQ_STR(a.text, b.text);
    XA_CHECK(strstr(a.text, "file a.txt") < strstr(a.text, "file b.txt"));
    XA_CHECK(strstr(a.text, "file b.txt") < strstr(a.text, "file skin.pss"));
    XA_CHECK(strstr(a.text, "file skin.pss") <
             strstr(a.text, "file x/y/z.txt"));
    XA_CHECK(strstr(a.text, "entry one") < strstr(a.text, "entry two"));
    xa_arena_destroy(f.arena);
}

XA_TEST(the_sequence_is_one_above_the_previous_index)
{
    fx f;
    index_result r;
    index_options o;

    make_fx(xa__t, &f);
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.sequence, 1);

    put(xa__t, &f, "index.pcat",
        "paradise_index 2\nsequence 41\ncommit " COMMIT "\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.sequence, 42);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "sequence 42\n") != NULL);

    // The index it follows can be anywhere.
    put(xa__t, &f, "other/old.txt", "paradise_index 2\nsequence 7\n");
    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.skins = f.skins;
    o.commit = COMMIT;
    o.previous = xa_path_join(f.arena, f.root, "other/old.txt");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_INT(r.sequence, 8);
    o.previous = xa_path_join(f.arena, f.root, "other/missing.txt");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK(says(&r, NULL, "no previous index"));
    xa_arena_destroy(f.arena);
}

XA_TEST(a_given_sequence_wins_over_the_previous_index)
{
    fx f;
    index_result r;
    index_options o;

    make_fx(xa__t, &f);
    put(xa__t, &f, "index.pcat",
        "paradise_index 2\nsequence 41\ncommit " COMMIT "\n");
    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.skins = f.skins;
    o.commit = COMMIT;
    o.sequence = 41;
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_INT(r.sequence, 41);
    XA_REQUIRE(r.text != NULL);
    // The index it follows isn't even read.
    put(xa__t, &f, "index.pcat", "garbage\n");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK(strstr(r.text, "sequence 41\n") != NULL);
    xa_arena_destroy(f.arena);
}

// A previous index that isn't one of ours is no place to count from: starting
// again at 1 would let an old signed index look newer.
XA_TEST(a_broken_previous_index_is_refused)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "index.pcat", "paradise_index 2\nsequence zero\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, "index.pcat", "no sequence to follow"));
    put(xa__t, &f, "index.pcat", "<<<<<<< HEAD\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK(r.problem_count == 1);
    xa_arena_destroy(f.arena);
}

// The old index.txt's text, paradise_index 1, is refused wherever it's
// given: the first .pcat index has its sequence given.
XA_TEST(a_txt_index_is_refused)
{
    fx f;
    index_result r;
    index_options o;

    make_fx(xa__t, &f);
    put(xa__t, &f, "index.pcat",
        "paradise_index 1\nsequence 9\ncommit " COMMIT "\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, "index.pcat", "the old index.txt's"));

    put(xa__t, &f, "index.txt",
        "paradise_index 1\nsequence 9\ncommit " COMMIT "\n");
    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.skins = f.skins;
    o.commit = COMMIT;
    o.previous = xa_path_join(f.arena, f.root, "index.txt");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, NULL, "the old index.txt's"));

    // Given its sequence, the index.txt beside it isn't read.
    xa_path_delete(XA_CTX, xa_path_join(f.arena, f.root, "index.pcat"));
    o.previous = NULL;
    o.sequence = 10;
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK_EQ_STR(r.text,
                    "paradise_index 2\nsequence 10\ncommit " COMMIT "\n");
    xa_arena_destroy(f.arena);
}

// An entry.txt left in an entry is the old name, and isn't taken as a file
// to install.
XA_TEST(an_entry_txt_left_behind_is_refused)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "night");
    put(xa__t, &f, "entries/night/entry.txt", SKIN_ENTRY);
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(says(&r, "entries/night/entry.txt",
                  "the old name: an entry's is entry.pcat now"));

    // One deeper down is only a file.
    xa_path_delete(XA_CTX,
                   xa_path_join(f.arena, f.root, "entries/night/entry.txt"));
    put(xa__t, &f, "entries/night/notes/entry.txt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    xa_arena_destroy(f.arena);
}

// A variant's files are in a folder for each skin it's for, each with
// some, and nothing outside them.
XA_TEST(a_variant_has_a_folder_for_each_skin_it_varies)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/icons/entry.pcat",
        "paradise_entry 2\nkind variant; name x; version 1; author a\n"
        "for classic simplex; paradise 1.0.0; skin_language 1\n");
    put(xa__t, &f, "entries/icons/classic/icons.txt", "abc");
    put(xa__t, &f, "entries/icons/classic/icons/album.png", "");
    put(xa__t, &f, "entries/icons/simplex/icons.txt", "abc");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "    for classic simplex\n") != NULL);
    XA_CHECK(strstr(r.text, "    file classic/icons/album.png 0 ") != NULL);
    XA_CHECK(strstr(r.text, "    file simplex/icons.txt 3 ") != NULL);
    XA_REQUIRE(r.listing != NULL);
    XA_CHECK_EQ_STR(r.listing[0].for_ids, "classic simplex");

    // A file at the top, and one in a folder for a skin it doesn't name.
    put(xa__t, &f, "entries/icons/loose.txt", "x");
    put(xa__t, &f, "entries/icons/bliss/icons.txt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 2);
    XA_CHECK(says(&r, "entries/icons/loose.txt",
                  "a folder named for the skin they're for, one of: classic "
                  "simplex"));
    XA_CHECK(says(&r, "entries/icons/bliss/icons.txt", "one of: classic"));

    // A skin it names with no folder.
    put(xa__t, &f, "entries/solo/entry.pcat",
        "paradise_entry 2\nkind variant; name x; version 1; author a\n"
        "for classic simplex; paradise 1.0.0; skin_language 1\n");
    put(xa__t, &f, "entries/solo/classic/v.txt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, "entries/solo",
                  "for names simplex, and there's no folder of that name"));
    xa_arena_destroy(f.arena);
}

// An add-on goes on every skin, so it names none: its <id>.pxt at its top,
// and the rest of its files where it likes.
XA_TEST(an_addon_has_its_pxt_at_its_top)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/icons/entry.pcat",
        "paradise_entry 2\nkind addon; name x; version 1; author a\n"
        "paradise 1.0.0; skin_language 1\n");
    put(xa__t, &f, "entries/icons/icons.pxt", "abc");
    put(xa__t, &f, "entries/icons/mark.svg", "");
    put(xa__t, &f, "entries/icons/more/mark.png", "");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "    kind addon\n") != NULL);
    XA_CHECK(strstr(r.text, "    for ") == NULL);
    XA_CHECK(strstr(r.text, "    skin_language 1\n") != NULL);
    XA_CHECK(strstr(r.text, "    file icons.pxt 3 " SHA_ABC "\n") != NULL);
    XA_CHECK(strstr(r.text, "    file more/mark.png 0 ") != NULL);
    XA_REQUIRE(r.listing != NULL);
    XA_CHECK_EQ_STR(index_kind_name(r.listing[0].kind), "addon");
    XA_CHECK(r.listing[0].for_ids == NULL);

    // Without it, or with it in a folder.
    put(xa__t, &f, "entries/half/entry.pcat",
        "paradise_entry 2\nkind addon; name x; version 1; author a\n"
        "paradise 1.0.0; skin_language 1\n");
    put(xa__t, &f, "entries/half/classic/half.pxt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(says(&r, "entries/half", "an add-on has its half.pxt at its top"));

    // Saying which skins.
    put(xa__t, &f, "entries/half/half.pxt", "x");
    put(xa__t, &f, "entries/half/entry.pcat",
        "paradise_entry 2\nkind addon; name x; version 1; author a\n"
        "for classic; paradise 1.0.0; skin_language 1\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK(
        says(&r, "entries/half/entry.pcat", "for doesn't go in an add-on"));

    // Without its skin_language.
    put(xa__t, &f, "entries/half/entry.pcat",
        "paradise_entry 2\nkind addon; name x; version 1; author a\n"
        "paradise 1.0.0\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK(
        says(&r, "entries/half/entry.pcat", "there's no skin_language line"));
    xa_arena_destroy(f.arena);
}

// drafts/ waits there unpublished: an index never reads it, and only a check
// of the drafts does, with what's wrong at its path there.
XA_TEST(drafts_are_left_out_unless_theyre_what_is_checked)
{
    fx f;
    index_result r;
    index_options o;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "night");
    put(xa__t, &f, "drafts/broken/entry.pcat", "paradise_entry 2\nkind song\n");
    put(xa__t, &f, "drafts/broken/x.txt", "x");
    put(xa__t, &f, "drafts/icons/entry.pcat",
        "paradise_entry 2\nkind addon; name x; version 1; author a\n"
        "paradise 1.0.0; skin_language 1\n");
    put(xa__t, &f, "drafts/icons/icons.pxt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK_EQ_INT(r.entry_count, 1);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK(strstr(r.text, "icons") == NULL);

    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.skins = f.skins;
    o.commit = COMMIT;
    o.entries = DRAFTS_DIR;
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(
        says(&r, "drafts/broken/entry.pcat", "kind is skin, variant or addon"));

    put(xa__t, &f, "drafts/broken/entry.pcat", SKIN_ENTRY);
    put(xa__t, &f, "drafts/broken/skin.pss", "abc");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK_EQ_INT(r.entry_count, 2);
    XA_REQUIRE(r.listing != NULL);
    XA_CHECK_EQ_STR(r.listing[1].id, "icons");
    XA_CHECK_EQ_STR(index_kind_name(r.listing[1].kind), "addon");
    xa_arena_destroy(f.arena);
}

XA_TEST(a_shipped_skins_id_is_refused)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "classic");
    skin(xa__t, &f, "ok-one");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(says(&r, "entries/classic", "classic is the id of a skin"));

    // paradise-skins has Simplex with a capital; Windows would not tell them
    // apart.
    skin(xa__t, &f, "simplex");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, "entries/simplex", "simplex is the id of a skin"));

    // Any kind of entry, a variant too.
    put(xa__t, &f, "entries/classic/entry.pcat",
        "paradise_entry 2\nkind variant\nname v\nversion 1\nauthor a\n"
        "for classic\nparadise 1.0.0\nskin_language 1\n");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, "entries/classic", "classic is the id of a skin"));
    xa_arena_destroy(f.arena);
}

XA_TEST(a_font_needs_an_ofl_txt_with_it)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "fonty");
    put(xa__t, &f, "entries/fonty/fonts/Pixel.ttf", "font");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(says(&r, "entries/fonty/fonts/Pixel.ttf", "OFL.txt"));

    // Beside it.
    put(xa__t, &f, "entries/fonty/fonts/OFL.txt", "SIL OPEN FONT LICENSE");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK(r.text != NULL);
    XA_CHECK(strstr(r.text, "    file fonts/OFL.txt 21 ") != NULL);

    // In its own folder only: one above it doesn't do.
    xa_path_delete(
        XA_CTX, xa_path_join(f.arena, f.root, "entries/fonty/fonts/OFL.txt"));
    put(xa__t, &f, "entries/fonty/OFL.txt", "SIL OPEN FONT LICENSE");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(says(&r, "entries/fonty/fonts/Pixel.ttf", "OFL.txt"));

    // Nor one in a folder away from the font.
    xa_path_delete(XA_CTX,
                   xa_path_join(f.arena, f.root, "entries/fonty/OFL.txt"));
    put(xa__t, &f, "entries/fonty/other/OFL.txt", "SIL OPEN FONT LICENSE");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, "entries/fonty/fonts/Pixel.ttf", "OFL.txt"));

    // Empty is none.
    xa_path_delete(
        XA_CTX, xa_path_join(f.arena, f.root, "entries/fonty/other/OFL.txt"));
    put(xa__t, &f, "entries/fonty/fonts/OFL.txt", "");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, "entries/fonty/fonts/Pixel.ttf", "OFL.txt"));
    xa_arena_destroy(f.arena);
}

// paradise's font statement loads any file name, so a font is also what
// starts like one.
XA_TEST(a_font_is_known_by_its_first_bytes_too)
{
    static const char magic[][5] = {
        "\x00\x01\x00\x00", "OTTO", "ttcf", "true", "wOFF", "wOF2"
    };
    fx f;
    index_result r;
    int i;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "fonty");
    for (i = 0; i < (int)XA_COUNTOF(magic); ++i)
    {
        char path[64];
        char bytes[8];

        memcpy(bytes, magic[i], 4);
        memcpy(bytes + 4, "data", 4);
        xa_format(path, sizeof(path), "entries/fonty/f%d/not-a-font.%s", i,
                  i % 2 ? "png" : "dat");
        put_in(xa__t, f.arena, f.root, path, bytes, 8);
    }
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 6);
    XA_CHECK(says(&r, "entries/fonty/f0/not-a-font.dat", "first bytes"));
    XA_CHECK(says(&r, "entries/fonty/f1/not-a-font.png", "OFL.txt"));
    XA_CHECK(says(&r, "entries/fonty/f5/not-a-font.png", "OFL.txt"));

    // Their licence beside each, and they're in.
    for (i = 0; i < (int)XA_COUNTOF(magic); ++i)
    {
        put(xa__t, &f, xa_str_format(f.arena, "entries/fonty/f%d/OFL.txt", i),
            "licence");
    }
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);

    // Files that start some other way, or are shorter than four bytes, are
    // not fonts.
    put(xa__t, &f, "entries/fonty/g/a.bin", "OTTx");
    put(xa__t, &f, "entries/fonty/g/b.bin", "OTT");
    put(xa__t, &f, "entries/fonty/g/c.bin", "");
    put(xa__t, &f, "entries/fonty/g/d.bin", "\x01\x00\x01\x00");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    xa_arena_destroy(f.arena);
}

XA_TEST(every_font_kind_and_case_is_a_font)
{
    static const char* const names[] = { "a.TTF", "a.otf", "a.ttc", "a.woff",
                                         "a.woff2" };
    fx f;
    index_result r;
    int i;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "fonty");
    for (i = 0; i < (int)XA_COUNTOF(names); ++i)
    {
        put(xa__t, &f, xa_str_format(f.arena, "entries/fonty/%s", names[i]),
            "font");
    }
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 5);
    put(xa__t, &f, "entries/fonty/OFL.txt", "licence");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    xa_arena_destroy(f.arena);
}

XA_TEST(an_index_over_the_limit_is_refused)
{
    fx f;
    index_result r;

    XA_CHECK_EQ_INT(INDEX_MAX_TOTAL, 1073741824);
    make_fx(xa__t, &f);
    skin(xa__t, &f, "one");
    skin(xa__t, &f, "two");
    put(xa__t, &f, "entries/two/more.bin", "1234567");
    // 3 + 3 + 7 bytes in the entries' files; entry.pcat isn't one.
    build(xa__t, &f, &r, 13);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK_EQ_INT(r.total, 13);
    build(xa__t, &f, &r, 12);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 1);
    XA_CHECK(says(&r, NULL, "13 bytes, more than the 12"));
    // The default, 1 GiB, takes this.
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    xa_arena_destroy(f.arena);
}

XA_TEST(malformed_entries_are_refused_in_place)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/broken/entry.pcat",
        "paradise_entry 2\nkind skin\nname \"x\nversion 1\n");
    put(xa__t, &f, "entries/broken/skin.pss", "abc");
    put(xa__t, &f, "entries/short/entry.pcat", "paradise_entry 2\nkind skin\n");
    put(xa__t, &f, "entries/short/skin.pss", "abc");
    put(xa__t, &f, "entries/none/skin.pss", "abc");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    // All three are said, not just the first.
    XA_CHECK_EQ_INT(r.problem_count, 3);
    {
        const index_problem* p;

        for (p = r.problems; p != NULL; p = p->next)
        {
            if (strcmp(p->path, "entries/broken/entry.pcat") == 0)
            {
                XA_CHECK_EQ_INT(p->line, 3);
            }
        }
    }
    XA_CHECK(says(&r, "entries/broken/entry.pcat",
                  "a string with no closing quote"));
    XA_CHECK(says(&r, "entries/short/entry.pcat", "there's no name line"));
    XA_CHECK(says(&r, "entries/none/entry.pcat", "no readable entry.pcat"));
    xa_arena_destroy(f.arena);
}

XA_TEST(an_entry_is_a_folder_with_a_plain_id)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "Upper");
    skin(xa__t, &f, "has space");
#ifndef _WIN32
    // Windows can't make a folder of that name; the id test has it.
    skin(xa__t, &f, "nul");
#endif
    put(xa__t, &f, "entries/stray.txt", "x");
    put(xa__t, &f, "entries/.hidden/x", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
#ifdef _WIN32
    XA_CHECK_EQ_INT(r.problem_count, 3);
#else
    XA_CHECK_EQ_INT(r.problem_count, 4);
#endif
#ifndef _WIN32
    XA_CHECK(says(&r, "entries/nul", "Windows keeps for itself"));
#endif
    XA_CHECK(says(&r, "entries/Upper", "lowercase letters"));
    XA_CHECK(says(&r, "entries/has space", "lowercase letters"));
    XA_CHECK(says(&r, "entries/stray.txt", "entries are folders"));
    xa_arena_destroy(f.arena);
}

XA_TEST(file_names_that_wont_install_everywhere_are_refused)
{
    static const char* const bad[] = {
        "sp ace.png",     ".hidden",         "trailing.",       "con.txt",
        "LPT1",           "back\\slash.png", "caf\xc3\xa9.png", "quote\".png",
        "semi;colon.png", "brace{.png"
    };
    fx f;
    index_result r;
    int i;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "names");
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    put(xa__t, &f, "entries/names/ok-1_2.PNG", "x");
    for (i = 0; i < (int)XA_COUNTOF(bad); ++i)
    {
#ifdef _WIN32
        // Windows can't make some of these in the first place.
        if (strchr(bad[i], '"') != NULL || strchr(bad[i], '\\') != NULL ||
            strcmp(bad[i], "con.txt") == 0 || strcmp(bad[i], "LPT1") == 0 ||
            strcmp(bad[i], "trailing.") == 0)
        {
            continue;
        }
#endif
        put(xa__t, &f, xa_str_format(f.arena, "entries/names/dir/%s", bad[i]),
            "x");
        build(xa__t, &f, &r, 0);
        XA_CHECK(r.text == NULL);
        XA_CHECK_EQ_INT(r.problem_count, 1);
        XA_CHECK(says(&r,
                      xa_str_format(f.arena, "entries/names/dir/%s", bad[i]),
                      "file "));
        XA_REQUIRE(xa_path_delete(
                       XA_CTX, xa_path_join(f.arena, f.root,
                                            xa_str_format(
                                                f.arena, "entries/names/dir/%s",
                                                bad[i]))) == XA_OK);
    }
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_CHECK(strstr(r.text, "file ok-1_2.PNG 1 ") != NULL);
    xa_arena_destroy(f.arena);
}

XA_TEST(paths_that_are_too_long_or_too_deep_are_refused)
{
    char name[100];
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "long");
    memset(name, 'a', 65);
    name[65] = '\0';
    put(xa__t, &f, xa_str_format(f.arena, "entries/long/%s", name), "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, NULL, "longer than 64 bytes"));
    xa_path_delete(
        XA_CTX, xa_path_join(f.arena, f.root,
                             xa_str_format(f.arena, "entries/long/%s", name)));

    put(xa__t, &f, "entries/long/a/b/c/d/e/f/g/h/i/x.txt", "x");
    build(xa__t, &f, &r, 0);
    XA_CHECK(says(&r, NULL, "nest more than 8 deep"));
    xa_arena_destroy(f.arena);
}

XA_TEST(a_skin_has_a_skin_pss_and_an_entry_has_files)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    put(xa__t, &f, "entries/noskin/entry.pcat", SKIN_ENTRY);
    put(xa__t, &f, "entries/noskin/readme.txt", "x");
    put(xa__t, &f, "entries/nofiles/entry.pcat", SKIN_ENTRY);
    build(xa__t, &f, &r, 0);
    XA_CHECK_EQ_INT(r.problem_count, 2);
    XA_CHECK(says(&r, "entries/noskin", "a skin has a skin.pss"));
    XA_CHECK(says(&r, "entries/nofiles", "no files besides entry.pcat"));
    xa_arena_destroy(f.arena);
}

XA_TEST(the_commit_comes_from_the_repos_git_folder)
{
    fx f;
    index_result r;
    index_options o;
    static const char* const other = "fedcba9876543210fedcba9876543210fedcba98";

    make_fx(xa__t, &f);
    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.skins = f.skins;

    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, NULL, "can't tell what commit"));

    // A branch, as a loose ref.
    put(xa__t, &f, ".git/HEAD", "ref: refs/heads/main\n");
    put(xa__t, &f, ".git/refs/heads/main", COMMIT "\n");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_REQUIRE(r.text != NULL);
    XA_CHECK_EQ_STR(r.commit, COMMIT);
    XA_CHECK(strstr(r.text, "commit " COMMIT "\n") != NULL);

    // Packed, with others around it.
    xa_path_delete(XA_CTX,
                   xa_path_join(f.arena, f.root, ".git/refs/heads/main"));
    put(xa__t, &f, ".git/packed-refs",
        "# pack-refs with: peeled fully-peeled sorted\n"
        "1111111111111111111111111111111111111111 refs/heads/mainline\n"
        "2222222222222222222222222222222222222222 refs/heads/dev\n" COMMIT
        " refs/heads/main\n"
        "^3333333333333333333333333333333333333333\n");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_STR(r.commit, COMMIT);

    // Detached.
    put(xa__t, &f, ".git/HEAD", "fedcba9876543210fedcba9876543210fedcba98\r\n");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_STR(r.commit, other);

    // Said outright, it wins.
    o.commit = COMMIT;
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK_EQ_STR(r.commit, COMMIT);
    xa_arena_destroy(f.arena);
}

XA_TEST(a_commit_is_hex_and_the_right_length)
{
    static const char* const bad[] = {
        "",
        "abc",
        "0123456789ABCDEF0123456789ABCDEF01234567",
        "0123456789abcdef0123456789abcdef0123456",
        "0123456789abcdef0123456789abcdef012345678",
        "0123456789abcdef0123456789abcdef0123456g",
        "main"
    };
    fx f;
    index_options o;
    int i;

    make_fx(xa__t, &f);
    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.skins = f.skins;
    for (i = 0; i < (int)XA_COUNTOF(bad); ++i)
    {
        index_result r;

        o.commit = bad[i];
        XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
        XA_CHECK(r.text == NULL);
        XA_CHECK(says(&r, NULL, "40 or 64 lowercase hex"));
    }
    {
        index_result r;

        o.commit = "0123456789abcdef0123456789abcdef"
                   "0123456789abcdef0123456789abcdef";
        XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
        XA_CHECK(r.text != NULL);
    }
    xa_arena_destroy(f.arena);
}

XA_TEST(without_paradise_skins_nothing_is_checked)
{
    fx f;
    index_options o;
    index_result r;

    make_fx(xa__t, &f);
    memset(&o, 0, sizeof(o));
    o.root = f.root;
    o.commit = COMMIT;
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, NULL, "paradise-skins"));
    o.skins = xa_path_join(f.arena, f.root, "nowhere");
    XA_REQUIRE(index_build(XA_CTX, f.arena, &o, &r) == XA_OK);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, NULL, "can't read paradise-skins"));
    xa_arena_destroy(f.arena);
}

XA_TEST(a_file_that_is_there_but_unreadable_text_is_still_hashed)
{
    // Bytes that aren't text: NULs, a lone CR, a UTF-8 BOM. Nothing is
    // changed on the way to the hash.
    static const char bytes[] = "\xef\xbb\xbf\r\n\0\r\xff";
    fx f;
    index_result r;
    xa_u8 want[64];
    char hexed[129];
    int i;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "bytes");
    put_in(xa__t, f.arena, f.root, "entries/bytes/b.dat", bytes, 8);
    build(xa__t, &f, &r, 0);
    XA_REQUIRE(r.text != NULL);
    xa_sha512(bytes, 8, want);
    for (i = 0; i < 64; ++i)
    {
        xa_format(hexed + i * 2, 3, "%02x", want[i]);
    }
    XA_CHECK(strstr(r.text, xa_str_format(f.arena, "    file b.dat 8 %s\n",
                                          hexed)) != NULL);
    xa_arena_destroy(f.arena);
}

#ifndef _WIN32
XA_TEST(links_and_names_differing_only_in_case_are_refused)
{
    fx f;
    index_result r;

    make_fx(xa__t, &f);
    skin(xa__t, &f, "tricky");
    put(xa__t, &f, "entries/tricky/Case.png", "x");
    put(xa__t, &f, "entries/tricky/case.png", "y");
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, NULL, "differ only in case"));
    xa_path_delete(XA_CTX,
                   xa_path_join(f.arena, f.root, "entries/tricky/case.png"));

    XA_REQUIRE(
        symlink("/etc/hostname",
                xa_path_join(f.arena, f.root, "entries/tricky/link.txt")) == 0);
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK(says(&r, "entries/tricky/link.txt", "is a link"));
    xa_arena_destroy(f.arena);
}
#endif

XA_TEST(problems_past_the_limit_are_counted_not_listed)
{
    char path[64];
    fx f;
    index_result r;
    int i;
    int listed = 0;
    const index_problem* p;

    make_fx(xa__t, &f);
    for (i = 0; i < 300; ++i)
    {
        xa_format(path, sizeof(path), "entries/e%03d/x", i);
        put(xa__t, &f, path, "x");
    }
    build(xa__t, &f, &r, 0);
    XA_CHECK(r.text == NULL);
    XA_CHECK_EQ_INT(r.problem_count, 300);
    for (p = r.problems; p != NULL; p = p->next)
    {
        listed += 1;
    }
    XA_CHECK_EQ_INT(listed, 200);
    xa_arena_destroy(f.arena);
}

// The Material phone skin as it's committed, indexed with the rest of the
// repo: a skin with its fonts, each cut static, the OFL beside them and the
// licence of its icons. What a client downloads is these files and no others.
XA_TEST(the_material_phone_skin_is_indexed_with_its_fonts_and_licences)
{
    static const char* const files[] = {
        "file fonts/OFL.txt ",
        "file fonts/roboto-flex-black.ttf ",
        "file fonts/roboto-flex-bold.ttf ",
        "file fonts/roboto-flex-regular.ttf ",
        "file icons/LICENSE-lucide.txt ",
        "file skin.pss ",
    };
    xa_arena* a;
    index_options o;
    index_result r;
    const char* at;
    int i;

    if (!xa_path_exists(XA_CTX, "entries/material-phone/skin.pss"))
    {
        return;
    }
    XA_REQUIRE(xa_arena_create(XA_CTX, 0, &a) == XA_OK);
    memset(&o, 0, sizeof(o));
    o.root = ".";
    o.skins = "../paradise-skins";
    o.commit = COMMIT;
    o.sequence = 1;
    XA_REQUIRE(index_build(XA_CTX, a, &o, &r) == XA_OK);
    XA_CHECK_EQ_INT(r.problem_count, 0);
    XA_REQUIRE(r.text != NULL);
    at = strstr(r.text, "entry material-phone {");
    XA_REQUIRE(at != NULL);
    XA_CHECK(strstr(at, "kind skin") != NULL);
    XA_CHECK(strstr(at, "name \"Material phone\"") != NULL);
    for (i = 0; i < (int)XA_COUNTOF(files); ++i)
    {
        const char* line = strstr(at, files[i]);

        // Within this entry: before its closing brace.
        XA_CHECK(line != NULL && line < strstr(at, "\n}\n"));
    }
    // No variants: nothing in the entry names a folder for one.
    XA_CHECK(strstr(at, "file variants/") == NULL ||
             strstr(at, "file variants/") > strstr(at, "\n}\n"));
    xa_arena_destroy(a);
}

XA_SUITE(index) = {
    XA_SUITE_TEST(
        the_material_phone_skin_is_indexed_with_its_fonts_and_licences),
    XA_SUITE_TEST(no_entries_is_an_index_with_none),
    XA_SUITE_TEST(the_index_lists_entries_and_files_with_their_hashes),
    XA_SUITE_TEST(a_big_file_hashes_to_the_known_value),
    XA_SUITE_TEST(the_listing_names_each_entry_by_id),
    XA_SUITE_TEST(an_addon_with_only_its_pxt_is_indexed),
    XA_SUITE_TEST(a_banner_at_a_skins_or_addons_top_is_indexed),
    XA_SUITE_TEST(an_about_and_its_pictures_are_indexed),
    XA_SUITE_TEST(the_same_repo_gives_the_same_index),
    XA_SUITE_TEST(the_sequence_is_one_above_the_previous_index),
    XA_SUITE_TEST(a_given_sequence_wins_over_the_previous_index),
    XA_SUITE_TEST(a_broken_previous_index_is_refused),
    XA_SUITE_TEST(a_txt_index_is_refused),
    XA_SUITE_TEST(an_entry_txt_left_behind_is_refused),
    XA_SUITE_TEST(a_variant_has_a_folder_for_each_skin_it_varies),
    XA_SUITE_TEST(an_addon_has_its_pxt_at_its_top),
    XA_SUITE_TEST(drafts_are_left_out_unless_theyre_what_is_checked),
    XA_SUITE_TEST(a_shipped_skins_id_is_refused),
    XA_SUITE_TEST(a_font_needs_an_ofl_txt_with_it),
    XA_SUITE_TEST(a_font_is_known_by_its_first_bytes_too),
    XA_SUITE_TEST(every_font_kind_and_case_is_a_font),
    XA_SUITE_TEST(an_index_over_the_limit_is_refused),
    XA_SUITE_TEST(malformed_entries_are_refused_in_place),
    XA_SUITE_TEST(an_entry_is_a_folder_with_a_plain_id),
    XA_SUITE_TEST(file_names_that_wont_install_everywhere_are_refused),
    XA_SUITE_TEST(paths_that_are_too_long_or_too_deep_are_refused),
    XA_SUITE_TEST(a_skin_has_a_skin_pss_and_an_entry_has_files),
    XA_SUITE_TEST(the_commit_comes_from_the_repos_git_folder),
    XA_SUITE_TEST(a_commit_is_hex_and_the_right_length),
    XA_SUITE_TEST(without_paradise_skins_nothing_is_checked),
    XA_SUITE_TEST(a_file_that_is_there_but_unreadable_text_is_still_hashed),
#ifndef _WIN32
    XA_SUITE_TEST(links_and_names_differing_only_in_case_are_refused),
#endif
    XA_SUITE_TEST(problems_past_the_limit_are_counted_not_listed),
    XA_SUITE_END,
};
