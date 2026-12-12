/* T10: poll() */
#include "common.h"

static int t10_poll(void)
{
	uint8_t tmp[16];
	struct pollfd p;
	int w = open(DEV0, O_WRONLY), r = open(DEV0, O_RDONLY);
	int wnb = open(DEV0, O_WRONLY | O_NONBLOCK);
	CHECK(w >= 0 && r >= 0 && wnb >= 0);

	p.fd = r; p.events = POLLIN;  CHECK(poll(&p, 1, 0) == 0);
	p.fd = w; p.events = POLLOUT; CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLOUT));
	CHECK(write(w, "hello", 5) == 5);
	p.fd = r; p.events = POLLIN;  CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLIN));
	CHECK(drain(DEV0) == 5);

	CHECK(fill_full(wnb) == 0);
	p.fd = w; p.events = POLLOUT; CHECK(poll(&p, 1, 0) == 0);
	CHECK(read(r, tmp, 1) == 1);
	p.fd = w; p.events = POLLOUT; CHECK(poll(&p, 1, 0) == 1 && (p.revents & POLLOUT));
	CHECK(drain(DEV0) == (long)cap - 1);

	p.fd = r; p.events = POLLIN;
	pid_t pid = fork();
	if (pid == 0) { msleep(200); if (write(w, "z", 1) != 1) _exit(1); _exit(0); }
	long t0 = now_ms();
	CHECK(poll(&p, 1, 3000) == 1 && (p.revents & POLLIN));
	CHECK(now_ms() - t0 < 2500);
	waitpid(pid, NULL, 0);
	drain(DEV0);

	CHECK(fill_full(wnb) == 0);
	p.fd = w; p.events = POLLOUT;
	pid = fork();
	if (pid == 0) {
		uint8_t t[8]; msleep(200);
		if (read(r, t, 8) != 8) _exit(1);
		_exit(0);
	}
	CHECK(poll(&p, 1, 3000) == 1 && (p.revents & POLLOUT));
	waitpid(pid, NULL, 0);
	drain(DEV0);

	close(w); close(wnb);		/* het writer: EOF bao qua POLLIN hoac POLLHUP */
	p.fd = r; p.events = POLLIN;
	CHECK(poll(&p, 1, 1000) == 1 && (p.revents & (POLLIN | POLLHUP)));
	return 0;
}

int main(int argc, char **argv)
{
	static const struct test tests[] = {
		{ "T10", "poll_doc_ghi_va_danh_thuc", t10_poll, 30, 64 },
	};
	return tests_main(argc, argv, tests, 1);
}
