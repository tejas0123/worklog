/* SPDX-License-Identifier: MIT */
#include "cli.h"
#include "platform.h"

int main(int argc, char **argv)
{
	char **args = platform_args(&argc, argv);
	int rc;

	platform_init();
	rc = cli_main(argc, args);
	platform_args_free(argv, args);
	return rc;
}
