#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

static int armbridge_probe(struct platform_device *pdev)
{
	const char *label;
	int ret;

	ret = of_property_read_string(pdev->dev.of_node, "label", &label);
	if (ret) {
		dev_err(&pdev->dev, "probe: cannot read label (%d)\n", ret);
		return ret;
	}

	dev_info(&pdev->dev, "probe: label=%s\n", label);
	return 0;
}

static void armbridge_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "remove: driver detached\n");
}

static const struct of_device_id armbridge_of_match[] = {
	{ .compatible = "armbridge,platform-demo" },
	{ }
};
MODULE_DEVICE_TABLE(of, armbridge_of_match);

static struct platform_driver armbridge_driver = {
	.probe = armbridge_probe,
	.remove = armbridge_remove,
	.driver = {
		.name = "armbridge-platform",
		.of_match_table = armbridge_of_match,
	},
};
module_platform_driver(armbridge_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ArmBridge Device Tree platform driver demo");