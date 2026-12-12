/* T02, T03, T05, T07, T08 */
#include "common.h"

static int t02_read_blocks(void)
{
	uint8_t out[16];
	struct bop b;
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	CHECK(w >= 0 && r >= 0);
	bop_start(&b, r, 0, out, sizeof(out));
	CHECK(bop_still_blocked(&b, 300));
	CHECK(write(w, "hello", 5) == 5);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == 5 && memcmp(out, "hello", 5) == 0);
	return 0;
}

static int t03_eof(void)
{
	uint8_t out[16];
	struct bop b;
	int r = open(DEV0, O_RDONLY | O_NONBLOCK);
	CHECK(r >= 0);
	CHECK(read(r, out, 16) == 0);		/* khong co writer: EOF, khong phai EAGAIN */
	close(r);

	int w = open(DEV0, O_WRONLY);
	r = open(DEV0, O_RDONLY);
	bop_start(&b, r, 0, out, 16);
	CHECK(bop_still_blocked(&b, 300));
	close(w);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == 0);
	close(r);

	w = open(DEV0, O_WRONLY); r = open(DEV0, O_RDONLY);
	CHECK(write(w, "xy", 2) == 2);
	close(w);
	CHECK(read(r, out, 16) == 2);
	CHECK(read(r, out, 16) == 0);
	return 0;
}

static int t05_write_blocks(void)
{
	uint8_t big[200], tmp[8];
	struct bop b;
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	int wnb = open(DEV0, O_WRONLY | O_NONBLOCK);
	CHECK(w >= 0 && r >= 0 && wnb >= 0);
	memset(big, 1, sizeof(big));
	CHECK(fill_full(wnb) == 0);
	bop_start(&b, w, 1, big, sizeof(big));
	CHECK(bop_still_blocked(&b, 300));
	CHECK(read(r, tmp, 1) == 1);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == 1);
	return 0;
}

static int t07_nonblock(void)
{
	uint8_t tmp[64], big[200] = {0};
	int w = open(DEV0, O_WRONLY | O_NONBLOCK), r = open(DEV0, O_RDONLY | O_NONBLOCK);
	CHECK(w >= 0 && r >= 0);
	CHECK(read(r, tmp, 64) == -1 && errno == EAGAIN);
	CHECK(fill_full(w) == 0);
	CHECK(write(w, big, 200) == -1 && errno == EAGAIN);
	CHECK(write(w, "x", 1) == -1 && errno == EAGAIN);
	return 0;
}

static void on_sig(int s) { (void)s; }

static void set_handler(int flags)
{
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_sig;
	sa.sa_flags = flags;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGUSR1, &sa, NULL);
}

/* Driver tra ERESTARTSYS: khong SA_RESTART thi user thay EINTR, co SA_RESTART thi tu chay lai. */
static int t08_signal(void)
{
	uint8_t tmp[64], one[64] = {0};
	struct bop b;
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	int wnb = open(DEV0, O_WRONLY | O_NONBLOCK);
	CHECK(w >= 0 && r >= 0 && wnb >= 0);

	set_handler(0);
	bop_start(&b, r, 0, tmp, 64);
	CHECK(bop_still_blocked(&b, 300));
	pthread_kill(b.th, SIGUSR1);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == -1 && b.err == EINTR);

	CHECK(fill_full(wnb) == 0);
	bop_start(&b, w, 1, one, 64);
	CHECK(bop_still_blocked(&b, 300));
	pthread_kill(b.th, SIGUSR1);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == -1 && b.err == EINTR);
	CHECK(drain(DEV0) == (long)cap);	/* write bi ngat khong de lai byte nao */

	set_handler(SA_RESTART);
	bop_start(&b, r, 0, tmp, 64);
	CHECK(bop_still_blocked(&b, 300));
	pthread_kill(b.th, SIGUSR1);
	CHECK(bop_still_blocked(&b, 300));
	CHECK(write(w, "ok", 2) == 2);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == 2);
	return 0;
}

int main(int argc, char **argv)
{
	static const struct test tests[] = {
		{ "T02", "read_ngu_den_khi_co_du_lieu", t02_read_blocks,  20, 64 },
		{ "T03", "eof_khi_het_writer",          t03_eof,          20, 64 },
		{ "T05", "write_ngu_khi_day",           t05_write_blocks, 20, 64 },
		{ "T07", "nonblock_eagain",             t07_nonblock,     20, 64 },
		{ "T08", "signal_eintr_va_restart",     t08_signal,       30, 64 },
	};
	return tests_main(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
