/* T06a, T06b, T06c: write <= 64 byte luu tron ven, khong xen ke */
#include "common.h"

static int t06a_atomic_blocking(void)
{
	uint8_t one[64], tmp[64];
	struct bop b;
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	int wnb = open(DEV0, O_WRONLY | O_NONBLOCK);
	CHECK(w >= 0 && r >= 0 && wnb >= 0);
	memset(one, 2, sizeof(one));
	CHECK(fill_full(wnb) == 0);
	bop_start(&b, w, 1, one, 64);
	CHECK(bop_still_blocked(&b, 300));
	CHECK(read(r, tmp, 63) == 63);
	CHECK(bop_still_blocked(&b, 300));	/* 63 byte trong < 64: van phai cho */
	CHECK(read(r, tmp, 1) == 1);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == 64);
	return 0;
}

static int t06b_atomic_nonblock(void)
{
	uint8_t buf[64], tmp[512];
	int wnb = open(DEV0, O_WRONLY | O_NONBLOCK), r = open(DEV0, O_RDONLY | O_NONBLOCK);
	CHECK(wnb >= 0 && r >= 0);
	memset(buf, 9, 64);
	CHECK(fill_full(wnb) == 0);
	CHECK(read(r, tmp, 10) == 10);
	CHECK(write(wnb, buf, 64) == -1 && errno == EAGAIN);
	long left = 0; ssize_t n;
	while ((n = read(r, tmp, sizeof(tmp))) > 0) left += n;
	CHECK(left == (long)cap - 10);		/* khong co byte nao bi ghi them */
	CHECK(write(wnb, buf, 64) == 64);
	return 0;
}

static int t06c_no_interleave(void)
{
	return stress_var(5);
}

int main(int argc, char **argv)
{
	static const struct test tests[] = {
		{ "T06a", "atomic_chan_du_64_byte",            t06a_atomic_blocking, 20, 64 },
		{ "T06b", "atomic_nonblock_khong_ghi_dang_do", t06b_atomic_nonblock, 20, 128 },
		{ "T06c", "nhieu_writer_khong_xen_ke",         t06c_no_interleave,   40, 64 },
	};
	return tests_main(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
