# sbpipe

Character device driver Linux hoạt động như pipe: hai thiết bị `/dev/sbpipe0` và `/dev/sbpipe1`,
mỗi thiết bị có ring buffer, mutex và wait queue riêng; hỗ trợ `O_NONBLOCK`, `poll()`.
Bài tập lớn cuối học phần Lập trình điều khiển thiết bị, HK I 2026–2027.

## Nền tảng

Ubuntu 26.04 (VirtualBox), x86-64, Linux 7.0, 4 CPU.

## Cấu trúc

- `src/sbpipe.c`, `src/Makefile`: driver
- `Makefile`: build module (`make`, `make bug-nolock`, `make bug-sleep`, `make clean`)
- `tests/`: bộ test C (pthreads) và script chạy test
- `tests/run_all.sh`: script chạy toàn bộ bộ test
- `tests/t_lifecycle.sh`: test gỡ module khi còn file mở (do `run_all.sh` gọi)
- `negative/run_negative.sh`: chạy bộ test trên bản driver cố ý lỗi

## Yêu cầu

```bash
sudo apt install build-essential linux-headers-$(uname -r) git
```

Cần quyền root để nạp module và chạy test. Nếu bật Secure Boot, module chưa ký sẽ bị từ chối khi `insmod`.

## Biên dịch

```bash
make
```

Tạo `src/sbpipe.ko`, build với `W=1`, không có warning.

## Nạp và thử thủ công

```bash
sudo insmod src/sbpipe.ko               # capacity mặc định 4096
sudo insmod src/sbpipe.ko capacity=256  # capacity hợp lệ: 64..1048576
ls -l /dev/sbpipe*
sudo chmod 666 /dev/sbpipe0 /dev/sbpipe1
printf hello > /dev/sbpipe0 && cat /dev/sbpipe0
sudo rmmod sbpipe
```

`insmod` chỉ nạp được một lần: nếu đã nạp, gỡ bằng `sudo rmmod sbpipe` trước khi nạp lại.

## Chạy bộ test

Chạy bằng root, sau khi đã `make`, và khi module chưa được nạp tay:

```bash
sudo ./tests/run_all.sh
echo $?        # 0 khi tất cả đạt
```

Script tự nạp và gỡ module, chạy ba mức capacity (4096, 256, 64), kiểm tra:

- hành vi `read`/`write`/`poll`, `O_NONBLOCK`, signal, `EFAULT`, `lseek`;
- stress test 4 luồng ghi và 4 luồng đọc, 60 giây ở capacity 4096 (20 giây ở các mức còn lại);
- `rmmod` bị từ chối khi còn file mở, gỡ xong không còn module, major, `/dev`, `/sys/class`;
- `dmesg` không có oops, BUG, WARNING.

Log lưu trong `logs/<tên>/` (`env.txt`, `test_cap*.log`, `dmesg_cap*.txt`).

Tùy chọn: `-s <giây>` đặt thời gian stress, `-c "<danh sách capacity>"`, `-o <tên thư mục log>`.
Ví dụ chạy nhanh: `sudo ./tests/run_all.sh -s 10 -c "4096"`.

Chạy riêng từng nhóm test (khi module đã nạp tay): `cd tests && ./t_basic`, `./t_block`,
`./t_atomic`, `./t_fault`, `./t_poll`, `./t_stress -s 60`.

## Bản driver cố ý lỗi

Để chứng minh bộ test phát hiện được lỗi thật:

```bash
sudo ./negative/run_negative.sh
```

Script build hai bản lỗi (`make bug-nolock`: bỏ lock; `make bug-sleep`: ngủ khi giữ lock),
chạy bộ test trên từng bản, rồi build lại bản đúng. Kết quả mong đợi: có test thất bại.
Nên chụp snapshot máy ảo trước, vì bản bỏ lock có thể gây oops.

## Các quyết định thiết kế

- Dùng mutex (không dùng spinlock) vì `copy_to_user`/`copy_from_user` có thể ngủ.
- `write` ≤ 64 byte chờ đủ chỗ cho cả lần ghi; `write` > 64 byte chỉ cần 1 byte trống và có thể ghi từng phần.
- `capacity` phải ≥ 64, để `write` 64 byte luôn thực hiện được.
- "Còn tiến trình ghi" nghĩa là còn file mở với quyền ghi (kể cả `O_RDWR`).
- `EFAULT` không làm đổi buffer: `head`/`count` chỉ cập nhật sau khi copy thành công.
- `poll` báo ghi được khi còn ít nhất 1 byte trống.
