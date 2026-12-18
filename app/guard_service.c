#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/epoll.h>
#include "sqlite3.h"
#include "mqtt_pub.h"
#include <pthread.h>
#include <signal.h>
static char g_latest[256] = "no data";
static int g_mqtt = -1;
static sqlite3 *g_db;

static void log_line(const char *level, const char *msg)
{
    time_t t = time(NULL);
    struct tm tmv;
    char ts[32];
    localtime_r(&t, &tmv);
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S", &tmv);
    printf("%s level=%s %s\n", ts, level, msg);
    fflush(stdout);
}

static void *http_thread(void *arg)
{
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(8080), .sin_addr.s_addr = INADDR_ANY };
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) return NULL;
    listen(srv, 4);
    while (1) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) continue;
        char req[512];
        recv(c, req, sizeof(req), 0);
        char body[1024];
        int blen = snprintf(body, sizeof(body),
            "<html><head><meta charset=utf-8><meta http-equiv=refresh content=2>"
            "<title>DualCoreGuard</title></head><body>"
            "<h1>DualCoreGuard Dashboard</h1><pre>%s</pre></body></html>", g_latest);
        char head[256];
        int hlen = snprintf(head, sizeof(head),
            "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\n\r\n", blen);
        send(c, head, hlen, 0);
        send(c, body, blen, 0);
        close(c);
    }
    return NULL;
}
int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_IGN);
    int fd = open("/dev/amp_guard", O_RDWR);
    if (fd < 0) { perror("open /dev/amp_guard"); return 1; }
    {
        char cfg[32] = "25 28";
        FILE *f = fopen("/root/guard.conf", "r");
        if (f) { if (fgets(cfg, sizeof(cfg), f)) cfg[strcspn(cfg, "\n")] = 0; fclose(f); }
        write(fd, cfg, strlen(cfg));
        char m[64]; snprintf(m, sizeof(m), "event=config_loaded value=%s", cfg);
        log_line("info", m);
    }
    int ep = epoll_create1(0);
    struct epoll_event ev = { .events = EPOLLIN, .data.fd = fd };
    epoll_ctl(ep, EPOLL_CTL_ADD, fd, &ev);
    if (sqlite3_open("/tmp/guard_outbox.db", &g_db) == SQLITE_OK) {
        sqlite3_exec(g_db, "CREATE TABLE IF NOT EXISTS outbox(event_id TEXT PRIMARY KEY, ts INTEGER, payload TEXT, sent INTEGER DEFAULT 0);", NULL, NULL, NULL);
    }
    g_mqtt = mqtt_connect("192.168.1.2", 1883);
    log_line("info", g_mqtt >= 0 ? "event=mqtt_connected" : "event=mqtt_connect_failed");
    pthread_t th;
    pthread_create(&th, NULL, http_thread, NULL);
    pthread_detach(th);
    log_line("info", "event=service_start http=8080");
    int last_state = -1;
    while (1) {
        struct epoll_event events[4];
        int n = epoll_wait(ep, events, 4, 5000);
        if (n == 0) {
            log_line("warn", "event=heartbeat_timeout action=resend_config");
            {
        char cfg[32] = "25 28";
        FILE *f = fopen("/root/guard.conf", "r");
        if (f) { if (fgets(cfg, sizeof(cfg), f)) cfg[strcspn(cfg, "\n")] = 0; fclose(f); }
        write(fd, cfg, strlen(cfg));
        char m[64]; snprintf(m, sizeof(m), "event=config_loaded value=%s", cfg);
        log_line("info", m);
    }
            continue;
        }
        char buf[256];
        int r = read(fd, buf, sizeof(buf) - 1);
        if (r <= 0) continue;
        buf[r] = 0;
        buf[strcspn(buf, "\n")] = 0;
        char msg[320];
        snprintf(msg, sizeof(msg), "event=status %s", buf);
        log_line("info", msg);
        if (g_mqtt >= 0 && mqtt_publish(g_mqtt, "guard/status", buf) != 0) {
            close(g_mqtt);
            g_mqtt = mqtt_connect("192.168.1.2", 1883);
            log_line("warn", g_mqtt >= 0 ? "event=mqtt_reconnected" : "event=mqtt_reconnect_failed");
        }
        strncpy(g_latest, buf, sizeof(g_latest) - 1);
        int state = -1;
        char *p = strstr(buf, "state=");
        if (p) state = atoi(p + 6);
        if (state != last_state && last_state != -1) {
            snprintf(msg, sizeof(msg), "event=state_change from=%d to=%d", last_state, state);
            log_line("warn", msg);
            if (g_db) {
                char sql[512];
                snprintf(sql, sizeof(sql),
                    "INSERT OR IGNORE INTO outbox(event_id,ts,payload) VALUES('state-%d-%ld',%ld,'%s');",
                    state, (long)time(NULL), (long)time(NULL), buf);
                sqlite3_exec(g_db, sql, NULL, NULL, NULL);
                log_line("info", "event=outbox_inserted");
            }
        }
        last_state = state;
    }
    return 0;
}
