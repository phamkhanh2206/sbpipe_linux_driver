/* T01a, T01b, T04, T12, T13, T15 */
#include "common.h"

static int t01a_fifo(void)
{
	uint8_t in[] = "ABCDEFGHIJ", out[100];
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	CHECK(w >= 0 && r >= 0);
	CHECK(write(w, in, 10) == 10);
	CHECK(read(r, out, 4) == 4 && memcmp(out, "ABCD", 4) == 0);
	CHECK(read(r, out, 100) == 6 && memcmp(out, "EFGHIJ", 6) == 0);
	close(w);
	CHECK(read(r, out, 100) == 0);
	return 0;
}

static int t01b_wraparound(void)
{
	uint8_t *in = malloc(1000), *out = malloc(1000);
	size_t off = 0;
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	CHECK(w >= 0 && r >= 0);
	for (int i = 0; i < (int)(3 * cap / 1000 + 5); i++) {
		fill_pat(in, off, 1000);
		CHECK(write(w, in, 1000) == 1000);
		CHECK(read_exact(r, out, 1000) == 0);
		CHECK(check_pat(out, off, 1000));
		off += 1000;
	}
	return 0;
}

static int t04_partial_write(void)
{
	uint8_t *in = malloc(cap + 300), *out = malloc(cap + 300);
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	CHECK(w >= 0 && r >= 0);
	fill_pat(in, 0, cap + 300);
	CHECK(write(w, in, cap - 100) == (ssize_t)(cap - 100));
	CHECK(write(w, in + cap - 100, 200) == 100);
	CHECK(read_exact(r, out, cap) == 0);
	CHECK(check_pat(out, 0, cap));
	return 0;
}

static int t12_lseek(void)
{
	const char *devs[2] = { DEV0, DEV1 };
	uint8_t t;
	for (int i = 0; i < 2; i++) {
		int fd = open(devs[i], O_RDWR | O_NONBLOCK);
		CHECK(fd >= 0);
		CHECK(lseek(fd, 0, SEEK_SET) == -1 && errno == ESPIPE);
		CHECK(lseek(fd, 0, SEEK_CUR) == -1 && errno == ESPIPE);
		CHECK(lseek(fd, 0, SEEK_END) == -1 && errno == ESPIPE);
		CHECK(pread(fd, &t, 1, 0) == -1 && errno == ESPIPE);
		close(fd);
	}
	return 0;
}

static int t13_independent(void)
{
	uint8_t tmp[32];
	struct bop b;
	int w0 = open(DEV0, O_WRONLY), r0 = open(DEV0, O_RDONLY);
	int w1 = open(DEV1, O_WRONLY), r1 = open(DEV1, O_RDONLY | O_NONBLOCK);
	CHECK(w0 >= 0 && r0 >= 0 && w1 >= 0 && r1 >= 0);
	CHECK(write(w0, "dev0data", 8) == 8);
	CHECK(read(r1, tmp, 32) == -1 && errno == EAGAIN);
	int r1b = open(DEV1, O_RDONLY);
	bop_start(&b, r1b, 0, tmp, 32);
	CHECK(bop_still_blocked(&b, 300));
	CHECK(write(w1, "D1", 2) == 2);
	CHECK(bop_wait(&b, 2000));
	CHECK(b.ret == 2 && memcmp(tmp, "D1", 2) == 0);
	CHECK(read(r0, tmp, 32) == 8 && memcmp(tmp, "dev0data", 8) == 0);
	return 0;
}

struct stream_ctx { int fd; size_t total; int ok; };

static void *stream_writer(void *p)
{
	struct stream_ctx *c = p;
	uint8_t blk[1000];
	for (size_t off = 0; off < c->total; ) {
		size_t n = c->total - off < sizeof(blk) ? c->total - off : sizeof(blk);
		fill_pat(blk, off, n);
		if (write_all(c->fd, blk, n)) { c->ok = 0; break; }
		off += n;
	}
	close(c->fd);
	return NULL;
}

static int t15_large_stream(void)
{
	struct stream_ctx c = { .total = 2u << 20, .ok = 1 };
	pthread_t th;
	uint8_t buf[777];
	size_t off = 0;
	c.fd = open(DEV0, O_WRONLY);
	int r = open(DEV0, O_RDONLY);
	CHECK(c.fd >= 0 && r >= 0);
	pthread_create(&th, NULL, stream_writer, &c);
	for (;;) {
		ssize_t n = read(r, buf, sizeof(buf));
		CHECK(n >= 0);
		if (n == 0) break;
		CHECK(check_pat(buf, off, n));
		off += n;
	}
	pthread_join(th, NULL);
	CHECK(c.ok && off == c.total);
	return 0;
}

int main(int argc, char **argv)
{
	static const struct test tests[] = {
		{ "T01a", "fifo_va_xoa_sau_khi_doc",   t01a_fifo,          20, 64 },
		{ "T01b", "wraparound",                t01b_wraparound,    30, 1024 },
		{ "T04",  "partial_write",             t04_partial_write,  20, 256 },
		{ "T12",  "lseek_espipe",              t12_lseek,          20, 64 },
		{ "T13",  "hai_thiet_bi_doc_lap",      t13_independent,    20, 64 },
		{ "T15",  "ghi_luong_lon_dung_thu_tu", t15_large_stream,   60, 64 },
	};
	return tests_main(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
