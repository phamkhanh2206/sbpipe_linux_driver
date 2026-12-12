/*
 * Moi test chay trong 1 tien trinh con co timeout: driver deadlock chi lam
 * test do that bai (TIMEOUT), khong treo ca bo test.
 */
#ifndef SBPIPE_COMMON_H
#define SBPIPE_COMMON_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DEV0 "/dev/sbpipe0"
#define DEV1 "/dev/sbpipe1"

static size_t cap;
static int stress_secs = 60;

#define CHECK(c) do { if (!(c)) { \
	fprintf(stderr, "    FAIL %s:%d: %s (errno=%d %s)\n", \
		__FILE__, __LINE__, #c, errno, strerror(errno)); return 1; } } while (0)

static inline void msleep(int ms) { usleep(ms * 1000); }

static inline long now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static inline uint8_t pat(size_t i) { return (uint8_t)(i * 7 + 3); }

static inline void fill_pat(uint8_t *b, size_t off, size_t n)
{
	for (size_t i = 0; i < n; i++) b[i] = pat(off + i);
}

static inline int check_pat(const uint8_t *b, size_t off, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (b[i] != pat(off + i)) return 0;
	return 1;
}

static inline uint8_t fillb(unsigned wid, uint32_t seq, int i)
{
	uint32_t x = seq * 2654435761u + wid * 40503u + i * 97u;
	return (uint8_t)(x >> 13);
}

static inline size_t read_cap(void)
{
	FILE *f = fopen("/sys/module/sbpipe/parameters/capacity", "r");
	size_t v = 0;
	if (f) { if (fscanf(f, "%zu", &v) != 1) v = 0; fclose(f); }
	return v;
}

/* Bo het du lieu dang co (khong chan), tra ve so byte da bo. */
static inline long drain(const char *path)
{
	uint8_t tmp[512];
	long total = 0;
	int fd = open(path, O_RDWR | O_NONBLOCK);
	if (fd < 0) return -1;
	for (;;) {
		ssize_t n = read(fd, tmp, sizeof(tmp));
		if (n <= 0) break;
		total += n;
	}
	close(fd);
	return total;
}

static inline int write_all(int fd, const uint8_t *b, size_t n)
{
	size_t done = 0;
	while (done < n) {
		ssize_t r = write(fd, b + done, n - done);
		if (r < 0) return -1;
		done += r;
	}
	return 0;
}

static inline int read_exact(int fd, uint8_t *b, size_t n)
{
	size_t done = 0;
	while (done < n) {
		ssize_t r = read(fd, b + done, n - done);
		if (r <= 0) return -1;
		done += r;
	}
	return 0;
}

static inline int fill_full(int fd_nb)
{
	uint8_t blk[256];
	size_t total = 0;
	memset(blk, 0x5A, sizeof(blk));
	while (total < cap) {
		size_t want = cap - total < sizeof(blk) ? cap - total : sizeof(blk);
		ssize_t r = write(fd_nb, blk, want);
		if (r <= 0) return -1;
		total += r;
	}
	return 0;
}

/* Mot read/write chay trong thread rieng de test co the quan sat no dang ngu. */
struct bop {
	int fd, is_write;
	void *buf;
	size_t len;
	ssize_t ret;
	int err;
	atomic_int done;
	pthread_t th;
};

static inline void *bop_main(void *p)
{
	struct bop *b = p;
	ssize_t r = b->is_write ? write(b->fd, b->buf, b->len)
				: read(b->fd, b->buf, b->len);
	b->err = errno;
	b->ret = r;
	atomic_store(&b->done, 1);
	return NULL;
}

static inline void bop_start(struct bop *b, int fd, int is_write, void *buf, size_t len)
{
	b->fd = fd; b->is_write = is_write; b->buf = buf; b->len = len;
	b->ret = -2; b->err = 0;
	atomic_store(&b->done, 0);
	pthread_create(&b->th, NULL, bop_main, b);
}

static inline int bop_wait(struct bop *b, int ms)
{
	long end = now_ms() + ms;
	while (now_ms() < end) {
		if (atomic_load(&b->done)) { pthread_join(b->th, NULL); return 1; }
		msleep(5);
	}
	return 0;
}

static inline int bop_still_blocked(struct bop *b, int ms)
{
	msleep(ms);
	return !atomic_load(&b->done);
}

/*
 * Stress: 4 writer ghi ban ghi 8..64 byte, 1 reader doc kich thuoc ngau nhien.
 * Phat hien tron lan, mat, doc 2 lan; seq cua tung writer phai tang dan.
 */
#define NW 4
static atomic_int stop_flag;
static uint32_t written[NW];

struct sarg { int id, fd; };

static inline void *var_writer(void *p)
{
	struct sarg *a = p;
	uint8_t rec[64];
	unsigned seed = 1234 + a->id;
	uint32_t seq = 0;
	while (!atomic_load(&stop_flag)) {
		unsigned len = 8 + rand_r(&seed) % 57;
		rec[0] = 0xC3; rec[1] = a->id; rec[2] = len;
		memcpy(rec + 3, &seq, 4);
		for (unsigned i = 7; i < len; i++) rec[i] = fillb(a->id, seq, i);
		if (write(a->fd, rec, len) != (ssize_t)len) { fprintf(stderr, "    var_writer: write loi/ngan\n"); break; }
		seq++;
	}
	written[a->id] = seq;
	close(a->fd);
	return NULL;
}

static inline int stress_var(int secs)
{
	pthread_t tw[NW];
	struct sarg aw[NW];
	uint32_t next[NW] = {0};
	uint8_t acc[4096], rb[256];
	size_t have = 0;
	unsigned seed = 99;
	unsigned long bad = 0, order = 0, recs = 0;
	int r = open(DEV0, O_RDONLY);
	CHECK(r >= 0);
	atomic_store(&stop_flag, 0);
	for (int i = 0; i < NW; i++) { aw[i].id = i; aw[i].fd = open(DEV0, O_WRONLY); CHECK(aw[i].fd >= 0); }
	for (int i = 0; i < NW; i++) pthread_create(&tw[i], NULL, var_writer, &aw[i]);

	long end = now_ms() + secs * 1000L;
	int stopped = 0;
	for (;;) {
		if (!stopped && now_ms() > end) { atomic_store(&stop_flag, 1); stopped = 1; }
		size_t want = 1 + rand_r(&seed) % 200;
		ssize_t n = read(r, rb, want);
		CHECK(n >= 0);
		if (n == 0) break;
		memcpy(acc + have, rb, n); have += n;
		size_t pos = 0;
		while (have - pos >= 7) {
			uint8_t *h = acc + pos;
			unsigned len = h[2], wid = h[1];
			if (h[0] != 0xC3 || wid >= NW || len < 8 || len > 64) { bad++; pos = have; break; }
			if (have - pos < len) break;
			uint32_t seq; memcpy(&seq, h + 3, 4);
			for (unsigned i = 7; i < len; i++) if (h[i] != fillb(wid, seq, i)) { bad++; break; }
			if (seq != next[wid]) order++;
			next[wid] = seq + 1;
			recs++;
			pos += len;
		}
		memmove(acc, acc + pos, have - pos); have -= pos;
		if (bad) break;
	}
	for (int i = 0; i < NW; i++) pthread_join(tw[i], NULL);
	unsigned long total = 0, miss = 0;
	for (int i = 0; i < NW; i++) { total += written[i]; if (!bad && next[i] != written[i]) miss++; }
	printf("    written=%lu parsed=%lu bad=%lu order_err=%lu writers_with_loss=%lu\n",
	       total, recs, bad, order, miss);
	CHECK(bad == 0 && order == 0 && miss == 0 && recs == total && have == 0);
	return 0;
}

struct test { const char *id, *name; int (*fn)(void); int timeout; size_t min_cap; };

static inline int run_one(const struct test *t, int timeout)
{
	pid_t pid;
	int st, waited = 0;
	fflush(stdout); fflush(stderr);
	pid = fork();
	if (pid == 0) {
		drain(DEV0); drain(DEV1);
		_exit(t->fn());
	}
	while (waited < timeout * 10) {
		if (waitpid(pid, &st, WNOHANG) == pid)
			return WIFEXITED(st) ? WEXITSTATUS(st) : 100 + WTERMSIG(st);
		usleep(100000); waited++;
	}
	kill(pid, SIGKILL);
	waitpid(pid, &st, 0);
	fprintf(stderr, "    TIMEOUT sau %d s (nghi ngo deadlock / mat wakeup)\n", timeout);
	return 99;
}

/* timeout = 0: tinh theo stress_secs */
static inline int tests_main(int argc, char **argv, const struct test *tests, int n)
{
	int failed = 0, opt;
	while ((opt = getopt(argc, argv, "s:")) != -1) {
		if (opt == 's') stress_secs = atoi(optarg);
		else { fprintf(stderr, "usage: %s [-s stress_secs]\n", argv[0]); return 2; }
	}
	cap = read_cap();
	if (!cap) { fprintf(stderr, "sbpipe chua duoc nap (khong doc duoc capacity)\n"); return 2; }
	printf("# %s: capacity=%zu stress_secs=%d cpus=%ld\n", argv[0], cap, stress_secs, sysconf(_SC_NPROCESSORS_ONLN));
	for (int i = 0; i < n; i++) {
		if (cap < tests[i].min_cap) {
			printf("ok - %s %s # SKIP (capacity < %zu)\n", tests[i].id, tests[i].name, tests[i].min_cap);
			continue;
		}
		int to = tests[i].timeout ? tests[i].timeout : stress_secs + 90;
		long t0 = now_ms();
		int rc = run_one(&tests[i], to);
		printf("%s - %s %s (%ld ms)\n", rc ? "not ok" : "ok", tests[i].id, tests[i].name, now_ms() - t0);
		fflush(stdout);
		if (rc) failed++;
	}
	return failed ? 1 : 0;
}
#endif
