// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/mod_devicetable.h>
#include <linux/virtio.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/string.h>
#include <linux/err.h>
#include <linux/scatterlist.h>
#include <linux/completion.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/jiffies.h>
#include <linux/kfifo.h>
#include <linux/spinlock.h>
#include <linux/bits.h>
#include <linux/kref.h>
#include <linux/slab.h>

#define ARMBRIDGE_VRNG_BUF_SIZE 32
#define ARMBRIDGE_VRNG_TIMEOUT_MS 1000
#define ARMBRIDGE_VRNG_NR_BUFS 4
#define ARMBRIDGE_VRNG_FIFO_SIZE 1024

struct armbridge_vrng {
	struct virtqueue *vq;
	struct completion have_data;
	struct miscdevice misc;
	/* Serializes readers: only one may wait on have_data at a time. */
	struct mutex lock;

	/* Buffers lent to the device; the token of bufs[i] is bufs[i] itself. */
	u8 bufs[ARMBRIDGE_VRNG_NR_BUFS][ARMBRIDGE_VRNG_BUF_SIZE];
	/* Random bytes taken from returned buffers, waiting for a reader. */
	DECLARE_KFIFO(fifo, u8, ARMBRIDGE_VRNG_FIFO_SIZE);
	/* Protects the virtqueue, fifo, held and dead; taken from the callback too. */
	spinlock_t vq_lock;
	/* Bit i set: bufs[i] is not on the queue and must be lent again. */
	unsigned long held;
	/* Set by remove() once the virtqueue is gone; read() then gives up. */
	bool dead;

	/* One reference for the bound device and one per open file. */
	struct kref ref;
};

static char *fault = "none";
module_param(fault, charp, 0444);
MODULE_PARM_DESC(fault,
		 "fault to inject: none, probe_fail, no_kick, lock_no_irqsave, sleep_in_cb, leak_on_remove or skip_del_vqs");

/*
 * read() takes vq_lock through these. fault=lock_no_irqsave keeps
 * interrupts on while the lock is held, so the callback can interrupt
 * read() on the same CPU and spin on it; lockdep reports this.
 */
static void armbridge_vrng_lock(struct armbridge_vrng *vi, unsigned long *flags)
{
	if (!strcmp(fault, "lock_no_irqsave"))
		spin_lock(&vi->vq_lock);
	else
		spin_lock_irqsave(&vi->vq_lock, *flags);
}

static void armbridge_vrng_unlock(struct armbridge_vrng *vi, unsigned long flags)
{
	if (!strcmp(fault, "lock_no_irqsave"))
		spin_unlock(&vi->vq_lock);
	else
		spin_unlock_irqrestore(&vi->vq_lock, flags);
}

/* Lend bufs[i] to the device. Called with vq_lock held. */
static int armbridge_vrng_lend(struct armbridge_vrng *vi, unsigned int i)
{
	struct scatterlist sg;

	sg_init_one(&sg, vi->bufs[i], ARMBRIDGE_VRNG_BUF_SIZE);
	return virtqueue_add_inbuf(vi->vq, &sg, 1, vi->bufs[i], GFP_ATOMIC);
}

/*
 * Lend back every held buffer while the fifo still has room for all of
 * them, then kick once. Called with vq_lock held.
 */
static void armbridge_vrng_refill(struct armbridge_vrng *vi)
{
	bool lent = false;
	unsigned int i;

	for_each_set_bit(i, &vi->held, ARMBRIDGE_VRNG_NR_BUFS) {
		if (kfifo_avail(&vi->fifo) < ARMBRIDGE_VRNG_NR_BUFS * ARMBRIDGE_VRNG_BUF_SIZE)
			break;
		if (armbridge_vrng_lend(vi, i))
			break;
		__clear_bit(i, &vi->held);
		lent = true;
	}
	if (lent && strcmp(fault, "no_kick"))
		virtqueue_kick(vi->vq);
}

static void armbridge_vrng_done(struct virtqueue *vq)
{
	struct armbridge_vrng *vi = vq->vdev->priv;
	unsigned long flags;
	unsigned int len, i;
	bool filled = false, lent = false;
	u8 *buf;

	/*
	 * fault=sleep_in_cb: take the readers' mutex here, in interrupt
	 * context. mutex_lock() may sleep, so this is a bug on purpose.
	 */
	if (!strcmp(fault, "sleep_in_cb")) {
		mutex_lock(&vi->lock);
		mutex_unlock(&vi->lock);
	}

	spin_lock_irqsave(&vi->vq_lock, flags);
	/* One interrupt may cover several returned buffers: take them all. */
	while ((buf = virtqueue_get_buf(vq, &len))) {
		i = (buf - vi->bufs[0]) / ARMBRIDGE_VRNG_BUF_SIZE;
		/* Room for every lent buffer was reserved before lending it. */
		kfifo_in(&vi->fifo, buf, len);
		filled = true;
		if (kfifo_avail(&vi->fifo) < ARMBRIDGE_VRNG_NR_BUFS * ARMBRIDGE_VRNG_BUF_SIZE ||
		    armbridge_vrng_lend(vi, i))
			__set_bit(i, &vi->held);
		else
			lent = true;
	}
	if (lent && strcmp(fault, "no_kick"))
		virtqueue_kick(vq);
	spin_unlock_irqrestore(&vi->vq_lock, flags);

	if (filled)
		complete(&vi->have_data);
}

static ssize_t armbridge_vrng_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	struct armbridge_vrng *vi = container_of(file->private_data,
						 struct armbridge_vrng, misc);
	u8 tmp[ARMBRIDGE_VRNG_BUF_SIZE];
	unsigned long flags;
	unsigned int n;
	ssize_t ret;
	long left;

	if (mutex_lock_interruptible(&vi->lock))
		return -ERESTARTSYS;

	for (;;) {
		armbridge_vrng_lock(vi, &flags);
		/* remove() has deleted the virtqueue: do not touch it again. */
		if (vi->dead) {
			armbridge_vrng_unlock(vi, flags);
			ret = -ENODEV;
			goto out;
		}
		if (!kfifo_is_empty(&vi->fifo))
			break;
		/*
		 * Reset have_data while still holding vq_lock: the callback
		 * fills the fifo under the same lock, so its complete() can
		 * only come after this reset and is never lost.
		 */
		reinit_completion(&vi->have_data);
		armbridge_vrng_unlock(vi, flags);

		/* Returns < 0 if killed, 0 on timeout, > 0 (jiffies left) on success. */
		left = wait_for_completion_killable_timeout(&vi->have_data,
				msecs_to_jiffies(ARMBRIDGE_VRNG_TIMEOUT_MS));
		if (left < 0) {
			ret = left;
			goto out;
		}
		if (left == 0) {
			ret = -ETIMEDOUT;
			goto out;
		}
	}
	/* Still holding vq_lock: take at most one buffer's worth of bytes. */
	n = kfifo_out(&vi->fifo, tmp, min_t(size_t, count, sizeof(tmp)));
	/* Lend held buffers back while the fifo has room for all of them. */
	armbridge_vrng_refill(vi);
	armbridge_vrng_unlock(vi, flags);

	/* copy_to_user() may sleep, so it must run without vq_lock. */
	if (copy_to_user(ubuf, tmp, n))
		ret = -EFAULT;
	else
		ret = n;
out:
	mutex_unlock(&vi->lock);
	return ret;
}

/* Called by kref_put() when the last user of vi is gone. */
static void armbridge_vrng_free(struct kref *ref)
{
	struct armbridge_vrng *vi = container_of(ref, struct armbridge_vrng, ref);

	kfree(vi);
}

static int armbridge_vrng_open(struct inode *inode, struct file *file)
{
	struct armbridge_vrng *vi = container_of(file->private_data,
						 struct armbridge_vrng, misc);

	/* misc_open() holds misc_mtx here, so remove() cannot free vi meanwhile. */
	kref_get(&vi->ref);
	return 0;
}

static int armbridge_vrng_release(struct inode *inode, struct file *file)
{
	struct armbridge_vrng *vi = container_of(file->private_data,
						 struct armbridge_vrng, misc);

	kref_put(&vi->ref, armbridge_vrng_free);
	return 0;
}

static const struct file_operations armbridge_vrng_fops = {
	.owner	= THIS_MODULE,
	.open	= armbridge_vrng_open,
	.read	= armbridge_vrng_read,
	.release = armbridge_vrng_release,
	.llseek	= noop_llseek,
};

static int armbridge_vrng_probe(struct virtio_device *vdev)
{
	struct armbridge_vrng *vi;
	unsigned long flags;
	int ret;

	if (!strcmp(fault, "probe_fail")) {
		dev_err(&vdev->dev, "fault: probe failed!\n");
		return -EIO;
	}
	/* The device writes into vi->bufs, so vi cannot live on the stack. */
	vi = kzalloc(sizeof(*vi), GFP_KERNEL);
	if (!vi)
		return -ENOMEM;
	/* The bound device holds the first reference; remove() drops it. */
	kref_init(&vi->ref);
	init_completion(&vi->have_data);
	mutex_init(&vi->lock);
	spin_lock_init(&vi->vq_lock);
	INIT_KFIFO(vi->fifo);

	vi->vq = virtio_find_single_vq(vdev, armbridge_vrng_done, "input");
	if (IS_ERR(vi->vq)) {
		ret = PTR_ERR(vi->vq);
		goto err_free;
	}
	vdev->priv = vi;

	/*
	 * The device must see DRIVER_OK before it is notified: the refill
	 * below kicks it, and a reader may use the queue as soon as the
	 * node is registered.
	 */
	virtio_device_ready(vdev);

	/* Start with every buffer held, then lend them all out. */
	spin_lock_irqsave(&vi->vq_lock, flags);
	vi->held = GENMASK(ARMBRIDGE_VRNG_NR_BUFS - 1, 0);
	armbridge_vrng_refill(vi);
	spin_unlock_irqrestore(&vi->vq_lock, flags);

	vi->misc.minor = MISC_DYNAMIC_MINOR;
	vi->misc.name = "armbridge_vrng";
	vi->misc.fops = &armbridge_vrng_fops;
	vi->misc.parent = &vdev->dev;
	ret = misc_register(&vi->misc);
	if (ret) {
		/* remove() is not called when probe fails. */
		virtio_reset_device(vdev);
		vdev->config->del_vqs(vdev);
		goto err_free;
	}

	dev_info(&vdev->dev, "probe: device id %u, vq size %u\n",
		 vdev->id.device, virtqueue_get_vring_size(vi->vq));
	return 0;

err_free:
	kfree(vi);
	return ret;
}

static void armbridge_vrng_remove(struct virtio_device *vdev)
{
	struct armbridge_vrng *vi = vdev->priv;
	unsigned long flags;

	/* Remove the node first so no new reader can start. */
	misc_deregister(&vi->misc);

	/* Readers that still hold the file must stop using the queue. */
	spin_lock_irqsave(&vi->vq_lock, flags);
	vi->dead = true;
	spin_unlock_irqrestore(&vi->vq_lock, flags);
	complete(&vi->have_data);

	/* virtio_dev_remove() warns if the device is not reset here. */
	virtio_reset_device(vdev);
	/*
	 * fault=skip_del_vqs: leave the virtqueue and its IRQ registered,
	 * so the next probe adds a second handler for the same IRQ.
	 */
	if (strcmp(fault, "skip_del_vqs"))
		vdev->config->del_vqs(vdev);
	dev_info(&vdev->dev, "remove\n");

	/*
	 * fault=leak_on_remove: keep the device's reference, so vi is
	 * never freed.
	 */
	if (!strcmp(fault, "leak_on_remove"))
		return;

	/* Drop the device's reference; an open file may still hold vi. */
	kref_put(&vi->ref, armbridge_vrng_free);
}

static const struct virtio_device_id armbridge_vrng_id_table[] = {
	{ VIRTIO_ID_RNG, VIRTIO_DEV_ANY_ID },
	{ }
};

static struct virtio_driver armbridge_vrng_driver = {
	.driver.name	= KBUILD_MODNAME,
	.id_table	= armbridge_vrng_id_table,
	.probe		= armbridge_vrng_probe,
	.remove		= armbridge_vrng_remove,
};

module_virtio_driver(armbridge_vrng_driver);
MODULE_DEVICE_TABLE(virtio, armbridge_vrng_id_table);
MODULE_LICENSE("GPL");
