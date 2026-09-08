//
// Host harness entry point.
//
// Runs the hardware-free core natively under the sanitisers. Test data here
// is synthetic -- no disc content is embedded in this repository.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sh.h"

static int failures;

#define CHECK(cond)                                                       \
	do {                                                              \
		if (!(cond)) {                                            \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__,    \
			       #cond);                                    \
			++failures;                                       \
		}                                                         \
	} while (0)

static void SelfTest(void)
{
	// The core has nothing to test yet (M0). The first real checks land
	// with the RNG (M2) and the board rules (M3).
	CHECK(sizeof(uint32_t) == 4);
}

int main(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "selftest") == 0) {
		SelfTest();
		if (failures) {
			printf("selftest: %d failure(s)\n", failures);
			return 1;
		}
		printf("selftest: ok\n");
		return 0;
	}
	printf("usage: shhost selftest\n");
	return 2;
}
