#ifndef LINES_H
#define LINES_H

#include <xo-app/xa_memory.h>
#include <xo-app/xa_result.h>
#include <xo-app/xa_types.h>

// The skin file's line format, read into a tree: statements of words, each
// a bare word or a "quoted string", ending at a newline or a ';', with an
// optional { block } of statements after the words. '//' starts a comment
// where a word could start. Inside a string only \" and \\ escape.
//
// This is the same grammar as the tree reader inside paradise's
// skin_parse.c, which is static there and tied to the skin parser, so it
// is written again here. When paradise gives that reader a header of its
// own, this file goes and this repo calls that.

typedef struct lines_node
{
    int line;
    // The statement's words, the first its keyword.
    int argc;
    const char** words;
    // Whether each word was a "quoted string".
    const xa_bool* quoted;
    xa_bool has_block;
    // The block's statements.
    struct lines_node* kids;
    struct lines_node* next;
} lines_node;

// Everything goes in the arena. XA_ERROR_FORMAT puts "line N: what" in err
// and leaves *out NULL. An empty text gives XA_OK and NULL. Control
// characters other than tab, carriage return and newline are refused.
xa_result lines_parse(xa_arena* arena, const char* text, xa_usize size,
                      lines_node** out, char* err, xa_usize err_size);

#endif
