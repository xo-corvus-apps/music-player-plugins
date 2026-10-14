#ifndef INDEX_H
#define INDEX_H

#include <xo-app/xa_context.h>
#include <xo-app/xa_memory.h>
#include <xo-app/xa_result.h>
#include <xo-app/xa_types.h>

// The catalog's index: what every entry in the repo is and the SHA-512 of
// every file in it, as README.md describes. The tool that writes it never
// touches a key; signing is xo-app's sign.

#define ENTRIES_DIR "entries"
// Entries not published yet, which an index never reads. They're checked as
// entries are.
#define DRAFTS_DIR "drafts"
#define ENTRY_FILE "entry.txt"
#define INDEX_FILE "index.txt"
// What each of an add-on's skin folders has at its top.
#define ADDON_FILE "addon.txt"
// All the files in an index, added up. More is refused.
#define INDEX_MAX_TOTAL (((xa_i64)1) << 30)

typedef enum entry_kind
{
    ENTRY_SKIN,
    ENTRY_VARIANT,
    ENTRY_ADDON
} entry_kind;

// What an entry.txt says. The strings are in the arena given to the parse.
typedef struct index_entry
{
    entry_kind kind;
    const char* name;
    int version;
    const char* author;
    // The skins a variant or add-on is for, their ids with a space between,
    // as many as entry.txt's for line names; NULL for a skin.
    const char* for_ids;
    // "major.minor.patch".
    const char* paradise;
    int skin_language;
} index_entry;

// Lowercase letters, digits, '-' and '_', starting with a letter or digit,
// 48 bytes at most. An entry's folder is its id.
xa_bool index_valid_id(const char* id);

// Reads an entry.txt. XA_FALSE says what's wrong in err, and the line in
// *err_line, 0 when it's about the file as a whole.
xa_bool index_parse_entry(xa_arena* arena, const char* text, xa_usize size,
                          index_entry* out, int* err_line, char* err,
                          xa_usize err_size);

// The sequence number of an index's text, which has to be one this tool
// could have written: its first two lines are the version and the sequence.
xa_bool index_read_sequence(xa_arena* arena, const char* text, xa_usize size,
                            int* out, char* err, xa_usize err_size);

typedef struct index_options
{
    // The repo: entries/ and the previous index.txt are in it.
    const char* root;
    // The folder under root the entries are read from. NULL is ENTRIES_DIR;
    // DRAFTS_DIR checks the drafts.
    const char* entries;
    // paradise-skins' folder. The ids of its skins are taken.
    const char* skins;
    // The commit the files are at, 40 or 64 lowercase hex digits. NULL reads
    // it from root's .git.
    const char* commit;
    // The index this one follows. NULL means root's index.txt, if it has one.
    const char* previous;
    // The sequence number to give it, for checking an index already written.
    // 0 means one above the previous index's.
    int sequence;
    // 0 means INDEX_MAX_TOTAL.
    xa_i64 max_total;
} index_options;

typedef struct index_problem
{
    // From root, with '/' on every platform; NULL when it's about no file.
    const char* path;
    // 0 when there's none to point at.
    int line;
    const char* what;
    struct index_problem* next;
} index_problem;

// What the scripts need to know of each entry.
typedef struct index_listing
{
    const char* id;
    entry_kind kind;
    // The skins it's for, a space between; NULL for a skin.
    const char* for_ids;
} index_listing;

// "skin", "variant" or "addon".
const char* index_kind_name(entry_kind kind);

typedef struct index_result
{
    // The index's text, NUL terminated; NULL while there are problems.
    const char* text;
    xa_usize size;
    int sequence;
    int entry_count;
    // entry_count of them, by id; NULL while there are problems.
    const index_listing* listing;
    int file_count;
    xa_i64 total;
    const char* commit;
    const index_problem* problems;
    int problem_count;
} index_result;

// Builds the index of the repo, everything in the arena. XA_OK whether
// there are problems or not; the result says. Anything else is a failure
// that has nothing to do with the repo's contents.
xa_result index_build(xa_context* ctx, xa_arena* arena,
                      const index_options* opt, index_result* out);

#endif
