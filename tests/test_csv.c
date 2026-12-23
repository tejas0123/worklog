/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "csv.h"
#include "test.h"

#define PATH "tests_tmp_csv.csv"

static const struct date today = { 2026, 12, 23 };

/* Read every record of @content into one string "a|b|c;d|e;" for easy
 * comparison; embedded newlines show as '~'. */
static char *dump_records(const char *content, int *rc_out)
{
	struct sb out;
	struct vec row;
	FILE *fp;
	size_t i;
	int rc;

	if (test_write_file(PATH, content))
		return NULL;
	fp = fopen(PATH, "rb");
	sb_init(&out);
	for (;;) {
		vec_init(&row, sizeof(char *));
		rc = csv_read_record(fp, &row);
		if (rc > 0) {
			for (i = 0; i < row.len; i++) {
				const char *s = *(char **)vec_at(&row, i);

				sb_addf(&out, "%s%s", i ? "|" : "", s);
			}
			sb_addc(&out, ';');
		}
		vec_free_strs(&row);
		if (rc <= 0)
			break;
	}
	fclose(fp);
	remove(PATH);
	*rc_out = rc;
	for (i = 0; i < out.len; i++)
		if (out.buf[i] == '\n')
			out.buf[i] = '~';
	return sb_detach(&out);
}

static void expect_records(const char *content, const char *want)
{
	int rc;
	char *got = dump_records(content, &rc);

	ASSERT_NOT_NULL(got);
	ASSERT_EQ(rc, 0);
	ASSERT_STR_EQ(got, want);
	free(got);
}

static void test_reader_basic_and_quoting(void)
{
	expect_records("a,b,c\n1,2,3\n", "a|b|c;1|2|3;");
	expect_records("a,,c\n", "a||c;");
	expect_records("a,b", "a|b;"); /* no trailing newline */
	expect_records("\"x,y\",\"say \"\"hi\"\"\"\n", "x,y|say \"hi\";");
	expect_records("\"multi\nline\",z\n", "multi~line|z;");
	expect_records("a,b\r\nc,d\r\n", "a|b;c|d;"); /* CRLF */
	expect_records("a\n\nb\n", "a;;b;"); /* blank line is an empty field */
	expect_records("\"\",x\n", "|x;");
	expect_records("", "");
}

static void test_reader_rejects_unterminated_quote(void)
{
	int rc;
	char *got = dump_records("a,\"never closed\n", &rc);

	ASSERT_EQ(rc, -EBADMSG);
	free(got);
}

static void fill(struct store *st)
{
	struct ticket t;

	ASSERT_EQ(ticket_new(&t, "ISW-2", "Say \"hi\", world", "Epic, One",
			     "al", "bo", ST_PROGRESS, today),
		  0);
	ASSERT_EQ(ticket_add(st, &t), 0);
	ASSERT_EQ(
		ticket_new(&t, "ISW-1", "Done one", "", "", "", ST_DONE, today),
		0);
	ASSERT_EQ(ticket_add(st, &t), 0);
}

static void test_export_exact_output(void)
{
	struct store st;
	char *txt;
	FILE *fp;

	store_init(&st);
	fill(&st);
	fp = fopen(PATH, "wb");
	ASSERT_NOT_NULL(fp);
	ASSERT_EQ(csv_export_tickets(&st, fp), 0);
	fclose(fp);
	txt = test_read_file(PATH);
	ASSERT_STR_EQ(txt, "Issue key,Summary,Epic,Status,Assignee,Reporter,"
			   "Created,Updated,Resolved\n"
			   "ISW-1,Done one,,Done,,,2026-12-23,2026-12-23,"
			   "2026-12-23\n"
			   "ISW-2,\"Say \"\"hi\"\", world\",\"Epic, One\","
			   "In Progress,al,bo,2026-12-23,2026-12-23,\n");
	free(txt);
	store_free(&st);
	remove(PATH);
}

static int import_text(struct store *st, const char *csv,
		       struct csv_result *res)
{
	FILE *fp;
	int rc;

	if (test_write_file(PATH, csv))
		return -EIO;
	fp = fopen(PATH, "rb");
	if (!fp)
		return -EIO;
	rc = csv_import_tickets(st, fp, today, res);
	fclose(fp);
	remove(PATH);
	return rc;
}

static void test_export_then_import_roundtrips(void)
{
	struct store a, b;
	struct csv_result res;
	FILE *fp;
	char *txt;

	store_init(&a);
	store_init(&b);
	fill(&a);
	fp = fopen(PATH, "wb");
	ASSERT_EQ(csv_export_tickets(&a, fp), 0);
	fclose(fp);
	txt = test_read_file(PATH);
	ASSERT_EQ(import_text(&b, txt, &res), 0);
	free(txt);
	ASSERT_EQ(res.added, 2);
	ASSERT_EQ(res.skipped, 0);
	ASSERT_STR_EQ(ticket_find(&b, "ISW-2")->summary, "Say \"hi\", world");
	ASSERT_STR_EQ(ticket_find(&b, "ISW-2")->epic, "Epic, One");
	ASSERT_EQ(ticket_find(&b, "ISW-1")->status, ST_DONE);
	ASSERT_EQ(date_cmp(ticket_find(&b, "ISW-1")->resolved, today), 0);
	store_free(&a);
	store_free(&b);
}

static void test_import_jira_style_export(void)
{
	static const char jira[] =
		"\xEF\xBB\xBFIssue key,Issue "
		"id,Summary,Status,Assignee,Reporter,"
		"Created,Updated,Resolved,Custom field (Epic "
		"Link),Labels,Labels\r\n"
		"ISW-95080,10001,\"Fix login\nredirect\",In Review,Alice,Bob,"
		"21/Mar/24 10:15 AM,22/Mar/24 9:00 AM,,Auth,x,y\r\n"
		"ISW-95081,10002,Rotate keys,Closed,Alice,Bob,"
		"2024-03-01T08:00:00.000+0000,2024-03-05 17:30,"
		"05/Mar/24 5:30 PM,Auth,,\r\n"
		"ISW-95082,10003,Old idea,Won't Do,,,01/Jan/24,01/Feb/24,,,\r\n"
		"\r\n";
	struct store st;
	struct csv_result res;
	const struct ticket *t;

	store_init(&st);
	ASSERT_EQ(import_text(&st, jira, &res), 0);
	ASSERT_EQ(res.added, 3);
	ASSERT_EQ(res.skipped, 0);

	t = ticket_find(&st, "ISW-95080");
	ASSERT_STR_EQ(t->summary, "Fix login redirect"); /* newline -> space */
	ASSERT_EQ(t->status, ST_PROGRESS);
	ASSERT_STR_EQ(t->epic, "Auth");
	ASSERT_EQ(t->created.y, 2024);
	ASSERT_EQ(t->created.d, 21);
	ASSERT_EQ(t->updated.d, 22);
	ASSERT_TRUE(!date_is_set(t->resolved));

	t = ticket_find(&st, "ISW-95081");
	ASSERT_EQ(t->status, ST_DONE);
	ASSERT_EQ(t->resolved.d, 5);

	t = ticket_find(&st, "ISW-95082");
	ASSERT_EQ(t->status, ST_CANCELED);
	ASSERT_EQ(date_cmp(t->resolved, t->updated), 0); /* no date: updated */
	store_free(&st);
}

static void test_import_replaces_existing_and_counts(void)
{
	struct store st;
	struct csv_result res;

	store_init(&st);
	fill(&st);
	ASSERT_EQ(import_text(&st,
			      "key,summary,status\nisw-1,Renamed,open\n"
			      "ISW-3,Brand new,done\n",
			      &res),
		  0);
	ASSERT_EQ(res.added, 1);
	ASSERT_EQ(res.updated, 1);
	ASSERT_EQ(st.tickets.len, 3);
	ASSERT_STR_EQ(ticket_find(&st, "ISW-1")->summary, "Renamed");
	ASSERT_EQ(ticket_find(&st, "ISW-1")->status, ST_OPEN);
	ASSERT_TRUE(!date_is_set(ticket_find(&st, "ISW-1")->resolved));
	store_free(&st);
}

static void test_import_skips_bad_rows_and_reports_first(void)
{
	struct store st;
	struct csv_result res;

	store_init(&st);
	ASSERT_EQ(import_text(&st,
			      "Issue key,Summary\nnot a key,x\nISW-1,\n"
			      "ISW-2,fine\n",
			      &res),
		  0);
	ASSERT_EQ(res.added, 1);
	ASSERT_EQ(res.skipped, 2);
	ASSERT_TRUE(strstr(res.first_error, "row 2") != NULL);
	ASSERT_TRUE(strstr(res.first_error, "not a key") != NULL);
	store_free(&st);
}

static void test_import_long_and_utf8_summaries_are_cut_safely(void)
{
	struct store st;
	struct csv_result res;
	struct sb csv;
	const struct ticket *t;
	int i;

	sb_init(&csv);
	sb_adds(&csv, "key,summary\nISW-1,");
	for (i = 0; i < 200; i++)
		sb_adds(&csv, "\xc3\xa9"); /* 400 bytes of 2-byte letters */
	sb_addc(&csv, '\n');
	store_init(&st);
	ASSERT_EQ(import_text(&st, sb_str(&csv), &res), 0);
	t = ticket_find(&st, "ISW-1");
	ASSERT_NOT_NULL(t);
	ASSERT_TRUE(strlen(t->summary) <= TICKET_FIELD_MAX);
	ASSERT_EQ(strlen(t->summary) % 2, 0); /* never half a letter */
	store_free(&st);
	sb_free(&csv);
}

static void test_import_header_errors(void)
{
	struct store st;
	struct csv_result res;

	store_init(&st);
	ASSERT_EQ(import_text(&st, "", &res), -EINVAL);
	ASSERT_EQ(import_text(&st, "Summary,Status\nx,open\n", &res), -EINVAL);
	ASSERT_EQ(import_text(&st, "Issue key,Status\nISW-1,open\n", &res),
		  -EINVAL);
	ASSERT_EQ(import_text(&st, "key,summary\nISW-1,\"open\n", &res),
		  -EBADMSG);
	store_free(&st);
}

static int import_once(void)
{
	static const char csv[] = "key,summary,epic,status,created\n"
				  "ISW-1,One,E,open,2026-01-01\n"
				  "ISW-2,Two,E,done,2026-01-02\n"
				  "ISW-1,Again,E,open,2026-01-03\n";
	struct store st;
	struct csv_result res;
	int rc;

	store_init(&st);
	rc = import_text(&st, csv, &res);
	if (!rc && st.tickets.len != 2)
		rc = -EIO;
	store_free(&st);
	return rc;
}

static void test_oom_sweep_import(void)
{
	long n;
	int rc = -ENOMEM;

	for (n = 1; n < 400 && rc != 0; n++) {
		test_alloc_fail_nth(n);
		rc = import_once();
		test_alloc_reset();
		ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
	}
	ASSERT_EQ(rc, 0);
	ASSERT_TRUE(n > 15);
}

static void test_oom_sweep_export(void)
{
	struct store st;
	FILE *fp;
	long n;
	int rc = -ENOMEM;

	store_init(&st);
	fill(&st);
	for (n = 1; n < 50 && rc != 0; n++) {
		fp = fopen(PATH, "wb");
		test_alloc_fail_nth(n);
		rc = csv_export_tickets(&st, fp);
		test_alloc_reset();
		fclose(fp);
		ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
	}
	ASSERT_EQ(rc, 0);
	store_free(&st);
	remove(PATH);
}

const struct test_case csv_tests[] = {
	{ "reader_quoting", test_reader_basic_and_quoting },
	{ "reader_unterminated", test_reader_rejects_unterminated_quote },
	{ "export_exact", test_export_exact_output },
	{ "export_import_roundtrip", test_export_then_import_roundtrips },
	{ "import_jira_style", test_import_jira_style_export },
	{ "import_replaces_existing",
	  test_import_replaces_existing_and_counts },
	{ "import_skips_bad_rows",
	  test_import_skips_bad_rows_and_reports_first },
	{ "import_cuts_long_utf8",
	  test_import_long_and_utf8_summaries_are_cut_safely },
	{ "import_header_errors", test_import_header_errors },
	{ "oom_sweep_import", test_oom_sweep_import },
	{ "oom_sweep_export", test_oom_sweep_export },
	{ NULL, NULL },
};
