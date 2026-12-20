/* Test-only hardware model loaded by qemu-user. The shipping ELF and its
 * framebuffer, UNIX datagrams and on-demand audio handshake are unchanged. */
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

enum { stride = 336 * 4, height = 375, bytes = stride * height * 2 };
static int fb = -1, dac = -1, pcm = -1, frames = 0;

static int output(const char* suffix, int flags) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", getenv("Q2_SIM_DIR"), suffix);
    return openat(AT_FDCWD, path, flags | O_CLOEXEC | O_CREAT, 0600);
}
static int open_device(const char* path, int flags, mode_t mode) {
    if (!strcmp(path, "/tmp/q2-addon.caps")) {
        close(output("caps-read", O_WRONLY));
        return output("caps", O_RDONLY);
    }
    if (!strcmp(path, "/dev/fb0")) {
        fb = output("fb", O_RDWR | O_TRUNC);
        if (fb < 0 || ftruncate(fb, bytes)) _exit(80);
        return fb;
    }
    if (!strcmp(path, "/dev/shanling_dac")) {
        dac = output("dac", O_WRONLY | O_APPEND);
        return dac;
    }
    return openat(AT_FDCWD, path, flags, mode);
}
int open(const char* path, int flags, ...) {
    va_list args;
    va_start(args, flags);
    mode_t mode = flags & O_CREAT ? va_arg(args, int) : 0;
    va_end(args);
    return open_device(path, flags, mode);
}
int open64(const char* path, int flags, ...) {
    va_list args;
    va_start(args, flags);
    mode_t mode = flags & O_CREAT ? va_arg(args, int) : 0;
    va_end(args);
    return open_device(path, flags | O_LARGEFILE, mode);
}
FILE* fopen64(const char* path, const char* mode) {
    if (strcmp(path, "/proc/asound/cards")) return fopen(path, mode);
    int fd = output("cards", O_RDWR | O_TRUNC);
    dprintf(fd, " 0 [internal       ]: onboard - internal\n"
                " 3 [Headphones     ]: USB-Audio - Simulation\n");
    lseek(fd, 0, SEEK_SET);
    return fdopen(fd, "r");
}
int ioctl(int fd, unsigned long request, ...) {
    va_list args;
    va_start(args, request);
    void* arg = va_arg(args, void*);
    va_end(args);
    if (fd == fb && (request == FBIOGET_VSCREENINFO || request == FBIOGET_FSCREENINFO ||
                     request == FBIOPAN_DISPLAY)) {
        if (request == FBIOGET_VSCREENINFO) {
            struct fb_var_screeninfo* v = arg;
            memset(v, 0, sizeof *v);
            v->xres = 320;
            v->yres = height;
            v->xres_virtual = 336;
            v->yres_virtual = height * 2;
            v->bits_per_pixel = 32;
            v->red.offset = 16;
            v->green.offset = 8;
            return 0;
        }
        if (request == FBIOGET_FSCREENINFO) {
            struct fb_fix_screeninfo* f = arg;
            memset(f, 0, sizeof *f);
            f->line_length = stride;
            f->smem_len = bytes;
            return 0;
        }
        if (request == FBIOPAN_DISPLAY) {
            struct fb_var_screeninfo* v = arg;
            if (v->yoffset != 0 && v->yoffset != height) _exit(81);
            int file = output("display", O_WRONLY | O_TRUNC);
            dprintf(file, "%d %u\n", ++frames, v->yoffset);
            close(file);
            return 0;
        }
        _exit(82);
    }
    if (fd == dac && (request == 0xc0044d1b || request == 0xc0044d1f)) {
        dprintf(fd, "%lx %d\n", request, *(int*)arg);
        return 0;
    }
    return syscall(SYS_ioctl, fd, request, arg);
}

static int usb, phase;
static void retry(const char* event) {
    int log = output("retries", O_WRONLY | O_APPEND);
    dprintf(log, "%s\n", event);
    close(log);
}
int snd_pcm_open(snd_pcm_t** out, const char* name, snd_pcm_stream_t stream, int mode) {
    usb = !strcmp(name, "plughw:3,0");
    if (usb && phase == 0) {
        phase++;
        retry("busy");
        return -EBUSY;
    }
    if ((!usb && strcmp(name, "plughw:0,0") && strcmp(name, "plug:bluealsa")) ||
        stream != SND_PCM_STREAM_PLAYBACK || mode != SND_PCM_NONBLOCK)
        _exit(83);
    int log = output("devices", O_WRONLY | O_APPEND);
    dprintf(log, "%s\n", name);
    close(log);
    pcm = output("audio", O_WRONLY | O_APPEND);
    *out = (snd_pcm_t*)&pcm;
    return pcm < 0 ? -EIO : 0;
}
int snd_pcm_set_params(snd_pcm_t* h, snd_pcm_format_t f, snd_pcm_access_t a, unsigned c, unsigned r,
                       int resample, unsigned latency) {
    if (h != (snd_pcm_t*)&pcm || f != SND_PCM_FORMAT_S16_LE || a != SND_PCM_ACCESS_RW_INTERLEAVED ||
        c != 2 || r != 44100 || !resample || !latency)
        _exit(84);
    if (usb && phase == 1) {
        phase++;
        retry("params");
        return -EBUSY;
    }
    return 0;
}
int snd_pcm_wait(snd_pcm_t* h, int timeout) {
    if (h != (snd_pcm_t*)&pcm || timeout <= 0 || !usb || phase != 3) _exit(87);
    retry("wait");
    phase++;
    return 1;
}
int snd_pcm_recover(snd_pcm_t* h, int err, int silent) {
    (void)silent;
    if (h != (snd_pcm_t*)&pcm || err != -EPIPE || !usb || phase != 5) _exit(88);
    retry("recover");
    phase++;
    return 0;
}
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t* h, const void* buffer, snd_pcm_uframes_t frames_to_write) {
    if (h != (snd_pcm_t*)&pcm) _exit(85);
    if (usb && (phase == 2 || phase == 4)) return phase++ == 2 ? -EAGAIN : -EPIPE;
    if (frames_to_write > 700) frames_to_write = 700;
    ssize_t n = write(pcm, buffer, frames_to_write * 4);
    if (n < 0) _exit(86);
    usleep(frames_to_write * 1000000 / 44100);
    return n / 4;
}
int snd_pcm_drain(snd_pcm_t* h) {
    (void)h;
    return 0;
}
int snd_pcm_drop(snd_pcm_t* h) {
    (void)h;
    return 0;
}
int snd_pcm_prepare(snd_pcm_t* h) {
    (void)h;
    return 0;
}
int snd_pcm_close(snd_pcm_t* h) {
    (void)h;
    return close(pcm);
}
