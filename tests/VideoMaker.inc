// Piano videos to test Synthesia Video Reader with: a keyboard lighting up to notes that are known, drawn
// and encoded (H.264, AAC) by Windows' own encoders, so they're read like any other video — in sizes,
// layouts and styles of every kind. Included by VideoTests.inc (needs AudioTests.inc's addTone).
#include <QImage>
#include <QPainter>
#include <QVector>
#include <functional>
#include <random>
#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

namespace VideoMaker {

struct Key { double start, length; int midi, hand; };

struct Style {
    QSize size{1280, 720};
    double fps = 30;
    int first = 21, last = 108;             // the keyboard's lowest and highest white key
    QRectF keys{0, 560, 1280, 160};         // where it is (past the picture's edges: cropped)
    double blackLength = 0.63, blackWidth = 0.58, angle = 0;
    QColor white{250, 250, 248}, black{22, 22, 24}, ground{46, 46, 48};
    QColor light[3]{QColor(138, 168, 212), QColor(203, 144, 214), QColor(240, 180, 60)};
    bool falling = true, letters = false, glow = false, names = false;
    double speed = 180;                     // pixels a second
    double title = 0;                       // a title card over everything, this long
    double gap = 0.02;                      // keys go dark this much before a note ends
    double soundLater = 0;                  // the sound comes this much after the picture
    bool sound = true, noise = false;
};

inline bool blackKey(int midi) { static const bool b[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0}; return b[midi % 12]; }
inline int whitesUpTo(int from, int to) { int n = 0; for (int m = from; m < to; ++m) n += !blackKey(m); return n; }

// Where a key is in the picture (its whole width).
inline QRectF keyRect(const Style& s, int midi) {
    const double w = s.keys.width() / (whitesUpTo(s.first, s.last) + 1);
    const double x = s.keys.left() + whitesUpTo(s.first, midi) * w;
    if (!blackKey(midi)) return QRectF(x, s.keys.top(), w, s.keys.height());
    // As on a real piano: the outer ones of each group sit to the outside.
    static const double off[12] = {0, -0.13, 0, 0.13, 0, 0, -0.17, 0, 0, 0, 0.17, 0};
    return QRectF(x + off[midi % 12] * w * 0.6 - s.blackWidth * w / 2, s.keys.top(), s.blackWidth * w, s.keys.height() * s.blackLength);
}

inline void paint(QImage& im, const Style& s, const QVector<Key>& notes, double t) {
    QPainter p(&im);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(im.rect(), s.ground);
    if (s.angle != 0) { p.translate(s.keys.topLeft()); p.rotate(s.angle); p.translate(-s.keys.topLeft()); }
    if (s.falling) {
        p.setPen(QPen(s.ground.lighter(135), 1));
        for (int m = s.first; m <= s.last; ++m) if (m % 12 == 0 || m % 12 == 5) { const double x = keyRect(s, m).left(); p.drawLine(QPointF(x, 0), QPointF(x, s.keys.top())); }
        p.setClipRect(QRectF(s.keys.left() - 50, -2000, s.keys.width() + 100, 2000 + s.keys.top()));
        for (const Key& k : notes) {
            const double bottom = s.keys.top() - (k.start - t) * s.speed, top = bottom - k.length * s.speed + std::max(2.0, s.gap * s.speed);
            if (bottom < -20 || top > s.keys.top()) continue;
            const QRectF r = keyRect(s, k.midi);
            const QColor c = blackKey(k.midi) ? s.light[k.hand].darker(150) : s.light[k.hand];
            p.setPen(QPen(c.darker(160), 1));
            p.setBrush(c);
            p.drawRoundedRect(QRectF(r.left() + 0.5, top, r.width() - 1, std::max(3.0, bottom - top)), 3, 3);
            if (s.letters) {
                QFont f(QStringLiteral("Arial"));
                f.setPixelSize(std::max(7, int(r.width() * 0.75)));
                f.setBold(true);
                p.setFont(f);
                p.setPen(Qt::black);
                const QRectF at(r.left(), bottom - r.width() - 3, r.width(), r.width());
                const QString name(QLatin1Char("CCDDEFFGGAAB"[k.midi % 12]));
                p.drawText(at.translated(1, 1), Qt::AlignCenter, name);
                p.setPen(Qt::white);
                p.drawText(at, Qt::AlignCenter, name);
            }
        }
        p.setClipping(false);
    }
    const auto lit = [&](int midi) { for (const Key& k : notes) if (k.midi == midi && t >= k.start && t < k.start + k.length - s.gap) return k.hand; return -1; };
    p.setPen(QPen(QColor(90, 90, 90), 1));
    for (int m = s.first; m <= s.last; ++m) {
        if (blackKey(m)) continue;
        const int h = lit(m);
        p.setBrush(h >= 0 ? s.light[h] : s.white);
        p.drawRect(keyRect(s, m));
        if (s.names && m % 12 == 0) {
            QFont f(QStringLiteral("Arial"));
            f.setPixelSize(std::max(7, int(keyRect(s, m).width() * 0.6)));
            p.setFont(f);
            p.drawText(keyRect(s, m).adjusted(0, 0, 0, -3), Qt::AlignHCenter | Qt::AlignBottom, QStringLiteral("C%1").arg(m / 12 - 1));
        }
    }
    for (int m = s.first; m <= s.last; ++m) {
        if (!blackKey(m)) continue;
        const int h = lit(m);
        p.setPen(QPen(QColor(10, 10, 10), 1));
        p.setBrush(h >= 0 ? s.light[h].darker(150) : s.black);
        p.drawRect(keyRect(s, m));
    }
    if (s.glow)
        for (const Key& k : notes) {
            if (t < k.start || t >= k.start + std::min(k.length, 0.25)) continue;
            const QRectF r = keyRect(s, k.midi);
            QRadialGradient g(QPointF(r.center().x(), s.keys.top()), r.width() * 1.6);
            g.setColorAt(0, QColor(255, 255, 255, 220));
            g.setColorAt(1, QColor(255, 255, 255, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawEllipse(QPointF(r.center().x(), s.keys.top()), r.width() * 1.6, r.width() * 1.6);
        }
    p.resetTransform();
    if (t < s.title) {
        // A title card that fades away in the end.
        const double fade = std::clamp((s.title - t) / 0.4, 0.0, 1.0);
        p.setOpacity(fade);
        p.fillRect(im.rect(), QColor(12, 12, 30));
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(im.height() / 10);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(im.rect(), Qt::AlignCenter, QStringLiteral("Test piece"));
    }
    p.end();
    if (s.noise) {
        // As a camera sees it: some noise, light from one side.
        static std::mt19937 rng(7);
        for (int y = 0; y < im.height(); ++y) {
            auto* q = reinterpret_cast<QRgb*>(im.scanLine(y));
            for (int x = 0; x < im.width(); ++x) {
                const int n = int(rng() % 13) - 6;
                const double light = 0.86 + 0.14 * x / im.width();
                const auto c = [&](int v) { return std::clamp(int(v * light) + n, 0, 255); };
                q[x] = qRgb(c(qRed(q[x])), c(qGreen(q[x])), c(qBlue(q[x])));
            }
        }
    }
}

// A picture and sound, encoded. `draw`: the picture at a time (RGB32).
inline bool write(const QString& path, const QSize& size, double fps, double seconds, const std::function<void(QImage&, double)>& draw, const std::vector<float>& mono, int rate) {
    QFile::remove(path);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) return false;
    bool ok = false;
    IMFSinkWriter* writer = nullptr;
    if (SUCCEEDED(MFCreateSinkWriterFromURL(QDir::toNativeSeparators(path).toStdWString().c_str(), nullptr, nullptr, &writer))) {
        IMFMediaType *vo = nullptr, *vi = nullptr, *ao = nullptr, *ai = nullptr;
        DWORD video = 0, audio = 0;
        const UINT32 num = UINT32(std::lround(fps * 1000)), den = 1000;
        MFCreateMediaType(&vo);
        vo->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        vo->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        vo->SetUINT32(MF_MT_AVG_BITRATE, UINT32(std::max(900000.0, size.width() * size.height() * fps * 0.07)));
        vo->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(vo, MF_MT_FRAME_SIZE, UINT32(size.width()), UINT32(size.height()));
        MFSetAttributeRatio(vo, MF_MT_FRAME_RATE, num, den);
        MFSetAttributeRatio(vo, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        MFCreateMediaType(&vi);
        vi->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        vi->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        vi->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        vi->SetUINT32(MF_MT_DEFAULT_STRIDE, UINT32(size.width() * 4));   // (top row first)
        MFSetAttributeSize(vi, MF_MT_FRAME_SIZE, UINT32(size.width()), UINT32(size.height()));
        MFSetAttributeRatio(vi, MF_MT_FRAME_RATE, num, den);
        MFSetAttributeRatio(vi, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        ok = SUCCEEDED(writer->AddStream(vo, &video)) && SUCCEEDED(writer->SetInputMediaType(video, vi, nullptr));
        if (ok && !mono.empty()) {
            MFCreateMediaType(&ao);
            ao->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            ao->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
            ao->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, UINT32(rate));
            ao->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            ao->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            ao->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
            MFCreateMediaType(&ai);
            ai->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            ai->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            ai->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, UINT32(rate));
            ai->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            ai->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            ai->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
            ai->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, UINT32(rate * 4));
            ok = SUCCEEDED(writer->AddStream(ao, &audio)) && SUCCEEDED(writer->SetInputMediaType(audio, ai, nullptr));
        }
        ok = ok && SUCCEEDED(writer->BeginWriting());
        const auto put = [&](DWORD stream, const void* from, DWORD bytes, double at, double length) {
            IMFMediaBuffer* buffer = nullptr;
            IMFSample* sample = nullptr;
            BYTE* data = nullptr;
            bool good = SUCCEEDED(MFCreateMemoryBuffer(bytes, &buffer)) && SUCCEEDED(buffer->Lock(&data, nullptr, nullptr));
            if (good) { memcpy(data, from, bytes); buffer->Unlock(); buffer->SetCurrentLength(bytes); }
            good = good && SUCCEEDED(MFCreateSample(&sample)) && SUCCEEDED(sample->AddBuffer(buffer)) && SUCCEEDED(sample->SetSampleTime(LONGLONG(at * 1e7)))
                   && SUCCEEDED(sample->SetSampleDuration(LONGLONG(length * 1e7))) && SUCCEEDED(writer->WriteSample(stream, sample));
            if (sample) sample->Release();
            if (buffer) buffer->Release();
            return good;
        };
        QImage im(size, QImage::Format_RGB32);
        size_t heard = 0;
        std::vector<qint16> pcm;
        const int frames = int(std::lround(seconds * fps));
        for (int f = 0; ok && f < frames; ++f) {
            draw(im, f / fps);
            ok = put(video, im.constBits(), DWORD(im.sizeInBytes()), f / fps, 1 / fps);
            while (ok && heard < mono.size() && double(heard) / rate < (f + 1) / fps + 0.2) {
                const size_t n = std::min<size_t>(size_t(rate / 10), mono.size() - heard);
                pcm.resize(n * 2);
                for (size_t i = 0; i < n; ++i) pcm[2 * i] = pcm[2 * i + 1] = qint16(std::lround(std::clamp(mono[heard + i], -1.f, 1.f) * 32767));
                ok = put(audio, pcm.data(), DWORD(n * 4), double(heard) / rate, double(n) / rate);
                heard += n;
            }
        }
        ok = ok && SUCCEEDED(writer->Finalize());
        for (IMFMediaType* t : {vo, vi, ao, ai}) if (t) t->Release();
        writer->Release();
    }
    MFShutdown();
    return ok;
}

// Something to play: a bass and chords in the left hand, a melody with runs, repeated keys and black
// ones in the right.
inline QVector<Key> piece(int first, int last, double seconds, unsigned seed, double from = 0.8) {
    std::mt19937 rng(seed);
    const auto any = [&](int a, int b) { return a + int(rng() % unsigned(std::max(1, b - a + 1))); };
    QVector<Key> out;
    const int middle = std::clamp((first + last) / 2, first + 12, last - 12);
    const int chords[4][3] = {{0, 4, 7}, {9, 12, 16}, {5, 9, 12}, {7, 11, 14}};
    const double beat = 0.5;
    double t = from;
    for (int bar = 0; t + 4 * beat < seconds - 0.6; ++bar, t += 4 * beat) {
        const int root = middle - 24 - (middle - 24) % 12;
        const int* chord = chords[bar % 4];
        // Left: the root held for the bar, the chord on beats 2 and 4.
        const auto left = [&](double at, double length, int midi) { while (midi < first) midi += 12; if (midi <= middle - 1) out << Key{at, length, midi, 0}; };
        left(t, 4 * beat - 0.1, root + chord[0] % 12);
        for (int i = 0; i < 3; ++i) for (int b : {1, 3}) if (root + 12 + chord[i] % 12 != root + chord[0] % 12) left(t + b * beat, beat * 0.9, root + 12 + chord[i] % 12);
        // Right.
        int at = middle + 5 + any(0, 6);
        const auto right = [&](double when, double length, int midi) { while (midi > last) midi -= 12; while (midi <= middle + 1) midi += 12; if (midi <= last) out << Key{when, length, midi, 1}; };
        switch (bar % 4) {
        case 0: for (int i = 0; i < 8; ++i) right(t + i * beat / 2, beat * 0.45, at + i); break;                 // up by semitones: black keys too
        case 1: for (int i = 0; i < 4; ++i) right(t + i * beat, beat * 0.95, at + 2); break;                       // the same key again and again
        case 2: for (int i = 0; i < 16; ++i) right(t + i * beat / 4, beat * 0.24, at + (i % 8 < 4 ? i % 4 * 2 : 8 - i % 4 * 2) + 1); break;   // a fast run
        default: for (int m : {0, 4, 7, 12}) right(t, beat * 1.9, at + m); for (int m : {1, 5, 8}) right(t + 2 * beat, beat * 1.9, at + m); break;
        }
    }
    // One key at a time: a note that would sound over another on its key ends first.
    std::sort(out.begin(), out.end(), [](const Key& a, const Key& b) { return a.start < b.start || (a.start == b.start && a.midi < b.midi); });
    QVector<Key> clean;
    for (const Key& k : out) {
        bool clash = false;
        for (Key& c : clean) if (c.midi == k.midi && c.start + c.length > k.start - 0.001) { if (k.start - c.start < 0.1) clash = true; else c.length = k.start - c.start; }
        if (!clash) clean << k;
    }
    return clean;
}

inline std::vector<float> sound(const QVector<Key>& notes, double seconds, int rate, double later) {
    std::vector<float> out(size_t(seconds * rate), 0.f);
    for (const Key& k : notes) if (k.start + later > 0) addTone(out, rate, k.start + later, k.length, k.midi, 0.55);
    return out;
}

inline bool make(const QString& path, const Style& s, const QVector<Key>& notes, double seconds) {
    return write(path, s.size, s.fps, seconds, [&](QImage& im, double t) { paint(im, s, notes, t); }, s.sound ? sound(notes, seconds, 44100, s.soundLater) : std::vector<float>{}, 44100);
}

// The layouts to read: sizes, ranges, colors, with and without falling notes.
struct Layout { const char* name; Style style; double seconds; unsigned seed; };
inline QVector<Layout> layouts() {
    QVector<Layout> out;
    {   // Synthesia as most post it: the whole piano, two hands, letters on the notes, a glow where they land.
        Style s;
        s.letters = s.glow = s.names = true;
        out << Layout{"whole", s, 14, 1};
    }
    {   // 61 keys in the middle of a small picture, one color, nothing falling, something below it.
        Style s;
        s.size = {854, 480};
        s.fps = 25;
        s.first = 36;
        s.last = 96;
        s.keys = {40, 210, 774, 130};
        s.light[0] = s.light[1] = QColor(95, 200, 80);
        s.ground = QColor(18, 24, 60);
        s.falling = false;
        s.names = true;
        out << Layout{"sixtyone", s, 13, 2};
    }
    {   // Full HD at 60 pictures a second, zoomed in: the keyboard goes past both edges; a title first.
        Style s;
        s.size = {1920, 1080};
        s.fps = 60;
        s.first = 33;
        s.last = 91;
        s.keys = {-31, 820, 1984, 260};
        s.speed = 320;
        s.title = 1.6;
        s.glow = true;
        s.light[0] = QColor(60, 130, 250);
        s.light[1] = QColor(120, 220, 60);
        out << Layout{"zoomed", s, 12, 3};
    }
    {   // As filmed: not level, uneven light, noise; 49 keys from C.
        Style s;
        s.size = {960, 540};
        s.first = 36;
        s.last = 84;
        s.keys = {60, 300, 840, 150};
        s.angle = 1.2;
        s.noise = true;
        s.falling = false;
        s.white = QColor(228, 224, 214);
        s.ground = QColor(70, 58, 50);
        s.light[0] = QColor(90, 120, 235);
        s.light[1] = QColor(235, 90, 90);
        out << Layout{"filmed", s, 13, 4};
    }
    {   // Upright, as on phones; 37 keys starting on F, pale colors.
        Style s;
        s.size = {540, 960};
        s.first = 53;
        s.last = 89;
        s.keys = {0, 700, 540, 140};
        s.speed = 260;
        s.light[0] = QColor(255, 205, 120);
        s.light[1] = QColor(150, 225, 255);
        s.letters = true;
        out << Layout{"upright", s, 13, 5};
    }
    return out;
}

} // namespace VideoMaker
