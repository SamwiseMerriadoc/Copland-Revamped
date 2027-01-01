# patch_source: readable source for the patched machine code

`../stage4b.c` patches code inside Apple's Copland D11E4 libraries. Where our code is there only as machine words in
a C array, this folder holds it as assembly source with comments. `check.sh` proves that the source and the array
are the same, byte for byte. The patcher still uses the arrays; these files are not part of the build.

`COVERAGE.md` lists every operation of the patcher and where its source is. `SMALL_PATCHES.md` lists the patches of
one or two instructions.

## How to run it

    ./check.sh                          # every .S file here
    ./check.sh --file some_name.S       # one file

It needs the cross binutils (`powerpc64-linux-gnu-`, `m68k-linux-gnu-`; other prefixes: `PPC_PREFIX`,
`M68K_PREFIX`; without `powerpc64-linux-gnu-as` the PowerPC prefix is `powerpc-linux-gnu-`, as on Ubuntu) and a
host C compiler (`CC`, default `cc`). Exit status: 0 all match, 1 something failed, 77 nothing was checked because
the cross binutils are missing.

A pass says only that a block matches its array. It does not say that every array has a block. BASE changes the
bytes only where the code branches to an offset outside the block (`SYM`), so only there is a wrong BASE caught.

## Format of a .S file

A file has a preamble (comments, `.set` constants, macros) and one or more blocks of three kinds: `# ARRAY`
(below), `# TABLE` and `# BUILT`. The preamble is put in front of every block, and each block is assembled on its
own, so a label cannot be used across blocks.

An ARRAY block starts with a marker line and runs to the next marker or the end of the file:

    # ARRAY <name> IN <function or -> FILE <file> BASE <hex code offset> CPU ppc|m68k [PART <first byte> <byte count>]

- `<name>`: the C array. `name@2` means the second array of that name in the function.
- `IN -`: an array at file scope. `IN some_function`: the array inside that function.
- `FILE`: relative to `tools/host/goldenpatch`.
- `BASE`: the code offset where the first byte of the block lands.
- `PART`: only these bytes of the array are covered by the block.

Two more lines may be used in a block or in the preamble:

- `# SYM NAME=0x1234`: a code offset outside the block, so that a branch can say `b NAME`.
- `# LET name=0x1234`: a value for a C variable used in the initializer (one that is only known when the patcher
  runs). The words that depend on it are compared with this value.

Every comment in a file starts with `#` at the start of the line, or after an instruction for PowerPC. In 68K files
a comment after an instruction starts with `|`.

## Tables of single words: `# TABLE`

For tables of `struct ch_word_patch {off, old_w, new_w}` (and the two tables in `golden_b2s.c` and
`golden_prepatches.c`):

    # TABLE <name> IN <function or -> FILE <file> BASE <hex code offset> CPU ppc [WORDS <first entry> <count>]

The block is assembled at `BASE`. Each assembled word must have a row at its offset whose `new_w` is that word. The
old words are Apple's and are never written down. Words that are not ours are left out with one of these lines:

- `# GAP <n>`: n words that stay as they are. The table may have no row there, or only a row with `new_w == old_w`.
- `# MOVED <n> [FROM 0x<off>]`: n words that are Apple's code in another place. The table must have rows there; their
  value is not reproduced. With `FROM`, `new_w` must equal the `old_w` of the rows from that offset on.

Without `WORDS`, rows outside the block are left to the file's other blocks of the same table, and every changed row
must be in one of them. With `WORDS`, only those entries (counted from 0) are looked at, and all their changed words
must be in the block. The `golden_*` tables need `WORDS <entry> 1`: for `golden_b2s.c` the offsets count from the
start of the entry's byte pattern (use `BASE 0x0`), for `golden_prepatches.c` they are the table's file offsets.

## Code that the C program builds: `# BUILT`

For code that has no array, because a C function puts it together word by word:

    # BUILT <name> IN <C function> FILE <file> BASE <hex code offset> CPU ppc|m68k SHA256 <hash>

`<name>` is any name for the piece. The block is assembled and the SHA-256 of its bytes is compared with `<hash>`.
`SYM` lines work as above. Values the patcher only knows when it runs (the base, TOC offsets) get fixed example
values; state them in the block or the file's header.

The hash must come from the real C code, never from the assembly: make a small program outside the repository that
does `#include "stage4b.c"`, calls the function with the example values, and writes the bytes; then compare byte for
byte (`PATCH_SOURCE_KEEP=<directory> ./check.sh --file X.S` keeps the assembled bytes there) and only then record
`sha256sum` of the C program's bytes.

A BUILT block may leave out words that are Apple's, with the same `# GAP <n>` and `# MOVED <n> [FROM 0x<off>]`
lines as a table. Each left-out word is assembled as zero, and `<hash>` is the SHA-256 of the C program's bytes with
exactly those words set to zero. Describe in plain words what each left-out run does and where it comes from. Such a
pass proves that every word written in the block is the word the C program built at that place. It proves nothing
about the left-out words, not even that they are Apple's or that `FROM` is right: check.sh has no copy of Apple's
file.

What a BUILT pass proves: the source still assembles to the recorded bytes, and the named function exists. What it
does not prove: that `stage4b.c` still builds those bytes. check.sh does not run the builder, so a change of the C
function needs a new comparison by hand. It also proves nothing about other values than the example ones.

## A word that the patcher fills in

Where the array has a 0, or a branch with no target, because the C code writes the word later, write the same value
and say what goes there:

    .long   0x00000000      # filled in by the patcher: b code+0xFC

## How to add one

1. Print the array as a starting point (`-` for a file-scope array):

       ./check.sh --dump sp_words - stage4b.c 0x918 ppc

   If the initializer uses a variable of the function, give it a value (`slot_disp=0x540`), and write the same
   `# LET` line in the block.

2. Find the base offset and the filled-in words in the C function that uses the array.
3. Write the file: a header (operation name, fault number if there is one, file changed, what was wrong, what the
   code does, registers and stack frame), labels, `.set` names for offsets, a comment for each step. Take facts
   only from the C code and its comments; say so where something is not known.
4. Run `./check.sh --file your_file.S`.

Do not copy Apple's instructions into these files. The one exception is a single replaced instruction that our code
has to carry out again.

`systemprocess_one_finder.S` (appended code, filled-in words) and `quickdrawtext_narrow_glyphs.S` (one array split
into several routines with `PART`) are the examples to follow.
