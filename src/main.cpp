#include "core/Autoplayer.h"
#include "core/Input.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "core/Backups.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "ui/SyntaxColors.h"
#include "ui/shell/Splash.h"
#include "ui/pages/Pages.h"
#include "ui/shell/MainWindow.h"
#include "ui/shell/SheetWindow.h"
#include <QScrollArea>
#include "core/Presets.h"
#include "ui/viewer/FloatingViewer.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/RollView.h"
#include "ui/viewer/NoteWorkspace.h"
#include "ui/library/MidiImportDialog.h"
#include "core/Midi.h"
#include <QFile>
#include "ui/shell/CommandPalette.h"
#include "core/Recovery.h"
#include "ui/components/Feedback.h"
#include "ui/shell/TopBar.h"
#include "ui/shell/Tray.h"
#include "ui/shell/AboutDialog.h"
#include "ui/shell/UpdateDialog.h"
#include "core/update/Updater.h"
#ifdef SHHH_SELF_UPDATE
#include "core/update/Install.h"
#endif
#include "core/youtube/Renewal.h"
#include "core/youtube/Shelf.h"
#include "core/library/SheetLibrary.h"

#include <QApplication>
#include <QLineEdit>
#include <QMessageBox>
#include <QScreen>
#include <QKeyEvent>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif
#include "core/Paths.h"
#include <QAbstractNativeEventFilter>
#include <QDir>

#ifdef Q_OS_WIN
namespace {
UINT showMessage() {
    static const UINT m = RegisterWindowMessageW(L"shhh.show-running-instance");
    return m;
}
WPARAM instanceKey() {
    return WPARAM(qHash(QDir(Paths::dataDir()).absolutePath().toLower()) & 0x7FFFFFFF);
}
std::wstring shownEventName() { return QStringLiteral("Local\\shhh-shown-%1").arg(quint64(instanceKey())).toStdWString(); }
void confirmShown() {
    const std::wstring name = shownEventName();
    if (HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str())) {
        SetEvent(e);
        CloseHandle(e);
    }
}
class ShowRequestFilter : public QAbstractNativeEventFilter {
public:
    void setOnShow(std::function<void()> fn) {
        m_onShow = std::move(fn);
        if (m_pending && m_onShow) { m_pending = false; QTimer::singleShot(0, m_onShow); }
    }
    bool nativeEventFilter(const QByteArray&, void* message, qintptr*) override {
        const MSG* msg = static_cast<MSG*>(message);
        if (msg->message != showMessage() || msg->wParam != instanceKey()) return false;
        if (m_onShow) QTimer::singleShot(0, m_onShow);
        else m_pending = true;
        return true;
    }
private:
    std::function<void()> m_onShow;
    bool m_pending = false;
};
}
#endif

int main(int argc, char* argv[]) {
#ifdef Q_OS_WIN
    SetCurrentProcessExplicitAppUserModelID(L"shhh.desktop");
    std::wstring program(32768, L'\0');
    program.resize(GetModuleFileNameW(nullptr, program.data(), DWORD(program.size())));
    const QString packed = QFileInfo(QString::fromStdWString(program)).absolutePath() + QStringLiteral("/app");
    if (QFileInfo(packed + QStringLiteral("/platforms")).isDir()) QCoreApplication::addLibraryPath(packed);
#endif
    QApplication app(argc, argv);
    QApplication::setApplicationName("shhh");
    QApplication::setApplicationVersion(SHHH_VERSION);
    QApplication::setStyle("Fusion");
    QApplication::setFont(uiFont(13));
    QApplication::setQuitOnLastWindowClosed(false);

    Theme::instance().apply();
    const QStringList args = QApplication::arguments();
    const qsizetype shotsArg = args.indexOf("--screenshots");
    const bool screenshots = shotsArg >= 0 && shotsArg + 1 < args.size();

    const auto numberAfter = [&args](const char* name) -> quint32 {
        const qsizetype at = args.indexOf(QLatin1String(name));
        return at >= 0 ? args.value(at + 1).toUInt() : 0;
    };
    if (const quint32 before = numberAfter("--after")) Update::waitForExit(before, 30000);

#ifdef Q_OS_WIN
    HANDLE instance = nullptr;
    const auto claim = [&instance] {
        const std::wstring name = QStringLiteral("Local\\shhh-instance-%1").arg(quint64(instanceKey())).toStdWString();
        instance = CreateMutexW(nullptr, FALSE, name.c_str());
        const DWORD error = GetLastError();
        return instance && error != ERROR_ALREADY_EXISTS && error != ERROR_ACCESS_DENIED;
    };
    const auto release = [&instance] {
        if (instance) CloseHandle(instance);
        instance = nullptr;
    };
    if (!screenshots) {
        if (!claim()) {
            release();
            const std::wstring eventName = shownEventName();
            HANDLE shown = CreateEventW(nullptr, FALSE, FALSE, eventName.c_str());
            AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(HWND_BROADCAST, showMessage(), instanceKey(), 0);
            const bool cameForward = shown && WaitForSingleObject(shown, 4000) == WAIT_OBJECT_0;
            if (shown) CloseHandle(shown);
            if (!cameForward) {
                QMessageBox box(QMessageBox::Information, "shhh is already running",
                                "shhh is already running, but its window couldn't be brought to the front.", QMessageBox::Ok);
                box.setInformativeText("Look for the shhh icon in the system tray: it may still be starting. Only one copy of shhh "
                                       "runs at a time, so your keys, sheets and settings stay in one place.");
                applyNativeTitleBar(&box);
                box.exec();
            }
            return 0;
        }
    }
    ShowRequestFilter showFilter;
    app.installNativeEventFilter(&showFilter);
#endif
    if (!screenshots) Backups::finishRestore();

    std::unique_ptr<SplashWindow> splash;
    auto openSplash = [&] {
        splash = std::make_unique<SplashWindow>();
        splash->setStatus("Initializing shhh");
        splash->show();
#ifdef Q_OS_WIN
        showFilter.setOnShow([&splash] {
            if (splash) {
                splash->raise();
                splash->activateWindow();
            }
            confirmShown();
        });
#endif
    };
    const QString home = QCoreApplication::applicationDirPath();
#if defined(Q_OS_WIN) && defined(SHHH_SELF_UPDATE)
    Updater::installer = &Update::kInstaller;
    if (!screenshots && Update::Plan::read(home).stage != Update::Plan::Stage::None) {
        enum { Before, Placing, Starting, Back };
        std::atomic<int> phase{Before};
        QString version;
        Update::Next next = Update::Next::CarryOn;
        const std::unique_ptr<QThread> work(QThread::create([&] {
            next = Update::installPending(home, [&](const QString& v) { version = v; phase = Placing; },
                                          [&](bool give) {
                                              if (give) release();
                                              else claim();
                                              phase = give ? Starting : Back;
                                          });
        }));
        work->start();
        for (int seen = Before; !work->wait(splash ? 0 : 15);) {
            if (splash) splash->wait(15);
            if (const int now = phase; now != seen) {
                seen = now;
                if (now == Placing) {
                    if (!splash) openSplash();
                    splash->setStatus(QStringLiteral("Installing shhh %1").arg(version));
                } else if (now == Starting) splash.reset();
            }
        }
        if (next == Update::Next::Quit) return 0;
    }
#endif
    if (!screenshots && !args.contains("--no-splash")) {
        if (!splash) openSplash();
        splash->wait(260);
    }
    auto stage = [&](const char* status, int dwell) {
        if (!splash) return;
        splash->setStatus(QString::fromLatin1(status));
        splash->wait(dwell);
    };
    Preferences::instance();
    SyntaxColors::instance();
    stage("Loading components", 220);
    SheetStore::instance();
    Autoplayer::instance();
    Recovery::instance();
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [] { Autoplayer::instance().stop(); });
    bool libraryReady = true;
    if (!screenshots) {
        auto& library = SheetLibrary::instance();
        if (!splash) {
            library.load();
            if (library.needsFirstRead()) openSplash();
        }
        if (splash) libraryReady = splash->waitForLibrary();
    }
    stage("Preparing the interface", 120);
    MainWindow window;
#ifdef Q_OS_WIN
    showFilter.setOnShow([&window] {
        window.showFromTray();
        confirmShown();
    });
#endif
    if (!screenshots) {
        auto& updater = Updater::instance();
        const auto inFront = [&window] { return window.isVisible() && !window.isMinimized(); };
        QObject::connect(&updater, &Updater::found, &window, [&window, &updater, inFront] {
            const QString version = updater.release().version;
            if (Paths::settings().value("updates/offered").toString() == version) return;
            QTimer::singleShot(0, &window, [&window, &updater, inFront, version] {
                if (updater.state() != Updater::State::Available) return;
                Paths::settings().setValue("updates/offered", version);
                if (inFront()) UpdateDialog::showFor(&window);
                else notifyInfo((Updater::installs() ? QStringLiteral("shhh %1 is out. The Update button in shhh's window installs it.")
                                                     : QStringLiteral("shhh %1 is out. The Update button in shhh's window shows what is new and where to get it.")).arg(version), "download");
            });
        });
        QObject::connect(&updater, &Updater::ready, &window, [&window, &updater] {
            if (!window.findChild<UpdateDialog*>()) notifyInfo(QStringLiteral("shhh %1 is ready. It's installed when shhh starts again.").arg(updater.release().version), "download");
        });
        QObject::connect(&updater, &Updater::failed, &window, [&window, &updater] {
            if (window.findChild<UpdateDialog*>()) return;
            notifyError(updater.arrived().kind == Update::Arrived::Failed ? updater.problem() : QStringLiteral("The update didn't work: %1").arg(updater.problem()));
        });
        QTimer::singleShot(0, &window, [&updater, home, supervisor = numberAfter("--updated-by")] {
#ifdef SHHH_SELF_UPDATE
            const Update::Arrived here = Update::arrive(home, supervisor);
#else
            const Update::Arrived here = Update::settle(home, supervisor);
#endif
            if (here.kind != Update::Arrived::Nothing) updater.setArrived(here);
            if (here.kind == Update::Arrived::Updated) toast(QStringLiteral("shhh was updated to %1").arg(here.to), "download");
        });
        QTimer::singleShot(2500, &updater, &Updater::watch);
    }
    if (splash) splash->finishInto(&window);
    else window.show();
    if (!libraryReady)
        notifyInfo(SheetLibrary::instance().busy() ? "The Sheet Library is still loading. New sheets appear as each board is read."
                                                   : "Trello couldn't be reached, so the Sheet Library has no new sheets yet. Opening it tries again.",
                   "layers");
    if (!screenshots) QTimer::singleShot(900, &window, [&window] { AboutDialog::showToNewUser(&window); });
    if (!screenshots) QTimer::singleShot(4000, &window, [] { YouTube::Shelf::tidy(); YouTube::forgetOutdated(); });

    if (screenshots) {
        const QString dir = args[shotsArg + 1];
        {
            SplashWindow s;
            s.setStatus("Loading components");
            s.show();
            for (int at : {250, 620, 980, 1700}) {
                s.wait(int(std::max<qint64>(0, at - s.elapsed())));
                s.grab().save(QStringLiteral("%1/splash_%2.png").arg(dir).arg(at));
            }
            s.close();
        }
        const QString saved = Theme::instance().currentId();
        Logo::appIcon(256).save(dir + "/app_icon.png");
        auto* steps = new QList<std::function<void()>>;
        auto shot = [&window, dir](const QString& name) { return [&window, dir, name] { window.grab().save(dir + "/" + name + ".png"); }; };
        for (const auto& theme : Theme::instance().themes()) {
            const QString id = theme.id;
            for (const QString& key : MainWindow::pageOrder()) {
                steps->append([&window, id, key] { Theme::instance().setTheme(id); window.go(key, false); });
                steps->append([] {});
                steps->append(shot(id + "_" + key));
            }
        }
        auto* player = window.findChild<AutoplayerPage*>();
        steps->append([&window, player] { Theme::instance().setTheme("midnight"); window.go("autoplayer", false); player->setFullView(true); });
        steps->append(shot("midnight_autoplayer_full"));
        steps->append([] {
            auto& ap = Autoplayer::instance();
            ap.seek(std::min(9, std::max(0, ap.total() - 1)));
            ap.setLoop(std::min(12, std::max(0, ap.total() - 1)), std::min(20, std::max(0, ap.total() - 1)));
        });
        steps->append([] {});
        steps->append(shot("midnight_autoplayer_seek_loop"));
        steps->append([&window] { window.findChild<AutoplayerPage*>()->setFullView(false); });
        steps->append([] {});
        steps->append(shot("midnight_autoplayer_partial"));
        steps->append([&window] { Autoplayer::instance().clearLoop(); Autoplayer::instance().stop(); window.setFocusMode(true); });
        steps->append([] {});
        steps->append(shot("midnight_focus_mode"));
        steps->append([&window] { window.setFocusMode(false); window.palette()->open(); });
        steps->append(shot("midnight_palette"));
        steps->append([&window] { window.palette()->setQuery("loop"); });
        steps->append(shot("midnight_palette_query"));
        steps->append([&window] { window.palette()->close(); emit Bus::instance().editTheme({}); });
        steps->append([] {});
        steps->append(shot("midnight_theme_creator"));
        steps->append([&window] { window.go("dashboard", false); window.findChild<DashboardPage*>()->setCustomizing(true); });
        steps->append(shot("midnight_dashboard_customize"));
        steps->append([&window] { window.findChild<DashboardPage*>()->setCustomizing(false); window.findChild<SheetsPage*>()->setGridView(true); window.go("sheets", false); });
        steps->append(shot("midnight_sheets_grid"));
        steps->append([&window] { auto* s = window.findChild<SheetsPage*>(); s->setGridView(false); s->showTab(1); });
        steps->append(shot("midnight_sheets_details"));
        steps->append([&window] { window.findChild<SheetsPage*>()->showTab(2); });
        steps->append(shot("midnight_sheets_history"));
        steps->append([&window] {
            window.findChild<SheetsPage*>()->showTab(0);
            navigateTo("settings");
            emit Bus::instance().revealSetting("backups");
        });
        steps->append([] {});
        steps->append(shot("midnight_settings_backups"));
        steps->append([&window] { window.findChild<SettingsPage*>()->showCategory("humanizer"); });
        steps->append([] {});
        steps->append(shot("midnight_settings_humanizer"));
        steps->append([&window] { window.findChild<SettingsPage*>()->showCategory("editing"); });
        steps->append([] {});
        steps->append(shot("midnight_settings_editing"));
        steps->append([&window] { window.findChild<SettingsPage*>()->showCategory("playback"); });
        steps->append([] {});
        steps->append(shot("midnight_settings_playback"));
        steps->append([&window] {
            window.tray()->rebuildMenu();
            window.tray()->menu()->popup(window.mapToGlobal(QPoint(window.width() - 320, 80)));
        });
        steps->append([&window, dir] {
            window.tray()->menu()->grab().save(dir + "/tray_menu.png");
            window.tray()->menu()->close();
        });
        steps->append([&window] {
            if (!SheetStore::instance().all().isEmpty()) window.openSheetWindow(SheetStore::instance().all().first().id);
        });
        steps->append([&window, dir] {
            for (auto* w : window.sheetWindows()) { w->grab().save(dir + "/sheet_window.png"); w->close(); }
        });
        steps->append([] { toast("Sheet saved", "save"); notifyInfo("Paused at note 12"); notifyError("That file isn't a piano sheet"); });
        steps->append([] {});
        steps->append(shot("midnight_notifications"));
        steps->append([&window] {
            window.go("viewer", false);
            if (auto* v = qobject_cast<ViewerPage*>(window.page("viewer"))) { v->workspace()->roll()->fit(); v->workspace()->selectNotes({3}, 3); }
        });
        steps->append([] {});
        steps->append(shot("midnight_viewer"));
        steps->append([&window] { if (auto* v = qobject_cast<ViewerPage*>(window.page("viewer"))) v->workspace()->showTab(2); });
        steps->append(shot("midnight_viewer_diagnostics"));
        steps->append([&window] {
            if (auto* v = qobject_cast<ViewerPage*>(window.page("viewer"))) v->workspace()->showTab(0);
            window.go("humanizer", false);
            if (auto* h = window.findChild<HumanizerPage*>()) h->showAutomatic(false);
        });
        steps->append(shot("midnight_humanizer_manual"));
        steps->append([&window] { if (auto* h = window.findChild<HumanizerPage*>()) h->showAutomatic(true); });
        steps->append(shot("midnight_humanizer_auto"));
        steps->append([] { Preferences::instance().setDetailLevel(Preferences::DetailLevel::Expert); });
        steps->append([] {});
        steps->append(shot("midnight_humanizer_auto_expert"));
        steps->append([&window] {
            if (auto* h = window.findChild<HumanizerPage*>()) h->showAutomatic(false);
        });
        steps->append(shot("midnight_humanizer_manual_expert"));
        steps->append([&window] {
            Preferences::instance().setDetailLevel(Preferences::DetailLevel::Basic);
            Autoplayer::instance().setMode(Autoplayer::Mode::Automatic);
            window.go("autoplayer", false);
        });
        steps->append([] {});
        steps->append(shot("midnight_autoplayer_automatic"));
        steps->append([&window] { Autoplayer::instance().setMode(Autoplayer::Mode::Manual); window.setFloatingViewer(true); });
        steps->append([] {});
        for (int layout : {1, 0, 2}) {
            steps->append([&window, layout] { if (auto* f = VisualViewers::pane(window.floatingViewer())) f->setLayoutMode(FloatingSettings::Layout(layout)); });
            steps->append([] {});
            steps->append([&window, dir, layout] {
                if (auto* f = window.floatingViewer()) f->grab().save(QStringLiteral("%1/floating_%2.png").arg(dir).arg(layout));
            });
        }
        steps->append([&window, dir] {
            window.setFloatingViewer(false);
            const auto& ap = Autoplayer::instance();
            QFile f(dir + "/preview.mid");
            if (f.open(QIODevice::WriteOnly)) f.write(Midi::write(ap.sheet(), ap.plan(), ap.sheetName(), 30));
        });
        steps->append([&window, dir] {
            auto* dlg = new MidiImportDialog(dir + "/preview.mid", &window);
            dlg->setAttribute(Qt::WA_DeleteOnClose);
            dlg->show();
            QTimer::singleShot(500, dlg, [dlg, dir] { dlg->grab().save(dir + "/midi_import.png"); dlg->close(); });
        });
        steps->append([] {});
        steps->append([] {});
        auto full = [&window, dir](const QString& page, const QString& name) {
            return [&window, dir, page, name] {
                for (QScrollArea* area : window.findChildren<QScrollArea*>())
                    if (area->isVisible() && area->widget() && area->window() == &window && area->widget()->width() > 500) {
                        area->widget()->grab().save(dir + "/" + name + ".png");
                        break;
                    }
                (void)page;
            };
        };
        steps->append([&window] {
            auto& ap = Autoplayer::instance();
            for (const auto& e : SheetStore::instance().all()) if (e.id != ap.sheetId() && ap.queue().size() < 2) ap.enqueue(e.id);
            Preferences::instance().setSpeedPercent(125);
            if (PresetStore::instance().all().isEmpty()) PresetStore::instance().add(PresetStore::capture("Practice"));
            KeyRepeater r = Preferences::instance().keyRepeater();
            r.enabled = true;
            Preferences::instance().setKeyRepeater(r);
            window.go("autoplayer", false);
        });
        steps->append([] {});
        steps->append(full("autoplayer", "full_autoplayer"));
        steps->append([&window] { window.go("settings", false); });
        steps->append([] {});
        steps->append(full("settings", "full_settings"));
        steps->append([&window] {
            Autoplayer::instance().setMode(Autoplayer::Mode::Automatic);
            window.go("viewer", false);
            if (auto* page = qobject_cast<ViewerPage*>(window.page("viewer"))) {
                NoteWorkspace* v = page->workspace();
                v->roll()->fit();
                v->setEditing(true);
                v->selectNotes({0, 1, 2, 3}, 0);
                v->setLabel("Intro", "Intro");
                v->setEditing(false);
                v->selectNotes({5}, 5);
            }
        });
        steps->append([] {});
        steps->append(shot("midnight_viewer_editing"));
        steps->append([&window] {
            window.setProperty("shotSize", window.size());
            window.resize(1640, 980);
            if (auto* page = qobject_cast<ViewerPage*>(window.page("viewer"))) { page->workspace()->setEditing(true); page->workspace()->selectNotes({}, -1); }
        });
        steps->append([] {});
        steps->append(shot("wide_viewer_edit_none"));
        steps->append([&window] { if (auto* page = qobject_cast<ViewerPage*>(window.page("viewer"))) page->workspace()->selectNotes({5}, 5); });
        steps->append([] {});
        steps->append(shot("wide_viewer_edit_selected"));
        steps->append([&window] {
            window.go("autoplayer", false);
        });
        steps->append([] {});
        steps->append(shot("wide_autoplayer"));
        steps->append([&window] {
            if (auto* page = qobject_cast<ViewerPage*>(window.page("viewer"))) page->workspace()->setEditing(false);
            window.resize(window.property("shotSize").toSize());
        });
        steps->append([] {});
        steps->append([&window] {
            window.go("sheets", false);
            if (auto* s = window.findChild<SheetsPage*>()) {
                s->editNote(Autoplayer::instance().sheetId(), 4);
                if (s->visualEditor()) { s->visualEditor()->roll()->fit(); s->visualEditor()->selectNotes({4, 5}, 4); }
            }
        });
        steps->append([] {});
        steps->append([] {});
        steps->append([] {});
        steps->append(full("sheets", "full_sheets_visual"));
        steps->append([&window] { if (auto* s = window.findChild<SheetsPage*>()) s->setVisualMode(false); });
        steps->append([] {});
        steps->append(shot("midnight_sheets_editing"));
        steps->append([&window] {
            if (auto* s = window.findChild<SheetsPage*>()) s->cancelEdit();
            Preferences::instance().setDetailLevel(Preferences::DetailLevel::Expert);
            window.go("humanizer", false);
            if (auto* h = window.findChild<HumanizerPage*>()) h->showAutomatic(true);
        });
        steps->append([] {});
        steps->append(full("humanizer", "full_humanizer_expert"));
        steps->append([&window] { if (auto* h = window.findChild<HumanizerPage*>()) h->showAutomatic(false); });
        steps->append([] {});
        steps->append(full("humanizer", "full_humanizer_manual_expert"));
        steps->append([&window] { if (auto* h = window.findChild<HumanizerPage*>()) h->showNatural(); });
        steps->append([] {});
        steps->append(shot("midnight_humanizer_natural"));
        steps->append([&window] { if (auto* h = window.findChild<HumanizerPage*>()) h->showAutomatic(false); navigateTo("settings"); window.findChild<SettingsPage*>()->showCategory("viewer"); emit Bus::instance().revealSetting("floaters"); });
        steps->append([] {});
        steps->append(shot("midnight_settings_floaters"));
        steps->append([&window] { window.go("humanizer", false); if (auto* h = window.findChild<HumanizerPage*>()) h->showNaturalMode(); });
        steps->append([] {});
        steps->append(full("humanizer", "full_humanizer_natural_mode"));
        steps->append([&window] {
            auto& ap = Autoplayer::instance();
            ap.setMode(Autoplayer::Mode::Natural);
            ap.allowSelfTarget = true;
            window.go("autoplayer", false);
            ap.start();
            auto& kl = KeyListener::instance();
            for (int i = 0; i < 3 && i < ap.total(); ++i)
                for (const Notation::Step& st : ap.sheet().events[i].steps) {
                    QList<QPair<quint32, quint32>> keys;
                    for (const QChar c : st.keys) {
                        if (c.isLetter()) keys << qMakePair(quint32(c.toUpper().unicode()), quint32(c.isUpper() ? NaturalInput::Shift : 0));
                        else if (c.isDigit()) keys << qMakePair(quint32(c.unicode()), 0u);
                    }
                    for (const auto& [vk, mods] : keys) emit kl.pressed(vk, false, mods, KeyListener::nowMs());
                    for (const auto& [vk, mods] : keys) emit kl.released(vk);
                }
        });
        steps->append([] {});
        steps->append([] {
            auto& ap = Autoplayer::instance();
            const QString next = ap.sheet().events.value(ap.position()).display();
            const quint32 vk = next.contains(QLatin1Char('z'), Qt::CaseInsensitive) ? 'X' : 'Z';
            emit KeyListener::instance().pressed(vk, false, 0, KeyListener::nowMs());
            emit KeyListener::instance().released(vk);
        });
        steps->append([] {});
        steps->append([] {});
        steps->append(shot("midnight_autoplayer_natural"));
        steps->append([] {
            auto& ap = Autoplayer::instance();
            ap.stop();
            ap.allowSelfTarget = false;
            ap.setMode(Autoplayer::Mode::Manual);
        });
        steps->append([] { Preferences::instance().setDetailLevel(Preferences::DetailLevel::Basic); });
        steps->append([] {
            Autoplayer::instance().setMode(Autoplayer::Mode::Manual);
            Preferences::instance().setSpeedPercent(100);
            Preferences::instance().setKeyRepeater(KeyRepeater{});
        });
        steps->append([&window] {
            window.go("dashboard", false);
            if (auto* d = window.findChild<DashboardPage*>()) d->setCustomizing(true);
        });
        steps->append([] {});
        steps->append([] {});
        steps->append(shot("midnight_dashboard_arranging"));
        steps->append([&window] { if (auto* d = window.findChild<DashboardPage*>()) d->setCustomizing(false); window.go("library", false); });
        steps->append([] {});
        steps->append(full("library", "full_library"));
        steps->append([&window, dir] {
            auto* guide = new NotationGuideDialog(&window);
            guide->setAttribute(Qt::WA_DeleteOnClose);
            guide->show();
            QTimer::singleShot(400, guide, [guide, dir] { guide->grab().save(dir + "/notation_guide.png"); guide->close(); });
        });
        steps->append([] {});
        steps->append([] {});
        steps->append([&window] {
            Preferences::instance().setAlwaysOnTop(true);
            auto* m = new Menu(&window);
            m->setObjectName("probeMenu");
            m->add("Load into Autoplayer", "play", {}, [] {});
            auto* sub = new Menu(m);
            sub->setObjectName("probeSub");
            sub->setTitle("Collections");
            sub->add("Practice", "check", {}, [] {}, false, true);
            sub->add("Classical", {}, {}, [] {}, false, true);
            m->addMenu(sub);
            m->add("Delete…", "trash", {}, [] {}, true);
            QTimer::singleShot(0, m, [m, &window] { m->exec(window.mapToGlobal(QPoint(300, 200))); });
        });
        steps->append([&window] {
            if (auto* m = window.findChild<Menu*>("probeMenu")) {
                auto* sub = m->findChild<Menu*>("probeSub");
                const QPointF at = m->actionGeometry(sub->menuAction()).center();
                QMouseEvent move(QEvent::MouseMove, at, m->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(m, &move);
            }
        });
        steps->append([] {});
        steps->append([] {});
        steps->append([&window, dir] {
            auto* m = window.findChild<Menu*>("probeMenu");
            auto* sub = m ? m->findChild<Menu*>("probeSub") : nullptr;
            const QRect area(window.mapToGlobal(QPoint(280, 180)), QSize(560, 260));
            QGuiApplication::primaryScreen()->grabWindow(0, area.x(), area.y(), area.width(), area.height()).save(dir + "/submenu_screen.png");
            QFile f(dir + "/submenu_state.txt");
            if (f.open(QIODevice::WriteOnly) && sub)
                f.write(QStringLiteral("sub visible=%1 geom=%2,%3 %4x%5 opacity=%6 flags=%7\n").arg(sub->isVisible()).arg(sub->x()).arg(sub->y())
                            .arg(sub->width()).arg(sub->height()).arg(sub->windowOpacity()).arg(int(sub->windowFlags()), 0, 16).toUtf8());
            if (m) { m->close(); m->deleteLater(); }
            Preferences::instance().setAlwaysOnTop(false);
        });
        steps->append([&window] { window.go("statistics", false); });
        steps->append([] {});
        steps->append(full("statistics", "full_statistics"));
        steps->append([&window] {
            window.go("settings", false);
            if (auto* s = window.findChild<SettingsPage*>()) s->showCategory("configs");
        });
        steps->append([] {});
        steps->append(full("settings", "full_settings_configs"));
        steps->append([&window] {
            if (auto* s = window.findChild<SettingsPage*>()) s->showCategory("all");
            Preferences::instance().setAutoSave(false);
            window.go("viewer", false);
            if (auto* page = qobject_cast<ViewerPage*>(window.page("viewer"))) {
                NoteWorkspace* v = page->workspace();
                v->setEditing(true);
                v->selectNotes({1}, 1);
                v->transposeSelection(1);
            }
        });
        steps->append([] {});
        steps->append(shot("midnight_viewer_savebar"));
        steps->append([&window] {
            if (auto* page = qobject_cast<ViewerPage*>(window.page("viewer"))) {
                page->workspace()->askLeave = [] { return 1; };
                page->workspace()->setEditing(false);
                page->workspace()->askLeave = {};
            }
            Preferences::instance().setAutoSave(true);
            window.go("collections", false);
            if (auto* c = window.findChild<CollectionsPage*>()) c->setQuery("a");
        });
        steps->append([] {});
        steps->append(shot("midnight_collections_search"));
        steps->append([&window] {
            if (auto* c = window.findChild<CollectionsPage*>()) c->setQuery({});
            window.resize(940, 640);
            window.go("autoplayer", false);
        });
        steps->append([] {});
        steps->append(shot("narrow_autoplayer"));
        steps->append([saved] { Theme::instance().setTheme(saved); QApplication::quit(); });
        auto* timer = new QTimer(&app);
        QObject::connect(timer, &QTimer::timeout, [steps, timer] {
            if (steps->isEmpty()) { timer->stop(); return; }
            steps->takeFirst()();
        });
        timer->start(350);
    }
    return QApplication::exec();
}
