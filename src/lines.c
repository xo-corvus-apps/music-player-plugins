#include "lines.h"

#include <xo-app/xa_string.h>

#include <setjmp.h>
#include <string.h>

#define MAX_DEPTH 32
#define MAX_WORDS 32

typedef struct parser
{
    xa_arena* arena;
    const char* text;
    xa_usize size;
    xa_usize pos;
    int line;
    int depth;
    char* err;
    xa_usize err_size;
    jmp_buf fail;
} parser;

static void fail(parser* p, int line, const char* what)
{
    xa_format(p->err, p->err_size, "line %d: %s", line, what);
    longjmp(p->fail, 1);
}

static int peek(const parser* p)
{
    return p->pos < p->size ? (unsigned char)p->text[p->pos] : -1;
}

static void skip_space(parser* p)
{
    for (;;)
    {
        int c = peek(p);

        if (c == ' ' || c == '\t' || c == '\r')
        {
            p->pos += 1;
        }
        else if (c == '/' && p->pos + 1 < p->size && p->text[p->pos + 1] == '/')
        {
            while (peek(p) != -1 && peek(p) != '\n')
            {
                p->pos += 1;
            }
        }
        else
        {
            return;
        }
    }
}

static xa_bool word_char(int c)
{
    return c > ' ' && c != 0x7f && c != '{' && c != '}' && c != ';' && c != '"';
}

// A byte that has no place in a text file, apart from the white space.
static xa_bool control_char(int c)
{
    return (c >= 0 && c < ' ' && c != '\t' && c != '\r' && c != '\n') ||
           c == 0x7f;
}

static char* read_string(parser* p)
{
    xa_usize start;
    char* out;
    xa_usize n = 0;

    p->pos += 1;
    start = p->pos;
    out = (char*)xa_arena_alloc(p->arena, p->size - start + 1);
    for (;;)
    {
        int c = peek(p);

        if (c == -1 || c == '\n')
        {
            fail(p, p->line, "a string with no closing quote");
        }
        if (control_char(c))
        {
            fail(p, p->line, "a control character");
        }
        p->pos += 1;
        if (c == '"')
        {
            break;
        }
        if (c == '\\')
        {
            c = peek(p);
            if (c != '"' && c != '\\')
            {
                fail(p, p->line, "only \\\" and \\\\ escape in a string");
            }
            p->pos += 1;
        }
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return out;
}

static lines_node* parse_block(parser* p, xa_bool top);

static lines_node* parse_statement(parser* p)
{
    const char* words[MAX_WORDS];
    xa_bool quoted[MAX_WORDS];
    lines_node* n =
        (lines_node*)xa_arena_alloc_zero(p->arena, sizeof(lines_node));

    n->line = p->line;
    for (;;)
    {
        int c;

        skip_space(p);
        c = peek(p);
        if (c == -1 || c == '\n' || c == ';' || c == '}')
        {
            break;
        }
        if (c == '{')
        {
            p->pos += 1;
            n->has_block = XA_TRUE;
            n->kids = parse_block(p, XA_FALSE);
            break;
        }
        if (n->argc == MAX_WORDS)
        {
            fail(p, p->line, "more than 32 words in a line");
        }
        if (c == '"')
        {
            words[n->argc] = read_string(p);
            quoted[n->argc] = XA_TRUE;
        }
        else
        {
            xa_usize start = p->pos;
            char* w;

            if (control_char(c))
            {
                fail(p, p->line, "a control character");
            }
            while (word_char(peek(p)))
            {
                p->pos += 1;
            }
            w = (char*)xa_arena_alloc(p->arena, p->pos - start + 1);
            memcpy(w, p->text + start, p->pos - start);
            w[p->pos - start] = '\0';
            words[n->argc] = w;
            quoted[n->argc] = XA_FALSE;
        }
        n->argc += 1;
    }
    n->words = (const char**)xa_arena_alloc(p->arena, (xa_usize)(n->argc + 1) *
                                                          sizeof(char*));
    n->quoted = (xa_bool*)xa_arena_alloc(p->arena, (xa_usize)(n->argc + 1) *
                                                       sizeof(xa_bool));
    memcpy((void*)n->words, words, (xa_usize)n->argc * sizeof(char*));
    memcpy((void*)n->quoted, quoted, (xa_usize)n->argc * sizeof(xa_bool));
    return n;
}

static lines_node* parse_block(parser* p, xa_bool top)
{
    lines_node* first = NULL;
    lines_node* last = NULL;
    int open_line = p->line;

    if (++p->depth > MAX_DEPTH)
    {
        fail(p, p->line, "blocks nested too deep");
    }
    for (;;)
    {
        int c;
        lines_node* n;

        skip_space(p);
        c = peek(p);
        if (c == -1)
        {
            if (!top)
            {
                fail(p, open_line, "a { with no closing }");
            }
            p->depth -= 1;
            return first;
        }
        if (c == '\n')
        {
            p->line += 1;
            p->pos += 1;
            continue;
        }
        if (c == ';')
        {
            p->pos += 1;
            continue;
        }
        if (c == '}')
        {
            if (top)
            {
                fail(p, p->line, "a } with no {");
            }
            p->pos += 1;
            p->depth -= 1;
            return first;
        }
        n = parse_statement(p);
        if (n->argc == 0)
        {
            fail(p, n->line, "a block with nothing before it");
        }
        if (last != NULL)
        {
            last->next = n;
        }
        else
        {
            first = n;
        }
        last = n;
    }
}

xa_result lines_parse(xa_arena* arena, const char* text, xa_usize size,
                      lines_node** out, char* err, xa_usize err_size)
{
    parser p;

    *out = NULL;
    err[0] = '\0';
    memset(&p, 0, sizeof(p));
    p.arena = arena;
    p.text = text;
    p.size = size;
    p.line = 1;
    p.err = err;
    p.err_size = err_size;
    if (setjmp(p.fail) != 0)
    {
        *out = NULL;
        return XA_ERROR_FORMAT;
    }
    *out = parse_block(&p, XA_TRUE);
    return XA_OK;
}
