/* Tiny read-only diagnostic reader for HakiOS/XNU over SSH (kern.msgbuf + sysctlbyname). */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>

static void
show_str(const char *name)
{
	size_t len = 0;

	if (sysctlbyname(name, NULL, &len, NULL, 0) != 0 || len == 0) {
		printf("%s: <err %d>\n", name, errno);
		return;
	}
	char *buf = malloc(len + 1);
	if (!buf) {
		return;
	}
	if (sysctlbyname(name, buf, &len, NULL, 0) == 0) {
		buf[len] = '\0';
		printf("=== %s (%zu bytes) ===\n%s\n", name, len, buf);
	} else {
		printf("%s: <read err %d>\n", name, errno);
	}
	free(buf);
}

static void
show_num(const char *name)
{
	uint64_t v = 0;
	size_t len = sizeof(v);

	if (sysctlbyname(name, &v, &len, NULL, 0) == 0) {
		printf("%s = %llu (0x%llx, %zu B)\n", name, (unsigned long long)v, (unsigned long long)v, len);
	}
}

int
main(int argc, char **argv)
{
	if (argc > 1) {
		for (int i = 1; i < argc; i++) {
			if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
				show_str(argv[++i]);
			} else {
				show_num(argv[i]);
			}
		}
		return 0;
	}
	show_str("hw.board.name");
	show_str("kern.bootargs");
	show_num("kern.hakios.gov_hint_pct");
	show_num("kern.hakios.ufs_requests");
	show_num("kern.hakios.ufs_writes");
	show_num("hw.thermal.hottest");
	show_num("hw.thermal.step");
	show_str("kern.msgbuf");
	return 0;
}
