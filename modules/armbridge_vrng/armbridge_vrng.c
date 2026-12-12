// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/mod_devicetable.h>
#include <linux/virtio.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/string.h>
#include <linux/err.h>
#include <linux/scatterlist.h>

#define ARMBRIDGE_VRNG_BUF_SIZE 32

static char *fault = "none";
module_param(fault, charp, 0444);
MODULE_PARM_DESC(fault, "fault to inject: none or probe_fail");

static void armbridge_vrng_done(struct virtqueue *vq)
{
	unsigned int len;
	u8 *buf;

	/* The callback can run with no used buffer, e.g. on a shared IRQ. */
	buf = virtqueue_get_buf(vq, &len);
	if (!buf)
		return;

	dev_info(&vq->vdev->dev, "vq done: got %u bytes: %*ph\n",
		 len, (int)len, buf);
}

static int armbridge_vrng_probe(struct virtio_device *vdev)
{
	struct virtqueue *vq;
	struct scatterlist sg;
	u8 *buf;

	if (!strcmp(fault, "probe_fail")) {
		dev_err(&vdev->dev, "fault: probe failed!\n");
		return -EIO;
	}

	/* The device writes into this buffer, so it cannot live on the stack. */
	buf = devm_kzalloc(&vdev->dev, ARMBRIDGE_VRNG_BUF_SIZE, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	vq = virtio_find_single_vq(vdev, armbridge_vrng_done, "input");
	if (IS_ERR(vq))
		return PTR_ERR(vq);
	vdev->priv = vq;

	/* The device must see DRIVER_OK before probe uses the queue. */
	virtio_device_ready(vdev);

	sg_init_one(&sg, buf, ARMBRIDGE_VRNG_BUF_SIZE);
	/* The queue is empty, so there is always room for one buffer. */
	virtqueue_add_inbuf(vq, &sg, 1, buf, GFP_KERNEL);
	virtqueue_kick(vq);

	dev_info(&vdev->dev, "probe: device id %u, vq size %u\n",
		 vdev->id.device, virtqueue_get_vring_size(vq));
	return 0;
}

static void armbridge_vrng_remove(struct virtio_device *vdev)
{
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
