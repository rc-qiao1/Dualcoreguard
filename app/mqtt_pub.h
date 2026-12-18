#ifndef MQTT_PUB_H
#define MQTT_PUB_H
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
static int mqtt_connect(const char *host, int port)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(port) };
    inet_pton(AF_INET, host, &addr.sin_addr);
    if (connect(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) { close(s); return -1; }
    unsigned char pkt[] = {0x10,0x12,0x00,0x04,'M','Q','T','T',0x04,0x02,0x00,0x3c,0x00,0x08,'g','u','a','r','d','-','0','1'};
    send(s, pkt, sizeof(pkt), 0);
    unsigned char resp[4];
    if (recv(s, resp, 4, 0) != 4 || resp[0] != 0x20 || resp[3] != 0) { close(s); return -1; }
    return s;
}
static int mqtt_publish(int s, const char *topic, const char *payload)
{
    unsigned char buf[1024];
    int tlen = strlen(topic), plen = strlen(payload);
    int total = 2 + tlen + plen;
    int i = 0;
    buf[i++] = 0x30;
    if (total < 128) buf[i++] = total;
    else { buf[i++] = (total & 0x7f) | 0x80; buf[i++] = total >> 7; }
    buf[i++] = tlen >> 8; buf[i++] = tlen & 0xff;
    memcpy(buf + i, topic, tlen); i += tlen;
    memcpy(buf + i, payload, plen); i += plen;
    return send(s, buf, i, 0) == i ? 0 : -1;
}
#endif
