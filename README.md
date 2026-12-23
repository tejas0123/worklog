# worklog

A small command-line **work log and ticket tracker**, written in plain C11.
It replaces the spreadsheet you keep for stand-ups and performance reviews:
log what you did every day, track your Jira tickets, keep a TODO list, and
export a "brag document" of everything you achieved.

It is also a **teaching codebase**: about 6,000 lines of C written to be read,
in the style of the Linux kernel (see [Code style](#code-style)), with a test
suite of about 3,000 lines. A [reading guide](#reading-guide) at
the end tells you in which order to read the source.

* One portable, human-readable data file (`worklog.dat`), identical on Windows
  and Linux, safe to copy between machines. See [docs/FORMAT.md](docs/FORMAT.md).
* No dependencies beyond a C11 compiler. All OS-specific code is in
  `src/platform.c`.
* Atomic saves with a `.bak` of the previous version; never overwrites a data
  file it cannot parse.

## Quick start

```console
$ make                                  # Linux; see "Building" for Windows
$ build/worklog ticket add ISW-95080 Fix the login page --epic Auth
Added ticket ISW-95080.
$ build/worklog log add --mood 4 --ticket ISW-95080 Fixed the redirect loop
Logged entry #1.
$ build/worklog view
== Wednesday 2026-12-23 ==
  #1   mood 4/5
      Fixed the redirect loop
      Tickets: ISW-95080
```

Run `worklog` with no arguments for an interactive menu, or `--help` after any
command for its options.

## Usage

### Where the data lives

The data file is chosen by, in order: `--file FILE`, the `WORKLOG_FILE`
environment variable, then `./worklog.dat`. Put it in a synced folder (or a
git repository: the format diffs well) and point `WORKLOG_FILE` at it.

### Tickets

```console
$ worklog ticket add ISW-95081 "Dark mode" --epic UI --status in-progress \
                     --assignee alice --reporter bob
$ worklog ticket edit ISW-95081 --status done      # resolved date = today
$ worklog ticket edit ISW-95081 --status done --resolved 2026-12-01
$ worklog ticket ls                                # all, sorted by ID
$ worklog ticket ls --status in-progress --epic Auth --search login
$ worklog ticket show ISW-95081
$ worklog ticket rm ISW-95081
```

Statuses are `open`, `in-progress`, `done`, `canceled`. Closing a ticket
records the resolution date; reopening clears it. `created` and `updated` are
maintained for you. IDs are case-insensitive and stored upper-case.

### Daily log

Several entries per day are fine, and you can back-fill any date.

```console
$ worklog log add --mood 5 --achievement "Cut p99 latency by 40%" \
                  --ticket ISW-100 --ticket ISW-101 Rewrote the cache layer
$ worklog log add --date 2026-12-22 Reviewed three PRs      # quotes optional
$ worklog log rm 3                                          # entry number from `view`
```

`--mood` is 1 (awful) to 5 (great), default 3. An entry with `--achievement`
is flagged and shows up in the brag document. Linked tickets need not exist in
the tracker yet (you get a note).

### TODOs

```console
$ worklog todo add Write release notes --due 2026-12-24 --ticket ISW-95080
$ worklog todo ls            # open items; overdue dates in red
$ worklog todo ls --all
$ worklog todo done 3
$ worklog todo rm 3
$ worklog todo carry         # start of day: move unfinished items to today
```

TODO numbers are never reused. `todo carry` moves *all* unfinished items from
earlier days to today (not only yesterday's, so a weekend does not strand
them) and is safe to run twice.

### Looking back

```console
$ worklog view                     # today
$ worklog view 2026-12-22          # one day
$ worklog view --week              # Monday-Sunday containing today
$ worklog view 2026-12-01 --week   # ... or containing that date
$ worklog view --month 2026-11
$ worklog summary
```

`summary` shows tickets by status and epic, tickets resolved per month, days
logged, achievements and your current streak (consecutive logged days ending
today, or yesterday if you have not logged yet today).

### Exporting and importing

```console
$ worklog export brag review.md    # resolved tickets + achievements, by epic and month
$ worklog export csv tickets.csv   # '-' writes to stdout
$ worklog import jira-export.csv   # '-' reads from stdin
```

Import finds columns by header name (`Issue key`, `Summary`, `Status`,
`Assignee`, `Reporter`, `Created`, `Resolved`, `Custom field (Epic Link)`, ...),
understands Jira's date formats (`21/Mar/24 10:15 AM`), maps statuses such as
"In Review" or "Won't Do" onto the four we have, skips bad rows (reporting the
first), and **updates** tickets that already exist, so you can re-import a
fresh export whenever you like.

### Exit status

| Code | Meaning                    |
|------|----------------------------|
| 0    | success                    |
| 1    | failure (I/O and the like) |
| 2    | usage error                |
| 3    | not found (ticket, TODO, file) |
| 4    | corrupt data file          |
| 5    | out of memory              |
| 6    | already exists             |

Colour is used only when stdout is a terminal and `NO_COLOR` is unset
(`--no-color` also turns it off).

## Building

You need a C11 compiler. Nothing else.

### Linux / macOS

```console
$ make                    # builds build/worklog
$ make test               # unit tests + end-to-end script
$ sudo make install       # optional; PREFIX=/usr/local by default
```

### Windows with MinGW-w64

Install MinGW-w64 (for example the [WinLibs](https://winlibs.com/) or MSYS2
packages), check `gcc --version` in a console, then:

```bat
build_windows.bat          :: builds build-win\worklog.exe
build_windows.bat test     :: ... and runs the unit and end-to-end tests
```

### Windows with Visual Studio (MSVC) or any CMake setup

```bat
cmake -S . -B build-cmake
cmake --build build-cmake --config Release
ctest --test-dir build-cmake -C Release --output-on-failure
```

The binary is `build-cmake\Release\worklog.exe`. MSVC reports a few
"non-constant aggregate initializer" warnings (they are valid C99/C11) on
older versions; VS 2019 16.8 and later build with `/std:c11`.

### Cross-compiling for Windows from Linux

```console
$ sudo apt install gcc-mingw-w64-x86-64
$ make windows            # build-win/worklog.exe, statically linked
```

### Checks

| Target            | What it does                                              |
|-------------------|-----------------------------------------------------------|
| `make test`       | unit tests, then `tests/e2e.sh` against the real binary   |
| `make asan`       | the same, built with AddressSanitizer and UBSan           |
| `make valgrind`   | unit tests and the CLI under `valgrind --leak-check=full` |
| `make style-check`| `clang-format --dry-run --Werror` over all sources        |
| `make format`     | reformat the sources with the kernel-derived style        |
| `make check`      | style-check, test, asan and valgrind together             |

The code compiles warning-free with
`-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wstrict-prototypes -Werror`.
On Windows, `tests\e2e.bat` is the batch twin of `tests/e2e.sh`
(`set WL=build-win\worklog.exe` then `tests\e2e.bat`).

## Tests

* **Unit tests** (`tests/`, about 100 cases) use a 100-line harness of our own
  (`tests/test.h`): `ASSERT_EQ`, `ASSERT_STR_EQ`, a NULL-terminated array per
  suite, a pass/fail summary. No frameworks.
* **Out-of-memory tests.** Every allocation goes through `mem_alloc()`,
  `mem_realloc()` or `str_dup()`, which honour a test hook. The tests "sweep"
  an operation: fail allocation 1, then 2, then 3 ... until it succeeds,
  asserting that every failure is `-ENOMEM` and, under ASan/valgrind, that
  nothing leaks. This covers constructors, load, save, CSV import, every
  report and a whole CLI command.
* **End-to-end** (`tests/e2e.sh`, about 160 checks) drives the real binary against a
  temporary data file: command behaviour and exit codes, CRLF input, corrupt
  and missing files, CSV round trips, copying the data file, colour off when
  piped, the interactive menu. The same script runs under ASan and valgrind.

## Code style

The code follows the Linux kernel's `Documentation/process/coding-style.rst`
as closely as makes sense outside a kernel: 8-column tabs, 80 columns, K&R
braces (function definitions excepted), no braces around single statements,
`snake_case`, a module prefix on public functions (`ticket_add()`,
`store_load()`), no typedefs for structs, `goto out_free;` cleanup, and
kernel-doc comments (`/** ... */` with `Return:`) on every public function.
`.clang-format` is a trimmed copy of the kernel's, and `.editorconfig` tells
your editor the same.

Conventions worth knowing before you read:

* Functions return `0` or a negative errno (`-ENOMEM`, `-EINVAL`, `-ENOENT`,
  `-EBADMSG` for a corrupt file).
* Every public function documents **ownership**: "borrowed" arguments stay the
  caller's; constructors such as `ticket_new()` copy their inputs; `*_add()`
  functions *always* consume the record they are given, even on failure, so a
  caller has one cleanup rule.
* `const` wherever possible, `static` for everything file-local.

## Known limitations

* No file locking: if two `worklog` processes save at the same moment, the
  last one wins. (Each save is still atomic.)
* Log entries have no stable ID; they are numbered by position (`#N` in
  `view`), and deleting one renumbers the later ones.
* Weekday and month names are English only.
* The unit-test output file names (`tests_tmp_*`) are created in the current
  directory.

## Reading guide

Read in this order; each step only uses what came before it. File sizes are
given so you can budget your time.

1. **`include/util.h` then `src/util.c`** (~700 lines): the vocabulary of the
   whole program: the allocation wrappers and their test hook, the dynamic
   array `struct vec` (doubling growth, overflow check), the string builder
   `struct sb`, escaping, and strict number parsing. Notice the kernel-doc
   comments and how every function states who owns what.
2. **`include/date.h`, `src/date.c`** (~300): pure calendar arithmetic with no
   `time.h` involvement; the Hinnant day-count algorithms are worth a slow read.
3. **`include/ticket.h`, `worklog.h`, `todo.h`** and their `.c` files
   (~1,000): the three record types. Compare the three `*_new()` constructors
   (validate first, allocate, one cleanup path), `ticket_edit()` (copy
   everything before changing anything, so out-of-memory cannot corrupt a
   ticket) and `todo_carry()`.
4. **`include/store.h`, `src/store.c`, `docs/FORMAT.md`** (~600): the file
   format, parsing with line-numbered errors, and the atomic save
   (`write_tmp`, `copy_file`, `platform_replace_file`). `store_save()` is the
   canonical example of the `goto out_free;` idiom.
5. **`include/platform.h`, `src/platform.c`** (~300): the only place with
   `#ifdef _WIN32`; read both halves side by side to see which OS differences
   are real (atomic rename, UTF-8 arguments and paths, console colour).
6. **`src/csv.c`** (~350): an RFC 4180 reader, the writer, and the Jira import
   with column aliases and tolerant value mapping.
7. **`include/report.h`, `src/report.c`** (~1,100): small table printer that
   aligns UTF-8 and colours after padding; statistics kept apart from
   printing (`summary_compute()`); the brag document.
8. **`include/cli.h`, `src/cli.c`, `src/commands.c`, `src/menu.c`** (~1,700):
   how the pieces become a program. Start with the `struct cmd` table at the
   bottom of `commands.c`, then one handler (`cmd_ticket_add()`), then
   `args_parse()` in `cli.c`. The menu is short because it only builds command
   lines and reuses everything above.
9. **`src/main.c`**: a dozen lines.
10. **The tests**, in this order: `tests/test.h` and `tests/test_main.c` (the
    whole harness), `test_util.c`, `test_ticket.c` (see the out-of-memory
    sweep at the end), `test_store.c` (golden file layout, corrupt files),
    `test_report.c` (exact output), `test_cli.c`, then `tests/e2e.sh`.

Good first exercises: add a `ticket ls --assignee` filter (touch
`struct ticket_filter`, `ticket_match()` and the `ticket ls` options table
entry, then add a test next to `test_select_filters_and_sorts`); or add a
`mood` average to `summary_compute()`.
