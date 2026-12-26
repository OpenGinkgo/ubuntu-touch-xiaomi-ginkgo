/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>

#include "binder_loop.h"

int main(int argc, char **argv)
{
	if (argc > 2) {
		fprintf(stderr, "usage: %s [binder device]\n", argv[0]);
		return 2;
	}
	return vndsm_run(argc == 2 ? argv[1] : "/dev/vndbinder");
}
