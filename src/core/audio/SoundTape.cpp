#include "SoundTape.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

namespace Audio {

void SoundTape::add(const float* stereo, qint64 frames) {
    while (frames > 0) {
        const qint64 open = qint64(m_open.size()) / 2, part = std::min<qint64>(frames, kBlock - open);
        m_open.insert(m_open.end(), stereo, stereo + 2 * part);
        stereo += 2 * part;
        frames -= part;
        m_size += part;
        if (open + part == kBlock) close();
    }
}

void SoundTape::addSilence(qint64 frames) {
    const std::vector<float> none(2 * kBlock, 0.f);
    for (; frames > 0; frames -= kBlock) add(none.data(), std::min<qint64>(frames, kBlock));
}

void SoundTape::close() {
    auto b = std::make_unique<Block>();
    float top = 0;
    for (const float v : m_open) top = std::max(top, std::abs(v));
    b->scale = std::isfinite(top) ? top : 0.f;
    const float by = b->scale > 0 ? 32767.f / b->scale : 0.f;
    for (size_t i = 0; i < b->x.size(); ++i) b->x[i] = by > 0 ? qint16(std::lround(std::clamp(m_open[i] * by, -32767.f, 32767.f))) : qint16(0);
    m_blocks.push_back(std::move(b));
    m_open.clear();
}

void SoundTape::fadeOut(qint64 frames) {
    frames = std::min(frames, qint64(m_open.size()) / 2);
    for (qint64 i = 0; i < frames; ++i) {
        const float by = float(i) / float(frames);
        const size_t at = m_open.size() - 2 - size_t(2 * i);
        m_open[at] *= by;
        m_open[at + 1] *= by;
    }
}

void SoundTape::forget(qint64 before) {
    while (!m_blocks.empty() && m_first + kBlock <= before) {
        m_blocks.pop_front();
        m_first += kBlock;
    }
}

void SoundTape::read(qint64 from, qint64 frames, float* stereo) const {
    const qint64 closed = m_first + qint64(m_blocks.size()) * kBlock;
    for (qint64 at = from; at < from + frames;) {
        float* out = stereo + 2 * (at - from);
        const qint64 end = from + frames;
        if (at < m_first || at >= m_size) {
            const qint64 to = at < m_first ? std::min(end, m_first) : end;
            std::fill(out, out + 2 * (to - at), 0.f);
            at = to;
        } else if (at < closed) {
            const qint64 block = (at - m_first) / kBlock, inside = (at - m_first) % kBlock, part = std::min(end - at, kBlock - inside);
            const Block& b = *m_blocks[size_t(block)];
            const float by = b.scale / 32767.f;
            const qint16* x = b.x.data() + 2 * inside;
            for (qint64 i = 0; i < 2 * part; ++i) out[i] = float(x[i]) * by;
            at += part;
        } else {
            const qint64 part = std::min(end, m_size) - at;
            std::copy_n(m_open.data() + 2 * (at - closed), 2 * part, out);
            at += part;
        }
    }
}

float SoundTape::loudest(qint64 from, qint64 frames) const {
    const qint64 closed = m_first + qint64(m_blocks.size()) * kBlock, a = std::max(from, m_first), b = std::min(from + frames, m_size);
    float top = 0;
    for (qint64 at = a; at < std::min(b, closed); at = m_first + ((at - m_first) / kBlock + 1) * kBlock) top = std::max(top, m_blocks[size_t((at - m_first) / kBlock)]->scale);
    for (qint64 at = std::max(a, closed); at < b; ++at) top = std::max({top, std::abs(m_open[size_t(2 * (at - closed))]), std::abs(m_open[size_t(2 * (at - closed)) + 1])});
    return top;
}

void halve(const SoundTape& tape, qint64 from, int count, float* mono) {
    constexpr int reach = 24;
    static const std::vector<float> h = [] {
        std::vector<float> taps(2 * reach + 1);
        double sum = 0;
        for (int i = -reach; i <= reach; ++i) {
            const double x = i / 2.0, sinc = i ? std::sin(M_PI * x) / (M_PI * x) : 1.0;
            const double u = double(i) / (reach + 1), w = 0.42 + 0.5 * std::cos(M_PI * u) + 0.08 * std::cos(2 * M_PI * u);
            sum += taps[size_t(i + reach)] = float(sinc * w);
        }
        for (float& v : taps) v = float(v / sum);
        return taps;
    }();
    const qint64 frames = qint64(count) * 2 + 2 * reach + 1;
    std::vector<float> both(size_t(2 * frames)), x(static_cast<size_t>(frames));
    tape.read(from * 2 - reach, frames, both.data());
    for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (both[2 * i] + both[2 * i + 1]);
    for (int i = 0; i < count; ++i) {
        const float* v = x.data() + i * 2 + reach;
        float sum = h[reach] * v[0];
        for (int k = 1; k <= reach; k += 2) sum += h[size_t(reach + k)] * (v[k] + v[-k]);
        mono[i] = sum;
    }
}

}
