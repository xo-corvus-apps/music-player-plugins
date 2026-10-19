#include "index.h"

#include <xo-app/xa_string.h>
#include <xo-app/xa_test.h>

#include <string.h>

#define HEAD "paradise_entry 2\n"

static const char* const skin_text = HEAD "kind skin\n"
                                          "name \"Night Shift\"\n"
                                          "version 3\n"
                                          "author \"someone\"\n"
                                          "paradise 1.2.0\n"
                                          "skin_language 1\n";

static xa_bool parse(xa_test* xa__t, const char* text, index_entry* e,
                     int* line, char* err, xa_usize err_size)
{
    return index_parse_entry(xa_scratch_arena(XA_CTX), text, strlen(text), e,
                             line, err, err_size);
}

XA_TEST(a_skin_reads_every_field)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    index_entry e;
    int line;
    char err[128];

    XA_REQUIRE(parse(xa__t, skin_text, &e, &line, err, sizeof(err)));
    XA_CHECK(e.kind == ENTRY_SKIN);
    XA_CHECK_EQ_STR(e.name, "Night Shift");
    XA_CHECK_EQ_INT(e.version, 3);
    XA_CHECK_EQ_STR(e.author, "someone");
    XA_CHECK(e.for_ids == NULL);
    XA_CHECK_EQ_STR(e.paradise, "1.2.0");
    XA_CHECK_EQ_INT(e.skin_language, 1);
    xa_scratch_end(XA_CTX, m);
}

XA_TEST(comments_order_and_semicolons_are_free)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    index_entry e;
    int line;
    char err[128];
    const char* text = HEAD "// who and what\n"
                            "author Someone; name \"Café\"  // utf-8\n"
                            "kind variant\n"
                            "for classic\n"
                            "version 12\n"
                            "skin_language 2\n"
                            "paradise 10.99.99\n";

    XA_REQUIRE(parse(xa__t, text, &e, &line, err, sizeof(err)));
    XA_CHECK(e.kind == ENTRY_VARIANT);
    XA_CHECK_EQ_STR(e.name, "Café");
    XA_CHECK_EQ_STR(e.author, "Someone");
    XA_CHECK_EQ_STR(e.for_ids, "classic");
    XA_CHECK_EQ_INT(e.version, 12);
    XA_CHECK_EQ_INT(e.skin_language, 2);
    xa_scratch_end(XA_CTX, m);
}

// A pack can vary several skins: for names each.
XA_TEST(a_variant_can_be_for_several_skins)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    index_entry e;
    int line;
    char err[128];

    XA_REQUIRE(parse(xa__t,
                     HEAD "kind variant\nname x\nversion 1\nauthor y\n"
                          "for classic classic-mono simplex\n"
                          "paradise 1.0.0\nskin_language 1\n",
                     &e, &line, err, sizeof(err)));
    XA_CHECK_EQ_STR(e.for_ids, "classic classic-mono simplex");
    xa_scratch_end(XA_CTX, m);
}

// An add-on is in the skin language, so it says which, and it goes on every
// skin, so it names none.
XA_TEST(an_addon_has_a_skin_language_and_no_skins)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    index_entry e;
    int line;
    char err[128];

    XA_CHECK(parse(xa__t,
                   HEAD "kind addon\nname x\nversion 1\nauthor y\n"
                        "paradise 1.0.0\nskin_language 1\n",
                   &e, &line, err, sizeof(err)));
    XA_CHECK(e.kind == ENTRY_ADDON);
    XA_CHECK(e.for_ids == NULL);
    XA_CHECK_EQ_INT(e.skin_language, 1);
    XA_CHECK(!parse(xa__t,
                    HEAD "kind addon\nname x\nversion 1\nauthor y\n"
                         "paradise 1.0.0\n",
                    &e, &line, err, sizeof(err)));
    XA_CHECK_EQ_STR(err, "there's no skin_language line");
    XA_CHECK(!parse(xa__t,
                    HEAD "kind addon\nname x\nversion 1\nauthor y\n"
                         "for paradise paradise-phone\nparadise 1.0.0\n"
                         "skin_language 1\n",
                    &e, &line, err, sizeof(err)));
    XA_CHECK_EQ_STR(err, "for doesn't go in an add-on");
    xa_scratch_end(XA_CTX, m);
}

typedef struct bad_case
{
    const char* text;
    int line;
    const char* err;
} bad_case;

XA_TEST(malformed_entries_say_what_and_where)
{
    static const bad_case cases[] = {
        { "", 0, "the first line should be paradise_entry 2" },
        { "kind skin\n", 1, "the first line should be paradise_entry 2" },
        { "paradise_entry 1\n", 1,
          "paradise_entry 1 is the old entry.txt's; this is paradise_entry 2" },
        { "paradise_entry 3\n", 1, "paradise_entry 3 isn't a version I know" },
        { HEAD "colour red\n", 2, "unknown line: colour" },
        { HEAD "kind skin\nkind skin\n", 3, "kind is there twice" },
        { HEAD "kind song\n", 2, "kind is skin, variant or addon" },
        { HEAD "name Night Shift\n", 2, "name wants one value and no block" },
        { HEAD "name\n", 2, "name wants one value and no block" },
        { HEAD "name x {\n}\n", 2, "name wants one value and no block" },
        { HEAD "name \"\"\n", 2, "name is empty" },
        { HEAD "name \" x\"\n", 2, "name has a space at either end" },
        { HEAD "author \"x\ty\"\n", 2, "author has a control character" },
        { HEAD "author \"\xff\"\n", 1, "the file isn't UTF-8" },
        { HEAD "author \"x\001\"\n", 2, "a control character" },
        { HEAD "version 0\n", 2, "version is a whole number from 1: 0" },
        { HEAD "version 03\n", 2, "version is a whole number from 1: 03" },
        { HEAD "version 1.5\n", 2, "version is a whole number from 1: 1.5" },
        { HEAD "version -1\n", 2, "version is a whole number from 1: -1" },
        { HEAD "version 99999999999\n", 2,
          "version is a whole number from 1: 99999999999" },
        { HEAD "for Classic\n", 2, "for wants skins' ids: Classic" },
        { HEAD "for ../x\n", 2, "for wants skins' ids: ../x" },
        { HEAD "for classic Bliss\n", 2, "for wants skins' ids: Bliss" },
        { HEAD "for classic simplex classic\n", 2, "for names classic twice" },
        { HEAD "for\n", 2, "for wants one value and no block" },
        { HEAD "paradise 1.2\n", 2,
          "paradise is major.minor.patch, minor and patch under 100: 1.2" },
        { HEAD "paradise 1.100.0\n", 2,
          "paradise is major.minor.patch, minor and patch under 100: 1.100.0" },
        { HEAD "paradise 1.2.0.1\n", 2,
          "paradise is major.minor.patch, minor and patch under 100: 1.2.0.1" },
        { HEAD "skin_language 0\n", 2,
          "skin_language is a whole number from 1: 0" },
        { HEAD "name \"never closed\n", 2, "a string with no closing quote" },
        { HEAD "kind skin\nname x\nversion 1\nauthor y\nparadise 1.0.0\n", 0,
          "there's no skin_language line" },
        { HEAD "kind skin\nname x\nversion 1\nparadise 1.0.0\n"
               "skin_language 1\n",
          0, "there's no author line" },
        { HEAD "kind variant\nname x\nversion 1\nauthor y\nparadise 1.0.0\n"
               "skin_language 1\n",
          0, "there's no for line" },
        { HEAD "kind skin\nname x\nversion 1\nauthor y\nfor classic\n"
               "paradise 1.0.0\nskin_language 1\n",
          0, "for doesn't go in a skin" },
        { HEAD "name x\nversion 1\nauthor y\nparadise 1.0.0\nskin_language 1\n",
          0, "there's no kind line" },
    };
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    int i;

    for (i = 0; i < (int)XA_COUNTOF(cases); ++i)
    {
        index_entry e;
        int line = -1;
        char err[256];

        XA_CHECK(!parse(xa__t, cases[i].text, &e, &line, err, sizeof(err)));
        XA_CHECK_EQ_STR(err, cases[i].err);
        XA_CHECK_EQ_INT(line, cases[i].line);
    }
    xa_scratch_end(XA_CTX, m);
}

XA_TEST(names_and_credits_have_limits)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    index_entry e;
    int line;
    char err[128];
    char text[512];

    xa_format(text, sizeof(text), HEAD "name \"%0*d\"\n", 81, 0);
    XA_CHECK(!parse(xa__t, text, &e, &line, err, sizeof(err)));
    XA_CHECK_EQ_STR(err, "name is too long");
    xa_format(text, sizeof(text), HEAD "name \"%0*d\"\n", 80, 0);
    XA_CHECK(!parse(xa__t, text, &e, &line, err, sizeof(err)));
    XA_CHECK_EQ_STR(err, "there's no kind line");
    xa_format(text, sizeof(text), HEAD "author \"%0*d\"\n", 121, 0);
    XA_CHECK(!parse(xa__t, text, &e, &line, err, sizeof(err)));
    XA_CHECK_EQ_STR(err, "author is too long");
    xa_scratch_end(XA_CTX, m);
}

XA_TEST(ids_are_lowercase_and_plain)
{
    XA_CHECK(index_valid_id("night-shift"));
    XA_CHECK(index_valid_id("a"));
    XA_CHECK(index_valid_id("3d_glass"));
    XA_CHECK(!index_valid_id(""));
    XA_CHECK(!index_valid_id("Night"));
    XA_CHECK(!index_valid_id("-x"));
    XA_CHECK(!index_valid_id("_x"));
    XA_CHECK(!index_valid_id("a b"));
    XA_CHECK(!index_valid_id("con"));
    XA_CHECK(!index_valid_id("nul"));
    XA_CHECK(!index_valid_id("aux"));
    XA_CHECK(!index_valid_id("prn"));
    XA_CHECK(!index_valid_id("com1"));
    XA_CHECK(!index_valid_id("lpt9"));
    XA_CHECK(index_valid_id("com0"));
    XA_CHECK(index_valid_id("com10"));
    XA_CHECK(index_valid_id("console"));
    XA_CHECK(index_valid_id("con-x"));
    XA_CHECK(!index_valid_id("a.b"));
    XA_CHECK(!index_valid_id("a/b"));
    XA_CHECK(!index_valid_id("caf\xc3\xa9"));
    XA_CHECK(
        index_valid_id("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    XA_CHECK(
        !index_valid_id("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
}

typedef struct seq_case
{
    const char* text;
    int ok;
    int seq;
    const char* err;
} seq_case;

// The old index.txt's text, paradise_index 1, isn't one to follow.
XA_TEST(a_previous_index_gives_its_sequence)
{
    static const seq_case cases[] = {
        { "paradise_index 2\nsequence 41\ncommit abc\n", 1, 41, "" },
        { "paradise_index 2 // v\nsequence 1\n", 1, 1, "" },
        { "", 0, 0, "the first line should be paradise_index 2" },
        { "paradise_index 1\nsequence 9\ncommit abc\n", 0, 0,
          "paradise_index 1 is the old index.txt's; this is paradise_index 2" },
        { "paradise_index 3\nsequence 3\n", 0, 0,
          "paradise_index 3 is a version I don't know" },
        { "paradise_index 2\ncommit abc\n", 0, 0,
          "the second line should be sequence and a whole number from 1" },
        { "paradise_index 2\nsequence 0\n", 0, 0,
          "the second line should be sequence and a whole number from 1" },
        { "paradise_index 2\nsequence 1000000000\n", 0, 0,
          "the second line should be sequence and a whole number from 1" },
        { "paradise_index 2\nsequence 2\nentry x {\n", 0, 0,
          "line 3: a { with no closing }" },
        { "garbage \"\n", 0, 0, "line 1: a string with no closing quote" },
    };
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    int i;

    for (i = 0; i < (int)XA_COUNTOF(cases); ++i)
    {
        int seq = -1;
        char err[128];
        xa_bool ok =
            index_read_sequence(xa_scratch_arena(XA_CTX), cases[i].text,
                                strlen(cases[i].text), &seq, err, sizeof(err));

        XA_CHECK_EQ_INT(ok, cases[i].ok);
        XA_CHECK_EQ_INT(seq, cases[i].seq);
        if (!ok)
        {
            XA_CHECK_EQ_STR(err, cases[i].err);
        }
    }
    xa_scratch_end(XA_CTX, m);
}

XA_SUITE(entry) = {
    XA_SUITE_TEST(a_skin_reads_every_field),
    XA_SUITE_TEST(comments_order_and_semicolons_are_free),
    XA_SUITE_TEST(a_variant_can_be_for_several_skins),
    XA_SUITE_TEST(an_addon_has_a_skin_language_and_no_skins),
    XA_SUITE_TEST(malformed_entries_say_what_and_where),
    XA_SUITE_TEST(names_and_credits_have_limits),
    XA_SUITE_TEST(ids_are_lowercase_and_plain),
    XA_SUITE_TEST(a_previous_index_gives_its_sequence),
    XA_SUITE_END,
};
