#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/epoll.h>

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

int main(int argc, char **argv)
{
    int fd = open("/dev/amp_guard", O_RDWR);
    if (fd < 0) { perror("open /dev/amp_guard"); return 1; }
    write(fd, "25 28", 5);
    int ep = epoll_create1(0);
    struct epoll_event ev = { .events = EPOLLIN, .data.fd = fd };
    epoll_ctl(ep, EPOLL_CTL_ADD, fd, &ev);
    log_line("info", "event=service_start");
    int last_state = -1;
    while (1) {
        struct epoll_event events[4];
        int n = epoll_wait(ep, events, 4, 5000);
        if (n == 0) { log_line("warn", "event=heartbeat_timeout"); continue; }
        char buf[256];
        int r = read(fd, buf, sizeof(buf) - 1);
        if (r <= 0) continue;
        buf[r] = 0;
        buf[strcspn(buf, "\n")] = 0;
        char msg[320];
        snprintf(msg, sizeof(msg), "event=status %s", buf);
        log_line("info", msg);
        int state = -1;
        char *p = strstr(buf, "state=");
        if (p) state = atoi(p + 6);
        if (state != last_state && last_state != -1) {
            snprintf(msg, sizeof(msg), "event=state_change from=%d to=%d", last_state, state);
            log_line("warn", msg);
        }
        last_state = state;
    }
    return 0;
}
