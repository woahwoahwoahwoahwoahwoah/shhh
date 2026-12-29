#include "Listen.h"
#include "Decoder.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Audio {

QString clockText(double seconds) {
    const int s = int(std::lround(std::max(0.0, seconds)));
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString timeLeft(double elapsed, double part) {
    if (part < 0.02 || elapsed < 3 || part >= 1) return {};
    return leftText(elapsed * (1 - part) / part);
}

QString leftText(double left) {
    if (left < 10) return QStringLiteral("a few seconds left");
    if (left < 55) return QStringLiteral("about %1 s left").arg(int(std::ceil(left / 10)) * 10);
    if (left < 3600) return QStringLiteral("about %1 min left").arg(int(std::ceil(left / 60)));
    return QStringLiteral("about %1 h %2 min left").arg(int(left) / 3600).arg((int(left) % 3600) / 60);
}

bool Ears::load(Engine engine, QString* error) {
    error->clear();
    m_model.reset();
    m_advanced.reset();
    m_name.clear();
    if (engine == Engine::Off) return true;
    if (engine == Engine::Advanced) {
        m_advanced = std::make_unique<AdvancedEngine>(m_cancel);
        if (!m_advanced->load(error)) { m_advanced.reset(); return false; }
        m_name = AdvancedEngine::engineName();
    }
    m_model = std::make_unique<NoteModel>();
    QString why;
    if (!m_model->load(&why)) {
        m_model.reset();
        if (engine != Engine::Advanced) { *error = why; return false; }
    }
    if (engine != Engine::Advanced) m_name = NoteModel::engineName();
    return true;
}

bool Ears::listen(const QString& path, Hearing* out, QString* error, const std::function<void(double, double)>& progress) {
    error->clear();
    *out = Hearing{};
    constexpr int kBatch = 4;
    std::vector<float> pending(NoteModel::kLead, 0.f);
    qint64 base = 0;
    int nextWindow = 0;
    std::vector<float> batch(size_t(kBatch) * NoteModel::kWindow);
    std::vector<float> noteOut(size_t(kBatch) * NoteModel::kFrames * kKeys), onsetOut(noteOut.size());
    QByteArray& noteBytes = out->activations.note;
    QByteArray& onsetBytes = out->activations.onset;
    QByteArray& peaks = out->waveform.peaks;
    float blockLow = 0, blockHigh = 0;
    int inBlock = 0;
    qint64 decoded = 0, knownDuration = -1, position = 0;
    bool tooLong = false;
    QString problem;

    const auto tell = [&] {
        if (!progress) return;
        const double total = knownDuration > 0 ? knownDuration / 1000.0 : 0.0;
        progress(m_advanced ? m_advanced->heard() : position / 1000.0, total);
    };
    const auto show = [&] {
        if (!m_watcher.wants || !m_watcher.wants()) return;
        Heard heard;
        if (m_advanced) m_advanced->take(&heard.notes, nullptr);
        Activations so = out->activations;
        so.frames = int(so.note.size() / kKeys);
        m_watcher.show(heard, so);
    };
    const auto runWindows = [&](int count) {
        for (int i = 0; i < count; ++i) {
            const qint64 start = qint64(nextWindow + i) * NoteModel::kStep - base;
            float* dst = batch.data() + size_t(i) * NoteModel::kWindow;
            for (int s = 0; s < NoteModel::kWindow; ++s) {
                const qint64 at = start + s;
                dst[s] = at >= 0 && at < qint64(pending.size()) ? pending[size_t(at)] : 0.f;
            }
            if (!m_advanced) continue;
            float loudest = 0;
            for (int s = 0; s < NoteModel::kWindow; ++s) loudest = std::max(loudest, std::abs(dst[s]));
            if (const float by = NoteModel::raise(loudest); by > 1) for (int s = 0; s < NoteModel::kWindow; ++s) dst[s] *= by;
        }
        if (!m_model->run(batch.data(), count, noteOut.data(), onsetOut.data(), &problem)) return false;
        const qsizetype add = qsizetype(count) * NoteModel::kUsable * kKeys;
        const qsizetype at = noteBytes.size();
        noteBytes.resize(at + add);
        onsetBytes.resize(at + add);
        auto* n8 = reinterpret_cast<quint8*>(noteBytes.data()) + at;
        auto* o8 = reinterpret_cast<quint8*>(onsetBytes.data()) + at;
        for (int i = 0; i < count; ++i)
            for (int f = NoteModel::kEdge; f < NoteModel::kEdge + NoteModel::kUsable; ++f) {
                const float* nrow = noteOut.data() + (size_t(i) * NoteModel::kFrames + f) * kKeys;
                const float* orow = onsetOut.data() + (size_t(i) * NoteModel::kFrames + f) * kKeys;
                for (int k = 0; k < kKeys; ++k) {
                    *n8++ = quint8(std::lround(std::clamp(nrow[k], 0.f, 1.f) * 255.f));
                    *o8++ = quint8(std::lround(std::clamp(orow[k], 0.f, 1.f) * 255.f));
                }
            }
        nextWindow += count;
        const qint64 drop = std::min<qint64>(qint64(nextWindow) * NoteModel::kStep - base, qint64(pending.size()));
        if (drop > 0) {
            pending.erase(pending.begin(), pending.begin() + drop);
            base += drop;
        }
        if (!m_advanced) show();
        return true;
    };

    const auto sink = [&](const float* samples, qint64 count) {
        for (qint64 i = 0; i < count; ++i) {
            const float v = samples[i];
            if (inBlock == 0) blockLow = blockHigh = v;
            blockLow = std::min(blockLow, v);
            blockHigh = std::max(blockHigh, v);
            if (++inBlock == Waveform::kBlock) {
                peaks.append(char(std::lround(std::clamp(blockLow, -1.f, 1.f) * 127)));
                peaks.append(char(std::lround(std::clamp(blockHigh, -1.f, 1.f) * 127)));
                inBlock = 0;
            }
        }
        decoded += count;
        if (tooLong || decoded > qint64(kMaxSeconds * kSampleRate)) { tooLong = true; return false; }
        if (m_model) {
            pending.insert(pending.end(), samples, samples + count);
            while (base + qint64(pending.size()) >= qint64(nextWindow + kBatch - 1) * NoteModel::kStep + NoteModel::kWindow) {
                if (*m_cancel) return false;
                if (!runWindows(kBatch)) return false;
            }
        }
        return !m_cancel->load();
    };
    WideSink wide;
    wide.rate = AdvancedEngine::kRate;
    if (m_advanced)
        wide.sink = [&](const float* samples, qint64 frames, int channels) {
            const double before = m_advanced->heard();
            if (!m_advanced->add(samples, frames, channels, &problem)) return false;
            if (m_advanced->heard() > before) { tell(); show(); }
            return true;
        };
    SourceInfo info;
    QString why;
    const bool ok = decode(path, sink, wide, m_cancel, &info, &why, [&](qint64 at, qint64 duration) {
        position = at;
        if (duration > 0) knownDuration = duration;
        if (duration > qint64(kMaxSeconds * 1000)) { tooLong = true; return; }
        tell();
    });
    if (tooLong) {
        *error = QStringLiteral("shhh reads recordings up to %1 long. This one is %2. Cut it into parts and read them one by one.")
                     .arg(clockText(kMaxSeconds), knownDuration > 0 ? clockText(knownDuration / 1000.0) : QStringLiteral("longer"));
        return false;
    }
    if (!problem.isEmpty()) { *error = problem; return false; }
    if (*m_cancel) return false;
    if (!ok) { *error = why; return false; }
    if (decoded < kSampleRate / 4) { *error = QStringLiteral("The recording is too short to read (under a quarter of a second)"); return false; }
    if (inBlock > 0) {
        peaks.append(char(std::lround(std::clamp(blockLow, -1.f, 1.f) * 127)));
        peaks.append(char(std::lround(std::clamp(blockHigh, -1.f, 1.f) * 127)));
    }
    out->waveform.samples = decoded;
    out->seconds = double(decoded) / kSampleRate;
    if (m_model) {
        const int needed = int((decoded + kHop - 1) / kHop);
        const int windows = (needed + NoteModel::kUsable - 1) / NoteModel::kUsable;
        while (nextWindow < windows) {
            if (*m_cancel) return false;
            if (!runWindows(std::min(kBatch, windows - nextWindow))) { *error = problem; return false; }
        }
        out->activations.frames = needed;
        noteBytes.truncate(qsizetype(needed) * kKeys);
        onsetBytes.truncate(qsizetype(needed) * kKeys);
    }
    if (m_advanced) {
        if (!m_advanced->finish(error)) return false;
        m_advanced->take(&out->advanced.notes, &out->advanced.pedals);
    }
    if (progress) progress(out->seconds, out->seconds);
    return !m_cancel->load();
}

}
