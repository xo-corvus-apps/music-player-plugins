#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

# Builds run one compile job a CPU, with each job's output kept together.
# --serial (anywhere in the arguments) or XA_JOBS=1 builds one file at a
# time; XA_JOBS=N sets the job count.
jobs="${XA_JOBS:-$(nproc)}"
for arg in "$@"; do
    if [ "$arg" = --serial ]; then jobs=1; fi
done
make_flags=(-j"$jobs")
if [ "$jobs" -gt 1 ]; then make_flags+=(-Otarget); fi

# win32 cross-builds for Windows with llvm-mingw and runs what it built
# under Wine. It can go anywhere in the arguments.
platform=linux
exe=
for arg in "$@"; do
    case "$arg" in
    win32)
        platform=win32
        exe=.exe
        ;;
    esac
done

make_cfg()
{
    make --no-print-directory "${make_flags[@]}" -C src PLATFORM="$platform" \
        CONFIG="$1"
}

run_tests()
{
    if [ "$platform" = win32 ]; then
        wine "out/win32-$1/tests.exe" ${XA_TEST_ARGS:-}
    else
        TSAN_OPTIONS="suppressions=$PWD/../xo-app/test/tsan.supp ${TSAN_OPTIONS:-}" \
            "out/linux-$1/tests" ${XA_TEST_ARGS:-}
    fi
}

# The programs here are xo-app's, which need a display even with no windows
# to open: run again on a fresh one when there isn't one.
need_display()
{
    if [ -z "${DISPLAY:-}" ]; then
        exec xvfb-desktop bash "$PWD/$(basename "$0")" "$@"
    fi
}

# A program built here, run the way the platform runs it.
run_exe()
{
    if [ "$platform" = win32 ]; then
        wine "$@"
    else
        "$@"
    fi
}

index_tool()
{
    run_exe "out/$platform-debug/catalog-index$exe" "$@"
}

# The sequence number an index at REV has, from its index.pcat, or before
# there was one the old index.txt's, so the numbers go on; 0 with neither.
sequence_at()
{
    local rev=$1 file seq
    for file in index.pcat index.txt; do
        if git cat-file -e "$rev:$file" 2> /dev/null; then
            seq=$(git show "$rev:$file" |
                sed -n 's/^sequence \([0-9][0-9]*\).*/\1/p' | head -n 1)
            if [ -z "$seq" ]; then
                echo "$rev:$file has no sequence number" >&2
                return 1
            fi
            echo "$seq"
            return 0
        fi
    done
    echo 0
}

# The sequence number the next index gets: one above the one in HEAD, so the
# working copy of an index that isn't committed yet doesn't count and
# running this twice gives the same number.
next_sequence()
{
    local prev
    prev=$(sequence_at HEAD) || return 1
    echo $((prev + 1))
}

# One skin's folder of a variant entry, put in that skin's variants/ folder
# and checked over it: each .pss at its top, and one at least. The skin is
# one of paradise-skins' or another entry.
check_variant()
{
    local id=$1 dir=$2 skin=$3 tmp=$4 base f found=0 bad=0

    if [ -f "../paradise-skins/$skin/skin.pss" ]; then
        base="../paradise-skins/$skin"
    elif [ -f "entries/$skin/skin.pss" ]; then
        base="entries/$skin"
    else
        echo "$dir/entry.pcat: error: no skin $skin to check it over"
        return 1
    fi
    mkdir -p "$tmp/$id/$skin"
    cp -r "$base" "$tmp/$id/$skin/skin"
    mkdir -p "$tmp/$id/$skin/skin/variants"
    (cd "$dir/$skin" && tar cf - .) | tar xf - -C "$tmp/$id/$skin/skin/variants"
    for f in "$dir/$skin"/*.pss; do
        [ -f "$f" ] || continue
        found=1
        run_exe "$skin_check" "$tmp/$id/$skin/skin/variants/$(basename "$f")" ||
            bad=1
    done
    if [ "$found" = 0 ]; then
        echo "$dir/$skin: error: a variant has a .pss"
        bad=1
    fi
    return $bad
}

# Every skin, variant and add-on through paradise's skin-check, drafts as
# well as entries. The tool says what they are, so one it accepts is never
# skipped here. A variant is checked over each skin it's for, as
# check_variant does; an add-on's .pxt over every skin in paradise-skins.
check_entries()
{
    local failed=0 dir id kind base tmp skin from
    local skin_check="$PWD/../paradise/out/$platform-debug/skin-check$exe"

    make --no-print-directory "${make_flags[@]}" -C ../paradise/src \
        PLATFORM="$platform" CONFIG=debug \
        "../out/$platform-debug/skin-check$exe"
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' RETURN
    index_tool --list | tr -d '\r' | sed 's/^/entries /' > "$tmp/list" ||
        return 1
    if [ -d drafts ]; then
        index_tool --list --drafts | tr -d '\r' | sed 's/^/drafts /' \
            >> "$tmp/list" || return 1
    fi
    while read -r from id kind base <&3; do
        dir=$from/$id
        case "$kind" in
        skin)
            echo "== $dir"
            run_exe "$skin_check" "$dir" || failed=1
            ;;
        variant)
            echo "== $dir"
            for skin in $base; do
                check_variant "$id" "$dir" "$skin" "$tmp" || failed=1
            done
            ;;
        addon)
            # One add-on for every skin: skin-check puts its .pxt on each
            # of paradise-skins'.
            echo "== $dir"
            run_exe "$skin_check" --skins "$PWD/../paradise-skins" \
                "$dir/$id.pxt" || failed=1
            ;;
        *)
            echo "$dir/entry.pcat: error: kind '$kind' isn't one this script checks"
            failed=1
            ;;
        esac
    done 3< "$tmp/list"
    return $failed
}

# index.pcat, when there is one, against catalog.pub, and against the
# entries it was made from. A commit that brings in a new index.pcat is
# checked against the files of its parent, the commit the index names; a
# commit that leaves it alone, like a merged PR before xo builds the next,
# has nothing new to check but the signature.
check_index()
{
    local sign="$PWD/../xo-app/out/$platform-debug/tools/sign$exe"
    local parent tmp seq prev

    if [ ! -f index.pcat ]; then
        echo "no index.pcat yet"
        return 0
    fi
    if [ ! -f catalog.pub ] || [ ! -f index.pcat.sig ]; then
        echo "index.pcat: error: needs catalog.pub and index.pcat.sig beside it"
        return 1
    fi
    run_exe "$sign" verify catalog.pub index.pcat || return 1
    if ! git rev-parse -q --verify HEAD~1 > /dev/null; then
        echo "no parent commit, so no entries to build index.pcat from again"
        return 0
    fi
    if git diff --quiet HEAD~1 HEAD -- index.pcat; then
        echo "index.pcat is the parent's"
        return 0
    fi
    parent=$(git rev-parse HEAD~1)
    seq=$(sed -n 's/^sequence \([0-9][0-9]*\).*/\1/p' index.pcat | head -n 1)
    prev=$(sequence_at HEAD~1) || return 1
    if [ "$seq" != "$((prev + 1))" ]; then
        echo "index.pcat: error: sequence $seq doesn't follow the parent's $prev"
        return 1
    fi
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' RETURN
    mkdir "$tmp/repo"
    { git archive "$parent" entries 2> /dev/null | tar xf - -C "$tmp/repo"; } ||
        true
    cp index.pcat "$tmp/repo/"
    index_tool --verify --root "$tmp/repo" --skins "$PWD/../paradise-skins" \
        --commit "$parent"
}

config=debug
for arg in "$@"; do
    case "$arg" in
    win32 | --serial) ;;
    debug | release | test-release | asan | tsan) config="$arg" ;;
    test)
        # No sanitizers for the mingw target, so Windows runs only test.
        if [ "$platform" = win32 ]; then
            make_cfg test
            run_tests test
            exit 0
        fi
        for c in test asan tsan test-release; do
            echo "== $c"
            make_cfg "$c"
            run_tests "$c"
        done
        exit 0
        ;;
    index)
        # The index names the commit the files are at, so they have to be at
        # it: nothing changed, nothing new, and nothing git ignores, which
        # would be in the index and not in the commit.
        if [ -n "$(git status --porcelain --untracked-files=all --ignored -- entries)" ]; then
            echo "entries has changes, files that aren't committed, or files git ignores" >&2
            exit 1
        fi
        need_display "$@"
        make_cfg debug
        index_tool --sequence "$(next_sequence)"
        exit 0
        ;;
    check)
        need_display "$@"
        make_cfg debug
        index_tool --check --sequence "$(next_sequence)"
        if [ -d drafts ]; then
            index_tool --check --drafts --sequence "$(next_sequence)"
        fi
        # Wine gets the index check alone: skin-check and the signature are for
        # Linux.
        if [ "$platform" = linux ]; then
            check_entries
            check_index
        fi
        exit 0
        ;;
    clean)
        rm -rf out
        exit 0
        ;;
    format | format-check)
        exec make --no-print-directory -C src PLATFORM=linux "$arg"
        ;;
    *)
        echo "unknown argument: $arg" >&2
        exit 1
        ;;
    esac
done

make_cfg "$config"
case "$config" in
test-release | asan | tsan) run_tests "$config" ;;
esac
