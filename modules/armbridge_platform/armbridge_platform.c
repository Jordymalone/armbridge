#include <linux/atomic.h>
#include <linux/compiler.h>
#include <linux/device.h>
#include <linux/device/driver.h>
#include <linux/errno.h>
#include <linux/kstrtox.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>

/* Per-device state. */
struct armbridge_data {
	u32 value;
};

/* Counts all probe attempts, including failures. */
static atomic_t probe_attempts = ATOMIC_INIT(0);

/* Driver attributes. */
static ssize_t probe_attempts_show(struct device_driver *drv, char *buf)
{
	return sysfs_emit(buf, "%d\n", atomic_read(&probe_attempts));
}
static DRIVER_ATTR_RO(probe_attempts);

static struct attribute *armbridge_attrs[] = {
	&driver_attr_probe_attempts.attr,
	NULL,
};
ATTRIBUTE_GROUPS(armbridge);

/* Device attributes. */
static ssize_t value_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	struct armbridge_data *data = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%u\n", READ_ONCE(data->value));
}

static ssize_t value_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct armbridge_data *data = dev_get_drvdata(dev);
	u32 value;
	int ret;

	ret = kstrtou32(buf, 10, &value);
	if (ret)
		return ret;

	WRITE_ONCE(data->value, value);

	return count;
}
static DEVICE_ATTR_RW(value);

static struct attribute *armbridge_device_attrs[] = {
	&dev_attr_value.attr,
	NULL,
};
ATTRIBUTE_GROUPS(armbridge_device);

static int armbridge_probe(struct platform_device *pdev)
{
	struct armbridge_data *data;
	const char *label;
	int ret;

	atomic_inc(&probe_attempts);

	ret = of_property_read_string(pdev->dev.of_node, "label", &label);
	if (ret) {
		dev_err(&pdev->dev, "probe: cannot read label (%d)\n", ret);
		return ret;
	}

	/* Managed allocation, value starts at zero. */
	data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	/* Optional initial value; default is zero. */
	if (of_property_present(pdev->dev.of_node,
				"armbridge,initial-value")) {
		ret = of_property_read_u32(pdev->dev.of_node,
					  "armbridge,initial-value",
					  &data->value);
		if (ret) {
			dev_err(&pdev->dev,
				"probe: cannot read initial value (%d)\n",
				ret);
			return ret;
		}
	}

	/* Share state with sysfs callbacks. */
	platform_set_drvdata(pdev, data);

	dev_info(&pdev->dev, "probe: label=%s value=%u\n",
		 label, data->value);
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
		.groups = armbridge_groups,
		.dev_groups = armbridge_device_groups,
	},
};
module_platform_driver(armbridge_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ArmBridge Device Tree platform driver demo");