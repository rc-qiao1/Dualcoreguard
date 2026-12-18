#ifndef GUARD_PROTO_H
#define GUARD_PROTO_H
#include <stdint.h>
#include <string.h>

#define GUARD_FRAME_MAGIC0 0x47U /* 'G' */
#define GUARD_FRAME_MAGIC1 0x44U /* 'D' */
#define GUARD_PAYLOAD_MAX 64U
#define GUARD_FRAME_MAX (2U + 1U + 2U + 1U + GUARD_PAYLOAD_MAX + 2U)

enum guard_msg_type {
    GUARD_MSG_HEARTBEAT = 0x01,
    GUARD_MSG_STATUS    = 0x02,
    GUARD_MSG_FAULT     = 0x03,
    GUARD_MSG_CONFIG    = 0x10,
    GUARD_MSG_ACK       = 0x11,
};

struct guard_status_payload {
    uint32_t tick;
    int16_t  temp_c_x10;
    uint16_t humidity_x10;
    uint8_t  state;
    uint8_t  reason;
    uint16_t modbus_fail;
} __attribute__((packed));

struct guard_config_payload {
    uint16_t warn_temp_c;
    uint16_t fault_temp_c;
    uint32_t version;
} __attribute__((packed));

struct guard_ack_payload {
    uint16_t ack_seq;
    uint8_t  result;
    uint32_t version;
} __attribute__((packed));

static inline uint16_t guard_crc16(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0xFFFFU;
    uint32_t i;
    int j;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (j = 0; j < 8; j++)
            crc = (crc & 1U) ? (uint16_t)((crc >> 1) ^ 0xA001U) : (uint16_t)(crc >> 1);
    }
    return crc;
}

static inline int guard_frame_pack(uint8_t type, uint16_t seq,
                                   const void *payload, uint8_t plen,
                                   uint8_t *out, uint32_t out_cap)
{
    uint16_t crc;
    if (plen > GUARD_PAYLOAD_MAX || out_cap < (uint32_t)(6U + plen + 2U))
        return -1;
    out[0] = GUARD_FRAME_MAGIC0;
    out[1] = GUARD_FRAME_MAGIC1;
    out[2] = type;
    out[3] = (uint8_t)(seq & 0xFFU);
    out[4] = (uint8_t)(seq >> 8);
    out[5] = plen;
    if (plen)
        memcpy(out + 6, payload, plen);
    crc = guard_crc16(out, 6U + plen);
    out[6U + plen] = (uint8_t)(crc & 0xFFU);
    out[7U + plen] = (uint8_t)(crc >> 8);
    return (int)(8U + plen);
}

static inline int guard_frame_unpack(const uint8_t *in, uint32_t len,
                                     uint8_t *type, uint16_t *seq,
                                     const uint8_t **payload, uint8_t *plen)
{
    uint16_t crc, want;
    if (len < 8U || in[0] != GUARD_FRAME_MAGIC0 || in[1] != GUARD_FRAME_MAGIC1)
        return -1;
    if (in[5] > GUARD_PAYLOAD_MAX || len < (uint32_t)(8U + in[5]))
        return -2;
    crc = guard_crc16(in, 6U + in[5]);
    want = (uint16_t)(in[6U + in[5]] | ((uint16_t)in[7U + in[5]] << 8));
    if (crc != want)
        return -3;
    *type = in[2];
    *seq = (uint16_t)(in[3] | ((uint16_t)in[4] << 8));
    *payload = in + 6;
    *plen = in[5];
    return 0;
}
#endif
