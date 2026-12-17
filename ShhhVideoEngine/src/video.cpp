#include <ShhhVideoEngine.h>
#include <climits>
#include <algorithm>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace shhh {
static void check(int result, const std::string &action) {
    if (result >= 0)
        return;
    char msg[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(result, msg, sizeof(msg));
    fail(action + ": " + std::string(msg));
}
struct Video::Decoder {
    AVFormatContext *input = nullptr;
    AVCodecContext *codec = nullptr;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    SwsContext *scale = nullptr;
    AVStream *stream = nullptr;
    int streamId = -1, total = 0, next = 0;
    double rate = 0;
    bool draining = false;
    ~Decoder() {
        sws_freeContext(scale);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&codec);
        avformat_close_input(&input);
    }
    bool decode() {
        while (true) {
            int r = avcodec_receive_frame(codec, frame);
            if (r == 0)
                return true;
            if (r == AVERROR_EOF)
                return false;
            if (r != AVERROR(EAGAIN) || draining)
                check(r, "Decode frame");
            do {
                av_packet_unref(packet);
                r = av_read_frame(input, packet);
                if (r == AVERROR_EOF) {
                    draining = true;
                    break;
                }
                check(r, "Read video");
            } while (packet->stream_index != streamId);
            check(avcodec_send_packet(codec, draining ? nullptr : packet), "Send video packet");
        }
    }
    Frame convert() {
        int w = frame->width, h = frame->height;
        scale = sws_getCachedContext(scale, w, h, AVPixelFormat(frame->format), w, h, AV_PIX_FMT_RGBA,
                                     SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!scale)
            fail("Unsupported video pixel format");
        Frame image{w, h, std::vector<uint8_t>(size_t(w) * h * 4)};
        uint8_t *pixels[] = {image.pixels.data(), nullptr, nullptr, nullptr};
        int stride[] = {4 * w, 0, 0, 0};
        check(sws_scale(scale, frame->data, frame->linesize, 0, h, pixels, stride), "Convert video frame");
        return image;
    }
};
Video::Video(const std::string &path) : d(std::make_unique<Decoder>()) {
    if (!d->frame || !d->packet)
        fail("Decoder allocation failed");
    check(avformat_open_input(&d->input, path.c_str(), nullptr, nullptr), "Open " + path);
    check(avformat_find_stream_info(d->input, nullptr), "Read video information");
    const AVCodec *decoder = nullptr;
    d->streamId = av_find_best_stream(d->input, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    check(d->streamId, "Find video stream");
    d->stream = d->input->streams[d->streamId];
    d->codec = avcodec_alloc_context3(decoder);
    if (!d->codec)
        fail("Cannot create video decoder");
    check(avcodec_parameters_to_context(d->codec, d->stream->codecpar), "Read video parameters");
    d->codec->thread_count = 4;
    check(avcodec_open2(d->codec, decoder, nullptr), "Initialize decoder");
    d->rate = av_q2d(av_guess_frame_rate(d->input, d->stream, nullptr));
    if (!std::isfinite(d->rate) || d->rate <= 0)
        fail("Missing video frame rate");
    auto duration = d->stream->duration > 0 ? d->stream->duration * av_q2d(d->stream->time_base)
                                            : double(d->input->duration) / AV_TIME_BASE;
    if (d->stream->nb_frames > 0)
        d->total = int(std::min<int64_t>(INT_MAX - 1, d->stream->nb_frames));
    else if (duration > 0)
        d->total = std::lround(std::min(double(INT_MAX - 1), duration * d->rate));
}
Video::~Video() = default;
double Video::fps() const {
    return d->rate;
}
int Video::frames() const {
    return d->total;
}
Frame Video::read(int index) {
    if (index < 0)
        fail("Invalid frame number");
    const auto start = d->stream->start_time == AV_NOPTS_VALUE ? 0 : d->stream->start_time;
    const double tick = av_q2d(d->stream->time_base) * d->rate;
    bool seeking = false;
    if (index < d->next || index > d->next + 48) {
        auto target = start + std::llround(index / tick);
        int result = av_seek_frame(d->input, d->streamId, target, AVSEEK_FLAG_BACKWARD);
        if (result >= 0) {
            avcodec_flush_buffers(d->codec);
            d->draining = false;
            seeking = true;
        } else if (index < d->next)
            check(result, "Seek frame");
    }
    while (d->decode()) {
        auto pts = d->frame->best_effort_timestamp;
        if (seeking) {
            if (pts != AV_NOPTS_VALUE && (pts - start) * tick < index - .5)
                continue;
            d->next = index;
        }
        if (d->next++ == index)
            return d->convert();
    }
    return {};
}
std::vector<Note> analyze(const std::string &path, Settings s, Progress progress) {
    Video source(path);
    Tracker tracker(s, source.fps());
    int frame = s.first;
    if (s.last >= 0 && s.last < frame)
        fail("End frame must be at or after the start frame");
    while (s.last < 0 || frame <= s.last) {
        if (progress && !progress(frame, source.frames()))
            return {};
        auto image = source.read(frame);
        if (image.pixels.empty())
            break;
        if (frame == s.first)
            s.adapt({image.width, image.height});
        auto channels = detect(s, image.view());
        tracker.step(channels, frame);
        ++frame;
    }
    if (frame == s.first)
        fail("No frames in selected range");
    return tracker.finish(frame);
}
} // namespace shhh
