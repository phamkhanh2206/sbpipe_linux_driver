// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/uaccess.h>
#include <linux/errno.h>

#define DRV_NAME	"sbpipe"
#define NDEVS		2
#define ATOMIC_MAX	64
#define MAX_CAPACITY	(1U << 20)

static unsigned int capacity = 4096;
module_param(capacity, uint, 0444);
MODULE_PARM_DESC(capacity, "Ring buffer size in bytes per device (64..1048576)");

struct sbpipe_dev {
	struct cdev cdev;
	dev_t devt;
	struct mutex lock;		/* bao ve buf, head, count, nwriters */
	wait_queue_head_t rd_wq;
	wait_queue_head_t wr_wq;
	u8 *buf;
	size_t cap;
	size_t head;
	size_t count;
	unsigned int nwriters;		/* so file dang mo voi quyen ghi */
};

static struct sbpipe_dev devs[NDEVS];
static dev_t base_dev;
static struct class *sb_class;

/*
 * Kiem thu bo test:
 *   -DBUG_NOLOCK          bo lock
 *   -DBUG_SLEEP_IN_LOCK   ngu khi dang giu lock
 */
static inline int sb_lock(struct sbpipe_dev *dev)
{
#ifdef BUG_NOLOCK
	return 0;
#else
	return mutex_lock_interruptible(&dev->lock);
#endif
}

static inline void sb_unlock(struct sbpipe_dev *dev)
{
#ifndef BUG_NOLOCK
	mutex_unlock(&dev->lock);
#endif
}

/*
 * Goi khi dang giu lock. Tra ve 0 va van giu lock (count == 0 nghia la EOF),
 * hoac -errno va da nha lock.
 */
static int sb_wait_data(struct sbpipe_dev *dev, struct file *filp)
{
	while (dev->count == 0) {
		if (dev->nwriters == 0)
			return 0;
		if (filp->f_flags & O_NONBLOCK) {
			sb_unlock(dev);
			return -EAGAIN;
		}
#ifdef BUG_SLEEP_IN_LOCK
		if (wait_event_interruptible(dev->rd_wq,
				READ_ONCE(dev->count) > 0 ||
				READ_ONCE(dev->nwriters) == 0)) {
			sb_unlock(dev);
			return -ERESTARTSYS;
		}
		continue;
#endif
		sb_unlock(dev);		/* phai nha lock truoc khi ngu */
		if (wait_event_interruptible(dev->rd_wq,
				READ_ONCE(dev->count) > 0 ||
				READ_ONCE(dev->nwriters) == 0))
			return -ERESTARTSYS;
		if (sb_lock(dev))
			return -ERESTARTSYS;
	}
	return 0;
}

static int sb_wait_space(struct sbpipe_dev *dev, struct file *filp, size_t need)
{
	while (dev->cap - dev->count < need) {
		if (filp->f_flags & O_NONBLOCK) {
			sb_unlock(dev);
			return -EAGAIN;
		}
		sb_unlock(dev);
		if (wait_event_interruptible(dev->wr_wq,
				dev->cap - READ_ONCE(dev->count) >= need))
			return -ERESTARTSYS;
		if (sb_lock(dev))
			return -ERESTARTSYS;
	}
	return 0;
}

static int sbpipe_open(struct inode *inode, struct file *filp)
{
	struct sbpipe_dev *dev;

	dev = container_of(inode->i_cdev, struct sbpipe_dev, cdev);
	filp->private_data = dev;

	mutex_lock(&dev->lock);
	if (filp->f_mode & FMODE_WRITE)
		dev->nwriters++;
	mutex_unlock(&dev->lock);

	return stream_open(inode, filp);
}

static int sbpipe_release(struct inode *inode, struct file *filp)
{
	struct sbpipe_dev *dev = filp->private_data;
	bool last_writer = false;

	mutex_lock(&dev->lock);
	if (filp->f_mode & FMODE_WRITE) {
		dev->nwriters--;
		last_writer = (dev->nwriters == 0);
	}
	mutex_unlock(&dev->lock);

	if (last_writer)
		wake_up_interruptible(&dev->rd_wq);
	return 0;
}

static ssize_t sbpipe_read(struct file *filp, char __user *ubuf,
			   size_t count, loff_t *ppos)
{
	struct sbpipe_dev *dev = filp->private_data;
	size_t n, first;
	int ret;

	if (count == 0)
		return 0;

	if (sb_lock(dev))
		return -ERESTARTSYS;
	ret = sb_wait_data(dev, filp);
	if (ret)
		return ret;
	if (dev->count == 0) {
		sb_unlock(dev);
		return 0;
	}

	n = min_t(size_t, count, dev->count);
	first = min_t(size_t, n, dev->cap - dev->head);
	if (copy_to_user(ubuf, dev->buf + dev->head, first) ||
	    (n > first && copy_to_user(ubuf + first, dev->buf, n - first))) {
		sb_unlock(dev);
		return -EFAULT;
	}
	dev->head = (dev->head + n) % dev->cap;
	dev->count -= n;
	sb_unlock(dev);

	wake_up_interruptible(&dev->wr_wq);
	return n;
}

static ssize_t sbpipe_write(struct file *filp, const char __user *ubuf,
			    size_t count, loff_t *ppos)
{
	struct sbpipe_dev *dev = filp->private_data;
	size_t need, n, tail, first;
	int ret;

	if (count == 0)
		return 0;

	if (sb_lock(dev))
		return -ERESTARTSYS;

	/* <= 64 byte: can du cho cho toan bo; > 64 byte: chi can 1 byte */
	need = (count <= ATOMIC_MAX) ? count : 1;
	ret = sb_wait_space(dev, filp, need);
	if (ret)
		return ret;

	n = min_t(size_t, count, dev->cap - dev->count);
	tail = (dev->head + dev->count) % dev->cap;
	first = min_t(size_t, n, dev->cap - tail);
	if (copy_from_user(dev->buf + tail, ubuf, first) ||
	    (n > first && copy_from_user(dev->buf, ubuf + first, n - first))) {
		sb_unlock(dev);
		return -EFAULT;
	}
	dev->count += n;		/* chi commit sau khi copy thanh cong */
	sb_unlock(dev);

	wake_up_interruptible(&dev->rd_wq);
	return n;
}

static __poll_t sbpipe_poll(struct file *filp, poll_table *wait)
{
	struct sbpipe_dev *dev = filp->private_data;
	__poll_t mask = 0;
	size_t count;
	unsigned int nwriters;

	poll_wait(filp, &dev->rd_wq, wait);	/* dang ky truoc khi doc trang thai */
	poll_wait(filp, &dev->wr_wq, wait);

	count = READ_ONCE(dev->count);
	nwriters = READ_ONCE(dev->nwriters);

	if (filp->f_mode & FMODE_READ) {
		if (count > 0)
			mask |= EPOLLIN | EPOLLRDNORM;
		else if (nwriters == 0)
			mask |= EPOLLHUP;
	}
	if ((filp->f_mode & FMODE_WRITE) && dev->cap - count > 0)
		mask |= EPOLLOUT | EPOLLWRNORM;
	return mask;
}

/* .llseek de trong: stream_open() lam lseek tra ESPIPE */
static const struct file_operations sbpipe_fops = {
	.owner		= THIS_MODULE,
	.open		= sbpipe_open,
	.release	= sbpipe_release,
	.read		= sbpipe_read,
	.write		= sbpipe_write,
	.poll		= sbpipe_poll,
};

static int __init sbpipe_init(void)
{
	struct device *d;
	int ret, i;

	if (capacity < ATOMIC_MAX || capacity > MAX_CAPACITY) {
		pr_err(DRV_NAME ": capacity must be in %u..%u\n",
		       ATOMIC_MAX, MAX_CAPACITY);
		return -EINVAL;
	}

	for (i = 0; i < NDEVS; i++) {
		mutex_init(&devs[i].lock);
		init_waitqueue_head(&devs[i].rd_wq);
		init_waitqueue_head(&devs[i].wr_wq);
		devs[i].cap = capacity;
		devs[i].head = devs[i].count = 0;
		devs[i].nwriters = 0;
		devs[i].buf = kmalloc(capacity, GFP_KERNEL);
		if (!devs[i].buf) {
			ret = -ENOMEM;
			goto err_bufs;
		}
	}

	ret = alloc_chrdev_region(&base_dev, 0, NDEVS, DRV_NAME);
	if (ret < 0) {
		i = NDEVS;
		goto err_bufs;
	}

	for (i = 0; i < NDEVS; i++) {
		devs[i].devt = MKDEV(MAJOR(base_dev), MINOR(base_dev) + i);
		cdev_init(&devs[i].cdev, &sbpipe_fops);
		devs[i].cdev.owner = THIS_MODULE;
		ret = cdev_add(&devs[i].cdev, devs[i].devt, 1);
		if (ret < 0)
			goto err_cdevs;
	}

	sb_class = class_create(DRV_NAME);
	if (IS_ERR(sb_class)) {
		ret = PTR_ERR(sb_class);
		i = NDEVS;
		goto err_cdevs;
	}

	for (i = 0; i < NDEVS; i++) {
		d = device_create(sb_class, NULL, devs[i].devt, NULL,
				  DRV_NAME "%d", i);
		if (IS_ERR(d)) {
			ret = PTR_ERR(d);
			goto err_devices;
		}
	}

	pr_info(DRV_NAME ": loaded, major=%u, capacity=%u\n",
		MAJOR(base_dev), capacity);
	return 0;

err_devices:
	while (i-- > 0)
		device_destroy(sb_class, devs[i].devt);
	class_destroy(sb_class);
	i = NDEVS;
err_cdevs:
	while (i-- > 0)
		cdev_del(&devs[i].cdev);
	unregister_chrdev_region(base_dev, NDEVS);
	i = NDEVS;
err_bufs:
	while (i-- > 0)
		kfree(devs[i].buf);
	return ret;
}

static void __exit sbpipe_exit(void)
{
	int i;

	for (i = NDEVS - 1; i >= 0; i--)
		device_destroy(sb_class, devs[i].devt);
	class_destroy(sb_class);
	for (i = NDEVS - 1; i >= 0; i--)
		cdev_del(&devs[i].cdev);
	unregister_chrdev_region(base_dev, NDEVS);
	for (i = 0; i < NDEVS; i++)
		kfree(devs[i].buf);
	pr_info(DRV_NAME ": unloaded\n");
}

module_init(sbpipe_init);
module_exit(sbpipe_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("sbpipe: pipe-like character device");
