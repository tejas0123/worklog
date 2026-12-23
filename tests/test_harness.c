/* SPDX-License-Identifier: MIT */
#include "test.h"

static void test_asserts_pass(void)
{
	ASSERT_TRUE(1 + 1 == 2);
	ASSERT_EQ(4, 2 + 2);
	ASSERT_STR_EQ("abc", "abc");
	ASSERT_NULL(NULL);
	ASSERT_NOT_NULL("x");
}

const struct test_case harness_tests[] = {
	{ "asserts_pass", test_asserts_pass },
	{ NULL, NULL },
};
