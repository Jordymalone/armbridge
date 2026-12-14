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

#define ARMBRIDGE_VRNG_BUF_SIZE 32

struct armbridge_vrng {
	struct virtqueue *vq;
	struct completion have_data;
	unsigned int data_len;
	u8 data[ARMBRIDGE_VRNG_BUF_SIZE];
};

static char *fault = "none";
module_param(fault, charp, 0444);
MODULE_PARM_DESC(fault, "fault to inject: none or probe_fail");

static void armbridge_vrng_done(struct virtqueue *vq)
{
	struct armbridge_vrng *vi = vq->vdev->priv;
	unsigned int len;
	u8 *buf;

	/* The callback can run with no used buffer, e.g. on a shared IRQ. */
	buf = virtqueue_get_buf(vq, &len);
	if (!buf)
		return;

	dev_info(&vq->vdev->dev, "vq done: got %u bytes: %*ph\n",
		 len, (int)len, buf);

	vi->data_len = len;
	complete(&vi->have_data);
}

static int armbridge_vrng_probe(struct virtio_device *vdev)
{
	struct armbridge_vrng *vi;
	struct scatterlist sg;

	if (!strcmp(fault, "probe_fail")) {
		dev_err(&vdev->dev, "fault: probe failed!\n");
		return -EIO;
	}
	/* The device writes into vi->data, so vi cannot live on the stack. */
	vi = devm_kzalloc(&vdev->dev, sizeof(*vi), GFP_KERNEL);
	if (!vi)
		return -ENOMEM;
	init_completion(&vi->have_data);

	vi->vq = virtio_find_single_vq(vdev, armbridge_vrng_done, "input");
	if (IS_ERR(vi->vq))
		return PTR_ERR(vi->vq);
	vdev->priv = vi;

	/* The device must see DRIVER_OK before probe uses the queue. */
	virtio_device_ready(vdev);

	sg_init_one(&sg, vi->data, ARMBRIDGE_VRNG_BUF_SIZE);
	/* The queue is empty, so there is always room for one buffer. */
	virtqueue_add_inbuf(vi->vq, &sg, 1, vi->data, GFP_KERNEL);
	virtqueue_kick(vi->vq);

	dev_info(&vdev->dev, "probe: device id %u, vq size %u\n",
		 vdev->id.device, virtqueue_get_vring_size(vi->vq));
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
