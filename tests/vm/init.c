/* Guest PID 1. Runs only in the throwaway Malta image from tests/vm/run.sh. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define APP "/card/.netease"
#define CLI APP "/cli"
#define CHECK(c)                                                                                        \
    do {                                                                                                \
        if (!(c)) {                                                                                     \
            printf("VM FAILED line %d: %s (errno %d)\n", __LINE__, #c, errno);                          \
            finish();                                                                                   \
        }                                                                                               \
    } while (0)
static long min_free = 1000000;
static int player = -1;
static void finish(void) {
    if (player > 0) kill(player, SIGTERM);
    sync();
    reboot(RB_POWER_OFF);
    for (;;)
        pause();
}
static long millis(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static int available(void) {
    FILE* f = fopen("/proc/meminfo", "r");
    CHECK(f);
    char text[200];
    long kb = 0;
    while (fgets(text, sizeof text, f))
        if (sscanf(text, "MemAvailable: %ld", &kb)) break;
    fclose(f);
    CHECK(kb > 0);
    if (kb < min_free) min_free = kb;
    return kb;
}
static void user(void) {
    if (setgid(1000) || setuid(1000)) _exit(110);
    setenv("UV_THREADPOOL_SIZE", "2", 1);
    setenv("LANG", "C.UTF-8", 1);
    setenv("PATH", CLI ":/bin", 1);
    setenv("HOME", "/account", 1);
}
static int start_cli(const char* option) {
    int pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        user();
        const char* file =
            option ? CLI "/setup.cjs" : CLI "/node_modules/@music163/ncm-cli/dist/index.js";
        execl(CLI "/node", "node", "--max-old-space-size=24", "--max-semi-space-size=1",
              "--optimize-for-size", "--no-opt", file, option ? option : "login",
              option ? NULL : "--check", (char*)NULL);
        _exit(111);
    }
    return pid;
}
static void official(const char* name, const char* option, int count) {
    long start = millis();
    int ids[CLI_CHECKS];
    for (int i = 0; i < count; i++)
        ids[i] = start_cli(option);
    if (count > 1) printf("%d concurrent official login checks\n", count);
    for (int i = 0; i < count; i++) {
        int pid = ids[i];
        int status = 0;
        struct rusage ru = {0};
        int child;
        while ((child = wait4(pid, &status, WNOHANG, &ru)) == 0) {
            available();
            CHECK(millis() - start < 90000L * count);
            usleep(50000);
        }
        printf("official %s %ld ms, max RSS %ld KiB, status %d\n", name, millis() - start, ru.ru_maxrss,
               status);
        CHECK(child == pid && status == 0);
    }
}
static void send_to(const char* path, const char* msg) {
    int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    strcpy(a.sun_path, path);
    CHECK(sendto(fd, msg, strlen(msg), 0, (struct sockaddr*)&a, sizeof a) == (int)strlen(msg));
    close(fd);
}
static void input(const char* msg) {
    send_to("/tmp/q2-netease.input.sock", msg);
}
static int pixel_is(int x, int y, uint32_t color) {
    int number = 0, offset = 0;
    FILE* f = fopen("/tmp/display", "r");
    if (!f) return 0;
    int fields = fscanf(f, "%d%d", &number, &offset);
    fclose(f);
    if (fields != 2) return 0;
    int fd = open("/tmp/fb", O_RDONLY);
    uint32_t c = 0;
    pread(fd, &c, 4, ((x + offset) * 336 + 319 - y) * 4);
    close(fd);
    return c == color;
}
static int reported(const char* text) {
    int fd = open("/tmp/q2-netease.state", O_RDONLY);
    if (fd < 0) return 0;
    char buf[32] = {0};
    read(fd, buf, sizeof buf - 1);
    close(fd);
    return !strncmp(text, buf, strlen(text));
}
static long pcm(void) {
    struct stat s;
    return stat("/tmp/audio", &s) ? 0 : s.st_size;
}
#define WAIT(condition)                                                                                 \
    do {                                                                                                \
        long until = millis() + 90000;                                                                  \
        while (!(condition)) {                                                                          \
            CHECK(waitpid(player, NULL, WNOHANG) == 0);                                                 \
            available();                                                                                \
            CHECK(millis() < until);                                                                    \
            usleep(50000);                                                                              \
        }                                                                                               \
    } while (0)

int main(void) {
    if (getpid() != 1) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(!mount("proc", "/proc", "proc", 0, NULL));
    CHECK(!mount("sysfs", "/sys", "sysfs", 0, NULL));
    CHECK(!mount("tmpfs", "/tmp", "tmpfs", 0, "mode=1777"));
    int caps = open("/tmp/caps", O_WRONLY | O_CREAT, 0644);
    CHECK(caps >= 0 && dprintf(caps, "game dim source player wifihold\n") > 0);
    close(caps);
    printf("MIPS test started, available %d KiB\n", available());
#if RESERVE_MIB > 0
    // Sample under anonymous memory pressure, without assuming the real
    // firmware's working set. PID 1 retains these pages until poweroff.
    size_t held = RESERVE_MIB * 1024U * 1024U;
    volatile unsigned char* memory = malloc(held);
    CHECK(memory);
    for (size_t i = 0; i < held; i += 4096)
        memory[i] = 1;
    printf("Reserved %u MiB, available %d KiB\n", RESERVE_MIB, available());
#endif
    official("set id", "appId", 1);
    official("set key", "privateKey", 1);
    CHECK(!unlink("/account/private.pem"));
    // Real sessions initialize the device record before running any
    // foreground requests alongside the playback process.
    if (CLI_CHECKS > 1) official("first login check", NULL, 1);
    player = fork();
    CHECK(player >= 0);
    if (!player) {
        user();
        setenv("LD_PRELOAD", "/hw.so", 1);
        setenv("Q2_APP_DIR", "/test", 1);
        setenv("Q2_SIM_DIR", "/tmp", 1);
        execl(APP "/q2-netease", "q2-netease", "--source", (char*)NULL);
        _exit(112);
    }
    WAIT(reported("state=stopped"));
    int screen = fork();
    CHECK(screen >= 0);
    if (!screen) {
        user();
        setenv("Q2_APP_DIR", "/test", 1);
        setenv("Q2_POPUP", "test", 1);
        execl(APP "/q2-netease", "q2-netease", (char*)NULL);
        _exit(113);
    }
    WAIT(pixel_is(340, 26, 0xffff4866));
    printf("Home page, available %d KiB\n", available());
    input("k d 218");
    input("k u 218");
    WAIT(pixel_is(10, 62, 0xffff5165));
    input("k d 218");
    input("k u 218");
    WAIT(reported("state=playing"));
    int fd = open("/tmp/device", O_WRONLY | O_CREAT, 0644);
    CHECK(fd >= 0 && dprintf(fd, "plughw:0,0 h40\n") > 0);
    CHECK(!fchown(fd, 1000, 1000));
    close(fd);
    CHECK(!rename("/tmp/device", "/tmp/q2-netease.out"));
    WAIT(pcm() > 88200);
    input("k u 170");
    input("k u 170");
    input("k u 170");
    int ended = 0;
    WAIT(waitpid(screen, &ended, WNOHANG) == screen);
    CHECK(!ended && access("/tmp/q2-netease.input.sock", F_OK));
    long previous = pcm();
    WAIT(pcm() > previous + 44100);
    send_to("/tmp/q2-netease.sock", "s");
    WAIT(reported("state=paused"));
    long bytes = pcm();
    printf("Player paused, %ld PCM bytes, available %d KiB\n", bytes, available());
    official("login check alongside service and mpv", NULL, CLI_CHECKS);
    CHECK(bytes == pcm());
    send_to("/tmp/q2-netease.sock", "P");
    WAIT(pcm() > bytes + 44100);
    CHECK(!kill(player, SIGTERM));
    int status = 0;
    struct rusage ru;
    CHECK(wait4(player, &status, 0, &ru) == player && !status);
    player = -1;
    CHECK(access("/tmp/q2-netease", F_OK) && access("/tmp/q2-netease.sock", F_OK));
    printf("VM PASSED, app tree max RSS %ld KiB, lowest sampled MemAvailable %ld KiB\n", ru.ru_maxrss,
           min_free);
    finish();
}
