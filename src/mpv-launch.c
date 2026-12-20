/* ncm-cli starts this adapter as its local mpv. Preserve the CLI's own IPC
 * server and attach a second mpv client, tied to the life of the Q2 screen. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char** argv) {
    const char* binary = getenv("Q2_MPV");
    const char* bridge = getenv("Q2_AUDIO_PIPE");
    if (!binary || binary[0] != '/') return 2;
    if (!bridge || (argc > 1 && (!strcmp(argv[1], "--version") || !strcmp(argv[1], "-V")))) {
        execv(binary, argv);
        return 2;
    }
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if (strlen(bridge) > 70) return 2;
    snprintf(addr.sun_path, sizeof addr.sun_path, "%s/control", bridge);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0 || connect(fd, (void*)&addr, sizeof addr)) return 2;
    char control[80], pcm[128], fifo[100], ca[512];
    const char* bundle = getenv("SSL_CERT_FILE");
    if (!bundle || strlen(bundle) > 480) return 2;
    snprintf(ca, sizeof ca, "--tls-ca-file=%s", bundle);
    snprintf(control, sizeof control, "--input-ipc-client=fd://%d", fd);
    snprintf(fifo, sizeof fifo, "%s/pcm", bridge);
    struct stat st;
    if (lstat(fifo, &st) || !S_ISFIFO(st.st_mode)) return 2;
    snprintf(pcm, sizeof pcm, "--ao-pcm-file=%s", fifo);
    char* opts[] = {control,
                    "--ao=pcm",
                    pcm,
                    "--no-ao-pcm-waveheader",
                    "--audio-format=s16",
                    "--audio-channels=stereo",
                    "--audio-samplerate=44100",
                    "--no-video",
                    "--tls-verify=yes",
                    ca,
                    "--network-timeout=10",
                    "--stream-lavf-o=reconnect=1,reconnect_streamed=1,reconnect_delay_max=3",
                    "--demuxer-max-bytes=512KiB",
                    "--demuxer-max-back-bytes=32KiB",
                    "--audio-buffer=0.08",
                    "--cache-secs=3",
                    "--no-terminal",
                    "--no-config",
                    NULL};
    char** args = calloc(argc + sizeof(opts) / sizeof(*opts), sizeof(char*));
    if (!args) return 2;
    args[0] = (char*)binary;
    size_t i = 0;
    for (; opts[i]; ++i)
        args[i + 1] = opts[i];
    size_t pos = i + 1;
    for (int j = 1; j < argc; ++j) {
        /* This build of mpv contains no scripting or youtube-dl modules. */
        if (!strcmp(argv[j], "--no-ytdl") || !strcmp(argv[j], "--no-load-scripts") ||
            !strcmp(argv[j], "--ytdl=no") || !strcmp(argv[j], "--load-scripts=no"))
            continue;
        args[pos++] = argv[j];
    }
    execv(binary, args);
    return 2;
}
