// Audio Reader: decoding, the note model, notes, beat, MIDI and the sheet. Included by tests.cpp.
#include "core/audio/Analysis.h"
#include "core/audio/AudioJob.h"
#include "core/audio/AudioMidi.h"
#include "core/audio/AudioStore.h"
#include "core/audio/Decoder.h"
#include "core/audio/NoteModel.h"
#include "core/audio/Playback.h"

#include <QBuffer>
#include <QSaveFile>
#include <random>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace {
// A piano-like tone: slightly stretched harmonics (as a real string's are), a quick attack and
// a decay, then a short release when the key lets go.
void addTone(std::vector<float>& buf, int rate, double start, double length, int midi, double amp = 1.0) {
    constexpr double pi = 3.14159265358979323846;
    const double f0 = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    const qint64 a = qint64(start * rate), held = qint64(length * rate), tail = qint64(0.06 * rate);
    double fh[10], gain[10];
    int harmonics = 0;
    for (int h = 1; h <= 10; ++h) {
        fh[harmonics] = h * f0 * std::sqrt(1 + 0.0003 * h * h);
        if (fh[harmonics] > rate / 2.0 - 1000) break;
        gain[harmonics] = 1.0 / std::pow(h, 1.3);
        ++harmonics;
    }
    for (qint64 i = 0; i < held + tail && a + i < qint64(buf.size()); ++i) {
        const double t = double(i) / rate;
        double env = std::min(1.0, t / 0.003) * std::exp(-t * 1.6);
        if (i > held) env *= std::exp(-double(i - held) / rate / 0.015);
        double s = 0;
        for (int h = 0; h < harmonics; ++h) s += gain[h] * std::sin(2 * pi * fh[h] * t);
        buf[size_t(a + i)] += float(0.22 * amp * env * s);
    }
}

bool writeWav(const QString& path, const std::vector<float>& mono, int rate, int channels) {
    QByteArray data;
    data.reserve(qsizetype(mono.size()) * channels * 2);
    for (float v : mono) {
        const qint16 s = qint16(std::lround(std::clamp(v, -1.f, 1.f) * 32767));
        for (int c = 0; c < channels; ++c) { data.append(char(s & 0xFF)); data.append(char((s >> 8) & 0xFF)); }
    }
    auto le32 = [](QByteArray& b, quint32 v) { for (int i = 0; i < 4; ++i) b.append(char((v >> (8 * i)) & 0xFF)); };
    auto le16 = [](QByteArray& b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); };
    QByteArray out("RIFF");
    le32(out, quint32(36 + data.size()));
    out.append("WAVEfmt ");
    le32(out, 16);
    le16(out, 1);
    le16(out, quint16(channels));
    le32(out, quint32(rate));
    le32(out, quint32(rate * channels * 2));
    le16(out, quint16(channels * 2));
    le16(out, 16);
    out.append("data");
    le32(out, quint32(data.size()));
    out.append(data);
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(out) == out.size() && f.commit();
}

// An MP3 as many downloads are: encoded by Windows' own MP3 encoder, with an ID3 tag holding a
// cover picture (which some decoders hang on).
bool writeMp3WithCover(const QString& path, const std::vector<float>& mono, int rate) {
#ifdef Q_OS_WIN
    const QString raw = path + ".raw.mp3";
    QFile::remove(raw);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) return false;
    bool ok = false;
    IMFSinkWriter* writer = nullptr;
    if (SUCCEEDED(MFCreateSinkWriterFromURL(QDir::toNativeSeparators(raw).toStdWString().c_str(), nullptr, nullptr, &writer))) {
        IMFMediaType* out = nullptr;
        IMFMediaType* in = nullptr;
        DWORD stream = 0;
        MFCreateMediaType(&out);
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_MP3);
        out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, UINT32(rate));
        out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);   // 128 kb/s
        MFCreateMediaType(&in);
        in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, UINT32(rate));
        in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, UINT32(rate * 4));
        ok = SUCCEEDED(writer->AddStream(out, &stream)) && SUCCEEDED(writer->SetInputMediaType(stream, in, nullptr)) && SUCCEEDED(writer->BeginWriting());
        const int chunk = rate / 10;
        for (size_t at = 0; ok && at < mono.size(); at += chunk) {
            const int frames = int(std::min<size_t>(chunk, mono.size() - at));
            IMFMediaBuffer* buffer = nullptr;
            IMFSample* sample = nullptr;
            ok = SUCCEEDED(MFCreateMemoryBuffer(DWORD(frames * 4), &buffer));
            BYTE* data = nullptr;
            if (ok && SUCCEEDED(buffer->Lock(&data, nullptr, nullptr))) {
                auto* pcm = reinterpret_cast<qint16*>(data);
                for (int i = 0; i < frames; ++i) pcm[2 * i] = pcm[2 * i + 1] = qint16(std::lround(std::clamp(mono[at + i], -1.f, 1.f) * 32767));
                buffer->Unlock();
                buffer->SetCurrentLength(DWORD(frames * 4));
            }
            ok = ok && SUCCEEDED(MFCreateSample(&sample)) && SUCCEEDED(sample->AddBuffer(buffer))
                 && SUCCEEDED(sample->SetSampleTime(LONGLONG(at) * 10000000LL / rate)) && SUCCEEDED(sample->SetSampleDuration(LONGLONG(frames) * 10000000LL / rate))
                 && SUCCEEDED(writer->WriteSample(stream, sample));
            if (sample) sample->Release();
            if (buffer) buffer->Release();
        }
        ok = ok && SUCCEEDED(writer->Finalize());
        if (in) in->Release();
        if (out) out->Release();
        writer->Release();
    }
    MFShutdown();
    if (!ok) return false;
    QFile f(raw);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray mp3 = f.readAll();
    f.close();
    QFile::remove(raw);
    // ID3v2.3 with an APIC frame: a PNG cover.
    QImage cover(320, 320, QImage::Format_RGB32);
    cover.fill(QColor(40, 90, 160));
    QByteArray png;
    QBuffer pngBuffer(&png);
    pngBuffer.open(QIODevice::WriteOnly);
    cover.save(&pngBuffer, "PNG");
    QByteArray apic;
    apic.append(char(0)).append("image/png").append(char(0)).append(char(3)).append(char(0)).append(png);
    QByteArray frame("APIC");
    for (int sh = 24; sh >= 0; sh -= 8) frame.append(char((apic.size() >> sh) & 0xFF));
    frame.append(char(0)).append(char(0)).append(apic);
    QByteArray tag("ID3");
    tag.append(char(3)).append(char(0)).append(char(0));
    const int size = int(frame.size());
    for (int sh = 21; sh >= 0; sh -= 7) tag.append(char((size >> sh) & 0x7F));
    tag.append(frame);
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(tag + mp3) > 0 && out.commit();
#else
    Q_UNUSED(path); Q_UNUSED(mono); Q_UNUSED(rate);
    return false;
#endif
}

struct Expected { double start, length; int midi; };

// Every expected note found (same key, starting within `tolerance`); how many found notes
// matched nothing.
int matched(const QVector<Audio::Note>& found, const QVector<Expected>& expected, double tolerance, int* extra, QStringList* missing) {
    QVector<bool> used(found.size(), false);
    int hits = 0;
    for (const Expected& e : expected) {
        int best = -1;
        for (int i = 0; i < found.size(); ++i)
            if (!used[i] && found[i].midi == e.midi && std::abs(found[i].start - e.start) <= tolerance
                && (best < 0 || std::abs(found[i].start - e.start) < std::abs(found[best].start - e.start)))
                best = i;
        if (best >= 0) { used[best] = true; ++hits; }
        else if (missing) *missing << QStringLiteral("%1@%2").arg(Audio::noteName(e.midi)).arg(e.start, 0, 'f', 2);
    }
    if (extra) *extra = int(std::count(used.begin(), used.end(), false));
    return hits;
}

bool runJob(Audio::Job& job, int timeoutMs) {
    bool done = false;
    QObject::connect(&job, &Audio::Job::finished, &job, [&done] { done = true; });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < timeoutMs) wait(20);
    return done;
}
} // namespace

static void testAudioCore(const QString& tmp) {
    section("Audio Reader: decoding, note model, notes, beat, MIDI, sheet");
    using namespace Audio;
    QString why;
    const bool engine = NoteModel::available(&why);
    CHECK(engine);
    if (!engine) { std::printf("  (no note model: %s)\n", qPrintable(why)); return; }
    QDir().mkpath(tmp + "/audio");
    QString mp3Path;

    // ---- The model's frames line up with the recording; a scale, a chord, low and high notes.
    const int rate = 44100;
    std::vector<float> song(size_t(rate * 9.5), 0.f);
    QVector<Expected> expected;
    const int scale[] = {60, 62, 64, 65, 67, 69, 71, 72};
    for (int i = 0; i < 8; ++i) { expected << Expected{0.5 + i * 0.6, 0.5, scale[i]}; }
    for (int m : {60, 64, 67}) expected << Expected{5.5, 1.2, m};
    expected << Expected{7.2, 0.8, 36} << Expected{8.2, 0.6, 84};
    for (const Expected& e : expected) addTone(song, rate, e.start, e.length, e.midi);
    const QString wav = tmp + "/audio/scale.wav";
    CHECK(writeWav(wav, song, rate, 2));

    // Decoding: mono at 22050 Hz, as long as the file.
    qint64 got = 0;
    double energy = 0;
    SourceInfo info;
    QString err;
    std::atomic_bool cancel{false};
    CHECK(decode(wav, [&](const float* p, qint64 n) { got += n; for (qint64 i = 0; i < n; ++i) energy += p[i] * p[i]; return true; }, &cancel, &info, &err));
    CHECK(std::abs(got - qint64(9.5 * kSampleRate)) < kSampleRate / 20 && energy > 1);
    std::printf("  decoded %lld samples%s\n", got, info.converted ? " (converted here)" : "");
    // Not audio at all; missing.
    QFile junk(tmp + "/audio/junk.mp3");
    CHECK(junk.open(QIODevice::WriteOnly));
    junk.write(QByteArray(4096, 'x'));
    junk.close();
    CHECK(!decode(junk.fileName(), [](const float*, qint64) { return true; }, &cancel, nullptr, &err) && !err.isEmpty());
    CHECK(!decode(tmp + "/audio/none.wav", [](const float*, qint64) { return true; }, &cancel, nullptr, &err) && err.contains("isn't there"));
    // An MP3 with a cover picture in its tag (as downloaded music often is): decoded whole, quickly.
    {
        const QString mp3 = tmp + "/audio/scale – with cover.mp3";   // an en dash in the name too
        const bool written = writeMp3WithCover(mp3, song, rate);
        CHECK(written);
        if (written) {
            qint64 n = 0;
            QElapsedTimer t;
            t.start();
            SourceInfo mi;
            const bool ok = decode(mp3, [&](const float*, qint64 c) { n += c; return true; }, &cancel, &mi, &err);
            std::printf("  MP3 with a cover: %s in %lld ms, %.2f s, by %s\n", ok ? "decoded" : qPrintable("FAILED: " + err), t.elapsed(), n / double(kSampleRate), qPrintable(mi.decoder));
            CHECK(ok && std::abs(n / double(kSampleRate) - 9.5) < 0.2 && t.elapsed() < 10000);
            mp3Path = mp3;
        }
    }

    // The whole reading, on its own thread.
    Settings settings;
    settings.saveMidi = false;
    settings.engine = Engine::Legacy;   // (the Shhh Audio Engine: ReaderTests.inc)
    Job job;
    QElapsedTimer clock;
    clock.start();
    CHECK(job.start(wav, settings, &err));
    CHECK(job.running() && !job.start(wav, settings, &err));
    CHECK(runJob(job, 120000));
    std::printf("  read in %lld ms: %s\n", clock.elapsed(), qPrintable(job.detail(Step::Listen)));
    CHECK(job.succeeded() && !job.running());
    if (!job.succeeded()) { std::printf("  FAILINFO %s\n", qPrintable(job.error())); return; }
    for (int s = 0; s < int(Step::Sheet); ++s) CHECK(job.state(Step(s)) == Transcribe::StageState::Done);
    CHECK(job.state(Step::Sheet) == Transcribe::StageState::Pending && job.progress() > 0.99);
    const Transcription& t = job.transcription();
    const Activations& act = job.activations();
    CHECK(act.frames == int((got + kHop - 1) / kHop) && act.note.size() == qsizetype(act.frames) * kKeys);
    int extra = 0;
    QStringList missing;
    const int hits = matched(t.notes, expected, 0.035, &extra, &missing);
    std::printf("  %d of %d notes found within 35 ms, %d other notes%s%s\n", hits, int(expected.size()), extra,
                missing.isEmpty() ? "" : "; missing: ", qPrintable(missing.join(", ")));
    CHECK(hits == expected.size());
    // Anything else heard (overtones of the notes played, here) is never passed off as sure:
    // marked doubtful, saying why.
    CHECK(extra <= 6);
    for (const Note& n : t.notes) {
        bool known = false;
        for (const Expected& e : expected) known |= e.midi == n.midi && std::abs(e.start - n.start) <= 0.035;
        if (known) continue;
        CHECK(n.confidence == Confidence::Low && n.doubts.join(" ").contains("overtone"));
        if (n.confidence != Confidence::Low) std::printf("  FAILINFO %s at %.3f: %s\n", qPrintable(n.name()), n.start, qPrintable(n.doubts.join("; ")));
    }
    // The notes played are sure.
    int sure = 0;
    for (const Note& n : t.notes)
        for (const Expected& e : expected) sure += e.midi == n.midi && std::abs(e.start - n.start) <= 0.035 && n.confidence == Confidence::High;
    CHECK(sure >= expected.size() - 1);
    // Lengths roughly as played (the model hears the decay, so a note may ring a little longer).
    for (const Note& n : t.notes)
        if (n.midi == 64 && std::abs(n.start - 5.5) < 0.05) CHECK(n.length() > 0.9 && n.length() < 1.8);
    // Unsure notes say why.
    for (const Note& n : t.notes) if (n.confidence != Confidence::High) CHECK(!n.doubts.isEmpty());

    // The MP3 with a cover reads through to the end too, finding the same notes.
    if (!mp3Path.isEmpty()) {
        Job mj;
        CHECK(mj.start(mp3Path, settings, &err) && runJob(mj, 120000) && mj.succeeded());
        int mExtra = 0;
        const int mHits = matched(mj.transcription().notes, expected, 0.05, &mExtra, nullptr);
        std::printf("  MP3: %d of %d notes found\n", mHits, int(expected.size()));
        CHECK(mHits == expected.size());
        Store::instance().remove(mj.record().id);
    }
    // Kept with the reading: what was heard, the notes, the MIDI; in the history.
    auto& store = Store::instance();
    const Record* rec = store.find(job.record().id);
    CHECK(rec && rec->status == "analyzed" && rec->notes == t.notes.size() && rec->sourceName == "scale.wav" && !rec->sourceHash.isEmpty());
    CHECK(rec && rec->engine.startsWith("Basic Pitch · ONNX Runtime 1."));
    Activations act2;
    Waveform wave2;
    CHECK(store.loadAnalysis(job.record().id, &act2, &wave2, &err) && act2.frames == act.frames && act2.note == act.note && act2.onset == act.onset);
    CHECK(wave2.samples == got && wave2.blocks() == int((got + Waveform::kBlock - 1) / Waveform::kBlock));
    Transcription t2;
    CHECK(store.loadTranscription(job.record().id, &t2, &err) && t2.notes.size() == t.notes.size());
    // Found again from what was heard: the same notes (finding is deterministic).
    const Transcription again = analyze(act2, wave2, settings);
    CHECK(again.notes.size() == t.notes.size());
    bool same = again.notes.size() == t.notes.size();
    for (int i = 0; same && i < t.notes.size(); ++i)
        same = again.notes[i].midi == t.notes[i].midi && std::abs(again.notes[i].start - t.notes[i].start) < 1e-4;
    CHECK(same);
    // Stricter detection finds no more notes; the range leaves out what's outside it.
    Settings strict = settings;
    strict.detection = 0;
    CHECK(findNotes(act2, strict).notes.size() <= t.notes.size());
    Settings narrow = settings;
    narrow.lowest = 48;
    narrow.highest = 80;
    bool inside = true;
    for (const Note& n : findNotes(act2, narrow).notes) inside &= n.midi >= 48 && n.midi <= 80;
    CHECK(inside);

    // MIDI: read back, the same notes at the same times (to the millisecond).
    MidiOptions mo;
    mo.title = "Scale";
    int ppq = 0;
    const QByteArray midi = toMidi(t, mo, &ppq);
    Midi::File back;
    CHECK(Midi::parse(midi, &back, &err) && ppq == 960);
    CHECK(back.notes.size() == t.notes.size());
    if (back.notes.size() == t.notes.size() && !t.notes.isEmpty()) {
        // The MIDI starts at the bar the first note is in: times differ by one constant.
        const double offset = t.notes.first().start - back.tickToUs(back.notes.first().tick) / 1e6;
        double worst = 0;
        QVector<Note> sorted = t.notes;
        for (int i = 0; i < sorted.size(); ++i)
            worst = std::max(worst, std::abs(back.tickToUs(back.notes[i].tick) / 1e6 + offset - sorted[i].start));
        CHECK(worst < 0.002);
        CHECK(offset >= 0);
    }
    // The sheet, through shhh's MIDI import.
    const Transcribe::SheetConversion sc = toSheet(t, *rec, settings);
    CHECK(sc.ok && !sc.sheetId.isEmpty() && sc.notes == t.notes.size());
    const SheetEntry* sheet = SheetStore::instance().find(sc.sheetId);
    CHECK(sheet && sheet->name == "scale");
    // Playing the transcription: a beat a second.
    const Transcribe::Performance perf = performance(t);
    CHECK(perf.notes.size() == t.notes.size() && std::abs(perf.totalSeconds() - std::max(t.duration, t.notes.last().end)) < 0.002);

    // ---- The beat: 4/4 at 120 with the bass on each downbeat; a waltz at 90; no beat at all.
    {
        std::vector<float> beat(size_t(rate * 17.5), 0.f);
        const double spb = 0.5;
        for (int bar = 0; bar < 8; ++bar)
            for (int b = 0; b < 4; ++b) {
                const double at = 0.4 + (bar * 4 + b) * spb;
                if (b == 0) addTone(beat, rate, at, 0.45, bar % 2 ? 43 : 36, 1.2);
                else for (int m : {60, 64, 67}) addTone(beat, rate, at, 0.3, m + (bar % 2 ? 2 : 0), 0.6);
            }
        const QString path = tmp + "/audio/four.wav";
        CHECK(writeWav(path, beat, rate, 1));
        Job j;
        CHECK(j.start(path, settings, &err) && runJob(j, 120000) && j.succeeded());
        const Beats& b = j.transcription().beats;
        std::printf("  4/4 at 120: %.1f BPM, %d beats a bar, confidence %.2f, downbeat at %.2f s\n", b.bpm, b.beatsPerBar, b.confidence,
                    b.times.value(b.downbeat, -1));
        CHECK(std::abs(b.bpm - 120) < 2 && b.beatsPerBar == 4 && b.steady() && b.source == "found");
        // Bars start on the bass notes.
        if (!b.times.isEmpty()) CHECK(std::abs(std::fmod(b.times.value(b.downbeat) - 0.4 + 0.05, 2.0) - 0.05) < 0.05);
        // The MIDI's bars follow: each bass note at the start of a bar.
        MidiOptions follow;
        const QByteArray m = toMidi(j.transcription(), follow, &ppq);
        Midi::File f;
        CHECK(Midi::parse(m, &f, &err) && f.timeSigNumerator == 4);
        int onBar = 0, bass = 0;
        for (const Midi::Note& n : f.notes)
            if (n.pitch == 36 || n.pitch == 43) { ++bass; onBar += n.tick % (4 * ppq) == 0; }
        CHECK(bass == 8 && onBar == bass);
        if (onBar != bass) for (const Midi::Note& n : f.notes) if (n.pitch == 36 || n.pitch == 43) std::printf("  FAILINFO bass %d at tick %lld\n", n.pitch, n.tick);
        // And the sheet has a line a bar.
        const Midi::Conversion conv = Midi::convert(f, Midi::Options{}, "four.mid");
        CHECK(conv.text.count('\n') == 7);
        // The tempo you set wins.
        Settings yours = settings;
        yours.bpm = 60;
        const Beats b60 = findBeats(j.activations(), j.transcription().notes, yours, j.transcription().duration);
        CHECK(b60.source == "you" && std::abs(b60.bpm - 60) < 1e-9);
        Store::instance().remove(j.record().id);
    }
    {
        std::vector<float> waltz(size_t(rate * 22), 0.f);
        const double spb = 60.0 / 90;
        for (int bar = 0; bar < 10; ++bar)
            for (int b = 0; b < 3; ++b) {
                const double at = 0.3 + (bar * 3 + b) * spb;
                if (b == 0) addTone(waltz, rate, at, 0.6, 38 + (bar % 3) * 2, 1.3);
                else for (int m : {62, 66, 69}) addTone(waltz, rate, at, 0.3, m, 0.5);
            }
        const QString path = tmp + "/audio/waltz.wav";
        CHECK(writeWav(path, waltz, rate, 1));
        Job j;
        CHECK(j.start(path, settings, &err) && runJob(j, 120000) && j.succeeded());
        const Beats& b = j.transcription().beats;
        std::printf("  waltz at 90: %.1f BPM, %d beats a bar, confidence %.2f\n", b.bpm, b.beatsPerBar, b.confidence);
        CHECK(std::abs(b.bpm - 90) < 2 && b.beatsPerBar == 3 && b.steady());
        Store::instance().remove(j.record().id);
    }
    {
        std::vector<float> loose(size_t(rate * 16), 0.f);
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> gap(0.12, 0.9);
        std::uniform_int_distribution<int> key(48, 76);
        for (double at = 0.3; at < 15; at += gap(rng)) addTone(loose, rate, at, 0.25, key(rng), 0.8);
        const QString path = tmp + "/audio/loose.wav";
        CHECK(writeWav(path, loose, rate, 1));
        Job j;
        CHECK(j.start(path, settings, &err) && runJob(j, 120000) && j.succeeded());
        const Beats& b = j.transcription().beats;
        std::printf("  no beat: %.1f BPM, confidence %.2f\n", b.bpm, b.confidence);
        CHECK(!b.steady());
        CHECK(j.transcription().limits.join(" ").contains("No steady beat"));
        Store::instance().remove(j.record().id);
    }

    // ---- Cancelling: nothing kept.
    {
        const int before = int(store.all().size());
        Job j;
        CHECK(j.start(wav, settings, &err));
        j.cancel();
        CHECK(runJob(j, 60000) && !j.succeeded() && j.error() == "Cancelled");
        CHECK(store.all().size() == before && !QFileInfo::exists(store.folderOf(j.record().id)));
    }
    // ---- A file without sound: kept in the history as failed, with why.
    {
        Job j;
        CHECK(j.start(junk.fileName(), settings, &err) && runJob(j, 60000) && !j.succeeded() && !j.error().isEmpty());
        const Record* r = store.find(j.record().id);
        CHECK(r && r->status == "failed" && !r->error.isEmpty());
        store.remove(j.record().id);
    }

    // ---- A held note and a key played again, from what the model heard.
    {
        auto heard = [](int restartOnset, bool dip) {
            Activations a;
            a.frames = 300;
            a.note = QByteArray(300 * kKeys, char(0));
            a.onset = QByteArray(300 * kKeys, char(0));
            const int k = 60 - kLowestMidi;
            for (int f = 10; f < 250; ++f) a.note[f * kKeys + k] = char(200);
            if (dip) for (int f = 116; f < 120; ++f) a.note[f * kKeys + k] = char(60);
            a.onset[10 * kKeys + k] = char(230);
            a.onset[119 * kKeys + k] = char(restartOnset / 2);
            a.onset[120 * kKeys + k] = char(restartOnset);
            a.onset[121 * kKeys + k] = char(restartOnset / 2);
            return findNotes(a, Settings{});
        };
        const Found held = heard(150, false);       // a faint start (0.59), no dip: the same note sounding on
        CHECK(held.notes.size() == 1 && held.heldAsOne == 1 && held.notes[0].again.size() == 1
              && std::abs(held.notes[0].again[0] - frameTime(120)) < 0.02 && held.notes[0].length() > 2.5);
        const Found again = heard(235, false);      // a clear start: played again
        CHECK(again.notes.size() == 2 && again.heldAsOne == 0);
        const Found fell = heard(150, true);        // its sound fell away first: played again
        CHECK(fell.notes.size() == 2 && fell.heldAsOne == 0);
        // Said, not counted against it; kept in what's saved.
        Transcription t1;
        t1.notes = held.notes;
        assess(&t1, Settings{});
        CHECK(t1.notes[0].doubts.join(" ").contains("played again") && t1.notes[0].confidence == Confidence::High);
        const QVector<double> kept = Transcription::fromJson(t1.toJson()).notes[0].again;
        CHECK(kept.size() == 1 && std::abs(kept[0] - t1.notes[0].again[0]) < 1e-4);
    }

    // ---- Beats: time and beat, snapping, bars.
    {
        Beats b;
        b.times = {1.0, 1.5, 2.0, 2.5, 3.0};
        b.bpm = 120;
        b.beatsPerBar = 2;
        b.downbeat = 1;
        CHECK(std::abs(b.beatAt(1.75) - 1.5) < 1e-9 && std::abs(b.timeOfBeat(1.5) - 1.75) < 1e-9);
        CHECK(std::abs(b.beatAt(0.5) + 1) < 1e-9 && std::abs(b.timeOfBeat(6) - 4.0) < 1e-9);   // the spacing goes on
        CHECK(std::abs(b.snap(1.63, 4) - 1.625) < 1e-9 && std::abs(b.snap(1.63, 1) - 1.5) < 1e-9);
        CHECK(b.barAt(1.6) == 1 && b.barAt(2.6) == 2 && b.barAt(1.2) == 0 && std::abs(b.barStart(2) - 2.5) < 1e-9);
        Transcription q;
        q.beats = b;
        Note n;
        n.id = 1;
        n.start = 1.63;
        n.end = 1.98;
        q.notes << n;
        q.nextId = 2;
        CHECK(quantize(&q, {1}, 4, 1.0) == 1 && std::abs(q.notes[0].start - 1.625) < 1e-9 && std::abs(q.notes[0].end - 2.0) < 1e-9 && q.notes[0].edited);
        q.notes[0].start = 1.7;
        CHECK(quantize(&q, {1}, 2, 0.5) == 1 && std::abs(q.notes[0].start - 1.725) < 1e-9);   // half of the way to 1.75
        // JSON keeps everything.
        const Transcription r = Transcription::fromJson(q.toJson());
        CHECK(r.notes.size() == 1 && r.notes[0].edited && r.beats.times == b.times && r.beats.downbeat == 1 && r.nextId == 2);
    }
    Store::instance().remove(job.record().id);
}
