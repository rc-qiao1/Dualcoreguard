#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hal_base.h"
#include "rpmsg_lite.h"
#include "rpmsg_ns.h"
#include "guard_ipc.h"
#include "guard_proto.h"
#include "guard_tick.h"

extern uint32_t __linux_share_rpmsg_start__[];
#define IPC_MEM_BASE ((uint32_t)&__linux_share_rpmsg_start__)
#define IPC_EPT_ID 0x3003U
#define IPC_EPT_NAME "rpmsg-ap3-ch0"

static struct rpmsg_lite_instance *g_instance;
static struct rpmsg_lite_endpoint *g_ept;
static volatile uint32_t g_rx_count = 0;
static volatile uint32_t g_peer_ept = 0;
static uint16_t g_tx_seq = 0;
static uint32_t g_crc_err = 0;
static uint32_t g_config_version = 0;

static int32_t ipc_rx_cb(void *payload, uint32_t len, uint32_t src, void *priv)
{
    uint8_t type, plen;
    uint16_t seq;
    const uint8_t *pl;
    (void)priv;
    g_peer_ept = src;
    g_rx_count++;
    if (guard_frame_unpack(payload, len, &type, &seq, &pl, &plen) != 0) {
        g_crc_err++;
        printf("IPC rx bad frame len=%lu crc_err=%lu\n",
               (unsigned long)len, (unsigned long)g_crc_err);
        return RL_RELEASE;
    }
    printf("IPC rx type=0x%x seq=%u plen=%u\n", type, seq, plen);
    if (type == GUARD_MSG_CONFIG && plen >= sizeof(struct guard_config_payload)) {
        struct guard_config_payload cfg;
        struct guard_ack_payload ack;
        uint8_t buf[GUARD_FRAME_MAX];
        int n;
        memcpy(&cfg, pl, sizeof(cfg));
        ack.ack_seq = seq;
        ack.result = (GuardTick_SetThresholds(cfg.warn_temp_c, cfg.fault_temp_c) == 0) ? 0U : 1U;
        if (ack.result == 0U) g_config_version = cfg.version;
        ack.version = g_config_version;
        n = guard_frame_pack(GUARD_MSG_ACK, g_tx_seq++, &ack, sizeof(ack), buf, sizeof(buf));
        if (n > 0)
            rpmsg_lite_send(g_instance, g_ept, src, buf, (uint32_t)n, RL_DONT_BLOCK);
    }
    return RL_RELEASE;
}

static void ipc_ns_cb(uint32_t new_ept, const char *name,
                      uint32_t flags, void *user_data)
{
    (void)flags; (void)user_data;
    printf("IPC ns new_ept=0x%lx name=%s\n",
           (unsigned long)new_ept, name);
}

void GuardIPC_Init(void)
{
    printf("IPC: remote_init base=0x%lx link=0-3\n",
           (unsigned long)IPC_MEM_BASE);
    g_instance = rpmsg_lite_remote_init(
        (void *)IPC_MEM_BASE, RL_PLATFORM_SET_LINK_ID(0, 3), RL_NO_FLAGS);
    rpmsg_ns_bind(g_instance, ipc_ns_cb, NULL);
    g_ept = rpmsg_lite_create_ept(g_instance, IPC_EPT_ID, ipc_rx_cb, NULL);
    printf("IPC: init done, waiting link_up\n");
}

uint32_t GuardIPC_RxCount(void) { return g_rx_count; }

void GuardIPC_Step(uint32_t tick)
{
    static uint32_t state = 0;
    if (state == 0 && tick >= 1U) {
        GuardIPC_Init();
        state = 1;
    } else if (state == 1 && rpmsg_lite_is_link_up(g_instance)) {
        printf("IPC: link_up=1 at tick=%lu link_id=0x%lx\n",
               (unsigned long)tick, (unsigned long)g_instance->link_id);
        rpmsg_ns_announce(g_instance, g_ept, IPC_EPT_NAME, RL_NS_CREATE);
        printf("IPC: ept 0x%x announced %s\n", IPC_EPT_ID, IPC_EPT_NAME);
        state = 2;
    } else if (state == 1 && tick % 10U == 0U) {
        (*(volatile unsigned int *)0xFE780020U) = 3U; (*(volatile unsigned int *)0xFE780024U) = 0x524D5347U;
        HAL_GIC_Enable(222);
    }
    if (state == 2 && g_peer_ept != 0U && tick % 100U == 0U) {
        GuardSnapshot snap;
        struct guard_status_payload st;
        uint8_t buf[GUARD_FRAME_MAX];
        int n;
        GuardTick_GetSnapshot(&snap);
        st.tick = snap.tick;
        st.temp_c_x10 = (int16_t)(snap.temp_c * 10);
        st.humidity_x10 = (uint16_t)(snap.humidity * 10);
        st.state = snap.state;
        st.reason = 0;
        st.modbus_fail = snap.modbus_fail;
        n = guard_frame_pack(GUARD_MSG_STATUS, g_tx_seq++, &st, sizeof(st), buf, sizeof(buf));
        if (n > 0)
            rpmsg_lite_send(g_instance, g_ept, g_peer_ept, buf, (uint32_t)n, RL_DONT_BLOCK);
    }
    if (state == 1 && tick % 500U == 0U) {
        printf("IPC: still waiting link_up tick=%lu\n", (unsigned long)tick);
    }
}
