# paradise-plugins

The online catalog for paradise: theme packs and plugins from people other than the paradise repo, and the tool that indexes them. paradise only looks at it when the user switches Online catalog on.

Nothing here runs inside paradise. Entries are data - skins, variants, and add-ons that draw over a skin - and the index lists every file in them with its SHA-512. xo merges, builds the index and signs it on her own machine. The key never goes near CI.

## Layout

```
entries/<id>/entry.txt
entries/<id>/...         the entry's files, as they install
drafts/<id>/...          entries not published yet, which the index never reads
index.txt
index.txt.sig
catalog.pub              the public key the index is signed with
```

The folder name is the id: lowercase letters, digits, `-` and `_`, starting with a letter or digit, 48 bytes at most, and not a name Windows keeps for itself (`con`, `nul`, `com1` and so on). It can't be the id of a skin paradise ships (the folders in paradise-skins, compared without regard to case).

File and folder names in an entry are letters, digits, `.`, `_` and `-`, up to 64 bytes each, 160 for the whole path, 8 folders deep. Nothing starts or ends with a dot, nothing is a name Windows keeps for itself (`con`, `nul`, `com1` and so on), and no two differ only in case. No links. `entry.txt` isn't part of what installs and isn't listed in the index.

## entry.txt

The same line format as index.txt, so the same reader does both.

```
paradise_entry 1
kind skin                 // skin, variant or addon
name "Night Shift"
version 3                 // a whole number, up by one per change
author "someone"          // the credit CC BY-SA asks for
for paradise              // variants and add-ons only: the skins they're for
paradise 1.2.0            // the oldest paradise it works on
skin_language 1           // the skin language's version it's written in
```

All of them once, in any order. `for` is required for a variant and an add-on and refused on a skin. It names one skin or more, by id, each once: `for paradise paradise-phone`. `skin_language` is required for every kind, add-ons too, since they are written in it. `paradise` is major.minor.patch with minor and patch under 100. `name` is 80 bytes at most and `author` 120, UTF-8, no control characters. Any other line is refused.

A skin has a `skin.pss`. A variant's files go in a folder for each skin `for` names, `entries/<id>/<skin>/`, holding what goes in that skin's `variants/` folder, and nothing goes outside them. paradise puts them in `variants/<skin>/` in its data folder, and a file a variant names under `variants/` is looked for there, so a variant's `variants/dusk/frame.png` is `entries/<id>/<skin>/dusk/frame.png` here. `check` puts each folder in its skin's `variants/` folder and checks every `.pss` at its top over that skin, and there has to be one.

An add-on's files go in a folder for each skin `for` names the same way, `entries/<id>/<skin>/`, each with an `addon.txt` at its top, and paradise puts them in `addons/<id>/<skin>/` in its data folder. `check` runs skin-check on each of those folders. paradise doesn't put add-ons on its skins right now, so skin-check only warns that it didn't check them.

## index.txt

```
paradise_index 1
sequence 12
commit 3f2c9a0d5b7e41c8a6d2f19e0b4c7a85d3e6f1b2

entry night-shift {
    kind skin
    name "Night Shift"
    version 3
    author "someone"
    paradise 1.2.0
    skin_language 1
    file images/frame.png 5678 <128 hex digits, the SHA-512>
    file skin.pss 1234 <128 hex digits>
}
```

The same line format again. The first line is the version, the second the sequence number and the third the commit the files are at, in that order. Then a block per entry, sorted by id, with the entry's fields and a `file` line per file: path from the entry's folder, size in bytes and SHA-512 in lowercase hex. Files are sorted by path. `for` and `skin_language` are there when the entry has them. `name` and `author` are quoted, with `\"` and `\\` as the only escapes; everything else is a bare word. With no entries there are the three lines and nothing after.

The sequence number is one above the one in the index.txt already in the repo, or 1 if there isn't one. A previous index.txt the tool can't read is an error rather than a restart at 1.

A client fetches each file by its raw URL at that commit, so the commit is the one the files are at, which is the one before the commit that adds index.txt.

## Building the index

paradise-plugins builds on `../xo-app` and checks ids against `../paradise-skins`, the way paradise builds on `../xo-app`. Skins, variants and add-ons are checked with skin-check from `../paradise`, so all four sit beside each other.

```
build-win32.cmd test       build and run the tests
build-win32.cmd index      write index.txt
build-win32.cmd check      the same, writing nothing
build-win32.cmd format-check
```

`build-linux.bash` takes the same words, `win32` for a cross-build run under Wine, and `check` there also runs every skin, variant and add-on through skin-check. `check` does all of it for `drafts/` too, as if they were entries; `index` never looks there. `test` on Linux runs asan, tsan and test-release as well. Like every xo-app program the tool wants a display; `build-linux.bash` puts one up with `xvfb-desktop` when there isn't one.

Both scripts compile in parallel, a job to each CPU. `--serial` in the arguments, or `XA_JOBS=1` in the environment, builds one file at a time; `XA_JOBS=N` sets the count.

`index` refuses to run with anything under `entries/` that's changed, new, or ignored by git, since the index names a commit and the files have to be at it, and an ignored `Thumbs.db` would be in the index and not in the commit. The sequence number it passes with `--sequence` is one above the one in HEAD's index.txt, not the working copy's, so running it twice before committing gives the same index twice. The tool itself (`catalog-index`, in `out/<platform>-debug/`) reads the commit from `.git`, or from `--commit`. It prints each problem as `PATH:LINE: error: WHAT` and exits 1, writing nothing. Options are `--check`, `--verify`, `--list` (each entry's id, kind and skin, which `check` reads to decide what to run skin-check on), `--drafts` (read `drafts/` in place of `entries/`, with `--check` or `--list` only), `--root`, `--skins`, `--commit`, `--sequence` and `--max-total`.

It refuses:

- an id that's a shipped skin's
- an entry.txt that is missing or wrong, a skin with no skin.pss, an add-on with a skin's folder that has no addon.txt, an entry with no files
- a font with no `OFL.txt` that isn't empty in its own folder. A font is a file named `.ttf`, `.otf`, `.ttc`, `.woff` or `.woff2`, or one that starts like one (`00 01 00 00`, `OTTO`, `ttcf`, `true`, `wOFF`, `wOF2`), since a skin's `@font` loads any file name
- files that come to more than 1 GiB all together
- any name above that won't do

All problems are listed, not just the first.

## Signing

The tool never touches a key. Signing is xo-app's `sign`, built with xo-app (`xo-app/out/<platform>-debug/tools/sign`), on the machine that has the secret key:

```
sign sign SECRET index.txt      writes index.txt.sig
sign verify PUBLIC index.txt
```

Then commit index.txt and index.txt.sig together. CI, when there's an index.txt, checks the signature against `catalog.pub` and fails without one. When the commit brings in a new index.txt it also builds the index again from the entries of the parent commit with `catalog-index --verify`, and wants the same text, with the parent as its commit and a sequence one above the parent's index.txt. A commit that leaves index.txt alone, a merged PR for one, only gets the signature check. `.gitattributes` leaves `entries/`, index.txt and the signature alone, with no line ending changes, because what's hashed and signed is those exact bytes.

## Licence

Every entry is CC BY-SA 4.0, the same as paradise-skins, licensed in by its author and credited in `author`. Nothing is assigned. The one exception is a font under the SIL OFL, which comes with its `OFL.txt` beside it; a font with no `OFL.txt` is refused, which is how one under another licence is caught. LICENSE is the CC BY-SA 4.0 text.

Send an entry as a PR.

## Warnings

- An add-on only draws over a skin. Plugins that do more than that are built into paradise and aren't in the catalog.
- The line reader in `src/lines.c` is a copy of paradise's `src/lines.c` that also refuses control characters.
