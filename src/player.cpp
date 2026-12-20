#include "player.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace q2 {
using namespace std::chrono_literals;
namespace {
// A bounded byte pipe keeps a slow device from caching a whole track. The consumer
// reads at FFmpeg's pace. A seek cancels the old HTTP request before switching offsets.
class Pipe {
    const Network& net;
    const Stream& stream;
    Cancel stop;
    std::atomic<unsigned> revision{0};
    std::atomic<bool> closed{false};
    std::mutex lock;
    std::condition_variable changed;
    vector<uint8_t> bytes = vector<uint8_t>(512 * 1024);
    size_t head = 0, count = 0;
    int64_t pos = 0;
    bool done = false, failed = false;
    std::thread worker;
    struct Transfer {
        Pipe* self;
        CURL* curl;
        unsigned version;
        int64_t offset;
        bool first = true;
        int64_t discard = 0, range = -1;
    };
    bool cancel(unsigned v) const { return closed || v != revision || stop(); }
    static size_t header(char* data, size_t size, size_t n, void* arg) {
        auto& t = *static_cast<Transfer*>(arg);
        size_t len = n * size;
        if (len > 14 && !strncasecmp(data, "Content-Range:", 14)) {
            long long start = -1;
            char line[128]{};
            memcpy(line, data, std::min(len, sizeof line - 1));
            if (sscanf(line + 14, " bytes %lld-", &start) == 1) t.range = start;
        }
        return len;
    }
    static size_t receive(char* data, size_t size, size_t n, void* arg) {
        auto& t = *static_cast<Transfer*>(arg);
        auto& p = *t.self;
        const size_t len = size * n;
        if (t.first) {
            long status = 0;
            curl_easy_getinfo(t.curl, CURLINFO_RESPONSE_CODE, &status);
            if (status >= 300 && status < 400) return len;
            if (status == 206 && t.range != t.offset) return 0;
            if (status == 200) t.discard = t.offset;
            if (status != 200 && status != 206) return 0;
            t.first = false;
        }
        size_t at = size_t(std::min<int64_t>(t.discard, len));
        t.discard -= at;
        std::unique_lock<std::mutex> guard(p.lock);
        while (at < len) {
            if (p.cancel(t.version)) return 0;
            if (p.count == p.bytes.size()) {
                p.changed.wait_for(guard, 50ms);
                continue;
            }
            auto tail = (p.head + p.count) % p.bytes.size();
            size_t chunk = std::min({len - at, p.bytes.size() - tail, p.bytes.size() - p.count});
            memcpy(p.bytes.data() + tail, data + at, chunk);
            at += chunk;
            p.count += chunk;
            p.changed.notify_all();
        }
        return len;
    }
    void run() {
        std::unique_lock<std::mutex> guard(lock);
        while (!closed && !stop()) {
            unsigned v = revision;
            for (int attempt = 0; attempt < 4 && !cancel(v); ++attempt) {
                auto offset = pos + int64_t(count);
                if (stream.size && offset >= stream.size) {
                    done = true;
                    break;
                }
                guard.unlock();
                bool ok = false;
                try {
                    Cancel interrupted = [&] { return cancel(v); };
                    auto req = net.open(stream.url, interrupted);
                    auto c = req.get();
                    Transfer t{this, c, v, offset};
                    if (offset) {
                        auto range = std::to_string(offset) + "-";
                        curl_easy_setopt(c, CURLOPT_RANGE, range.c_str());
                    }
                    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
                    curl_easy_setopt(c, CURLOPT_WRITEDATA, &t);
                    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, header);
                    curl_easy_setopt(c, CURLOPT_HEADERDATA, &t);
                    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
                    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 4L);
                    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 256L);
                    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 7L);
                    ok = curl_easy_perform(c) == CURLE_OK && !t.first && !t.discard;
                } catch (const std::exception&) {
                }
                guard.lock();
                if (cancel(v)) break;
                if (ok && (!stream.size || pos + int64_t(count) >= stream.size)) {
                    done = true;
                    break;
                }
                if (attempt == 3) {
                    failed = true;
                    break;
                }
                ++retries;
                changed.wait_for(guard, 250ms * (1 << attempt), [&] { return cancel(v); });
            }
            changed.notify_all();
            changed.wait(guard, [&] { return cancel(v); });
        }
    }

  public:
    std::atomic<int> retries{0};
    Pipe(const Network& n, const Stream& media, Cancel quit)
        : net(n), stream(media), stop(std::move(quit)), worker() {
        worker = std::thread(&Pipe::run, this);
    }
    ~Pipe() {
        {
            std::lock_guard<std::mutex> guard(lock);
            closed = true;
        }
        changed.notify_all();
        worker.join();
    }
    static int read(void* p, uint8_t* data, int n) {
        auto& r = *static_cast<Pipe*>(p);
        std::unique_lock<std::mutex> guard(r.lock);
        while (!r.count && !r.done && !r.failed && !r.stop())
            r.changed.wait_for(guard, 50ms);
        if (r.stop()) return AVERROR_EXIT;
        if (!r.count) return r.failed ? AVERROR(EIO) : AVERROR_EOF;
        auto take = std::min({size_t(n), r.count, r.bytes.size() - r.head});
        memcpy(data, r.bytes.data() + r.head, take);
        r.head = (r.head + take) % r.bytes.size();
        r.pos += take;
        r.count -= take;
        r.changed.notify_all();
        return int(take);
    }
    static int64_t seek(void* p, int64_t off, int whence) {
        auto& r = *static_cast<Pipe*>(p);
        std::lock_guard<std::mutex> guard(r.lock);
        whence &= ~AVSEEK_FORCE;
        auto total = r.stream.size;
        if (whence == AVSEEK_SIZE) return total ? total : AVERROR(ENOSYS);
        if (!total || off > total || off < -total) return AVERROR(EINVAL);
        if (whence == SEEK_END)
            off += total;
        else if (whence == SEEK_CUR)
            off += r.pos;
        else if (whence != SEEK_SET)
            return AVERROR(EINVAL);
        if (off < 0 || off > total) return AVERROR(EINVAL);
        if (off >= r.pos && off <= r.pos + int64_t(r.count)) {
            auto skip = size_t(off - r.pos);
            r.head = (r.head + skip) % r.bytes.size();
            r.count -= skip;
        } else {
            r.done = r.failed = false;
            r.head = r.count = 0;
            ++r.revision;
        }
        r.pos = off;
        r.changed.notify_all();
        return off;
    }
};

struct Decoder {
    AVIOContext* io = nullptr;
    AVFormatContext* fmt = nullptr;
    AVCodecContext* codec = nullptr;
    SwrContext* swr = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
    ~Decoder() {
        av_packet_free(&packet);
        av_frame_free(&frame);
        swr_free(&swr);
        avcodec_free_context(&codec);
        avformat_close_input(&fmt);
        if (io) av_freep(&io->buffer);
        avio_context_free(&io);
    }
    int open(Pipe& pipe, bool seekable) {
        auto buffer = static_cast<unsigned char*>(av_malloc(32768));
        if (!buffer) throw std::bad_alloc();
        io = avio_alloc_context(buffer, 32768, 0, &pipe, Pipe::read, nullptr,
                                seekable ? Pipe::seek : nullptr);
        if (!io) {
            av_free(buffer);
            throw std::bad_alloc();
        }
        fmt = avformat_alloc_context();
        if (!fmt || !packet || !frame) throw std::bad_alloc();
        fmt->pb = io;
        fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
        fmt->probesize = 128 * 1024;
        fmt->max_analyze_duration = 1000000;
        fmt->max_streams = 8;
        if (avformat_open_input(&fmt, nullptr, nullptr, nullptr) < 0 ||
            avformat_find_stream_info(fmt, nullptr) < 0)
            throw Error("音频流打开失败");
        const AVCodec* dec = nullptr;
        int idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &dec, 0);
        if (idx < 0 || !dec) throw Error("音频格式不支持");
        codec = avcodec_alloc_context3(dec);
        if (!codec || avcodec_parameters_to_context(codec, fmt->streams[idx]->codecpar) < 0 ||
            avcodec_open2(codec, dec, nullptr) < 0 || codec->sample_rate <= 0)
            throw Error("无法初始化解码器");
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, sampleRate, &codec->ch_layout,
                                codec->sample_fmt, codec->sample_rate, 0, nullptr) < 0 ||
            swr_init(swr) < 0)
            throw Error("重采样失败");
        return idx;
    }
};
} // namespace

Image thumbnail(const string& bytes, int size) {
    if (bytes.size() < 4 || bytes.size() > 3 * 1024 * 1024 || size < 1 || size > 375) return {};
    auto type = uint8_t(bytes.front()) == 0x89 ? AV_CODEC_ID_PNG : AV_CODEC_ID_MJPEG;
    Decoder d;
    auto dec = avcodec_find_decoder(type);
    d.codec = avcodec_alloc_context3(dec);
    if (!d.codec || !dec || !d.packet || !d.frame) return {};
    d.codec->max_pixels = 2048 * 2048;
    if (avcodec_open2(d.codec, dec, nullptr) < 0 || av_new_packet(d.packet, int(bytes.size())) < 0)
        return {};
    memcpy(d.packet->data, bytes.data(), bytes.size());
    if (avcodec_send_packet(d.codec, d.packet) < 0 || avcodec_receive_frame(d.codec, d.frame) < 0)
        return {};
    auto f = d.frame;
    auto scaler = sws_getContext(f->width, f->height, AVPixelFormat(f->format), size, size,
                                 AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!scaler) return {};
    Image out{size, vector<uint32_t>(size * size)};
    uint8_t* dst[] = {reinterpret_cast<uint8_t*>(out.pixels.data()), nullptr, nullptr, nullptr};
    int stride[] = {4 * size, 0, 0, 0};
    int height = sws_scale(scaler, f->data, f->linesize, 0, f->height, dst, stride);
    sws_freeContext(scaler);
    if (height != size) return {};
    return out;
}

Player::Player(Network network, AudioState& controls)
    : net(std::move(network)), state(controls), worker(&Player::run, this) {}
Player::~Player() {
    {
        std::lock_guard<std::mutex> guard(lock);
        closing = true;
        ++stamp;
    }
    wake.notify_all();
    worker.join();
}
void Player::start(Stream media, int duration, int offset) {
    std::lock_guard<std::mutex> guard(lock);
    ++stamp;
    stream = std::move(media);
    info = {};
    info.phase = Phase::Loading;
    info.duration = stream.trial ? (stream.end - stream.start) * 1000 : duration;
    begin = std::clamp(offset, 0, std::max(info.duration - 1, 0));
    jump = -1;
    ready = true;
    releaseOutput = false;
    paused = false;
    state.sourcePaused = false;
    wake.notify_all();
}
void Player::pause() {
    std::lock_guard<std::mutex> guard(lock);
    if (info.phase == Phase::Playing || info.phase == Phase::Paused || info.phase == Phase::Loading) {
        paused = !paused;
        if (state.source) state.sourcePaused = paused;
        wake.notify_all();
    }
}
void Player::seek(int ms) {
    std::lock_guard<std::mutex> guard(lock);
    if (!stream.trial && info.duration > 0 && (stream.size > 0 || stream.bridge)) {
        jump = std::clamp(ms, 0, info.duration - 1);
        wake.notify_all();
    }
}
Status Player::stop(bool keepOutput) {
    std::lock_guard<std::mutex> guard(lock);
    ++stamp;
    ready = false;
    releaseOutput = !keepOutput;
    stream = {};
    wake.notify_all();
    auto result = info;
    info = {};
    return result;
}
Status Player::status() const {
    std::lock_guard<std::mutex> guard(lock);
    return info;
}
void Player::run() {
    std::unique_lock<std::mutex> guard(lock);
    for (;;) {
        wake.wait(guard, [&] { return ready || closing || releaseOutput; });
        if (closing || releaseOutput) {
            bool done = closing;
            releaseOutput = false;
            guard.unlock();
            state.giveBack();
            if (done) break;
            guard.lock();
            continue;
        }
        ready = false;
        unsigned ticket = stamp;
        auto media = stream;
        auto offset = begin;
        guard.unlock();
        string error;
        try {
            if (media.bridge)
                external(ticket, media, offset);
            else
                decode(ticket, media, offset);
        } catch (const Error& e) {
            error = e.what();
        } catch (...) {
            error = "播放失败";
        }
        guard.lock();
        if (ticket == stamp) {
            stream.bridge.reset();
            info.error = error;
            info.phase = error.empty() ? Phase::Finished : Phase::Failed;
        }
    }
}
void Player::decode(unsigned ticket, const Stream& media, int offset) {
    auto cancelled = [this, ticket] { return stamp != ticket; };
    Pipe pipe(net, media, cancelled);
    Decoder d;
    int index = d.open(pipe, media.size > 0);
    if (cancelled()) return;
    auto track = d.fmt->streams[index];
    auto origin = track->start_time == AV_NOPTS_VALUE ? 0 : track->start_time;
    int duration = 0;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (cancelled()) return;
        if (!info.duration && d.fmt->duration > 0 && d.fmt->duration < 86400LL * AV_TIME_BASE)
            info.duration = int(d.fmt->duration / 1000);
        duration = info.duration;
    }
    Output out(state, cancelled);
    vector<int16_t> pcm;
    int64_t frames = 0, base = 0, played = 0;
    int discardTo = -1;
    auto reposition = [&](int at) {
        auto timestamp = origin + av_rescale_q(at, {1, 1000}, track->time_base);
        if (av_seek_frame(d.fmt, index, timestamp, AVSEEK_FLAG_BACKWARD) < 0)
            throw Error("此歌曲暂不支持跳转");
        avcodec_flush_buffers(d.codec);
        swr_close(d.swr);
        if (swr_init(d.swr) < 0) throw Error("跳转失败");
        out.clear();
        frames = 0;
        base = at;
        discardTo = at;
    };
    if (offset > 0 && media.size > 0 && !media.trial) reposition(offset);
    bool eof = false;
    auto emit = [&](int16_t* samples, int n) {
        while (n > 0 && !cancelled()) {
            int chunk = std::min(n, 1024);
            if (media.trial)
                chunk = int(std::min<int64_t>(chunk, int64_t(duration) * sampleRate / 1000 - frames));
            if (chunk <= 0) {
                eof = true;
                break;
            }
            out.write(samples, chunk);
            n -= chunk;
            samples += chunk * 2;
            frames += chunk;
            played += chunk;
            std::lock_guard<std::mutex> guard(lock);
            if (cancelled()) return;
            info.phase = Phase::Playing;
            info.pos = int(base + frames * 1000 / sampleRate);
            info.played = int(played * 1000 / sampleRate);
            info.retries = pipe.retries;
        }
    };
    while (!cancelled() && !eof) {
        int pending;
        {
            std::unique_lock<std::mutex> guard(lock);
            if (paused) {
                out.suspend();
                info.phase = Phase::Paused;
                wake.wait(guard, [&] { return !paused || jump >= 0 || cancelled(); });
            }
            if (cancelled()) return;
            pending = jump;
            jump = -1;
        }
        if (pending >= 0) {
            reposition(pending);
            std::lock_guard<std::mutex> guard(lock);
            if (!cancelled()) info.pos = pending;
            continue;
        }
        auto rc = av_read_frame(d.fmt, d.packet);
        if (rc < 0) {
            if (rc != AVERROR_EOF || d.io->error == AVERROR(EIO)) throw Error("连接中断，点播放重试");
            eof = true;
        } else if (d.packet->stream_index != index) {
            av_packet_unref(d.packet);
            continue;
        }
        rc = avcodec_send_packet(d.codec, eof ? nullptr : d.packet);
        av_packet_unref(d.packet);
        if (rc < 0) throw Error("音频包解码失败");
        while (!cancelled() && avcodec_receive_frame(d.codec, d.frame) == 0) {
            auto f = d.frame;
            int need = swr_get_out_samples(d.swr, f->nb_samples);
            if (need <= 0 || need > sampleRate * 3) throw Error("音频帧过大");
            pcm.resize(2 * need);
            auto dst = reinterpret_cast<uint8_t*>(pcm.data());
            int n = swr_convert(d.swr, &dst, need, const_cast<const uint8_t**>(f->extended_data),
                                f->nb_samples);
            if (n < 0) throw Error("音频转换失败");
            int skip = 0;
            if (discardTo >= 0 && f->best_effort_timestamp != AV_NOPTS_VALUE) {
                auto at = av_rescale_q(f->best_effort_timestamp - origin, track->time_base, {1, 1000});
                skip = int(std::clamp<int64_t>((discardTo - at) * sampleRate / 1000, 0, n));
                if (skip < n) discardTo = -1;
            }
            emit(pcm.data() + 2 * skip, n - skip);
            av_frame_unref(f);
        }
    }
    if (!cancelled()) {
        int16_t tail[4096];
        auto dst = reinterpret_cast<uint8_t*>(tail);
        int n = swr_convert(d.swr, &dst, 2048, nullptr, 0);
        if (n > 0) emit(tail, n);
        out.drain();
        if (!played) throw Error("无可播放音频");
    }
}
} // namespace q2
