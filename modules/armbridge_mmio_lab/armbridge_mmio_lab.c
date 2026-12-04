#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/virtio_mmio.h>

#define ARM_BRIDGE_VIRTIO_MAGIC 0x74726976U

static const struct of_device_id armbridge_mmio_of_match[] = {
	{ .compatible = "armbridge,virtio-mmio-lab" },
	{ }
};
MODULE_DEVICE_TABLE(of, armbridge_mmio_of_match);

static int armbridge_mmio_probe(struct platform_device *pdev)
{
	void __iomem *base;
	u32 magic;
	u32 device_id;

	if (!of_match_device(armbridge_mmio_of_match, &pdev->dev))
		return -ENODEV;

	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);

	magic = readl(base + VIRTIO_MMIO_MAGIC_VALUE);
	if (magic != ARM_BRIDGE_VIRTIO_MAGIC)
		return dev_err_probe(&pdev->dev, -ENODEV,
				     "unexpected MagicValue=0x%08x\n", magic);

	device_id = readl(base + VIRTIO_MMIO_DEVICE_ID);
	if (device_id != 0)
		return dev_err_probe(&pdev->dev, -ENODEV,
				     "transport already has DeviceID=%u\n",
				     device_id);

	dev_info(&pdev->dev, "MagicValue=0x%08x DeviceID=%u\n",
		 magic, device_id);
	return 0;
}

static struct platform_driver armbridge_mmio_driver = {
	.probe = armbridge_mmio_probe,
	.driver = {
		.name = "armbridge-mmio-lab",
		.of_match_table = armbridge_mmio_of_match,
	},
};
module_platform_driver(armbridge_mmio_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ArmBridge virtio-mmio register read lab");
