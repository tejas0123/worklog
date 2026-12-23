# The `worklog.dat` file format (version 1)

The whole database is **one text file**. It is meant to be readable in any
editor, diffable in git, and byte-for-byte identical whether it was written
on Windows or Linux.

## Encoding rules

| Rule          | Detail                                                        |
|---------------|---------------------------------------------------------------|
| Encoding      | UTF-8 (a leading byte order mark is tolerated when reading).  |
| Line endings  | Always written as LF. CRLF is tolerated when reading.         |
| Records       | One record per line.                                          |
| Fields        | Separated by a single TAB character.                          |
| Dates         | `YYYY-MM-DD`. An empty field means "no date".                 |
| Flags         | `0` or `1`.                                                   |

### Escaping

A field never contains a raw TAB, LF or CR. Inside a field:

| Written | Meaning        |
|---------|----------------|
| `\\`    | backslash      |
| `\t`    | tab            |
| `\n`    | line feed      |
| `\r`    | carriage return|

Any other backslash sequence, or a backslash at the end of a field, makes the
file corrupt. All other bytes (including non-ASCII UTF-8) are stored as is.

## File layout

```
#worklog v1                      <- header, must be the first line
M	next_todo	4                <- meta records
T	...                          <- tickets
L	...                          <- log entries
D	...                          <- TODOs
```

After the header, blank lines and lines starting with `#` are ignored, so you
may annotate the file by hand (a rewrite by the program drops the comments).

A file whose header says a version **newer** than this program understands is
refused with a clear message instead of being misread.

## Records

Every record starts with a one-letter tag. The number of fields is exact.

### `M` meta (3 fields)

`M  key  value`

| Key         | Value                                                    |
|-------------|----------------------------------------------------------|
| `next_todo` | The ID the next TODO will get. Keeps IDs from being reused after the newest TODO is deleted. |

Unknown keys are ignored (room for future additions).

### `T` ticket (10 fields)

`T  id  summary  epic  status  assignee  reporter  created  updated  resolved`

* `id` — e.g. `ISW-95080`: letters, digits or `_`, a hyphen, then digits.
  Unique, compared case-insensitively.
* `status` — `open`, `in-progress`, `done` or `canceled`.
* `created`, `updated` — required dates. `resolved` — optional.
* `epic`, `assignee`, `reporter` may be empty.

### `L` log entry (7 fields)

`L  date  mood  achievement  note  text  tickets`

* `mood` — 1 to 5.
* `achievement` — `1` if the entry is an achievement, then `note` says what.
* `tickets` — linked ticket IDs separated by commas (empty if none).

Several entries may share a date; their order in the file is the order they
were logged.

### `D` TODO (7 fields)

`D  id  done  created  due  ticket  text`

* `id` — positive integer, unique, never reused.
* `due` — optional date. `ticket` — optional linked ticket ID.

## Example

Tabs are shown here as `→`:

```
#worklog v1
M→next_todo→3
T→ISW-95080→Fix the login page→Auth→in-progress→alice→bob→2026-12-01→2026-12-23→
L→2026-12-23→4→1→Shipped the fix→Fixed the redirect loop.\nAdded a test.→ISW-95080
D→1→0→2026-12-23→2026-12-24→ISW-95080→Write release notes
D→2→1→2026-12-22→→→Book the review meeting
```

## Saving

1. The new content is written to `worklog.dat.tmp` and flushed to disk.
2. The previous `worklog.dat` is copied to `worklog.dat.bak` (one generation).
3. The temporary file is renamed over `worklog.dat` (an atomic replace).

If anything fails the original file is left untouched.
