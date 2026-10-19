#include "lines.h"

#include <xo-app/xa_test.h>

#include <string.h>

static xa_result parse(xa_test* xa__t, const char* text, lines_node** out,
                       char* err, xa_usize err_size)
{
    return lines_parse(xa_scratch_arena(XA_CTX), text, strlen(text), out, err,
                       err_size);
}

XA_TEST(words_blocks_and_comments)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    lines_node* n;
    char err[128];
    const char* text = "paradise_index 2 // the version\n"
                       "\n"
                       "name \"Night \\\"Shift\\\" \\\\ 3\"; version 3\n"
                       "entry id {\n"
                       "    file a/b.png 12 abc\n"
                       "}\n";

    XA_REQUIRE(parse(xa__t, text, &n, err, sizeof(err)) == XA_OK);
    XA_REQUIRE(n != NULL);
    XA_CHECK_EQ_INT(n->argc, 2);
    XA_CHECK_EQ_STR(n->words[0], "paradise_index");
    XA_CHECK_EQ_STR(n->words[1], "2");
    XA_CHECK_EQ_INT(n->line, 1);
    n = n->next;
    XA_REQUIRE(n != NULL);
    XA_CHECK_EQ_INT(n->line, 3);
    XA_CHECK_EQ_STR(n->words[1], "Night \"Shift\" \\ 3");
    XA_CHECK(n->quoted[1]);
    XA_CHECK(!n->quoted[0]);
    n = n->next;
    XA_REQUIRE(n != NULL);
    XA_CHECK_EQ_STR(n->words[0], "version");
    n = n->next;
    XA_REQUIRE(n != NULL);
    XA_CHECK(n->has_block);
    XA_CHECK_EQ_INT(n->line, 4);
    XA_REQUIRE(n->kids != NULL);
    XA_CHECK_EQ_INT(n->kids->argc, 4);
    XA_CHECK_EQ_STR(n->kids->words[1], "a/b.png");
    XA_CHECK_EQ_INT(n->kids->line, 5);
    XA_CHECK(n->kids->next == NULL);
    XA_CHECK(n->next == NULL);
    xa_scratch_end(XA_CTX, m);
}

// A '//' inside a word isn't a comment; only where a word could start.
XA_TEST(slashes_inside_a_word_stay)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    lines_node* n;
    char err[128];

    XA_REQUIRE(parse(xa__t, "url http://x // not this\n", &n, err,
                     sizeof(err)) == XA_OK);
    XA_REQUIRE(n != NULL);
    XA_CHECK_EQ_INT(n->argc, 2);
    XA_CHECK_EQ_STR(n->words[1], "http://x");
    xa_scratch_end(XA_CTX, m);
}

XA_TEST(empty_and_comment_only_texts_have_no_statements)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    lines_node* n = NULL;
    char err[128];

    XA_CHECK(parse(xa__t, "", &n, err, sizeof(err)) == XA_OK);
    XA_CHECK(n == NULL);
    XA_CHECK(parse(xa__t, "\n// nothing\n;;\n", &n, err, sizeof(err)) == XA_OK);
    XA_CHECK(n == NULL);
    xa_scratch_end(XA_CTX, m);
}

// paradise's reader, which the tool builds from ../paradise: a BOM is
// passed over, and what isn't UTF-8 refused.
XA_TEST(a_bom_is_skipped_and_text_is_utf8)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    lines_node* n = NULL;
    char err[128];

    XA_REQUIRE(parse(xa__t, "\xef\xbb\xbfname \"Caf\xc3\xa9\"\n", &n, err,
                     sizeof(err)) == XA_OK);
    XA_REQUIRE(n != NULL);
    XA_CHECK_EQ_STR(n->words[0], "name");
    XA_CHECK_EQ_STR(n->words[1], "Caf\xc3\xa9");
    n = NULL;
    XA_CHECK(parse(xa__t, "a\nname \"\xff\"\n", &n, err, sizeof(err)) ==
             XA_ERROR_FORMAT);
    XA_CHECK(n == NULL);
    XA_CHECK_EQ_STR(err, "line 1: the file isn't UTF-8");
    xa_scratch_end(XA_CTX, m);
}

typedef struct bad_case
{
    const char* text;
    const char* err;
} bad_case;

XA_TEST(malformed_texts_are_refused_with_their_line)
{
    static const bad_case cases[] = {
        { "a \"never closed\n", "line 1: a string with no closing quote" },
        { "a\nb \"x", "line 2: a string with no closing quote" },
        { "a \"x\\n\"\n", "line 1: only \\\" and \\\\ escape in a string" },
        { "a {\nb\n", "line 1: a { with no closing }" },
        { "a\n}\n", "line 2: a } with no {" },
        { "{ x }\n", "line 1: a block with nothing before it" },
        { "a \001b\n", "line 1: a control character" },
        { "a \"x\001y\"\n", "line 1: a control character" },
        { "a b\177\n", "line 1: a control character" },
        { "a 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 "
          "25 26 27 28 29 30 31 32\n",
          "line 1: more than 32 words in a line" },
    };
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    int i;

    for (i = 0; i < (int)XA_COUNTOF(cases); ++i)
    {
        lines_node* n = NULL;
        char err[128];

        XA_CHECK(parse(xa__t, cases[i].text, &n, err, sizeof(err)) ==
                 XA_ERROR_FORMAT);
        XA_CHECK(n == NULL);
        XA_CHECK_EQ_STR(err, cases[i].err);
    }
    xa_scratch_end(XA_CTX, m);
}

XA_TEST(nesting_too_deep_is_refused)
{
    xa_scratch_mark m = xa_scratch_begin(XA_CTX);
    char text[256];
    lines_node* n = NULL;
    char err[128];
    int i;

    text[0] = '\0';
    for (i = 0; i < 40; ++i)
    {
        strcat(text, "a {\n");
    }
    XA_CHECK(parse(xa__t, text, &n, err, sizeof(err)) == XA_ERROR_FORMAT);
    XA_CHECK_EQ_STR(err, "line 32: blocks nested too deep");
    xa_scratch_end(XA_CTX, m);
}

XA_SUITE(lines) = {
    XA_SUITE_TEST(words_blocks_and_comments),
    XA_SUITE_TEST(slashes_inside_a_word_stay),
    XA_SUITE_TEST(empty_and_comment_only_texts_have_no_statements),
    XA_SUITE_TEST(malformed_texts_are_refused_with_their_line),
    XA_SUITE_TEST(nesting_too_deep_is_refused),
    XA_SUITE_TEST(a_bom_is_skipped_and_text_is_utf8),
    XA_SUITE_END,
};
