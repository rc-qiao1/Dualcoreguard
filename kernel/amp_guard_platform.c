#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
static int amp_guard_plat_probe(struct platform_device *pdev)
{
    const char *name = NULL;
    u32 warn = 0, fault = 0;
    of_property_read_string(pdev->dev.of_node, "guard,name", &name);
    of_property_read_u32(pdev->dev.of_node, "guard,warn-temp", &warn);
    of_property_read_u32(pdev->dev.of_node, "guard,fault-temp", &fault);
    dev_info(&pdev->dev, "amp_guard platform probe name=%s warn=%u fault=%u\n",
             name ? name : "?", warn, fault);
    return 0;
}
static int amp_guard_plat_remove(struct platform_device *pdev)
{
    dev_info(&pdev->dev, "amp_guard platform remove\n");
    return 0;
}
static const struct of_device_id amp_guard_of_match[] = {
    { .compatible = "dualcoreguard,amp-guard" },
    { }
};
MODULE_DEVICE_TABLE(of, amp_guard_of_match);
static struct platform_driver amp_guard_plat_driver = {
    .probe = amp_guard_plat_probe,
    .remove = amp_guard_plat_remove,
    .driver = {
        .name = "amp_guard_platform",
        .of_match_table = amp_guard_of_match,
    },
};
module_platform_driver(amp_guard_plat_driver);
MODULE_LICENSE("GPL");
