#include "index.h"

#include "lines.h"

#include <xo-app/xa_assert.h>
#include <xo-app/xa_file.h>
#include <xo-app/xa_sign.h>
#include <xo-app/xa_string.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INDEX_VERSION 2
#define ENTRY_VERSION 2
// Paradise's catalog.c keeps the same limits to read what this writes; the
// paradise tests run each at its edge through both.
#define MAX_ID 48
#define MAX_COMPONENT 64
#define MAX_PATH 160
#define MAX_DEPTH 8
#define MAX_NAME 80
#define MAX_AUTHOR 120
// Past this many, the rest are only counted.
#define MAX_PROBLEMS 200

// ---------------------------------------------------------------------------
// Words

static xa_bool is_lower(int c)
{
    return c >= 'a' && c <= 'z';
}

static xa_bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static xa_bool is_hex(int c)
{
    return is_digit(c) || (c >= 'a' && c <= 'f');
}

// Names Windows won't make a file of: CON, PRN, AUX, NUL, COM1 to COM9 and
// LPT1 to LPT9, in any case and with whatever comes after a dot.
static xa_bool reserved_name(const char* name)
{
    char l[8];
    xa_usize n = 0;

    while (name[n] != '\0' && name[n] != '.' && n < sizeof(l) - 1)
    {
        l[n] = name[n] >= 'A' && name[n] <= 'Z' ? (char)(name[n] - 'A' + 'a')
                                                : name[n];
        n += 1;
    }
    l[n] = '\0';
    if (name[n] != '\0' && name[n] != '.')
    {
        return XA_FALSE;
    }
    if (strcmp(l, "con") == 0 || strcmp(l, "prn") == 0 ||
        strcmp(l, "aux") == 0 || strcmp(l, "nul") == 0)
    {
        return XA_TRUE;
    }
    return (strncmp(l, "com", 3) == 0 || strncmp(l, "lpt", 3) == 0) &&
           l[3] >= '1' && l[3] <= '9' && l[4] == '\0';
}

xa_bool index_valid_id(const char* id)
{
    xa_usize n = strlen(id);
    xa_usize i;

    if (n == 0 || n > MAX_ID || !(is_lower(id[0]) || is_digit(id[0])) ||
        reserved_name(id))
    {
        return XA_FALSE;
    }
    for (i = 1; i < n; ++i)
    {
        if (!is_lower(id[i]) && !is_digit(id[i]) && id[i] != '-' &&
            id[i] != '_')
        {
            return XA_FALSE;
        }
    }
    return XA_TRUE;
}

// Digits alone, no leading zero, at most 9 of them.
static xa_bool parse_uint(const char* s, xa_usize len, int max, int* out)
{
    xa_usize i;
    int v = 0;

    if (len == 0 || len > 9 || (s[0] == '0' && len > 1))
    {
        return XA_FALSE;
    }
    for (i = 0; i < len; ++i)
    {
        if (!is_digit(s[i]))
        {
            return XA_FALSE;
        }
        v = v * 10 + (s[i] - '0');
    }
    if (v > max)
    {
        return XA_FALSE;
    }
    *out = v;
    return XA_TRUE;
}

// A line of text for a name or a credit: UTF-8, no control characters, no
// space at either end.
static const char* text_problem(const char* s, xa_usize max)
{
    xa_usize n = strlen(s);
    xa_usize i;

    if (n == 0)
    {
        return "is empty";
    }
    if (n > max)
    {
        return "is too long";
    }
    if (!xa_utf8_valid(s, n))
    {
        return "isn't UTF-8";
    }
    if (s[0] == ' ' || s[n - 1] == ' ')
    {
        return "has a space at either end";
    }
    for (i = 0; i < n; ++i)
    {
        if ((unsigned char)s[i] < ' ' || s[i] == 0x7f)
        {
            return "has a control character";
        }
    }
    return NULL;
}

// "1.2.0": three numbers, minor and patch under 100, as paradise's versions
// are.
static xa_bool valid_paradise_version(const char* s)
{
    const char* dot1 = strchr(s, '.');
    const char* dot2 = dot1 != NULL ? strchr(dot1 + 1, '.') : NULL;
    int a;
    int b;
    int c;

    return dot2 != NULL && strchr(dot2 + 1, '.') == NULL &&
           parse_uint(s, (xa_usize)(dot1 - s), 99999, &a) &&
           parse_uint(dot1 + 1, (xa_usize)(dot2 - dot1 - 1), 99, &b) &&
           parse_uint(dot2 + 1, strlen(dot2 + 1), 99, &c);
}

// ---------------------------------------------------------------------------
// entry.pcat

typedef struct perr
{
    int* line;
    char* msg;
    xa_usize size;
} perr;

static xa_bool bad(perr* e, int line, const char* fmt, ...) XA__PRINTF(3, 4);

static xa_bool bad(perr* e, int line, const char* fmt, ...)
{
    va_list args;

    *e->line = line;
    va_start(args, fmt);
    xa_format_v(e->msg, e->size, fmt, args);
    va_end(args);
    return XA_FALSE;
}

enum
{
    F_KIND,
    F_NAME,
    F_VERSION,
    F_AUTHOR,
    F_FOR,
    F_PARADISE,
    F_LANGUAGE,
    F_COUNT
};

static const char* const field_names[F_COUNT] = {
    "kind", "name", "version", "author", "for", "paradise", "skin_language"
};

xa_bool index_parse_entry(xa_arena* arena, const char* text, xa_usize size,
                          index_entry* out, int* err_line, char* err,
                          xa_usize err_size)
{
    perr e;
    lines_node* n;
    lines_node* tree = NULL;
    xa_bool seen[F_COUNT];
    char lerr[256];
    int f;
    int used = 0;
    int line = 0;
    const char* why;

    e.line = err_line;
    e.msg = err;
    e.size = err_size;
    *err_line = 0;
    err[0] = '\0';
    memset(out, 0, sizeof(*out));
    memset(seen, 0, sizeof(seen));

    if (lines_parse(arena, text, size, &tree, lerr, sizeof(lerr)) != XA_OK)
    {
        if (sscanf(lerr, "line %d: %n", &line, &used) == 1 && used > 0)
        {
            return bad(&e, line, "%s", lerr + used);
        }
        return bad(&e, 0, "%s", lerr);
    }
    if (tree == NULL || tree->argc != 2 || tree->has_block ||
        strcmp(tree->words[0], "paradise_entry") != 0)
    {
        return bad(&e, tree != NULL ? tree->line : 0,
                   "the first line should be paradise_entry %d", ENTRY_VERSION);
    }
    if (strcmp(tree->words[1], "1") == 0)
    {
        return bad(&e, tree->line,
                   "paradise_entry 1 is the old entry.txt's; this is "
                   "paradise_entry %d",
                   ENTRY_VERSION);
    }
    if (strcmp(tree->words[1], "2") != 0)
    {
        return bad(&e, tree->line, "paradise_entry %s isn't a version I know",
                   tree->words[1]);
    }

    for (n = tree->next; n != NULL; n = n->next)
    {
        const char* w = n->words[1];

        for (f = 0; f < F_COUNT; ++f)
        {
            if (strcmp(n->words[0], field_names[f]) == 0)
            {
                break;
            }
        }
        if (f == F_COUNT)
        {
            return bad(&e, n->line, "unknown line: %s", n->words[0]);
        }
        // for names one skin or more.
        if (n->has_block || (n->argc != 2 && !(f == F_FOR && n->argc > 2)))
        {
            return bad(&e, n->line, "%s wants one value and no block",
                       field_names[f]);
        }
        if (seen[f])
        {
            return bad(&e, n->line, "%s is there twice", field_names[f]);
        }
        seen[f] = XA_TRUE;
        switch (f)
        {
        case F_KIND:
            if (strcmp(w, "skin") == 0)
            {
                out->kind = ENTRY_SKIN;
            }
            else if (strcmp(w, "variant") == 0)
            {
                out->kind = ENTRY_VARIANT;
            }
            else if (strcmp(w, "addon") == 0)
            {
                out->kind = ENTRY_ADDON;
            }
            else
            {
                return bad(&e, n->line, "kind is skin, variant or addon");
            }
            break;
        case F_NAME:
            why = text_problem(w, MAX_NAME);
            if (why != NULL)
            {
                return bad(&e, n->line, "name %s", why);
            }
            out->name = w;
            break;
        case F_VERSION:
            if (!parse_uint(w, strlen(w), 999999999, &out->version) ||
                out->version < 1)
            {
                return bad(&e, n->line, "version is a whole number from 1: %s",
                           w);
            }
            break;
        case F_AUTHOR:
            why = text_problem(w, MAX_AUTHOR);
            if (why != NULL)
            {
                return bad(&e, n->line, "author %s", why);
            }
            out->author = w;
            break;
        case F_FOR:
        {
            int k;
            int j;

            for (k = 1; k < n->argc; ++k)
            {
                if (!index_valid_id(n->words[k]))
                {
                    return bad(&e, n->line, "for wants skins' ids: %s",
                               n->words[k]);
                }
                for (j = 1; j < k; ++j)
                {
                    if (strcmp(n->words[j], n->words[k]) == 0)
                    {
                        return bad(&e, n->line, "for names %s twice",
                                   n->words[k]);
                    }
                }
                out->for_ids = k == 1
                                   ? n->words[k]
                                   : xa_str_format(arena, "%s %s", out->for_ids,
                                                   n->words[k]);
            }
            break;
        }
        case F_PARADISE:
            if (!valid_paradise_version(w))
            {
                return bad(&e, n->line,
                           "paradise is major.minor.patch, minor and patch "
                           "under 100: %s",
                           w);
            }
            out->paradise = w;
            break;
        default:
            if (!parse_uint(w, strlen(w), 999999999, &out->skin_language) ||
                out->skin_language < 1)
            {
                return bad(&e, n->line,
                           "skin_language is a whole number from 1: %s", w);
            }
            break;
        }
    }

    for (f = 0; f < F_COUNT; ++f)
    {
        xa_bool want = XA_TRUE;
        xa_bool forbid = XA_FALSE;

        // A variant says the skins it's for. A skin is its own, and an
        // add-on goes on every skin.
        if (f == F_FOR)
        {
            want = out->kind == ENTRY_VARIANT;
            forbid = out->kind != ENTRY_VARIANT;
        }
        if (want && !seen[f])
        {
            return bad(&e, 0, "there's no %s line", field_names[f]);
        }
        if (forbid && seen[f])
        {
            return bad(&e, 0, "%s doesn't go in %s", field_names[f],
                       out->kind == ENTRY_SKIN ? "a skin" : "an add-on");
        }
    }
    return XA_TRUE;
}

// ---------------------------------------------------------------------------
// index.pcat

xa_bool index_read_sequence(xa_arena* arena, const char* text, xa_usize size,
                            int* out, char* err, xa_usize err_size)
{
    lines_node* tree = NULL;
    char lerr[256];
    int seq = 0;

    *out = 0;
    err[0] = '\0';
    if (lines_parse(arena, text, size, &tree, lerr, sizeof(lerr)) != XA_OK)
    {
        xa_format(err, err_size, "%s", lerr);
        return XA_FALSE;
    }
    if (tree == NULL || tree->argc != 2 || tree->has_block ||
        strcmp(tree->words[0], "paradise_index") != 0)
    {
        xa_format(err, err_size, "the first line should be paradise_index %d",
                  INDEX_VERSION);
        return XA_FALSE;
    }
    if (strcmp(tree->words[1], "1") == 0)
    {
        xa_format(err, err_size,
                  "paradise_index 1 is the old index.txt's; this is "
                  "paradise_index %d",
                  INDEX_VERSION);
        return XA_FALSE;
    }
    if (strcmp(tree->words[1], "2") != 0)
    {
        xa_format(err, err_size, "paradise_index %s is a version I don't know",
                  tree->words[1]);
        return XA_FALSE;
    }
    if (tree->next == NULL || tree->next->argc != 2 || tree->next->has_block ||
        strcmp(tree->next->words[0], "sequence") != 0 ||
        !parse_uint(tree->next->words[1], strlen(tree->next->words[1]),
                    999999998, &seq) ||
        seq < 1)
    {
        xa_format(err, err_size,
                  "the second line should be sequence and a whole number "
                  "from 1");
        return XA_FALSE;
    }
    *out = seq;
    return XA_TRUE;
}

// ---------------------------------------------------------------------------
// The build

typedef struct file_rec
{
    // From the entry's folder, '/' between components.
    const char* path;
    // For finding names that differ only in case.
    const char* lower;
    xa_i64 size;
    xa_u8 hash[XA_SHA512_SIZE];
} file_rec;

typedef struct entry_rec
{
    const char* id;
    index_entry meta;
    file_rec** files;
    int file_count;
} entry_rec;

typedef struct build
{
    xa_context* ctx;
    xa_arena* arena;
    const index_options* opt;
    index_problem* first;
    index_problem* last;
    int problem_count;
} build;

static void problem(build* b, const char* path, int line, const char* fmt, ...)
    XA__PRINTF(4, 5);

static void problem(build* b, const char* path, int line, const char* fmt, ...)
{
    va_list args;
    index_problem* p;

    b->problem_count += 1;
    if (b->problem_count > MAX_PROBLEMS)
    {
        return;
    }
    p = (index_problem*)xa_arena_alloc_zero(b->arena, sizeof(*p));
    p->path = path;
    p->line = line;
    va_start(args, fmt);
    p->what = xa_str_format_v(b->arena, fmt, args);
    va_end(args);
    if (b->last != NULL)
    {
        b->last->next = p;
    }
    else
    {
        b->first = p;
    }
    b->last = p;
}

typedef struct dir_item
{
    const char* name;
    xa_bool is_dir;
    xa_bool is_link;
    xa_i64 size;
} dir_item;

static int item_compare(const void* a, const void* b)
{
    return strcmp(((const dir_item*)a)->name, ((const dir_item*)b)->name);
}

// The folder's contents by name, in the arena.
static xa_result read_dir(build* b, const char* path, dir_item** out,
                          int* count)
{
    xa_dir* d;
    xa_dir_entry e;
    xa_bool more = XA_TRUE;
    dir_item* items = NULL;
    int n = 0;
    int cap = 0;
    xa_result r = xa_dir_open(b->ctx, path, &d);

    *out = NULL;
    *count = 0;
    if (r != XA_OK)
    {
        return r;
    }
    while ((r = xa_dir_next(d, &e, &more)) == XA_OK && more)
    {
        if (n == cap)
        {
            dir_item* bigger;

            cap = cap == 0 ? 16 : cap * 2;
            bigger = (dir_item*)xa_arena_alloc(b->arena,
                                               (xa_usize)cap * sizeof(*bigger));
            if (n > 0)
            {
                memcpy(bigger, items, (xa_usize)n * sizeof(*bigger));
            }
            items = bigger;
        }
        items[n].name = xa_arena_strdup(b->arena, e.name);
        items[n].is_dir = e.is_dir;
        items[n].is_link = e.is_link;
        items[n].size = e.size;
        n += 1;
    }
    xa_dir_close(d);
    if (r != XA_OK)
    {
        return r;
    }
    if (n > 1)
    {
        qsort(items, (xa_usize)n, sizeof(*items), item_compare);
    }
    *out = items;
    *count = n;
    return XA_OK;
}

static char* lower_copy(xa_arena* a, const char* s)
{
    char* c = xa_arena_strdup(a, s);
    char* p;

    for (p = c; *p != '\0'; ++p)
    {
        if (*p >= 'A' && *p <= 'Z')
        {
            *p = (char)(*p - 'A' + 'a');
        }
    }
    return c;
}

// Why a file or folder name in an entry won't do, or NULL. Files go on
// people's disks, Windows and phones' included, from other people's PRs.
static const char* name_problem(const char* name)
{
    xa_usize n = strlen(name);
    xa_usize i;

    if (name[0] == '.')
    {
        return "starts with a dot";
    }
    if (name[n - 1] == '.')
    {
        return "ends with a dot";
    }
    if (n > MAX_COMPONENT)
    {
        return "is longer than 64 bytes";
    }
    for (i = 0; i < n; ++i)
    {
        char c = name[i];

        if (!is_lower(c) && !(c >= 'A' && c <= 'Z') && !is_digit(c) &&
            c != '.' && c != '_' && c != '-')
        {
            return "has a character other than letters, digits, '.', '_' and "
                   "'-'";
        }
    }
    if (reserved_name(name))
    {
        return "is a name Windows keeps for itself";
    }
    return NULL;
}

typedef struct lister
{
    build* b;
    // Where the entry is, for messages: "entries/<id>".
    const char* rel_entry;
    file_rec** files;
    int count;
    int cap;
    xa_i64 total;
    xa_bool ok;
} lister;

static void add_file(lister* l, const char* rel, xa_i64 size)
{
    file_rec* f;

    if (l->count == l->cap)
    {
        file_rec** bigger;

        l->cap = l->cap == 0 ? 16 : l->cap * 2;
        bigger = (file_rec**)xa_arena_alloc(l->b->arena,
                                            (xa_usize)l->cap * sizeof(*bigger));
        if (l->count > 0)
        {
            memcpy(bigger, l->files, (xa_usize)l->count * sizeof(*bigger));
        }
        l->files = bigger;
    }
    f = (file_rec*)xa_arena_alloc_zero(l->b->arena, sizeof(*f));
    f->path = rel;
    f->lower = lower_copy(l->b->arena, rel);
    f->size = size;
    l->files[l->count++] = f;
}

// The files under abs_dir, rel being its path from the entry's folder, or
// NULL for the folder itself. Fills the lister; problems go to the build.
static void list_dir(lister* l, const char* abs_dir, const char* rel, int depth)
{
    build* b = l->b;
    dir_item* items;
    int count;
    int i;
    xa_result r = read_dir(b, abs_dir, &items, &count);

    if (r != XA_OK)
    {
        problem(b,
                rel != NULL
                    ? xa_str_format(b->arena, "%s/%s", l->rel_entry, rel)
                    : l->rel_entry,
                0, "can't read the folder: %s", xa_result_string(r));
        l->ok = XA_FALSE;
        return;
    }
    for (i = 0; i < count; ++i)
    {
        const dir_item* it = &items[i];
        const char* sub = rel != NULL
                              ? xa_str_format(b->arena, "%s/%s", rel, it->name)
                              : it->name;
        const char* shown = xa_str_format(b->arena, "%s/%s", l->rel_entry, sub);
        const char* why;

        if (rel == NULL && !it->is_dir && strcmp(it->name, ENTRY_FILE) == 0)
        {
            if (it->is_link)
            {
                problem(b, shown, 0, "is a link");
                l->ok = XA_FALSE;
            }
            continue;
        }
        if (rel == NULL && !it->is_dir && strcmp(it->name, OLD_ENTRY_FILE) == 0)
        {
            problem(b, shown, 0, "is the old name: an entry's is %s now",
                    ENTRY_FILE);
            l->ok = XA_FALSE;
            continue;
        }
        why = name_problem(it->name);
        if (why == NULL && strlen(sub) > MAX_PATH)
        {
            why = "has a path longer than 160 bytes";
        }
        if (why != NULL)
        {
            problem(b, shown, 0, "%s %s", it->is_dir ? "folder" : "file", why);
            l->ok = XA_FALSE;
            continue;
        }
        if (it->is_link)
        {
            problem(b, shown, 0, "is a link; entries hold real files");
            l->ok = XA_FALSE;
        }
        else if (it->is_dir)
        {
            if (depth > MAX_DEPTH)
            {
                problem(b, shown, 0, "folders nest more than %d deep",
                        MAX_DEPTH);
                l->ok = XA_FALSE;
            }
            else
            {
                list_dir(l, xa_path_join(b->arena, abs_dir, it->name), sub,
                         depth + 1);
            }
        }
        else
        {
            add_file(l, sub, it->size);
        }
    }
}

static int file_compare(const void* a, const void* b)
{
    return strcmp((*(const file_rec* const*)a)->path,
                  (*(const file_rec* const*)b)->path);
}

static int file_compare_lower(const void* a, const void* b)
{
    return strcmp((*(const file_rec* const*)a)->lower,
                  (*(const file_rec* const*)b)->lower);
}

static xa_bool font_file(const char* path)
{
    const char* ext = xa_path_ext(path);

    return xa_str_equal_ci(ext, "ttf") || xa_str_equal_ci(ext, "otf") ||
           xa_str_equal_ci(ext, "ttc") || xa_str_equal_ci(ext, "woff") ||
           xa_str_equal_ci(ext, "woff2");
}

// The first bytes of a TrueType, OpenType, collection or web font. paradise's
// font statement loads any file name, so the name alone doesn't say.
static xa_bool font_magic(xa_context* ctx, const char* path)
{
    static const char* const magic[] = {
        "\x00\x01\x00\x00", "OTTO", "ttcf", "true", "wOFF", "wOF2"
    };
    xa_file* f;
    char head[4];
    xa_usize got = 0;
    xa_bool found = XA_FALSE;
    int i;

    if (xa_file_open(ctx, path, XA_FILE_READ, &f) != XA_OK)
    {
        return XA_FALSE;
    }
    if (xa_file_read(f, head, sizeof(head), &got) == XA_OK && got == 4)
    {
        for (i = 0; i < (int)XA_COUNTOF(magic); ++i)
        {
            found = found || memcmp(head, magic[i], 4) == 0;
        }
    }
    xa_file_close(f);
    return found;
}

// An OFL.txt with something in it, in the font's own folder.
static xa_bool has_ofl(const lister* l, const char* font_path)
{
    xa_usize len = strlen(font_path);
    int i;

    while (len > 0 && font_path[len - 1] != '/')
    {
        len -= 1;
    }
    for (i = 0; i < l->count; ++i)
    {
        const char* p = l->files[i]->path;

        if (strlen(p) == len + 7 && strncmp(p, font_path, len) == 0 &&
            strcmp(p + len, "OFL.txt") == 0 && l->files[i]->size > 0)
        {
            return XA_TRUE;
        }
    }
    return XA_FALSE;
}

static xa_bool read_text(build* b, const char* path, char** text,
                         xa_usize* size)
{
    void* data;
    xa_result r = xa_file_read_all(b->ctx, path, b->arena, &data, size);

    *text = (char*)data;
    return r == XA_OK;
}

static xa_bool shipped(const dir_item* skins, int skin_count, const char* id)
{
    int i;

    for (i = 0; i < skin_count; ++i)
    {
        if (skins[i].is_dir && xa_str_equal_ci(skins[i].name, id))
        {
            return XA_TRUE;
        }
    }
    return XA_FALSE;
}

static xa_bool has_file(const lister* l, const char* path)
{
    int i;

    for (i = 0; i < l->count; ++i)
    {
        if (strcmp(l->files[i]->path, path) == 0)
        {
            return XA_TRUE;
        }
    }
    return XA_FALSE;
}

// Whether path starts with a folder named for one of the skins in for_ids,
// which has a space between them.
static xa_bool in_skin_folder(const char* path, const char* for_ids)
{
    const char* slash = strchr(path, '/');
    xa_usize n = slash != NULL ? (xa_usize)(slash - path) : 0;
    const char* w = for_ids;

    while (slash != NULL && *w != '\0')
    {
        const char* end = strchr(w, ' ');
        xa_usize len = end != NULL ? (xa_usize)(end - w) : strlen(w);

        if (len == n && strncmp(w, path, n) == 0)
        {
            return XA_TRUE;
        }
        w = end != NULL ? end + 1 : w + len;
    }
    return XA_FALSE;
}

// A variant's files each go in a folder named for a skin it's for, and every
// skin it's for has some: what goes in that skin's variants folder.
static void check_skin_folders(build* b, const lister* l, const char* rel,
                               const char* for_ids, xa_bool* ok)
{
    const char* w = for_ids;
    int i;

    for (i = 0; i < l->count; ++i)
    {
        if (!in_skin_folder(l->files[i]->path, for_ids))
        {
            problem(
                b, xa_str_format(b->arena, "%s/%s", rel, l->files[i]->path), 0,
                "a variant's files go in a folder named for the skin they're "
                "for, one of: %s",
                for_ids);
            *ok = XA_FALSE;
        }
    }
    while (*w != '\0')
    {
        const char* end = strchr(w, ' ');
        xa_usize len = end != NULL ? (xa_usize)(end - w) : strlen(w);
        const char* folder = xa_str_format(b->arena, "%.*s/", (int)len, w);
        xa_bool has = XA_FALSE;

        for (i = 0; i < l->count && !has; ++i)
        {
            has = strncmp(l->files[i]->path, folder, len + 1) == 0;
        }
        if (!has)
        {
            problem(b, rel, 0,
                    "for names %.*s, and there's no folder of that "
                    "name",
                    (int)len, w);
            *ok = XA_FALSE;
        }
        w = end != NULL ? end + 1 : w + len;
    }
}

// The folder entries are read from: entries/, or drafts/.
static const char* entries_dir(const build* b)
{
    return b->opt->entries != NULL ? b->opt->entries : ENTRIES_DIR;
}

// One folder of entries/, into rec, and its files' sizes added to *total.
// Whatever is wrong with it goes to the build as problems.
static void gather_entry(build* b, const char* id, const dir_item* skins,
                         int skin_count, entry_rec* rec, xa_i64* total)
{
    const char* dir = xa_path_join(
        b->arena, xa_path_join(b->arena, b->opt->root, entries_dir(b)), id);
    const char* rel = xa_str_format(b->arena, "%s/%s", entries_dir(b), id);
    const char* entry_rel = xa_str_format(b->arena, "%s/%s", rel, ENTRY_FILE);
    lister l;
    char* text;
    xa_usize size;
    char err[256];
    int line = 0;
    int i;

    memset(&l, 0, sizeof(l));
    l.b = b;
    l.rel_entry = rel;
    l.ok = XA_TRUE;
    rec->id = id;

    if (!index_valid_id(id))
    {
        problem(
            b, rel, 0,
            "an entry's folder is its id: lowercase letters, digits, '-' "
            "and '_', starting with a letter or digit, 48 bytes at most, and "
            "not a name Windows keeps for itself");
        l.ok = XA_FALSE;
    }
    else if (shipped(skins, skin_count, id))
    {
        problem(b, rel, 0, "%s is the id of a skin paradise ships", id);
        l.ok = XA_FALSE;
    }

    if (!read_text(b, xa_path_join(b->arena, dir, ENTRY_FILE), &text, &size))
    {
        problem(b, entry_rel, 0, "there's no readable %s", ENTRY_FILE);
        l.ok = XA_FALSE;
    }
    else if (!index_parse_entry(b->arena, text, size, &rec->meta, &line, err,
                                sizeof(err)))
    {
        problem(b, entry_rel, line, "%s", err);
        l.ok = XA_FALSE;
    }

    list_dir(&l, dir, NULL, 1);
    if (l.count == 0 && l.ok)
    {
        problem(b, rel, 0, "has no files besides %s", ENTRY_FILE);
        l.ok = XA_FALSE;
    }
    if (l.count > 1)
    {
        qsort(l.files, (xa_usize)l.count, sizeof(*l.files), file_compare);
    }
    if (l.ok && rec->meta.kind == ENTRY_SKIN && !has_file(&l, "skin.pss"))
    {
        problem(b, rel, 0, "a skin has a skin.pss");
        l.ok = XA_FALSE;
    }
    if (l.ok && rec->meta.kind == ENTRY_VARIANT && rec->meta.for_ids != NULL)
    {
        check_skin_folders(b, &l, rel, rec->meta.for_ids, &l.ok);
    }
    if (l.ok && rec->meta.kind == ENTRY_ADDON &&
        !has_file(&l, xa_str_format(b->arena, "%s%s", id, ADDON_EXT)))
    {
        problem(b, rel, 0, "an add-on has its %s%s at its top", id, ADDON_EXT);
        l.ok = XA_FALSE;
    }
    if (l.count > 1)
    {
        file_rec** by_lower = (file_rec**)xa_arena_alloc(
            b->arena, (xa_usize)l.count * sizeof(*by_lower));

        memcpy(by_lower, l.files, (xa_usize)l.count * sizeof(*by_lower));
        qsort(by_lower, (xa_usize)l.count, sizeof(*by_lower),
              file_compare_lower);
        for (i = 1; i < l.count; ++i)
        {
            if (strcmp(by_lower[i - 1]->lower, by_lower[i]->lower) == 0)
            {
                problem(b, rel, 0,
                        "%s and %s differ only in case, which Windows can't "
                        "tell apart",
                        by_lower[i - 1]->path, by_lower[i]->path);
                l.ok = XA_FALSE;
            }
        }
    }
    for (i = 0; i < l.count; ++i)
    {
        const char* fp = l.files[i]->path;
        xa_bool by_name = font_file(fp);

        if ((by_name || font_magic(b->ctx, xa_path_join(b->arena, dir, fp))) &&
            !has_ofl(&l, fp))
        {
            problem(b, xa_str_format(b->arena, "%s/%s", rel, fp), 0,
                    "%s comes with its OFL.txt, in its own folder, and this "
                    "one has none",
                    by_name ? "a font" : "a font, going by its first bytes,");
            l.ok = XA_FALSE;
        }
        // A size the OS made up can't overflow the sum.
        l.total += l.files[i]->size < ((xa_i64)1 << 50) ? l.files[i]->size
                                                        : ((xa_i64)1 << 50);
    }

    rec->files = l.files;
    rec->file_count = l.count;
    *total += l.total;
}

static int entry_compare(const void* a, const void* b)
{
    return strcmp(((const entry_rec*)a)->id, ((const entry_rec*)b)->id);
}

// Whitespace off both ends, in place.
static char* trim(char* s)
{
    xa_usize n = strlen(s);

    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' ||
                     s[n - 1] == '\t'))
    {
        s[--n] = '\0';
    }
    while (*s == ' ' || *s == '\t')
    {
        s += 1;
    }
    return s;
}

static xa_bool valid_commit(const char* s)
{
    xa_usize n = strlen(s);
    xa_usize i;

    if (n != 40 && n != 64)
    {
        return XA_FALSE;
    }
    for (i = 0; i < n; ++i)
    {
        if (!is_hex(s[i]))
        {
            return XA_FALSE;
        }
    }
    return XA_TRUE;
}

// HEAD of the repo at root, from its .git folder: a commit, or a branch
// that is a loose ref or in packed-refs. Not a worktree's .git file.
static const char* git_commit(build* b)
{
    const char* git = xa_path_join(b->arena, b->opt->root, ".git");
    char* text;
    xa_usize size;
    char* head;

    if (!read_text(b, xa_path_join(b->arena, git, "HEAD"), &text, &size))
    {
        return NULL;
    }
    head = trim(text);
    if (valid_commit(head))
    {
        return head;
    }
    if (strncmp(head, "ref: refs/", 10) == 0 && strstr(head, "..") == NULL)
    {
        const char* ref = head + 5;
        char* packed;
        xa_usize psize;
        char* loose;
        xa_usize pos = 0;
        xa_usize len;
        const char* line;

        if (read_text(b, xa_path_join(b->arena, git, ref), &loose, &size) &&
            valid_commit(trim(loose)))
        {
            return trim(loose);
        }
        if (read_text(b, xa_path_join(b->arena, git, "packed-refs"), &packed,
                      &psize))
        {
            while ((line = xa_text_next_line(packed, psize, &pos, &len)) !=
                   NULL)
            {
                char* l = xa_arena_alloc(b->arena, len + 1);

                memcpy(l, line, len);
                l[len] = '\0';
                if (strlen(l) > 41 && l[40] == ' ' && strcmp(l + 41, ref) == 0)
                {
                    l[40] = '\0';
                    if (valid_commit(l))
                    {
                        return l;
                    }
                }
            }
        }
    }
    return NULL;
}

static void hex(xa_strbuf* s, const xa_u8* bytes, int n)
{
    int i;

    for (i = 0; i < n; ++i)
    {
        xa_strbuf_appendf(s, "%02x", bytes[i]);
    }
}

static void quoted(xa_strbuf* s, const char* text)
{
    xa_strbuf_append(s, "\"");
    for (; *text != '\0'; ++text)
    {
        if (*text == '"' || *text == '\\')
        {
            xa_strbuf_append_n(s, "\\", 1);
        }
        xa_strbuf_append_n(s, text, 1);
    }
    xa_strbuf_append(s, "\"");
}

static const char* const kind_names[] = { "skin", "variant", "addon" };

const char* index_kind_name(entry_kind kind)
{
    return kind_names[kind];
}

static void write_index(const build* b, const index_result* r,
                        const entry_rec* recs, int count, xa_strbuf* s)
{
    int i;
    int j;

    xa_strbuf_appendf(s, "paradise_index %d\nsequence %d\ncommit %s\n",
                      INDEX_VERSION, r->sequence, r->commit);
    for (i = 0; i < count; ++i)
    {
        const entry_rec* e = &recs[i];

        xa_strbuf_appendf(s, "\nentry %s {\n    kind %s\n    name ", e->id,
                          kind_names[e->meta.kind]);
        quoted(s, e->meta.name);
        xa_strbuf_appendf(s, "\n    version %d\n    author ", e->meta.version);
        quoted(s, e->meta.author);
        xa_strbuf_append(s, "\n");
        if (e->meta.for_ids != NULL)
        {
            xa_strbuf_appendf(s, "    for %s\n", e->meta.for_ids);
        }
        xa_strbuf_appendf(s, "    paradise %s\n", e->meta.paradise);
        if (e->meta.skin_language != 0)
        {
            xa_strbuf_appendf(s, "    skin_language %d\n",
                              e->meta.skin_language);
        }
        for (j = 0; j < e->file_count; ++j)
        {
            const file_rec* f = e->files[j];

            xa_strbuf_appendf(s, "    file %s %lld ", f->path, f->size);
            hex(s, f->hash, XA_SHA512_SIZE);
            xa_strbuf_append(s, "\n");
        }
        xa_strbuf_append(s, "}\n");
    }
    XA_UNUSED(b);
}

// Reads and hashes every file; the sizes the listing gave have to still be
// what's on the disk.
static void hash_files(build* b, entry_rec* recs, int count)
{
    int i;
    int j;

    for (i = 0; i < count; ++i)
    {
        for (j = 0; j < recs[i].file_count; ++j)
        {
            file_rec* f = recs[i].files[j];
            const char* path =
                xa_path_join(b->arena,
                             xa_path_join(b->arena,
                                          xa_path_join(b->arena, b->opt->root,
                                                       entries_dir(b)),
                                          recs[i].id),
                             f->path);
            const char* shown = xa_str_format(
                b->arena, "%s/%s/%s", entries_dir(b), recs[i].id, f->path);
            xa_scratch_mark m = xa_scratch_begin(b->ctx);
            void* data = NULL;
            xa_usize size = 0;
            xa_result r = xa_file_read_all(
                b->ctx, path, xa_scratch_arena(b->ctx), &data, &size);
            xa_bool changed = r == XA_OK && (xa_i64)size != f->size;

            if (r == XA_OK && !changed)
            {
                xa_sha512(data, size, f->hash);
            }
            xa_scratch_end(b->ctx, m);
            if (r != XA_OK)
            {
                problem(b, shown, 0, "can't read it: %s", xa_result_string(r));
            }
            else if (changed)
            {
                problem(b, shown, 0, "changed size while it was being read");
            }
        }
    }
}

xa_result index_build(xa_context* ctx, xa_arena* arena,
                      const index_options* opt, index_result* out)
{
    build b;
    xa_i64 max_total = opt->max_total > 0 ? opt->max_total : INDEX_MAX_TOTAL;
    xa_i64 total = 0;
    const char* entries_path;
    const char* prev_path;
    dir_item* skins = NULL;
    int skin_count = 0;
    dir_item* ids = NULL;
    int id_count = 0;
    entry_rec* recs;
    int rec_count = 0;
    int sequence = 1;
    const char* commit = NULL;
    xa_result r;
    int i;

    XA_ASSERT(opt->root != NULL);
    memset(out, 0, sizeof(*out));
    memset(&b, 0, sizeof(b));
    b.ctx = ctx;
    b.arena = arena;
    b.opt = opt;

    // The index this one follows.
    prev_path = opt->previous != NULL
                    ? opt->previous
                    : xa_path_join(arena, opt->root, INDEX_FILE);
    if (opt->sequence > 0)
    {
        sequence = opt->sequence;
    }
    else if (xa_path_exists(ctx, prev_path))
    {
        char* text;
        xa_usize size;
        char err[256];
        int prev = 0;

        if (!read_text(&b, prev_path, &text, &size))
        {
            problem(&b, INDEX_FILE, 0, "can't read the previous index");
        }
        else if (!index_read_sequence(arena, text, size, &prev, err,
                                      sizeof(err)))
        {
            problem(&b, INDEX_FILE, 0,
                    "the previous index isn't one this tool wrote, so there's "
                    "no sequence to follow: %s",
                    err);
        }
        else
        {
            sequence = prev + 1;
        }
    }
    else if (opt->previous != NULL)
    {
        problem(&b, NULL, 0, "there's no previous index at %s", opt->previous);
    }

    // The commit.
    if (opt->commit != NULL)
    {
        commit = valid_commit(opt->commit) ? opt->commit : NULL;
        if (commit == NULL)
        {
            problem(&b, NULL, 0,
                    "the commit is 40 or 64 lowercase hex digits: %s",
                    opt->commit);
        }
    }
    else
    {
        commit = git_commit(&b);
        if (commit == NULL)
        {
            problem(&b, NULL, 0,
                    "can't tell what commit the repo is at; is %s/.git a "
                    "folder? --commit says it",
                    opt->root);
        }
    }

    // The skins that ship.
    if (opt->skins == NULL ||
        read_dir(&b, opt->skins, &skins, &skin_count) != XA_OK)
    {
        problem(&b, NULL, 0,
                "can't read paradise-skins at %s; it should be checked out "
                "beside this repo",
                opt->skins != NULL ? opt->skins : "(none given)");
    }

    // The entries.
    entries_path = xa_path_join(arena, opt->root, entries_dir(&b));
    if (xa_path_exists(ctx, entries_path))
    {
        r = read_dir(&b, entries_path, &ids, &id_count);
        if (r != XA_OK)
        {
            problem(&b, entries_dir(&b), 0, "can't read it: %s",
                    xa_result_string(r));
            id_count = 0;
        }
    }
    recs = (entry_rec*)xa_arena_alloc_zero(arena, (xa_usize)(id_count + 1) *
                                                      sizeof(*recs));
    for (i = 0; i < id_count; ++i)
    {
        const char* shown =
            xa_str_format(arena, "%s/%s", entries_dir(&b), ids[i].name);

        if (ids[i].name[0] == '.')
        {
            continue;
        }
        if (!ids[i].is_dir || ids[i].is_link)
        {
            problem(&b, shown, 0,
                    "isn't an entry: entries are folders, %s/<id>/",
                    entries_dir(&b));
            continue;
        }
        gather_entry(&b, ids[i].name, skins, skin_count, &recs[rec_count],
                     &total);
        rec_count += 1;
    }
    if (rec_count > 1)
    {
        qsort(recs, (xa_usize)rec_count, sizeof(*recs), entry_compare);
    }
    if (total > max_total)
    {
        problem(&b, NULL, 0,
                "the files come to %lld bytes, more than the %lld a catalog "
                "may hold",
                total, max_total);
    }

    out->sequence = sequence;
    out->commit = commit;
    out->entry_count = rec_count;
    out->total = total;
    for (i = 0; i < rec_count; ++i)
    {
        out->file_count += recs[i].file_count;
    }

    if (b.problem_count == 0)
    {
        hash_files(&b, recs, rec_count);
    }
    if (b.problem_count == 0)
    {
        index_listing* list = (index_listing*)xa_arena_alloc(
            arena, (xa_usize)(rec_count + 1) * sizeof(*list));

        for (i = 0; i < rec_count; ++i)
        {
            list[i].id = recs[i].id;
            list[i].kind = recs[i].meta.kind;
            list[i].for_ids = recs[i].meta.for_ids;
        }
        out->listing = list;
    }
    if (b.problem_count == 0)
    {
        xa_strbuf s;

        xa_strbuf_init(&s, arena);
        write_index(&b, out, recs, rec_count, &s);
        out->text = xa_strbuf_take(&s, &out->size);
    }
    out->problems = b.first;
    out->problem_count = b.problem_count;
    return XA_OK;
}
