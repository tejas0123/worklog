#!/bin/sh
# End-to-end test: runs the real binary against a temporary data file.
#
#   WL=build/worklog sh tests/e2e.sh
#
# WL may be a whole command line (for example "valgrind -q build/worklog"),
# so it is deliberately expanded without quotes below.

WL=${WL:-build/worklog}
TODAY=2026-12-23
DIR=$(mktemp -d "${TMPDIR:-/tmp}/worklog-e2e.XXXXXX") || exit 1
trap 'rm -rf "$DIR"' EXIT INT TERM

WORKLOG_FILE=$DIR/test.dat
export WORKLOG_FILE
unset NO_COLOR

checks=0
failed=0

# Run worklog with a fixed "today"; sets $out, $err and $code.
run() {
	out=$($WL --today "$TODAY" "$@" 2>"$DIR/err")
	code=$?
	err=$(cat "$DIR/err")
}

fail() {
	failed=$((failed + 1))
	printf 'FAIL: %s\n' "$1"
	printf '  command: worklog %s\n' "$cmdline"
	printf '  exit: %s\n  stdout: %s\n  stderr: %s\n' "$code" "$out" "$err"
}

# ok "description" args...   expects exit status 0
ok() {
	desc=$1; shift; cmdline="$*"; checks=$((checks + 1))
	run "$@"
	[ "$code" -eq 0 ] || fail "$desc"
}

# status N "description" args...   expects exit status N
status() {
	want=$1; desc=$2; shift 2; cmdline="$*"; checks=$((checks + 1))
	run "$@"
	[ "$code" -eq "$want" ] || fail "$desc (wanted exit $want)"
}

# has "text"   expects the last stdout to contain the text
has() {
	checks=$((checks + 1))
	printf '%s\n' "$out" | grep -qF -- "$1" || fail "stdout lacks: $1"
}

# lacks "text"   expects the last stdout NOT to contain the text
lacks() {
	checks=$((checks + 1))
	printf '%s\n' "$out" | grep -qF -- "$1" && fail "stdout has: $1"
}

# errhas "text"   expects the last stderr to contain the text
errhas() {
	checks=$((checks + 1))
	printf '%s\n' "$err" | grep -qF -- "$1" || fail "stderr lacks: $1"
}

# --- help and version -------------------------------------------------------
ok "version" --version;                 has "worklog 1."
ok "top-level help" --help;             has "Commands:"
ok "ticket group help" ticket --help;   has "add"
ok "leaf help" ticket add --help;       has "--epic"
ok "help after command" log add -h;     has "--achievement"
status 2 "no subcommand" ticket;        errhas "a command is required"
status 2 "unknown command" frobnicate;  errhas "unknown command"
status 2 "unknown option" ticket ls --bogus; errhas "unknown option"

# --- tickets ------------------------------------------------------------------
ok "add ticket" ticket add ISW-95080 Fix the login page \
	--epic Auth --assignee alice --reporter bob;      has "Added ticket ISW-95080"
ok "add second" ticket add isw-95081 "Dark mode" --epic UI \
	--status in-progress;                              has "ISW-95081"
ok "add third" ticket add ISW-95082 "Cache layer" --epic auth;
status 6 "duplicate id" ticket add ISW-95080 again;    errhas "already exists"
status 2 "bad id" ticket add nonsense "x";             errhas "invalid ticket ID"
status 2 "bad status" ticket add ISW-1 x --status maybe; errhas "invalid status"
ok "list" ticket ls;                  has "ISW-95080"; has "3 tickets"
ok "filter status" ticket ls --status in-progress;     has "ISW-95081"; lacks "ISW-95080"
ok "filter epic ignores case" ticket ls --epic AUTH;   has "ISW-95082"; lacks "ISW-95081"
ok "search" ticket ls --search dark;                   has "ISW-95081"; lacks "ISW-95082"
ok "search no match" ticket ls --search zzzz;          has "No tickets found"
ok "show" ticket show ISW-95080;                       has "Fix the login page"
status 3 "show missing" ticket show ISW-1;             errhas "no such ticket"
ok "edit status closes" ticket edit ISW-95080 --status done
ok "resolved date set" ticket show ISW-95080;          has "Resolved    2026-12-23"
ok "reopen clears" ticket edit ISW-95080 --status open
ok "resolved cleared" ticket show ISW-95080;           lacks "2026-12-23  "
ok "close again" ticket edit ISW-95080 --status done --resolved 2026-11-30
ok "explicit resolved" ticket show ISW-95080;          has "Resolved    2026-11-30"
status 2 "edit nothing" ticket edit ISW-95080;         errhas "nothing to change"
status 3 "edit missing" ticket edit ISW-9 --epic x;    errhas "no such ticket"
ok "rm" ticket rm ISW-95082;                           has "Removed"
status 3 "rm missing" ticket rm ISW-95082

# --- log entries and views -------------------------------------------------------
ok "log today" log add --mood 4 --achievement "Shipped login fix" \
	--ticket isw-95080 Fixed the redirect loop
ok "log same day again" log add standup notes
ok "log other day" log add --date 2026-12-22 --mood 2 rough day
status 2 "mood range" log add --mood 9 x;              errhas "mood must be"
status 2 "bad date" log add --date 2026-02-30 x;       errhas "invalid date"
status 2 "bad ticket link" log add --ticket nope x
ok "view today" view;           has "Wednesday 2026-12-23"; has "Shipped login fix"
has "ISW-95080"; has "standup notes"
ok "view past day" view 2026-12-22; has "rough day"; lacks "standup notes"
ok "view empty day" view 2026-01-01;                    has "Nothing logged"
ok "view week" view --week;     has "2026-12-22"; has "2026-12-23"
ok "view month" view --month 2026-12;                   has "rough day"
status 2 "view bad month" view --month 2026-13
status 2 "view week and month" view --week --month 2026-12
ok "log rm" log rm 3;                                   has "Removed entry #3"
status 3 "log rm missing" log rm 99

# --- todos ------------------------------------------------------------------------
ok "todo add" todo add Write release notes --due 2026-12-24 --ticket ISW-95081
ok "todo add old" --today 2026-12-22 todo add Review PR
ok "todo ls" todo ls;           has "Write release notes"; has "Review PR"
ok "todo carry" todo carry;     has "Carried 1 TODO"
ok "todo carry twice" todo carry;                       has "Carried 0 TODOs"
ok "todo done" todo done 2;     has "marked done"
ok "todo ls open only" todo ls; lacks "Review PR"
ok "todo ls all" todo ls --all; has "[x]"
status 3 "todo done missing" todo done 77
status 2 "todo bad id" todo done abc
ok "todo rm" todo rm 2
ok "todo ls after rm" todo ls --all;                    lacks "Review PR"

# --- summary and exports -----------------------------------------------------------
ok "summary" summary;           has "Tickets by status"; has "Current streak"
has "Achievements"
ok "export brag" export brag "$DIR/brag.md"
checks=$((checks + 1))
grep -q "Shipped login fix" "$DIR/brag.md" || fail "brag content"
ok "export csv to stdout" export csv -;                 has "Issue key,Summary"
ok "export csv to file" export csv "$DIR/t.csv"
status 3 "export to missing dir" export csv "$DIR/no/such/dir/x.csv"

# --- import ------------------------------------------------------------------------
cat >"$DIR/jira.csv" <<'CSV'
Issue key,Summary,Status,Assignee,Reporter,Created,Resolved,Custom field (Epic Link)
IMP-1,"Quoted, with comma",Closed,Zed,Yan,21/Mar/24 10:15 AM,22/Mar/24 9:00 AM,Imports
IMP-2,Plain,To Do,,,2024-03-01,,Imports
bad key,skipped row,Open,,,,,
CSV
ok "import jira" import "$DIR/jira.csv"; has "Imported 2 new"; has "skipped 1 row"
ok "imported ticket" ticket show IMP-1;                 has "Quoted, with comma"; has "Resolved    2024-03-22"
ok "re-import updates" import "$DIR/jira.csv";          has "0 new and 2 updated"
status 3 "import of a missing file" import "$DIR/nothing.csv"; errhas "cannot open"
printf 'only,junk\n1,2\n' >"$DIR/junk.csv"
status 2 "import wrong columns" import "$DIR/junk.csv"; errhas "needs a header"
ok "csv round trip" export csv "$DIR/all.csv"
WORKLOG_FILE=$DIR/other.dat ok "import into fresh file" import "$DIR/all.csv"
WORKLOG_FILE=$DIR/other.dat ok "fresh file has tickets" ticket ls; has "ISW-95080"

# --- the data file -------------------------------------------------------------------
checks=$((checks + 1))
[ "$(head -n 1 "$DIR/test.dat")" = "#worklog v1" ] || fail "header line"
checks=$((checks + 1))
[ -f "$DIR/test.dat.bak" ] || fail "backup file exists"
checks=$((checks + 1))
[ ! -f "$DIR/test.dat.tmp" ] || fail "no temp file left behind"
checks=$((checks + 1))
if grep -q "$(printf '\r')" "$DIR/test.dat"; then fail "data file contains CR"; fi

cp "$DIR/test.dat" "$DIR/copy.dat"
ok "copied file works elsewhere" --file "$DIR/copy.dat" ticket ls; has "ISW-95080"

sed 's/$/\r/' "$DIR/test.dat" >"$DIR/crlf.dat"
ok "CRLF file is read" --file "$DIR/crlf.dat" ticket ls; has "ISW-95081"

ok "--file beats WORKLOG_FILE" --file "$DIR/other.dat" ticket ls; has "IMP-1"
# The default file is ./worklog.dat.  Only possible when WL is a plain path.
if [ -x "$WL" ]; then
	abs=$(cd "$(dirname "$WL")" && pwd)/$(basename "$WL")
	checks=$((checks + 1))
	(cd "$DIR" && env -u WORKLOG_FILE "$abs" ticket add DEF-1 default file \
		>/dev/null 2>&1 && [ -f worklog.dat ]) || fail "default file is ./worklog.dat"
fi

# --- corrupt and missing files ----------------------------------------------------------
printf '#worklog v1\nT\tONLY\ttwo\n' >"$DIR/bad.dat"
status 4 "corrupt file" --file "$DIR/bad.dat" ticket ls; errhas "line 2"
printf 'not a worklog\n' >"$DIR/bad2.dat"
status 4 "wrong header" --file "$DIR/bad2.dat" ticket ls; errhas "not a worklog file"
printf '#worklog v9\n' >"$DIR/new.dat"
status 4 "newer version" --file "$DIR/new.dat" ticket ls; errhas "newer"
ok "missing file is an empty log" --file "$DIR/nothing.dat" ticket ls; has "No tickets found"
status 3 "save into a missing directory" --file "$DIR/no/dir/x.dat" ticket add ISW-1 x
status 2 "bad --today" --today nonsense summary

# --- colour ----------------------------------------------------------------------------------
run ticket ls
checks=$((checks + 1))
printf '%s' "$out" | grep -q "$(printf '\033')" && fail "no colour when piped"

# --- interactive menu --------------------------------------------------------------------------
printf '2\nMNU-1\nMenu made ticket\nMenuEpic\n\n3\n\n\nq\n' | $WL --file "$DIR/menu.dat" >"$DIR/menu.out" 2>&1
code=$?; out=$(cat "$DIR/menu.out"); err=; cmdline="(menu)"
checks=$((checks + 1)); [ "$code" -eq 0 ] || fail "menu exit status"
has "Added ticket MNU-1"; has "Menu made ticket"
printf '' | $WL --file "$DIR/menu.dat" >/dev/null 2>&1
checks=$((checks + 1)); [ $? -eq 0 ] || { code=$?; fail "menu quits at end of input"; }

# --- summary of the run ---------------------------------------------------------------------------
printf 'e2e: %d checks, %d failed\n' "$checks" "$failed"
[ "$failed" -eq 0 ]
