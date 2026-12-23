#include "core/Collections.h"
#include "core/audio/AudioStore.h"
#include "core/transcribe/Store.h"
#include "ui/audio/AudioReaderPage.h"
#include "ui/shell/ControlPanel.h"
#include "ui/shell/PageList.h"
#include "ui/video/VideoReaderPage.h"

#include <QCheckBox>

static void testSliderField() {
    section("Slider with its number: one value, dragged, typed or stepped");
    SliderField f(0, 200, 100, 80, "%", 25);
    f.slider()->setSnap(5);
    f.setStepButtons(5, "Less", "More");
    f.resize(320, 34);
    f.show();
    wait(30);
    QList<int> told;
    QObject::connect(&f, &SliderField::valueChanged, &f, [&](int v) { told << v; });
    CHECK(f.value() == 100 && f.slider()->value() == 100 && f.spin()->value() == 100 && f.spin()->text() == "100%");
    f.spin()->setValue(137);
    CHECK(f.slider()->value() == 137 && told == QList<int>{137});
    f.setValue(60);
    CHECK(f.value() == 60 && f.slider()->value() == 60 && told.size() == 1);
    f.setValue(70, true);
    CHECK(told.size() == 2 && told.last() == 70);
    f.setValue(900, true);
    CHECK(f.value() == 200 && told.last() == 200);
    for (IconButton* b : f.findChildren<IconButton*>())
        if (b->toolTip() == "Less") b->click();
    CHECK(f.value() == 195 && told.last() == 195);
    told.clear();
    const QPoint from(f.slider()->width() / 4, f.slider()->height() / 2), to(f.slider()->width() / 2, f.slider()->height() / 2);
    auto mouse = [&](QEvent::Type type, const QPoint& at, Qt::MouseButtons held) {
        QMouseEvent e(type, at, f.slider()->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held, Qt::NoModifier);
        QApplication::sendEvent(f.slider(), &e);
    };
    mouse(QEvent::MouseButtonPress, from, Qt::LeftButton);
    for (int i = 1; i <= 20; ++i) mouse(QEvent::MouseMove, from + (to - from) * i / 20, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, to, Qt::NoButton);
    CHECK(waitUntil([&] { return !told.isEmpty() && told.last() == f.value(); }, 1000));
    CHECK(f.value() % 5 == 0 && f.value() > 60 && f.value() < 140 && f.slider()->value() == f.value() && told.size() < 20);
}

static void testReleaseSession(MainWindow& window) {
    section("Session box: the speed, sustain and velocity sliders, 88 Keys and Key presses among the Keys");
    auto& prefs = Preferences::instance();
    Autoplayer::instance().stop();
    Autoplayer::instance().setMode(Autoplayer::Mode::Manual);
    window.go("autoplayer", false);
    wait(200);
    auto* box = window.findChild<QWidget*>("sessionBox");
    auto* tabs = window.findChild<TabBar*>("sessionTabs");
    CHECK(box && tabs);
    if (!box || !tabs) return;
    tabs->setIndex(0);
    wait(250);
    QWidget* keys = box->findChild<QWidget*>("sessionKeysGroup");
    int last = -1;
    for (const char* name : {"holdToRun", "autoplayerAnyKeys", "fullKeyboard", "noDoubles", "pressMode"}) {
        QWidget* w = box->findChild<QWidget*>(name);
        CHECK(w && keys && keys->isAncestorOf(w) && w->isVisible());
        const int y = w ? w->mapTo(box, QPoint(0, w->height() / 2)).y() : -1;
        CHECK(y > last);
        last = y;
    }
    CHECK(!window.findChild<QWidget*>("backgroundTarget"));
    for (QLabel* l : window.findChildren<QLabel*>()) CHECK(!l->text().contains("isn't in front", Qt::CaseInsensitive) || !l->text().startsWith("Keep playing"));
    shootWidget(box, "065_playing");
    if (auto* press = box->findChild<SegmentedControl*>("pressMode")) {
        auto& ap = Autoplayer::instance();
        const bool instant = prefs.instantPress();
        prefs.setInstantPress(true);
        CHECK(press->isVisible() && ap.instantPress());
        for (const auto mode : {Autoplayer::Mode::Automatic, Autoplayer::Mode::Natural}) {
            ap.setMode(mode);
            wait(40);
            CHECK(!press->isVisible() && !ap.instantPress() && prefs.instantPress());
        }
        ap.setMode(Autoplayer::Mode::Manual);
        wait(40);
        CHECK(press->isVisible() && ap.instantPress());
        prefs.setInstantPress(instant);
    }

    tabs->setIndex(1);
    wait(250);
    auto* speed = box->findChild<SliderField*>("speedControl");
    auto* normal = box->findChild<Button*>("speedReset");
    CHECK(speed && normal && speed->isVisible() && speed->slider()->isVisible() && speed->slider()->width() >= 84);
    if (speed && normal) {
        prefs.setSpeedPercent(100);
        wait(20);
        CHECK(!normal->isVisible());
        const int wide = speed->width();
        speed->slider()->setValue(150);
        CHECK(waitUntil([&] { return prefs.speedPercent() == 150; }, 1000) && speed->spin()->value() == 150 && normal->isVisible() && speed->width() == wide);
        shootWidget(box, "065_sound");
        prefs.setSpeedPercent(85);
        wait(20);
        CHECK(speed->slider()->value() == 85 && speed->spin()->value() == 85);
        normal->click();
        CHECK(prefs.speedPercent() == 100 && speed->slider()->value() == 100);
        CHECK(speed->slider()->mapTo(box, QPoint(speed->slider()->width(), 0)).x() <= box->width());
    }

    const bool sustained = prefs.simulateSustain();
    prefs.setSimulateSustain(true);
    wait(30);
    auto* cutoff = box->findChild<SliderField*>("sustainCutoff");
    CHECK(cutoff && cutoff->isVisible() && cutoff->slider()->width() >= 84);
    if (cutoff) {
        cutoff->slider()->setValue(65);
        CHECK(waitUntil([&] { return prefs.sustainCutoffMs() == 6500; }, 1000) && cutoff->spin()->text().startsWith("6.5"));
        prefs.setSustainCutoffMs(4000);
        wait(20);
        CHECK(cutoff->value() == 40 && cutoff->slider()->value() == 40);
    }
    prefs.setSimulateSustain(sustained);

    tabs->setIndex(2);
    wait(250);
    auto* mode = box->findChild<Dropdown*>("velocityMode");
    CHECK(mode && mode->isVisible());
    if (mode) {
        const struct { const char* mode; QStringList fields; } wants[] = {
            {"From the sheet", {"velocityFallback"}},
            {"Randomized", {"velocityMin", "velocityMax"}},
            {"Dynamic", {"velocityFrom", "velocityTo"}},
            {"Playing speed", {"velocitySpeedMin", "velocitySpeedMax"}},
        };
        for (const auto& want : wants) {
            mode->setCurrent(want.mode, true);
            wait(60);
            for (const QString& name : want.fields) {
                auto* f = box->findChild<SliderField*>(name);
                const bool fits = f && f->isVisible() && f->slider()->width() >= 70 && f->mapTo(box, QPoint(f->width(), 0)).x() <= box->width();
                CHECK(fits);
                if (!fits)
                    std::printf("  FAILINFO %s in %s: there %d, visible %d, slider %d wide\n", qPrintable(name), want.mode, f != nullptr, f && f->isVisible(),
                                f ? f->slider()->width() : 0);
            }
            shootWidget(box->findChild<QWidget*>("sessionTabMidi"), qPrintable("065_midi_" + QString(want.mode).toLower().replace(' ', '_')));
        }
        mode->setCurrent("Randomized", true);
        wait(30);
        auto* least = box->findChild<SliderField*>("velocityMin");
        auto* most = box->findChild<SliderField*>("velocityMax");
        if (least && most) {
            most->setValue(60, true);
            least->setValue(100, true);
            wait(20);
            CHECK(Velocity::current().randomMin == 100 && Velocity::current().randomMax == 100 && most->value() == 100);
            most->setValue(40, true);
            wait(20);
            CHECK(Velocity::current().randomMin == 40 && Velocity::current().randomMax == 40 && least->value() == 40);
        }
        {
            VelocityPanel full(VelocityPanel::Part::Full);
            full.resize(420, 700);
            full.show();
            wait(60);
            auto* step = full.findChild<SliderField*>("full-velocityStep");
            CHECK(step && step->isVisible() && step->slider()->width() >= 70 && step->mapTo(&full, QPoint(step->width(), 0)).x() <= full.width());
            if (step) step->setValue(33, true);
            CHECK(Velocity::current().randomStep == 33);
            shootWidget(&full, "065_velocity_full");
        }
        mode->setCurrent("From the sheet", true);
        prefs.setVelocity(QJsonObject{});
    }
    tabs->setIndex(0);
}

static void testReleaseGoTo(MainWindow& window) {
    section("Control Panel: Go to has every page, in the sidebar's order, the open one lit");
    window.go("sheets", false);
    wait(150);
    ControlPanel* panel = window.topBar()->openControlPanel();
    wait(350);
    CHECK(panel);
    if (!panel) return;
    QStringList shown;
    QPoint last(-1, -1);
    for (const PageInfo& page : pageList()) {
        auto* tile = panel->findChild<QAbstractButton*>("panelGo-" + page.key);
        CHECK(tile && tile->toolTip() == page.title && tile->property("open").toBool() == (page.key == "sheets"));
        if (!tile) continue;
        const QPoint at = tile->mapTo(panel, QPoint(0, 0));
        CHECK(last.x() < 0 ? at.y() > 0 : at.y() == last.y() && at.x() > last.x());
        last = at;
        shown << page.key;
    }
    CHECK(shown == MainWindow::pageOrder() && shown.size() == 15);
    auto* strip = panel->findChild<QScrollArea*>("panelGoTo");
    CHECK(strip && strip->horizontalScrollBar()->maximum() > 0 && strip->mapTo(panel, QPoint(strip->width(), 0)).x() <= panel->width());
    if (strip) {
        auto* bar = strip->horizontalScrollBar();
        bar->setValue(0);
        auto turn = [&](int by) {
            const QPointF at(strip->viewport()->rect().center());
            QWheelEvent e(at, strip->viewport()->mapToGlobal(at), {}, {0, by}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(strip->viewport(), &e);
        };
        shootWidget(panel, "065_control_panel");
        for (int i = 0; i < 12; ++i) turn(-120);
        CHECK(bar->value() == bar->maximum());
        auto* end = panel->findChild<QAbstractButton*>("panelGo-" + pageList().last().key);
        CHECK(end && end->mapTo(strip->viewport(), QPoint(end->width(), 0)).x() <= strip->viewport()->width());
        shootWidget(panel, "065_control_panel_end");
        turn(120);
        CHECK(bar->value() < bar->maximum());
    }
    if (auto* go = panel->findChild<QAbstractButton*>("panelGo-collections")) go->click();
    wait(400);
    CHECK_EQ(window.current(), QString("collections"));
}

static QString releaseMidiSheet(const QString& name) {
    QString err;
    const QString id = SheetStore::instance().create(name, "a s d", &err);
    SheetStore::instance().setTiming(id, QJsonObject{{"starts", QJsonArray{0, 250, 500}}, {"lengths", QJsonArray{200, 200, 200}}});
    return id;
}

static void testReleaseFloaters() {
    section("MIDI Only in the My sheets floater");
    auto& store = SheetStore::instance();
    auto& fm = FloaterManager::instance();
    QString err;
    const QString text = store.create("Written by hand", "t y u", &err), midi = releaseMidiSheet("From a MIDI file");
    CHECK(store.find(midi) && !store.find(midi)->timing.isEmpty() && store.find(text)->timing.isEmpty());
    FloaterWindow* w = fm.open("sheets");
    CHECK(w);
    if (w) {
        wait(80);
        auto* only = w->findChild<QAbstractButton*>("floaterMidiOnly");
        auto shows = [w](const QString& id) {
            auto* row = w->findChild<QAbstractButton*>("floaterSheet-" + id);
            return row && row->isVisible();
        };
        CHECK(only && only->isVisible() && only->isCheckable() && !only->isChecked() && only->text() == "MIDI Only" && shows(text) && shows(midi));
        auto* more = w->findChild<QWidget*>("floaterMenu");
        if (only && more) CHECK(only->mapTo(w, QPoint(only->width(), 0)).x() <= more->mapTo(w, QPoint(0, 0)).x() && std::abs(only->mapTo(w, only->rect().center()).y() - more->mapTo(w, more->rect().center()).y()) <= 3);
        CHECK(more);
        if (only) {
            only->click();
            CHECK(waitUntil([&] { return !shows(text) && shows(midi); }, 1000));
            shootWidget(w, "065_my_sheets_midi_only");
            w->resize(w->minimumWidth(), w->height());
            wait(60);
            CHECK(only->mapTo(w, QPoint(only->width(), 0)).x() <= w->width());
            only->click();
            CHECK(waitUntil([&] { return shows(text) && shows(midi); }, 1000));
        }
        w->close();
    }
    store.remove(text);
    store.remove(midi);
}

static void testReleaseLibrary() {
    section("Sheet Library: MIDI Only in its floater, and Recently loaded cleared");
    useFake(&sharedFake());
    auto& lib = SheetLibrary::instance();
    FloaterWindow* l = FloaterManager::instance().open("library");
    CHECK(l);
    if (l) {
        wait(150);
        auto* only = l->findChild<QAbstractButton*>("floaterMidiOnly");
        auto rows = [l] {
            QStringList ids;
            for (QAbstractButton* b : l->findChildren<QAbstractButton*>())
                if (b->objectName().startsWith("floaterLibrary-") && b->isVisible()) ids << b->objectName().mid(15);
            return ids;
        };
        const int every = int(rows().size());
        CHECK(only && only->isVisible() && every == lib.shownCount());
        if (only) {
            only->click();
            wait(120);
            const QStringList kept = rows();
            CHECK(!kept.isEmpty() && kept.size() < every);
            for (const QString& id : kept) CHECK(lib.find(id) && lib.find(id)->midi);
            shootWidget(l, "065_library_midi_only");
            only->click();
            wait(120);
            CHECK(rows().size() == every);
        }
        l->close();
    }
    const QString entry = "AAAAAAAA/a1";
    const bool starred = lib.isFavorite(entry);
    lib.setFavorite(entry, true);
    lib.noteLoaded(entry);
    LibraryPage page;
    page.resize(1300, 900);
    page.show();
    page.activated();
    wait(100);
    auto* clear = page.findChild<QAbstractButton*>("libraryClearRecent");
    CHECK(clear && !clear->isVisible() && lib.recent().contains(entry));
    if (clear) {
        page.setTab(LibraryPage::RecentTab);
        CHECK(waitUntil([&] { return clear->isVisible() && page.visibleIds().contains(entry); }, 2000));
        shootWidget(&page, "065_library_recent");
        clear->click();
        CHECK(waitUntil([&] { return !clear->isVisible() && page.visibleIds().isEmpty(); }, 2000));
        CHECK(lib.recent().isEmpty() && lib.isFavorite(entry) && lib.find(entry));
        lib.load();
        CHECK(lib.recent().isEmpty() && lib.isFavorite(entry));
        page.setTab(LibraryPage::AllTab);
    }
    lib.setFavorite(entry, starred);
}

static void testReleaseSwitch(MainWindow& window) {
    section("Don't ask again: switching sheets while one plays");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& store = SheetStore::instance();
    const bool self = ap.allowSelfTarget;
    ap.allowSelfTarget = true;
    QString err;
    const QString a = store.create("Switch A", "a s d f", &err), b = store.create("Switch B", "q w e r", &err);
    ap.setMode(Autoplayer::Mode::Manual);
    auto play = [&](const QString& id) {
        ap.stop();
        CHECK(ap.loadSheet(id, &err) && ap.start(&err) && ap.inSession());
    };
    auto answer = [](bool tick, const QString& with, bool* asked) {
        *asked = false;
        answerModal([tick, with, asked](QWidget* m) {
            auto* box = m->findChild<QCheckBox*>("dontAskAgain");
            if (!box) return false;
            *asked = box->text() == "Don't ask again" && !box->isChecked();
            if (tick) box->setChecked(true);
            for (QAbstractButton* button : m->findChildren<QAbstractButton*>())
                if (button->isVisible() && button->text().remove(QLatin1Char('&')) == with) {
                    button->click();
                    return true;
                }
            return false;
        });
    };
    CHECK(prefs.confirmSwitch());
    bool asked = false;
    play(a);
    answer(true, "Cancel", &asked);
    CHECK(!Library::loadIntoAutoplayer(b, &window, false) && asked && ap.sheetId() == a && prefs.confirmSwitch());
    answer(false, "Switch", &asked);
    CHECK(Library::loadIntoAutoplayer(b, &window, false) && asked && ap.sheetId() == b && prefs.confirmSwitch());
    play(a);
    answer(true, "Switch", &asked);
    CHECK(Library::loadIntoAutoplayer(b, &window, false) && asked && ap.sheetId() == b && !prefs.confirmSwitch());
    CHECK(!onDisk("playback/confirmSwitch").toBool());
    play(a);
    CHECK(Library::loadIntoAutoplayer(b, &window, false) && ap.sheetId() == b && !ap.inSession());
    window.go("settings", false);
    wait(150);
    auto* toggle = window.findChild<Toggle*>("confirmSwitch");
    CHECK(toggle && !toggle->isChecked());
    if (toggle) toggle->click();
    CHECK(prefs.confirmSwitch());
    prefs.setConfirmSwitch(true);
    ap.stop();
    ap.unload();
    ap.allowSelfTarget = self;
    store.remove(a);
    store.remove(b);
}

static void testReleaseCollections(MainWindow& window) {
    section("Collections: one height and a scroll bar; Recently imported cleared without touching the sheets");
    auto& store = SheetStore::instance();
    auto& groups = CollectionStore::instance();
    auto* page = window.findChild<CollectionsPage*>();
    CHECK(page);
    if (!page) return;
    QStringList sheets, made;
    QString err;
    for (int i = 0; i < 40; ++i) sheets << store.create(QStringLiteral("Scroll sheet %1").arg(i), "a s d", &err);
    for (int i = 0; i < 30; ++i) made << page->createCollection(QStringLiteral("Scroll group %1").arg(i));
    for (const QString& id : sheets) groups.addSheet(made.first(), id);
    window.go("collections", false);
    page->select(made.first());
    auto* list = page->findChild<QScrollArea*>("collectionList");
    auto* inside = page->findChild<QScrollArea*>("collectionSheets");
    CHECK(list && inside);
    if (list && inside) {
        const QSize before = window.size();
        for (const QSize size : {QSize(1280, 800), QSize(1600, 1000)}) {
            window.resize(size);
            wait(300);
            CHECK(list->verticalScrollBar()->maximum() > 0 && inside->verticalScrollBar()->maximum() > 0);
            CHECK(page->verticalScrollBar()->maximum() == 0);
            if (page->verticalScrollBar()->maximum())
                std::printf("  FAILINFO %dx%d over by %d, lists %d and %d\n", size.width(), size.height(), page->verticalScrollBar()->maximum(), list->height(), inside->height());
        }
        window.resize(1280, 800);
        wait(300);
        const int tall = inside->height();
        shootWidget(&window, "065_collections");
        inside->verticalScrollBar()->setValue(200);
        store.setFavorite(sheets.first(), true);
        wait(150);
        CHECK(inside->verticalScrollBar()->value() == 200);
        page->select(made.last());
        wait(200);
        CHECK(inside->height() == tall && inside->verticalScrollBar()->maximum() == 0);
        window.resize(800, 700);
        wait(300);
        CHECK(list->height() >= 200 && list->height() <= 400 && inside->height() >= 200 && inside->height() <= 400);
        window.resize(before);
        wait(200);
    }
    const QString file = QDir(Paths::dataDir()).filePath("release-import.txt");
    {
        QFile f(file);
        CHECK(f.open(QIODevice::WriteOnly) && f.write("t y u i") > 0);
    }
    const auto imported = store.importFile(file);
    CHECK(imported.ok && groups.find(CollectionStore::kRecentImports).sheetIds.contains(imported.id));
    page->select(CollectionStore::kRecentImports);
    wait(100);
    auto* clear = page->findChild<QAbstractButton*>("collectionClearImports");
    CHECK(clear && clear->isVisible());
    if (clear) clear->click();
    wait(100);
    CHECK(groups.find(CollectionStore::kRecentImports).sheetIds.isEmpty() && store.find(imported.id) && clear && !clear->isVisible());
    wait(20);
    const auto again = store.importFile(file);
    CHECK(again.ok && groups.find(CollectionStore::kRecentImports).sheetIds == QStringList{again.id});
    page->select(made.first());
    wait(60);
    CHECK(clear && !clear->isVisible());
    QFile::remove(file);
    store.remove(imported.id);
    store.remove(again.id);
    for (const QString& id : made) groups.remove(id);
    for (const QString& id : sheets) store.remove(id);
}

static void showInPage(QWidget* w) {
    for (QWidget* p = w ? w->parentWidget() : nullptr; p; p = p->parentWidget())
        if (auto* area = qobject_cast<Page*>(p)) area->ensureWidgetVisible(w, 0, 240);
    wait(60);
}

static void testReleaseClear(MainWindow& window) {
    section("Clear: transcriptions, recordings read, videos read and Imported here");
    {
        auto& store = Transcribe::TranscriptionStore::instance();
        for (int i = 0; i < 2; ++i) {
            Transcribe::Record r;
            r.id = store.newId();
            r.title = QStringLiteral("Cleared %1").arg(i);
            r.pdfName = "cleared.pdf";
            r.created = r.modified = QDateTime::currentDateTime();
            r.status = "recognized";
            QDir().mkpath(store.folderOf(r.id));
            store.put(r);
        }
        QStringList folders;
        for (const auto& r : store.all()) folders << store.folderOf(r.id);
        window.go("transcribe", false);
        wait(200);
        auto* clear = window.findChild<QAbstractButton*>("transcriptionsClear");
        CHECK(clear && clear->isVisible() && store.all().size() >= 2);
        if (clear) {
            showInPage(clear);
            shootWidget(&window, "065_transcriptions");
            clickInModal("Cancel");
            clear->click();
            CHECK(store.all().size() == folders.size());
            clickInModal("Clear");
            clear->click();
            wait(60);
            CHECK(store.all().isEmpty() && !clear->isVisible());
            for (const QString& f : folders) CHECK(!QFileInfo::exists(f));
        }
    }
    const struct { const char* page; const char* button; Audio::Store& store; } readers[] = {
        {"audio", "audioClear", Audio::Store::instance()},
        {"video", "videoClear", Audio::Store::video()},
    };
    for (const auto& reader : readers) {
        const QString source = QDir(Paths::dataDir()).filePath(QStringLiteral("cleared-%1.wav").arg(QLatin1String(reader.page)));
        { QFile f(source); CHECK(f.open(QIODevice::WriteOnly) && f.write("RIFF") == 4); }
        for (int i = 0; i < 2; ++i) {
            Audio::Record r;
            r.id = reader.store.newId();
            r.title = QStringLiteral("Cleared %1").arg(i);
            r.sourcePath = source;
            r.sourceName = QFileInfo(source).fileName();
            r.created = r.modified = QDateTime::currentDateTime();
            r.status = "read";
            QDir().mkpath(reader.store.folderOf(r.id));
            reader.store.put(r);
        }
        QStringList folders;
        for (const auto& r : reader.store.all()) folders << reader.store.folderOf(r.id);
        window.go(reader.page, false);
        wait(200);
        auto* clear = window.findChild<QAbstractButton*>(reader.button);
        CHECK(clear && clear->isVisible() && reader.store.all().size() >= 2);
        if (clear) {
            showInPage(clear);
            shootWidget(&window, qPrintable("065_clear_" + QString(reader.page)));
            clickInModal("Cancel");
            clear->click();
            CHECK(reader.store.all().size() == folders.size());
            clickInModal("Clear");
            clear->click();
            wait(60);
            CHECK(reader.store.all().isEmpty() && !clear->isVisible() && QFileInfo::exists(source));
            for (const QString& f : folders) CHECK(!QFileInfo::exists(f));
        }
        QFile::remove(source);
    }
    {
        auto* page = window.findChild<MidiImporterPage*>();
        CHECK(page);
        if (page) {
            const QString sheet = releaseMidiSheet("Imported and cleared");
            Paths::settings().setValue("midi/history", QString::fromUtf8(QJsonDocument(QJsonArray{QJsonObject{
                {"sheet", sheet}, {"file", "cleared.mid"}, {"at", QDateTime::currentDateTime().toString(Qt::ISODate)}}}).toJson(QJsonDocument::Compact)));
            window.go("dashboard", false);
            window.go("midi", false);
            wait(200);
            auto* clear = page->findChild<QAbstractButton*>("midiHistoryClear");
            CHECK(clear && clear->isVisible() && page->findChild<QWidget*>("midiHistoryRow"));
            showInPage(clear);
            shootWidget(&window, "065_midi_history");
            if (clear) clear->click();
            wait(60);
            CHECK(clear && !clear->isVisible() && !page->findChild<QWidget*>("midiHistoryRow") && SheetStore::instance().find(sheet));
            SheetStore::instance().remove(sheet);
        }
    }
}

static void testNoLongDashes() {
    section("No long dash or en dash: help, What's New, the manual and the source");
    const QRegularExpression dash(QStringLiteral("[\\x{2013}\\x{2014}]"));
    for (const Guide::Topic& t : Guide::topics()) CHECK(!t.title.contains(dash) && !t.body.contains(dash));
    for (const Guide::Release& r : Guide::changelog())
        for (const QString& item : r.features + r.improvements + r.design + r.fixes + r.stability) CHECK(!item.contains(dash));
    QStringList found;
    auto look = [&](const QString& path) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).contains(dash)) found << path;
    };
    for (const char* file : {"README.md", "update.md", "DOCUMENTATION.md", "cmake/NOTICE-engines.txt", "website/index.html",
                             "third_party/audiveris-5.11.0/NOTICE.txt", "third_party/basic-pitch-0.4.0/NOTICE.txt", "tests/data/transcribe/tempo-marks.ly"})
        look(QStringLiteral(SHHH_SOURCE_DIR "/") + QLatin1String(file));
    int files = 0;
    for (const char* folder : {"/src", "/tests"}) {
        QDirIterator it(QStringLiteral(SHHH_SOURCE_DIR) + QLatin1String(folder), {"*.cpp", "*.h", "*.inc"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) { look(it.next()); ++files; }
    }
    CHECK(files > 100 && found.isEmpty());
    for (const QString& f : std::as_const(found)) std::printf("  FAILINFO %s\n", qPrintable(f));
}

static double strongestMark(const QImage& before, const QImage& after) {
    double best = 1;
    for (int y = 0; y < before.height(); ++y)
        for (int x = 0; x < before.width(); ++x)
            if (before.pixel(x, y) != after.pixel(x, y)) best = std::max(best, Theme::contrast(before.pixelColor(x, y), after.pixelColor(x, y)));
    return best;
}

static void testVisibleMarks() {
    section("Focus marks, switches and status colors are easy to see in every theme");
    auto& themes = Theme::instance();
    const QString was = themes.currentId();
    for (const char* id : {"midnight", "onyx", "white"}) {
        themes.setTheme(id);
        const Palette& t = Theme::p();
        for (const QColor& ground : {t.panel, t.accent}) {
            QImage before(120, 40, QImage::Format_RGB32);
            before.fill(ground);
            QImage after = before;
            QPainter p(&after);
            p.setRenderHint(QPainter::Antialiasing);
            focusRing(p, QRectF(0.5, 0.5, 119, 39), 7, ground == t.accent ? t.accent : QColor());
            p.end();
            CHECK(strongestMark(before, after) >= 3.0);
        }
        for (const QColor& c : {t.success, t.warning, t.danger, t.info})
            for (const QColor& under : {t.sheet, t.panel, t.raised}) {
                CHECK(Theme::contrast(c, under) >= 4.5);
                CHECK(Theme::contrast(c, mix(under, c, t.dark ? 0.14 : 0.12)) >= 4.5);
            }
        QWidget host;
        host.setAutoFillBackground(true);
        QPalette pal;
        pal.setColor(QPalette::Window, t.panel);
        host.setPalette(pal);
        auto* column = new QVBoxLayout(&host);
        auto* off = new Toggle(false);
        auto* start = new Button("Start", {}, Button::Primary);
        auto* chip = new Chip("Chip", {});
        chip->setChecked(true);
        auto* tabs = new TabBar({"One", "Two"}, 0);
        auto* recorder = new KeyRecorder(true);
        recorder->setKeyName("F9");
        for (QWidget* w : std::initializer_list<QWidget*>{off, start, chip, tabs, recorder}) column->addWidget(w);
        host.resize(260, 260);
        host.show();
        host.activateWindow();
        wait(120);
        auto shot = [&](QWidget* w) { return host.grab(QRect(w->mapTo(&host, QPoint(0, 0)), w->size())).toImage().convertToFormat(QImage::Format_RGB32); };
        QImage empty = shot(off);
        empty.fill(t.panel);
        CHECK(strongestMark(empty, shot(off)) >= 3.0);
        if (host.isActiveWindow())
            for (QWidget* w : std::initializer_list<QWidget*>{off, start, chip, tabs, recorder}) {
                w->setFocus(Qt::TabFocusReason);
                const QImage lit = shot(w);
                w->clearFocus();
                CHECK(strongestMark(shot(w), lit) >= 3.0);
            }
    }
    themes.setTheme(was);
    Palette pale = *themes.find("white");
    pale.success = QColor("#7FC8A0");
    const auto issues = Theme::contrastIssues(pale);
    CHECK(issues.size() == 1 && issues.value(0).what.contains("Success") && issues.value(0).ratio < 4.5);
    const Palette fixed = Theme::fixContrast(pale);
    CHECK(Theme::contrastIssues(fixed).isEmpty() && fixed.warning == pale.warning && fixed.success != pale.success);
}

static void testScreenReaderControls() {
    section("Screen readers get a role, a name, a value and actions from every shared control");
    auto access = [](QWidget* w) { return QAccessible::queryAccessibleInterface(w); };
    {
        SegmentedControl modes({"Automatic", "Manual", "Natural"}, 0);
        modes.setAccessibleName("Play mode");
        modes.setOptionTips({"By itself", "By your keys", "By you"});
        auto* a = access(&modes);
        CHECK(a && a->role() == QAccessible::Grouping && a->text(QAccessible::Name) == "Play mode" && a->text(QAccessible::Value) == "Automatic");
        CHECK_EQ(a->childCount(), 3);
        auto* second = a->child(1);
        CHECK(second && second == a->child(1) && a->indexOfChild(second) == 1 && !a->child(3) && !a->child(-1));
        CHECK(second->role() == QAccessible::RadioButton && second->text(QAccessible::Name) == "Manual" && second->text(QAccessible::Description) == "By your keys");
        CHECK(second->parent() == a && second->state().checkable && !second->state().checked);
        CHECK(!second->rect().isEmpty() && !second->rect().intersects(a->child(0)->rect().adjusted(1, 1, -1, -1)));
        int told = -1;
        QObject::connect(&modes, &SegmentedControl::changed, [&](int i) { told = i; });
        second->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
        CHECK(told == 1 && modes.index() == 1 && second->state().checked && a->text(QAccessible::Value) == "Manual");
        auto* pick = a->selectionInterface();
        CHECK(pick && pick->selectedItemCount() == 1 && pick->selectedItem(0) == second && pick->select(a->child(2)) && modes.index() == 2);
        modes.setEnabled(false);
        CHECK(!pick->select(a->child(0)) && modes.index() == 2 && a->child(0)->state().disabled);
    }
    {
        TabBar tabs({"Playing", "Sound"}, 0);
        auto* a = access(&tabs);
        CHECK(a && a->role() == QAccessible::PageTabList && a->childCount() == 2 && a->child(0)->role() == QAccessible::PageTab);
        CHECK(a->child(0)->state().selected && !a->child(1)->state().selected && a->selectionInterface()->select(a->child(1)) && tabs.index() == 1);
    }
    {
        Slider speed(10, 200, 100, 25);
        speed.setAccessibleName("Speed");
        speed.setSnap(5);
        auto* a = access(&speed);
        auto* v = a ? a->valueInterface() : nullptr;
        CHECK(v && a->role() == QAccessible::Slider && v->currentValue().toInt() == 100 && v->minimumValue().toInt() == 10 && v->maximumValue().toInt() == 200);
        int settled = 0;
        QObject::connect(&speed, &Slider::committed, [&](int now) { settled = now; });
        v->setCurrentValue(150);
        CHECK(speed.value() == 150 && settled == 150 && a->text(QAccessible::Value) == "150");
        a->actionInterface()->doAction(QAccessibleActionInterface::increaseAction());
        CHECK(speed.value() == 155 && settled == 155);
        v->setCurrentValue(900);
        CHECK(speed.value() == 200);
    }
    {
        Dropdown sort({"Name", "Newest"}, "Name");
        sort.setAccessibleName("Sort by");
        auto* a = access(&sort);
        CHECK(a && a->role() == QAccessible::ComboBox && a->text(QAccessible::Name) == "Sort by" && a->text(QAccessible::Value) == "Name");
        CHECK(a->state().expandable && a->state().collapsed && a->actionInterface()->actionNames().contains(QAccessibleActionInterface::showMenuAction()));
        QString told;
        QObject::connect(&sort, &Dropdown::changed, [&](const QString& s) { told = s; });
        a->setText(QAccessible::Value, "Newest");
        CHECK(told == "Newest" && a->text(QAccessible::Value) == "Newest");
        a->setText(QAccessible::Value, "Nothing like it");
        CHECK(sort.current() == "Newest");
    }
    {
        KeyRecorder key(true);
        key.setAccessibleName("Stop");
        auto* a = access(&key);
        CHECK(a && a->role() == QAccessible::Button && a->text(QAccessible::Name) == "Stop: no key");
        key.setKeyName("F9");
        CHECK(a->text(QAccessible::Name) == "Stop: F9");
    }
    {
        auto* chord = new ValueControl(0, 200, 30, 30, " ms");
        ControlRow row("Chord window", {}, chord);
        CHECK(chord->slider()->accessibleName() == "Chord window" && chord->field()->spin()->accessibleName() == "Chord window");
        auto* on = new Toggle(true);
        SettingRow setting("Loop", "Start again", on);
        auto* a = access(on);
        CHECK(a && a->text(QAccessible::Name) == "Loop" && a->state().checkable && a->state().checked);
        auto* named = new Toggle(false);
        named->setAccessibleName("Its own name");
        ControlRow kept("Another", {}, named);
        CHECK(named->accessibleName() == "Its own name");
    }
}

static void testEveryPageReadable(MainWindow& window) {
    section("Every page: each control has a name, and Tab never stops on a scroll area");
    const QString was = window.current();
    for (const QString& key : MainWindow::pageOrder()) {
        window.go(key, false);
        wait(80);
    }
    int seen = 0;
    QStringList unnamed, stops;
    for (QWidget* w : window.findChildren<QWidget*>()) {
        if (auto* area = qobject_cast<QScrollArea*>(w); area && (area->focusPolicy() & Qt::TabFocus) && area->objectName() != QLatin1String("pdfScroll")) stops << area->objectName();
        if (qobject_cast<QLineEdit*>(w) && qobject_cast<QAbstractSpinBox*>(w->parentWidget())) continue;
        if (!qobject_cast<QAbstractButton*>(w) && !qobject_cast<QAbstractSpinBox*>(w) && !qobject_cast<QLineEdit*>(w) && !qobject_cast<QPlainTextEdit*>(w)
            && !qobject_cast<SegmentedControl*>(w) && !qobject_cast<TabBar*>(w) && !qobject_cast<Slider*>(w)) continue;
        if (auto* b = qobject_cast<Button*>(w); b && b->text().isEmpty() && !b->isVisibleTo(&window)) continue;
        ++seen;
        auto* a = QAccessible::queryAccessibleInterface(w);
        if (!a || a->role() == QAccessible::Client || a->text(QAccessible::Name).trimmed().isEmpty() || (qobject_cast<KeyRecorder*>(w) && w->accessibleName().isEmpty()))
            unnamed << QString::fromLatin1(w->metaObject()->className()) + QLatin1Char('#') + w->objectName() + QLatin1Char(' ') + w->toolTip().left(40);
    }
    CHECK(seen > 300 && unnamed.isEmpty() && stops.isEmpty());
    for (const QString& s : std::as_const(unnamed)) std::printf("  FAILINFO no name: %s\n", qPrintable(s));
    for (const QString& s : std::as_const(stops)) std::printf("  FAILINFO Tab stops on: %s\n", qPrintable(s));
    window.go(was, false);
    wait(40);
}

static void testRelease(const QString& tmp) {
    Q_UNUSED(tmp);
    testNoLongDashes();
    testSliderField();
    testVisibleMarks();
    testScreenReaderControls();
    testReleaseFloaters();
    auto& sender = KeySender::instance();
    const bool simulated = sender.simulate;
    sender.simulate = true;
    {
        MainWindow window;
        window.tray()->hide();
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        window.resize(1280, 800);
        window.show();
        wait(200);
        testReleaseSession(window);
        testReleaseGoTo(window);
        testReleaseSwitch(window);
        testReleaseCollections(window);
        testReleaseClear(window);
        testEveryPageReadable(window);
    }
    sender.sent.clear();
    sender.simulate = simulated;
}
