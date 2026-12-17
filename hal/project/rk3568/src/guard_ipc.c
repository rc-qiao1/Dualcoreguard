#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hal_base.h"
#include "rpmsg_lite.h"
#include "rpmsg_ns.h"
#include "guard_ipc.h"

extern uint32_t __linux_share_rpmsg_start__[];
#define IPC_MEM_BASE ((uint32_t)&__linux_share_rpmsg_start__)
#define IPC_EPT_ID 0x3003U
#define IPC_EPT_NAME "rpmsg-ap3-ch0"

static struct rpmsg_lite_instance *g_instance;
static struct rpmsg_lite_endpoint *g_ept;
static volatile uint32_t g_rx_count = 0;
static volatile uint32_t g_peer_ept = 0;

static int32_t ipc_rx_cb(void *payload, uint32_t len, uint32_t src, void *priv)
{
    (void)priv;
    g_peer_ept = src;
    g_rx_count++;
    printf("IPC rx len=%lu src=0x%lx count=%lu\n",
           (unsigned long)len, (unsigned long)src,
           (unsigned long)g_rx_count);
    rpmsg_lite_send(g_instance, g_ept, src, payload, len, RL_DONT_BLOCK);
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
    if (state == 1 && tick % 500U == 0U) {
        printf("IPC: still waiting link_up tick=%lu\n", (unsigned long)tick);
    }
}
