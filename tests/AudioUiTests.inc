// Audio Reader: the page. Included by tests.cpp (after AudioTests.inc and TranscribeTests.inc).
#include "ui/audio/AudioReaderPage.h"
#include "ui/audio/AudioRoll.h"

namespace {
void dragFromTo(QWidget* w, const QPointF& from, const QPointF& to, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QMouseEvent press(QEvent::MouseButtonPress, from, w->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, mods);
    QApplication::sendEvent(w, &press);
    for (int i = 1; i <= 6; ++i) {
        const QPointF at = from + (to - from) * (i / 6.0);
        QMouseEvent move(QEvent::MouseMove, at, w->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(w, &move);
    }
    QMouseEvent release(QEvent::MouseButtonRelease, to, w->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, mods);
    QApplication::sendEvent(w, &release);
}
void doubleClickAt(QWidget* w, const QPointF& at) {
    clickAt(w, at);
    QMouseEvent dbl(QEvent::MouseButtonDblClick, at, w->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(w, &dbl);
    QMouseEvent release(QEvent::MouseButtonRelease, at, w->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(w, &release);
}
} // namespace

static void testAudioUi(const QString& tmp) {
    using namespace Audio;
    section("Audio Reader: the page â€” start, reading, the workspace, corrections, listening, the sheet");
    if (!NoteModel::available()) { CHECK(false); return; }
    // SHHH_AUDIO_SHOTS=<folder>: pictures of the page (for checking it by eye).
    const QString shots = qEnvironmentVariable("SHHH_AUDIO_SHOTS");
    auto shoot = [&shots](QWidget* w, const QString& name) {
        if (shots.isEmpty() || !w) return;
        QDir().mkpath(shots);
        wait(150);
        w->grab().save(shots + "/" + name + ".png");
    };
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1560, 1040);
    window.show();
    wait(150);
    // In the sidebar under Transcribe, after the PDF Transcriber; in the palette; no shortcut moved.
    CHECK(window.sidebar()->item("audio") && window.sidebar()->item("audio")->text() == "Audio Reader");
    const QStringList order = MainWindow::pageOrder();
    CHECK(order.indexOf("audio") == order.indexOf("transcribe") + 1 && order.indexOf("video") == order.indexOf("audio") + 1
          && order.indexOf("history") == order.indexOf("video") + 1);
    // The groups in order: Play, Library, Transcribe, Insights.
    CHECK(order.indexOf("humanizer") < order.indexOf("library") && order.indexOf("collections") < order.indexOf("midi")
          && order.indexOf("audio") < order.indexOf("history"));
    CHECK(MainWindow::digitForPage("audio") == -1 && MainWindow::digitForPage("settings") == 9 && MainWindow::pageForDigit(4) == "library");
    CHECK(window.palette()->runId("page:audio") && window.current() == "audio");
    auto* page = window.findChild<AudioReaderPage*>();
    CHECK(page && page->view() == AudioReaderPage::View::Start && page->title() == "Audio Reader");
    if (!page) return;
    page->setEngine(Engine::Legacy);   // (the Shhh Audio Engine: ReaderTests.inc)
    CHECK(page->findChild<Button*>("audioChoose") && page->findChild<Button*>("audioChoose")->isEnabled());
    CHECK(page->findChild<::Panel*>("audioFinding") && page->findChild<::Panel*>("audioBeat") && page->findChild<::Panel*>("audioOutput"));
    CHECK(page->findChildren<ControlRow*>().size() >= 12);
    // A setting changed is kept.
    if (auto* detection = page->findChild<Slider*>("audioDetection")) {
        detection->setValue(70);
        emit detection->committed(70);
        CHECK(Settings::load().detection == 70 && page->settings().detection == 70);
        detection->setValue(50);
        emit detection->committed(50);
        CHECK(Settings::load().detection == 50);
    }
    page->settings().saveMidi = false;

    // ---- A recording: a melody, a chord, a low note, at 120 BPM with the bass on each bar.
    const int rate = 44100;
    std::vector<float> song(size_t(rate * 12.5), 0.f);
    const int melody[] = {60, 62, 64, 65, 67, 65, 64, 62, 60, 64, 67, 72};
    for (int i = 0; i < 12; ++i) addTone(song, rate, 0.5 + i * 0.5, 0.42, melody[i]);
    for (int bar = 0; bar < 3; ++bar) addTone(song, rate, 0.5 + bar * 2.0, 1.8, bar == 1 ? 43 : 36, 1.1);
    for (int m : {60, 64, 67}) addTone(song, rate, 6.5, 1.6, m, 0.9);
    addTone(song, rate, 8.5, 1.5, 48, 1.0);
    for (int i = 0; i < 6; ++i) addTone(song, rate, 9.0 + i * 0.5, 0.4, 72 - i * 2, 0.8);
    const QString wav = tmp + "/audio/piece.wav";
    CHECK(writeWav(wav, song, rate, 2));
    QString err;
    CHECK(page->startFile(wav, &err));
    CHECK(page->view() == AudioReaderPage::View::Progress);
    QElapsedTimer clock;
    clock.start();
    bool shotProgress = false;
    while (page->view() == AudioReaderPage::View::Progress && clock.elapsed() < 120000) {
        wait(20);
        if (!shotProgress && page->job() && page->job()->state(Step::Listen) == Transcribe::StageState::Running) {
            shoot(&window, "audio_progress");
            shotProgress = true;
        }
    }
    CHECK(page->view() == AudioReaderPage::View::Review);
    if (page->view() != AudioReaderPage::View::Review) { std::printf("  FAILINFO %s\n", page->job() ? qPrintable(page->job()->error()) : "no job"); return; }
    const QString recordId = page->recordId();
    CHECK(!recordId.isEmpty() && Store::instance().find(recordId));
    CHECK(page->transcription().notes.size() >= 18);
    auto* roll = page->roll();
    CHECK(roll && roll->isVisible() && roll->width() > 600 && roll->height() >= 470);
    auto* title = page->findChild<QLabel*>("audioTitle");
    CHECK(title && title->text() == "piece");
    // The beat: 120 BPM.
    CHECK(std::abs(page->transcription().beats.bpm - 120) < 3);
    // The sheet it makes, shown as Transcribe will make it.
    wait(450);
    auto* sheetText = page->findChild<SheetEditor*>("audioSheetText");
    CHECK(sheetText && !sheetText->toPlainText().isEmpty() && sheetText->toPlainText() == page->sheetText());
    // The settings are here too (the same ones), with what applies when.
    CHECK(page->findChild<QWidget*>("audioSettings")->isVisible() && page->findChild<QLabel*>("audioSettingsHint")->isVisible());

    // ---- Selecting and correcting.
    const Transcription& t = page->transcription();
    const int before = int(t.notes.size());
    Note first = t.notes.first();
    roll->reveal(first.start);
    wait(30);
    clickAt(roll, roll->noteRect(first.id).center());
    CHECK(roll->selection() == QList<int>{first.id});
    auto* noteTitle = page->findChild<QLabel*>("audioNoteTitle");
    CHECK(noteTitle && noteTitle->isVisible() && noteTitle->text() == first.name());
    // â†‘: a semitone up (checked by you); Undo brings it back.
    pressKey(roll, Qt::Key_Up);
    CHECK(t.find(first.id) && t.find(first.id)->midi == first.midi + 1 && t.find(first.id)->edited);
    CHECK(page->canUndo());
    page->undo();
    CHECK(t.find(first.id)->midi == first.midi && !t.find(first.id)->edited);
    page->redo();
    CHECK(t.find(first.id)->midi == first.midi + 1);
    page->undo();
    // Dragged a key higher and later.
    {
        const QRectF r = roll->noteRect(first.id);
        const QPointF to = r.center() + QPointF(roll->pixelsPerSecond() * 0.25, -roll->pointFor(0, 60).y() + roll->pointFor(0, 62).y());
        dragFromTo(roll, r.center(), to, Qt::AltModifier);
        const Note* n = t.find(first.id);
        CHECK(n && n->midi == first.midi + 2 && std::abs(n->start - (first.start + 0.25)) < 0.02 && std::abs(n->length() - first.length()) < 1e-6);
        page->undo();
        CHECK(t.find(first.id)->midi == first.midi && std::abs(t.find(first.id)->start - first.start) < 1e-9);
    }
    // Its end dragged later.
    {
        const QRectF r = roll->noteRect(first.id);
        if (r.width() >= 16) {
            const QPointF edge(r.right() - 2, r.center().y());
            dragFromTo(roll, edge, edge + QPointF(roll->pixelsPerSecond() * 0.3, 0), Qt::AltModifier);
            CHECK(t.find(first.id)->end > first.end + 0.2);
            page->undo();
        }
    }
    // Delete, then undo.
    clickAt(roll, roll->noteRect(first.id).center());
    pressKey(roll, Qt::Key_Delete);
    CHECK(!t.find(first.id) && t.notes.size() == before - 1);
    page->undo();
    CHECK(t.find(first.id) && t.notes.size() == before);
    // Added with a double-click on an empty spot (on the grid).
    {
        const double at = 3.1;
        roll->reveal(at);
        wait(20);
        const QPointF spot = roll->pointFor(at, 70);
        CHECK(roll->rollRect().contains(spot.toPoint()));
        doubleClickAt(roll, spot);
        int added = 0;
        for (const Note& n : t.notes) if (n.added && n.midi == 70) added = n.id;
        CHECK(added && roll->selection() == QList<int>{added});
        if (const Note* n = t.find(added)) CHECK(std::abs(n->start - t.beats.snap(at, roll->grid())) < 0.011);
        page->undo();
        CHECK(!t.find(added));
    }
    // The chord: three notes at 6.5 s, made to start together after one was moved.
    {
        QList<int> chord;
        for (const Note& n : t.notes) if (std::abs(n.start - 6.5) < 0.06 && (n.midi == 60 || n.midi == 64 || n.midi == 67)) chord << n.id;
        CHECK(chord.size() == 3);
        if (chord.size() == 3) {
            page->edit("Move note", [&](Transcription* tt) { tt->find(chord[1])->start += 0.04; tt->find(chord[1])->end += 0.04; tt->sort(); return true; });
            page->select(chord);
            CHECK(roll->selection().size() == 3 && page->findChild<QLabel*>("audioManyTitle")->text() == "3 notes selected");
            auto* chordButton = page->findChild<IconButton*>("audioChord");
            CHECK(chordButton && chordButton->isEnabled());
            chordButton->click();
            const double s0 = t.find(chord[0])->start;
            CHECK(std::abs(t.find(chord[1])->start - s0) < 1e-9 && std::abs(t.find(chord[2])->start - s0) < 1e-9);
            page->undo();
            page->undo();
        }
    }
    // Merge: two notes of one pitch become one; split: one becomes two at the playhead.
    {
        int a = 0, b = 0;
        for (const Note& n : t.notes) {
            if (n.midi == 64 && std::abs(n.start - 1.5) < 0.06) a = n.id;
            if (n.midi == 64 && std::abs(n.start - 3.5) < 0.06) b = n.id;
        }
        CHECK(a && b);
        if (a && b) {
            page->select({a, b});
            auto* merge = page->findChild<IconButton*>("audioMerge");
            CHECK(merge && merge->isEnabled());
            merge->click();
            CHECK(t.find(a) && !t.find(b) && t.find(a)->end > 3.6);
            page->undo();
            CHECK(t.find(a) && t.find(b));
            page->select({a});
            const Note n = *t.find(a);
            page->seek((n.start + n.end) / 2);
            auto* split = page->findChild<IconButton*>("audioSplit");
            CHECK(split && split->isEnabled());
            split->click();
            CHECK(t.notes.size() == before + 1 && std::abs(t.find(a)->end - (n.start + n.end) / 2) < 1e-6);
            page->undo();
            CHECK(t.notes.size() == before);
        }
    }
    // Snap to grid.
    {
        page->edit("Move note", [&](Transcription* tt) { tt->find(first.id)->start += 0.033; tt->find(first.id)->end += 0.033; return true; });
        page->select({first.id});
        auto* snap = page->findChild<IconButton*>("audioSnap");
        CHECK(snap && snap->isEnabled());
        snap->click();
        const double s = t.find(first.id)->start;
        CHECK(std::abs(s - t.beats.snap(s, roll->grid())) < 1e-9);
        page->undo();
        page->undo();
    }
    // A box around notes selects them.
    {
        roll->fit();
        wait(20);
        const QPointF a = roll->pointFor(0.3, 74), b = roll->pointFor(2.9, 58);
        dragFromTo(roll, a, b);
        int inside = 0;
        for (const Note& n : t.notes) inside += n.start < 2.9 && n.end > 0.3 && n.midi <= 74 && n.midi >= 58;
        CHECK(roll->selection().size() >= 4 && roll->selection().size() <= inside);
        pressKey(roll, Qt::Key_Escape);
        CHECK(roll->selection().isEmpty());
    }
    // Next to check, Looks right.
    {
        int unsureBefore = 0;
        for (const Note& n : t.notes) unsureBefore += !n.edited && !n.added && n.confidence != Confidence::High;
        if (unsureBefore) {
            page->selectNextToCheck();
            const int id = roll->current();
            CHECK(id && t.find(id)->confidence != Confidence::High);
            auto* ok = page->findChild<Button*>("audioLooksRight");
            CHECK(ok && ok->isEnabled());
            ok->click();
            CHECK(t.find(id)->edited && t.find(id)->confidence == Confidence::High);
            page->undo();
        }
    }
    // ---- Analyze again with other settings: undoable.
    {
        const int was = int(t.notes.size());
        page->settings().detection = 0;
        CHECK(page->reanalyze(&err));
        const int now = int(t.notes.size());
        CHECK(now <= was);
        page->undo();
        CHECK(int(t.notes.size()) == was);
        page->settings().detection = 50;
    }

    // ---- Listening: a section, the notes, the recording.
    {
        const QRect wave = roll->waveformRect();
        roll->fit();
        wait(20);
        const QPointF a(roll->pointFor(2.0, 60).x(), wave.center().y()), b(roll->pointFor(4.0, 60).x(), wave.center().y());
        dragFromTo(roll, a, b);
        CHECK(roll->hasSection() && roll->sectionStart() > 1.8 && roll->sectionEnd() < 4.2);
        CHECK(page->findChild<Button*>("audioPlaySection")->isEnabled());
        // The notes alone.
        page->setHear(AudioReaderPage::Hear::Notes);
        page->play();
        CHECK(page->playing());
        wait(400);
        CHECK(roll->playhead() > roll->sectionStart());
        page->pause();
        CHECK(!page->playing());
        // The recording (once it has loaded).
        page->setHear(AudioReaderPage::Hear::Recording);
        QElapsedTimer w8;
        w8.start();
        while (!page->playback()->isReady() && w8.elapsed() < 10000) wait(30);
        CHECK(page->playback()->isReady() && std::abs(page->playback()->duration() - 12.5) < 0.2);
        page->seek(roll->sectionStart());
        page->play();
        CHECK(page->playing());
        wait(500);
        CHECK(page->position() > roll->sectionStart() + 0.1);
        page->pause();
        page->setHear(AudioReaderPage::Hear::Both);
        page->play();
        CHECK(page->playing());
        wait(300);
        page->pause();
        CHECK(!page->playing());
        pressKey(roll, Qt::Key_Escape);
        pressKey(roll, Qt::Key_Escape);
        CHECK(!roll->hasSection());
    }

    // ---- Export, the sheet.
    {
        const QString mid = tmp + "/audio/piece.mid";
        CHECK(page->exportMidiTo(mid, &err));
        Midi::File f;
        CHECK(Midi::parseFile(mid, &f, &err) && f.notes.size() == t.notes.size());
        const Transcribe::SheetConversion c = page->makeSheet(false, false);
        CHECK(c.ok && SheetStore::instance().find(c.sheetId));
        CHECK(page->record().sheetId == c.sheetId && Store::instance().find(recordId)->status == "converted");
        wait(50);
        CHECK(page->findChild<Card*>("audioConverted")->isVisible());
        // Again: the same sheet updated.
        const Transcribe::SheetConversion again = page->makeSheet(true, false);
        CHECK(again.ok && again.replaced && again.sheetId == c.sheetId);
    }
    // ---- Delete doubtful: asked first; only notes still marked doubtful go; Undo brings them back.
    {
        auto doubtfulIds = [&] {
            QSet<int> ids;
            for (const Note& n : page->transcription().notes)
                if (n.confidence == Confidence::Low && !n.edited && !n.added) ids.insert(n.id);
            return ids;
        };
        QList<int> faint;
        for (const Note& n : page->transcription().notes) if (faint.size() < 3 && !n.edited && !n.added) faint << n.id;
        CHECK(page->edit("Faint notes", [faint](Transcription* tt) {
            for (Note& n : tt->notes) if (faint.contains(n.id)) { n.attack = 0; n.strength = 0.01; }
            return true;
        }));
        const QSet<int> doubtful = doubtfulIds();
        CHECK(doubtful.size() >= 3);
        const int total = int(page->transcription().notes.size());
        wait(30);
        auto* del = page->findChild<QAbstractButton*>("audioDeleteDoubtful");
        CHECK(del && del->isVisible());
        clickInModal("Cancel");
        if (del) del->click();
        CHECK(int(page->transcription().notes.size()) == total);
        clickInModal("Delete them");
        if (del) del->click();
        wait(30);
        CHECK(int(page->transcription().notes.size()) == total - int(doubtful.size()));
        bool onlyDoubtful = true;
        for (const Note& n : page->transcription().notes) onlyDoubtful &= !doubtful.contains(n.id);
        CHECK(onlyDoubtful && del && !del->isVisible());
        page->undo();
        CHECK(int(page->transcription().notes.size()) == total && doubtfulIds() == doubtful);
        // Converting with doubtful notes asks, in shhh's own dialog: every word of it shows.
        bool asked = false;
        answerModal([&asked](QWidget* m) {
            if (m->objectName() != "choiceDialog") return false;
            auto* text = m->findChild<QLabel*>("choiceText");
            auto* detail = m->findChild<QLabel*>("choiceDetail");
            asked = text && detail && text->text().contains("still marked doubtful")
                    && text->height() >= text->heightForWidth(text->width()) && detail->height() >= detail->heightForWidth(detail->width());
            for (QAbstractButton* b : m->findChildren<QAbstractButton*>())
                asked &= b->width() >= b->sizeHint().width();
            m->findChild<QAbstractButton*>("choice2")->click();   // Check them first
            return true;
        });
        page->select({});
        page->findChild<QAbstractButton*>("audioConvert")->click();
        CHECK(asked && roll->current());                            // ...and the first one to check is chosen
        page->undo();   // (the faint notes too)
    }
    if (!shots.isEmpty()) {
        roll->fit();
        page->selectNextToCheck();
        if (!roll->current()) page->select({t.notes[t.notes.size() / 2].id});
        roll->setSection(6.2, 8.3);
        shoot(&window, "audio_review");
        shoot(page->widget(), "audio_review_full");
        page->select({});
        shoot(page->findChild<Card*>("audioWorkspace"), "audio_workspace");
        window.resize(1100, 900);
        wait(250);
        shoot(page->widget(), "audio_review_narrow");
        window.resize(1560, 1040);
        wait(150);
    }

    // ---- Kept: closed and opened again, the corrections are there.
    page->edit("Delete note", [&](Transcription* tt) { tt->notes.removeIf([&](const Note& n) { return n.id == first.id; }); return true; });
    const int kept = int(t.notes.size());
    page->closeReview();
    CHECK(page->view() == AudioReaderPage::View::Start);
    wait(30);
    CHECK(page->findChildren<QWidget*>("audioRow").size() >= 1);
    shoot(&window, "audio_start");
    if (!shots.isEmpty()) {
        for (::Panel* p : page->findChildren<::Panel*>()) p->setExpanded(true, false);
        shoot(page->widget(), "audio_settings_full");
        for (::Panel* p : page->findChildren<::Panel*>()) if (p->objectName().startsWith("audio")) p->setExpanded(false, false);
    }
    CHECK(page->openRecord(recordId, &err) && int(page->transcription().notes.size()) == kept && !page->transcription().find(first.id));
    // The recording moved: it can't be played until it's found again.
    page->closeReview();
    wait(300);   // the player lets go of the file
    const QString moved = tmp + "/audio/piece-moved.wav";
    CHECK(QFile::rename(wav, moved));
    CHECK(page->openRecord(recordId, &err));
    QElapsedTimer w8;
    w8.start();
    auto* note = page->findChild<QLabel*>("audioSourceNote");
    while (!(note && note->isVisible()) && w8.elapsed() < 6000) wait(30);
    CHECK(note && note->isVisible() && page->hear() == AudioReaderPage::Hear::Notes);
    CHECK(page->locateSource(moved, &err) && Store::instance().find(recordId)->sourcePath == QFileInfo(moved).absoluteFilePath());
    w8.restart();
    while (!page->playback()->isReady() && w8.elapsed() < 10000) wait(30);
    CHECK(page->playback()->isReady() && !note->isVisible());
    page->closeReview();
    // Deleted from the history: its folder goes, the recording and the sheet stay.
    Store::instance().remove(recordId);
    CHECK(!Store::instance().find(recordId) && QFileInfo::exists(moved));
    // A dropped file that isn't sound is refused before anything starts.
    {
        QFile txt(tmp + "/audio/notes.txt");
        CHECK(txt.open(QIODevice::WriteOnly));
        txt.write("not sound");
        txt.close();
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(txt.fileName())});
        QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        Audio::Job* jobBefore = page->job();
        QApplication::sendEvent(page->viewport(), &drop);
        CHECK(page->view() == AudioReaderPage::View::Start && page->job() == jobBefore);
    }
}
