# sbpipe

Character device driver Linux hoạt động như pipe: hai thiết bị `/dev/sbpipe0` và `/dev/sbpipe1`,
mỗi thiết bị có ring buffer, mutex và wait queue riêng; hỗ trợ `O_NONBLOCK`, `poll()`.
Bài tập lớn cuối học phần Lập trình điều khiển thiết bị, HK I 2026–2027.

## Nền tảng

Máy ảo Ubuntu 26.04.1 LTS (VirtualBox), x86-64 (không dùng QEMU), kernel `7.0.0-48-generic`,
gcc 15.2.0, 4 CPU. Không kiểm thử trên máy một CPU vì race condition khó xuất hiện.

## Cấu trúc

| Đường dẫn | Nội dung |
|---|---|
| `src/sbpipe.c`, `src/Makefile` | Driver |
| `Makefile` | Biên dịch module |
| `tests/t_*.c`, `tests/common.h`, `tests/Makefile` | Bộ test C (pthreads) |
| `tests/t_lifecycle.sh` | Test tham số sai và gỡ module |
| `tests/run_all.sh` | Script duy nhất chạy toàn bộ bộ test |
| `negative/run_negative.sh` | Chạy bộ test trên bản driver cố ý lỗi |
| `logs/` | Log các lần chạy |

## Chuẩn bị

```bash
sudo apt install build-essential linux-headers-$(uname -r) git
git clone https://github.com/phamkhanh2206/sbpipe_linux_driver.git
cd sbpipe_linux_driver
```

Cần quyền root để nạp module và chạy test. Nếu bật Secure Boot, module chưa ký sẽ bị từ chối khi `insmod`.

Các lệnh dưới đây chạy từ thư mục gốc của repository.

## Biên dịch

```bash
make          # tạo src/sbpipe.ko (build với W=1)
make tests    # biên dịch các chương trình test
make clean    # xóa sản phẩm biên dịch của module
make -C tests clean   # xóa các chương trình test
```

`sbpipe.c` không có cảnh báo của trình biên dịch. kbuild có thể in cảnh báo về môi trường
(phiên bản compiler, pahole) và bỏ qua BTF do không có `vmlinux`.

## Nạp, thử và gỡ module

```bash
sudo insmod src/sbpipe.ko                 # capacity mặc định 4096
cat /sys/module/sbpipe/parameters/capacity
ls -l /dev/sbpipe*
sudo chmod 666 /dev/sbpipe0 /dev/sbpipe1
printf hello > /dev/sbpipe0 && cat /dev/sbpipe0    # in ra: hello
sudo rmmod sbpipe
```

Chọn dung lượng buffer khác (64..1048576 byte), sau khi đã gỡ module:

```bash
sudo insmod src/sbpipe.ko capacity=256
```

Thử chế độ chờ bằng hai terminal (module đã nạp và đã `chmod`):

```bash
# Terminal 1: giữ thiết bị mở để ghi, sau đó gõ từng dòng
cat > /dev/sbpipe0

# Terminal 2: đọc, ngủ khi buffer rỗng
cat /dev/sbpipe0
```

Nhấn Ctrl+D ở terminal 1 để đóng writer; terminal 2 nhận EOF và kết thúc.

## Chạy bộ test

Sau khi đã `make`:

```bash
sudo ./tests/run_all.sh
echo $?        # 0 khi tất cả đạt, khác 0 khi có lỗi
```

Script tự biên dịch test, gỡ module nếu đang nạp, rồi chạy ở ba mức capacity 4096, 256, 64.
Script xóa bộ đệm `dmesg` (`dmesg -C`) trong khi chạy. Hãy đóng mọi chương trình đang mở
`/dev/sbpipe*` trước khi chạy.

Nội dung kiểm tra:

- `read`/`write`/`poll`, `O_NONBLOCK`, signal, `EFAULT`, `lseek`, hai thiết bị độc lập;
- ghi tối đa 64 byte không bị xen kẽ;
- stress 4 writer và 4 reader với bản ghi tự kiểm chứng (60 giây ở capacity 4096, 20 giây ở các mức còn lại);
- `capacity=32` bị từ chối; `rmmod` bị từ chối khi còn file mở; gỡ xong không để lại tài nguyên;
- `dmesg` không có oops, BUG, WARNING.

Tùy chọn:

| Tùy chọn | Ý nghĩa | Mặc định |
|---|---|---|
| `-s <giây>` | Thời gian stress (tối đa 20 giây với capacity khác 4096) | 60 |
| `-c "<danh sách>"` | Các mức capacity | `"4096 256 64"` |
| `-o <tên>` | Tên thư mục log trong `logs/` | ngày giờ chạy |

Chạy nhanh: `sudo ./tests/run_all.sh -s 10 -c "4096"`. Lần chạy nhanh này không đáp ứng yêu cầu
stress tối thiểu 60 giây.

Log nằm trong `logs/<tên>/`: `env.txt`, `test_cap*.log`, `dmesg_cap*.txt`.
Để lưu cả đầu ra terminal:

```bash
sudo ./tests/run_all.sh 2>&1 | tee console.log
echo ${PIPESTATUS[0]}    # mã thoát của run_all.sh
```

Chạy riêng một chương trình test:

```bash
make tests
sudo insmod src/sbpipe.ko
sudo ./tests/t_basic          # hoặc t_block, t_atomic, t_fault, t_poll
sudo ./tests/t_stress -s 60
sudo rmmod sbpipe
```

## Bản driver cố ý lỗi

Để chứng minh bộ test phát hiện được lỗi thật. **Nên chụp snapshot máy ảo trước**, vì bản bỏ lock
có thể gây oops.

```bash
sudo ./negative/run_negative.sh
```

Script build hai bản lỗi (`make bug-nolock`: bỏ lock; `make bug-sleep`: ngủ khi giữ lock),
chạy test trên từng bản ở capacity 4096, rồi build lại bản đúng.

- Kết quả mong đợi: cả hai bản đều có dòng `not ok`. Xem kết quả trong các dòng này, không dựa vào
  mã thoát của `run_negative.sh`.
- Chạy lâu hơn bản đúng vì nhiều test phải đợi hết timeout.
- Log được ghi vào `logs/bug_nolock/` và `logs/bug_sleep/`. Chạy lại sẽ ghi nối vào `test_cap4096.log`
  cũ và ghi đè `env.txt`, `dmesg_cap4096.txt`; hãy sao lưu log cũ trước.

## Các quyết định thiết kế

- Dùng mutex (không dùng spinlock) vì `copy_to_user`/`copy_from_user` có thể ngủ.
- `write` ≤ 64 byte chờ đủ chỗ cho cả lần ghi; `write` > 64 byte chỉ cần 1 byte trống và có thể ghi từng phần.
- `capacity` phải ≥ 64, để `write` 64 byte luôn thực hiện được.
- "Còn tiến trình ghi" nghĩa là còn file mở với quyền ghi (kể cả `O_RDWR`).
- `EFAULT` không làm đổi buffer: `head`/`count` chỉ cập nhật sau khi copy thành công.
- `poll` báo ghi được khi còn ít nhất 1 byte trống.
