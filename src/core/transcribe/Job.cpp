#include "Job.h"
#include "Pdf.h"
#include "OmrBook.h"
#include "Ocr.h"
#include "Timeline.h"
#include "Validate.h"
#include "core/Midi.h"
#include "core/SheetStore.h"

#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTransform>
#include <cmath>

namespace Transcribe {

QString stageTitle(Stage s) {
    switch (s) {
    case Stage::Import: return QStringLiteral("Importing the PDF");
    case Stage::Prepare: return QStringLiteral("Preparing the pages");
    case Stage::Staves: return QStringLiteral("Detecting the staves");
    case Stage::Recognize: return QStringLiteral("Recognizing the notation");
    case Stage::Timing: return QStringLiteral("Reconstructing the timing");
    case Stage::Build: return QStringLiteral("Building the score");
    case Stage::Midi: return QStringLiteral("Generating MIDI");
    case Stage::Validate: return QStringLiteral("Validating the transcription");
    case Stage::Convert: return QStringLiteral("Converting to a shhh sheet");
    }
    return {};
}

Job::Job(QObject* parent) : QObject(parent) {
    for (auto& s : m_states) s = StageState::Pending;
}

Job::~Job() {
    m_cancel = true;
    if (m_engineRun) m_engineRun->cancel();
    if (m_thread) { m_thread->wait(); delete m_thread; }
}

qint64 Job::elapsedMs() const { return m_running ? m_elapsed + m_clock.elapsed() : m_elapsed; }

double Job::progress() const {
    // Rough weights: the recognizer takes most of the time.
    static const double weight[8] = {0.02, 0.10, 0.02, 0.76, 0.03, 0.03, 0.02, 0.02};
    double done = 0;
    for (int i = 0; i < 8; ++i) {
        if (m_states[i] == StageState::Done || m_states[i] == StageState::Skipped) done += weight[i];
        else if (m_states[i] == StageState::Running) {
            if (i == int(Stage::Prepare)) done += weight[i] * m_pageFraction;
            else if (i == int(Stage::Recognize)) done += weight[i] * m_engineFraction;
        }
    }
    return std::clamp(done, 0.0, 1.0);
}

void Job::set(Stage s, StageState st, const QString& detail) {
    m_states[int(s)] = st;
    if (!detail.isNull()) m_details[int(s)] = detail;
    if (st == StageState::Running) m_current = s;
    emit changed();
}

void Job::fail(Stage s, const QString& why) {
    m_error = why;
    set(s, m_cancel ? StageState::Skipped : StageState::Failed, why);
    m_running = false;
    m_ok = false;
    m_elapsed += m_clock.elapsed();
    m_record.modified = QDateTime::currentDateTime();
    if (m_cancel) {
        // Cancelled before anything worth keeping: no record, no files.
        cleanUp(false);
        removeFolder(m_work);
    } else {
        m_record.status = QStringLiteral("failed");
        m_record.error = why;
        TranscriptionStore::instance().put(m_record);
    }
    emit finished(false);
}

bool Job::start(const QString& pdfPath, const Settings& settings, QString* error) {
    if (m_running) { if (error) *error = QStringLiteral("A transcription is already running"); return false; }
    if (!PdfFile::looksLikePdf(pdfPath, error)) return false;
    QString why;
    if (Engine::locate(&why).isEmpty()) { if (error) *error = why; return false; }
    m_settings = settings;
    auto& store = TranscriptionStore::instance();
    m_record = Record{};
    m_record.id = store.newId();
    const QFileInfo fi(pdfPath);
    m_record.pdfPath = fi.absoluteFilePath();
    m_record.pdfName = fi.fileName();
    m_record.pdfSize = fi.size();
    m_record.title = fi.completeBaseName();
    m_record.created = m_record.modified = QDateTime::currentDateTime();
    m_record.status = QStringLiteral("running");
    m_work = store.folderOf(m_record.id);
    QDir().mkpath(m_work);
    m_score = Score{};
    m_midi.clear();
    m_engine = EngineResult{};
    m_meterRetried = m_onRetry = m_retryPdf = false;
    m_firstScore = Score{};
    m_firstEngine = EngineResult{};
    m_firstSheetPages.clear();
    m_meterOutcome.clear();
    m_preparedPdf.clear();
    m_read.clear();
    m_analyses.clear();
    for (int i = 0; i < kStages; ++i) { m_states[i] = StageState::Pending; m_details[i].clear(); }
    m_error.clear();
    m_cancel = false;
    m_running = true;
    m_ok = false;
    m_elapsed = 0;
    m_clock.start();
    runPages();
    return true;
}

bool Job::retry(QString* error) {
    if (m_running) { if (error) *error = QStringLiteral("It's still running"); return false; }
    if (m_ok) { if (error) *error = QStringLiteral("It finished already"); return false; }
    if (m_record.id.isEmpty()) { if (error) *error = QStringLiteral("Nothing to try again"); return false; }
    m_error.clear();
    m_cancel = false;
    m_running = true;
    m_clock.start();
    // From the first stage not done: what was finished stays.
    if (m_engine.ok) { interpret(); return true; }
    if (m_states[int(Stage::Staves)] == StageState::Done) { recognize(); return true; }
    for (int i = 0; i < kStages; ++i) if (m_states[i] != StageState::Done) m_states[i] = StageState::Pending;
    runPages();
    return true;
}

void Job::cancel() {
    if (!m_running) return;
    m_cancel = true;
    if (m_engineRun) m_engineRun->cancel();
}

void Job::cleanUp(bool keepEngineOutput) {
    // The page images and the cleaned-up PDF were only for reading; the book only for the boxes.
    QDir(QDir(m_work).filePath(QStringLiteral("pages"))).removeRecursively();
    QDir(QDir(m_work).filePath(QStringLiteral("pages-retry"))).removeRecursively();
    QFile::remove(QDir(m_work).filePath(QStringLiteral("retry.pdf")));
    if (!m_preparedPdf.isEmpty()) QFile::remove(m_preparedPdf);
    // What the engine read stays (a few dozen KB a page): to read it again with other settings.
    if (!keepEngineOutput) QDir(QDir(m_work).filePath(QStringLiteral("engine"))).removeRecursively();
}

// ------------------------------------------------------------- stages 1–3
void Job::runPages() {
    set(Stage::Import, StageState::Running, QStringLiteral("Opening %1").arg(m_record.pdfName));
    const QString pdfPath = m_record.pdfPath;
    const Settings settings = m_settings;
    const QString work = m_work;
    if (m_thread) { m_thread->wait(); delete m_thread; m_thread = nullptr; }
    m_thread = QThread::create([this, pdfPath, settings, work] {
        auto post = [this](std::function<void()> fn) { QMetaObject::invokeMethod(this, std::move(fn), Qt::QueuedConnection); };
        PdfFile pdf;
        QString err;
        if (!pdf.open(pdfPath, &err)) { post([this, err] { fail(Stage::Import, err); }); return; }
        const int count = pdf.pageCount();
        QList<int> pages = Settings::parsePages(settings.pages, count, &err);
        if (pages.isEmpty()) {
            post([this, err] { fail(Stage::Import, err.isEmpty() ? QStringLiteral("No pages to read") : err); });
            return;
        }
        const QString hash = sha256Of(pdfPath);
        QVector<QSizeF> sizes;
        for (int i = 0; i < count; ++i) sizes << pdf.pageSize(i);
        post([this, count, pages, hash] {
            m_record.pdfPages = count;
            m_record.pdfHash = hash;
            set(Stage::Import, StageState::Done, QStringLiteral("%1 page%2%3").arg(count).arg(count == 1 ? "" : "s")
                    .arg(pages.size() < count ? QStringLiteral(", reading %1").arg(pages.size()) : QString()));
            set(Stage::Prepare, StageState::Running, QStringLiteral("Page 1 of %1").arg(pages.size()));
        });
        // Each page drawn at the reading resolution, analyzed, and cleaned up if it needs it.
        QDir().mkpath(work + QStringLiteral("/pages"));
        QVector<PageAnalysis> analyses;
        QVector<PageNote> notes;
        QStringList images;
        bool anyPrepared = false;
        QString textProblem;   // why printed text (tempo marks) couldn't be read, if it couldn't
        auto processPages = [&](int dpi, bool second) {
            analyses.clear();
            notes.clear();
            images.clear();
            anyPrepared = false;
            for (int k = 0; k < pages.size(); ++k) {
                if (m_cancel) return false;
                const int p = pages[k];
                const QImage img = pdf.render(p, dpi, &err);
                if (img.isNull()) return false;
                const PageAnalysis a = analyzePage(img, dpi);
                PageNote note;
                note.page = p;
                note.aspect = a.width > 0 ? double(a.height) / a.width : 0;
                note.summary = a.summary();
                note.problems = a.problems();
                note.unreadable = a.unreadable();
                const bool prepare = !a.unreadable() && (settings.scans == Settings::Scans::Always
                                                         || (settings.scans == Settings::Scans::Auto && a.scanned()));
                QImage out = img;
                if (prepare) {
                    out = preparePage(img, a, &note.done);
                    if (a.skewed()) note.skew = a.skew;
                    anyPrepared = true;
                }
                // Printed tempo marks, which the music recognizer often misses: read here, as the
                // recognizer will see the page.
                if (!a.unreadable() && textProblem.isEmpty()) {
                    // Read again on the page drawn afresh at 200 dpi (a cleaned-up scan can't be: a
                    // smaller copy of it instead).
                    const QImage other = prepare ? out.scaled(int(out.width() * 0.6), int(out.height() * 0.6), Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                                 : dpi > 230 ? pdf.render(p, 200) : QImage();
                    note.tempoMarks = readTempoMarks(out, other, &textProblem);
                }
                const QString file = QStringLiteral("%1/pages/page-%2.png").arg(work).arg(p + 1, 4, 10, QLatin1Char('0'));
                out.convertToFormat(QImage::Format_Grayscale8).save(file);
                images << file;
                analyses << a;
                notes << note;
                post([this, k, second, total = int(pages.size())] {
                    // A second pass (a finer resolution) fills the second half of the bar.
                    m_pageFraction = second ? 0.5 + 0.5 * (k + 1) / total : double(k + 1) / total;
                    set(Stage::Prepare, StageState::Running, QStringLiteral("%1Page %2 of %3").arg(second ? QStringLiteral("Finer detail · ") : QString())
                                                                 .arg(std::min(k + 2, total)).arg(total));
                });
            }
            return true;
        };
        // Large pages are read at what the recognizer takes (it leaves out pages over 20 million pixels).
        QVector<QSizeF> readSizes;
        for (int p : pages) readSizes << sizes.value(p);
        const int cap = largestReadingDpi(readSizes);
        const int firstDpi = std::min(settings.detail > 0 ? settings.detail : 300, cap);
        bool ok = processPages(firstDpi, false);
        int dpi = firstDpi;
        // Auto: small (or very large) print is read again at the resolution that suits it.
        if (ok && settings.detail == 0) {
            const int better = std::min(readingDpi(analyses), cap);
            if (better != firstDpi) {
                dpi = better;
                post([this] { m_pageFraction = 0.5; });
                ok = processPages(dpi, true);
            }
        }
        if (!ok) {
            const QString why = m_cancel ? QStringLiteral("Cancelled") : err;
            post([this, why] { fail(Stage::Prepare, why); });
            return;
        }
        // The cleaned-up pages as a PDF of their own, page sizes as in the original.
        QString prepared;
        if (anyPrepared) {
            prepared = work + QStringLiteral("/prepared.pdf");
            QPdfWriter writer(prepared);
            writer.setResolution(dpi);
            writer.setPageMargins(QMarginsF(0, 0, 0, 0));
            QPainter painter;
            for (int k = 0; k < images.size(); ++k) {
                const QSizeF pt = sizes.value(pages[k]);
                writer.setPageSize(QPageSize(pt, QPageSize::Point));
                if (k == 0) { if (!painter.begin(&writer)) break; }
                else writer.newPage();
                const QImage page(images[k]);
                painter.drawImage(QRectF(0, 0, writer.width(), writer.height()), page);
            }
            painter.end();
        }
        post([this, analyses, notes, pages, prepared, dpi, textProblem] {
            m_textProblem = textProblem;
            m_analyses = analyses;
            m_record.pageNotes = notes;
            m_preparedPdf = prepared;
            m_dpi = dpi;
            int done = 0;
            for (const PageNote& n : notes) done += !n.done.isEmpty();
            set(Stage::Prepare, StageState::Done, QStringLiteral("%1 · %2 dpi")
                    .arg(done ? QStringLiteral("%1 page%2 cleaned up").arg(done).arg(done == 1 ? "" : "s") : QStringLiteral("Pages are clean"))
                    .arg(dpi));
            // Stage 3: what the staves say; pages without music are left out.
            set(Stage::Staves, StageState::Running, {});
            m_read.clear();
            int staves = 0, systems = 0;
            QStringList left;
            for (int k = 0; k < notes.size(); ++k) {
                if (notes[k].unreadable) { left << QString::number(pages[k] + 1); continue; }
                m_read << pages[k];
                staves += int(analyses[k].staves.size());
                systems += analyses[k].systems;
            }
            m_record.pages = QList<int>(m_read.begin(), m_read.end());
            if (m_read.isEmpty()) {
                fail(Stage::Staves, QStringLiteral("No music staves were found on %1. If it's sheet music, it may be too faint or too small to read — "
                                                   "try Fine detail, or a better scan.")
                                        .arg(pages.size() == 1 ? QStringLiteral("the page") : QStringLiteral("any of the pages")));
                return;
            }
            set(Stage::Staves, StageState::Done, QStringLiteral("%1 %2 in %3 system%4%5").arg(staves).arg(staves == 1 ? "staff" : "staves")
                                                     .arg(systems).arg(systems == 1 ? "" : "s")
                    .arg(left.isEmpty() ? QString() : QStringLiteral(" · page%1 %2 left out (no staves)").arg(left.size() == 1 ? "" : "s", left.join(", "))));
            recognize();
        });
    });
    m_thread->start();
}

// --------------------------------------------------------------- stage 4
void Job::recognize() {
    set(Stage::Recognize, StageState::Running, QStringLiteral("Starting the recognizer"));
    EngineOptions o;
    o.pdfDpi = m_dpi;
    QString input = m_record.pdfPath;
    if (!m_preparedPdf.isEmpty()) {
        // The cleaned-up PDF holds the pages read, in order — but only the readable ones are read.
        input = m_preparedPdf;
        for (int k = 0; k < m_record.pageNotes.size(); ++k) if (!m_record.pageNotes[k].unreadable) o.sheets << k + 1;
        if (o.sheets.size() == m_record.pageNotes.size()) o.sheets.clear();
        o.pages = int(m_record.pageNotes.size());
    } else {
        for (int p : m_read) o.sheets << p + 1;
        if (o.sheets.size() == m_record.pdfPages) o.sheets.clear();
        o.pages = m_record.pdfPages;
    }
    runEngine(input, m_work + QStringLiteral("/engine"), o, QString(), [this](const EngineResult& r) {
        m_engine = r;
        if (!r.ok) { fail(Stage::Recognize, m_cancel ? QStringLiteral("Cancelled") : r.error); return; }
        set(Stage::Recognize, StageState::Done, QStringLiteral("Read in %1 s").arg(m_engineRun->elapsedMs() / 1000));
        interpret();
    });
}

void Job::runEngine(const QString& input, const QString& output, const EngineOptions& o, const QString& what,
                    std::function<void(const EngineResult&)> done) {
    m_engineFraction = 0;
    if (m_engineRun) m_engineRun->deleteLater();
    m_engineRun = new Engine(this);
    connect(m_engineRun, &Engine::progress, this, [this, what](int page, int pages, int step, const QString& name) {
        const int steps = int(Engine::steps().size());
        m_engineFraction = (double(page - 1) + double(step + 1) / steps) / std::max(1, pages);
        static const QHash<QString, QString> words = {
            {"LOAD", "loading"}, {"BINARY", "black and white"}, {"SCALE", "measuring the staff"}, {"GRID", "staff lines, bar lines and systems"},
            {"HEADERS", "clefs, keys and time signatures"}, {"STEM_SEEDS", "stems"}, {"BEAMS", "beams"}, {"LEDGERS", "ledger lines"},
            {"HEADS", "note heads"}, {"STEMS", "stems and heads together"}, {"REDUCTION", "settling conflicts"}, {"CUE_BEAMS", "small notes"},
            {"TEXTS", "text"}, {"MEASURES", "measures"}, {"CHORDS", "chords"}, {"CURVES", "ties, slurs and hairpins"},
            {"SYMBOLS", "rests, accidentals, dots and other signs"}, {"LINKS", "linking the symbols"}, {"RHYTHMS", "rhythm"}, {"PAGE", "finishing the page"}};
        set(Stage::Recognize, StageState::Running, QStringLiteral("%1Page %2 of %3 — %4").arg(what).arg(page).arg(pages).arg(words.value(name, name.toLower())));
    });
    connect(m_engineRun, &Engine::finished, this, [done](const EngineResult& r) { done(r); });
    QString err;
    if (!m_engineRun->start(input, output, o, &err)) {
        EngineResult r;
        r.error = err;
        done(r);
    }
}

bool Job::startMeterRetry(const OmrBook& book) {
    // The pages as the recognizer read them, with every time signature it read whited out — and
    // its metronome marks, which it trips over once the meter is gone — staff lines kept.
    QDir().mkpath(m_work + QStringLiteral("/pages-retry"));
    QStringList images;
    for (int p : m_read) {
        const QString file = QStringLiteral("%1/pages/page-%2.png").arg(m_work).arg(p + 1, 4, 10, QLatin1Char('0'));
        QImage img = QImage(file).convertToFormat(QImage::Format_Grayscale8);
        if (img.isNull()) return false;
        for (const OmrPage& pg : book.pages) {
            const int pdfPage = m_record.sheetPages.value(pg.sheet - 1, pg.sheet - 1);
            if (pdfPage != p || pg.picture.isEmpty()) continue;
            const double sx = double(img.width()) / pg.picture.width(), sy = double(img.height()) / pg.picture.height();
            QVector<QRect> boxes;
            for (const OmrTimeSymbol& t : pg.times) {
                const QRectF b = t.box;
                const double grow = std::max(6.0, 0.5 * b.width());   // the engine's box can miss part of a wide number ("12")
                boxes << QRectF(b.x() - grow, b.y() - 4, b.width() + 2 * grow, b.height() + 8)
                             .toAlignedRect();
            }
            for (const QRectF& m : pg.metronomes) boxes << m.adjusted(-4, -4, 4, 4).toAlignedRect();
            for (const QRect& raw : boxes) {
                const QRect r = QRect(int(raw.x() * sx), int(raw.y() * sy), int(raw.width() * sx), int(raw.height() * sy)).intersected(img.rect().adjusted(2, 0, -2, 0));
                for (int y = r.top(); y <= r.bottom(); ++y) {
                    uchar* row = img.scanLine(y);
                    // A staff line runs on through the box: kept.
                    if (row[std::max(0, r.left() - 2)] < 140 && row[std::min(img.width() - 1, r.right() + 2)] < 140) continue;
                    for (int x = r.left(); x <= r.right(); ++x) row[x] = 255;
                }
            }
        }
        const QString out = QStringLiteral("%1/pages-retry/page-%2.png").arg(m_work).arg(p + 1, 4, 10, QLatin1Char('0'));
        if (!img.save(out)) return false;
        images << out;
    }
    if (images.isEmpty()) return false;
    const QString pdf = m_work + QStringLiteral("/retry.pdf");
    {
        QPdfWriter writer(pdf);
        writer.setResolution(m_dpi);
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));
        QPainter painter;
        for (int k = 0; k < images.size(); ++k) {
            const QImage page(images[k]);
            writer.setPageSize(QPageSize(QSizeF(page.width() * 72.0 / m_dpi, page.height() * 72.0 / m_dpi), QPageSize::Point));
            if (k == 0) { if (!painter.begin(&writer)) return false; }
            else writer.newPage();
            painter.drawImage(QRectF(0, 0, writer.width(), writer.height()), page);
        }
        painter.end();
    }
    set(Stage::Timing, StageState::Pending, {});
    EngineOptions o;
    o.pdfDpi = m_dpi;
    o.pages = int(images.size());
    const QString what = QStringLiteral("The time signature read (%1) doesn't fit the measures: reading again without it · ").arg(m_record.meterRead);
    set(Stage::Recognize, StageState::Running, what + QStringLiteral("starting"));
    QDir(m_work + QStringLiteral("/engine-retry")).removeRecursively();
    runEngine(pdf, m_work + QStringLiteral("/engine-retry"), o, what, [this](const EngineResult& r) {
        if (m_cancel) { fail(Stage::Recognize, QStringLiteral("Cancelled")); return; }
        if (!r.ok) {
            // The first reading stands.
            m_engine = m_firstEngine;
            m_meterOutcome = QStringLiteral("time signature read as %1 doesn't fit most measures (reading again without it didn't work)").arg(m_record.meterRead);
            m_record.meterRead.clear();
            set(Stage::Recognize, StageState::Done, QStringLiteral("Read once; reading again didn't work"));
            interpret();
            return;
        }
        m_engine = r;
        m_onRetry = true;
        m_retryPdf = true;
        set(Stage::Recognize, StageState::Done, QStringLiteral("Read twice: the second time without the time signature it misread (%1)").arg(m_record.meterRead));
        interpret();
    });
    return true;
}

// ------------------------------------------------------------- stages 5–8
void Job::interpret() {
    if (m_cancel) { fail(Stage::Timing, QStringLiteral("Cancelled")); return; }
    set(Stage::Timing, StageState::Running, {});
    QString err;
    // The engine's pages (sheets) → the PDF's pages.
    m_record.sheetPages.clear();
    if (m_retryPdf) {
        for (int p : m_read) m_record.sheetPages << p;          // the second reading: the pages read, in order
    } else if (!m_preparedPdf.isEmpty()) {
        for (const PageNote& n : m_record.pageNotes) m_record.sheetPages << n.page;
    } else {
        for (int i = 0; i < m_record.pdfPages; ++i) m_record.sheetPages << i;
    }
    Score s;
    int placed = 0;
    if (m_onRetry) m_record.meter.clear();
    if (!buildScore(m_engine.musicXml, m_engine.book, m_record, m_settings, &s, &placed, &err)) {
        if (!m_onRetry) { fail(Stage::Timing, err); return; }
        s = Score{};   // the second reading gave nothing usable: the first stands (below)
    }
    if (!m_meterRetried) {
        // A misread time signature makes the recognizer fit every measure to it and leave out what
        // doesn't fit. Then the pages are read again without it, and the better reading is kept.
        OmrBook book;
        QString read;
        if (readOmrBook(m_engine.book, &book, nullptr) && meterMisread(s, book, &read)) {
            m_meterRetried = true;
            m_record.meterRead = read;
            m_firstScore = s;
            m_firstEngine = m_engine;
            m_firstSheetPages = m_record.sheetPages;
            m_firstPlaced = placed;
            QHash<int, int> types;
            for (const Measure& m : s.measures) types[m.beatType]++;
            int best = 0;
            for (auto it = types.begin(); it != types.end(); ++it) if (it.value() > best) { best = it.value(); m_beatTypeHint = it.key(); }
            if (startMeterRetry(book)) return;
            m_record.meterRead.clear();
        }
    } else if (m_onRetry) {
        m_onRetry = false;
        // What the measures hold now nothing cuts them to a meter: the meter, if one is common enough.
        int beats = 0, beatType = 0;
        bool better = false;
        Score again;
        int placedAgain = 0;
        if (!s.notes.isEmpty() && inferMeter(s, m_beatTypeHint, &beats, &beatType)) {
            m_record.meter = QStringLiteral("%1/%2").arg(beats).arg(beatType);
            if (buildScore(m_engine.musicXml, m_engine.book, m_record, m_settings, &again, &placedAgain, &err)) {
                const int fitFirst = fittingMeasures(m_firstScore), fitAgain = fittingMeasures(again);
                better = fitAgain > fitFirst && again.notes.size() >= qsizetype(m_firstScore.notes.size() * 0.95);
            }
        }
        if (better) {
            m_meterOutcome = QStringLiteral("the time signature was read as %1, but the measures hold %2: read again without it, %3 more notes")
                                 .arg(m_record.meterRead, m_record.meter).arg(again.notes.size() - m_firstScore.notes.size());
            s = again;
            placed = placedAgain;
            // What the second reading read is what's kept (to read it again later).
            const QString engine = m_work + QStringLiteral("/engine"), retry = m_work + QStringLiteral("/engine-retry");
            QDir(engine).removeRecursively();
            if (QDir().rename(retry, engine)) {
                for (QString& x : m_engine.musicXml) x.replace(retry, engine);
                m_engine.book.replace(retry, engine);
                m_engine.log.replace(retry, engine);
            }
        } else {
            m_meterOutcome = QStringLiteral("time signature read as %1 doesn't fit most measures; reading again without it was no better").arg(m_record.meterRead);
            m_record.meter.clear();
            m_record.meterRead.clear();
            s = m_firstScore;
            placed = m_firstPlaced;
            m_engine = m_firstEngine;
            m_record.sheetPages = m_firstSheetPages;
            m_retryPdf = false;
            QDir(m_work + QStringLiteral("/engine-retry")).removeRecursively();
        }
    }
    int tempoMarks = 0;
    for (const Tempo& t : s.tempos) tempoMarks += t.source != QLatin1String("setting");
    set(Stage::Timing, StageState::Done, QStringLiteral("%1 measures · %2 notes · %3").arg(s.measures.size()).arg(s.notes.size())
            .arg(tempoMarks ? QStringLiteral("%1 tempo mark%2").arg(tempoMarks).arg(tempoMarks == 1 ? "" : "s")
                            : m_textProblem.isEmpty() ? QStringLiteral("tempo %1 (none on the page)").arg(m_settings.defaultBpm)
                                                      : QStringLiteral("tempo %1 (tempo marks couldn't be read: %2)").arg(m_settings.defaultBpm).arg(m_textProblem))
            + (m_meterOutcome.isEmpty() ? QString() : QStringLiteral(" · ") + m_meterOutcome));

    set(Stage::Build, StageState::Running, {});
    s.pages = int(m_read.size());
    const ValidationSummary vs = validate(&s, m_settings.validateOptions());
    int right = 0, left = 0;
    for (const Note& n : s.notes) { right += n.hand == Hand::Right; left += n.hand == Hand::Left; }
    set(Stage::Build, StageState::Done, QStringLiteral("Right hand %1 · left hand %2 · %3 placed on the page").arg(right).arg(left).arg(placed));

    set(Stage::Midi, StageState::Running, {});
    const Performance perf = perform(s, m_settings.repeats);
    int ppq = 0;
    m_midi = toMidi(s, perf, m_settings.midiOptions(s.title), &ppq);
    auto& store = TranscriptionStore::instance();
    if (!store.saveMidi(m_record.id, m_midi)) { fail(Stage::Midi, QStringLiteral("The MIDI file couldn't be saved")); return; }
    set(Stage::Midi, StageState::Done, QStringLiteral("%1 notes · %2 · %3 ticks a quarter")
            .arg(perf.notes.size()).arg(QStringLiteral("%1:%2").arg(int(perf.totalSeconds()) / 60).arg(int(perf.totalSeconds()) % 60, 2, 10, QLatin1Char('0'))).arg(ppq));

    set(Stage::Validate, StageState::Running, {});
    // The MIDI must read back as written: the same notes, the same length.
    Midi::File back;
    if (!Midi::parse(m_midi, &back, &err)) { fail(Stage::Validate, QStringLiteral("The MIDI written couldn't be read back: %1").arg(err)); return; }
    if (back.notes.isEmpty()) { fail(Stage::Validate, QStringLiteral("The MIDI has no notes")); return; }
    if (std::abs(back.seconds() - perf.totalSeconds()) > 0.05 + perf.totalSeconds() * 0.002)
        s.issues << Issue{-1, 0, Confidence::Medium, QStringLiteral("The MIDI lasts %1 s, the score %2 s").arg(back.seconds(), 0, 'f', 2).arg(perf.totalSeconds(), 0, 'f', 2)};
    m_score = s;
    m_record.title = s.title;
    m_record.engine = s.engine;
    m_record.notes = int(s.notes.size());
    m_record.high = vs.high;
    m_record.medium = vs.medium;
    m_record.low = vs.low;
    m_record.status = QStringLiteral("recognized");
    m_record.error.clear();
    m_record.modified = QDateTime::currentDateTime();
    // Also a .mid named after the piece, where Settings › Output says.
    if (m_settings.saveMidi) {
        const QString folder = m_settings.midiFolderOrDefault();
        QDir().mkpath(folder);
        QString base = nameFor(s, m_record, m_settings);
        base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
        QString path = QDir(folder).filePath(base + QStringLiteral(".mid"));
        for (int n = 2; QFileInfo::exists(path); ++n) path = QDir(folder).filePath(QStringLiteral("%1 (%2).mid").arg(base).arg(n));
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) { f.write(m_midi); if (f.commit()) m_record.midiExport = path; }
    }
    store.saveScore(m_record.id, s);
    store.put(m_record);
    set(Stage::Validate, StageState::Done, QStringLiteral("%1 sure · %2 to check · %3 doubtful%4").arg(vs.high).arg(vs.medium).arg(vs.low)
            .arg(s.issues.isEmpty() ? QString() : QStringLiteral(" · %1 note%2 about measures").arg(s.issues.size()).arg(s.issues.size() == 1 ? "" : "s")));
    cleanUp(true);
    m_running = false;
    m_ok = true;
    m_elapsed += m_clock.elapsed();
    emit finished(true);
}

bool buildScore(const QStringList& musicXml, const QString& bookPath, const Record& record, const Settings& settings,
                Score* out, int* placed, QString* error) {
    Score s;
    QString err;
    if (!readMusicXmlFiles(musicXml, settings.readOptions(), &s, &err)) { if (error) *error = err; return false; }
    if (s.notes.isEmpty()) {
        if (error) *error = QStringLiteral("The recognizer found staves but no notes it could read. The print may be too small or unclear — "
                                           "try Fine detail.");
        return false;
    }
    // Read again without a time signature the recognizer misread: the meter its measures hold.
    if (!record.meter.isEmpty()) {
        const QStringList bt = record.meter.split(QLatin1Char('/'));
        if (bt.size() == 2 && bt[0].toInt() > 0 && bt[1].toInt() > 0) applyMeter(&s, bt[0].toInt(), bt[1].toInt());
    }
    // Where each note is printed and how sure the engine was: from its book, when it can be read.
    OmrBook book;
    int onPage = 0;
    if (!bookPath.isEmpty() && readOmrBook(bookPath, &book, &err)) {
        onPage = applyGeometry(&s, book, QVector<int>(record.sheetPages.begin(), record.sheetPages.end()));
        if (!book.version.isEmpty()) s.engine = QStringLiteral("Audiveris %1").arg(book.version);
        // Printed tempo marks, onto the measures below them (both as the recognizer saw the page).
        if (settings.useScoreTempo) {
            QHash<int, QVector<TempoMark>> marks;
            for (const PageNote& n : record.pageNotes) if (!n.tempoMarks.isEmpty()) marks.insert(n.page, n.tempoMarks);
            applyTempoMarks(&s, marks);
        }
        // Straightened pages: boxes back onto the page as it is in the PDF.
        for (const PageNote& n : record.pageNotes) {
            if (std::abs(n.skew) < 1e-6) continue;
            // The cleaned-up page was turned by -skew around its center: turn the boxes back by +skew.
            const double aspect = n.aspect > 0 ? n.aspect : 1.414;
            QTransform t;
            t.translate(0.5, 0.5 * aspect).rotate(n.skew).translate(-0.5, -0.5 * aspect);
            auto turnBack = [&](int page, QRectF& box) {
                if (page != n.page || box.isNull()) return;
                const QPointF c = t.map(QPointF(box.center().x(), box.center().y() * aspect));
                box.moveCenter(QPointF(c.x(), c.y() / aspect));
            };
            for (Note& note : s.notes) turnBack(note.page, note.box);
            for (Measure& m : s.measures) for (LooseHead& h : m.loose) turnBack(h.page, h.box);
        }
    }
    if (s.engine.isEmpty()) s.engine = QStringLiteral("Audiveris");
    if (s.title.isEmpty()) s.title = record.title;
    dropPhantomMeasures(&s);
    s.pages = int(record.pages.size());
    validate(&s, settings.validateOptions());
    if (placed) *placed = onPage;
    *out = s;
    return true;
}

bool meterMisread(const Score& s, const OmrBook& book, QString* read) {
    // Only when the recognizer read a time signature at all (it's what's whited out to read again).
    bool anyTime = false;
    for (const OmrPage& p : book.pages) anyTime |= !p.times.isEmpty();
    if (!anyTime) return false;
    int total = 0, off = 0;
    QHash<QString, int> meters;
    for (int m = 0; m < s.measures.size(); ++m) {
        const Measure& meas = s.measures[m];
        bool notes = false;
        for (const Note& n : s.notes) if (n.measure == m) { notes = true; break; }
        if (!notes || meas.implicit) continue;
        ++total;
        off += meas.length != meas.expected;
        meters[QStringLiteral("%1/%2").arg(meas.beats).arg(meas.beatType)]++;
    }
    if (total < 4 || off < 0.6 * total) return false;
    int best = 0;
    for (auto it = meters.begin(); it != meters.end(); ++it)
        if (it.value() > best) { best = it.value(); if (read) *read = it.key(); }
    return true;
}

bool inferMeter(const Score& s, int beatTypeHint, int* beats, int* beatType) {
    QHash<QString, int> counts;
    QHash<QString, Frac> lengths;
    int total = 0;
    for (int m = 0; m < s.measures.size(); ++m) {
        const Measure& meas = s.measures[m];
        bool notes = false;
        for (const Note& n : s.notes) if (n.measure == m) { notes = true; break; }
        if (!notes || meas.implicit || meas.length.num <= 0) continue;
        ++total;
        counts[meas.length.toString()]++;
        lengths.insert(meas.length.toString(), meas.length);
    }
    QString mode;
    int best = 0;
    for (auto it = counts.begin(); it != counts.end(); ++it) if (it.value() > best) { best = it.value(); mode = it.key(); }
    if (best < 3 || best < 0.4 * total) return false;
    const Frac len = lengths.value(mode);
    for (int bt : {beatTypeHint, 8, 4, 2, 16}) {
        if (bt <= 0) continue;
        const Frac n = len * Frac(bt, 4);
        if (n.den == 1 && n.num >= 1 && n.num <= 32) {
            *beats = int(n.num);
            *beatType = bt;
            return true;
        }
    }
    return false;
}

void applyMeter(Score* s, int beats, int beatType) {
    const Frac expected(qint64(beats) * 4, std::max(1, beatType));
    for (int m = 0; m < s->measures.size(); ++m) {
        Measure& meas = s->measures[m];
        bool notes = false;
        for (const Note& n : s->notes) if (n.measure == m) { notes = true; break; }
        meas.beats = beats;
        meas.beatType = beatType;
        meas.expected = expected;
        // A measure of rests only is a bar's rest on each staff: as long as the meter says, whatever
        // length the recognizer gave it without one.
        if (!notes) {
            meas.length = expected;
            QSet<int> staves;
            QVector<Rest> others;
            for (const Rest& r : s->rests) {
                if (r.measure != m) { others << r; continue; }
                if (staves.contains(r.staff)) continue;
                staves.insert(r.staff);
                Rest bar = r;
                bar.offset = Frac();
                bar.duration = expected;
                others << bar;
            }
            s->rests = others;
        }
    }
}

int dropPhantomMeasures(Score* s) {
    // How wide the page's measures are, to tell a sliver from a measure nothing was read in.
    QHash<int, QVector<double>> widths;
    for (const Measure& m : s->measures) if (!m.box.isNull() && m.box.width() > 0) widths[m.page] << m.box.width();
    QHash<int, double> typical;
    for (auto it = widths.begin(); it != widths.end(); ++it) {
        QVector<double> w = it.value();
        std::sort(w.begin(), w.end());
        typical.insert(it.key(), w[w.size() / 2]);
    }
    QVector<int> newIndex(s->measures.size(), -1);
    QVector<Measure> kept;
    int removed = 0;
    for (int m = 0; m < s->measures.size(); ++m) {
        const Measure& meas = s->measures[m];
        bool any = false;
        for (const Note& n : s->notes) if (n.measure == m) { any = true; break; }
        for (const Rest& r : s->rests) if (!any && r.measure == m) any = true;
        const double w = typical.value(meas.page, 0);
        const bool sliver = !meas.box.isNull() && w > 0 && meas.box.width() < 0.15 * w;
        if (!any && sliver && !meas.repeatStart && !meas.repeatEnd && meas.endings.isEmpty() && s->measures.size() - removed > 1) {
            ++removed;
            continue;
        }
        Measure copy = meas;
        bool numeric = false;
        const int number = copy.number.toInt(&numeric);
        if (numeric && removed) copy.number = QString::number(number - removed);
        newIndex[m] = int(kept.size());
        kept << copy;
    }
    if (!removed) return 0;
    auto remap = [&](int m) {
        for (int k = m; k < newIndex.size(); ++k) if (newIndex.value(k) >= 0) return newIndex[k];
        return int(kept.size()) - 1;
    };
    for (Note& n : s->notes) n.measure = remap(n.measure);
    for (Rest& r : s->rests) r.measure = remap(r.measure);
    for (Tempo& t : s->tempos) { if (newIndex.value(t.measure) < 0) t.offset = Frac(); t.measure = remap(t.measure); }
    for (Marking& mk : s->markings) mk.measure = remap(mk.measure);
    s->measures = kept;
    return removed;
}

int fittingMeasures(const Score& s) {
    int fit = 0;
    for (int m = 0; m < s.measures.size(); ++m) {
        const Measure& meas = s.measures[m];
        bool notes = false;
        for (const Note& n : s.notes) if (n.measure == m) { notes = true; break; }
        if (notes && !meas.implicit && meas.length == meas.expected) ++fit;
    }
    return fit;
}

bool canReinterpret(const QString& recordId) {
    const QDir engine(TranscriptionStore::instance().folderOf(recordId) + QStringLiteral("/engine"));
    return !engine.entryList({QStringLiteral("*.xml"), QStringLiteral("*.mxl")}, QDir::Files).isEmpty();
}

bool reinterpret(const QString& recordId, const Settings& settings, Score* out, QString* error) {
    const Record* r = TranscriptionStore::instance().find(recordId);
    if (!r) { if (error) *error = QStringLiteral("This transcription is no longer in the history"); return false; }
    return readAgain(*r, TranscriptionStore::instance().folderOf(recordId), settings, out, error);
}

bool readAgain(const Record& record, const QString& folder, const Settings& settings, Score* out, QString* error) {
    const QDir engine(folder + QStringLiteral("/engine"));
    QStringList xml = engine.entryList({QStringLiteral("*.xml"), QStringLiteral("*.mxl")}, QDir::Files);
    if (xml.isEmpty()) { if (error) *error = QStringLiteral("What the recognizer read isn't kept with this transcription (it came from transcription data)"); return false; }
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(xml.begin(), xml.end(), [&](const QString& a, const QString& b) {
        const bool ma = a.contains(QLatin1String(".mvt")), mb = b.contains(QLatin1String(".mvt"));
        if (ma != mb) return !ma;
        return collator.compare(a, b) < 0;
    });
    QStringList paths;
    for (const QString& f : xml) paths << engine.filePath(f);
    const QStringList books = engine.entryList({QStringLiteral("*.omr")}, QDir::Files);
    return buildScore(paths, books.isEmpty() ? QString() : engine.filePath(books.first()), record, settings, out, nullptr, error);
}

// ---------------------------------------------------------------- stage 9
QByteArray midiFor(const Score& score, const Settings& settings) {
    return toMidi(score, perform(score, settings.repeats), settings.midiOptions(score.title));
}

QString nameFor(const Score& score, const Record& record, const Settings& settings) {
    const QString title = score.title.simplified();
    if (settings.nameFromTitle && !title.isEmpty()) return title.left(80);
    const QString base = QFileInfo(record.pdfName).completeBaseName().simplified();
    return base.isEmpty() ? QStringLiteral("Transcription") : base.left(80);
}

SheetConversion convertToSheet(const Score& score, const QString& recordId, const Settings& settings, bool replaceExisting) {
    auto& store = TranscriptionStore::instance();
    const Record* rec = store.find(recordId);
    Record r = rec ? *rec : Record{};
    if (score.notes.isEmpty()) { SheetConversion out; out.error = QStringLiteral("There are no notes to convert"); return out; }
    // Through shhh's own MIDI import: the same conversion as opening a .mid file.
    const SheetConversion out = sheetFromMidi(midiFor(score, settings), r.pdfName.isEmpty() ? QStringLiteral("transcription.mid") : r.pdfName,
                                              nameFor(score, r, settings), settings.foldOutOfRange, settings.transpose,
                                              replaceExisting ? r.sheetId : QString(), settings.brackets);
    if (out.ok && rec) {
        r.sheetId = out.sheetId;
        r.status = QStringLiteral("converted");
        r.modified = QDateTime::currentDateTime();
        store.put(r);
    }
    return out;
}

SheetConversion sheetFromMidi(const QByteArray& midi, const QString& sourceName, const QString& name, bool foldOutOfRange,
                              int transpose, const QString& replaceSheetId, const Midi::Brackets& brackets) {
    SheetConversion out;
    Midi::File file;
    QString err;
    if (!Midi::parse(midi, &file, &err)) { out.error = QStringLiteral("The MIDI couldn't be read: %1").arg(err); return out; }
    Midi::Options o;
    o.foldOutOfRange = foldOutOfRange;
    o.transpose = transpose;
    o.brackets = brackets;
    const Midi::Conversion c = Midi::convert(file, o, sourceName);
    if (c.text.trimmed().isEmpty()) { out.error = QStringLiteral("None of the notes fit the 61-key range"); return out; }
    auto& sheets = SheetStore::instance();
    QString id;
    const SheetEntry* existing = !replaceSheetId.isEmpty() ? sheets.find(replaceSheetId) : nullptr;
    if (existing) {
        // The sheet made from it before: its notes replaced (its name, settings and versions kept).
        if (sheets.editor(existing->id)) {
            out.error = QStringLiteral("“%1” is open for editing. Close it there first, or make a new sheet").arg(existing->name);
            return out;
        }
        id = existing->id;
        out.name = existing->name;
        sheets.saveVersion(id, QStringLiteral("Before the transcription was converted again"));
        if (!sheets.update(id, out.name, c.text, &err)) { out.error = err; return out; }
        out.replaced = true;
    } else {
        out.name = sheets.uniqueName(name);
        id = sheets.create(out.name, c.text, &err);
        if (id.isEmpty()) { out.error = err; return out; }
        sheets.markImported(id);
    }
    sheets.setTiming(id, c.timing);
    out.ok = true;
    out.sheetId = id;
    out.notes = c.notes;
    out.folded = c.folded;
    out.dropped = c.dropped;
    return out;
}

} // namespace Transcribe
