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

#define ARMBRIDGE_VRNG_BUF_SIZE 32
#define ARMBRIDGE_VRNG_TIMEOUT_MS 1000

struct armbridge_vrng {
	struct virtqueue *vq;
	struct completion have_data;
	struct miscdevice misc;
	/* Serializes readers: only one request may use data and have_data. */
	struct mutex lock;
	/* A buffer is on the queue and has not been taken by a reader yet. */
	bool busy;
	unsigned int data_len;
	u8 data[ARMBRIDGE_VRNG_BUF_SIZE];
};

static char *fault = "none";
module_param(fault, charp, 0444);
MODULE_PARM_DESC(fault, "fault to inject: none, probe_fail or no_kick");

static void armbridge_vrng_done(struct virtqueue *vq)
{
	struct armbridge_vrng *vi = vq->vdev->priv;
	unsigned int len;

	/* The callback can run with no used buffer, e.g. on a shared IRQ. */
	if (!virtqueue_get_buf(vq, &len))
		return;

	vi->data_len = len;
	complete(&vi->have_data);
}

static ssize_t armbridge_vrng_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	struct armbridge_vrng *vi = container_of(file->private_data,
						 struct armbridge_vrng, misc);
	struct scatterlist sg;
	size_t n;
	ssize_t ret;
	long left;

	if (mutex_lock_interruptible(&vi->lock))
		return -ERESTARTSYS;

	/*
	 * A reader killed while waiting leaves its buffer on the queue.
	 * Wait for that buffer instead of adding a second one.
	 */
	if (!vi->busy) {
		reinit_completion(&vi->have_data);
		sg_init_one(&sg, vi->data, sizeof(vi->data));
		ret = virtqueue_add_inbuf(vi->vq, &sg, 1, vi->data, GFP_KERNEL);
		if (ret)
			goto out;
		vi->busy = true;
		/* no_kick leaves the device unaware of the buffer, so it never answers. */
		if (strcmp(fault, "no_kick"))
			virtqueue_kick(vi->vq);
	}

	/*
	 * The queue callback completes have_data once the device fills data.
	 * Returns < 0 if killed, 0 on timeout, > 0 (jiffies left) on success.
	 * On either failure the buffer stays on the queue and busy stays set.
	 */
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
	vi->busy = false;

	n = min_t(size_t, count, vi->data_len);
	if (copy_to_user(ubuf, vi->data, n))
		ret = -EFAULT;
	else
		ret = n;
out:
	mutex_unlock(&vi->lock);
	return ret;
}

static const struct file_operations armbridge_vrng_fops = {
	.owner	= THIS_MODULE,
	.read	= armbridge_vrng_read,
	.llseek	= noop_llseek,
};

static int armbridge_vrng_probe(struct virtio_device *vdev)
{
	struct armbridge_vrng *vi;
	int ret;

	if (!strcmp(fault, "probe_fail")) {
		dev_err(&vdev->dev, "fault: probe failed!\n");
		return -EIO;
	}
	/* The device writes into vi->data, so vi cannot live on the stack. */
	vi = devm_kzalloc(&vdev->dev, sizeof(*vi), GFP_KERNEL);
	if (!vi)
		return -ENOMEM;
	init_completion(&vi->have_data);
	mutex_init(&vi->lock);

	vi->vq = virtio_find_single_vq(vdev, armbridge_vrng_done, "input");
	if (IS_ERR(vi->vq))
		return PTR_ERR(vi->vq);
	vdev->priv = vi;

	/*
	 * A reader can open the node as soon as it is registered and use
	 * the queue, so the device must see DRIVER_OK first.
	 */
	virtio_device_ready(vdev);

	vi->misc.minor = MISC_DYNAMIC_MINOR;
	vi->misc.name = "armbridge_vrng";
	vi->misc.fops = &armbridge_vrng_fops;
	vi->misc.parent = &vdev->dev;
	ret = misc_register(&vi->misc);
	if (ret) {
		/* remove() is not called when probe fails. */
		virtio_reset_device(vdev);
		vdev->config->del_vqs(vdev);
		return ret;
	}

	dev_info(&vdev->dev, "probe: device id %u, vq size %u\n",
		 vdev->id.device, virtqueue_get_vring_size(vi->vq));
	return 0;
}

static void armbridge_vrng_remove(struct virtio_device *vdev)
{
	struct armbridge_vrng *vi = vdev->priv;

	/* Remove the node first so no new reader can start. */
	misc_deregister(&vi->misc);
	/* virtio_dev_remove() warns if the device is not reset here. */
	virtio_reset_device(vdev);
	vdev->config->del_vqs(vdev);
	dev_info(&vdev->dev, "remove\n");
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
