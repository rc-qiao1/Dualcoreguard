#include <linux/module.h>
#include <linux/rpmsg.h>
#include <linux/workqueue.h>
#include "guard_proto.h"
static struct rpmsg_device *g_rpdev;
static uint16_t g_seq = 200;
static struct delayed_work g_work;
static int g_retry;
static int g_acked;
static uint8_t g_cfg_buf[GUARD_FRAME_MAX];
static int g_cfg_len;
static void send_work(struct work_struct *w)
{
    if (!g_rpdev) return;
    if (g_acked) {
        uint8_t buf[GUARD_FRAME_MAX];
        struct guard_config_payload cfg = { .warn_temp_c = 25, .fault_temp_c = 28, .version = 3 };
        int n = guard_frame_pack(GUARD_MSG_CONFIG, g_seq++, &cfg, sizeof(cfg), buf, sizeof(buf));
        buf[n - 1] ^= 0xFF;
        pr_info("rpmsg_test: send bad-crc config ret=%d\n", rpmsg_send(g_rpdev->ept, buf, n));
        return;
    }
    if (g_retry >= 3) {
        pr_info("rpmsg_test: config ack timeout after 3 retries\n");
        return;
    }
    pr_info("rpmsg_test: send config try=%d ret=%d\n", g_retry,
            rpmsg_send(g_rpdev->ept, g_cfg_buf, g_cfg_len));
    g_retry++;
    schedule_delayed_work(&g_work, msecs_to_jiffies(1000));
}
static int rpmsg_test_cb(struct rpmsg_device *rpdev, void *data, int len, void *priv, u32 src)
{
    uint8_t type, plen;
    uint16_t seq;
    const uint8_t *pl;
    if (guard_frame_unpack(data, len, &type, &seq, &pl, &plen) != 0) {
        pr_info("rpmsg_test: rx bad frame len=%d\n", len);
        return 0;
    }
    if (type == GUARD_MSG_STATUS && plen >= sizeof(struct guard_status_payload)) {
        struct guard_status_payload st;
        memcpy(&st, pl, sizeof(st));
        pr_info("rpmsg_test: status seq=%u tick=%u temp=%d.%dC hum=%u.%u%% state=%u modbus_fail=%u\n",
                seq, st.tick, st.temp_c_x10 / 10, st.temp_c_x10 % 10,
                st.humidity_x10 / 10, st.humidity_x10 % 10, st.state, st.modbus_fail);
    } else if (type == GUARD_MSG_ACK && plen >= sizeof(struct guard_ack_payload)) {
        struct guard_ack_payload ack;
        memcpy(&ack, pl, sizeof(ack));
        pr_info("rpmsg_test: ack seq=%u ack_seq=%u result=%u version=%u\n",
                seq, ack.ack_seq, ack.result, ack.version);
        if (!g_acked) {
            g_acked = 1;
            cancel_delayed_work(&g_work);
            schedule_delayed_work(&g_work, msecs_to_jiffies(2000));
        }
    }
    return 0;
}
static int rpmsg_test_probe(struct rpmsg_device *rpdev)
{
    struct guard_config_payload cfg = { .warn_temp_c = 25, .fault_temp_c = 28, .version = 2 };
    g_rpdev = rpdev;
    pr_info("rpmsg_test: probe dst=0x%x src=0x%x\n", rpdev->dst, rpdev->src);
    g_cfg_len = guard_frame_pack(GUARD_MSG_CONFIG, g_seq++, &cfg, sizeof(cfg),
                                 g_cfg_buf, sizeof(g_cfg_buf));
    INIT_DELAYED_WORK(&g_work, send_work);
    schedule_delayed_work(&g_work, msecs_to_jiffies(2000));
    return 0;
}
static void rpmsg_test_remove(struct rpmsg_device *rpdev)
{
    cancel_delayed_work_sync(&g_work);
    g_rpdev = NULL;
    pr_info("rpmsg_test: remove\n");
}
static struct rpmsg_device_id rpmsg_test_id[] = { { "rpmsg-ap3-ch0" }, { } };
MODULE_DEVICE_TABLE(rpmsg, rpmsg_test_id);
static struct rpmsg_driver rpmsg_test_driver = {
    .drv.name = "rpmsg_test",
    .id_table = rpmsg_test_id,
    .probe = rpmsg_test_probe,
    .callback = rpmsg_test_cb,
    .remove = rpmsg_test_remove,
};
module_rpmsg_driver(rpmsg_test_driver);
MODULE_LICENSE("GPL");
