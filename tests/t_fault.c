/* T09: con tro user sai => EFAULT, buffer khong doi */
#include "common.h"

static int t09_efault(void)
{
	long pg = sysconf(_SC_PAGESIZE);
	uint8_t *m = mmap(NULL, 2 * pg, PROT_READ | PROT_WRITE,
			  MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	CHECK(m != MAP_FAILED);
	CHECK(mprotect(m + pg, pg, PROT_NONE) == 0);
	uint8_t *bad = m + pg;
	uint8_t *strad = m + pg - 30;		/* 30 byte hop le, phan con lai sai */
	uint8_t tmp[256], in[100];
	int w = open(DEV0, O_WRONLY | O_NONBLOCK), r = open(DEV0, O_RDONLY | O_NONBLOCK);
	CHECK(w >= 0 && r >= 0);

	CHECK(write(w, "ABCDEF", 6) == 6);
	CHECK(read(r, bad, 6) == -1 && errno == EFAULT);
	CHECK(read(r, tmp, 6) == 6 && memcmp(tmp, "ABCDEF", 6) == 0);

	CHECK(write(w, bad, 50) == -1 && errno == EFAULT);
	CHECK(write(w, strad, 100) == -1 && errno == EFAULT);
	CHECK(read(r, tmp, 100) == -1 && errno == EAGAIN);

	fill_pat(in, 0, 100);
	CHECK(write(w, in, 100) == 100);
	CHECK(read(r, strad, 100) == -1 && errno == EFAULT);
	CHECK(read(r, tmp, 100) == 100 && check_pat(tmp, 0, 100));
	return 0;
}

int main(int argc, char **argv)
{
	static const struct test tests[] = {
		{ "T09", "efault_buffer_khong_doi", t09_efault, 20, 128 },
	};
	return tests_main(argc, argv, tests, 1);
}
