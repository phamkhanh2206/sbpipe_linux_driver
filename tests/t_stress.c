/*
 * T14a: 4 writer + 4 reader, ban ghi co dinh 32 byte.
 * T14b: 4 writer + 1 reader, ban ghi 8..64 byte.
 */
#include "common.h"

#define NR 4
#define REC 32
#define MAXSEQ (1u << 26)

static void make_rec(uint8_t *r, unsigned wid, uint32_t seq)
{
	r[0] = 0xA5; r[1] = wid;
	memcpy(r + 2, &seq, 4);
	for (int i = 6; i < REC; i++) r[i] = fillb(wid, seq, i);
}

static _Atomic uint64_t *seen[NW];	/* bitmap seq da doc cua tung writer */
static atomic_ulong n_dup, n_bad, n_short, n_read, n_order;

static void *s1_writer(void *p)
{
	struct sarg *a = p;
	uint8_t rec[REC];
	uint32_t seq = 0;
	while (!atomic_load(&stop_flag) && seq < MAXSEQ - 1) {
		make_rec(rec, a->id, seq);
		ssize_t n = write(a->fd, rec, REC);
		if (n != REC) { fprintf(stderr, "    writer %d: write=%zd errno=%d\n", a->id, n, errno); break; }
		seq++;
	}
	written[a->id] = seq;
	close(a->fd);
	return NULL;
}

static void *s1_reader(void *p)
{
	struct sarg *a = p;
	uint8_t rec[REC];
	int64_t last[NW];
	for (int i = 0; i < NW; i++) last[i] = -1;
	for (;;) {
		ssize_t n = read(a->fd, rec, REC);
		if (n == 0) break;
		if (n != REC) { atomic_fetch_add(&n_short, 1); if (n < 0) break; continue; }
		uint32_t seq; memcpy(&seq, rec + 2, 4);
		unsigned wid = rec[1];
		int ok = rec[0] == 0xA5 && wid < NW && seq < MAXSEQ;
		for (int i = 6; ok && i < REC; i++) ok = rec[i] == fillb(wid, seq, i);
		if (!ok) { atomic_fetch_add(&n_bad, 1); continue; }
		if ((int64_t)seq <= last[wid]) atomic_fetch_add(&n_order, 1);
		last[wid] = seq;
		uint64_t bit = 1ull << (seq & 63);
		uint64_t old = atomic_fetch_or(&seen[wid][seq >> 6], bit);
		if (old & bit) atomic_fetch_add(&n_dup, 1);
		atomic_fetch_add(&n_read, 1);
	}
	close(a->fd);
	return NULL;
}

static int t14a_stress_fixed(void)
{
	pthread_t tw[NW], tr[NR];
	struct sarg aw[NW], ar[NR];
	for (int i = 0; i < NW; i++) {
		seen[i] = calloc(MAXSEQ / 64, sizeof(uint64_t));
		CHECK(seen[i]);
	}
	/* Mo het fd truoc khi tao thread, neu khong reader co the thay "chua co writer" va EOF som. */
	for (int i = 0; i < NW; i++) { aw[i].id = i; aw[i].fd = open(DEV0, O_WRONLY); CHECK(aw[i].fd >= 0); }
	for (int i = 0; i < NR; i++) { ar[i].id = i; ar[i].fd = open(DEV0, O_RDONLY); CHECK(ar[i].fd >= 0); }
	for (int i = 0; i < NR; i++) pthread_create(&tr[i], NULL, s1_reader, &ar[i]);
	for (int i = 0; i < NW; i++) pthread_create(&tw[i], NULL, s1_writer, &aw[i]);
	sleep(stress_secs);
	atomic_store(&stop_flag, 1);
	for (int i = 0; i < NW; i++) pthread_join(tw[i], NULL);
	for (int i = 0; i < NR; i++) pthread_join(tr[i], NULL);

	unsigned long total = 0, lost = 0, phantom = 0;
	for (int w = 0; w < NW; w++) {
		total += written[w];
		for (uint32_t s = 0; s < MAXSEQ; s++) {
			int bit = (seen[w][s >> 6] >> (s & 63)) & 1;
			if (s < written[w] && !bit) lost++;
			if (s >= written[w] && bit) phantom++;
		}
	}
	printf("    written=%lu read=%lu lost=%lu dup=%lu bad=%lu short=%lu order_err=%lu phantom=%lu\n",
	       total, (unsigned long)n_read, lost, (unsigned long)n_dup, (unsigned long)n_bad,
	       (unsigned long)n_short, (unsigned long)n_order, phantom);
	CHECK(total > 0);
	CHECK(lost == 0 && n_dup == 0 && n_bad == 0 && n_short == 0 && n_order == 0 && phantom == 0);
	CHECK(n_read == total);
	return 0;
}

static int t14b_stress_var(void)
{
	return stress_var(stress_secs / 2 > 5 ? stress_secs / 2 : 5);
}

int main(int argc, char **argv)
{
	static const struct test tests[] = {
		{ "T14a", "stress_4w4r_ban_ghi_32_byte", t14a_stress_fixed, 0, 64 },
		{ "T14b", "stress_4w1r_do_dai_thay_doi", t14b_stress_var,   0, 64 },
	};
	return tests_main(argc, argv, tests, 2);
}
