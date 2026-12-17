// Real recordings and printed music in samples\ (not part of the regular run: SHHH_TEST_ONLY=samples).
// Every file there goes through the whole of Audio Reader or Piano Sheet, as the app runs them, and
// what came out is reported â€” and written to SHHH_SAMPLES_OUT for checking by eye and by ear.
#include <QDirIterator>

namespace {
QString samplesDir() {
    const QString env = qEnvironmentVariable("SHHH_SAMPLES");
    if (!env.isEmpty()) return env;
    return QDir(QStringLiteral(SHHH_SOURCE_DIR)).filePath("samples");
}

// The sheet in the Autoplayer, as Play in Autoplayer loads it: every event planned, on the timing
// it came with, about as long as the music it came from.
void checkPlays(const QString& sheetId, double seconds) {
    auto& ap = Autoplayer::instance();
    QString err;
    const bool loaded = ap.loadSheet(sheetId, &err);
    CHECK(loaded);
    if (!loaded) { std::printf("  FAILINFO the sheet couldn't be loaded: %s\n", qPrintable(err)); return; }
    const Timing::Plan& plan = ap.plan();
    const double planned = plan.originalTotalMs / 1000.0;
    std::printf("    autoplayer: %d events planned, %s timing, %.1f s (the music: %.1f s)\n", int(plan.notes.size()),
                plan.sourceTiming ? "its own" : "shhh's", planned, seconds);
    CHECK(plan.notes.size() == ap.sheet().events.size() && plan.sourceTiming);
    CHECK(planned > seconds * 0.8 && planned < seconds * 1.2);
}

QString mmss(double s) { return QStringLiteral("%1:%2").arg(int(s) / 60).arg(int(s) % 60, 2, 10, QLatin1Char('0')); }

// The model's own start strength and how much the key's sound dipped before a note (for studying splits).
QString startFeatures(const Audio::Activations& a, const Audio::Note& n) {
    using namespace Audio;
    if (a.isEmpty()) return {};
    const int k = n.midi - kLowestMidi, f0 = int(std::lround(n.start * kFrameRate));
    double head = 0, before = 1, after = 0;
    for (int f = f0 - 1; f <= f0 + 1; ++f) if (f >= 0 && f < a.frames) head = std::max(head, a.onsetRow(f)[k] / 255.0);
    for (int f = f0 - 3; f <= f0 - 1; ++f) if (f >= 0 && f < a.frames) before = std::min(before, a.noteRow(f)[k] / 255.0);
    for (int f = f0; f <= f0 + 2; ++f) if (f >= 0 && f < a.frames) after = std::max(after, a.noteRow(f)[k] / 255.0);
    return QStringLiteral(" h%1 d%2").arg(head, 0, 'f', 2).arg(after > 0 ? before / after : 1.0, 0, 'f', 2);
}

void reportAudio(const QString& name, const Audio::Transcription& t, const Audio::Waveform& w, const QString& out, const Audio::Activations& act = {}) {
    using namespace Audio;
    std::printf("  %s: %d notes (%d sure, %d to check, %d doubtful) in %s; left out %d short, %d without an attack\n", qPrintable(name),
                int(t.notes.size()), t.count(Confidence::High), t.count(Confidence::Medium), t.count(Confidence::Low), qPrintable(mmss(t.duration)),
                t.leftShort, t.leftAttackless);
    std::printf("    beat: %.1f BPM, %d a bar, confidence %.2f (%s), %d beats\n", t.beats.bpm, t.beats.beatsPerBar, t.beats.confidence,
                qPrintable(t.beats.source), int(t.beats.times.size()));
    for (const QString& l : t.limits) std::printf("    limit: %s\n", qPrintable(l));
    // Where the notes are: every part of the recording, not only its start.
    const int buckets = std::max(1, int(std::ceil(t.duration / 15.0)));
    QVector<int> per(buckets, 0);
    for (const Note& n : t.notes) per[std::clamp(int(n.start / 15.0), 0, buckets - 1)]++;
    QStringList parts;
    for (int b = 0; b < buckets; ++b) parts << QStringLiteral("%1:%2").arg(mmss(b * 15.0)).arg(per[b]);
    std::printf("    notes every 15 s: %s\n", qPrintable(parts.join(' ')));
    // How many sound at once, and the range.
    int lo = 127, hi = 0, maxPoly = 0;
    QVector<double> ends;
    for (const Note& n : t.notes) {
        lo = std::min(lo, n.midi);
        hi = std::max(hi, n.midi);
        ends.erase(std::remove_if(ends.begin(), ends.end(), [&](double e) { return e <= n.start; }), ends.end());
        ends << n.end;
        maxPoly = std::max(maxPoly, int(ends.size()));
    }
    std::printf("    range %sâ€“%s, at most %d at once, waveform %d blocks, loudest %.2f\n", qPrintable(noteName(lo)), qPrintable(noteName(hi)), maxPoly,
                w.blocks(), w.loudest());
    if (out.isEmpty()) return;
    QFile list(out + "/" + name + ".notes.txt");
    if (list.open(QIODevice::WriteOnly)) {
        for (const Note& n : t.notes)
            list.write(QStringLiteral("%1 %2 %3 v%4 a%5 s%6 %7%9 %8\n").arg(n.start, 8, 'f', 3).arg(n.length(), 6, 'f', 3).arg(n.name(), -4)
                           .arg(n.velocity).arg(n.attack, 0, 'f', 2).arg(n.strength, 0, 'f', 2)
                           .arg(n.confidence == Confidence::High ? "sure" : n.confidence == Confidence::Medium ? "check" : "doubt", n.doubts.join("; "),
                                startFeatures(act, n)).toUtf8());
    }
}
} // namespace

static void testSamplesAudio(const QString& tmp) {
    using namespace Audio;
    section("Samples: Audio Reader on the recordings in samples\\");
    const QString dir = samplesDir();
    const QString out = qEnvironmentVariable("SHHH_SAMPLES_OUT");
    if (!out.isEmpty()) QDir().mkpath(out);
    QStringList files;
    QDirIterator it(dir, {"*.mp3", "*.wav", "*.flac", "*.m4a", "*.ogg", "*.mp4"}, QDir::Files);
    while (it.hasNext()) files << it.next();
    files.sort();
    if (files.isEmpty()) { std::printf("  (no recordings in %s)\n", qPrintable(dir)); return; }
    for (const QString& path : files) {
        const QString name = QFileInfo(path).completeBaseName();
        std::printf(" %s\n", qPrintable(QFileInfo(path).fileName()));
        // Playing it (the page plays the recording itself): it loads and its position moves.
        {
            Playback pb;
            bool ready = false, failed = false;
            QString why;
            QObject::connect(&pb, &Playback::ready, &pb, [&] { ready = true; });
            QObject::connect(&pb, &Playback::failed, &pb, [&](const QString& w) { failed = true; why = w; });
            pb.open(path);
            QElapsedTimer t;
            t.start();
            while (!ready && !failed && t.elapsed() < 15000) wait(30);
            double moved = -1;
            if (ready) {
                pb.setVolume(0);
                pb.seek(30);
                pb.play();
                wait(1500);
                moved = pb.position() - 30;
                pb.pause();
            }
            std::printf("  playback: %s, %.1f s long, moved %.2f s in 1.5 s%s\n", ready ? "ready" : failed ? "FAILED" : "NOT READY after 15 s", pb.duration(), moved,
                        failed ? qPrintable(": " + why) : "");
            CHECK(ready && moved > 0.8);
            pb.close();
        }
        // Decoding alone: how long, how fast, what came out.
        {
            QElapsedTimer t;
            t.start();
            qint64 samples = 0, lastPos = -1, duration = -1;
            int reports = 0;
            SourceInfo info;
            QString err;
            std::atomic_bool cancel{false};
            const bool ok = decode(path, [&](const float*, qint64 n) { samples += n; return true; }, &cancel, &info, &err,
                                   [&](qint64 pos, qint64 dur) { lastPos = pos; duration = dur; ++reports; });
            std::printf("  decode: %s in %lld ms, %lld samples (%.1f s), reported %lld/%lld ms over %d reports%s%s\n", ok ? "ok" : "FAILED",
                        t.elapsed(), samples, samples / double(kSampleRate), lastPos, duration, reports, info.converted ? ", converted here" : "",
                        ok ? "" : qPrintable(QStringLiteral(": ") + err));
            CHECK(ok && samples > kSampleRate);
        }
        // The whole reading, as the page runs it, watched for stalls. SHHH_SAMPLES_SETTINGS
        // ("shortestMs=60,detection=40") tries other settings; SHHH_SAMPLES_TAG names the outputs.
        Settings settings = Settings::load();
        settings.saveMidi = false;
        settings.engine = qEnvironmentVariable("SHHH_SAMPLES_ENGINE") == QLatin1String("advanced") ? Engine::Advanced : Engine::Legacy;
        {
            QJsonObject o = settings.toJson();
            for (const QString& kv : qEnvironmentVariable("SHHH_SAMPLES_SETTINGS").split(',', Qt::SkipEmptyParts)) {
                const QStringList p = kv.split('=');
                if (p.size() == 2) o[p[0].trimmed()] = p[1].trimmed() == "true" ? QJsonValue(true) : p[1].trimmed() == "false" ? QJsonValue(false) : QJsonValue(p[1].toInt());
            }
            settings = Settings::fromJson(o, settings);
        }
        const QString tag = qEnvironmentVariable("SHHH_SAMPLES_TAG");
        const QString outName = tag.isEmpty() ? name : name + "." + tag;
        Job job;
        QString err;
        CHECK(job.start(path, settings, &err));
        bool done = false, ok = false;
        QObject::connect(&job, &Job::finished, &job, [&](bool s) { done = true; ok = s; });
        QElapsedTimer t, still;
        t.start();
        still.start();
        double lastProgress = -1;
        qint64 lastReport = -10000;
        bool stalled = false;
        while (!done && t.elapsed() < 600000) {
            wait(50);
            const double p = job.progress();
            if (p != lastProgress) { lastProgress = p; still.restart(); }
            if (t.elapsed() - lastReport >= 2000) {
                lastReport = t.elapsed();
                std::printf("    %5.1f s  %3d%%  %s: %s\n", t.elapsed() / 1000.0, int(p * 100), qPrintable(stepTitle(Step::Listen)),
                            qPrintable(job.detail(Step::Listen)));
            }
            if (still.elapsed() > 60000) { stalled = true; break; }
        }
        CHECK(!stalled && done);
        if (stalled || !done) {
            std::printf("  FAILINFO stuck at %d%% for a minute: %s\n", int(lastProgress * 100), qPrintable(job.detail(Step::Listen)));
            job.cancel();
            QElapsedTimer c;
            c.start();
            while (!done && c.elapsed() < 30000) wait(50);
            continue;
        }
        std::printf("  read in %.1f s: %s\n", t.elapsed() / 1000.0, ok ? "ok" : qPrintable("FAILED: " + job.error()));
        for (int s = 0; s < kSteps; ++s) std::printf("    %s: %s\n", qPrintable(stepTitle(Step(s))), qPrintable(job.detail(Step(s))));
        CHECK(ok);
        if (!ok) continue;
        const Transcription& tr = job.transcription();
        reportAudio(outName, tr, job.waveform(), out, job.activations());
        CHECK(tr.notes.size() > 50);
        // The MIDI and the sheet, as Export and Transcribe make them.
        MidiOptions mo;
        mo.title = name;
        const QByteArray midi = toMidi(tr, mo);
        Midi::File f;
        CHECK(Midi::parse(midi, &f, &err) && f.notes.size() > 50);
        const Transcribe::SheetConversion sc = toSheet(tr, job.record(), settings);
        CHECK(sc.ok);
        const SheetEntry* sheet = SheetStore::instance().find(sc.sheetId);
        CHECK(sheet && !sheet->text.isEmpty());
        if (sheet) {
            // The sheet parses and plays: every event timed.
            const Notation::Sheet parsed = Notation::parse(sheet->text);
            std::printf("    sheet: %d events, %d lines, %d errors\n", int(parsed.events.size()), int(sheet->text.count('\n') + 1), parsed.errorCount());
            CHECK(parsed.playable());
            double first = 1e9, last = 0;
            for (const Note& n : tr.notes) { first = std::min(first, n.start); last = std::max(last, n.start); }
            checkPlays(sc.sheetId, last - first);
        }
        if (!out.isEmpty()) {
            QFile m(out + "/" + outName + ".mid");
            if (m.open(QIODevice::WriteOnly)) m.write(midi);
            if (sheet) {
                QFile s(out + "/" + outName + ".sheet.txt");
                if (s.open(QIODevice::WriteOnly)) s.write(sheet->text.toUtf8());
            }
            // The timeline, as the page shows it.
            AudioRoll roll;
            roll.resize(2400, 900);
            roll.setData(&tr, &job.waveform(), &job.activations());
            roll.show();
            wait(50);
            roll.fit();
            roll.grab().save(out + "/" + outName + ".roll.png");
            roll.setPixelsPerSecond(120);
            roll.reveal(tr.duration / 2);
            roll.grab().save(out + "/" + outName + ".roll-middle.png");
        }
        Store::instance().remove(job.record().id);
    }
    Q_UNUSED(tmp);
}

static void testSamplesPdf(const QString& tmp) {
    using namespace Transcribe;
    section("Samples: Piano Sheet on the PDFs in samples\\");
    const QString dir = samplesDir();
    const QString out = qEnvironmentVariable("SHHH_SAMPLES_OUT");
    if (!out.isEmpty()) QDir().mkpath(out);
    QStringList files;
    QDirIterator it(dir, {"*.pdf"}, QDir::Files);
    while (it.hasNext()) files << it.next();
    files.sort();
    if (files.isEmpty()) { std::printf("  (no PDFs in %s)\n", qPrintable(dir)); return; }
    if (!Engine::available()) { CHECK(false); return; }
    for (const QString& path : files) {
        const QString name = QFileInfo(path).completeBaseName();
        std::printf(" %s\n", qPrintable(QFileInfo(path).fileName()));
        if (!out.isEmpty()) {
            PdfFile pdf;
            QString err;
            if (pdf.open(path, &err))
                for (int p = 0; p < pdf.pageCount(); ++p) pdf.render(p, 110).save(QStringLiteral("%1/%2.page%3.png").arg(out, name).arg(p + 1));
        }
        if (qEnvironmentVariable("SHHH_SAMPLES_OCR") == "1") {
            // The text on each page as Windows reads it, and the tempo marks found in it.
            PdfFile pdf;
            QString e;
            if (pdf.open(path, &e))
                for (int p = 0; p < pdf.pageCount(); ++p) {
                    const QImage at300 = pdf.render(p, 300), at200 = pdf.render(p, 200);
                    if (!out.isEmpty()) at300.convertToFormat(QImage::Format_Grayscale8).save(QStringLiteral("%1/%2.page%3.300.png").arg(out, name).arg(p + 1));
                    for (const TextLine& l : recognizeText(at300, &e))
                        std::printf("    p%d ocr300 [%.0f,%.0f %.0fx%.0f] %s\n", p + 1, l.box.x(), l.box.y(), l.box.width(), l.box.height(), qPrintable(l.text));
                    for (const TextLine& l : recognizeText(at200, &e))
                        if (l.box.y() < at200.height() * 0.2) std::printf("    p%d ocr200 [%.0f,%.0f] %s\n", p + 1, l.box.x(), l.box.y(), qPrintable(l.text));
                    for (const TempoMark& m : readTempoMarks(at300, at200, &e))
                        std::printf("    p%d tempo mark: %.0f, beat %s, text '%s' at %.3f,%.3f\n", p + 1, m.number, qPrintable(m.beat.toString()), qPrintable(m.text), m.box.x(), m.box.y());
                }
        }
        Settings set = Settings::load();
        set.saveMidi = false;
        if (const int dpi = qEnvironmentVariableIntValue("SHHH_SAMPLES_PDF_DPI")) set.detail = dpi;   // 300 or 400 (0: auto)
        QString err;
        // Read before (SHHH_SAMPLES_DATA kept it): interpreted again from what the recognizer
        // read, as Read again does â€” unless SHHH_SAMPLES_RECOGNIZE=1.
        QString recordId;
        const QString hash = sha256Of(path);
        for (const Record& r : TranscriptionStore::instance().all())
            if (r.pdfHash == hash && r.status != "failed" && canReinterpret(r.id)) recordId = r.id;
        Score s;
        QByteArray midi;
        if (!recordId.isEmpty() && qEnvironmentVariable("SHHH_SAMPLES_RECOGNIZE") != "1") {
            QElapsedTimer t;
            t.start();
            const bool ok = reinterpret(recordId, set, &s, &err);
            std::printf("  read again (from what the recognizer read) in %lld ms: %s\n", t.elapsed(), ok ? "ok" : qPrintable("FAILED: " + err));
            CHECK(ok);
            if (!ok) continue;
            midi = midiFor(s, set);
        } else {
            Job job;
            bool done = false, ok = false;
            QObject::connect(&job, &Job::finished, &job, [&](bool success) { done = true; ok = success; });
            CHECK(job.start(path, set, &err));
            QElapsedTimer t;
            t.start();
            while (!done && t.elapsed() < 900000) wait(100);
            std::printf("  read in %.1f s: %s\n", t.elapsed() / 1000.0, ok ? "ok" : qPrintable("FAILED: " + job.error()));
            for (int i = 0; i < kStages; ++i) std::printf("    %s: %s\n", qPrintable(stageTitle(Stage(i))), qPrintable(job.detail(Stage(i))));
            CHECK(done && ok);
            if (!ok) continue;
            s = job.score();
            midi = job.midi();
            recordId = job.record().id;
        }
        if (!out.isEmpty()) {
            // What the recognizer wrote, for reading by eye.
            QDirIterator xml(TranscriptionStore::instance().folderOf(recordId), {"*.xml", "*.mxl"}, QDir::Files, QDirIterator::Subdirectories);
            while (xml.hasNext()) {
                const QString f = xml.next();
                QFile::remove(out + "/" + name + ".engine." + QFileInfo(f).fileName());
                QFile::copy(f, out + "/" + name + ".engine." + QFileInfo(f).fileName());
            }
        }
        int high = 0, medium = 0, low = 0;
        for (const Note& n : s.notes) (n.confidence == Confidence::High ? high : n.confidence == Confidence::Medium ? medium : low)++;
        std::printf("  %d measures, %d notes (%d sure, %d to check, %d doubtful), %d rests, %d tempos, %d issues\n", int(s.measures.size()),
                    int(s.notes.size()), high, medium, low, int(s.rests.size()), int(s.tempos.size()), int(s.issues.size()));
        for (const Tempo& tp : s.tempos) std::printf("    tempo %.0f from measure %d (%s)\n", tp.bpm, tp.measure + 1, qPrintable(tp.source));
        for (const Issue& is : s.issues) std::printf("    issue m%d: %s\n", is.measure + 1, qPrintable(is.text));
        if (!out.isEmpty()) {
            // Measure by measure, staff by staff: what was read, to set beside the page.
            QFile list(out + "/" + name + ".score.txt");
            if (list.open(QIODevice::WriteOnly)) {
                for (int m = 0; m < s.measures.size(); ++m) {
                    const Measure& me = s.measures[m];
                    list.write(QStringLiteral("m%1 [%2] %3/%4 key %5 len %6 expected %7 page %8 system %9\n").arg(m + 1).arg(me.number).arg(me.beats).arg(me.beatType)
                                   .arg(me.fifths).arg(me.length.toString(), me.expected.toString()).arg(me.page).arg(me.system).toUtf8());
                    for (int staff = 1; staff <= 2; ++staff) {
                        QStringList items;
                        for (const Note& n : s.notes)
                            if (n.measure == m && n.staff == staff)
                                items << QStringLiteral("%1@%2:%3%4").arg(n.name(), n.offset.toString(), n.duration.toString(),
                                                                         n.confidence == Confidence::High ? QString() : n.confidence == Confidence::Medium ? "?" : "!!");
                        for (const Rest& r : s.rests)
                            if (r.measure == m && r.staff == staff) items << QStringLiteral("rest@%1:%2").arg(r.offset.toString(), r.duration.toString());
                        list.write(QStringLiteral("   s%1: %2\n").arg(staff).arg(items.join(' ')).toUtf8());
                    }
                }
            }
            QFile mid(out + "/" + name + ".mid");
            if (mid.open(QIODevice::WriteOnly)) mid.write(midi);
        }
        // The sheet, through the same import Transcribe uses.
        const SheetConversion c = convertToSheet(s, recordId, set);
        CHECK(c.ok);
        if (c.ok) {
            const SheetEntry* sheet = SheetStore::instance().find(c.sheetId);
            const Notation::Sheet parsed = Notation::parse(sheet ? sheet->text : QString());
            std::printf("    sheet: %d notes, %d events, %d errors, %d folded, %d dropped\n", c.notes, int(parsed.events.size()), parsed.errorCount(), c.folded, c.dropped);
            CHECK(sheet && parsed.playable());
            // From the first note to the last one's start, as the score plays.
            const Performance perf = perform(s, set.repeats);
            double first = 1e9, last = 0;
            for (const PerformedNote& n : perf.notes) { first = std::min(first, perf.seconds(n.start)); last = std::max(last, perf.seconds(n.start)); }
            checkPlays(c.sheetId, last - first);
            if (sheet && !out.isEmpty()) {
                QFile f(out + "/" + name + ".sheet.txt");
                if (f.open(QIODevice::WriteOnly)) f.write(sheet->text.toUtf8());
            }
        }
    }
    Q_UNUSED(tmp);
}

// SHHH_SAMPLES_SHOTS=<folder>: the pages themselves with the samples — reading the first recording
// in Audio Reader to its review, and the PDF's review in Piano Sheet — as pictures.
static void testSamplesPages(const QString& tmp) {
    const QString shots = qEnvironmentVariable("SHHH_SAMPLES_SHOTS");
    if (shots.isEmpty()) return;
    section("Samples: the pages, with the real files");
    QDir().mkpath(shots);
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1560, 1040);
    window.show();
    wait(200);
    QStringList recordings;
    QDirIterator it(samplesDir(), {"*.mp3", "*.wav", "*.flac", "*.m4a"}, QDir::Files);
    while (it.hasNext()) recordings << it.next();
    recordings.sort();
    if (!recordings.isEmpty()) {
        window.go("audio", false);
        auto* page = window.findChild<AudioReaderPage*>();
        QString err;
        if (page) page->setEngine(Audio::Engine::Legacy);
        CHECK(page && page->startFile(recordings.first(), &err));
        QElapsedTimer t;
        t.start();
        bool shot = false;
        while (page && page->view() == AudioReaderPage::View::Progress && t.elapsed() < 120000) {
            wait(30);
            if (!shot && page->job() && page->job()->progress() > 0.3) { window.grab().save(shots + "/audio_reading.png"); shot = true; }
        }
        CHECK(page && page->view() == AudioReaderPage::View::Review);
        if (page && page->view() == AudioReaderPage::View::Review) {
            wait(600);
            page->roll()->setPixelsPerSecond(90);
            page->roll()->reveal(30);
            page->selectNextToCheck();
            wait(200);
            window.grab().save(shots + "/audio_review.png");
            page->widget()->grab().save(shots + "/audio_review_full.png");
            page->closeReview();
        }
    }
    // The PDF read by testSamplesPdf (kept in the history), in review.
    const auto& records = Transcribe::TranscriptionStore::instance().all();
    if (!records.isEmpty()) {
        window.go("transcribe", false);
        auto* page = window.findChild<TranscribePage*>();
        QString err;
        CHECK(page && page->openRecord(records.first().id, &err));
        if (page) {
            QElapsedTimer w8;
            w8.start();
            while (!page->pdfView()->rendered() && w8.elapsed() < 8000) wait(30);
            page->selectNextToCheck();
            wait(300);
            window.grab().save(shots + "/pdf_review.png");
            page->widget()->grab().save(shots + "/pdf_review_full.png");
            page->closeReview();
        }
    }
    Q_UNUSED(tmp);
}
