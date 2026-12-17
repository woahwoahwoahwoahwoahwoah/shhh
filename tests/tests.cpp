// shhh test suite: notation parser, key bindings, persistence, .txt import,
// real keyboard input through the global hook, and the UI pages.
// Runs against a throwaway data folder (SHHH_DATA_DIR); never touches user data.
#include "core/Autoplayer.h"
#include "core/SheetCatalog.h"
#include "core/Configurations.h"
#include "core/SheetAnalysis.h"
#include "core/WorkspaceStore.h"
#include "ui/viewer/ViewerStyle.h"
#include "ui/viewer/ActivityTimeline.h"
#include "core/SheetDocument.h"
#include "ui/AppShortcuts.h"
#include "core/Presets.h"
#include "core/NoteEdit.h"
#include "core/Input.h"
#include "core/Keys.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/SheetStore.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/DesktopNotice.h"
#include "ui/components/Controls.h"
#include "ui/pages/Pages.h"
#include "ui/pages/ThemeEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/components/ColorPicker.h"
#include "ui/components/Feedback.h"
#include "ui/shell/MainWindow.h"
#include "ui/shell/CommandPalette.h"
#include "ui/shell/SheetWindow.h"
#include "core/Backups.h"
#include "core/DelayPattern.h"
#include "core/DelayProfiles.h"
#include "core/Humanizer.h"
#include "core/Midi.h"
#include "core/Timing.h"
#include "ui/library/MidiImportDialog.h"
#include "ui/viewer/FloatingViewer.h"
#include "ui/viewer/PianoKeyboard.h"
#include "ui/viewer/ViewerStyle.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/RollView.h"
#include "ui/viewer/NoteWorkspace.h"
#include "core/Bus.h"
#include "ui/library/LibraryWidgets.h"
#include "core/Collections.h"
#include "core/Extensions.h"
#include "core/PlaybackHistory.h"
#include "core/Recovery.h"
#include "ui/shell/Splash.h"
#include "ui/shell/Sidebar.h"
#include "ui/shell/TopBar.h"
#include "ui/shell/Tray.h"
#include "ui/components/Feedback.h"
#include "ui/components/Pager.h"
#include "ui/components/QueuePanel.h"
#include <QRandomGenerator>
#include <QCursor>
#include <QSizeGrip>
#include "ui/viewer/SessionFloaters.h"
#include "ui/transcribe/TranscribePage.h"
#include "ui/transcribe/MidiImporterPage.h"
#include "core/SheetText.h"
#include "ui/components/SheetPitch.h"
#include <QShortcut>
#include <QWidgetAction>

#include <QApplication>
#include <QClipboard>
#include <QScrollArea>
#include <QScrollBar>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QMouseEvent>
#include <QDropEvent>
#include <QMessageBox>
#include <QMimeData>
#include <QScreen>
#include <QWindow>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextLayout>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

static int g_failed = 0, g_passed = 0;
#define CHECK(cond) check((cond), #cond, __LINE__)
#define CHECK_EQ(a, b) checkEq((a), (b), #a, #b, __LINE__)

static void check(bool ok, const char* what, int line) {
    if (ok) { ++g_passed; return; }
    ++g_failed;
    std::printf("  FAIL line %d: %s\n", line, what);
}
template <typename A, typename B>
static void checkEq(const A& a, const B& b, const char* wa, const char* wb, int line) {
    if (a == b) { ++g_passed; return; }
    ++g_failed;
    std::printf("  FAIL line %d: %s == %s  (got \"%s\" vs \"%s\")\n", line, wa, wb,
                qPrintable(QVariant::fromValue(a).toString()), qPrintable(QVariant::fromValue(b).toString()));
}
static void section(const char* name) { std::printf("[%s]\n", name); }

static void wait(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); // as the real event loop would
    }
}

// Foreground color the highlighter gave the character at `pos` (invalid if none).
static QColor formatColor(QPlainTextEdit* e, int pos) {
    const QTextBlock b = e->document()->findBlock(pos);
    for (const auto& r : b.layout()->formats())
        if (pos - b.position() >= r.start && pos - b.position() < r.start + r.length) return r.format.foreground().color();
    return QColor();
}

static QStringList eventTexts(const Notation::Sheet& s) {
    QStringList out;
    for (const auto& e : s.events) out << e.display();
    return out;
}

// ------------------------------------------------------------------ parser
static void testParser() {
    section("notation parser");
    using namespace Notation;
    CHECK_EQ(keyCount(), 61);
    CHECK_EQ(eventTexts(parse("a s d")), (QStringList{"a", "s", "d"}));
    CHECK_EQ(eventTexts(parse("asd")), (QStringList{"a", "s", "d"})); // spacing doesn't matter
    // The classic default sheet: "[req] y [qo] d"
    CHECK_EQ(eventTexts(parse("[req] y [qo] d")), (QStringList{"[req]", "y", "[qo]", "d"}));
    CHECK_EQ(eventTexts(parse("| t - y |\n\n u")), (QStringList{"t", "y", "u"}));
    CHECK_EQ(eventTexts(parse("[t u\n o]")), (QStringList{"[tuo]"})); // whitespace inside chords
    CHECK_EQ(eventTexts(parse("[aas]")), (QStringList{"[as]"})); // duplicate keys collapse

    const Sheet run = parse("{t[uo] p}");
    CHECK_EQ(run.events.size(), 1);
    CHECK(run.events[0].run);
    CHECK_EQ(run.events[0].steps.size(), 3);
    CHECK_EQ(run.events[0].steps[1].keys, QString("uo"));
    CHECK_EQ(run.events[0].steps[2].index, 2);
    CHECK_EQ(run.events[0].display(), QString("{t[uo]p}"));
    CHECK_EQ(run.noteCount, 4);

    const Sheet black = parse("T $ * ! (");
    CHECK_EQ(black.events.size(), 5);
    CHECK(needsShift('T') && needsShift('$') && !needsShift('t') && !needsShift('1'));

    CHECK_EQ(eventTexts(parse("# title line with letters\nt\n  # indented comment\ny")), (QStringList{"t", "y"}));
    const Sheet hashMid = parse("a#b");
    CHECK_EQ(eventTexts(hashMid), (QStringList{"a", "b"}));
    CHECK_EQ(hashMid.warningCount(), 1);

    const Sheet unclosed = parse("[ab");
    CHECK_EQ(unclosed.errorCount(), 1);
    CHECK_EQ(eventTexts(unclosed), (QStringList{"a", "b"})); // recovers
    CHECK(!unclosed.playable());

    const Sheet stray = parse("a\n  ]");
    CHECK_EQ(stray.errorCount(), 1);
    CHECK_EQ(stray.issues[0].line, 2);
    CHECK_EQ(stray.issues[0].column, 3);

    CHECK_EQ(parse("{a{b}}").errorCount() > 0, true);
    CHECK_EQ(parse("[a{b]").errorCount() > 0, true);
    CHECK_EQ(parse("{a[b}").errorCount() > 0, true);
    const Sheet empty = parse("[] {}");
    CHECK_EQ(empty.events.size(), 0);
    CHECK_EQ(empty.warningCount(), 2);
    CHECK_EQ(empty.errorCount(), 0);
    const Sheet junk = parse("t/y");
    CHECK_EQ(eventTexts(junk), (QStringList{"t", "y"}));
    CHECK_EQ(junk.warningCount(), 1);
    CHECK(parse(QString(500, QChar('/'))).issues.size() <= 201); // issue list is capped

    int dropped = -1;
    CHECK_EQ(eventTexts(transpose(parse("t [tu] {ty}"), 1, &dropped)), (QStringList{"T", "[Ti]", "{TY}"}));
    CHECK_EQ(dropped, 0);
    const Sheet edge = transpose(parse("m 1 [1m]"), 1, &dropped);
    CHECK_EQ(eventTexts(edge), (QStringList{"!", "!"}));
    CHECK_EQ(dropped, 2);
    CHECK_EQ(eventTexts(transpose(parse("1"), -1, &dropped)), QStringList{});
    CHECK_EQ(eventTexts(transpose(parse("q"), 0, &dropped)), (QStringList{"q"}));
}

// ------------------------------------------------------------- syntax
static QString kinds(const QString& text) {
    // One letter per character: n note, [ ] square delim / s square note, { } curly delim / c curly note,
    // 1-5 dash level, a-e bar level, _ space, ? unknown, ! invalid
    QString out;
    const auto syntax = Notation::parse(text).syntax;
    for (int i = 0; i < syntax.size(); ++i) {
        using S = Notation::Syntax;
        const S k = syntax[i];
        const int v = int(k);
        if (k >= S::Dash1 && k <= S::Dash5) out += QChar('1' + v - int(S::Dash1));
        else if (k >= S::Bar1 && k <= S::Bar5) out += QChar('a' + v - int(S::Bar1));
        else switch (k) {
            case S::Space: out += '_'; break;
            case S::Note: out += 'n'; break;
            case S::SquareDelim: out += text[i]; break;   // the bracket itself
            case S::SquareNote: out += 's'; break;
            case S::CurlyDelim: out += text[i]; break;
            case S::CurlyNote: out += 'c'; break;
            case S::Unknown: out += '?'; break;
            case S::Invalid: out += '!'; break;
            default: out += '#';
        }
    }
    return out;
}

static void testSyntax() {
    section("syntax recognition and cleaning");
    using namespace Notation;
    CHECK_EQ(kinds("[123] {456}"), QString("[sss]_{ccc}"));     // a space separates the two groups
    CHECK_EQ(kinds("t[y]u"), QString("n[s]n"));
    CHECK_EQ(kinds("{t[yu]i}"), QString("{c[ss]c}"));          // a chord inside a run keeps square colors
    CHECK_EQ(kinds("- - - -"), QString("1_1_1_1"));            // four separate single dashes
    CHECK_EQ(kinds("----"), QString("4444"));                   // one run of four
    CHECK_EQ(kinds("-- ---"), QString("22_333"));
    CHECK_EQ(kinds("-------"), QString("5555555"));             // capped at the darkest level
    CHECK_EQ(kinds("| || |||||"), QString("a_bb_eeeee"));
    CHECK_EQ(kinds("t#&=y"), QString("n???n"));                 // unregistered characters
    CHECK_EQ(kinds("F"), QString("?"));                         // not a key of the layout
    CHECK_EQ(kinds("[ab"), QString("!nn"));                     // unclosed bracket, notes recover
    CHECK_EQ(kinds("a]"), QString("n!"));
    CHECK_EQ(kinds("[t\nu]"), QString("[s_s]"));               // chords may span lines
    CHECK(kinds("# note\nt").startsWith("??????") && kinds("# note\nt").endsWith("n")); // legacy comment line: unregistered

    int removed = -1;
    CHECK_EQ(sanitize("123#456&789=", &removed), QString("123456789"));
    CHECK_EQ(removed, 3);
    const QString valid = "[tu] -- || {io}\n\n   y |\t-";
    CHECK_EQ(sanitize(valid, &removed), valid);                // valid notation untouched
    CHECK_EQ(removed, 0);
    CHECK_EQ(sanitize("# Title words\nt y", &removed), QString("\nt y")); // legacy comment line removed, break kept
    CHECK_EQ(sanitize("[ab", &removed), QString("[ab"));        // registered delimiters are never removed
    CHECK_EQ(sanitize("t F y", &removed), QString("t  y"));
    // The cleaner and the coloring agree on every character.
    const QString mixed = "a#[b&]{c=}-|x?";
    const Sheet parsed = parse(mixed);
    QString expected;
    for (int i = 0; i < mixed.size(); ++i) if (parsed.syntax[i] != Syntax::Unknown) expected += mixed[i];
    CHECK_EQ(sanitize(mixed), expected);
    for (QChar c : sanitize(mixed)) CHECK(isRegistered(c));
}

// -------------------------------------------------------------------- keys
static QVariant onDisk(const char* key) {
    QSettings disk(QDir(Paths::dataDir()).filePath("settings.ini"), QSettings::IniFormat);
    return disk.value(key);
}

static void testKeys() {
    section("key bindings, targeting and pitch preferences");
    using A = Preferences::Action;
    CHECK_EQ(Keys::name(Keys::kDefaultTrigger), QString("="));
    CHECK_EQ(Keys::name(0x70), QString("F1"));
    CHECK(Keys::validate(Keys::kDefaultTrigger).isEmpty());
    CHECK(!Keys::validate('A').isEmpty());      // note key
    CHECK(!Keys::validate('7').isEmpty());      // note key
    CHECK(!Keys::validate(0x10).isEmpty());     // Shift
    CHECK(!Keys::validate(0x1B).isEmpty());     // Esc

    auto& p = Preferences::instance();
    CHECK(p.keys(A::Trigger) == (QList<quint32>{Keys::kDefaultTrigger, Keys::kMinus})); // defaults '=' and '-'
    CHECK(p.keys(A::Restart) == QList<quint32>{Keys::kDefaultRestart}); // default '\''
    CHECK(p.keys(A::Repeat) == QList<quint32>{Keys::kRepeat} && p.keys(A::Previous) == QList<quint32>{Keys::kPrevious}
          && p.keys(A::Pause) == QList<quint32>{Keys::kPause});           // [ ] and backslash
    CHECK(!p.addKey(A::Trigger, Keys::kRepeat).isEmpty());          // already the repeat key
    CHECK(p.playbackMode() == Preferences::PlaybackMode::Automatic);   // Automatic is the default (listed first)
    CHECK(Preferences::modeIndex(Preferences::PlaybackMode::Automatic) == 0 && Preferences::modeIndex(Preferences::PlaybackMode::Manual) == 1
          && Preferences::modeIndex(Preferences::PlaybackMode::Natural) == 2 && Preferences::modeAt(1) == Preferences::PlaybackMode::Manual);
    p.setPlaybackMode(Preferences::PlaybackMode::Manual);               // the checks below were written in Manual
    CHECK(p.removeKey(A::Trigger, 1).isEmpty());                   // the rest of this test starts from '=' alone
    CHECK(p.targetMode() == Preferences::TargetMode::SystemWide);       // default
    CHECK(p.octave() == 0 && p.transpose() == 0);

    CHECK(!p.addKey(A::Trigger, 'Q').isEmpty());                  // invalid
    CHECK(!p.addKey(A::Trigger, Keys::kDefaultTrigger).isEmpty()); // duplicate
    CHECK(!p.addKey(A::Trigger, Keys::kDefaultRestart).isEmpty()); // used by Restart
    CHECK(p.addKey(A::Trigger, 0x75).isEmpty());                   // F6
    CHECK(p.keys(A::Trigger) == (QList<quint32>{0xBB, 0x75}));
    CHECK(p.isTrigger(0xBB) && p.isTrigger(0x75));
    CHECK_EQ(p.keyNames(A::Trigger), QString("= or F6"));
    CHECK(!p.addKey(A::Restart, 0x75).isEmpty());                  // used by Trigger
    CHECK(p.addKey(A::Restart, 0x76).isEmpty());                   // F7
    CHECK(p.replaceKey(A::Restart, 1, 0x77).isEmpty());            // F7 -> F8
    CHECK(!p.replaceKey(A::Restart, 1, 0x75).isEmpty());           // conflict
    CHECK(p.isRestart(0x77) && !p.isRestart(0x76));
    CHECK_EQ(onDisk("keys/triggerList").toString(), QString("187,117"));
    CHECK_EQ(onDisk("keys/restartList").toString(), QString("222,119"));
    CHECK(p.removeKey(A::Trigger, 0).isEmpty());
    CHECK(p.keys(A::Trigger) == QList<quint32>{0x75});
    CHECK(!p.removeKey(A::Trigger, 0).isEmpty());                  // the last trigger key stays
    CHECK(p.removeKey(A::Restart, 1).isEmpty());
    CHECK(p.replaceKey(A::Trigger, 0, Keys::kDefaultTrigger).isEmpty());
    CHECK(p.keys(A::Trigger) == QList<quint32>{0xBB} && p.keys(A::Restart) == QList<quint32>{0xDE});
    // At most three keys per action, counted separately for Trigger and Restart.
    CHECK_EQ(Preferences::kMaxKeys, 3);
    CHECK(p.addKey(A::Trigger, 0x75).isEmpty() && p.addKey(A::Trigger, 0x78).isEmpty());   // F6, F9
    CHECK(!p.addKey(A::Trigger, 0x79).isEmpty());                    // a fourth is refused
    CHECK_EQ(p.keys(A::Trigger).size(), 3);
    CHECK(p.addKey(A::Restart, 0x76).isEmpty() && p.addKey(A::Restart, 0x77).isEmpty());   // F7, F8
    CHECK(!p.addKey(A::Restart, 0x7A).isEmpty());
    CHECK_EQ(p.keys(A::Restart).size(), 3);
    CHECK(p.replaceKey(A::Trigger, 2, 0x79).isEmpty());              // changing one at the limit is fine
    CHECK(p.removeKey(A::Trigger, 2).isEmpty() && p.removeKey(A::Trigger, 1).isEmpty());
    CHECK(p.removeKey(A::Restart, 2).isEmpty() && p.removeKey(A::Restart, 1).isEmpty());
    CHECK(p.keys(A::Trigger) == QList<quint32>{0xBB} && p.keys(A::Restart) == QList<quint32>{0xDE});
    CHECK(p.closeToTray() && p.confirmExit());                       // window defaults

    p.setOctave(7);
    CHECK_EQ(p.octave(), 4);                                       // clamped to +4
    p.setOctave(-9);
    CHECK_EQ(p.octave(), -4);                                      // clamped to -4
    p.setTranspose(30);
    CHECK_EQ(p.transpose(), 24);
    CHECK_EQ(p.pitchShift(), 24 - 48);
    CHECK_EQ(onDisk("pitch/octave").toInt(), -4);
    CHECK_EQ(onDisk("pitch/transpose").toInt(), 24);
    p.setOctave(0);
    p.setTranspose(0);
    p.setTargetMode(Preferences::TargetMode::Window);
    CHECK_EQ(onDisk("target/mode").toString(), QString("window"));
    p.setTargetMode(Preferences::TargetMode::SystemWide);
}

// ------------------------------------------------------------ sheet store
static void writeFile(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(bytes);
}

static void testStore(const QString& tmp) {
    section("sheet library and .txt import");
    auto& store = SheetStore::instance();
    CHECK_EQ(store.all().size(), 1); // seeded example
    CHECK(Notation::parse(store.all().first().text).playable());

    QString err;
    const QString id = store.create("Test song", "t y u", &err);
    CHECK(!id.isEmpty());
    CHECK(store.update(id, "Test song", "[tu] y", &err));
    CHECK(store.rename(id, "Renamed song", &err));
    CHECK(store.create("   ", "t", &err).isEmpty()); // blank name rejected
    store.reload();                                    // read back from disk
    const SheetEntry* e = store.find(id);
    CHECK(e && e->name == "Renamed song" && e->text == "[tu] y");
    CHECK_EQ(store.uniqueName("Renamed song"), QString("Renamed song (2)"));
    CHECK(store.remove(id));
    CHECK(store.find(id) == nullptr);
    store.reload();
    CHECK(store.find(id) == nullptr);

    QString name, text;
    writeFile(tmp + "/Moonlight Sonata.txt", "[tu] o\r\n{tuo}\r\n");
    CHECK(SheetStore::readText(tmp + "/Moonlight Sonata.txt", &name, &text, &err));
    CHECK_EQ(name, QString("Moonlight Sonata"));
    CHECK_EQ(text, QString("[tu] o\n{tuo}\n"));
    writeFile(tmp + "/bom.txt", "\xEF\xBB\xBFt y");
    CHECK(SheetStore::readText(tmp + "/bom.txt", &name, &text, &err) && text == "t y");
    writeFile(tmp + "/utf16.txt", QByteArray("\xFF\xFE", 2) + QByteArray("t\0 \0y\0", 6));
    CHECK(SheetStore::readText(tmp + "/utf16.txt", &name, &text, &err) && text == "t y");
    writeFile(tmp + "/empty.txt", "  \n ");
    CHECK(!SheetStore::readText(tmp + "/empty.txt", &name, &text, &err));
    writeFile(tmp + "/binary.txt", QByteArray("t\0y\x01\x02", 5));
    CHECK(!SheetStore::readText(tmp + "/binary.txt", &name, &text, &err));
    writeFile(tmp + "/ansi.txt", "t \xE9 y");                 // non-UTF-8 falls back to the ANSI code page
    CHECK(SheetStore::readText(tmp + "/ansi.txt", &name, &text, &err) && text.startsWith("t ") && text.endsWith(" y"));
    writeFile(tmp + "/song.json", "t y");
    CHECK(!SheetStore::readText(tmp + "/song.json", &name, &text, &err));
    writeFile(tmp + "/huge.txt", QByteArray(SheetStore::kMaxBytes + 1, 't'));
    CHECK(!SheetStore::readText(tmp + "/huge.txt", &name, &text, &err));
    CHECK(!SheetStore::readText(tmp + "/missing.txt", &name, &text, &err));
    int removed = 0;
    writeFile(tmp + "/dirty.txt", "123#456&789=\n[tu]");     // imported text is cleaned
    CHECK(SheetStore::readText(tmp + "/dirty.txt", &name, &text, &err, &removed));
    CHECK(text == "123456789\n[tu]" && removed == 3);
    writeFile(tmp + "/only-text.txt", "&&&");
    CHECK(!SheetStore::readText(tmp + "/only-text.txt", &name, &text, &err));
    // Saving cleans too.
    const QString cid = store.create("Cleaned on save", "t#y&", &err);
    CHECK(store.find(cid) && store.find(cid)->text == "ty");
    store.remove(cid);
    // A sheet saved by an older version with unsupported text is cleaned (and rewritten) on load.
    writeFile(QDir(Paths::sheetsDir()).filePath("legacy01.json"),
              R"({"name":"Legacy","text":"# old comment\nt=y","created":"2026-01-01T00:00:00","modified":"2026-01-01T00:00:00"})");
    store.reload();
    const SheetEntry* legacy = store.find("legacy01");
    CHECK(legacy && legacy->text == "\nty");
    CHECK(store.takeCleanedOnLoad() == QStringList{"Legacy"});
    store.reload();
    const QStringList again = store.takeCleanedOnLoad();
    CHECK(again.isEmpty());                                    // written back: cleaned only once
    if (!again.isEmpty()) {
        std::printf("    cleaned again: %s\n", qPrintable(again.join(",")));
        for (const auto& e : store.all()) std::printf("    %s: %s\n", qPrintable(e.name), qPrintable(e.text.toUtf8().toPercentEncoding()));
    }
    store.remove("legacy01");
}


// ---------------------------------------------------------- playback profiles
static void testProfiles() {
    section("playback profiles and startup preferences");
    auto& p = Preferences::instance();
    const auto all = p.profiles();
    CHECK(all.size() >= 3 && all[0].name == "Normal" && all[1].name == "Slow" && all[2].name == "Fast");
    CHECK(p.activeProfileId() == "normal" && p.holdMs() == 30 && p.repeat() == 1 && p.runSpacingMs() == 100);
    p.setActiveProfile("slow");
    CHECK(p.holdMs() == 60 && p.runSpacingMs() == 170);
    CHECK_EQ(onDisk("profiles/active").toString(), QString("slow"));
    // Changing a built-in profile makes a "Custom" copy; the built-in stays as shipped.
    p.setHoldMs(90);
    CHECK(p.activeProfile().name == "Custom" && !p.activeProfile().builtin && p.holdMs() == 90 && p.runSpacingMs() == 170);
    for (const auto& pr : p.profiles()) if (pr.id == "slow") CHECK(pr.holdMs == 60);
    const QString custom = p.activeProfileId();
    PlaybackProfile edited = p.activeProfile();
    edited.name = "Practice";
    edited.runSpacingMs = 5000;                                   // clamped
    QString err;
    CHECK(p.updateProfile(edited, &err));
    CHECK(p.activeProfile().name == "Practice" && p.runSpacingMs() == 1000);
    edited.name = "normal";                                       // names are unique
    CHECK(!p.updateProfile(edited, &err) && !err.isEmpty());
    PlaybackProfile builtin = p.profiles().first();
    CHECK(!p.updateProfile(builtin, &err));                       // built-ins can't be edited
    const QString dup = p.createProfile(p.uniqueProfileName("Practice"), p.activeProfile());
    bool found = false;
    for (const auto& pr : p.profiles()) found |= pr.id == dup && pr.name == "Practice 2";
    CHECK(found);
    CHECK(p.removeProfile(dup) && p.removeProfile(custom));
    CHECK(p.activeProfileId() == "normal");                       // removing the active one falls back
    CHECK(!p.removeProfile("normal"));
    // Startup
    CHECK(p.startPage() == "dashboard" && p.reopenLastSheet() && p.autoSave());
    p.setStartPage("bogus");
    CHECK(p.startPage() == "dashboard");
    p.setStartPage("sheets");
    CHECK_EQ(onDisk("startup/page").toString(), QString("sheets"));
    p.setStartPage("dashboard");
}

// ------------------------------------------- library: details, versions, import
static void testLibrary(const QString& tmp) {
    section("library: favorites, details, versions, import/export, collections");
    auto& store = SheetStore::instance();
    QString err;
    const QString id = store.create("Library test", "t y u", &err);
    CHECK(!id.isEmpty());
    CHECK(store.setFavorite(id, true) && store.find(id)->favorite);
    SheetMeta meta{"Library test", "A short piece", "  Ludwig  ", {"Classical", " practice ", "classical", ""}};
    CHECK(store.setMeta(id, meta, &err));
    store.reload();
    const SheetEntry* e = store.find(id);
    CHECK(e && e->favorite && e->description == "A short piece" && e->author == "Ludwig");
    CHECK(e && e->tags == (QStringList{"Classical", "practice"}));  // trimmed, de-duplicated
    CHECK(e && e->text == "t y u");                                // details never touch the notation
    // Thumbnails are stored as a small PNG next to the library.
    QImage img(800, 400, QImage::Format_RGB32);
    img.fill(Qt::darkCyan);
    img.save(tmp + "/thumb.png");
    CHECK(store.setThumbnail(id, tmp + "/thumb.png", &err));
    CHECK(!store.find(id)->thumbnail.isEmpty() && QImage(store.find(id)->thumbnail).width() <= 320);
    CHECK(!store.setThumbnail(id, tmp + "/missing.png", &err));
    CHECK(store.clearThumbnail(id) && store.find(id)->thumbnail.isEmpty());

    // Versions: each real change keeps the previous text; unchanged saves add nothing.
    CHECK(store.versions(id).isEmpty());
    CHECK(store.update(id, "Library test", "t y u i", &err));
    CHECK_EQ(store.versions(id).size(), 1);
    CHECK_EQ(store.versions(id).first().text, QString("t y u"));
    CHECK(store.update(id, "Library test", "t y u i", &err));      // no change
    CHECK_EQ(store.versions(id).size(), 1);
    CHECK(store.update(id, "Library test", "t y u i o", &err));    // within the gap: same snapshot
    CHECK_EQ(store.versions(id).size(), 1);
    CHECK(store.saveVersion(id, "Kept by you"));
    CHECK_EQ(store.versions(id).size(), 2);
    const QString oldest = store.versions(id).last().id;
    CHECK(store.restoreVersion(id, oldest, &err));
    CHECK_EQ(store.find(id)->text, QString("t y u"));
    bool keptCurrent = false;
    for (const auto& v : store.versions(id)) keptCurrent |= v.text == "t y u i o" && v.label == "Before restoring";
    CHECK(keptCurrent);                                             // nothing lost by restoring
    CHECK(!store.restoreVersion(id, "nope", &err));

    // Import: several files at once, validated, never replacing an existing sheet.
    writeFile(tmp + "/Library test.txt", "a s d");
    writeFile(tmp + "/Second.txt", "[tu]#\n");
    writeFile(tmp + "/notes.json", R"({"format":"shhh-sheet","version":1,"name":"From JSON","text":"q w e","author":"Me","tags":["x"]})");
    writeFile(tmp + "/broken.json", "{nope");
    writeFile(tmp + "/picture.png", "png");
    writeFile(tmp + "/letters.txt", "&&& ###");
    const auto results = store.importFiles({tmp + "/Library test.txt", tmp + "/Second.txt", tmp + "/notes.json",
                                            tmp + "/broken.json", tmp + "/picture.png", tmp + "/letters.txt"});
    CHECK_EQ(results.size(), 6);
    if (results.size() == 6) {
        CHECK(results[0].ok && results[0].renamed && results[0].name == "Library test (2)");
        CHECK(store.find(id)->text == "t y u");                     // the original is untouched
        CHECK(results[1].ok && results[1].removed == 1 && store.find(results[1].id)->text == "[tu]\n");
        CHECK(results[2].ok && store.find(results[2].id)->author == "Me" && store.find(results[2].id)->text == "q w e");
        CHECK(!results[3].ok && !results[3].message.isEmpty());
        CHECK(!results[4].ok && !results[4].message.isEmpty());
        CHECK(!results[5].ok);
        CHECK(store.find(results[0].id)->imported.isValid());
        // Export both ways and read back.
        CHECK(store.exportSheet(results[2].id, tmp + "/out.txt", SheetStore::Format::Text, &err));
        QFile out(tmp + "/out.txt");
        CHECK(out.open(QIODevice::ReadOnly) && out.readAll() == "q w e");
        CHECK(store.exportSheet(results[2].id, tmp + "/out.json", SheetStore::Format::Shhh, &err));
        const ImportResult again = store.importFile(tmp + "/out.json");
        CHECK(again.ok && again.name == "From JSON (2)" && store.find(again.id)->author == "Me");
        for (const auto& r : results) if (r.ok) store.remove(r.id);
        store.remove(again.id);
    }

    // Edit claims: one editor per sheet.
    QObject a, b;
    CHECK(store.claimEdit(id, &a) && store.claimEdit(id, &a));
    CHECK(!store.claimEdit(id, &b) && store.editor(id) == &a);
    store.releaseEdit(id, &b);                                      // not the holder: no effect
    CHECK(store.editor(id) == &a);
    store.releaseEdit(id, &a);
    CHECK(store.claimEdit(id, &b));
    store.releaseEdit(id, &b);

    // Collections: ids only, so a sheet can be in several without copies.
    auto& cols = CollectionStore::instance();
    const QString practice = cols.create("Practice", &err);
    const QString classical = cols.create("Classical", &err);
    CHECK(!practice.isEmpty() && !classical.isEmpty());
    CHECK(cols.create("practice", &err) != practice);               // made unique, not merged
    CHECK(cols.addSheet(practice, id) && cols.addSheet(classical, id) && cols.addSheet(practice, id));
    CHECK_EQ(cols.find(practice).sheetIds.size(), 1);
    CHECK_EQ(cols.containing(id).size(), 2);
    const auto favs = cols.find(CollectionStore::kFavorites);
    CHECK(favs.smart && favs.sheetIds.contains(id));
    CHECK(cols.removeSheet(CollectionStore::kFavorites, id) && !store.find(id)->favorite);
    CHECK(cols.rename(classical, "Classics", &err) && cols.find(classical).name == "Classics");
    CHECK(!cols.rename(classical, "Practice", &err));
    CHECK(!cols.rename(CollectionStore::kFavorites, "Stars", &err));
    const int before = int(cols.userCollections().size());
    CHECK(cols.move(cols.userCollections().last().id, 0) && cols.userCollections().first().name != "Practice");
    cols.reload();                                                   // persisted, order included
    CHECK_EQ(int(cols.userCollections().size()), before);
    CHECK(cols.find(practice).sheetIds == QStringList{id});
    CHECK(store.remove(id));                                         // deleting a sheet removes it from collections
    CHECK(cols.find(practice).sheetIds.isEmpty() && cols.find(classical).sheetIds.isEmpty());
    for (const auto& c : QVector<Collection>(cols.userCollections())) cols.remove(c.id);
    CHECK(cols.userCollections().isEmpty());
}

// ------------------------------------- history, recovery, backups, extensions
static void testServices(const QString& tmp) {
    section("history, crash recovery, backups, extensions, custom themes, palette");
    // Playback history from real sessions only.
    auto& h = PlaybackHistory::instance();
    h.clear();
    PlaybackSession empty;
    empty.sheetName = "Nothing played";
    empty.started = QDateTime::currentDateTime();
    h.add(empty);
    CHECK(h.all().isEmpty());                                        // no notes, no session
    for (int i = 0; i < 3; ++i) {
        PlaybackSession s;
        s.sheetId = i < 2 ? "sheetA" : "sheetB";
        s.sheetName = i < 2 ? "A" : "B";
        s.started = QDateTime::currentDateTime().addSecs(-3600 * (3 - i));
        s.activeMs = 60000 * (i + 1);
        s.notesPlayed = 10;
        s.total = 10;
        s.completed = i == 1;
        h.add(s);
    }
    CHECK_EQ(h.all().size(), 3);
    CHECK(h.all().first().sheetName == "B");                         // newest first
    CHECK_EQ(h.totalActiveMs(), qint64(360000));
    CHECK(h.mostPlayed(2).first() == (QPair<QString, int>{"A", 2}));
    CHECK(h.lastCompletedFor("sheetA") && h.lastCompletedFor("sheetA")->activeMs == 120000);
    CHECK(!h.lastCompletedFor("sheetB"));
    h.reload();
    CHECK_EQ(h.all().size(), 3);                                      // persisted
    CHECK_EQ(PlaybackHistory::formatDuration(42000), QString("42s"));
    CHECK_EQ(PlaybackHistory::formatDuration(187000), QString("3:07"));
    CHECK_EQ(PlaybackHistory::formatDuration(4320000), QString("1 h 12 min"));

    // Crash recovery: a copy left by a run that didn't exit normally is offered once.
    {
        const QString dir = Paths::sub("recovery");
        writeFile(dir + "/sheets.json", QJsonDocument(QJsonObject{{"key", "sheets"}, {"sheetId", ""}, {"name", "Lost work"},
            {"text", "t y u i o p"}, {"baseText", ""}, {"source", "the Sheets page"}, {"savedAt", "2026-12-01T10:00:00"}}).toJson());
        writeFile(dir + "/same.json", QJsonDocument(QJsonObject{{"key", "same"}, {"text", "x"}, {"baseText", "x"}}).toJson());
        auto& r = Recovery::instance();                              // first use: reads what was left
        CHECK_EQ(r.pending().size(), 1);
        CHECK(r.pending().first().name == "Lost work" && r.pending().first().text == "t y u i o p");
        CHECK(!QFile::exists(dir + "/same.json"));                   // nothing to recover in it
        RecoveryDraft d;
        d.key = "test-editor";
        d.text = "a";
        d.baseText = "b";
        r.stash(d);
        CHECK(QFile::exists(dir + "/test-editor.json"));
        d.text = "b";                                                // back to the saved text: dropped
        r.stash(d);
        CHECK(!QFile::exists(dir + "/test-editor.json"));
        d.text = "c";
        r.stash(d);
        r.dropAll();                                                 // normal exit
        CHECK(!QFile::exists(dir + "/test-editor.json"));
        CHECK_EQ(r.pending().size(), 1);                             // the unanswered one is kept for the prompt
    }

    // Backups: validated, never overwriting, a safety copy before restoring.
    {
        auto& b = Backups::instance();
        QString err;
        CHECK(b.setLocation(tmp + "/backups", &err));
        CHECK(b.list().isEmpty());
        auto& store = SheetStore::instance();
        const QString keep = store.create("Backed up", "t y", &err);
        store.setFavorite(keep, true);
        const QString cid = CollectionStore::instance().create("Saved set", &err);
        CollectionStore::instance().addSheet(cid, keep);
        const QString path = b.create("Manual", &err);
        CHECK(!path.isEmpty());
        const QString second = b.create("Manual", &err);
        CHECK(!second.isEmpty() && second != path);                   // same second: a new file, not an overwrite
        const BackupInfo info = Backups::inspect(path);
        CHECK(info.valid && info.sheets == int(store.all().size()) && info.collections == 1 && info.sessions == 3);
        writeFile(tmp + "/backups/fake.shhhbackup", "{\"format\":\"something-else\"}");
        CHECK(!Backups::inspect(tmp + "/backups/fake.shhhbackup").valid);
        writeFile(tmp + "/backups/broken.shhhbackup", "{");
        CHECK(!Backups::inspect(tmp + "/backups/broken.shhhbackup").valid);
        CHECK(!b.restore(tmp + "/backups/broken.shhhbackup", &err) && !err.isEmpty());
        CHECK(store.find(keep));                                      // a bad backup changes nothing
        // Change things, then restore.
        const QString later = store.create("Made later", "q", &err);
        store.remove(keep);
        QString safety;
        CHECK(b.restore(path, &err, &safety));
        CHECK(!safety.isEmpty() && Backups::inspect(safety).reason == "Before restoring");
        store.reload();
        CollectionStore::instance().reload();
        CHECK(store.find(keep) && store.find(keep)->favorite && !store.find(later));
        CHECK(CollectionStore::instance().find(cid).sheetIds == QStringList{keep});
        // Automatic backups keep only the newest few and never touch manual ones.
        b.setFrequency(Backups::Frequency::Daily);
        Paths::settings().remove("backup/lastAutomatic");
        CHECK(b.maybeAutoBackup());
        CHECK(!b.maybeAutoBackup());                                  // not due again yet
        int manual = 0;
        for (const auto& i : b.list()) manual += i.reason == "Manual";
        CHECK_EQ(manual, 2);
        CHECK(b.remove(second, &err));
        b.setFrequency(Backups::Frequency::Weekly);
        store.remove(keep);
        CollectionStore::instance().remove(cid);
    }

    // Extensions: declarative, validated, off until allowed.
    {
        auto& x = Extensions::instance();
        const QString root = x.folder();
        QDir().mkpath(root + "/night");
        writeFile(root + "/night/extension.json", R"({"id":"night-pack","name":"Night pack","version":"1.0",
            "permissions":["themes","commands","sheets.read"],
            "contributes":{"themes":[{"name":"Ink","dark":true,"colors":{"sheet":"#101114","accent":"#E8E8EA","text":"#F0F0F2"}}],
                           "commands":[{"title":"Go to stats","action":"navigate","argument":"statistics"}],
                           "widgets":[{"name":"later"}]}})");
        QDir().mkpath(root + "/greedy");
        writeFile(root + "/greedy/extension.json", R"({"id":"greedy","name":"Greedy","permissions":["filesystem"]})");
        QDir().mkpath(root + "/sneaky");
        writeFile(root + "/sneaky/extension.json", R"({"id":"sneaky","name":"Sneaky","permissions":["commands"],
            "contributes":{"commands":[{"title":"Run","action":"exec","argument":"cmd.exe"}]}})");
        QDir().mkpath(root + "/nothemes");
        writeFile(root + "/nothemes/extension.json", R"({"id":"nothemes","name":"No permission",
            "contributes":{"themes":[{"name":"X","colors":{}}]}})");
        x.reload();
        CHECK_EQ(x.all().size(), 4);
        const ExtensionInfo* night = x.find("night-pack");
        CHECK(night && night->valid && !night->enabled && night->themes.size() == 1 && night->commands.size() == 1);
        CHECK(night && night->ignored == QStringList{"widgets"});
        CHECK(x.find("greedy") && !x.find("greedy")->valid);           // unknown permission
        CHECK(x.find("sneaky") && !x.find("sneaky")->valid);           // actions are a fixed list
        CHECK(x.find("nothemes") && !x.find("nothemes")->valid);       // contributions need permissions
        QString err;
        CHECK(!x.setEnabled("greedy", true, &err));
        CHECK(x.commands().isEmpty() && x.themes().isEmpty());          // nothing until it's turned on
        const int builtin = int(Theme::instance().themes().size());
        CHECK(x.setEnabled("night-pack", true, &err));
        CHECK_EQ(x.commands().size(), 1);
        CHECK_EQ(int(Theme::instance().themes().size()), builtin + 1);
        CHECK(Theme::instance().themes().last().name == "Ink" && Theme::instance().themes().last().sheet == QColor("#101114"));
        x.reload();
        CHECK(x.find("night-pack")->enabled);                          // remembered
        // An update asking for more permissions turns it off until allowed again.
        writeFile(root + "/night/extension.json", R"({"id":"night-pack","name":"Night pack","permissions":["themes","commands","playback"]})");
        x.reload();
        CHECK(!x.find("night-pack")->enabled);
        CHECK_EQ(int(Theme::instance().themes().size()), builtin);
        for (const char* d : {"night", "greedy", "sneaky", "nothemes"}) QDir(root + "/" + d).removeRecursively();
        x.reload();
    }

    // Custom themes: saved, applied at once, checked for contrast.
    {
        auto& th = Theme::instance();
        Palette p = th.p();
        p.id.clear();
        p.name = "Dusk";
        p.accent = QColor("#C9A0FF");
        QString err;
        const QString id = th.saveCustom(p, &err);
        CHECK(id.startsWith("custom-") && th.find(id) && th.find(id)->custom());
        CHECK(th.find(id)->onAccent == QColor(0x0B, 0x0C, 0x0E));      // dark text on a light accent
        p.name = "dusk";
        p.id.clear();
        CHECK(th.saveCustom(p, &err).isEmpty() && !err.isEmpty());     // names are unique
        th.setTheme(id);
        CHECK(Theme::p().accent == QColor("#C9A0FF"));
        Palette changed = *th.find(id);
        changed.accent = QColor("#80C0FF");
        CHECK(th.saveCustom(changed) == id && Theme::p().accent == QColor("#80C0FF"));   // in use: applied immediately
        Palette bad = *th.find(id);
        bad.text = bad.sheet;                                          // unreadable
        CHECK(!Theme::contrastIssues(bad).isEmpty());
        CHECK(Theme::contrastIssues(Theme::fixContrast(bad)).isEmpty());
        CHECK(Theme::contrastIssues(*th.find("midnight")).isEmpty());  // the built-ins pass
        CHECK(Theme::contrastIssues(*th.find("white")).isEmpty());
        CHECK(Theme::contrastIssues(*th.find("onyx")).isEmpty());
        const QString copy = th.duplicate(id);
        CHECK(th.find(copy) && th.find(copy)->name == "Dusk copy");
        th.reloadCustom();
        CHECK(th.find(id) && th.find(copy));                            // persisted
        CHECK(th.removeCustom(id));
        CHECK(Theme::p().id == "midnight");                             // removing the one in use falls back
        CHECK(th.removeCustom(copy) && !th.removeCustom("midnight"));
    }

    // Theme files: everything a theme has survives export and import; anything else is refused with a reason.
    {
        auto& th = Theme::instance();
        Palette p = *th.find("midnight");
        p.name = "Harbor";
        p.accent = QColor("#4FB3BF");
        p.panel = QColor("#13202A");
        p.radius = 1.3;
        p.edgeLight = 0.08;
        const QHash<int, QColor> notes{{int(SyntaxRole::Note), QColor("#ffcc66")}, {int(SyntaxRole::RunNote), QColor("#66ccff")}};
        const QByteArray file = Theme::toFile(p, notes);
        const QJsonObject o = QJsonDocument::fromJson(file).object();
        CHECK(o.value("format").toString() == "shhh-theme" && o.value("version").toInt() == Theme::kFileVersion);
        QString why;
        const auto back = Theme::fromFile(file, &why);
        CHECK(back.has_value() && why.isEmpty());
        if (back) {
            bool same = true;
            for (const ThemeToken& t : Theme::tokens()) same &= (back->palette.*(t.member)).rgb() == (p.*(t.member)).rgb();
            CHECK(same && back->palette.name == "Harbor" && back->palette.dark && back->palette.id.isEmpty() && back->palette.custom());
            CHECK(std::abs(back->palette.radius - 1.3) < 0.001 && std::abs(back->palette.edgeLight - 0.08) < 0.0001);
            CHECK(back->noteColors == notes);
        }
        auto refused = [](const QByteArray& data) { QString w; const bool bad = !Theme::fromFile(data, &w).has_value(); return bad && !w.isEmpty(); };
        CHECK(refused("not json at all"));
        CHECK(refused(R"({"format": "something-else", "version": 1, "name": "x", "colors": {}})"));
        QJsonObject newer = o;
        newer["version"] = 99;
        CHECK(refused(QJsonDocument(newer).toJson()));
        QJsonObject badColor = o;
        QJsonObject colors = badColor.value("colors").toObject();
        colors["accent"] = "not-a-color";
        badColor["colors"] = colors;
        CHECK(refused(QJsonDocument(badColor).toJson()));
        QJsonObject noColors = o;
        noColors["colors"] = QJsonObject{{"accent", "#ffffff"}};
        CHECK(refused(QJsonDocument(noColors).toJson()));
        QJsonObject noName = o;
        noName["name"] = "  ";
        CHECK(refused(QJsonDocument(noName).toJson()));
        QJsonObject badRadius = o;
        badRadius["interface"] = QJsonObject{{"radius", "round"}};
        CHECK(refused(QJsonDocument(badRadius).toJson()));
        // Out-of-range values are brought into range, not refused.
        QJsonObject wild = o;
        wild["interface"] = QJsonObject{{"radius", 9.0}, {"edgeLight", -3.0}};
        CHECK(Theme::fromFile(QJsonDocument(wild).toJson(), &why)->palette.radius == 1.6);
        // Saved with the theme, and kept across a reload; a theme saved before has shhh's defaults.
        Palette mine = p;
        mine.id.clear();
        mine.name = th.uniqueName("Harbor");
        QString err;
        const QString id = th.saveCustom(mine, &err);
        CHECK(!id.isEmpty());
        th.reloadCustom();
        CHECK(th.find(id) && std::abs(th.find(id)->radius - 1.3) < 0.001 && std::abs(th.find(id)->edgeLight - 0.08) < 0.0001);
        // Rename: your own only, to a name no other theme has.
        CHECK(th.rename(id, "Harbor lights") && th.find(id)->name == "Harbor lights");
        CHECK(!th.rename("midnight", "Mine now") && th.find("midnight")->name == "Midnight");
        CHECK(!th.rename(id, "Midnight", &err) && !err.isEmpty());
        // Live preview: the app shows a theme without it being saved or chosen; ending it goes back.
        const QString inUse = th.currentId();
        const QColor accentBefore = Theme::p().accent;
        Palette trial = *th.find(id);
        trial.accent = QColor("#FF00AA");
        th.preview(trial);
        CHECK(th.previewing() && Theme::p().accent == QColor("#FF00AA") && th.currentId() == inUse && th.find(id)->accent != QColor("#FF00AA"));
        th.endPreview();
        CHECK(!th.previewing() && Theme::p().accent == accentBefore);
        th.preview(trial);
        th.setTheme(inUse == "white" ? "onyx" : "white");                // choosing a theme ends a preview too
        CHECK(!th.previewing());
        th.setTheme(inUse);
        CHECK(th.removeCustom(id));
    }

    // Palette matching: substrings first, then letters in order; matched letters reported.
    {
        QVector<int> hits;
        CHECK(CommandPalette::score("Create new sheet", "new", &hits) > 0 && hits == (QVector<int>{7, 8, 9}));
        CHECK(CommandPalette::score("Create new sheet", "nwsh", &hits) > 0 && hits.size() == 4);
        CHECK(CommandPalette::score("Settings", "set") > CommandPalette::score("Reset all", "set"));
        CHECK(CommandPalette::score("Settings", "xyz") == 0);
    }
}


// ------------------------------------------------------------ delay patterns
static void testDelayPatterns() {
    section("delay patterns and the bracket configuration");
    DelayPattern p;
    QString err;
    int pos = -1;
    CHECK(DelayPattern::parse("40;60;80", &p, &err) && p.length() == 3 && !p.randomized());
    CHECK(p.at(0, 1) == 40 && p.at(1, 1) == 60 && p.at(2, 1) == 80 && p.at(3, 1) == 40);   // cycles
    CHECK(DelayPattern::parse(" 100*2 ; 50 ", &p, &err) && p.toString() == "100*2;50" && p.at(1, 9) == 100 && p.at(2, 9) == 50);
    CHECK(DelayPattern::parse("30-50", &p, &err) && p.randomized());
    bool inRange = true, varies = false;
    for (int i = 0; i < 40; ++i) { const int v = p.at(i, 77); inRange &= v >= 30 && v <= 50; varies |= v != p.at(0, 77); }
    CHECK(inRange && varies);
    CHECK(p.at(5, 77) == p.at(5, 77) && p.at(5, 77) != -1);          // same seed, same value
    CHECK(DelayPattern::parse("", &p, &err) && p.isEmpty() && p.at(3, 1) == 0);
    CHECK(DelayPattern::parse("40;", &p, &err) && p.length() == 1);   // a trailing ; is fine
    CHECK(!DelayPattern::parse("40;;60", &p, &err, &pos) && pos == 3 && err.contains("Delay 2"));
    CHECK(!DelayPattern::parse("50-30", &p, &err) && err.contains("backwards"));
    CHECK(!DelayPattern::parse("40,60", &p, &err, &pos) && pos == 2 && err.contains(";"));
    CHECK(!DelayPattern::parse("20000", &p, &err) && err.contains("10000"));
    CHECK(!DelayPattern::parse("10*0", &p, &err));
    CHECK(!DelayPattern::parse("abc", &p, &err) && err.contains("number"));

    ManualProfile m = HumanizerStore::builtinManual().first();
    CHECK_EQ(m.bracketConfig(), QString("<> [] {100}"));
    CHECK(ManualProfile::applyBracketConfig("<0-12> [6;10] {90;110}", &m, &err));
    CHECK(m.press.toString() == "0-12" && m.roll.toString() == "6;10" && m.run.toString() == "90;110");
    CHECK(ManualProfile::applyBracketConfig("{120}", &m, &err) && m.run.toString() == "120" && m.press.toString() == "0-12");   // others kept
    CHECK(!ManualProfile::applyBracketConfig("[6;10", &m, &err) && err.contains("never closed"));
    CHECK(!ManualProfile::applyBracketConfig("{80} {90}", &m, &err) && err.contains("twice"));
    CHECK(!ManualProfile::applyBracketConfig("<1;;2>", &m, &err, &pos) && err.contains("Press delay") && pos == 3);
    CHECK(!ManualProfile::applyBracketConfig("(40)", &m, &err));
    CHECK(m.run.toString() == "120");                                  // a failed apply changes nothing
}

// -------------------------------------------------------- timing resolution
static Timing::Plan planFor(const QString& text, const ManualProfile& m, const AutoProfile& a,
                            const DelayProfile& manualDelays = {}, const DelayProfile& autoDelays = {}, quint64 seed = 5,
                            const Timing::SourceTiming& source = {}, int speed = 100) {
    static Notation::Sheet sheet;
    sheet = Notation::parse(text);
    Timing::Input in;
    in.text = text;
    in.sheet = &sheet;
    in.manual = m;
    in.automatic = a;
    in.manualDelays = manualDelays;
    in.autoDelays = autoDelays;
    in.seed = seed;
    in.holdMs = 30;
    in.source = source;
    in.speedPercent = speed;
    for (int i = 0; i < sheet.events.size(); ++i) in.sourceIndex << i;
    return Timing::resolve(in);
}

static void testTiming() {
    section("timing: precedence, rules, note settings, identifiers");
    const ManualProfile m = HumanizerStore::builtinManual().first();
    AutoProfile a = HumanizerStore::builtinAuto().first();   // 300 base, 150 per dash, no pause per line
    CHECK_EQ(a.linePauseMs, 0);                               // a new line is only layout by default
    const QString text = "t y -- u\n[tu] {yu} t";
    Timing::Plan plan = planFor(text, m, a);
    CHECK_EQ(plan.notes[3].gapMs, 300);                       // no pause for the line break
    a.linePauseMs = 200;                                      // set on purpose, it still applies
    plan = planFor(text, m, a);
    CHECK_EQ(plan.notes.size(), 6);
    CHECK(plan.notes[0].gapMs == 0 && plan.notes[1].gapMs == 300);
    CHECK_EQ(plan.notes[2].gapMs, 300 + 2 * 150);          // two dashes
    CHECK_EQ(plan.notes[3].gapMs, 300 + 200);              // a line break
    CHECK_EQ(plan.notes[5].startMs, 300LL + 600 + 500 + 300 + 300);
    CHECK(plan.notes[2].gapWhy.join(' ').contains("2 dashes"));
    // Note length: fixed, varied (never under 10 ms), until the next note, and a key let go
    // before the next note plays it again.
    {
        AutoProfile la = HumanizerStore::builtinAuto().first();
        la.lengthMode = int(NoteLength::Fixed);
        la.lengthMs = 250;
        Timing::Plan lp = planFor("t y u", m, la);
        CHECK(lp.notes[0].automatic.holdMs == 250 && lp.notes[2].automatic.holdMs == 250);
        la.lengthMs = 500;                                    // longer than the 300 ms gap
        lp = planFor("t t y", m, la);
        CHECK_EQ(lp.notes[0].automatic.holdMs, 300 - 20);     // the same key next: let go 20 ms before
        CHECK_EQ(lp.notes[1].automatic.holdMs, 500);          // another key next: no need
        la.lengthMode = int(NoteLength::UntilNext);
        la.releaseGapMs = 30;
        la.lengthMs = 200;
        lp = planFor("t y u", m, la);
        CHECK(lp.notes[0].automatic.holdMs == 300 - 30 && lp.notes[2].automatic.holdMs == 200);
        CHECK_EQ(lp.notes[0].durationMs, 270);
        la.lengthMode = int(NoteLength::Fixed);
        la.lengthMs = 100;
        la.lengthVariationMs = 95;
        lp = planFor("t y u i o p", m, la);
        bool varied = false, inside = true;
        for (const auto& n : lp.notes) { varied |= n.automatic.holdMs != 100; inside &= n.automatic.holdMs >= 10 && n.automatic.holdMs <= 195; }
        CHECK(varied && inside);
        ManualProfile lm = m;
        lm.lengthMode = int(NoteLength::Fixed);
        lm.lengthMs = 180;
        lp = planFor("t y", lm, HumanizerStore::builtinAuto().first());
        CHECK(lp.notes[0].manual.holdMs == 180 && lp.notes[0].automatic.holdMs == 300 - 20);   // Automatic: as written
        // Profiles keep them; an older profile's untouched 200 ms per line break becomes none.
        CHECK(AutoProfile::fromJson(la.toJson()).lengthVariationMs == 95 && ManualProfile::fromJson(lm.toJson()).lengthMs == 180);
        QJsonObject old = HumanizerStore::builtinAuto().first().toJson();
        old.remove("v");
        old["linePauseMs"] = 200;
        CHECK_EQ(AutoProfile::fromJson(old).linePauseMs, 0);
        old["linePauseMs"] = 350;
        CHECK_EQ(AutoProfile::fromJson(old).linePauseMs, 350);   // one that was chosen stays
        QJsonObject current = HumanizerStore::builtinAuto().first().toJson();
        current["linePauseMs"] = 200;
        CHECK_EQ(AutoProfile::fromJson(current).linePauseMs, 200);
        // A note struck several times (its own setting; the profile's otherwise).
        DelayProfile strike;
        strike.notes["y#1"].strikes = 3;
        lp = planFor("t y", m, HumanizerStore::builtinAuto().first(), strike, strike);
        CHECK(lp.notes[1].automatic.strikes == 3 && lp.notes[1].manual.strikes == 3 && lp.notes[0].automatic.strikes == 0);
        CHECK(NoteOverride::fromJson(strike.notes["y#1"].toJson()).strikes == 3 && !strike.notes["y#1"].isEmpty());
        // Automatic sustain: notes are held for their written length — a MIDI file's note lengths …
        Timing::SourceTiming src;
        src.valid = true;
        src.onsetUs = {0, 300000, 600000};
        src.durationUs = {500000, 200000, 900000};
        src.velocity = {80, 80, 80};
        lp = planFor("t y u", m, HumanizerStore::builtinAuto().first(), {}, {}, 5, src);
        CHECK(lp.notes[0].automatic.holdMs == 500 && lp.notes[1].automatic.holdMs == 200 && lp.notes[2].automatic.holdMs == 900);
        lp = planFor("t t", m, HumanizerStore::builtinAuto().first(), {}, {}, 5, src);
        CHECK_EQ(lp.notes[0].automatic.holdMs, 300 - 20);   // … let go before the same key plays again
        // … and Manual can do the same ("As written"); its default stays the key hold.
        ManualProfile written = m;
        written.lengthMode = int(NoteLength::AsWritten);
        lp = planFor("t y u", written, HumanizerStore::builtinAuto().first());
        CHECK(lp.notes[0].manual.holdMs == 280 && lp.notes[2].manual.holdMs == 120 && lp.notes[0].manual.ownLength);
        CHECK(planFor("t y u", m, HumanizerStore::builtinAuto().first()).notes[0].manual.holdMs == 30);
        // Original timing still sustains notes; Key hold brings back the short press.
        AutoProfile press = HumanizerStore::builtinAuto().first();
        press.lengthMode = int(NoteLength::Profile);
        CHECK_EQ(planFor("t y u", m, press).notes[0].automatic.holdMs, 30);
        // Older profiles: an untouched key hold and 3 s countdown become the new defaults.
        QJsonObject v2 = HumanizerStore::builtinAuto().first().toJson();
        v2["v"] = 2;
        v2["lengthMode"] = 0;
        v2["countdownSec"] = 3;
        CHECK(AutoProfile::fromJson(v2).lengthMode == int(NoteLength::AsWritten) && AutoProfile::fromJson(v2).countdownSec == 0);
        v2["countdownSec"] = 5;
        CHECK_EQ(AutoProfile::fromJson(v2).countdownSec, 5);   // one you chose stays
        CHECK(HumanizerStore::builtinAuto().first().countdownSec == 0);
        // Chord humanization: every key after the first a little later, in order; the first on time.
        AutoProfile loose = HumanizerStore::builtinAuto().first();
        loose.chordVariationMs = 30;
        lp = planFor("[tyu] [tyu] [tyu] [tyu]", m, loose);
        bool someLater = false, ordered = true, firstExact = true, bounded = true;
        for (const auto& n : lp.notes) {
            const QVector<int> k = n.automatic.keyOffsetMs.value(0);
            firstExact &= k.value(0) == 0;
            for (int j = 1; j < k.size(); ++j) { ordered &= k[j] >= k[j - 1]; bounded &= k[j] - k[j - 1] <= 30; someLater |= k[j] > 0; }
        }
        CHECK(someLater && ordered && firstExact && bounded);
        CHECK(planFor("[tyu]", m, HumanizerStore::builtinAuto().first()).notes[0].automatic.keyOffsetMs.value(0) == (QVector<int>{0, 0, 0}));
        ManualProfile mloose = m;
        mloose.chordVariationMs = 20;
        CHECK(ManualProfile::fromJson(mloose.toJson()).chordVariationMs == 20 && AutoProfile::fromJson(loose.toJson()).chordVariationMs == 30);
        // A note's own speed: its gap (and the times inside it) at that speed; a group's too.
        DelayProfile fast;
        fast.notes["y#1"].speedPercent = 200;
        lp = planFor("t y u", m, press, {}, fast);
        CHECK(lp.notes[1].gapMs == 150 && lp.notes[2].gapMs == 300);
        CHECK(NoteOverride::fromJson(fast.notes["y#1"].toJson()).speedPercent == 200);
        fast.notes["y#1"].speedPercent = 50;
        CHECK_EQ(planFor("t y u", m, press, {}, fast).notes[1].gapMs, 600);
    }
    // Note identifiers: text plus occurrence, so repeated notes are told apart.
    CHECK(plan.notes[0].id == "t#1" && plan.notes[5].id == "t#2" && plan.notes[3].id == "[tu]#1" && plan.notes[4].id == "{yu}#1");
    // Runs are spaced by the profile; chords play together unless spread.
    CHECK(plan.notes[4].automatic.stepOffsetMs == (QVector<int>{0, 100}));
    CHECK(plan.notes[3].automatic.keyOffsetMs.value(0) == (QVector<int>{0, 0}));
    // Tempo halves every gap at 200%.
    a.tempoPercent = 200;
    plan = planFor(text, m, a);
    CHECK(plan.notes[1].gapMs == 150 && plan.notes[1].baseGapMs == 300);
    a.tempoPercent = 100;
    // Group timing, then rules in order.
    a.chordExtraMs = 40;
    a.rules = {HumanizerRule{HumanizerRule::When::Chord, 0, HumanizerRule::Do::Scale, 50, HumanizerRule::Target::Gap, true},
               HumanizerRule{HumanizerRule::When::Repeated, 0, HumanizerRule::Do::Add, 999, HumanizerRule::Target::Gap, true},
               HumanizerRule{HumanizerRule::When::EveryNth, 2, HumanizerRule::Do::Set, 77, HumanizerRule::Target::Gap, false}};
    plan = planFor(text, m, a);
    CHECK_EQ(plan.notes[3].gapMs, (500 + 40) / 2);          // extra first, then the rule scales
    CHECK_EQ(plan.notes[1].gapMs, 300);                     // the disabled rule did nothing
    // Note settings beat everything before them; groups fill in what the note leaves.
    DelayProfile d;
    d.notes["y#1"].gapMode = NoteOverride::Gap::Fixed;
    d.notes["y#1"].gapMs = 1234;
    d.notes["u#1"].gapMode = NoteOverride::Gap::Offset;
    d.notes["u#1"].gapMs = -100;
    d.groups["soft"] = DelayGroup{"soft", {}};
    d.groups["soft"].settings.gapMode = NoteOverride::Gap::Fixed;
    d.groups["soft"].settings.gapMs = 555;
    d.groups["soft"].settings.runMs = 40;
    d.notes["{yu}#1"].group = "soft";
    d.notes["t#2"].group = "soft";
    d.notes["t#2"].gapMode = NoteOverride::Gap::Fixed;
    d.notes["t#2"].gapMs = 66;
    a.rules.clear();
    a.chordExtraMs = 0;
    a.minDelayMs = 50;
    plan = planFor(text, m, a, {}, d);
    CHECK_EQ(plan.notes[1].gapMs, 1234);
    CHECK_EQ(plan.notes[2].gapMs, 600 - 100);
    CHECK_EQ(plan.notes[4].gapMs, 555);                     // from its group
    CHECK(plan.notes[4].automatic.stepOffsetMs == (QVector<int>{0, 40}));
    CHECK_EQ(plan.notes[5].gapMs, 66);                      // its own setting over the group's
    CHECK(plan.notes[1].hasOverride && !plan.notes[0].hasOverride);
    d.notes["y#1"].gapMs = 10;
    plan = planFor(text, m, a, {}, d);
    CHECK_EQ(plan.notes[1].gapMs, 50);                      // still within the shortest gap
    d.notes["y#1"].minMs = 0;
    plan = planFor(text, m, a, {}, d);
    CHECK_EQ(plan.notes[1].gapMs, 10);                      // unless the note sets its own limit
    // Variation: reproducible with the same seed, different with another, and never on exact notes.
    a.variationMs = 60;
    const Timing::Plan v1 = planFor(text, m, a, {}, {}, 11), v2 = planFor(text, m, a, {}, {}, 11), v3 = planFor(text, m, a, {}, {}, 12);
    bool same = true, differs = false, bounded = true;
    for (int i = 1; i < v1.notes.size(); ++i) {
        same &= v1.notes[i].gapMs == v2.notes[i].gapMs;
        differs |= v1.notes[i].gapMs != v3.notes[i].gapMs;
        bounded &= std::abs(v1.notes[i].gapMs - v1.notes[i].baseGapMs) <= 60;
    }
    CHECK(same && differs && bounded);
    DelayProfile exact;
    exact.notes["y#1"].variationMs = 0;
    CHECK_EQ(planFor(text, m, a, {}, exact, 11).notes[1].gapMs, 300);
    // Manual: press delay, chord spread and run spacing from the Manual Humanizer and note settings.
    ManualProfile mm = m;
    mm.press = DelayPattern(25);
    mm.roll = DelayPattern::parseOr("5;7", {});
    mm.run = DelayPattern::parseOr("80;120", DelayPattern(100));
    DelayProfile md;
    md.notes["t#2"].pressMs = 300;
    plan = planFor("t [tuo] {yui} t", mm, HumanizerStore::builtinAuto().first(), md);
    CHECK_EQ(plan.notes[0].manual.pressMs, 25);
    CHECK(plan.notes[1].manual.keyOffsetMs.value(0) == (QVector<int>{0, 5, 12}));
    CHECK(plan.notes[2].manual.stepOffsetMs == (QVector<int>{0, 80, 200}));
    CHECK_EQ(plan.notes[3].manual.pressMs, 300);
    // MIDI timing is used only while the notation is the one it was made for.
    QJsonArray evs;
    for (int i = 0; i < 3; ++i) evs.append(QJsonObject{{"t", double(i * 250000)}, {"d", 200000.0}, {"v", 90}});
    const QJsonObject timing{{"textHash", Timing::textHash("a s d")}, {"events", evs}};
    Timing::SourceTiming src = Timing::sourceFor(timing, "a s d", 3);
    CHECK(src.valid && src.onsetUs[2] == 500000);
    CHECK(!Timing::sourceFor(timing, "a s f", 3).valid);
    CHECK(!Timing::sourceFor(timing, "a s d", 4).valid);
    AutoProfile follow = HumanizerStore::builtinAuto().first();
    plan = planFor("a s d", m, follow, {}, {}, 5, src);
    CHECK(plan.sourceTiming && plan.notes[1].gapMs == 250 && plan.notes[2].startMs == 500 && plan.notes[0].durationMs == 200 && plan.notes[0].velocity == 90);
    follow.useSourceTiming = false;
    CHECK_EQ(planFor("a s d", m, follow, {}, {}, 5, src).notes[1].gapMs, 300);
}

// --------------------------------------------------------------- Sheet Library
static void testCatalog(const QString& tmp) {
    section("Sheet Library: packs, validation, metadata");
    auto& cat = SheetCatalog::instance();
    CHECK(!cat.packs().isEmpty() && cat.packs().first().builtin && cat.packs().first().problems.isEmpty());
    if (!cat.packs().isEmpty() && !cat.packs().first().problems.isEmpty())
        std::printf("  FAILINFO %s\n", qPrintable(cat.packs().first().problems.join(" | ")));
    CHECK_EQ(int(cat.sheets().size()), 22);
    bool valid = true, timed = true;
    for (const CatalogSheet& c : cat.sheets()) {
        valid &= Notation::parse(c.notation).errorCount() == 0 && c.notes > 0 && !c.title.isEmpty();
        timed &= c.durationMs > 0 && c.level >= 0 && c.level <= 3 && SheetCatalog::levels().contains(c.difficulty);
    }
    CHECK(valid && timed);
    for (const QString& category : SheetCatalog::categories()) {   // every category has something
        int n = 0;
        for (const CatalogSheet& c : cat.sheets()) n += c.category == category;
        CHECK(n > 0);
    }
    int popular = 0, recent = 0;
    for (const CatalogSheet& c : cat.sheets()) { popular += cat.isPopular(c); recent += cat.isRecent(c); }
    CHECK(popular > 0 && popular < 22 && recent > 0 && recent < 22);
    const CatalogSheet* ode = cat.find("shhh-essentials/ode-to-joy");
    CHECK(ode && ode->composer == "Ludwig van Beethoven" && ode->category == "Classical" && ode->added == QDate(2026, 10, 2));
    // A pack from a file: good sheets come in, bad ones are left out and reported.
    QJsonArray sheets;
    sheets.append(QJsonObject{{"id", "one"}, {"title", "Good one"}, {"composer", "Me"}, {"category", "Anime"}, {"notation", "t y u [tu]"}});
    sheets.append(QJsonObject{{"id", "two"}, {"title", "Broken"}, {"notation", "t [y u"}});
    sheets.append(QJsonObject{{"id", "three"}, {"title", "Empty"}, {"notation", "- - |"}});
    sheets.append(QJsonObject{{"id", "one"}, {"title", "Twice"}, {"notation", "t"}});
    sheets.append(QJsonObject{{"id", "four"}, {"title", "Odd genre"}, {"category", "Polka"}, {"difficulty", "Advanced"}, {"notation", "a s d"}});
    const QJsonObject pack{{"format", "shhh-library"}, {"version", 1}, {"id", "test-pack"}, {"name", "Test pack"}, {"sheets", sheets}};
    writeFile(tmp + "/pack.json", QJsonDocument(pack).toJson());
    QString err;
    CHECK(cat.importPack(tmp + "/pack.json", &err) == "test-pack");
    CHECK_EQ(int(cat.sheets().size()), 24);
    const CatalogPack* tp = nullptr;
    for (const CatalogPack& p : cat.packs()) if (p.id == "test-pack") tp = &p;
    CHECK(tp && tp->sheets == 2 && tp->problems.size() == 3 && !tp->builtin);
    CHECK(cat.find("test-pack/four") && cat.find("test-pack/four")->category == "Other" && cat.find("test-pack/four")->level == 3);
    writeFile(tmp + "/notpack.json", "{\"format\":\"something\"}");
    CHECK(cat.importPack(tmp + "/notpack.json", &err).isEmpty() && !err.isEmpty());
    QJsonObject builtinClash = pack;
    builtinClash["id"] = "shhh-essentials";
    writeFile(tmp + "/clash.json", QJsonDocument(builtinClash).toJson());
    CHECK(cat.importPack(tmp + "/clash.json", &err).isEmpty());   // the built-in pack can't be replaced
    // Adding a sheet: it becomes one of yours, once.
    const QString mine = cat.addToMySheets("test-pack/one", &err);
    const SheetEntry* e = SheetStore::instance().find(mine);
    CHECK(e && e->name == "Good one" && e->author == "Me" && e->tags.contains("Anime") && e->text == "t y u [tu]");
    CHECK(cat.mySheetFor("test-pack/one") == mine && cat.addToMySheets("test-pack/one", &err) == mine);
    CHECK(cat.removePack("test-pack") && !cat.find("test-pack/one") && SheetStore::instance().find(mine));   // yours stays
    CHECK(!cat.removePack("shhh-essentials"));
    SheetStore::instance().remove(mine);
}

// -------------------------------------------------------------- configurations
static void testConfigurations(const QString& tmp) {
    section("Configurations: capture, compare, history, per sheet, defaults, .json settings");
    auto& prefs = Preferences::instance();
    auto& cfg = Configurations::instance();
    auto& ap = Autoplayer::instance();
    cfg.debounceMs = 10;
    const int speedBefore = prefs.speedPercent();
    // Capture, compare, apply.
    const QJsonObject start = Config::capture();
    CHECK(Config::isValid(start) && start.contains("keys") && start.contains("autoHumanizer") && start.contains("playbackProfile"));
    CHECK(!Config::capture(Config::Scope::Sheet).contains("keys") && !Config::capture(Config::Scope::Sheet).contains("target"));
    prefs.setSpeedPercent(150);
    prefs.setTranspose(prefs.transpose() + 3);
    QStringList differing;
    for (const auto& d : Config::compare(start, Config::capture())) if (d.differs) differing << d.label;
    CHECK(differing == (QStringList{"Speed", "Transpose"}));
    CHECK(Config::changedLabels(start, Config::capture()).join(", ") == "Speed, Transpose");
    CHECK(Config::apply(start).isEmpty() && prefs.speedPercent() == speedBefore && Config::hash(Config::capture()) == Config::hash(start));
    // Every binding at once: checked like single changes.
    QVector<QList<quint32>> keys(Preferences::kActionCount);
    keys[0] = {Keys::kDefaultTrigger};
    keys[1] = {Keys::kDefaultTrigger};
    CHECK(!prefs.setAllKeys(keys).isEmpty());   // one key for two actions
    keys[1].clear();
    keys[0].clear();
    CHECK(!prefs.setAllKeys(keys).isEmpty());   // no trigger key
    CHECK(Config::hash(Config::capture()) == Config::hash(start));
    // History: never two identical entries; going back moves the earlier one up.
    cfg.clear();
    const QString a = cfg.record("A");
    CHECK(cfg.record() == a && cfg.history().size() == 1);
    prefs.setSpeedPercent(170);
    wait(80);
    CHECK(cfg.history().size() == 2 && cfg.history().first().reason.contains("Speed"));
    const QString b = cfg.history().first().id;
    prefs.setSpeedPercent(speedBefore);
    wait(80);
    CHECK(cfg.history().size() == 2 && cfg.history().first().id == a);
    CHECK(cfg.restore(b).isEmpty() && prefs.speedPercent() == 170 && cfg.history().first().id == b);
    CHECK(cfg.restore(a).isEmpty() && prefs.speedPercent() == speedBefore);
    CHECK(cfg.setPinned(b, true));
    cfg.clear();
    CHECK(cfg.history().size() == 1 && cfg.history().first().id == b);
    cfg.reload();
    CHECK(cfg.find(b) && cfg.find(b)->pinned);
    cfg.setPinned(b, false);
    cfg.clear();
    // A custom Humanizer profile deleted since comes back when its configuration is applied.
    {
        AutoProfile mine = HumanizerStore::instance().automatic();
        mine.baseDelayMs = 222;
        const QString mid = HumanizerStore::instance().saveAuto(mine);
        const QJsonObject withMine = Config::capture();
        HumanizerStore::instance().removeAuto(mid);
        CHECK(HumanizerStore::instance().automatic().baseDelayMs != 222);
        CHECK(Config::apply(withMine).isEmpty() && HumanizerStore::instance().automatic().baseDelayMs == 222);
        HumanizerStore::instance().removeAuto(HumanizerStore::instance().activeAutoId());
    }
    // Per sheet: a sheet's own settings come back when it's loaded.
    QString err;
    const QString s1 = SheetStore::instance().create("Config one", "t y u", &err);
    const QString s2 = SheetStore::instance().create("Config two", "u y t", &err);
    CHECK(ap.loadSheet(s1, &err));
    prefs.setSpeedPercent(130);
    CHECK(cfg.saveForSheet(s1) && cfg.sheetHasConfig(s1) && !cfg.sheetHasConfig(s2));
    prefs.setSpeedPercent(100);
    CHECK(ap.loadSheet(s2, &err) && prefs.speedPercent() == 100);
    CHECK(ap.loadSheet(s1, &err) && prefs.speedPercent() == 130);
    CHECK(cfg.forgetSheet(s1) && !cfg.sheetHasConfig(s1));
    prefs.setPerSheetConfig(true);   // changes are kept with the loaded sheet
    prefs.setSpeedPercent(90);
    wait(80);
    CHECK_EQ(SheetStateStore::instance().get(s1).config.value("speed").toInt(), 90);
    CHECK(ap.loadSheet(s2, &err));
    prefs.setSpeedPercent(110);
    wait(80);
    CHECK(ap.loadSheet(s1, &err) && prefs.speedPercent() == 90);
    CHECK(ap.loadSheet(s2, &err) && prefs.speedPercent() == 110);
    prefs.setPerSheetConfig(false);
    // Sheets new to the library start with the chosen defaults.
    PlaybackPreset quick = PresetStore::capture("Quick defaults");
    quick.speed = 140;
    const QString pid = PresetStore::instance().add(quick);
    prefs.setNewSheetDefaults(pid);
    CHECK(cfg.defaultsName() == PresetStore::instance().find(pid)->name);
    writeFile(tmp + "/Defaults.txt", "a s d");
    const ImportResult imported = SheetStore::instance().importFile(tmp + "/Defaults.txt");
    CHECK(imported.ok && SheetStateStore::instance().get(imported.id).config.value("speed").toInt() == 140);
    prefs.setNewSheetDefaults({});
    // Preset categories (folders).
    CHECK(PresetStore::instance().setCategory(pid, "Practice") && PresetStore::instance().categories() == QStringList{"Practice"});
    CHECK(PresetStore::instance().setCategory(pid, "practice") && PresetStore::instance().find(pid)->category == "Practice");
    CHECK(PresetStore::instance().renameCategory("Practice", "Drills") == 1);
    PresetStore::instance().reload();
    CHECK(PresetStore::instance().find(pid) && PresetStore::instance().find(pid)->category == "Drills");
    PlaybackPreset updated = PresetStore::capture("ignored");
    updated.id = pid;
    PresetStore::instance().update(updated);
    CHECK(PresetStore::instance().find(pid)->category == "Drills");   // updating keeps the folder
    // A preset compared with the current configuration.
    const QJsonObject fromPreset = Config::fromPreset(*PresetStore::instance().find(pid));
    CHECK(fromPreset.contains("speed") && !fromPreset.contains("keys"));
    PresetStore::instance().remove(pid);
    // .json keeps note settings, sections and the configuration; .txt only the notation.
    {
        DelayProfile d;
        d.notes["y#1"].holdMs = 333;
        d.id = DelayStore::instance().create("Export test");
        d.name = DelayStore::instance().find(d.id)->name;
        DelayStore::instance().save(d);
        SheetState st = SheetStateStore::instance().get(s2);
        st.autoDelays = d.id;
        st.labels.push_back(NoteLabel{"u#1", {}, "Intro", 0, -1, {}, {}, {}});
        st.config = Config::capture(Config::Scope::Sheet);
        SheetStateStore::instance().set(s2, st);
        cfg.forgetSheet(s1);
        CHECK(Library::hasSheetSettings(s2) && !Library::hasSheetSettings(s1));
        CHECK(SheetStore::instance().exportSheet(s2, tmp + "/withsettings.json", SheetStore::Format::Shhh, &err));
        const ImportResult back = SheetStore::instance().importFile(tmp + "/withsettings.json");
        CHECK(back.ok);
        const SheetState bs = SheetStateStore::instance().get(back.id);
        const DelayProfile* bd = DelayStore::instance().find(bs.autoDelays);
        CHECK(bd && bd->id != d.id && bd->notes.value("y#1").holdMs == 333);
        CHECK(bs.labels.size() == 1 && bs.labels.first().text == "Intro" && !bs.config.isEmpty() && bs.lastPosition == 0);
        CHECK(SheetStore::instance().exportSheet(s2, tmp + "/plain.txt", SheetStore::Format::Text, &err));
        QFile plain(tmp + "/plain.txt");
        CHECK(plain.open(QIODevice::ReadOnly) && plain.readAll() == "u y t");
        if (bd) DelayStore::instance().remove(bd->id);
        SheetStore::instance().remove(back.id);
        DelayStore::instance().remove(d.id);
    }
    ap.unload();
    SheetStore::instance().remove(imported.id);
    SheetStore::instance().remove(s1);
    SheetStore::instance().remove(s2);
    prefs.setSpeedPercent(speedBefore);
    cfg.flush();
    cfg.debounceMs = 1500;
    // Layouts and the session are stored as they were given.
    auto& ws = WorkspaceStore::instance();
    QString lerr;
    CHECK(ws.saveLayout("Practice", QJsonObject{{"sidebarCollapsed", true}}, &lerr) == "Practice");
    CHECK(ws.saveLayout("practice", QJsonObject{{"sidebarCollapsed", false}}, &lerr) == "Practice" && ws.layouts().size() == 1);   // replaced
    CHECK(ws.renameLayout("Practice", "Stage", &lerr) && ws.find("stage") && !ws.find("Practice"));
    CHECK(ws.uniqueName("Stage") == "Stage 2");
    ws.setSession(QJsonObject{{"page", "viewer"}});
    ws.reload();
    CHECK(ws.find("Stage") && ws.find("Stage")->layout.value("sidebarCollapsed").toBool() == false && ws.session().value("page").toString() == "viewer");
    CHECK(ws.removeLayout("Stage") && ws.layouts().isEmpty());
    ws.setSession({});
}

// ------------------------------------------------------------------- analysis
static void testAnalysis() {
    section("Playback analysis: spread, histogram, unusual stretches, phrases, your playing");
    const Analysis::Spread even = Analysis::spread({100, 100, 100, 100});
    CHECK(even.mean == 100 && even.stdDev == 0 && even.consistency == 100);
    const Analysis::Spread mixed = Analysis::spread({100, 300});
    CHECK(mixed.mean == 200 && mixed.median == 200 && qRound(mixed.stdDev) == 100 && qRound(mixed.consistency) == 50);
    const Analysis::Histogram h = Analysis::histogram({10, 20, 30, 40, 50, 60, 70, 80, 90, 100}, 5);
    int sum = 0;
    for (int c : h.counts) sum += c;
    CHECK(h.counts.size() == 5 && h.edgesMs.size() == 6 && sum == 10 && h.total == 10 && h.maxCount >= 2);
    // A long pause in the middle, and a phrase that comes back.
    const QString text = "t y u t y u i o p - - - - - - - - - - a s d t y u";
    AutoProfile a;
    const Timing::Plan plan = planFor(text, ManualProfile{}, a);
    const Notation::Sheet sheet = Notation::parse(text);
    const Analysis::SheetReport r = Analysis::analyzeSheet(sheet, plan);
    CHECK_EQ(r.notes, 15);
    CHECK(r.singles == 15 && r.keys == 15 && r.gaps.median == 300);
    CHECK(r.unusual.size() == 1 && r.unusual.value(0).first == 9 && r.unusual.value(0).why.contains("long pause"));
    CHECK(!r.patterns.isEmpty() && r.patterns.first().notes == (QStringList{"t", "y", "u"}) && r.patterns.first().starts.size() == 3);
    int pitches = 0;
    for (int c : r.pitchClassCounts) pitches += c;
    CHECK(pitches == 15 && r.density.size() == 20 && r.durationMs == plan.totalMs && r.gapSeries.size() == 14);
    CHECK(Analysis::analyzeSheet(Notation::Sheet{}, Timing::Plan{}).notes == 0);
    // How it was played: the gaps recorded with sessions.
    PlaybackSession s;
    s.sheetId = "x";
    s.sheetName = "Interval test";
    s.mode = "Manual";
    s.notesPlayed = 5;
    s.started = s.ended = QDateTime::currentDateTime();
    s.intervalsMs = {200, 220, 180, 200};
    const Analysis::PlayingReport mine = Analysis::analyzePlaying({s}, "x", "Manual");
    CHECK(mine.sessions == 1 && mine.intervals.count == 4 && mine.intervals.median == 200 && mine.recent.size() == 4);
    CHECK(Analysis::analyzePlaying({s}, "x", "Automatic").sessions == 0);
    PlaybackHistory::instance().add(s);
    PlaybackHistory::instance().reload();
    const PlaybackSession* kept = nullptr;
    for (const auto& x : PlaybackHistory::instance().all()) if (x.sheetName == "Interval test") kept = &x;
    CHECK(kept && kept->intervalsMs == s.intervalsMs);
    if (kept) PlaybackHistory::instance().remove(kept->id);
    // Keeping sessions: older ones go only when a limit is set, newer ones always stay.
    {
        auto& h = PlaybackHistory::instance();
        auto& prefs = Preferences::instance();
        const int keepDays = prefs.historyRetentionDays();
        PlaybackSession old = s;
        old.sheetName = "Retention old";
        old.started = old.ended = QDateTime::currentDateTime().addDays(-40);
        PlaybackSession recent = s;
        recent.sheetName = "Retention recent";
        recent.started = recent.ended = QDateTime::currentDateTime().addDays(-3);
        prefs.setHistoryRetentionDays(0);
        h.add(old);
        h.add(recent);
        auto has = [&](const QString& name) {
            return std::any_of(h.all().begin(), h.all().end(), [&](const PlaybackSession& x) { return x.sheetName == name; });
        };
        CHECK(has("Retention old") && has("Retention recent"));              // kept for good by default
        CHECK(h.olderThan(30) >= 1 && h.olderThan(0) == 0);
        prefs.setHistoryRetentionDays(30);                                     // applies at once
        CHECK(!has("Retention old") && has("Retention recent"));
        prefs.setHistoryRetentionDays(12345);                                  // not a choice: ignored
        CHECK_EQ(prefs.historyRetentionDays(), 30);
        h.add(old);                                                            // too old to be kept at all
        CHECK(!has("Retention old"));
        prefs.setHistoryRetentionDays(keepDays);
        for (const auto& x : QVector<PlaybackSession>(h.all())) if (x.sheetName.startsWith("Retention")) h.remove(x.id);
    }
}

// ------------------------------------------------------ speed and note lengths
static void testSpeedAndLength() {
    section("timing: playback speed and note lengths");
    ManualProfile m = HumanizerStore::builtinManual().first();
    m.press = DelayPattern(40);
    const AutoProfile a = HumanizerStore::builtinAuto().first();   // 300 base, runs 100 apart
    const QString text = "t y {yu} t";
    const Timing::Plan normal = planFor(text, m, a);
    Timing::Plan fast = planFor(text, m, a, {}, {}, 5, {}, 200);
    CHECK(fast.notes[1].gapMs == 150 && fast.notes[1].baseGapMs == 300);          // the original stays as it was
    CHECK(fast.notes[1].gapWhy.join(' ').contains("speed 200%"));
    CHECK(fast.notes[2].automatic.stepOffsetMs == (QVector<int>{0, 50}));          // inside a note too
    CHECK(fast.notes[0].manual.pressMs == 20 && normal.notes[0].manual.pressMs == 40);
    CHECK(fast.totalMs < normal.totalMs);
    const Timing::Plan slow = planFor(text, m, a, {}, {}, 5, {}, 50);
    CHECK_EQ(slow.notes[1].gapMs, 600);
    // Automatic holds a note for its written length (until the next note, here 300 ms later, less the
    // 20 ms gap); a note's (or its group's) own key hold comes first.
    CHECK(normal.notes[1].automatic.holdMs == 280 && !normal.notes[1].customHold);
    DelayProfile d;
    d.notes["y#1"].holdMs = 400;
    d.groups["long"] = DelayGroup{"long", {}};
    d.groups["long"].settings.holdMs = 250;
    d.notes["t#2"].group = "long";
    const Timing::Plan held = planFor(text, m, a, {}, d);
    CHECK(held.notes[1].automatic.holdMs == 400 && held.notes[1].customHold && held.notes[1].durationMs == 400);
    CHECK(held.notes[3].automatic.holdMs == 250 && held.notes[3].customHold);
    CHECK(held.notes[0].automatic.holdMs == 280 && held.notes[0].manual.holdMs == 30);   // Manual: the key hold, as before
    // Manual holds a note as long as its own length says (or its group's) …
    CHECK(held.notes[1].manual.holdMs == 400 && held.notes[3].manual.holdMs == 250);
    {   // … unless a Manual key hold is set for it, which wins.
        DelayProfile md;
        md.notes["y#1"].holdMs = 90;
        const Timing::Plan both = planFor(text, m, a, md, d);
        CHECK(both.notes[1].manual.holdMs == 90 && both.notes[1].automatic.holdMs == 400 && both.notes[3].manual.holdMs == 250);
    }
    CHECK(held.notes[1].automatic.why.join(' ').contains("key hold 400"));
    NoteOverride o;
    o.holdMs = 9999;
    CHECK(NoteOverride::fromJson(o.toJson()).holdMs == 5000 && !o.isEmpty());
    o.holdMs = -1;
    CHECK(o.isEmpty() && !o.toJson().contains("holdMs"));
}

static void testDifficultyMisses() {
    section("humanization: harder passages miss more");
    NaturalPlaying n;
    CHECK(!n.difficultyMisses && n.difficultyStrength == 50);                 // off unless turned on
    n.difficultyMisses = true;
    n.difficultyStrength = 80;
    CHECK(NaturalPlaying::fromJson(n.toJson()) == n);
    NaturalPlaying wild;
    wild.difficultyStrength = 500;
    CHECK_EQ(NaturalPlaying::fromJson(wild.toJson()).difficultyStrength, 100);
    CHECK(!NaturalPlaying::fromJson(QJsonObject{}).difficultyMisses);       // settings saved before keep it off

    // An easy sheet (single notes, slow) and a hard one (chords, fast, uneven).
    QString easyText, hardText;
    for (int i = 0; i < 240; ++i) easyText += QStringLiteral("t ");
    for (int i = 0; i < 240; ++i) hardText += i % 3 ? QStringLiteral("[tuo] ") : QStringLiteral("[yip] - ");
    static Notation::Sheet easySheet, hardSheet;
    easySheet = Notation::parse(easyText);
    hardSheet = Notation::parse(hardText);
    auto plan = [](const QString& text, const Notation::Sheet& sheet, int baseMs, const NaturalPlaying& nat) {
        Timing::Input in;
        in.text = text;
        in.sheet = &sheet;
        in.manual = HumanizerStore::builtinManual().first();
        in.automatic = HumanizerStore::builtinAuto().first();
        in.automatic.baseDelayMs = baseMs;
        in.automatic.dashPauseMs = 150;
        in.automatic.minDelayMs = 10;
        in.seed = 77;
        in.natural = nat;
        return Timing::resolve(in);
    };
    auto misses = [](const Timing::Plan& p) {
        int c = 0;
        for (const auto& note : p.notes) c += note.automatic.miss ? 1 : 0;
        return c;
    };
    NaturalPlaying off;
    off.enabled = true;
    off.missPercent = 4;
    off.miss = NaturalPlaying::Skip;
    NaturalPlaying on = off;
    on.difficultyMisses = true;
    on.difficultyStrength = 100;

    const Timing::Plan easyOff = plan(easyText, easySheet, 600, off), easyOn = plan(easyText, easySheet, 600, on);
    const Timing::Plan hardOff = plan(hardText, hardSheet, 70, off), hardOn = plan(hardText, hardSheet, 70, on);
    // How hard each passage is: 0–1, the fast chords far harder than the slow single notes.
    const QVector<double> easyD = Timing::difficulty(easyOff, easySheet.events), hardD = Timing::difficulty(hardOff, hardSheet.events);
    double easyMax = 0, hardMin = 1;
    for (double d : easyD) easyMax = std::max(easyMax, d);
    for (int i = 6; i < hardD.size() - 6; ++i) hardMin = std::min(hardMin, hardD[i]);
    CHECK(easyMax < 0.05 && hardMin > 0.6 && hardMin <= 1.0);
    // Easy passages keep the chance as set: exactly the same notes are missed.
    bool same = easyOn.notes.size() == easyOff.notes.size();
    for (int i = 0; same && i < easyOn.notes.size(); ++i) same = easyOn.notes[i].automatic.miss == easyOff.notes[i].automatic.miss;
    CHECK(same);
    // Hard passages miss more — every note missed without it is still missed — but never past 3× (here 12%).
    const int hardMissOff = misses(hardOff), hardMissOn = misses(hardOn);
    bool kept = true;
    for (int i = 0; i < hardOn.notes.size(); ++i) kept &= !hardOff.notes[i].automatic.miss || hardOn.notes[i].automatic.miss;
    CHECK(kept && hardMissOn > hardMissOff * 3 / 2 && hardMissOn <= int(hardOn.notes.size() * 0.12) + 8);
    CHECK(hardOn.notes.size() == hardOff.notes.size() && hardOn.totalMs == hardOff.totalMs);   // timing itself unchanged
    bool explained = false;
    for (const auto& note : hardOn.notes) explained |= note.automatic.why.join(' ').contains("harder passage");
    CHECK(explained);
    // Strength 0, or a miss chance of 0: no change at all.
    NaturalPlaying none = on;
    none.difficultyStrength = 0;
    CHECK_EQ(misses(plan(hardText, hardSheet, 70, none)), hardMissOff);
    NaturalPlaying zero = on;
    zero.missPercent = 0;
    CHECK_EQ(misses(plan(hardText, hardSheet, 70, zero)), 0);
}

// ------------------------------------------------------- structural note edits// ------------------------------------------------------- structural note edits
static void testNoteEdit() {
    section("note editing: delete, insert, and everything that refers to notes");
    NoteEdit::Result r = NoteEdit::remove("a s d s f", 0, {1});
    CHECK(r.ok && r.text == "a d s f" && r.map == (QVector<int>{0, -1, 1, 2, 3}));
    r = NoteEdit::remove("a [sd] f\ng h", 0, {1, 2});
    CHECK(r.ok && r.text == "a\ng h" && r.map == (QVector<int>{0, -1, -1, 1, 2}));
    CHECK(!NoteEdit::remove("a s", 0, {}).ok && !NoteEdit::remove("a s", 0, {5}).ok);
    r = NoteEdit::insert("a s d", 0, 0, "[tu]");
    CHECK(r.ok && r.text == "a [tu] s d" && r.firstNew == 1 && r.added == 1 && r.map == (QVector<int>{0, 2, 3}));
    r = NoteEdit::insert("a s", 0, -1, "f g");
    CHECK(r.ok && r.text == "f g a s" && r.firstNew == 0 && r.added == 2);
    r = NoteEdit::insert("a s", 0, 1, "{df}");
    CHECK(r.ok && r.text == "a s {df}" && r.firstNew == 2);
    CHECK(!NoteEdit::insert("a s", 0, 0, "[t").ok && !NoteEdit::insert("a s", 0, 0, "  ").ok);
    // Identifiers count occurrences, so settings move with their note.
    const QStringList oldIds{"a#1", "s#1", "a#2"}, newIds{"s#1", "a#1"};
    const QVector<int> map{-1, 0, 1};
    DelayProfile p;
    p.notes["a#2"].gapMs = 500;
    p.notes["a#2"].gapMode = NoteOverride::Gap::Fixed;
    p.notes["a#1"].pressMs = 20;
    p.notes["zz#1"].runMs = 7;
    const DelayProfile q = NoteEdit::remapProfile(p, oldIds, newIds, map);
    CHECK(q.notes.value("a#1").gapMs == 500 && q.notes.value("a#1").pressMs < 0 && q.notes.value("zz#1").runMs == 7 && q.notes.size() == 2);
    SheetState st;
    st.bookmarks << Bookmark{"b1", "Last", "a#2", 2} << Bookmark{"b2", "Gone", "a#1", 0};
    st.loops << SavedLoop{"All", 0, 2, 1};
    st.labels << NoteLabel{"a#1", "a#2", "Section", 0, 2};
    st.lastPosition = 1;
    const SheetState st2 = NoteEdit::remapState(st, newIds, map);
    CHECK(st2.bookmarks.size() == 1 && st2.bookmarks[0].index == 1 && st2.bookmarks[0].noteId == "a#1");
    CHECK(st2.loops.size() == 1 && st2.loops[0].first == 0 && st2.loops[0].last == 1);
    CHECK(st2.labels.size() == 1 && st2.labels[0].index == 0 && st2.labels[0].endIndex == 1 && st2.labels[0].noteId == "s#1");
    CHECK_EQ(st2.lastPosition, 0);
    // An imported file's timing follows: entries removed or added, still valid for the new notation.
    QJsonArray evs;
    for (int i = 0; i < 3; ++i) evs.append(QJsonObject{{"t", double(i * 250000)}, {"d", 200000.0}, {"v", 80 + i}});
    const QJsonObject timing{{"source", "midi"}, {"textHash", Timing::textHash("a s d")}, {"events", evs}};
    r = NoteEdit::remove("a s d", 0, {1});
    QJsonObject t2 = NoteEdit::remapTiming(timing, r);
    Timing::SourceTiming src = Timing::sourceFor(t2, r.text, 2);
    CHECK(src.valid && src.onsetUs == (QVector<qint64>{0, 500000}) && src.velocity == (QVector<int>{80, 82}));
    r = NoteEdit::insert("a s d", 0, 0, "f");
    t2 = NoteEdit::remapTiming(timing, r);
    src = Timing::sourceFor(t2, r.text, 4);
    CHECK(src.valid && src.onsetUs.value(1) == 125000 && src.onsetUs.value(2) == 250000);
    // Saved sheets: the edit, re-keyed settings and state, and undo through a snapshot.
    QString err;
    const QString sid = SheetStore::instance().create("Edit test", "t y u t", &err);
    const QString pid = DelayStore::instance().create("Edit delays");
    DelayProfile dp = *DelayStore::instance().find(pid);
    dp.notes["t#2"].pressMs = 77;
    DelayStore::instance().save(dp);
    SheetState ss;
    ss.manualDelays = pid;
    ss.bookmarks << Bookmark{"b", "U", "u#1", 2};
    SheetStateStore::instance().set(sid, ss);
    // The live document (the Autoplayer's sheet): every edit is saved at once.
    CHECK(Autoplayer::instance().loadSheet(sid, &err));
    SheetDocument& live = SheetDocument::live();
    CHECK(live.editable() && live.state().manual.id == pid && live.state().manual.notes.value("t#2").pressMs == 77);
    const DocState before = live.state();
    r = NoteEdit::remove("t y u t", 0, {0});
    CHECK(live.applyEdit(r, &err));
    CHECK_EQ(SheetStore::instance().find(sid)->text, QString("y u t"));
    CHECK(DelayStore::instance().find(pid)->notes.value("t#1").pressMs == 77 && !DelayStore::instance().find(pid)->notes.contains("t#2"));
    CHECK(SheetStateStore::instance().get(sid).bookmarks.value(0).index == 1);
    CHECK(Autoplayer::instance().total() == 3 && Autoplayer::instance().plan().notes[2].manual.pressMs == 77);   // playback follows
    CHECK(!live.applyEdit(r, &err));                       // made for the old text: refused
    CHECK(live.commit(before, &err));                      // undo is committing the state before
    CHECK(SheetStore::instance().find(sid)->text == "t y u t" && DelayStore::instance().find(pid)->notes.value("t#2").pressMs == 77);
    CHECK(SheetStateStore::instance().get(sid).bookmarks.value(0).index == 2);
    // Pitch: notes move up or down, keeping their settings.
    r = NoteEdit::transposeNotes("t y u t", 0, {3}, 2);
    CHECK(r.ok && r.text == QStringLiteral("t y u %1").arg(Notation::keyAt(Notation::pitchOf('t') + 2)) && r.map == (QVector<int>{0, 1, 2, 3}));
    CHECK(!NoteEdit::transposeNotes("m", 0, {0}, 1).ok);   // past the top of the keyboard
    r = NoteEdit::replace("a s d", 0, 1, "[fg]");
    CHECK(r.ok && r.text == "a [fg] d" && r.map == (QVector<int>{0, 1, 2}) && r.added == 0);
    CHECK(!NoteEdit::replace("a s d", 0, 1, "f g").ok);   // one note at a time
    // Chords and runs: combining notes, splitting them, turning one into the other.
    r = NoteEdit::combine("a s d f", 0, {1, 2}, NoteEdit::Group::Chord);
    CHECK(r.ok && r.text == "a [sd] f" && r.map == (QVector<int>{0, 1, -1, 2}) && r.added == 0);
    r = NoteEdit::combine("a s d f", 0, {1, 2}, NoteEdit::Group::Run);
    CHECK(r.ok && r.text == "a {sd} f" && r.map == (QVector<int>{0, 1, -1, 2}));
    r = NoteEdit::combine("a [sd] -- f g", 0, {1, 2}, NoteEdit::Group::Run);
    CHECK(r.ok && r.text == "a {[sd]f} g");                                       // a chord stays a chord inside the run
    r = NoteEdit::combine("a [sd] f", 0, {1, 2}, NoteEdit::Group::Chord);
    CHECK(r.ok && r.text == "a [sdf]");
    r = NoteEdit::combine("a s a", 0, {0, 1, 2}, NoteEdit::Group::Chord);
    CHECK(r.ok && r.text == "[as]");                                              // each key once
    CHECK(!NoteEdit::combine("a s d f", 0, {0, 2}, NoteEdit::Group::Chord).ok);   // only notes next to each other
    CHECK(!NoteEdit::combine("a s d f", 0, {1}, NoteEdit::Group::Chord).ok);
    CHECK_EQ(NoteEdit::combined("a s d f", 0, {2, 3}, NoteEdit::Group::Run), QString("{df}"));
    r = NoteEdit::split("a [sd] f", 0, 1);
    CHECK(r.ok && r.text == "a s d f" && r.map == (QVector<int>{0, 1, 3}) && r.added == 1 && r.firstNew == 2);
    r = NoteEdit::split("{a[sd]f}", 0, 0);
    CHECK(r.ok && r.text == "a [sd] f" && r.added == 2);
    CHECK(!NoteEdit::split("a s", 0, 0).ok);                                      // one key: nothing to split
    r = NoteEdit::convert("a [ds] f", 0, 1, NoteEdit::Group::Run);
    CHECK(r.ok && r.text == "a {sd} f" && r.map == (QVector<int>{0, 1, 2}));        // lowest first
    r = NoteEdit::convert("{asd} f", 0, 0, NoteEdit::Group::Chord);
    CHECK(r.ok && r.text == "[asd] f");
    CHECK(!NoteEdit::convert("{asd}", 0, 0, NoteEdit::Group::Run).ok);
    // Moving a block: every note keeps its identity, settings follow by the map.
    r = NoteEdit::move("a s | d f g", 0, 2, 3, 0);
    CHECK(r.ok && r.text == "d f a s | g" && r.map == (QVector<int>{2, 3, 0, 1, 4}) && r.reorder);
    r = NoteEdit::move("a s\nd f", 0, 0, 1, 4);
    CHECK(r.ok && r.text == "d f a s" && r.map == (QVector<int>{2, 3, 0, 1}));
    r = NoteEdit::move("a s d f", 0, 0, 0, 2);
    CHECK(r.ok && r.text == "s a d f" && r.map == (QVector<int>{1, 0, 2, 3}));
    CHECK(!NoteEdit::move("a s d f", 0, 1, 2, 2).ok);                              // there already
    {
        DelayProfile dp;
        dp.notes["a#1"].pressMs = 11;
        dp.notes["d#1"].pressMs = 33;
        const NoteEdit::Result mv = NoteEdit::move("a s d", 0, 2, 2, 0);
        const DelayProfile moved = NoteEdit::remapProfile(dp, NoteEdit::idsFor("a s d", 0), NoteEdit::idsFor(mv.text, 0), mv.map);
        CHECK(mv.ok && mv.text == "d a s" && moved.notes.value("d#1").pressMs == 33 && moved.notes.value("a#1").pressMs == 11);
    }
    // Transposition out of range: kept in range by octaves (a chord key landing twice plays once), or left out.
    {
        int dropped = 0, folded = 0;
        const Notation::Sheet top = Notation::parse("m [bm] a");                  // m is the top key
        const Notation::Sheet kept = Notation::transpose(top, 2, &dropped, true, &folded);
        CHECK(kept.events.size() == 3 && dropped == 0 && folded == 2);   // m, and the m of the chord (b + 2 is still in range)
        CHECK(Notation::pitchOf(kept.events[0].steps[0].keys[0]) == Notation::pitchOf('m') + 2 - 12);
        const Notation::Sheet lost = Notation::transpose(top, 2, &dropped, false, &folded);
        CHECK(lost.events.size() == 2 && dropped == 2 && folded == 0);
        CHECK_EQ(Notation::foldIntoRange(-1), 11);
        CHECK_EQ(Notation::foldIntoRange(Notation::keyCount()), Notation::keyCount() - 12);
        CHECK(!Notation::transposeText("m a", Notation::parse("m a"), 2, true).contains(QChar(Notation::kOutOfRange)));
        CHECK(Notation::transposeText("m a", Notation::parse("m a"), 2, false).contains(QChar(Notation::kOutOfRange)));
        const Notation::Sheet same = Notation::transpose(Notation::parse("t y u"), 3, &dropped, true, &folded);
        CHECK(folded == 0 && same.events[0].steps[0].keys[0] == Notation::keyAt(Notation::pitchOf('t') + 3));   // in range: unchanged
    }
    // A draft (the Sheet Editor): edits stay in the copy until saved.
    {
        SheetDocument draft;
        CHECK(!draft.isLive() && draft.sheetId() == sid && !draft.dirty() && draft.plan().notes.size() == 4);
        CHECK(draft.applyEdit(NoteEdit::remove("t y u t", 0, {1}), &err) && draft.dirty());
        CHECK(draft.plan().notes.size() == 3 && SheetStore::instance().find(sid)->text == "t y u t");   // the library is untouched
        CHECK(draft.state().manual.notes.value("t#2").pressMs == 77);
        CHECK(draft.save(&err) && !draft.dirty());
        CHECK(SheetStore::instance().find(sid)->text == "t u t" && DelayStore::instance().find(pid)->notes.value("t#2").pressMs == 77);
        CHECK(draft.applyEdit(NoteEdit::insert("t u t", 0, 2, "o"), &err));
        SheetMeta meta;
        meta.name = "Edit test copy";
        meta.author = "Me";
        meta.tags = QStringList{"practice"};
        const QString copy = draft.saveAs(meta, &err);
        CHECK(!copy.isEmpty() && copy != sid && draft.sheetId() == copy && !draft.dirty());
        CHECK(SheetStore::instance().find(copy) && SheetStore::instance().find(copy)->text == "t u t o" && SheetStore::instance().find(copy)->author == "Me");
        CHECK(SheetStore::instance().find(sid)->text == "t u t");                     // the original isn't touched
        const SheetState cs = SheetStateStore::instance().get(copy);
        CHECK(!cs.manualDelays.isEmpty() && cs.manualDelays != pid);                  // settings of its own
        SheetStore::instance().remove(copy);
        DelayStore::instance().remove(cs.manualDelays);
    }
    SheetStore::instance().remove(sid);
    DelayStore::instance().remove(pid);
}

// ------------------------------------------------- Humanizer: the new controls
static void testHumanizerExtras() {
    section("Humanizer: intensity, curves, repeated phrases, sections, original timing");
    const ManualProfile m = HumanizerStore::builtinManual().first();
    AutoProfile a = HumanizerStore::builtinAuto().first();
    a.variationMs = 80;
    const QString text = "a s d f a s d f a s d f";
    // Intensity scales every random variation: none at 0%, at most twice at 200%.
    a.intensity = 0;
    Timing::Plan p = planFor(text, m, a, {}, {}, 9);
    bool exact = true;
    for (int i = 1; i < p.notes.size(); ++i) exact &= p.notes[i].gapMs == 300;
    CHECK(exact);
    a.intensity = 100;
    const Timing::Plan full = planFor(text, m, a, {}, {}, 9);
    a.intensity = 50;
    const Timing::Plan half = planFor(text, m, a, {}, {}, 9);
    bool halved = true, varied = false;
    for (int i = 1; i < full.notes.size(); ++i) {
        const int f = full.notes[i].gapMs - 300, h = half.notes[i].gapMs - 300;
        halved &= std::abs(h - f / 2) <= 1;
        varied |= f != 0;
    }
    CHECK(varied && halved);
    a.intensity = 100;
    // Repeated phrases: every "a s d f" after the first plays with the first one's timing.
    QStringList displays;
    for (const auto& n : full.notes) displays << n.display;
    const QVector<Timing::Pattern> patterns = Timing::findPatterns(displays);
    CHECK(!patterns.isEmpty() && patterns.first().notes == (QStringList{"a", "s", "d", "f"}) && patterns.first().starts == (QVector<int>{0, 4, 8}));
    a.consistentPatterns = true;
    p = planFor(text, m, a, {}, {}, 9);
    bool same = true;
    for (int j = 1; j < 4; ++j) same &= p.notes[4 + j].gapMs == p.notes[j].gapMs && p.notes[8 + j].gapMs == p.notes[j].gapMs;
    CHECK(same);
    a.consistentPatterns = false;
    a.variationMs = 0;
    // A timing curve: faster towards the end.
    a.curve = AutoProfile::cleanCurve(AutoProfile::curvePreset(1));   // 85% → 125%
    p = planFor(text, m, a);
    CHECK(p.notes[1].gapMs > 300 && p.notes.last().gapMs < 300 && p.notes.last().gapWhy.join(' ').contains("curve"));
    CHECK(qRound(a.curveAt(0.0)) == 85 && qRound(a.curveAt(1.0)) == 125 && AutoProfile::cleanCurve({{0, 100}, {100, 100}}).isEmpty());
    AutoProfile back = AutoProfile::fromJson(a.toJson());
    CHECK(back.curve == a.curve && back.intensity == 100);
    a.curve.clear();
    // Sections with a Humanizer of their own.
    {
        static Notation::Sheet sheet;
        sheet = Notation::parse(text);
        Timing::Input in;
        in.text = text;
        in.sheet = &sheet;
        in.manual = m;
        in.automatic = a;
        in.seed = 5;
        for (int i = 0; i < sheet.events.size(); ++i) in.sourceIndex << i;
        Timing::Section sec;
        sec.first = 4;
        sec.last = 7;
        sec.hasAuto = true;
        sec.automatic = a;
        sec.automatic.baseDelayMs = 500;
        in.sections << sec;
        p = Timing::resolve(in);
        CHECK(p.notes[3].gapMs == 300 && p.notes[4].gapMs == 500 && p.notes[7].gapMs == 500 && p.notes[8].gapMs == 300);
        // Original timing: the Humanizer is left out.
        in.sections.clear();
        in.automatic.variationMs = 90;
        in.automatic.tempoPercent = 200;
        in.original = true;
        p = Timing::resolve(in);
        bool orig = p.original;
        for (int i = 1; i < p.notes.size(); ++i) orig &= p.notes[i].gapMs == 300;
        CHECK(orig);
    }
    // Labels can be sections, with a kind and Humanizer profiles of their own.
    QString err;
    const QString sid = SheetStore::instance().create("Section test", text, &err);
    SheetState st;
    NoteLabel l;
    l.noteId = "a#2";
    l.endNoteId = "f#2";
    l.text = "Chorus";
    l.index = 4;
    l.endIndex = 7;
    l.kind = "Chorus";
    l.autoHumanizer = "auto-precision";
    st.labels << l;
    SheetStateStore::instance().set(sid, st);
    SheetStateStore::instance().reload();
    const NoteLabel b = SheetStateStore::instance().get(sid).labels.value(0);
    CHECK(b.section() && b.kind == "Chorus" && b.autoHumanizer == "auto-precision");
    const QVector<Timing::Section> secs = SheetPlan::sections({b}, NoteEdit::idsFor(text, 0));
    CHECK(secs.size() == 1 && secs[0].first == 4 && secs[0].last == 7 && secs[0].hasAuto && !secs[0].hasManual
          && secs[0].automatic.id == "auto-precision");
    SheetStore::instance().remove(sid);
}

// ---------------------------------------------------------- playback presets
static void testPresets() {
    section("playback presets");
    auto& ps = PresetStore::instance();
    auto& prefs = Preferences::instance();
    CHECK(ps.all().isEmpty() && ps.matching().isEmpty());
    prefs.setSpeedPercent(150);
    prefs.setStartDelaySec(5);
    const QString id = ps.add(PresetStore::capture("Practice"));
    CHECK(ps.find(id) && ps.find(id)->speed == 150 && ps.find(id)->startDelaySec == 5 && ps.matching() == id);
    CHECK(ps.find(id)->summary().contains("150%") && ps.find(id)->summary().contains("Manual"));
    prefs.setSpeedPercent(100);
    prefs.setStartDelaySec(0);
    CHECK(ps.matching().isEmpty());
    CHECK(ps.apply(id).isEmpty());
    CHECK(prefs.speedPercent() == 150 && prefs.startDelaySec() == 5 && ps.matching() == id);
    const QString id2 = ps.add(PresetStore::capture("Practice"));
    CHECK(ps.find(id2)->name == "Practice 2");                // names stay unique
    QString err;
    CHECK(!ps.rename(id2, "practice", &err) && ps.rename(id2, "Concert", &err));
    PlaybackPreset gone = *ps.find(id2);
    gone.autoHumanizer = "auto-deleted";
    gone.speed = 80;
    CHECK(ps.update(gone) && ps.find(id2)->name == "Concert");
    const QStringList missing = ps.apply(id2);
    CHECK(missing.size() == 1 && prefs.speedPercent() == 80);   // the rest still applies
    ps.reload();                                                 // persisted
    CHECK(ps.all().size() == 2 && ps.find(id2)->speed == 80);
    CHECK(ps.remove(id) && ps.remove(id2) && ps.all().isEmpty());
    prefs.setSpeedPercent(100);
    prefs.setStartDelaySec(0);
}

// ---------------------------------------------------------------- Key Repeater
static void testRepeaterPrefs() {
    section("Key Repeater settings");
    using A = Preferences::Action;
    auto& p = Preferences::instance();
    KeyRepeater r = p.keyRepeater();
    CHECK(!r.enabled && r.hold == KeyRepeater::Hold::NextNote && r.bracket && r.keys.isEmpty());   // off by default
    CHECK(!p.repeatsOnHold(Keys::kDefaultTrigger));
    CHECK(p.addKey(A::Trigger, 0x75).isEmpty());      // F6 as a second trigger key
    r.enabled = true;
    p.setKeyRepeater(r);
    CHECK(p.repeatsOnHold(Keys::kDefaultTrigger) && p.repeatsOnHold(0x75) && !p.repeatsOnHold(Keys::kRepeat));
    r.keys = {0x75, 0x41};                            // 'A' is no trigger key: dropped
    r.intervalMs = 5;                                 // clamped
    p.setKeyRepeater(r);
    CHECK(p.keyRepeater().keys == QList<quint32>{0x75} && p.keyRepeater().intervalMs == 20);
    CHECK(!p.repeatsOnHold(Keys::kDefaultTrigger) && p.repeatsOnHold(0x75));
    CHECK(onDisk("repeater/enabled").toBool() && onDisk("repeater/keys").toString() == QString::number(0x75));
    // A key that stops being a trigger stops repeating.
    const int at = int(p.keys(A::Trigger).indexOf(0x75));
    CHECK(p.removeKey(A::Trigger, at).isEmpty());
    CHECK(p.keyRepeater().keys.isEmpty());
    r = KeyRepeater{};
    p.setKeyRepeater(r);
    CHECK(!p.keyRepeater().enabled);
    CHECK(p.previousPlays());
    p.setPreviousPlays(false);
    CHECK(!p.previousPlays() && !onDisk("keys/previousPlays").toBool());
    p.setPreviousPlays(true);
    // Speed and start delay are clamped.
    p.setSpeedPercent(9999);
    CHECK_EQ(p.speedPercent(), Preferences::kSpeedMax);
    p.setSpeedPercent(100);
    p.setStartDelaySec(-4);
    CHECK_EQ(p.startDelaySec(), 0);
}

// ---------------------------------------------------- Humanizer profile store
static void testHumanizerStore(const QString& tmp) {
    section("Humanizer profiles: two separate systems");
    auto& hs = HumanizerStore::instance();
    CHECK(hs.activeManualId() == "manual-default" && hs.activeAutoId() == "auto-default");
    QStringList manualNames, autoNames;
    for (const auto& p : hs.manualProfiles()) manualNames << p.name;
    for (const auto& p : hs.autoProfiles()) autoNames << p.name;
    CHECK(manualNames.mid(0, 4) == (QStringList{"Default Manual", "Custom Brackets", "Precision Manual", "Advanced Sequence"}));
    CHECK(autoNames.mid(0, 5) == (QStringList{"Default Automatic", "Precision Timing", "Custom Delays", "Randomized Timing", "Experimental"}));
    // Changing a built-in keeps the built-in and makes an active copy.
    ManualProfile m = hs.manual();
    m.press = DelayPattern(15);
    const QString id = hs.saveManual(m);
    CHECK(id.startsWith("manual-custom-") && hs.activeManualId() == id && hs.manual().name == "Default Manual (custom)");
    CHECK(hs.findManual("manual-default")->press.isEmpty());
    CHECK(hs.activeAutoId() == "auto-default");            // the other Humanizer is untouched
    m = hs.manual();
    m.run = DelayPattern(130);
    CHECK(hs.saveManual(m) == id && hs.manual().run.toString() == "130");   // a custom one is updated in place
    QString err;
    CHECK(hs.renameManual(id, "Mine", &err) && hs.manual().name == "Mine");
    CHECK(!hs.renameManual(id, "default manual", &err));
    CHECK(!hs.renameManual("manual-default", "X", &err));
    const QString dup = hs.duplicateManual(id);
    CHECK(hs.findManual(dup) && hs.findManual(dup)->name == "Mine copy");
    CHECK(hs.resetManual(id) && hs.manual().press.isEmpty() && hs.manual().name == "Mine");
    // Files carry their mode, so a profile can't land in the wrong Humanizer.
    CHECK(hs.exportManual(dup, tmp + "/manual.json", &err));
    CHECK(hs.importAuto(tmp + "/manual.json", &err).isEmpty() && err.contains("Manual"));
    const QString imported = hs.importManual(tmp + "/manual.json", &err);
    CHECK(hs.findManual(imported) && hs.findManual(imported)->name == "Mine copy 2");
    AutoProfile a = hs.automatic();
    a.tempoPercent = 150;
    const QString aid = hs.saveAuto(a);
    CHECK(hs.automatic().tempoPercent == 150 && hs.findAuto("auto-default")->tempoPercent == 100);
    hs.reload();                                            // persisted, separately
    CHECK(hs.activeManualId() == id && hs.activeAutoId() == aid && hs.findManual(imported));
    hs.restoreDefaults();
    CHECK(hs.activeManualId() == "manual-default" && hs.activeAutoId() == "auto-default" && hs.findManual(id));
    for (const QString& x : {id, dup, imported}) hs.removeManual(x);
    hs.removeAuto(aid);
    CHECK(hs.manualProfiles().size() == 4 && hs.autoProfiles().size() == 5);
}

// ------------------------------------------------ delay profiles, sheet state
static void testDelayStore(const QString& tmp) {
    section("note delay profiles and per-sheet state");
    auto& ds = DelayStore::instance();
    const QString id = ds.create("Song delays");
    DelayProfile p = *ds.find(id);
    p.notes["t#1"].gapMode = NoteOverride::Gap::Fixed;
    p.notes["t#1"].gapMs = 500;
    p.notes["zz#9"].pressMs = 20;
    p.notes["empty#1"] = NoteOverride{};
    CHECK(ds.save(p));
    CHECK(ds.find(id)->notes.size() == 2);                  // empty settings aren't kept
    CHECK_EQ(DelayStore::matching(*ds.find(id), QStringList{"t#1", "y#1"}), 1);
    QString err;
    CHECK(ds.exportProfile(id, tmp + "/delays.json", &err));
    const QString copy = ds.importProfile(tmp + "/delays.json", &err);
    CHECK(ds.find(copy) && ds.find(copy)->name == "Song delays 2" && ds.find(copy)->notes.value("t#1").gapMs == 500);
    writeFile(tmp + "/not-delays.json", "{\"format\":\"shhh-humanizer\"}");
    CHECK(ds.importProfile(tmp + "/not-delays.json", &err).isEmpty());
    ds.reload();
    CHECK(ds.find(id) && ds.find(copy));
    CHECK(ds.rename(copy, "Other", &err) && !ds.rename(copy, "song delays", &err));
    CHECK(ds.remove(copy) && !ds.find(copy));
    // Sheet state lives beside the sheet, and goes with it.
    const QString sid = SheetStore::instance().create("State test", "t y u", &err);
    const QDateTime modified = SheetStore::instance().find(sid)->modified;
    SheetState st;
    st.bookmarks << Bookmark{"b1", "Chorus", "y#1", 1};
    st.loops << SavedLoop{"Hard part", 0, 2, 3};
    st.autoDelays = id;
    SheetStateStore::instance().set(sid, st);
    SheetStateStore::instance().reload();
    const SheetState back = SheetStateStore::instance().get(sid);
    CHECK(back.bookmarks.size() == 1 && back.bookmarks[0].name == "Chorus" && back.loops[0].count == 3 && back.autoDelays == id);
    CHECK(SheetStore::instance().find(sid)->modified == modified);   // the sheet itself is untouched
    SheetStore::instance().remove(sid);
    CHECK(SheetStateStore::instance().get(sid).bookmarks.isEmpty());
    ds.remove(id);
}

// ---------------------------------------------------------------------- MIDI
static QByteArray midiFile(const QList<QByteArray>& tracks, int division = 480) {
    QByteArray out("MThd\0\0\0\x06\0\x01", 10);
    out.append(char(0)); out.append(char(tracks.size()));
    out.append(char(division >> 8)); out.append(char(division & 0xFF));
    for (const QByteArray& t : tracks) {
        out.append("MTrk");
        const quint32 n = quint32(t.size());
        out.append(char(n >> 24)); out.append(char(n >> 16)); out.append(char(n >> 8)); out.append(char(n));
        out.append(t);
    }
    return out;
}

static void testMidi(const QString& tmp) {
    section("MIDI: reading, converting, writing");
    // Track 1: tempo 120 bpm, then 60 bpm from beat 2. Track 2: a chord, running status,
    // overlapping same-pitch notes and a drum hit.
    QByteArray t1("\x00\xFF\x03\x04Lead"
                  "\x00\xFF\x51\x03\x07\xA1\x20"            // 500000 µs per beat
                  "\x83\x60\xFF\x51\x03\x0F\x42\x40"        // at tick 480: 1000000 µs per beat
                  "\x00\xFF\x2F\x00", 27);
    QByteArray t2("\x00\xFF\x03\x05Piano"
                  "\x00\x90\x3C\x50"                         // C4 on (vel 80)
                  "\x00\x40\x50"                             // E4 on, running status
                  "\x83\x60\x3C\x00"                         // tick 480: C4 off (vel 0)
                  "\x00\x40\x00"                             // E4 off
                  "\x00\x3E\x60"                             // D4 on (vel 96)
                  "\x81\x70\x3E\x50"                         // tick 720: D4 on again, overlapping
                  "\x81\x70\x80\x3E\x00"                     // tick 960: one D4 off
                  "\x00\x3E\x00"                             // the other
                  "\x00\x99\x24\x64"                         // drums, channel 10
                  "\x60\x89\x24\x00"
                  "\x00\xB0\x40\x7F"                         // sustain pedal (ignored)
                  "\x00\xFF\x2F\x00", 54);
    const QByteArray bytes = midiFile({t1, t2});
    Midi::File f;
    QString err;
    CHECK(Midi::parse(bytes, &f, &err));
    if (!err.isEmpty()) std::printf("    midi: %s\n", qPrintable(err));
    CHECK(f.tracks.size() == 2 && f.tracks[0].name == "Lead" && f.tracks[1].name == "Piano");
    CHECK_EQ(f.notes.size(), 5);
    CHECK(f.tracks[1].channels.contains(9) && !f.tracks[1].percussionOnly());
    CHECK_EQ(f.tickToUs(480), qint64(500000));             // first beat at 120 bpm
    CHECK_EQ(f.tickToUs(960), qint64(1500000));            // second at 60 bpm
    int d4 = 0;
    for (const auto& n : f.notes) d4 += n.pitch == 62;
    CHECK_EQ(d4, 2);                                       // overlapping notes both kept
    CHECK(f.warnings.join(' ').contains("tempo") && f.warnings.join(' ').contains("controller"));
    Midi::Options o;
    Midi::Conversion c = Midi::convert(f, o, "test.mid");
    CHECK_EQ(c.text, QString("[tu] y y"));                 // C4+E4 chord, then D4 twice; drums left out
    CHECK(c.events == 3 && c.chords == 1);
    CHECK(c.timing.value("textHash").toString() == Timing::textHash(c.text));
    Timing::SourceTiming src = Timing::sourceFor(c.timing, c.text, 3);
    CHECK(src.valid && src.onsetUs[1] == 500000 && src.onsetUs[2] == 1000000 && src.velocity[0] == 80);
    o.skipPercussion = false;
    o.tracks = {1};
    CHECK(Midi::convert(f, o, "test.mid").text.endsWith("1"));     // the drum (C2 = '1') is now in
    o.skipPercussion = true;
    o.transpose = 48;                                      // pushed above C7
    c = Midi::convert(f, o, "test.mid");
    CHECK(c.folded > 0 && !c.text.isEmpty());
    o.foldOutOfRange = false;
    c = Midi::convert(f, o, "test.mid");
    CHECK(c.dropped > 0);
    // Damaged files are refused with a reason.
    CHECK(!Midi::parse("not midi", &f, &err) && !err.isEmpty());
    CHECK(!Midi::parse(bytes.left(30), &f, &err));
    QByteArray badStatus = midiFile({QByteArray("\x00\x40\x50\x00\xFF\x2F\x00", 7)});
    CHECK(!Midi::parse(badStatus, &f, &err) && err.contains("status"));
    // Writing: a sheet comes back with the same notes and timing.
    const Notation::Sheet sheet = Notation::parse("t [tu] y");
    Timing::Plan plan = planFor("t [tu] y", HumanizerStore::builtinManual().first(), HumanizerStore::builtinAuto().first());
    const QByteArray written = Midi::write(sheet, plan, "Round trip", 30);
    writeFile(tmp + "/round.mid", written);
    Midi::File back;
    CHECK(Midi::parseFile(tmp + "/round.mid", &back, &err));
    CHECK(back.notes.size() == 4 && back.tracks[0].name == "Round trip");
    CHECK(back.notes[0].pitch == 36 + Notation::pitchOf('t'));
    CHECK(std::abs(back.tickToUs(back.notes[1].tick) - 300000) < 2000);   // second note 300 ms in

    // Timing precision: fast notes stay notes, a key struck again stays a note of its own, a
    // chord keeps each key's time, tempo changes are followed, and nothing drifts — over
    // thousands of notes, at any speed.
    auto planOf = [](const Midi::Conversion& conv, int speed) {
        static SheetPlan::Prepared prep;
        prep = SheetPlan::prepare(conv.text, conv.timing, 0);
        Timing::Input in;
        in.text = conv.text;
        in.sheet = &prep.played;
        in.source = prep.source;
        in.sourceIndex = prep.sourceIndex;
        in.automatic = HumanizerStore::builtinAuto().first();
        in.original = true;                 // the file's own timing, nothing added
        in.speedPercent = speed;
        return Timing::resolve(in);
    };
    {
        auto vlq = [](QByteArray& out, quint32 v) {
            quint8 buf[5];
            int n = 0;
            buf[n++] = v & 0x7F;
            while ((v >>= 7)) buf[n++] = quint8(0x80 | (v & 0x7F));
            while (n) out.append(char(buf[--n]));
        };
        struct Ev { qint64 tick; QByteArray bytes; };
        QVector<Ev> evs;
        evs.push_back({0, QByteArray("\xFF\x51\x03\x03\x64\x0E", 6)});              // 222222 µs a beat: 270 bpm
        const int division = 384, step = 24;                                     // 64th notes: 13.9 ms apart
        QVector<int> pitches;
        for (int k = 0; k < 900; ++k) pitches << 60 + (k % 5 == 3 ? pitches.value(k - 1, 60) - 60 : (k * 7) % 12);   // every 5th repeats the one before
        for (int k = 0; k < pitches.size(); ++k) {
            const qint64 at = qint64(k) * step;
            evs.push_back({at, QByteArray(1, char(0x90)) + char(pitches[k]) + char(90)});
            evs.push_back({at + step - 2, QByteArray(1, char(0x80)) + char(pitches[k]) + char(0)});
        }
        const qint64 chordAt = qint64(pitches.size()) * step + 96;
        evs.push_back({chordAt, QByteArray("\x90\x30\x50", 3)});               // a chord whose top key comes 8 ticks (4.6 ms) late
        evs.push_back({chordAt + 8, QByteArray("\x90\x37\x50", 3)});
        evs.push_back({chordAt + 384, QByteArray("\x80\x30\x00", 3)});
        evs.push_back({chordAt + 384, QByteArray("\x80\x37\x00", 3)});
        evs.push_back({chordAt + 384, QByteArray("\xFF\x51\x03\x07\xA1\x20", 6)});   // then 120 bpm
        evs.push_back({chordAt + 768, QByteArray("\x90\x3C\x50", 3)});
        evs.push_back({chordAt + 1152, QByteArray("\x80\x3C\x00", 3)});
        std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.tick < b.tick; });
        QByteArray track;
        qint64 last = 0;
        for (const Ev& e : evs) { vlq(track, quint32(e.tick - last)); last = e.tick; track.append(e.bytes); }
        track.append(QByteArray("\x00\xFF\x2F\x00", 4));
        Midi::File fast;
        CHECK(Midi::parse(midiFile({track}, division), &fast, &err));
        CHECK_EQ(Midi::Options{}.chordToleranceMs, 10);
        const Midi::Conversion conv = Midi::convert(fast, Midi::Options{}, "fast.mid");
        CHECK_EQ(conv.events, int(pitches.size()) + 2);                         // no fast note merged, no repeat dropped
        CHECK_EQ(conv.notes, int(pitches.size()) + 3);
        CHECK_EQ(conv.chords, 1);
        const Timing::Plan plan = planOf(conv, 100);
        CHECK_EQ(int(plan.notes.size()), conv.events);
        bool exact = true;
        for (int k = 0; k < pitches.size() && k < plan.notes.size(); ++k)
            exact &= plan.notes[k].startMs == std::llround(fast.tickToUs(qint64(k) * step) / 1000.0);
        CHECK(exact);                                                            // every note on time, the last as the first
        const auto& chord = plan.notes.value(int(pitches.size()));
        CHECK(chord.automatic.keyOffsetMs.value(0) == (QVector<int>{0, 5}));     // the late key still late, by its 4.6 ms
        CHECK(plan.notes.last().startMs == std::llround(fast.tickToUs(chordAt + 768) / 1000.0));   // after the tempo change too
        const Timing::Plan quick = planOf(conv, 150);
        CHECK(std::abs(quick.notes.last().startMs - plan.notes.last().startMs / 1.5) <= 1.0);   // at 150%: no drift either
        const Timing::Plan slow = planOf(conv, 70);
        CHECK(std::abs(slow.notes.last().startMs - plan.notes.last().startMs / 0.7) <= 1.0);
    }
    // The sample in the project folder, when it's there (Rush E: 19,000 notes at 270 bpm).
    {
        QString path;
        for (const QFileInfo& fi : QDir(QStringLiteral(SHHH_SOURCE_DIR)).entryInfoList({"Rush E*.mid"}, QDir::Files)) path = fi.filePath();
        if (path.isEmpty()) {
            std::printf("  SKIPPED: no Rush E MIDI file in the project folder\n");
        } else {
            Midi::File rush;
            CHECK(Midi::parseFile(path, &rush, &err));
            const Midi::Conversion conv = Midi::convert(rush, Midi::Options{}, "Rush E.mid");
            // Every note there, once per moment: keys struck together on one key sound once.
            QSet<QPair<qint64, int>> unique;
            for (const Midi::Note& n : rush.notes) {
                int key = n.pitch - 36;
                while (key < 0) key += 12;
                while (key >= Notation::keyCount()) key -= 12;
                unique.insert({rush.tickToUs(n.tick), key});
            }
            int keys = 0;
            for (QChar ch : conv.text) keys += Notation::isNote(ch);
            CHECK_EQ(keys, int(unique.size()));
            CHECK(conv.events >= 4287);                                         // its 4,287 moments, none merged
            const Timing::Plan plan = planOf(conv, 100);
            const Timing::SourceTiming src = Timing::sourceFor(conv.timing, conv.text, conv.events);
            CHECK(src.valid && plan.notes.size() == conv.events);
            bool exact = true, tight = true;
            for (int i = 0; i < plan.notes.size(); ++i) {
                exact &= plan.notes[i].startMs == std::llround(src.onsetUs[i] / 1000.0);
                for (qint64 o : src.keyOffsetUs.value(i)) tight &= o <= 10000;
            }
            CHECK(exact && tight);
            CHECK(std::abs(plan.notes.last().startMs - rush.tickToUs(rush.notes.last().tick) / 1000.0) <= 1.0);   // ends when the file does
        }
    }
}

// --------------------------------------------- real input via the hook
#ifdef Q_OS_WIN
static bool g_focusLost = false;
// What was typed, as without Caps Lock: while it's on, Windows writes the same keys in the other case. (Piano
// games read the keys themselves, so shhh presses the same ones either way; and the tests leave your Caps Lock be.)
static QString asTyped(QString text) {
    if (GetKeyState(VK_CAPITAL) & 1) for (QChar& c : text) c = c.isUpper() ? c.toLower() : c.toUpper();
    return text;
}
class TypedInto : public QPlainTextEdit {
public:
    QString toPlainText() const { return asTyped(QPlainTextEdit::toPlainText()); }
};
static void sendVk(WORD vk, bool up) {
    if (!Windows::foregroundIsSelf()) { g_focusLost = true; return; } // never type into another app
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (up ? KEYEVENTF_KEYUP : 0);
    SendInput(1, &in, sizeof(INPUT));
}
#endif

static void testPlayback() {
    section("key-triggered playback (real SendInput + global hook)");
#ifdef Q_OS_WIN
    using A = Preferences::Action;
    auto& ap = Autoplayer::instance();
    auto& store = SheetStore::instance();
    auto& prefs = Preferences::instance();
    // Automatic with "the pause key starts playback": Start only gets ready (no countdown);
    // pausing and resuming keep it waiting; Stop ends the wait. (No keys needed for this part.)
    {
        QString e0;
        const QString armedId = store.create("Armed test", "a s d", &e0);
        CHECK(ap.loadSheet(armedId, &e0));
        prefs.setPauseKeyStarts(true);
        ap.setMode(Autoplayer::Mode::Automatic);
        CHECK(ap.start(&e0));
        CHECK(ap.active() && ap.armed() && ap.countdown() == 0);
        wait(450);
        CHECK(ap.position() == 0 && ap.armed());                    // nothing plays on its own
        ap.pause();
        CHECK(ap.paused() && ap.armed());
        CHECK(ap.resume(&e0) && ap.active() && ap.armed());
        wait(350);
        CHECK_EQ(ap.position(), 0);
        ap.stop();
        CHECK(!ap.armed() && ap.state() == Autoplayer::State::Stopped);
        prefs.setPauseKeyStarts(false);
        // Scheduling is Automatic's, on by default: a countdown first, the start delay, Schedule.
        CHECK(prefs.autoScheduling() && ap.schedulingAllowed());
        prefs.setAutoCountdownSec(3);
        CHECK(ap.start(&e0) && !ap.armed() && ap.countdown() == 3);
        ap.stop();
        prefs.setAutoCountdownSec(0);
        CHECK(ap.scheduleStart(10, &e0) && ap.scheduled());
        ap.cancelSchedule();
        // Turned off: no schedule, no start delay, no countdown — Start plays at once.
        prefs.setAutoScheduling(false);
        CHECK(!ap.schedulingAllowed() && !ap.scheduleStart(10, &e0) && !ap.scheduled());
        prefs.setStartDelaySec(5);
        CHECK(ap.start(&e0) && ap.active() && !ap.scheduled() && ap.countdown() == 0);   // the start delay is skipped
        ap.stop();
        prefs.setStartDelaySec(0);
        prefs.setAutoScheduling(true);                              // back to the default
        // Natural playing: off by default; on, now and then a note is missed or slips.
        CHECK(!prefs.natural().enabled);
        {
            QString notes;
            for (int k = 0; k < 120; ++k) notes += QStringLiteral("t y u ");
            CHECK(ap.loadSheet(store.create("Natural test", notes, &e0), &e0));
            auto misses = [&] { int n = 0; for (const auto& p : ap.plan().notes) n += p.automatic.miss != 0; return n; };
            CHECK_EQ(misses(), 0);
            NaturalPlaying nat;
            nat.enabled = true;
            nat.missPercent = 10;
            nat.doublePercent = 5;
            prefs.setNatural(nat);
            CHECK(misses() > 5 && misses() < 90);
            bool wrong = false, doubled = false;
            for (const auto& p : ap.plan().notes) { wrong |= p.automatic.miss == 2 && !p.automatic.wrongTo.isNull(); doubled |= p.automatic.strikes == 2; }
            CHECK(wrong && doubled);
            prefs.setOriginalTiming(true);                                // Original plays without it
            CHECK_EQ(misses(), 0);
            prefs.setOriginalTiming(false);
            // Each mode its own: Automatic's slips never reach Manual, and Manual's have their own chance.
            auto manualMisses = [&] { int n = 0; for (const auto& p : ap.plan().notes) n += p.manual.miss != 0; return n; };
            CHECK(misses() > 0 && manualMisses() == 0);
            nat.enabled = false;
            nat.manual.enabled = true;
            nat.manual.missPercent = 20;
            prefs.setNatural(nat);
            CHECK(misses() == 0 && manualMisses() > misses() && manualMisses() > 20);
            nat.manual.hesitatePercent = 30;
            nat.manual.hesitateMs = 400;
            prefs.setNatural(nat);
            bool hesitated = false, drifted = false;
            for (const auto& p : ap.plan().notes) {
                hesitated |= p.manual.why.join(' ').contains("hesitation");
                drifted |= p.gapWhy.join(' ').contains("drift") || p.gapWhy.join(' ').contains("hesitation");
            }
            CHECK(hesitated && !drifted);                                 // Manual's hesitation: after the press, never Automatic's gaps
            // Settings saved before each mode had its own: Manual starts from Automatic's, on when "in Manual playback too" was.
            QJsonObject old{{"enabled", true}, {"missPercent", 6}, {"manualToo", true}};
            CHECK(NaturalPlaying::fromJson(old).manual.enabled && NaturalPlaying::fromJson(old).manual.missPercent == 6);
            old["manualToo"] = false;
            CHECK(!NaturalPlaying::fromJson(old).manual.enabled);
            CHECK(NaturalPlaying::fromJson(nat.toJson()) == nat);
            prefs.setNatural(NaturalPlaying{});
            CHECK_EQ(misses(), 0);
            const QString nid = ap.sheetId();
            CHECK(ap.loadSheet(armedId, &e0));                           // back to the sheet the next checks use
            store.remove(nid);
        }
        // Zero is no schedule: nothing starts by itself.
        CHECK(!ap.scheduleStart(0, &e0) && !ap.scheduled() && !e0.isEmpty());
        // Tempo: "a s d" is 300 ms a note, 200 BPM; a tempo sets the speed, never the sheet.
        CHECK(std::abs(ap.writtenBpm() - 200.0) < 0.5 && ap.bpm() == 200);
        ap.setBpm(100);
        CHECK(prefs.speedPercent() == 50 && ap.bpm() == 100 && ap.text() == "a s d");
        CHECK_EQ(ap.plan().notes[1].gapMs, 600);
        prefs.setSpeedPercent(100);
        ap.setMode(Autoplayer::Mode::Manual);
        ap.unload();
        store.remove(armedId);
    }
    TypedInto target;
    target.setWindowTitle("shhh test target");
    target.resize(400, 200);
    target.show();
    target.activateWindow();
    target.raise();
    target.setFocus();
    wait(400);
    if (!Windows::foregroundIsSelf() || !target.hasFocus()) {
        std::printf("  SKIPPED: the test window couldn't take keyboard focus (another app is in front)\n");
        return;
    }
    ap.allowSelfTarget = true;                     // the test window stands in for the piano game
    KeyListener::instance().acceptInjected = true; // so SendInput can play the user's keys
    auto tap = [](WORD vk, int holdMs = 15) { sendVk(vk, false); wait(holdMs); sendVk(vk, true); wait(120); };

    QString err;
    const QString id = store.create("Playback test", "a [sd] G {gh} 1 !", &err);
    CHECK(ap.loadSheet(id, &err));
    CHECK_EQ(ap.total(), 6);

    // Not started: the trigger does nothing (and '=' is typed normally).
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("="));
    CHECK_EQ(ap.position(), 0);
    target.clear();

    // System-wide (the default) needs no target window.
    CHECK(prefs.targetMode() == Preferences::TargetMode::SystemWide && prefs.targetExe().isEmpty());
    CHECK(ap.start(&err));
    CHECK(ap.active() && KeyListener::instance().installed());
    tap(VK_OEM_PLUS, 20);
    CHECK_EQ(ap.position(), 1);
    CHECK_EQ(target.toPlainText(), QString("a"));      // '=' itself was kept from the app

    // Holding the trigger with auto-repeat plays only one note.
    sendVk(VK_OEM_PLUS, false); wait(30); sendVk(VK_OEM_PLUS, false); wait(30); sendVk(VK_OEM_PLUS, false);
    wait(60); sendVk(VK_OEM_PLUS, true); wait(120);
    CHECK_EQ(ap.position(), 2);
    CHECK_EQ(target.toPlainText(), QString("asd"));    // chord: both keys

    // A second trigger binding (F6) does the same thing.
    CHECK(prefs.addKey(A::Trigger, VK_F6).isEmpty());
    tap(VK_F6);
    CHECK_EQ(target.toPlainText(), QString("asdG"));   // black key via Shift
    tap(VK_OEM_PLUS);
    wait(200);                                         // run: h follows g after 100 ms
    CHECK_EQ(target.toPlainText(), QString("asdGgh"));
    CHECK_EQ(ap.position(), 4);

    // Both restart bindings jump back to the first note.
    tap(VK_OEM_7);
    CHECK_EQ(ap.position(), 0);
    CHECK(!target.toPlainText().contains('\''));
    CHECK(prefs.addKey(A::Restart, VK_F8).isEmpty());
    tap(VK_F6);
    CHECK_EQ(ap.position(), 1);
    tap(VK_F8);
    CHECK_EQ(ap.position(), 0);
    for (int i = 0; i < 4; ++i) tap(i % 2 ? VK_F6 : VK_OEM_PLUS);
    wait(200);
    target.clear();
    tap(VK_OEM_PLUS);
    tap(VK_F6);
    CHECK_EQ(target.toPlainText(), QString("1!"));
    CHECK_EQ(ap.position(), 6);
    CHECK(ap.state() == Autoplayer::State::Finished);  // end of sheet
    CHECK(!KeyListener::instance().installed());
    tap(VK_OEM_PLUS);                                  // no longer listening
    CHECK_EQ(target.toPlainText(), QString("1!="));

    // Stop resets the session immediately.
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);
    CHECK_EQ(ap.position(), 1);
    ap.stop();
    CHECK(ap.state() == Autoplayer::State::Stopped && ap.position() == 0);
    CHECK(!KeyListener::instance().installed());
    CHECK(prefs.removeKey(A::Trigger, 1).isEmpty());   // drop F6
    CHECK(prefs.removeKey(A::Restart, 1).isEmpty());   // drop F8

    // Holding the trigger holds the note: down while the key is, up the moment it comes up.
    prefs.setHoldNote(true);
    target.clear();
    CHECK(ap.start(&err));
    sendVk(VK_OEM_PLUS, false);
    wait(250);
    CHECK_EQ(target.toPlainText(), QString("a"));
    CHECK_EQ(KeySender::instance().keysDown(), 1);     // still down, long after the 30 ms key hold
    sendVk(VK_OEM_PLUS, true);
    wait(60);
    CHECK_EQ(KeySender::instance().keysDown(), 0);
    tap(VK_OEM_PLUS);                                  // a quick tap: a quick note
    wait(40);
    CHECK(target.toPlainText() == "asd" && KeySender::instance().keysDown() == 0);
    sendVk(VK_OEM_PLUS, false);                        // held, then the session stops: nothing stays down
    wait(80);
    CHECK_EQ(KeySender::instance().keysDown(), 1);
    ap.stop();
    CHECK_EQ(KeySender::instance().keysDown(), 0);
    sendVk(VK_OEM_PLUS, true);
    wait(120);
    // The last note too: still held after the sheet ends, until the trigger comes up.
    {
        QString e1;
        const QString lastId = store.create("Last note test", "a s", &e1);
        CHECK(ap.loadSheet(lastId, &e1) && ap.start(&e1));
        tap(VK_OEM_PLUS);
        sendVk(VK_OEM_PLUS, false);
        wait(250);
        CHECK(ap.state() == Autoplayer::State::Finished);
        CHECK(KeySender::instance().keysDown() == 1 && KeyListener::instance().installed() && ap.notesHeld() == 1);
        sendVk(VK_OEM_PLUS, true);
        wait(80);
        CHECK(KeySender::instance().keysDown() == 0 && !KeyListener::instance().installed() && ap.notesHeld() == 0);
        CHECK(ap.loadSheet(id, &e1));
        store.remove(lastId);
    }
    // Chords and runs are held too: every key of a [chord], and every note of a {run} that
    // starts while the trigger is down, stays down until it comes up.
    {
        QString e1;
        const QString groupId = store.create("Held groups test", "[as] {df} g", &e1);
        CHECK(ap.loadSheet(groupId, &e1) && ap.start(&e1));
        sendVk(VK_OEM_PLUS, false);
        wait(250);
        CHECK_EQ(KeySender::instance().keysDown(), 2);   // both keys of the chord
        sendVk(VK_OEM_PLUS, true);
        wait(80);
        CHECK_EQ(KeySender::instance().keysDown(), 0);
        sendVk(VK_OEM_PLUS, false);
        wait(250);                                        // the run's second note comes 100 ms after the first
        CHECK_EQ(KeySender::instance().keysDown(), 2);    // both notes of the run, still down
        sendVk(VK_OEM_PLUS, true);
        wait(80);
        CHECK_EQ(KeySender::instance().keysDown(), 0);
        // Instant press: nothing is held, whatever the trigger does.
        prefs.setInstantPress(true);
        sendVk(VK_OEM_PLUS, false);
        wait(120);
        CHECK_EQ(KeySender::instance().keysDown(), 0);
        sendVk(VK_OEM_PLUS, true);
        wait(60);
        prefs.setInstantPress(false);
        ap.stop();
        CHECK(ap.loadSheet(id, &e1));
        store.remove(groupId);
    }
    prefs.setHoldNote(false);

    // Automatic, started by the pause key: Start gets ready, the pause key plays at once.
    prefs.setPauseKeyStarts(true);
    ap.setMode(Autoplayer::Mode::Automatic);
    target.clear();
    CHECK(ap.start(&err) && ap.armed());
    wait(400);
    CHECK(target.toPlainText().isEmpty() && ap.position() == 0);
    tap(VK_OEM_5);
    CHECK(!ap.armed());
    wait(700);
    CHECK(target.toPlainText().startsWith("a") && ap.position() >= 2);
    CHECK(!target.toPlainText().contains('\\'));    // the pause key itself was kept from the app
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    prefs.setPauseKeyStarts(false);
    target.clear();

    // Hold to play: Automatic waits for the pause key, plays while it's held, stops when it's let go.
    prefs.setHoldToRun(true);
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.start(&err) && ap.armed());
    wait(400);
    CHECK(target.toPlainText().isEmpty() && ap.position() == 0);
    sendVk(VK_OEM_5, false);
    wait(450);
    CHECK(!ap.armed() && ap.active() && ap.position() >= 1);
    sendVk(VK_OEM_5, true);
    wait(60);
    CHECK(ap.paused());
    {
        const int at = ap.position();
        wait(500);
        CHECK_EQ(ap.position(), at);                    // nothing plays while it's up
        sendVk(VK_OEM_5, false);
        wait(450);
        CHECK(ap.active() && ap.position() > at);       // held again: carries on from there
        sendVk(VK_OEM_5, true);
        wait(60);
        CHECK(ap.paused());
    }
    CHECK(!target.toPlainText().contains('\\'));    // the pause key itself was kept from the app
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    prefs.setHoldToRun(false);
    target.clear();

    // Pause keeps the place, and trigger keys reach the app normally while paused.
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);                                  // a
    ap.pause();
    CHECK(ap.paused() && KeyListener::instance().installed() && ap.position() == 1);   // listening only for the pause key
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("a="));
    CHECK(ap.resume(&err) && ap.active() && KeyListener::instance().installed());
    tap(VK_OEM_PLUS);                                  // [sd]
    CHECK_EQ(target.toPlainText(), QString("a=sd"));
    // Seeking moves the position without playing; the next press plays the chosen note.
    CHECK(ap.seek(4));                                 // "1"
    CHECK_EQ(target.toPlainText(), QString("a=sd"));
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("a=sd1"));
    CHECK(!ap.seek(99) && !ap.seek(-1));
    // Section loop: [sd] and G repeat; the restart key goes back to the loop's start.
    ap.setLoop(1, 2);
    CHECK(ap.loopEnabled() && ap.loopFirst() == 1 && ap.loopLast() == 2);
    ap.seek(1);
    target.clear();
    for (int i = 0; i < 5; ++i) tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("sdGsdGsd"));
    CHECK_EQ(ap.position(), 2);
    tap(VK_OEM_7);
    CHECK_EQ(ap.position(), 1);
    ap.setLoopEnabled(false);
    CHECK(!ap.loopEnabled() && ap.hasLoop());         // off, but the section is remembered
    ap.clearLoop();
    ap.stop();
    // That session is in the history, with what was actually played.
    {
        const auto& sessions = PlaybackHistory::instance().all();
        CHECK(!sessions.isEmpty());
        if (!sessions.isEmpty()) {
            const PlaybackSession& last = sessions.first();
            CHECK_EQ(last.notesPlayed, 8);
            CHECK(last.sectionLoop && last.loops == 2 && !last.completed);
            CHECK(last.sheetName == "Playback test" && last.profileName == "Normal" && last.target == "System-wide");
        }
    }
    // A note chosen while stopped is where Start begins.
    CHECK(ap.seek(3));                                 // {gh}
    CHECK(ap.state() == Autoplayer::State::Stopped && ap.position() == 3);
    CHECK(ap.start(&err) && ap.position() == 3);
    target.clear();
    tap(VK_OEM_PLUS);
    wait(200);
    CHECK_EQ(target.toPlainText(), QString("gh"));
    ap.stop();
    // A faster profile plays runs faster.
    prefs.setActiveProfile("fast");
    CHECK_EQ(prefs.runSpacingMs(), 60);
    prefs.setActiveProfile("normal");

    // Repeat key ([): with the Key Repeater off (the default), one strike per press, however long it's held.
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);                                  // a
    CHECK(!prefs.keyRepeater().enabled);
    sendVk(VK_OEM_4, false); wait(300); sendVk(VK_OEM_4, true); wait(80);
    CHECK_EQ(target.toPlainText(), QString("aa"));
    CHECK_EQ(ap.position(), 1);                        // repeating never advances
    // With the Key Repeater on, holding it keeps striking: after the pause, at the interval.
    KeyRepeater kr = prefs.keyRepeater();
    kr.enabled = true;
    kr.initialDelayMs = 60;
    kr.intervalMs = 60;
    prefs.setKeyRepeater(kr);
    target.clear();
    sendVk(VK_OEM_4, false); wait(200); sendVk(VK_OEM_4, true); wait(80);
    const int strikes = int(target.toPlainText().count('a'));
    CHECK(strikes >= 3 && strikes <= 6);               // at once, then every 60 ms while held
    if (strikes < 3 || strikes > 6) std::printf("    strikes: %d\n", strikes);
    CHECK(!target.toPlainText().contains('['));        // the key itself is kept from the app
    CHECK_EQ(ap.position(), 1);
    // Holding a trigger key plays on through the notes, and stops when it's released.
    tap(VK_OEM_7);                                     // back to the start
    CHECK_EQ(ap.position(), 0);
    kr.initialDelayMs = 100;
    kr.intervalMs = 80;
    prefs.setKeyRepeater(kr);
    target.clear();
    sendVk(VK_OEM_PLUS, false); wait(290); sendVk(VK_OEM_PLUS, true); wait(120);
    const int heldTo = ap.position();
    CHECK(heldTo >= 3 && heldTo <= 5);                 // a at once, then one note every 80 ms after 100 ms
    if (heldTo < 3 || heldTo > 5) std::printf("    held to: %d\n", heldTo);
    wait(250);
    CHECK_EQ(ap.position(), heldTo);                   // released: no more
    CHECK(!target.toPlainText().contains('='));
    // …or strikes the same note again.
    kr.hold = KeyRepeater::Hold::SameNote;
    prefs.setKeyRepeater(kr);
    tap(VK_OEM_7);
    target.clear();
    sendVk(VK_OEM_PLUS, false); wait(290); sendVk(VK_OEM_PLUS, true); wait(120);
    CHECK(ap.position() == 1 && target.toPlainText().count('a') >= 3);
    // Only the trigger keys chosen repeat.
    CHECK(prefs.addKey(A::Trigger, VK_F6).isEmpty());
    kr.hold = KeyRepeater::Hold::NextNote;
    kr.keys = {VK_F6};
    prefs.setKeyRepeater(kr);
    tap(VK_OEM_7);
    sendVk(VK_OEM_PLUS, false); wait(290); sendVk(VK_OEM_PLUS, true); wait(120);
    CHECK_EQ(ap.position(), 1);
    CHECK(prefs.removeKey(A::Trigger, int(prefs.keys(A::Trigger).indexOf(VK_F6))).isEmpty());
    prefs.setKeyRepeater(KeyRepeater{});
    // Previous key (]): back to the note before the one just played — and it plays it.
    tap(VK_OEM_7);
    tap(VK_OEM_PLUS);                                  // a
    tap(VK_OEM_PLUS);                                  // [sd]
    CHECK_EQ(ap.position(), 2);
    target.clear();
    tap(VK_OEM_6);
    CHECK(ap.position() == 1 && target.toPlainText() == "a");
    tap(VK_OEM_PLUS);                                  // carries on from there, in step
    CHECK(ap.position() == 2 && target.toPlainText() == "asd");
    // When set to, it only moves back.
    prefs.setPreviousPlays(false);
    target.clear();
    tap(VK_OEM_6);
    CHECK(ap.position() == 1 && target.toPlainText().isEmpty());
    prefs.setPreviousPlays(true);
    // Pause key (\): pause and resume; while paused the trigger reaches the app.
    tap(VK_OEM_5);
    CHECK(ap.paused() && KeyListener::instance().installed());
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("="));
    tap(VK_OEM_5);
    CHECK(ap.active());
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("=sd"));
    ap.stop();
    // Queue: when the sheet finishes, the next one is loaded and listening carries on.
    const QString qid = store.create("Queued", "q w", &err);
    ap.enqueue(qid);
    CHECK(ap.queue() == QStringList{qid});
    CHECK(ap.start(&err) && ap.seek(5));
    target.clear();
    tap(VK_OEM_PLUS);                                  // the last note
    wait(60);
    CHECK(ap.sheetId() == qid && ap.active() && ap.position() == 0 && ap.queue().isEmpty());
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("!q"));
    ap.stop();
    CHECK(ap.loadSheet(id, &err));
    // Restarting a finished sheet plays it again from the top.
    CHECK(ap.start(&err) && ap.seek(5));
    tap(VK_OEM_PLUS);
    CHECK(ap.state() == Autoplayer::State::Finished);
    ap.restart();
    CHECK(ap.active() && ap.position() == 0);
    ap.stop();
    // The Manual Humanizer's press delay holds the note back after the key.
    ManualProfile rep = HumanizerStore::instance().manual();
    rep.press = DelayPattern(260);
    HumanizerStore::instance().saveManual(rep);
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);
    CHECK(target.toPlainText().isEmpty());
    wait(260);
    CHECK_EQ(target.toPlainText(), QString("a"));
    ap.stop();
    HumanizerStore::instance().removeManual(HumanizerStore::instance().activeManualId());
    // A humanized chord at the very end still finishes: the sheet waits for its late keys.
    {
        ManualProfile spread = HumanizerStore::instance().manual();
        spread.roll = DelayPattern(250);
        HumanizerStore::instance().saveManual(spread);
        const QString endId = store.create("Ends on a chord", "a [sd]", &err);
        CHECK(ap.loadSheet(endId, &err) && ap.start(&err));
        target.clear();
        tap(VK_OEM_PLUS);
        tap(VK_OEM_PLUS);                                  // the chord: s at once, d 250 ms later
        CHECK(ap.state() == Autoplayer::State::Active);    // not finished while d is still to come
        wait(320);
        CHECK_EQ(target.toPlainText(), QString("asd"));
        CHECK(ap.state() == Autoplayer::State::Finished);
        HumanizerStore::instance().removeManual(HumanizerStore::instance().activeManualId());
        CHECK(ap.loadSheet(id, &err));
        store.remove(endId);
    }

    // Automatic mode: the whole sheet plays by itself, timed by the Automatic Humanizer.
    AutoProfile quick = HumanizerStore::instance().automatic();
    quick.baseDelayMs = 120;
    quick.countdownSec = 0;
    quick.dashPauseMs = quick.linePauseMs = 0;
    quick.run = DelayPattern(40);
    const QString autoId = HumanizerStore::instance().saveAuto(quick);
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(prefs.playbackMode() == Preferences::PlaybackMode::Automatic);
    target.clear();
    int started = 0;
    auto conn = QObject::connect(&ap, &Autoplayer::noteStarted, [&](int) { ++started; });
    CHECK(ap.start(&err));
    wait(1200);
    QObject::disconnect(conn);
    CHECK_EQ(target.toPlainText(), QString("asdGgh1!"));
    CHECK(ap.state() == Autoplayer::State::Finished && started == 6);
    // A trigger key ends Automatic playback (and isn't typed into the game).
    target.clear();
    CHECK(ap.start(&err));
    wait(150);
    tap(VK_OEM_PLUS);
    CHECK(ap.state() == Autoplayer::State::Stopped && !target.toPlainText().contains('='));
    // Speed applies live: at 200% the same sheet takes about half as long.
    prefs.setSpeedPercent(200);
    target.clear();
    CHECK(ap.start(&err));
    wait(560);
    CHECK(ap.state() == Autoplayer::State::Finished && target.toPlainText() == "asdGgh1!");
    prefs.setSpeedPercent(100);
    // The queue carries Automatic playback on into the next sheet.
    const QString qa = store.create("Queued auto", "z", &err);
    ap.enqueue(qa);
    target.clear();
    CHECK(ap.start(&err));
    wait(2400);
    CHECK(target.toPlainText() == "asdGgh1!z" && ap.sheetId() == qa);
    ap.stop();
    CHECK(ap.loadSheet(id, &err));
    store.remove(qa);
    store.remove(qid);
    // The previous-note key jumps back, plays that note and carries on (at 40%: 300 ms apart).
    prefs.setSpeedPercent(40);
    target.clear();
    CHECK(ap.start(&err));
    wait(750);                                         // a, [sd], G played; {gh} is due at 900
    tap(VK_OEM_6);                                     // back to [sd], played at once, then G again…
    wait(1500);
    CHECK_EQ(target.toPlainText(), QString("asdGsdGgh1!"));
    ap.stop();
    prefs.setSpeedPercent(100);
    // Pause, the unused trigger, and a jump while paused.
    target.clear();
    CHECK(ap.start(&err));
    wait(60);
    tap(VK_OEM_5);
    CHECK(ap.paused());
    const int pausedAt = ap.position();
    wait(400);
    CHECK_EQ(ap.position(), pausedAt);                 // nothing moves while paused
    tap(VK_OEM_PLUS);
    CHECK(target.toPlainText().endsWith('='));         // in Automatic mode the trigger key is the game's
    CHECK(ap.seek(4));                                 // jump to "1"
    tap(VK_OEM_5);                                     // resume from there
    wait(700);
    CHECK(target.toPlainText().endsWith("1!"));
    ap.stop();
    // With scheduling on for Automatic, a countdown leaves time to switch to the game.
    prefs.setAutoScheduling(true);
    prefs.setAutoCountdownSec(1);
    target.clear();
    CHECK(ap.start(&err) && ap.countdown() == 1);
    wait(500);
    CHECK(target.toPlainText().isEmpty());
    wait(800);
    CHECK(target.toPlainText().startsWith('a'));
    ap.stop();
    prefs.setAutoScheduling(false);
    target.clear();
    CHECK(ap.start(&err) && ap.countdown() == 0);   // off: at once
    ap.stop();
    prefs.setAutoScheduling(true);                  // back to the default
    prefs.setAutoCountdownSec(0);                   // (no countdown in the checks below)

    // Scheduled start (Automatic's): Stopped, counting down, then playing by itself.
    CHECK(ap.scheduleStart(1, &err) && ap.scheduled() && ap.scheduledIn() == 1 && ap.state() == Autoplayer::State::Stopped);
    wait(1200);
    CHECK(!ap.scheduled() && ap.active());
    CHECK(!ap.scheduleStart(5, &err) && err.contains("Already playing"));
    ap.stop();
    CHECK(ap.scheduleStart(5, &err));
    ap.cancelSchedule();
    CHECK(!ap.scheduled() && ap.state() == Autoplayer::State::Stopped);
    // A start delay turns Start into a countdown; Start again goes at once.
    prefs.setStartDelaySec(3);
    CHECK(ap.start(&err) && ap.scheduled() && ap.scheduledIn() == 3 && !ap.active());
    CHECK(ap.start(&err) && ap.active() && !ap.scheduled());
    ap.stop();
    prefs.setStartDelaySec(0);
    // Manual never schedules: no Schedule, no start delay.
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(!ap.scheduleStart(1, &err) && err.contains("Automatic"));
    prefs.setStartDelaySec(3);
    CHECK(ap.start(&err) && ap.active() && !ap.scheduled());
    ap.stop();
    prefs.setStartDelaySec(0);
    HumanizerStore::instance().removeAuto(autoId);

    // Target window mode: notes only reach the chosen program.
    prefs.setTargetMode(Preferences::TargetMode::Window);
    CHECK(!ap.start(&err));                            // no window chosen yet
    prefs.setTarget("shhh_tests.exe", "test");
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("a"));      // it's the focused target
    prefs.setTarget("some-other-game.exe", "Other");   // focus is now on a non-target app
    tap(VK_OEM_PLUS);
    CHECK_EQ(ap.position(), 1);                        // ignored
    CHECK_EQ(target.toPlainText(), QString("a="));     // and not consumed either
    ap.stop();
    prefs.setTarget({}, {});
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);

    // System-wide never sends notes into shhh's own windows.
    ap.allowSelfTarget = false;
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);
    CHECK_EQ(ap.position(), 0);
    CHECK_EQ(target.toPlainText(), QString("="));
    ap.stop();
    ap.allowSelfTarget = true;

    // Octave and transpose combine into one shift: t (C4) +1 octave −2 semitones = P (A#4).
    const QString pid = store.create("Pitch test", "t", &err);
    CHECK(ap.loadSheet(pid, &err));
    prefs.setOctave(1);
    prefs.setTranspose(-2);
    CHECK_EQ(ap.sheet().events[0].display(), QString(Notation::keyAt(Notation::pitchOf('t') + 10)));
    target.clear();
    CHECK(ap.start(&err));
    tap(VK_OEM_PLUS);
    CHECK_EQ(target.toPlainText(), QString("P"));
    ap.stop();
    prefs.setOctave(0);
    prefs.setTranspose(0);
    CHECK_EQ(ap.sheet().events[0].display(), QString("t"));

    store.remove(id);
    store.remove(pid);
    ap.allowSelfTarget = false;
    KeyListener::instance().acceptInjected = false;
    if (g_focusLost)
        std::printf("  NOTE: another window took focus during this section, so keys stopped being sent;\n"
                    "        failures above are from the interruption. Re-run without touching the PC.\n");
#else
    std::printf("  SKIPPED: Windows only\n");
#endif
}

// ------------------------------------------------- natural input and modes
static void natKeyDown(quint32 vk, quint32 mods = 0, bool repeat = false) {
    emit KeyListener::instance().pressed(vk, repeat, mods, KeyListener::nowMs());
}
static void natKeyUp(quint32 vk) { emit KeyListener::instance().released(vk); }
// Keys pressed together: each goes down, then each comes up.
static void natChord(std::initializer_list<quint32> vks, quint32 mods = 0) {
    for (quint32 vk : vks) natKeyDown(vk, mods);
    for (quint32 vk : vks) natKeyUp(vk);
}

static void testNatural() {
    section("Natural input: recognition, chords, case, Note Assist, playing with any keys, Natural mode");
    using NaturalInput::compare;
    // ---- matching an attempt against the note
    {
        const auto r = compare("qet", "qets", false);
        CHECK(r.hit == "qet" && r.missing.isEmpty() && r.extra == "s" && r.complete());
        const auto c = compare("E", "e", false);
        CHECK(!c.complete() && c.missing == "E" && c.wrongCase == "e");
        CHECK(compare("E", "e", true).complete() && compare("e", "E", true).complete());   // either case, when it's on
        CHECK(compare("qe", "eq", false).complete());                                       // a chord's keys in any order
        CHECK(compare("q", "qq", false).extra.isEmpty());                                   // a key counts once
        CHECK(NaturalInput::base('Q') == QChar('q') && NaturalInput::same('e', 'E', true) && !NaturalInput::same('e', 'E', false));
        CHECK(NaturalInput::keyFor('Q', false) == QChar('q') && NaturalInput::keyFor('Q', true) == QChar('Q'));
        CHECK(NaturalInput::keyFor(0x74, false).isNull());                                  // F5 types no note
        CHECK(NaturalInput::distance('t', 'r') == 1 && NaturalInput::distance('t', '#') == -1);
    }
    // ---- Note Assist decisions
    {
        NaturalInput::AssistSettings s;
        s.enabled = true;
        s.strength = 50;
        CHECK_EQ(NaturalInput::assist("qet", compare("qet", "qe", false), s), QString("t"));   // two of three: shhh plays the third
        s.strength = 10;
        CHECK(NaturalInput::assist("qet", compare("qet", "qe", false), s).isEmpty());          // at 10% almost all of it is needed
        s.strength = 50;
        s.partial = false;
        CHECK(NaturalInput::assist("qet", compare("qet", "qe", false), s).isEmpty());          // partial chords: off
        s.partial = true;
        s.chords = false;
        CHECK(NaturalInput::assist("qet", compare("qet", "qe", false), s).isEmpty());          // single notes only
        s.chords = true;
        CHECK_EQ(NaturalInput::assist("t", compare("t", "r", false), s), QString("t"));        // r is a semitone from t
        s.tolerance = 0;
        CHECK(NaturalInput::assist("t", compare("t", "r", false), s).isEmpty());
        s.tolerance = 1;
        s.missed = false;
        CHECK(NaturalInput::assist("t", compare("t", "r", false), s).isEmpty());
        s.missed = true;
        CHECK(NaturalInput::assist("t", compare("t", "p", false), s).isEmpty());               // far off: no help
        s.strength = 100;
        s.intensity = 50;
        CHECK_EQ(NaturalInput::assist("qety", compare("qety", "q", false), s), QString("et"));  // half of the three missing, rounded up
        CHECK(NaturalInput::assist("qet", compare("qet", "qet", false), s).isEmpty());         // nothing missing, nothing played
        s.enabled = false;
        CHECK(NaturalInput::assist("qet", compare("qet", "qe", false), s).isEmpty());
    }
    // ---- grouping presses into attempts
    {
        NaturalInput::KeyGrouper g;
        g.windowMs = 60;
        QVector<int> sizes;
        int absorbed = 0;
        g.complete = [](const QVector<NaturalInput::Press>& k) { return k.size() >= 3; };
        g.resolved = [&](const QVector<NaturalInput::Press>& k) { sizes << int(k.size()); };
        g.absorbed = [&](const NaturalInput::Press&) { ++absorbed; };
        g.press({'Q', QChar('q'), 1000});
        g.press({'I', QChar('i'), 1010});
        CHECK(sizes.isEmpty() && g.collecting());
        g.press({'P', QChar('p'), 1020});
        CHECK(sizes == QVector<int>{3});                         // complete: at once, without waiting
        g.press({'S', QChar('s'), 1030});
        CHECK(sizes.size() == 1 && absorbed == 1);              // a fourth key with them belongs to them
        g.press({'Q', QChar('q'), 1035});
        CHECK(absorbed == 1);                                    // still held: never counted twice
        g.release('Q');
        g.press({'F', QChar('f'), 1200});                        // well after: a new attempt
        CHECK(sizes.size() == 1 && g.collecting() && g.deadline() == 1260);
        g.expire(1259);
        CHECK(sizes.size() == 1);
        g.expire(1260);
        CHECK(sizes == (QVector<int>{3, 1}));                     // alone, once its window ran out
    }
    // ---- note identifiers: the same as ever, without a regular expression per note
    {
        const QString text = QStringLiteral("a [s") + QChar(0x00A0) + QStringLiteral("d] {f") + QChar(0x0D) + QStringLiteral("g}\n|  h ")
                             + QChar(0x0B) + QStringLiteral("[j\tk] a a");
        const Notation::Sheet sheet = Notation::parse(text);
        QStringList reference;
        QHash<QString, int> seen;
        for (const auto& e : sheet.events) {
            QString key = text.mid(e.start, e.length);
            key.remove(QRegularExpression(QStringLiteral("\\s")));
            if (key.isEmpty()) key = e.display();
            reference << QStringLiteral("%1#%2").arg(key).arg(++seen[key]);
        }
        CHECK(!reference.isEmpty() && Timing::noteIds(text, sheet) == reference);
    }
    // ---- settings: kept, cleaned, carried by configurations
    {
        NaturalMode n;
        CHECK(!n.ignoreCase && !n.assist.enabled && n.allowSkip && n.wrong == NaturalMode::Wrong::Wait);   // the defaults
        n.ignoreCase = true;
        n.assist.strength = 70;
        n.chordWindowMs = 9999;
        const NaturalMode back = NaturalMode::fromJson(n.toJson());
        CHECK(back.ignoreCase && back.assist.strength == 70 && back.chordWindowMs == 400);
        AnyKeyInput a;
        CHECK(!a.enabled && a.keys == AnyKeyInput::KeySet::Piano);
        a.custom = QStringLiteral("AsDf ;a");
        CHECK_EQ(AnyKeyInput::fromJson(a.toJson()).custom, QString("asdf;"));
        CHECK(Preferences::modeFromKey("natural") == Preferences::PlaybackMode::Natural && Preferences::modeKey(Preferences::PlaybackMode::Natural) == "natural");
        CHECK(Preferences::modeFromKey("something") == Preferences::PlaybackMode::Manual);
    }

    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    sender.simulate = true;   // Note Assist and any keys "play" into a list here, never into another window
    sender.sent.clear();
    ap.allowSelfTarget = true;
    QString err;
    auto load = [&](const QString& name, const QString& text) {
        const QString id = SheetStore::instance().create(name, text, &err);
        CHECK(ap.loadSheet(id, &err));
        return id;
    };
    QStringList made;

    // ---- Natural mode: you play, shhh follows (the sheet from the request: [qet] e t [et])
    prefs.setNaturalMode(NaturalMode{});
    made << load("Natural test", "[qet] e t [et]");
    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(ap.natural() && onDisk("playback/mode").toString() == "natural");
    CHECK(Config::capture().value("mode").toString() == "natural" && Config::capture().contains("naturalMode"));
    CHECK(ap.start(&err));
    wait(400);
    CHECK(ap.position() == 0 && sender.sent.isEmpty());                 // it never plays the sheet by itself
    CHECK(!KeyListener::instance().consume('Q', 0, true, false));                     // your piano keys reach the game
    CHECK(KeyListener::instance().consume(prefs.keys(Preferences::Action::Trigger).first(), 0, true, false));   // the skip key doesn't
    natChord({'Q', 'E', 'T'});                                           // a chord, its keys together
    CHECK_EQ(ap.position(), 1);
    CHECK(ap.noteStatus(0) == Autoplayer::NoteStatus::Correct && ap.lastHeard().kind == Autoplayer::Heard::Correct);
    wait(100);
    natChord({'R'});                                                     // wrong: red, and it waits
    wait(120);
    CHECK(ap.position() == 1 && ap.noteStatus(1) == Autoplayer::NoteStatus::Wrong && ap.lastHeard().kind == Autoplayer::Heard::Wrong);
    natChord({'E'});
    CHECK(ap.position() == 2 && ap.noteStatus(1) == Autoplayer::NoteStatus::Correct);
    wait(100);
    CHECK(ap.skip(&err));                                                // skipping (the trigger key does the same)
    CHECK(ap.position() == 3 && ap.noteStatus(2) == Autoplayer::NoteStatus::Skipped);
    natChord({'E'});                                                     // part of [et]: waits for the rest
    wait(120);
    CHECK(ap.position() == 3 && ap.naturalHave() == "e" && ap.lastHeard().kind == Autoplayer::Heard::Partial);
    if (!(ap.position() == 3 && ap.naturalHave() == "e" && ap.lastHeard().kind == Autoplayer::Heard::Partial))
        std::printf("  FAILINFO position %d have \"%s\" heard %d\n", ap.position(), qPrintable(ap.naturalHave()), int(ap.lastHeard().kind));
    natChord({'T'});
    CHECK(ap.state() == Autoplayer::State::Finished && ap.noteStatus(3) == Autoplayer::NoteStatus::Correct);
    {
        const auto& st = ap.naturalStats();
        CHECK(st.correct == 3 && st.skipped == 1 && st.mistakes == 1 && st.wrong == 0);
    }
    CHECK(sender.sent.isEmpty());                                        // and shhh played nothing at all
    // Shortcuts are left alone; a key held down counts once.
    CHECK(ap.start(&err) && ap.position() == 0);
    natChord({'Q', 'E', 'T'}, NaturalInput::Ctrl);
    wait(120);
    CHECK(ap.position() == 0 && ap.lastHeard().kind == Autoplayer::Heard::None);
    natKeyDown('Q');
    natKeyDown('Q', 0, true);
    natKeyDown('Q');
    wait(120);
    CHECK(ap.position() == 0 && ap.naturalHave() == "q");               // one q, not three
    natKeyUp('Q');
    ap.stop();

    // ---- upper and lowercase: Shift matters unless either case counts
    made << load("Case test", "E t");
    CHECK(ap.start(&err));
    natChord({'E'});                                                     // e for E: wrong
    wait(120);
    CHECK(ap.position() == 0 && ap.noteStatus(0) == Autoplayer::NoteStatus::Wrong);
    natChord({'E'}, NaturalInput::Shift);                                // E: right
    CHECK_EQ(ap.position(), 1);
    wait(100);
    {
        NaturalMode nm = prefs.naturalMode();
        nm.ignoreCase = true;
        prefs.setNaturalMode(nm);
    }
    natChord({'T'}, NaturalInput::Shift);                                // T for t, either case counting
    CHECK(ap.state() == Autoplayer::State::Finished && ap.noteStatus(1) == Autoplayer::NoteStatus::Correct);
    prefs.setNaturalMode(NaturalMode{});

    // ---- quick notes one after another are each a note; playing ahead keeps your place
    made << load("Ahead test", "a s d f");
    CHECK(ap.start(&err));
    natKeyDown('A');
    natKeyDown('S');                                                     // the next note, right away
    natKeyUp('A');
    natKeyUp('S');
    CHECK_EQ(ap.position(), 2);
    wait(100);
    natChord({'F'});                                                     // d skipped over: f counts, d is missed
    wait(120);                                                           // (f isn't d: it's decided when its window ends)
    CHECK(ap.state() == Autoplayer::State::Finished && ap.noteStatus(2) == Autoplayer::NoteStatus::Skipped
          && ap.noteStatus(3) == Autoplayer::NoteStatus::Correct && ap.lastHeard().kind == Autoplayer::Heard::Ahead);
    {
        NaturalMode nm;
        nm.followAhead = 0;
        nm.wrong = NaturalMode::Wrong::MoveOn;
        nm.allowSkip = false;
        prefs.setNaturalMode(nm);
    }
    CHECK(ap.start(&err) && ap.position() == 0);
    natChord({'S'});                                                     // not followed: wrong, and on to the next
    wait(120);
    CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Wrong && ap.naturalStats().wrong == 1);
    CHECK(!ap.skip(&err) && err.contains("Note Configuration"));        // skipping turned off
    ap.stop();
    prefs.setNaturalMode(NaturalMode{});

    // ---- Note Assist: off by default; on, it completes what you nearly got — once
    made << load("Assist test", "[qet] t");
    CHECK(ap.start(&err));
    natChord({'Q', 'E'});
    wait(120);
    CHECK(ap.position() == 0 && sender.sent.isEmpty() && ap.lastHeard().kind == Autoplayer::Heard::Partial);   // off: Natural carries on without it
    ap.stop();
    {
        NaturalMode nm;
        nm.assist.enabled = true;
        prefs.setNaturalMode(nm);
    }
    CHECK(ap.start(&err));
    natChord({'Q', 'E'});
    wait(120);
    CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted && sender.sent == QStringList{"t"}
          && ap.lastHeard().assisted == "t");
    wait(100);
    natChord({'R'});                                                     // a semitone off t
    wait(120);
    CHECK(ap.state() == Autoplayer::State::Finished && ap.noteStatus(1) == Autoplayer::NoteStatus::Assisted
          && sender.sent == (QStringList{"t", "t"}));
    CHECK(ap.naturalStats().assisted == 2);
    prefs.setNaturalMode(NaturalMode{});
    sender.sent.clear();

    // ---- Note Assist and your own keys (through the hook, as a real key goes): a near miss it
    // puts right never also reaches the game; right keys, far-off keys and auto-repeats go
    // straight through; a near miss it doesn't put right reaches the game as you played it.
    {
        auto hookDown = [](quint32 vk, quint32 mods = 0) {
            const bool held = KeyListener::instance().consume(vk, mods, true, false);
            natKeyDown(vk, mods);
            return held;
        };
        auto hookUp = [](quint32 vk) {
            const bool held = KeyListener::instance().consume(vk, 0, false, false);
            natKeyUp(vk);
            return held;
        };
        made << load("Assist hook test", "t y t [qe] [qet] y");
        CHECK(ap.start(&err));
        CHECK(!KeyListener::instance().consume('R', 0, true, false));       // Note Assist off: r (near t) is yours
        ap.stop();
        NaturalMode nm;
        nm.assist.enabled = true;
        nm.assist.anyKey = false;   // near misses only, as the tolerance says (Any wrong key: FeatureTests.inc)
        nm.assist.enforce = false;  // (Always play the right note, on by default, would put every key right)
        prefs.setNaturalMode(nm);
        CHECK(ap.start(&err));
        CHECK(hookDown('R'));                                               // r for t: held back...
        CHECK(hookUp('R'));
        wait(120);
        CHECK(ap.position() == 1 && ap.noteStatus(0) == Autoplayer::NoteStatus::Assisted
              && sender.sent == QStringList{"t"});                          // ...and t played in its place, once
        wait(100);
        CHECK(!hookDown('Y') && !hookUp('Y'));                              // the right key: straight through
        CHECK(ap.position() == 2 && sender.sent == QStringList{"t"});
        CHECK(!KeyListener::instance().consume('R', 0, true, true));        // an auto-repeat: never held back
        wait(100);
        CHECK(!hookDown('P') && !hookUp('P'));                              // far from t: not Note Assist's to fix
        wait(120);
        CHECK(ap.position() == 2 && ap.noteStatus(2) == Autoplayer::NoteStatus::Wrong && sender.sent == QStringList{"t"});
        CHECK(!hookDown('T') && !hookUp('T'));
        CHECK_EQ(ap.position(), 3);
        wait(100);
        CHECK(!hookDown('Q'));                                              // [qe]: q right...
        CHECK(hookDown('W', NaturalInput::Shift));                          // ...W a semitone off e: held back
        wait(120);
        CHECK(ap.position() == 4 && ap.noteStatus(3) == Autoplayer::NoteStatus::Assisted
              && sender.sent == (QStringList{"t", "e"}));
        CHECK(!hookUp('Q') && hookUp('W'));                                 // W's release stays out with it
        wait(100);
        CHECK(hookDown('W', NaturalInput::Shift));                          // [qet] with W alone: too little to help...
        wait(120);
        CHECK(ap.position() == 4 && ap.noteStatus(4) == Autoplayer::NoteStatus::Wrong
              && sender.sent == (QStringList{"t", "e", "W"}));              // ...so W plays after all, still held
        CHECK(hookUp('W'));                                                 // and comes up when you let go
        wait(100);
        CHECK(hookDown('W', NaturalInput::Shift) && hookUp('W'));           // a quick tap, judged after it ended
        wait(120);
        CHECK(sender.sent == (QStringList{"t", "e", "W", "W"}));
        ap.stop();
        CHECK(!KeyListener::instance().consume('W', NaturalInput::Shift, true, false));   // nothing left held back
        CHECK(!KeyListener::instance().consume('W', 0, false, false));
        prefs.setNaturalMode(NaturalMode{});
        sender.sent.clear();
    }

    // ---- playing with any keys (Manual): keys pressed together play the next note
    ap.setMode(Autoplayer::Mode::Manual);
    prefs.setOriginalTiming(true);   // notes exactly as written: every key of a chord at once
    {
        AnyKeyInput a;
        a.enabled = true;
        prefs.setAnyKeys(a);
    }
    made << load("Any keys test", "[qet] e t [et]");
    CHECK(ap.start(&err) && ap.anyKeysActive());
    CHECK(KeyListener::instance().consume('Q', 0, true, false) && !KeyListener::instance().consume('Q', NaturalInput::Ctrl, true, false));
    natChord({'Q', 'I', 'P', 'S'});                                      // four keys together: the chord [qet]
    CHECK(ap.position() == 1 && sender.sent.join(QString()) == "qet");
    wait(100);
    natChord({'F'});                                                     // then F plays e
    CHECK(ap.position() == 2 && sender.sent.join(QString()) == "qete");
    wait(100);
    natKeyDown('G');
    natKeyDown('G', 0, true);                                            // held: auto-repeat never plays more
    natKeyDown('G');
    natKeyUp('G');
    CHECK(ap.position() == 3 && sender.sent.join(QString()) == "qetet");
    {
        AnyKeyInput a = prefs.anyKeys();
        a.needAll = true;
        prefs.setAnyKeys(a);
    }
    wait(100);
    natChord({'A'});                                                     // [et] needs two keys together
    wait(120);
    CHECK(ap.position() == 3 && ap.lastHeard().kind == Autoplayer::Heard::Ignored);
    natChord({'A', 'S'});
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent.join(QString()) == "qetetet");
    prefs.setAnyKeys(AnyKeyInput{});
    CHECK(ap.start(&err) && !ap.anyKeysActive() && !KeyListener::instance().consume('Q', 0, true, false));
    natChord({'Q'});
    wait(120);
    CHECK_EQ(ap.position(), 0);                                          // off: only the trigger keys play
    ap.stop();

    prefs.setOriginalTiming(false);
    for (const QString& id : made) SheetStore::instance().remove(id);
    sender.simulate = false;
    sender.sent.clear();
    ap.allowSelfTarget = false;
}

// A dialog shown with exec() is answered from a timer: `act` gets the modal dialog once one is
// up and returns true when it has answered it (given up after about five seconds).
static void answerModal(const std::function<bool(QWidget*)>& act) {
    auto* timer = new QTimer;
    timer->setInterval(20);
    auto tries = std::make_shared<int>(0);
    QObject::connect(timer, &QTimer::timeout, [timer, act, tries] {
        QWidget* m = QApplication::activeModalWidget();
        if ((m && act(m)) || ++*tries > 250) {
            timer->stop();
            timer->deleteLater();
        }
    });
    timer->start();
}
// Clicks the button labelled `text` in the next modal dialog.
static void clickInModal(const QString& text) {
    answerModal([text](QWidget* m) {
        for (QAbstractButton* b : m->findChildren<QAbstractButton*>())
            if (b->isVisible() && b->text().remove(QLatin1Char('&')) == text) {
                b->click();
                return true;
            }
        return false;
    });
}

#include "TranscribeTests.inc"
#include "RecordingTests.inc"
#include "AudioTests.inc"
#include "AudioUiTests.inc"
#include "SampleTests.inc"
#include "FeatureTests.inc"
#include "ImprovementTests.inc"
#include "UpdateTests.inc"
#include "ReaderTests.inc"

// ------------------------------------------------------------------- UI
template <typename T>
static T* findByText(QWidget* root, const QString& text) {
    for (T* w : root->findChildren<T*>())
        if (w->text() == text) return w;
    return nullptr;
}

// Every window that appears while the UI is used must be one that was meant to: a widget
// shown before it has a parent pops up as a stray window of its own.
class StrayWindowWatch : public QObject {
public:
    QStringList seen;
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() != QEvent::Show) return false;
        auto* w = qobject_cast<QWidget*>(o);
        if (!w || !w->isWindow()) return false;
        if (qobject_cast<QMainWindow*>(w) || qobject_cast<QMenu*>(w) || qobject_cast<QDialog*>(w) || w->inherits("QTipLabel")
            || w->inherits("SplashWindow") || w->inherits("FloatingViewer") || w->inherits("SheetWindow") || w->inherits("ColorPopover")
            || w->inherits("QComboBoxPrivateContainer") || w->inherits("FloaterWindow") || w->windowType() == Qt::ToolTip || w->windowType() == Qt::Popup)
            return false;
        QString text;
        if (auto* l = qobject_cast<QLabel*>(w)) text = l->text().left(40);
        seen << QStringLiteral("%1 '%2' %3").arg(QString::fromLatin1(w->metaObject()->className()), w->objectName(), text);
        return false;
    }
};

static QStringList sectionNames(QWidget* page) {
    QStringList out;
    const QWidget* editor = page->findChild<QWidget*>("themeCreator");   // (the Theme Editor has the glass settings too, on its own tab)
    for (SectionLabel* l : page->findChildren<SectionLabel*>()) if (!editor || !editor->isAncestorOf(l)) out << l->text();
    return out;
}

static void testUi(const QString& tmp) {
    section("UI: navigation, editors, bindings, pitch controls, views, start/stop");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    ap.allowSelfTarget = true;
    StrayWindowWatch stray;
    qApp->installEventFilter(&stray);
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 2; };   // answered later in this test
    window.show();
    wait(200);
    CHECK_EQ(window.current(), QString("dashboard"));            // the default start page
    auto* stack = window.findChild<QStackedWidget*>();
    auto* player = window.findChild<AutoplayerPage*>();
    auto* sheets = window.findChild<SheetsPage*>();
    auto* settings = window.findChild<SettingsPage*>();
    auto* themes = window.findChild<ThemesPage*>();
    CHECK(stack && player && sheets && settings && themes);
    if (!stack || !player || !sheets || !settings || !themes) return;
    auto* config = settings;   // keys and playback live in Settings now

    // --- navigation & organisation
    QStringList pages;
    for (Page* p : window.findChildren<Page*>()) pages << p->key();
    pages.sort();
    QStringList expectedPages = MainWindow::pageOrder();
    expectedPages.sort();
    CHECK(pages == expectedPages);
    if (pages != expectedPages) std::printf("  FAILINFO pages: %s\n", qPrintable(pages.join(",")));
    QStringList navKeys;
    for (NavItem* n : window.sidebar()->findChildren<NavItem*>()) if (n->isCheckable()) navKeys << n->key();
    CHECK(navKeys == MainWindow::pageOrder());                   // every page in the sidebar, in order
    window.go("sheets", false);
    CHECK(window.sidebar()->active() == "sheets" && window.sidebar()->item("sheets")->isChecked());
    // Settings in ten categories, each holding its groups.
    // Settings in ten categories, each holding its groups; Themes is one of them (no page of its own).
    // In the navigator's order: Application, History, Workspace, Configurations, Keyboard Shortcuts · Themes & Appearance · the rest.
    CHECK_EQ(sectionNames(settings), (QStringList{"GENERAL", "NOTIFICATIONS", "BACKUPS", "EXTENSIONS", "ABOUT", "PLAYBACK HISTORY", "STARTUP", "SESSION", "LAYOUTS",
                                                  "PLAYBACK PRESETS", "SETTINGS PER SHEET", "KEYS", "SHHH SHORTCUTS", "THEMES",
                                                  "MOTION AND LAYOUT", "GLASS AND BACKGROUND", "SYNTAX COLORS", "PLAYBACK PROFILES", "PLAYBACK", "HOLDING THE NOTE", "PLAY WITH ANY KEYS", "KEY REPEATER",
                                                  "DETAIL", "NOTE CONFIGURATION", "VISUAL VIEWER", "VISUAL VIEWER PIANO", "PIANO KEYS", "FLOATING VIEWERS", "PIANO SHEET VIEWER", "EDITING"}));
    if (sectionNames(settings).size() != 30) std::printf("  FAILINFO sections: %s\n", qPrintable(sectionNames(settings).join(", ")));
    CHECK_EQ(sectionNames(themes), (QStringList{"THEMES", "MOTION AND LAYOUT", "GLASS AND BACKGROUND", "SYNTAX COLORS"}));
    CHECK(themes && settings->isAncestorOf(themes) && settings->categoryOf(themes) == "appearance");
    CHECK(!window.page("themes") && !window.sidebar()->item("themes"));
    for (ColorSwatch* sw : settings->findChildren<ColorSwatch*>())   // the viewer's colors, and the theme's (in Themes & Appearance)
        CHECK(sw->objectName().startsWith("viewer") || themes->isAncestorOf(sw));
    int syntaxSwatches = 0;
    for (ColorSwatch* sw : themes->findChildren<ColorSwatch*>()) syntaxSwatches += sw->objectName().startsWith("swatch-");
    CHECK_EQ(syntaxSwatches, int(SyntaxRole::Count));
    bool british = false;
    for (QWidget* w : window.findChildren<QWidget*>()) {
        british |= w->toolTip().contains("olour");
        if (auto* l = qobject_cast<QLabel*>(w)) british |= l->text().contains("olour");
        if (auto* b = qobject_cast<QAbstractButton*>(w)) british |= b->text().contains("olour");
    }
    CHECK(!british);                                                // "Colors", never "Colours"
    CHECK(config->findChildren<RangeControl*>().isEmpty());   // Octave lives in the Autoplayer now
    bool brand = false;
    for (QWidget* w : window.findChildren<QWidget*>()) {
        brand |= w->toolTip().contains("pianox", Qt::CaseInsensitive);
        if (auto* l = qobject_cast<QLabel*>(w)) brand |= l->text().contains("pianox", Qt::CaseInsensitive);
    }
    {   // kept alive through the loop: a temporary in the range would be gone before its labels are read
        KeyMapDialog keyMap;
        for (QLabel* l : keyMap.findChildren<QLabel*>()) brand |= l->text().contains("pianox", Qt::CaseInsensitive);
    }
    CHECK(!brand);
    bool oldText = false;
    for (QLabel* l : window.findChildren<QLabel*>()) oldText |= l->text().contains("Make shhh look the way you like");
    CHECK(!oldText);
    bool stepWord = false;
    for (QLabel* l : window.findChildren<QLabel*>()) stepWord |= l->text().contains(QRegularExpression("\\b[Ss]teps?\\b"));
    CHECK(!stepWord);

    // --- Piano Sheets: read-only until Edit; paste is cleaned; Save; Cancel; import
    auto* editor = sheets->findChild<SheetEditor*>();
    QLineEdit* name = nullptr;
    for (QLineEdit* l : sheets->findChildren<QLineEdit*>()) if (l->placeholderText() == "Sheet name") name = l;
    CHECK(editor && name);
    window.go("sheets", false);
    sheets->confirmCancel = [] { return true; };
    CHECK(!sheets->editing() && editor->isReadOnly() && name->isReadOnly());
    findByText<QAbstractButton>(sheets, "Edit")->click();
    CHECK(sheets->editing() && !editor->isReadOnly() && !name->isReadOnly());
    QClipboard* cb = QApplication::clipboard();
    const QString saved = cb->text();
    cb->setText("[tu] y | {uio} p#&=");
    editor->selectAll();
    editor->setFocus();
    editor->paste();
    cb->setText(saved);                                // restore whatever the user had
    CHECK_EQ(editor->toPlainText(), QString("[tu] y | {uio} p"));
    wait(300);
    bool statusOk = false;
    for (QLabel* l : sheets->findChildren<QLabel*>())
        statusOk |= l->text().startsWith("Removed 3 unsupported characters") && l->text().contains("4 notes · 7 keys");
    CHECK(statusOk);
    {   // typing an unsupported character is refused
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_NumberSign, Qt::NoModifier, "#");
        QApplication::sendEvent(editor, &ev);
        CHECK_EQ(editor->toPlainText(), QString("[tu] y | {uio} p"));
    }
    name->setText("Pasted sheet");
    findByText<QAbstractButton>(sheets, "Save")->click();
    CHECK(!sheets->editing() && editor->isReadOnly());
    SheetStore::instance().reload();
    const SheetEntry* saved1 = nullptr;
    for (const auto& s : SheetStore::instance().all()) if (s.name == "Pasted sheet") saved1 = &s;
    CHECK(saved1 && saved1->text == "[tu] y | {uio} p");
    const QString savedId = saved1 ? saved1->id : QString();
    // Cancel throws edits away and leaves the stored sheet as it was.
    sheets->beginEdit();
    editor->setPlainText("y y y");
    name->setText("Changed name");
    CHECK(sheets->isDirty());
    findByText<QAbstractButton>(sheets, "Cancel")->click();
    CHECK(!sheets->editing() && !sheets->isDirty());
    CHECK_EQ(editor->toPlainText(), QString("[tu] y | {uio} p"));
    CHECK_EQ(name->text(), QString("Pasted sheet"));
    CHECK(SheetStore::instance().find(savedId) && SheetStore::instance().find(savedId)->text == "[tu] y | {uio} p");
    // Import adds the sheet (cleaned) and shows it, with a result for every file.
    writeFile(tmp + "/Imported Tune.txt", "t y u=\n[tu]#\n");
    writeFile(tmp + "/Not a sheet.txt", "hello world");
    sheets->importFiles({tmp + "/Imported Tune.txt", tmp + "/Not a sheet.txt"});
    CHECK(!sheets->editing());
    CHECK_EQ(editor->toPlainText(), QString("t y u\n[tu]\n"));
    CHECK_EQ(name->text(), QString("Imported Tune"));
    bool reported = false;
    for (QLabel* l : sheets->findChildren<QLabel*>()) reported |= l->text() == "Not a sheet.txt" && l->isVisible();
    CHECK(reported);
    findByText<QAbstractButton>(sheets, "Load into Autoplayer")->click();
    CHECK_EQ(ap.sheetName(), QString("Imported Tune"));
    CHECK_EQ(ap.total(), 4);

    // --- Syntax coloring in the editor comes from the parser
    {
        SheetEditor probe;
        probe.setPlainText("p [t] {y} -- ||| t#");
        probe.highlighter()->rehighlight();
        const QString text = probe.toPlainText();
        const auto syntax = Notation::parse(text).syntax;
        auto colorAt = [&](int pos) {
            const QTextBlock b = probe.document()->findBlock(pos);
            for (const auto& r : b.layout()->formats())
                if (pos - b.position() >= r.start && pos - b.position() < r.start + r.length) return r.format.foreground().color();
            return QColor();
        };
        bool allMatch = true;
        for (int i = 0; i < text.size(); ++i)
            if (syntax[i] != Notation::Syntax::Space) allMatch &= colorAt(i) == syntaxColor(syntax[i]);
        CHECK(allMatch);
        CHECK(colorAt(0) == Theme::p().text);                                    // plain notes in the text color
        CHECK(colorAt(2) != colorAt(3));                                         // [ vs note inside
        CHECK(colorAt(2) != colorAt(6));                                         // [ vs {
        CHECK(colorAt(10) == syntaxColor(Notation::Syntax::Dash2));
        CHECK(colorAt(13) == syntaxColor(Notation::Syntax::Bar3));
        CHECK(colorAt(18) == syntaxColor(Notation::Syntax::Unknown));
        // Replacing the whole text with one of the same length re-colors it (revision numbers reset).
        probe.setPlainText("[t]");
        CHECK(colorAt(0) == syntaxColor(Notation::Syntax::SquareDelim));
        probe.setPlainText("{y}");
        CHECK(colorAt(0) == syntaxColor(Notation::Syntax::CurlyDelim));
        // A bracket typed on line 1 re-colors line 2 (chords may span lines).
        probe.setPlainText("t\nu]");
        CHECK(colorAt(3) == syntaxColor(Notation::Syntax::Invalid));          // stray ']' before the edit
        QTextCursor c(probe.document());
        c.insertText("[");                                                     // now "[t\nu]"
        wait(30);
        CHECK(colorAt(3) == syntaxColor(Notation::Syntax::SquareNote));       // line 2 re-colored
        CHECK(colorAt(4) == syntaxColor(Notation::Syntax::SquareDelim));
        // Long sheets stay responsive: a full re-color of 3000 lines parses once, not once per line.
        QString big;
        for (int i = 0; i < 3000; ++i) big += "[tu] y u i | o p -- {asd} f\n";
        QElapsedTimer timer;
        timer.start();
        probe.setPlainText(big);
        probe.highlighter()->rehighlight();
        const qint64 ms = timer.elapsed();
        CHECK(ms < 3000);
        if (ms >= 3000) std::printf("    re-coloring 3000 lines took %lld ms\n", ms);
        CHECK(colorAt(int(big.size()) - 2) == syntaxColor(Notation::Syntax::Note)); // the last 'f'
    }

    // --- Trigger "Edit" shortcut: opens Settings and highlights the trigger setting
    ap.setMode(Autoplayer::Mode::Manual);
    window.go("autoplayer", false);
    findByText<QAbstractButton>(player, "Edit")->click();
    wait(500);
    CHECK(stack->currentWidget() == config);
    CHECK(config->triggerRow()->highlighted());
    CHECK(!config->triggerRow()->visibleRegion().isEmpty());
    wait(2600);
    CHECK(!config->triggerRow()->highlighted());       // highlight fades after a moment
    // In Automatic playback the key shown — and edited — is the pause key.
    ap.setMode(Autoplayer::Mode::Automatic);
    window.go("autoplayer", false);
    CHECK(player->findChild<QAbstractButton*>("editKey") != nullptr);
    if (auto* editKey = player->findChild<QAbstractButton*>("editKey")) editKey->click();
    wait(500);
    CHECK(stack->currentWidget() == config && config->pauseRow()->highlighted() && !config->triggerRow()->highlighted());
    if (!config->pauseRow()->highlighted() || config->triggerRow()->highlighted())
        std::printf("  FAILINFO page=%s automatic=%d pause=%d trigger=%d\n", qPrintable(window.current()), int(ap.automatic()),
                    int(config->pauseRow()->highlighted()), int(config->triggerRow()->highlighted()));
    CHECK(config->categoryOf(config->pauseRow()) == "shortcuts");
    ap.setMode(Autoplayer::Mode::Manual);
    wait(2600);

    // --- Settings: the navigator shows one category at a time; reveal goes to the right one
    {
        window.go("settings", false);
        CHECK_EQ(int(SettingsPage::categoryKeys().size()), 11);
        settings->showCategory("playback");
        CHECK(settings->category() == "playback" && onDisk("settings/category").toString() == "playback");
        CHECK(settings->findChild<QWidget*>("category-playback")->isVisible() && !settings->findChild<QWidget*>("category-application")->isVisible());
        auto* navApp = settings->findChild<QAbstractButton*>("settingsCategory-application");
        CHECK(navApp && !navApp->isChecked());
        if (navApp) navApp->click();
        CHECK(settings->category() == "application" && navApp && navApp->isChecked());
        settings->showCategory("all");                                    // not a category: the first one
        CHECK(settings->category() == "playback");
        emit Bus::instance().revealSetting("floating");
        wait(400);
        CHECK(settings->category() == "viewer" && settings->findChild<QWidget*>("category-viewer")->isVisible());
        emit Bus::instance().revealSetting("syntax");
        wait(400);
        CHECK(settings->category() == "appearance");
        for (const QString& k : SettingsPage::categoryKeys()) CHECK(settings->findChild<QAbstractButton*>("settingsCategory-" + k));
        // The navigator's order: Application, History, Workspace, Configurations, Keyboard Shortcuts | Themes & Appearance | the rest,
        // the groups set apart by hairlines.
        {
            int lastY = -1;
            bool ordered = true;
            for (const QString& k : SettingsPage::categoryKeys()) {
                auto* row = settings->findChild<QWidget*>("settingsCategory-" + k);
                const int y = row ? row->mapTo(settings, QPoint(0, 0)).y() : -1;
                ordered &= y > lastY;
                lastY = y;
            }
            CHECK(ordered);
            CHECK(SettingsPage::categoryKeys().mid(0, 6) == (QStringList{"application", "playhistory", "workspace", "configs", "shortcuts", "appearance"}));
            CHECK_EQ(int(settings->findChildren<QWidget*>("settingsNavDivider").size()), 2);
            const auto dividers = settings->findChildren<QWidget*>("settingsNavDivider");
            auto yOf = [settings](const QString& k) { return settings->findChild<QWidget*>("settingsCategory-" + k)->mapTo(settings, QPoint(0, 0)).y(); };
            if (dividers.size() == 2) {
                const int d1 = std::min(dividers[0]->mapTo(settings, QPoint(0, 0)).y(), dividers[1]->mapTo(settings, QPoint(0, 0)).y());
                const int d2 = std::max(dividers[0]->mapTo(settings, QPoint(0, 0)).y(), dividers[1]->mapTo(settings, QPoint(0, 0)).y());
                CHECK(yOf("shortcuts") < d1 && d1 < yOf("appearance") && yOf("appearance") < d2 && d2 < yOf("playback"));
            }
        }
        // The navigator stays in view while the page scrolls.
        settings->showCategory("application");
        wait(60);
        QWidget* nav = settings->findChild<QWidget*>("settingsNavigator");
        CHECK(nav);
        if (nav && !nav->children().isEmpty()) {
            auto* card = qobject_cast<QWidget*>(nav->children().first());
            settings->verticalScrollBar()->setValue(settings->verticalScrollBar()->maximum());
            wait(30);
            CHECK(card && card->mapTo(settings->viewport(), QPoint(0, 0)).y() >= 0);
            settings->verticalScrollBar()->setValue(0);
        }
        window.go("dashboard", false);
    }

    // --- Sheets: pick several and delete them at once (asked first); a sheet's playing time
    {
        auto& st = SheetStore::instance();
        auto& ap = Autoplayer::instance();
        const QString before = ap.sheetId();
        QString e1;
        const QString a1 = st.create("Pick test one", "a s", &e1), a2 = st.create("Pick test two", "d f", &e1),
                      a3 = st.create("Pick test three", "g h j [kl]", &e1);
        window.go("sheets", false);
        sheets->setQuery("Pick test");
        wait(60);
        sheets->setPicking(true);
        CHECK(sheets->picking() && sheets->findChild<QWidget*>("pickBar")->isVisible());
        sheets->togglePicked(a1);
        sheets->togglePicked(a2);
        CHECK(sheets->pickedIds() == (QStringList{a1, a2}));
        const auto keep = sheets->confirmDeleteMany;
        QStringList asked;
        sheets->confirmDeleteMany = [&asked](const QStringList& names) { asked = names; return false; };
        CHECK_EQ(sheets->deletePicked(), 0);                  // cancelled: nothing goes
        CHECK(asked.size() == 2 && st.find(a1) && st.find(a2) && sheets->picking());
        sheets->confirmDeleteMany = [](const QStringList&) { return true; };
        CHECK_EQ(sheets->deletePicked(), 2);
        CHECK(!st.find(a1) && !st.find(a2) && st.find(a3) && !sheets->picking());
        sheets->pickAllVisible();
        wait(30);
        CHECK(sheets->pickedIds() == QStringList{a3});
        sheets->setPicking(false);
        CHECK(sheets->pickedIds().isEmpty());
        sheets->confirmDeleteMany = keep;
        // The playing time: the same estimate in the sheet's details and in the Autoplayer.
        const qint64 est = ap.estimateMs(a3);
        CHECK(est > 0);
        sheets->openSheet(a3);
        sheets->showTab(1);
        wait(20);
        auto* duration = sheets->findChild<QLabel*>("sheetDuration");
        CHECK(duration && duration->text().contains(Autoplayer::formatEstimate(est)));
        CHECK(ap.loadSheet(a3, &e1));
        CHECK_EQ(ap.estimateMs(a3), est);
        CHECK_EQ(ap.plan().totalMs, est);
        const int speed = prefs.speedPercent();
        prefs.setSpeedPercent(200);                           // twice as fast: about half as long
        CHECK(ap.estimateMs(a3) < est * 6 / 10);
        wait(20);
        CHECK(duration && duration->text().contains(Autoplayer::formatEstimate(ap.estimateMs(a3))));
        prefs.setSpeedPercent(speed);
        CHECK(Autoplayer::formatEstimate(45000) == "45 s" && Autoplayer::formatEstimate(154000) == "2:34"
              && Autoplayer::formatEstimate(3730000) == "1:02:10" && Autoplayer::formatEstimate(-1).isEmpty());
        sheets->showTab(0);
        sheets->setQuery("");
        if (!before.isEmpty()) ap.loadSheet(before, &e1);
        st.remove(a3);
    }

    // --- Autoplayer: Hold to play in the Session box, Hold / Instant key presses (both modes), and
    // files dropped on it imported and loaded
    {
        auto& ap = Autoplayer::instance();
        auto& st = SheetStore::instance();
        const QString before = ap.sheetId();
        window.go("autoplayer", false);
        wait(20);
        auto* hold = player->findChild<QAbstractButton*>("holdToRun");
        auto* press = player->findChild<SegmentedControl*>("pressMode");
        CHECK(hold && press && !prefs.holdToRun() && !prefs.instantPress());
        if (hold && press) {
            auto* schedule = player->findChild<QWidget*>("schedule");
            auto* playing = player->findChild<QWidget*>("sessionTabPlaying");
            CHECK(schedule && playing && playing->isAncestorOf(hold) && playing->isAncestorOf(press));   // with how keys are pressed
            CHECK(schedule && schedule->parentWidget() != hold->parentWidget());   // no longer among the player's controls
            CHECK_EQ(int(player->findChildren<QAbstractButton*>("holdToRun").size()), 1);
            ap.setMode(Autoplayer::Mode::Manual);
            wait(20);
            CHECK(!hold->parentWidget()->isHidden() && !press->isHidden());   // Manual has Hold to play too (its own setting)
            ap.setMode(Autoplayer::Mode::Automatic);
            wait(20);
            CHECK(!hold->parentWidget()->isHidden() && !press->isHidden());
            hold->click();
            CHECK(prefs.holdToRun() && onDisk("playback/holdToRun").toBool());
            hold->click();
            CHECK(!prefs.holdToRun());
            press->setIndex(1);
            CHECK(prefs.instantPress() && onDisk("playback/instantPress").toBool());
            press->setIndex(0);
            CHECK(!prefs.instantPress());
            ap.setMode(Autoplayer::Mode::Manual);
        }
        QTemporaryDir dir;
        const QString txt = dir.filePath("Dropped tune.txt"), pdf = dir.filePath("notes.pdf");
        for (const QString& f : {txt, pdf}) { QFile out(f); if (out.open(QIODevice::WriteOnly)) out.write(f == txt ? "a s d [fg]" : "%PDF"); }
        const qsizetype count = st.all().size();
        player->importDropped({pdf});                                  // not a sheet: refused, nothing added
        CHECK(st.all().size() == count);
        player->importDropped({txt, pdf});
        CHECK(st.all().size() == count + 1 && ap.sheetName().contains("Dropped tune") && ap.total() == 4);
        const QString dropped = ap.sheetId();
        QString e1;
        if (!before.isEmpty()) ap.loadSheet(before, &e1);
        st.remove(dropped);
    }

    // --- Multiple bindings through the UI
    auto record = [](KeyRecorder* r, int qtKey, quint32 vk) {
        if (!r->recording()) r->click();
        QKeyEvent ev(QEvent::KeyPress, qtKey, Qt::NoModifier, 0, vk, 0, {});
        QApplication::sendEvent(r, &ev);
        wait(60);
    };
    auto recorders = [config] {   // the playback keys' recorders (shhh's own shortcuts have theirs too)
        QList<KeyRecorder*> out;
        for (KeyRecorder* r : config->findChildren<KeyRecorder*>()) if (!r->objectName().startsWith("shortcut:")) out << r;
        return out;
    };
    CHECK_EQ(recorders().size(), 5);                   // trigger, restart, repeat, previous, pause
    {
        // shhh's own shortcuts, changed in Settings: taken at once, a clash refused with the reason.
        auto* side = config->findChild<KeyRecorder*>("shortcut:sidebar");
        auto* why = config->findChild<QLabel*>("shortcutError:sidebar");
        CHECK(side && why && config->findChildren<KeyRecorder*>().size() == 5 + int(AppShortcuts::all().size()));
        auto press = [](KeyRecorder* r, int qtKey, quint32 vk, Qt::KeyboardModifiers mods) {
            if (!r->recording()) r->click();
            QKeyEvent ev(QEvent::KeyPress, qtKey, mods, 0, vk, 0, {});
            QApplication::sendEvent(r, &ev);
            wait(60);
        };
        auto bound = [&window](const QKeySequence& k) {
            for (QShortcut* s : window.findChildren<QShortcut*>()) if (s->keys().contains(k)) return true;
            return false;
        };
        CHECK(bound(QKeySequence("Ctrl+B")));
        if (side && why) {
            press(side, Qt::Key_B, 'B', Qt::ControlModifier | Qt::ShiftModifier);
            CHECK(AppShortcuts::instance().get("sidebar") == QKeySequence("Ctrl+Shift+B") && why->isHidden());
            CHECK(bound(QKeySequence("Ctrl+Shift+B")) && !bound(QKeySequence("Ctrl+B")));     // the window follows at once
            CHECK_EQ(onDisk("shortcuts/sidebar").toString(), QString("Ctrl+Shift+B"));
            press(side, Qt::Key_K, 'K', Qt::ControlModifier);                                // the palette's
            CHECK(AppShortcuts::instance().get("sidebar") == QKeySequence("Ctrl+Shift+B") && !why->isHidden()
                  && why->text().contains("Command palette"));
            press(side, Qt::Key_C, 'C', Qt::ControlModifier);                                // copy's
            CHECK(AppShortcuts::instance().get("sidebar") == QKeySequence("Ctrl+Shift+B") && why->text().contains("copies"));
        }
        AppShortcuts::instance().resetAll();
        CHECK(bound(QKeySequence("Ctrl+B")) && AppShortcuts::instance().isDefault("sidebar"));
    }
    record(recorders()[0], Qt::Key_F9, 0x78);          // change '=' to F9
    CHECK(prefs.keys(Preferences::Action::Trigger) == QList<quint32>{0x78});
    record(recorders()[0], Qt::Key_A, 'A');            // a note key is refused
    CHECK(prefs.keys(Preferences::Action::Trigger) == QList<quint32>{0x78});
    QList<Button*> addButtons;
    for (Button* b : config->findChildren<Button*>()) if (b->text() == "Add bind") addButtons << b;
    CHECK_EQ(addButtons.size(), 5);
    addButtons[0]->click();                            // Add bind under Trigger key
    wait(60);
    KeyRecorder* fresh = nullptr;
    for (KeyRecorder* r : recorders()) if (r->recording()) fresh = r;
    CHECK(fresh != nullptr);
    if (fresh) record(fresh, Qt::Key_F6, 0x75);
    CHECK(prefs.keys(Preferences::Action::Trigger) == (QList<quint32>{0x78, 0x75}));
    CHECK_EQ(recorders().size(), 6);
    QList<KeyCap*> caps = player->findChildren<KeyCap*>();
    CHECK(caps.size() == 2 && caps[0]->text() == "F9" && caps[1]->text() == "F6");
    // At three keys the Add bind button switches off and says why.
    CHECK(prefs.addKey(Preferences::Action::Trigger, 0x7A).isEmpty());   // F11: third key
    wait(60);
    {
        QList<Button*> adds;
        for (Button* b : config->findChildren<Button*>()) if (b->text() == "Add bind") adds << b;
        bool maxLabel = false;
        for (QLabel* l : config->findChildren<QLabel*>()) maxLabel |= l->text() == "Maximum of 3 keys reached";
        CHECK(adds.size() == 5 && !adds[0]->isEnabled() && adds[1]->isEnabled() && maxLabel);
        CHECK(player->findChildren<KeyCap*>().size() == 3);
    }
    CHECK(prefs.removeKey(Preferences::Action::Trigger, 2).isEmpty());
    wait(60);
    addButtons.clear();
    for (Button* b : config->findChildren<Button*>()) if (b->text() == "Add bind") addButtons << b;
    addButtons[1]->click();                            // Add bind under Restart key
    wait(60);
    for (KeyRecorder* r : recorders()) if (r->recording()) fresh = r;
    record(fresh, Qt::Key_F6, 0x75);                   // conflict with Trigger: refused
    CHECK(prefs.keys(Preferences::Action::Restart) == QList<quint32>{0xDE});
    QAbstractButton* removeF9 = nullptr;
    for (IconButton* b : config->findChildren<IconButton*>()) if (b->accessibleName() == "Remove F9") removeF9 = b;
    CHECK(removeF9);
    if (removeF9) removeF9->click();
    wait(60);
    CHECK(prefs.keys(Preferences::Action::Trigger) == QList<quint32>{0x75});
    record(recorders()[0], Qt::Key_Equal, Keys::kDefaultTrigger); // back to '='
    CHECK(prefs.keys(Preferences::Action::Trigger) == QList<quint32>{Keys::kDefaultTrigger});
    CHECK_EQ(onDisk("keys/triggerList").toString(), QString("187"));
    wait(60);
    caps = player->findChildren<KeyCap*>();
    CHECK(caps.size() == 1 && caps[0]->text() == "=");

    // --- Octave sits beside Transpose in the Autoplayer: slider and field stay in sync
    auto* octave = player->findChild<RangeControl*>("octave");
    auto* transpose = player->findChild<RangeControl*>("transpose");
    CHECK(octave && transpose);
    CHECK(octave->parentWidget()->parentWidget() == transpose->parentWidget()->parentWidget()); // same pitch row
    octave->field()->setValue(3);
    CHECK(octave->slider()->value() == 3 && prefs.octave() == 3);
    octave->slider()->setValue(-2);
    CHECK(octave->field()->value() == -2 && prefs.octave() == -2);
    octave->field()->setValue(9);                      // beyond the range: clamped
    CHECK(octave->field()->value() == 4 && octave->slider()->value() == 4 && prefs.octave() == 4);
    // Typing letters into the field is rejected; the value stays put.
    octave->field()->setFocus();
    for (const char* ch : {"a", "b", "c"}) {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QString::fromLatin1(ch));
        QApplication::sendEvent(octave->field(), &ev);
    }
    CHECK(octave->field()->text() == "+4" && prefs.octave() == 4);
    prefs.setOctave(0);
    wait(30);
    CHECK(octave->value() == 0 && octave->field()->value() == 0);
    transpose->field()->setValue(5);
    CHECK(transpose->slider()->value() == 5 && prefs.transpose() == 5);
    transpose->slider()->setValue(-30);                // clamped to −24
    CHECK(transpose->field()->value() == -24 && prefs.transpose() == -24);
    transpose->slider()->setValue(0);
    CHECK(prefs.transpose() == 0);

    // --- Start/Stop, progress, and Partial/Full views keep the position
    window.go("autoplayer", false);
    QAbstractButton* startStop = nullptr;
    for (QAbstractButton* b : player->findChildren<QAbstractButton*>())
        if (b->accessibleName() == "Start") startStop = b;
    CHECK(startStop);
    if (!startStop) return;
    startStop->click();
    CHECK(ap.active());
    CHECK_EQ(startStop->accessibleName(), QString("Stop"));
    ap.advance();
    ap.advance();
    QLabel* posLabel = nullptr;
    for (QLabel* l : player->findChildren<QLabel*>()) if (l->text().startsWith("Next: ")) posLabel = l;
    CHECK(posLabel && posLabel->text() == "Next: note 3 of 4 · 50% played");
    CHECK(!player->fullView());                        // Partial is the default
    SheetEditor* fullView = nullptr;
    for (SheetEditor* e : player->findChildren<SheetEditor*>()) if (e->isReadOnly()) fullView = e;
    CHECK(fullView);
    player->setFullView(true);
    wait(60);
    const int midHeight = fullView->parentWidget()->height();
    wait(400);
    const int endHeight = fullView->parentWidget()->height();
    CHECK(midHeight < endHeight);                      // grew over time rather than jumping
    CHECK(player->fullView() && ap.position() == 2 && ap.active());
    CHECK(posLabel->text() == "Next: note 3 of 4 · 50% played");
    CHECK_EQ(onDisk("autoplayer/view").toString(), QString("full"));
    CHECK_EQ(fullView->toPlainText(), ap.text());      // the whole sheet, spacing intact
    CHECK(fullView->width() < stack->width());          // sits in the player box
    // The page never runs wider than the window: the controls wrap and the panels stack instead.
    CHECK(player->widget()->width() <= player->viewport()->width());
    const int originalWidth = window.width();
    for (int w : {1500, 1100, 920, originalWidth}) {
        window.resize(w, window.height());
        wait(120);
        CHECK(player->widget()->width() <= player->viewport()->width());
        if (player->widget()->width() > player->viewport()->width())
            std::printf("  FAILINFO page %d wider than view %d at window %d\n", player->widget()->width(), player->viewport()->width(), w);
    }
    auto highlighted = [&] {
        for (const auto& sel : fullView->extraSelections())
            if (sel.format.background().color().alpha() > 0 && sel.cursor.selectionStart() != sel.cursor.selectionEnd())
                return sel.cursor.selectionStart();
        return -1;
    };
    CHECK_EQ(highlighted(), ap.sheet().events[2].start);
    ap.advance();
    CHECK_EQ(highlighted(), ap.sheet().events[3].start);   // follows playback
    // Played notes ease toward grey; the rest keep their syntax colors.
    wait(450);
    const auto& sc = SyntaxColors::instance();
    const QColor noteColor = sc.forKind(Notation::Syntax::Note);
    CHECK(formatColor(fullView, ap.sheet().events[0].start) == sc.played(noteColor));
    CHECK(formatColor(fullView, ap.sheet().events[2].start) == sc.played(noteColor));
    CHECK(formatColor(fullView, ap.sheet().events[3].start + 1) == sc.forKind(Notation::Syntax::SquareNote));
    CHECK(sc.played(noteColor) != noteColor);
    ap.restart();                                       // back to the start: nothing is played
    wait(30);
    CHECK(formatColor(fullView, ap.sheet().events[0].start) == noteColor);
    for (int i = 0; i < 3; ++i) ap.advance();
    wait(450);
    player->setFullView(false);
    wait(400);
    CHECK(ap.position() == 3 && ap.active());
    startStop->click();
    CHECK(!ap.active() && ap.position() == 0);
    CHECK(posLabel && posLabel->text() == "Next: note 1 of 4");
    CHECK_EQ(startStop->accessibleName(), QString("Start"));

    // --- Integrated editor: no name until Save to Piano Sheets; Done applies edits to the session
    int prompts = 0;
    QString suggested, answer = "Edited here";
    player->askSheetName = [&](const QString& s) -> std::optional<QString> { ++prompts; suggested = s; return answer; };
    player->openEditor();
    CHECK(player->editing());
    CHECK_EQ(prompts, 0);                              // opening never asks for a name
    SheetEditor* inline_ = nullptr;
    for (SheetEditor* e : player->findChildren<SheetEditor*>()) if (!e->isReadOnly()) inline_ = e;
    bool nameField = false;
    for (QLineEdit* e : player->findChildren<QLineEdit*>()) nameField |= e->placeholderText() == "Sheet name";
    CHECK(inline_ && !nameField);
    CHECK_EQ(inline_->toPlainText(), QString("t y u\n[tu]\n"));
    const QString pasted = "y u\n\n   [io]   p\n{tuo}";
    inline_->setPlainText(pasted);
    CHECK(player->editorDirty());
    findByText<QAbstractButton>(player, "Save to library")->click();
    CHECK_EQ(prompts, 1);                              // asked exactly when saving
    CHECK_EQ(suggested, QString("Imported Tune"));
    const SheetEntry* edited = nullptr;
    for (const auto& s : SheetStore::instance().all()) if (s.name == "Edited here") edited = &s;
    CHECK(edited && edited->text == pasted);           // multiline and whitespace preserved exactly
    CHECK(edited && ap.sheetId() == edited->id && !ap.hasDraft());
    bool originalKept = false;
    for (const auto& s : SheetStore::instance().all()) originalKept |= s.name == "Imported Tune" && s.text == "t y u\n[tu]\n";
    CHECK(originalKept);                               // a new name saves a new sheet
    answer = QString();                                // a cancelled prompt saves nothing
    inline_->setPlainText("o p");
    CHECK(!player->saveEditorToLibrary());
    CHECK(SheetStore::instance().find(ap.sheetId())->text == pasted);
    findByText<QAbstractButton>(player, "Done")->click();
    CHECK(!player->editing());
    CHECK(ap.hasDraft() && ap.text() == "o p" && ap.total() == 2);
    CHECK(startStop->isEnabled());
    CHECK(ap.start());
    ap.advance();
    CHECK_EQ(ap.position(), 1);
    ap.stop();
    // Saving again with the same name updates that sheet in place.
    answer = "Edited here";
    player->openEditor();
    findByText<QAbstractButton>(player, "Save to library")->click();
    findByText<QAbstractButton>(player, "Done")->click();
    CHECK(!ap.hasDraft());
    edited = SheetStore::instance().find(ap.sheetId());
    CHECK(edited && edited->name == "Edited here" && edited->text == "o p");

    // --- Trigger key: the Edit button sits on the same line, right after the key caps
    {
        wait(30);   // key caps made again are laid out (the old ones, hidden, go)
        QAbstractButton* editKey = findByText<QAbstractButton>(player, "Edit");
        KeyCap* lastCap = nullptr;   // the key cap shown last, right before Edit
        for (KeyCap* c : player->findChildren<KeyCap*>())
            if (c->isVisibleTo(player) && (!lastCap || c->mapTo(player, QPoint(0, 0)).x() > lastCap->mapTo(player, QPoint(0, 0)).x())) lastCap = c;
        CHECK(editKey && lastCap);
        if (editKey && lastCap) {
            const QRect keyRect(lastCap->mapTo(player, QPoint(0, 0)), lastCap->size());
            const QRect editRect(editKey->mapTo(player, QPoint(0, 0)), editKey->size());
            CHECK(std::abs(keyRect.center().y() - editRect.center().y()) <= 4);   // vertically aligned
            CHECK(editRect.left() > keyRect.right() && editRect.left() - keyRect.right() < 24); // just beside
        }
    }

    // --- Syntax colors: customisable, per theme, live everywhere
    {
        auto& sc = SyntaxColors::instance();
        CHECK(!sc.anyCustom());
        bool namesClean = true;
        for (int r = 0; r < int(SyntaxRole::Count); ++r)
            namesClean &= !SyntaxColors::name(SyntaxRole(r)).contains(QChar(0xE2)) && !SyntaxColors::name(SyntaxRole(r)).isEmpty();
        CHECK(namesClean);                                                          // no mis-decoded text
        CHECK(SyntaxColors::name(SyntaxRole::DashLight) == QString::fromUtf8("Dashes – single"));
        CHECK(sc.color(SyntaxRole::ChordBracket) == QColor(0x6E, 0xE7, 0xA0));    // built-in defaults kept
        CHECK(sc.forKind(Notation::Syntax::Dash3) == QColor("#DB4A41"));
        CHECK(sc.forKind(Notation::Syntax::Note) == Theme::p().text);
        SheetEditor probe;
        probe.setPlainText("[t] {y} - -----");
        probe.highlighter()->rehighlight();
        sc.setColor(SyntaxRole::ChordBracket, QColor("#123456"));
        CHECK(sc.isCustom(SyntaxRole::ChordBracket));
        CHECK(formatColor(&probe, 0) == QColor("#123456"));                      // editors re-color at once
        CHECK_EQ(onDisk("syntax/midnight/chordBracket").toString(), QString("#123456"));
        sc.setColor(SyntaxRole::DashLight, QColor("#00FF00"));                     // run shades blend light → dark
        CHECK(sc.forKind(Notation::Syntax::Dash1) == QColor("#00FF00"));
        CHECK(sc.forKind(Notation::Syntax::Dash5) == sc.color(SyntaxRole::DashDark));
        CHECK(formatColor(&probe, 8) == QColor("#00FF00"));
        sc.setColor(SyntaxRole::DashLight, sc.defaultColor(SyntaxRole::DashLight)); // picking the default clears it
        CHECK(!sc.isCustom(SyntaxRole::DashLight));
        CHECK(sc.forKind(Notation::Syntax::Dash3) == QColor("#DB4A41"));
        Theme::instance().setTheme("white");                                       // overrides are per theme
        CHECK(!sc.isCustom(SyntaxRole::ChordBracket));
        CHECK(sc.color(SyntaxRole::ChordBracket) == QColor(0x17, 0xA0, 0x5A));
        Theme::instance().setTheme("midnight");
        CHECK(sc.color(SyntaxRole::ChordBracket) == QColor("#123456"));
        // Through Settings → Themes & Appearance: swatch, popover preset, per-row reset, reset all.
        window.go("settings", false);
        settings->showCategory("appearance");
        wait(30);
        auto* swatch = themes->findChild<ColorSwatch*>("swatch-chordNote");
        CHECK(swatch);
        if (swatch) {
            swatch->click();
            wait(60);
            ColorPopover* pop = nullptr;
            for (QWidget* w : QApplication::topLevelWidgets()) if (auto* p = qobject_cast<ColorPopover*>(w)) if (p->isVisible()) pop = p;
            CHECK(pop);
            if (pop) {
                QAbstractButton* preset = nullptr;
                for (QAbstractButton* b : pop->findChildren<QAbstractButton*>()) if (b->accessibleName() == "#ff8f87") preset = b;
                CHECK(preset);
                if (preset) preset->click();
                wait(30);
            }
            CHECK(sc.color(SyntaxRole::ChordNote) == QColor("#FF8F87") && swatch->color() == QColor("#FF8F87"));
            emit swatch->resetRequested();
            CHECK(!sc.isCustom(SyntaxRole::ChordNote));
        }
        auto* resetAll = findByText<QAbstractButton>(themes, "Reset all");
        CHECK(resetAll && resetAll->isEnabled());
        if (resetAll) resetAll->click();
        CHECK(!sc.anyCustom() && sc.color(SyntaxRole::ChordBracket) == QColor(0x6E, 0xE7, 0xA0));
        CHECK(formatColor(&probe, 0) == QColor(0x6E, 0xE7, 0xA0));
    }

    // --- Full view follows Transpose and Octave, even while listening
    {
        window.go("autoplayer", false);
        player->setFullView(true);
        wait(350);
        SheetEditor* full = nullptr;
        for (SheetEditor* e : player->findChildren<SheetEditor*>()) if (e->isReadOnly()) full = e;
        CHECK(full && full->toPlainText() == ap.text());
        CHECK(ap.start());
        ap.advance();
        prefs.setTranspose(1);                                         // t y u → T Y i (one semitone up)
        wait(30);
        CHECK(ap.active() && ap.position() == 1);                      // the session carries on
        CHECK_EQ(ap.displayText().size(), ap.text().size());           // one character for one
        CHECK(full && full->toPlainText() == ap.displayText() && full->toPlainText() != ap.text());
        CHECK(full && full->toPlainText().startsWith(QString(Notation::keyAt(Notation::pitchOf(ap.text()[0]) + 1))));
        prefs.setOctave(1);                                            // +1 octave on top: 13 semitones
        wait(30);
        CHECK(full && full->toPlainText()[0] == Notation::keyAt(Notation::pitchOf(ap.text()[0]) + 13));
        CHECK_EQ(ap.sheet().events[0].display(), QString(full->toPlainText()[0]));   // shown == played
        prefs.setKeepInRange(false);
        prefs.setOctave(4);                                            // far too high: notes become '·'
        wait(30);
        CHECK(full && full->toPlainText().contains(QChar(Notation::kOutOfRange)));
        CHECK(ap.droppedNotes() > 0 && ap.foldedNotes() == 0);
        // Kept in range: nothing is left out, notes move by octaves, shown == played.
        const int before = int(ap.sheet().events.size());
        prefs.setKeepInRange(true);
        wait(30);
        CHECK(full && !full->toPlainText().contains(QChar(Notation::kOutOfRange)));
        CHECK(ap.droppedNotes() == 0 && ap.foldedNotes() > 0);
        CHECK(int(ap.sheet().events.size()) >= before);
        CHECK_EQ(ap.displayText().size(), ap.text().size());
        prefs.setOctave(0);
        prefs.setTranspose(0);
        wait(30);
        CHECK(full && full->toPlainText() == ap.text());
        ap.stop();
        player->setFullView(false);
        wait(350);
    }

    // --- Inline editor: Cancel discards (asking first only for substantial changes)
    {
        int asked = 0;
        bool answer = false;
        player->confirmDiscard = [&] { ++asked; return answer; };
        const QString before = ap.text();
        player->openEditor();
        SheetEditor* ed = nullptr;
        for (SheetEditor* e : player->findChildren<SheetEditor*>()) if (!e->isReadOnly()) ed = e;
        CHECK(ed && findByText<QAbstractButton>(player, "Cancel"));
        ed->setPlainText(before + " p");                                // a small tweak
        findByText<QAbstractButton>(player, "Cancel")->click();
        CHECK(!player->editing() && asked == 0);                        // no prompt for two characters
        CHECK(ap.text() == before && !ap.hasDraft());
        player->openEditor();
        ed->setPlainText("[tu] y u i o p a s d f g h j k l");           // a real rewrite
        CHECK(!player->cancelEditing());                                 // "Keep editing"
        CHECK(asked == 1 && player->editing() && ed->toPlainText().startsWith("[tu]"));
        answer = true;
        CHECK(player->cancelEditing());                                  // "Discard"
        CHECK(asked == 2 && !player->editing() && ap.text() == before && !ap.hasDraft());
    }


    // --- Clickable notes: Partial chips, Full view text and the timeline all move playback
    {
        QString err;
        const QString cid = SheetStore::instance().create("Click test", "t t [tu] {yu} t", &err);
        CHECK(ap.loadSheet(cid, &err) && ap.total() == 5);
        window.go("autoplayer", false);
        player->setFullView(false);
        wait(350);
        auto* strip = player->findChild<QWidget*>("partialView");
        CHECK(strip && strip->isVisible());
        if (strip) {
            // Chip geometry as drawn: one 'M' width per character plus 20 px padding, 8 px apart.
            const double cw = QFontMetricsF(sheetFont(14)).horizontalAdvance(QLatin1Char('M'));
            auto chipX = [&](int index) {
                double x = 0;
                for (int i = 0; i < index; ++i) x += ap.sheet().events[i].display().size() * cw + 20 + 8;
                return x + 6;
            };
            auto clickStrip = [&](int index, Qt::MouseButton button = Qt::LeftButton) {
                const QPointF at(chipX(index), strip->height() / 2.0);
                QMouseEvent move(QEvent::MouseMove, at, strip->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(strip, &move);
                QMouseEvent press(QEvent::MouseButtonPress, at, strip->mapToGlobal(at), button, button, Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease, at, strip->mapToGlobal(at), button, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(strip, &press);
                QApplication::sendEvent(strip, &release);
                wait(20);
            };
            strip->update();
            wait(30);                                    // painted once, so chips can be hit
            clickStrip(2);
            CHECK(ap.position() == 2 && ap.state() == Autoplayer::State::Stopped);   // moved, nothing played
            CHECK(strip->cursor().shape() == Qt::PointingHandCursor);
            clickStrip(1);                               // the second of two identical notes
            CHECK_EQ(ap.position(), 1);
        }
        player->setFullView(true);
        wait(350);
        auto* full = player->findChild<SheetEditor*>("fullView");
        CHECK(full);
        if (full) {
            auto pointAt = [&](int pos) {
                QTextCursor c(full->document());
                c.setPosition(pos);
                const QRect r = full->cursorRect(c);
                return QPointF(r.left() + 3, r.center().y());
            };
            auto clickText = [&](int pos) {
                const QPointF at = pointAt(pos);
                QWidget* vp = full->viewport();
                QMouseEvent move(QEvent::MouseMove, at, vp->mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &move);
                QMouseEvent press(QEvent::MouseButtonPress, at, vp->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease, at, vp->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &press);
                QApplication::sendEvent(vp, &release);
                wait(20);
            };
            const QColor before = formatColor(full, 5);
            clickText(6);                                // inside [tu]: the whole chord is one note
            CHECK_EQ(ap.position(), 2);
            CHECK(full->hoverStart() == 4 && full->viewport()->cursor().shape() == Qt::PointingHandCursor);
            CHECK(formatColor(full, 5) == before);       // hover leaves syntax colors alone
            clickText(11);                               // inside {yu}
            CHECK_EQ(ap.position(), 3);
            clickText(14);                               // the last t, not the first
            CHECK_EQ(ap.position(), 4);
            clickText(2);
            CHECK_EQ(ap.position(), 1);
            clickText(3);                                // a space between notes: nothing happens
            CHECK_EQ(ap.position(), 1);
            // While listening, a click jumps without starting anything new; when paused it stays paused.
            CHECK(ap.start());
            clickText(9);
            CHECK(ap.active() && ap.position() == 3);
            ap.pause();
            clickText(0);
            CHECK(ap.paused() && ap.position() == 0);
            ap.stop();
            // The played part follows the jump in the Full view.
            ap.seek(3);
            wait(450);
            CHECK(formatColor(full, 0) == SyntaxColors::instance().played(SyntaxColors::instance().forKind(Notation::Syntax::Note)));
            CHECK(formatColor(full, 14) == SyntaxColors::instance().forKind(Notation::Syntax::Note));
        }
        // The timeline: click to jump; arrow keys step.
        auto* timeline = player->findChild<QWidget*>("timeline");
        CHECK(timeline);
        if (timeline) {
            const double w = timeline->width() - 18;
            const QPointF at(9 + w * (3.5 / 5.0), timeline->height() / 2.0);
            QMouseEvent press(QEvent::MouseButtonPress, at, timeline->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, at, timeline->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(timeline, &press);
            QApplication::sendEvent(timeline, &release);
            CHECK_EQ(ap.position(), 3);
            QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
            QApplication::sendEvent(timeline, &left);
            CHECK_EQ(ap.position(), 2);
            QKeyEvent home(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
            QApplication::sendEvent(timeline, &home);
            CHECK_EQ(ap.position(), 0);
        }
        // Section loop from the controls.
        ap.seek(1);
        findByText<QAbstractButton>(player, "Set start")->click();
        CHECK(ap.loopEnabled() && ap.loopFirst() == 1 && ap.loopLast() == 4);
        ap.seek(3);
        findByText<QAbstractButton>(player, "Set end")->click();
        CHECK(ap.loopFirst() == 1 && ap.loopLast() == 2);
        bool loopLabel = false;
        for (QLabel* l : player->findChildren<QLabel*>()) loopLabel |= l->text() == "Loop: notes 2–3";
        CHECK(loopLabel);
        findByText<QAbstractButton>(player, "Looping")->click();      // toggles off, keeps the section
        CHECK(!ap.loopEnabled() && ap.hasLoop());
        ap.clearLoop();
        // Pause / Resume button.
        CHECK(ap.start());
        findByText<QAbstractButton>(player, "Pause")->click();
        CHECK(ap.paused());
        findByText<QAbstractButton>(player, "Resume")->click();
        CHECK(ap.active());
        ap.stop();
        // Profile picker in the session panel.
        auto* profile = player->findChild<Dropdown*>("profile");
        CHECK(profile);
        if (profile) {
            profile->setCurrent("Slow");
            CHECK(prefs.activeProfileId() == "slow");
            prefs.setActiveProfile("normal");
            CHECK(profile->current() == "Normal");
        }
        player->setFullView(false);
        wait(350);
        SheetStore::instance().remove(cid);
    }

    // --- Sheets: auto-save while editing, Cancel puts it back (keeping the edits as a version)
    {
        window.go("sheets", false);
        QString err;
        const QString aid = SheetStore::instance().create("Autosave test", "t y u", &err);
        sheets->openSheet(aid);
        CHECK(sheets->currentId() == aid && sheets->beginEdit());
        editor->setPlainText("t y u i o p");
        CHECK(sheets->isDirty());
        CHECK(sheets->saveIndicator()->state() == SaveIndicator::Saving);
        wait(1500);
        CHECK_EQ(SheetStore::instance().find(aid)->text, QString("t y u i o p"));
        CHECK(!sheets->isDirty() && sheets->saveIndicator()->state() == SaveIndicator::Saved);
        sheets->confirmCancel = [] { return true; };
        sheets->cancelEdit();
        CHECK(!sheets->editing() && SheetStore::instance().find(aid)->text == "t y u");
        bool kept = false;
        for (const auto& v : SheetStore::instance().versions(aid)) kept |= v.text == "t y u i o p";
        CHECK(kept);
        // With auto-save off, nothing is written until Save.
        prefs.setAutoSave(false);
        sheets->beginEdit();
        editor->setPlainText("q w e");
        wait(1500);
        CHECK(SheetStore::instance().find(aid)->text == "t y u" && sheets->saveIndicator()->state() == SaveIndicator::Unsaved);
        CHECK(sheets->saveEdit() && SheetStore::instance().find(aid)->text == "q w e");
        prefs.setAutoSave(true);
        // Library view: search, favorites filter, sort, grid.
        sheets->setQuery("autosave");
        CHECK(sheets->visibleIds() == QStringList{aid});
        sheets->setQuery("");
        SheetStore::instance().setFavorite(aid, true);
        sheets->setFilter("favorites");
        CHECK(sheets->visibleIds() == QStringList{aid});
        sheets->setFilter("all");
        sheets->setSort(SheetsPage::Sort::Added);
        CHECK(!sheets->visibleIds().isEmpty() && sheets->visibleIds().first() == aid);   // newest first
        sheets->setSort(SheetsPage::Sort::Name);
        sheets->setGridView(true);
        wait(30);
        CHECK(sheets->gridView() && onDisk("sheets/view").toString() == "grid");
        sheets->setGridView(false);
        // Details tab: read-only until Edit; then it saves on its own. History tab lists versions.
        sheets->showTab(1);
        auto* author = [&]() -> QLineEdit* {
            for (QLineEdit* l : sheets->findChildren<QLineEdit*>()) if (l->placeholderText() == "Composer or arranger") return l;
            return nullptr;
        }();
        CHECK(author && author->isVisible() && author->isReadOnly() && sheets->findChild<QLabel*>("detailsReadOnly")->isVisible());
        CHECK(!sheets->findChild<QAbstractButton*>("chooseThumbnail")->isEnabled());
        CHECK(sheets->beginEdit());
        sheets->showTab(1);
        CHECK(author && !author->isReadOnly() && sheets->findChild<QAbstractButton*>("chooseThumbnail")->isEnabled());
        if (author) {
            author->setText("Beethoven");
            emit author->textEdited("Beethoven");
            wait(900);
            CHECK_EQ(SheetStore::instance().find(aid)->author, QString("Beethoven"));
        }
        CHECK(sheets->saveEdit() && author && author->isReadOnly());
        sheets->showTab(2);
        CHECK(!SheetStore::instance().versions(aid).isEmpty());
        sheets->showTab(0);
        // Sheet windows: separate editing, one editor at a time.
        SheetWindow* w = window.openSheetWindow(aid);
        CHECK(w && w->isVisible());
        CHECK(window.openSheetWindow(aid) == w);                     // the same window, not a second one
        CHECK(w && w->beginEdit());
        CHECK(!sheets->beginEdit());                                 // claimed by the window
        if (w) {
            w->editor()->setPlainText("z x c");
            CHECK(window.hasUnsavedEdits() || SheetStore::instance().find(aid)->text == "z x c");
            CHECK(w->save() && SheetStore::instance().find(aid)->text == "z x c");
            wait(30);
            CHECK(editor->toPlainText() == "z x c");                 // the main window follows
            CHECK(sheets->beginEdit());                              // released
            sheets->cancelEdit();
            w->close();
            wait(50);
        }
        CHECK(window.sheetWindows().isEmpty() && window.isVisible()); // closing it doesn't close shhh
        SheetStore::instance().remove(aid);
    }

    // --- Crash recovery: offered back, opened as unsaved edits, never saved by itself
    {
        int asked = 0;
        window.askRecover = [&](const RecoveryDraft& d) { ++asked; CHECK(d.name == "Lost work"); return 0; };
        const int before = int(SheetStore::instance().all().size());
        window.offerRecovery();
        CHECK_EQ(asked, 1);
        CHECK(window.current() == "sheets" && sheets->editing() && sheets->isDirty());
        CHECK(editor->toPlainText() == "t y u i o p");
        CHECK_EQ(int(SheetStore::instance().all().size()), before);  // nothing written
        CHECK(Recovery::instance().pending().isEmpty());
        sheets->cancelEdit();
        CHECK_EQ(int(SheetStore::instance().all().size()), before);
    }

    // --- Dashboard: sections can be reordered, hidden and restored, and that's remembered
    {
        auto* dash = window.findChild<DashboardPage*>();
        CHECK(dash);
        if (dash) {
            window.go("dashboard", false);
            CHECK(dash->order() == DashboardPage::allWidgets());
            dash->moveWidget("recent", -1);
            CHECK(dash->order().indexOf("recent") < dash->order().indexOf("actions"));
            CHECK(onDisk("dashboard/order").toStringList() == dash->order());
            dash->setWidgetVisible("overview", false);
            wait(30);
            CHECK(dash->hidden().contains("overview") && !dash->findChild<QWidget*>("dash-overview"));
            dash->setCustomizing(true);
            wait(30);
            CHECK(dash->findChild<QAbstractButton*>("dashSections") != nullptr);
            // While arranging, sections are covered: nothing inside can be clicked.
            CHECK(!dash->findChildren<QWidget*>("dashShield").isEmpty());
            {
                QWidget* shield = dash->findChildren<QWidget*>("dashShield").value(0);
                const QPoint mid = shield ? shield->rect().center() : QPoint();
                CHECK(shield && shield->isVisible() && shield->childAt(mid) == nullptr);
                const QString loadedBefore = ap.sheetId();
                if (shield) {
                    QMouseEvent press(QEvent::MouseButtonPress, mid, shield->mapToGlobal(mid), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QMouseEvent release(QEvent::MouseButtonRelease, mid, shield->mapToGlobal(mid), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(shield, &press);
                    QApplication::sendEvent(shield, &release);
                }
                CHECK(ap.sheetId() == loadedBefore && window.current() == "dashboard");
            }
            dash->setWidgetVisible("collections", true);
            wait(30);
            CHECK(dash->findChild<QWidget*>("dash-collections"));
            // Widths: half-width sections sit side by side; the choice is remembered.
            CHECK(dash->halfWidth("recent") && !dash->halfWidth("discover"));
            dash->setHalfWidth("discover", true);
            CHECK(dash->halfWidth("discover") && onDisk("dashboard/half").toStringList().contains("discover"));
            CHECK(dash->findChild<QAbstractButton*>("width-discover") != nullptr);
            dash->restoreDefault();
            dash->setCustomizing(false);
            wait(30);
            CHECK(dash->order() == DashboardPage::allWidgets() && dash->hidden() == QStringList{"collections"});
            CHECK(dash->findChild<QWidget*>("dash-welcome") && dash->findChild<QWidget*>("dash-overview") && dash->findChild<QWidget*>("dash-discover"));
            CHECK(!dash->halfWidth("discover") && dash->findChildren<QWidget*>("dashShield").isEmpty());
        }
    }

    // --- Sheet Library page: grid by default, categories, search, difficulty, sort, add
    {
        auto* lib = window.findChild<LibraryPage*>();
        CHECK(lib);
        if (lib) {
            window.go("library", false);
            wait(30);
            CHECK(lib->gridView() && lib->visibleIds().size() == 22);
            lib->setCategory("Anime");
            CHECK_EQ(lib->visibleIds().size(), 2);
            lib->setCategory("popular");
            for (const QString& id : lib->visibleIds()) CHECK(SheetCatalog::instance().isPopular(*SheetCatalog::instance().find(id)));
            lib->setCategory("all");
            lib->setQuery("beethoven");
            CHECK_EQ(lib->visibleIds().size(), 2);
            lib->setQuery({});
            lib->setLevelFilter(0);
            for (const QString& id : lib->visibleIds()) CHECK(SheetCatalog::instance().find(id)->level == 0);
            lib->setLevelFilter(-1);
            lib->setSortBy("Title");
            CHECK(lib->visibleIds().value(0) == "shhh-essentials/amazing-grace");
            lib->setSortBy("Popularity");
            CHECK(lib->visibleIds().value(0) == "shhh-essentials/fur-elise");
            lib->setGridView(false);
            CHECK(!lib->gridView() && onDisk("library/view").toString() == "list");
            lib->setGridView(true);
            const QString added = lib->addToMySheets("shhh-essentials/twinkle");
            CHECK(!added.isEmpty() && SheetStore::instance().find(added)->author == "Traditional");
            wait(30);
            lib->showPageOf("shhh-essentials/twinkle");                      // its page (7 sheets a page)
            wait(30);
            auto* card = lib->findChild<QWidget*>("catalog-shhh-essentials/twinkle");
            auto* addBtn = card ? card->findChild<QAbstractButton*>("add") : nullptr;
            CHECK(addBtn && !addBtn->isEnabled() && addBtn->text() == "Added");
            SheetStore::instance().remove(added);
        }
    }

    // --- Themes: right-click manages your own themes only; note colors are saved with the theme
    {
        auto* tp = window.findChild<ThemesPage*>();
        CHECK(tp);
        if (tp) {
            window.go("settings", false);
            settings->showCategory("appearance");
            CHECK(!tp->deleteTheme("midnight", false) && Theme::instance().find("midnight"));   // built-ins stay
            Palette mine = Theme::p();
            mine.id.clear();
            mine.source = QStringLiteral("custom");
            mine.name = Theme::instance().uniqueName("Right-click test");
            QString err;
            const QString id = Theme::instance().saveCustom(mine, &err);
            CHECK(!id.isEmpty());
            tp->editTheme(id);
            tp->setDraftNoteColor(int(SyntaxRole::Note), QColor("#ff3366"));
            CHECK(tp->saveCreator(true));
            CHECK(SyntaxColors::instance().overridesFor(id).value(int(SyntaxRole::Note)) == QColor("#ff3366"));
            CHECK(Theme::instance().currentId() == id && SyntaxColors::instance().color(SyntaxRole::Note) == QColor("#ff3366"));
            CHECK(SyntaxColors::instance().overridesFor("midnight").value(int(SyntaxRole::Note)) != QColor("#ff3366"));   // only this theme
            CHECK(tp->deleteTheme(id, false));
            CHECK(Theme::instance().currentId() == "midnight" && !Theme::instance().find(id) && SyntaxColors::instance().overridesFor(id).isEmpty());
        }
    }

    // --- The theme editor: built-ins protected, Save / Save as, revert and discard, live preview,
    // unsaved changes asked about, rename, export and import
    {
        auto* tp = window.findChild<ThemesPage*>();
        CHECK(tp);
        if (tp) {
            auto& th = Theme::instance();
            window.go("settings", false);
            settings->showCategory("appearance");
            const QString startTheme = th.currentId();
            const Palette midnight = *th.find("midnight");
            // A built-in opens as a new theme of your own; the built-in never changes.
            tp->editTheme("midnight");
            ThemeEditor* ed = tp->editor();
            int lowContrast = 0;
            ed->confirmLowContrast = [&lowContrast](int) { ++lowContrast; return true; };   // no dialog in tests
            CHECK(tp->creatorOpen() && ed->isNew() && ed->basedOnName() == "Midnight" && !ed->dirty());
            CHECK(tp->findChild<QWidget*>("themeGallery")->isHidden());   // the editor takes the gallery's place
            CHECK(tp->findChild<Tag*>("themeStatus") != nullptr);
            ed->setColor("accent", QColor("#E0A030"));
            CHECK(ed->dirty() && ed->modified("accent") && !ed->modified("text"));
            CHECK(ed->findChild<QWidget*>("revert-accent")->isVisibleTo(ed));
            ed->revert("accent");
            CHECK(!ed->dirty() && !ed->modified("accent"));
            // Exact values: a hex typed in, a corner roundness, an edge highlight.
            auto* hex = ed->findChild<QLineEdit*>("hex-accent");
            CHECK(hex);
            if (hex) { hex->setText("#3366cc"); emit hex->editingFinished(); }
            CHECK(ed->draft().accent == QColor("#3366CC"));
            if (hex) { hex->setText("#zz"); emit hex->editingFinished(); }
            CHECK(ed->draft().accent == QColor("#3366CC") && hex && hex->text() == "#3366CC");   // not a color: unchanged
            ed->setRadius(1.4);
            ed->setEdgeLight(0.09);
            ed->setNoteColor(int(SyntaxRole::Note), QColor("#ff5577"));
            CHECK(ed->modified("radius") && ed->modified("edgeLight") && ed->modified(QStringLiteral("note:%1").arg(int(SyntaxRole::Note))));
            // Live in app: the real app shows the draft; the saved theme isn't touched.
            ed->setLivePreview(true);
            CHECK(th.previewing() && Theme::p().accent == QColor("#3366CC") && std::abs(Theme::p().radius - 1.4) < 0.001);
            // Discard: everything back.
            ed->discardChanges();
            wait(120);
            CHECK(!ed->dirty() && ed->draft().accent == midnight.accent && Theme::p().accent == midnight.accent);
            ed->setLivePreview(false);
            CHECK(!th.previewing());
            // Save: a theme of your own, the built-in as it was.
            ed->setName(th.uniqueName("Copper"));
            ed->setColor("accent", QColor("#C8743A"));
            CHECK(ed->save(false));
            const QString copper = ed->editingId();
            CHECK(copper.startsWith("custom-") && !ed->isNew() && !ed->dirty() && th.find(copper)->accent == QColor("#C8743A"));
            CHECK(th.find("midnight")->accent == midnight.accent && th.find("midnight")->builtin());
            // Save as: a new theme; the one opened stays as it was saved.
            ed->setColor("accent", QColor("#5FA8D3"));
            CHECK(ed->saveAs(th.uniqueName("Copper blue")));
            const QString blue = ed->editingId();
            CHECK(blue != copper && th.find(blue)->accent == QColor("#5FA8D3") && th.find(copper)->accent == QColor("#C8743A"));
            // Unsaved changes: leaving asks — Cancel keeps them open, Discard drops them, Save keeps them.
            ed->setColor("accent", QColor("#9AB0C8"));
            CHECK(tp->editorDirty());
            int asked = 0;
            tp->askUnsaved = [&asked](const QString&) { ++asked; return 2; };
            tp->editTheme(copper);
            CHECK(asked == 1 && ed->editingId() == blue && ed->dirty());
            tp->askUnsaved = [&asked](const QString&) { ++asked; return 1; };
            tp->editTheme(copper);
            CHECK(asked == 2 && ed->editingId() == copper && th.find(blue)->accent == QColor("#5FA8D3"));
            ed->setColor("accent", QColor("#D4A574"));
            tp->askUnsaved = [&asked](const QString&) { ++asked; return 0; };
            CHECK(tp->canCloseEditor() && th.find(copper)->accent == QColor("#D4A574"));
            // A hard-to-read theme asks before it's saved.
            ed->setColor("text", ed->draft().sheet);
            CHECK(ed->save(false) && lowContrast == 1);
            ed->fixContrast();
            CHECK(Theme::contrastIssues(ed->draft()).isEmpty() && ed->save(false) && lowContrast == 1);
            emit ed->closeRequested();
            CHECK(!tp->creatorOpen() && !tp->findChild<QWidget*>("themeGallery")->isHidden());
            // Rename and delete: your own themes only.
            CHECK(tp->renameTheme(copper, th.uniqueName("Copper night")) && th.find(copper)->name.startsWith("Copper night"));
            CHECK(!tp->renameTheme("white", "Paper"));
            // Export, then import: the same theme comes back; a name in use asks.
            QTemporaryDir dir;
            const QString file = dir.filePath("copper.shhhtheme");
            SyntaxColors::instance().setOverridesFor(copper, {{int(SyntaxRole::ChordNote), QColor("#aa66ff")}});
            CHECK(tp->exportTheme(copper, file) && QFile::exists(file));
            const Palette exported = *th.find(copper);
            int conflicts = 0;
            tp->askImportConflict = [&conflicts](const QString&) { ++conflicts; return 1; };   // keep both
            QStringList got = tp->importThemeFiles({file});
            CHECK(got.size() == 1 && conflicts == 1 && got.first() != copper);
            if (got.size() == 1) {
                const Palette* in = th.find(got.first());
                CHECK(in && in->name != exported.name && in->accent == exported.accent && std::abs(in->radius - exported.radius) < 0.001);
                CHECK(SyntaxColors::instance().overridesFor(got.first()).value(int(SyntaxRole::ChordNote)) == QColor("#aa66ff"));
                th.removeCustom(got.first());
            }
            const int count = int(th.themes().size());
            tp->askImportConflict = [&conflicts](const QString&) { ++conflicts; return 2; };   // skip
            CHECK(tp->importThemeFiles({file}).isEmpty() && int(th.themes().size()) == count);
            tp->askImportConflict = [&conflicts](const QString&) { ++conflicts; return 0; };   // replace
            got = tp->importThemeFiles({file});
            CHECK(got == QStringList{copper} && int(th.themes().size()) == count);
            // Deleted, then imported again: it's back with its colors, roundness and note colors.
            CHECK(tp->deleteTheme(copper, false) && !th.find(copper));
            got = tp->importThemeFiles({file});
            CHECK(got.size() == 1 && th.find(got.first()) && th.find(got.first())->name == exported.name
                  && th.find(got.first())->panel == exported.panel);
            // A built-in's name is never taken over: the imported theme gets one of its own.
            QFile f(file);
            QByteArray data;
            if (f.open(QIODevice::ReadOnly)) data = f.readAll();
            f.close();
            QJsonObject o = QJsonDocument::fromJson(data).object();
            o["name"] = "Midnight";
            const QString clash = dir.filePath("midnight.shhhtheme");
            QFile w(clash);
            if (w.open(QIODevice::WriteOnly)) w.write(QJsonDocument(o).toJson());
            w.close();
            const QStringList renamed = tp->importThemeFiles({clash});
            CHECK(renamed.size() == 1 && th.find(renamed.value(0)) && th.find(renamed.value(0))->name != "Midnight"
                  && th.find("midnight")->builtin() && th.find("midnight")->accent == midnight.accent);
            // Corrupt or foreign files: nothing imported.
            const QString junk = dir.filePath("junk.shhhtheme");
            QFile j(junk);
            if (j.open(QIODevice::WriteOnly)) j.write("{ not really");
            j.close();
            CHECK(tp->importThemeFiles({junk}).isEmpty() && int(th.themes().size()) == count + 1);
            for (const QString& id : renamed + got) th.removeCustom(id);
            th.removeCustom(blue);
            th.setTheme(startTheme);
        }
    }

    // --- Help → Notation guide is a popup
    {
        NotationGuideDialog guide(&window);
        guide.show();
        wait(30);
        CHECK(guide.isVisible() && guide.findChild<SheetEditor*>("guideExample") && !guide.grab().isNull());
        guide.close();
        bool hasGuide = false;
        for (const Command& c : window.commands()) hasGuide |= c.id == "action:notation-guide";
        CHECK(hasGuide);
    }

    // --- Collections page
    {
        auto* cp = window.findChild<CollectionsPage*>();
        CHECK(cp);
        if (cp) {
            window.go("collections", false);
            const QString id = cp->createCollection("Practice");
            CHECK(!id.isEmpty() && cp->currentId() == id);
            QString err;
            const QString sid = SheetStore::instance().create("In a collection", "t", &err);
            CollectionStore::instance().addSheet(id, sid);
            wait(200);
            bool listed = false;
            for (SheetItem* it : cp->findChildren<SheetItem*>()) listed |= it->sheetId() == sid && it->isVisible();
            CHECK(listed);
            if (!listed) {
                std::printf("  FAILINFO page visible=%d window=%s visible=%d\n", cp->isVisible(), qPrintable(window.current()), window.isVisible());
                std::printf("  FAILINFO current=%s items=%d\n", qPrintable(cp->currentId()), int(cp->findChildren<SheetItem*>().size()));
                for (SheetItem* it : cp->findChildren<SheetItem*>()) std::printf("  FAILINFO item %s visible=%d\n", qPrintable(it->sheetId()), it->isVisible());
                std::printf("  FAILINFO members=%s sid=%s\n", qPrintable(CollectionStore::instance().find(id).sheetIds.join(",")), qPrintable(sid));
            }
            // Search finds collections by name or by the sheets in them; each sheet can be loaded and copied.
            cp->setQuery("in a coll");
            CHECK(cp->visibleCollections() == QStringList{id} && cp->visibleSheets() == QStringList{sid} && cp->currentId() == id);
            cp->setQuery("practice");
            CHECK(cp->visibleCollections().contains(id));
            cp->setQuery("no such sheet anywhere");
            CHECK(cp->visibleCollections().isEmpty() && cp->visibleSheets().isEmpty());
            cp->setQuery({});
            cp->select(id);
            wait(30);
            auto* load = cp->findChild<QAbstractButton*>("load-" + sid);
            CHECK(load && load->text() == "Load in Autoplayer");
            if (load) load->click();
            CHECK(Autoplayer::instance().sheetId() == sid && window.current() == "autoplayer");
            window.go("collections", false);
            QApplication::clipboard()->clear();
            if (auto* copy = cp->findChild<QAbstractButton*>("copy-" + sid)) copy->click();
            CHECK_EQ(QApplication::clipboard()->text(), QString("t"));
            cp->select(CollectionStore::kFavorites);
            CHECK(cp->currentId() == CollectionStore::kFavorites);
            CollectionStore::instance().remove(id);
            SheetStore::instance().remove(sid);
            wait(30);
        }
    }

    // --- History and Statistics read the real sessions
    {
        auto* hp = window.findChild<HistoryPage*>();
        auto* st = window.findChild<StatisticsPage*>();
        CHECK(hp && st);
        if (hp && st) {
            window.go("history", false);
            CHECK_EQ(hp->shownCount(), int(PlaybackHistory::instance().all().size()));
            hp->setQuery("B");   // the sheet called "B" from the history test (sessions of "A" don't match)
            CHECK(hp->shownCount() >= 1 && hp->shownCount() < int(PlaybackHistory::instance().all().size()));
            hp->setQuery("no such thing");
            CHECK_EQ(hp->shownCount(), 0);
            hp->setQuery("");
            window.go("statistics", false);
            wait(30);
            QStringList values;
            QWidget* usage = st->findChild<QWidget*>("usageTiles");
            CHECK(usage);
            if (usage) for (QLabel* l : usage->findChildren<QLabel*>("statValue")) values << l->text();
            CHECK(values.size() == 5 && values[0] == QString::number(PlaybackHistory::instance().all().size()));
            CHECK(values.size() == 5 && values[3] == QString::number(SheetStore::instance().all().size()));
            // The loaded sheet's analysis: figures and charts from its timing plan.
            CHECK(st->findChild<QWidget*>("sheetAnalysis") != nullptr);
            if (!Autoplayer::instance().plan().notes.isEmpty()) {
                CHECK(st->findChild<QWidget*>("analysisTiles") && st->findChild<QWidget*>("gapHistogram") && st->findChild<QWidget*>("noteDistribution"));
                QWidget* tiles = st->findChild<QWidget*>("analysisTiles");
                QStringList figures;
                if (tiles) for (QLabel* l : tiles->findChildren<QLabel*>("statValue")) figures << l->text();
                CHECK(figures.size() == 8 && figures.value(0) == QLocale().toString(Autoplayer::instance().total()));
            }
        }
    }

    // --- Theme creator: live draft, saved as a custom theme, applied at once
    {
        auto* tp = window.findChild<ThemesPage*>();
        CHECK(tp);
        if (tp) {
            window.go("settings", false);
            settings->showCategory("appearance");
            const int before = int(Theme::instance().themes().size());
            emit Bus::instance().editTheme({});
            CHECK(tp->creatorOpen());
            tp->setDraftName("Amber night");
            tp->setDraftColor("accent", QColor("#FFB347"));
            CHECK(tp->saveCreator(true));
            CHECK(!tp->creatorOpen());
            CHECK_EQ(int(Theme::instance().themes().size()), before + 1);
            CHECK(Theme::p().name == "Amber night" && Theme::p().accent == QColor("#FFB347"));
            CHECK(Theme::p().custom());
            const QString id = Theme::p().id;
            CHECK(tp->findChild<QWidget*>("theme-" + id) != nullptr);
            Theme::instance().removeCustom(id);
            CHECK(Theme::p().id == "midnight");
        }
    }

    // --- Focus Mode: sidebar and top bar out of the way, the sheet bigger, easy to leave
    {
        window.go("autoplayer", false);
        player->setFullView(true);
        wait(350);
        const int normalWidth = player->findChild<SheetEditor*>("fullView")->width();
        window.go("dashboard", false);
        window.setFocusMode(true);
        wait(400);
        CHECK(window.focusMode() && window.current() == "autoplayer" && player->focusMode() && player->fullView());
        CHECK(!window.sidebar()->isVisible() && !window.topBar()->isVisible());
        auto* full = player->findChild<SheetEditor*>("fullView");
        CHECK(full && full->parentWidget()->height() >= 320 && full->width() > normalWidth);   // the session panel makes way
        CHECK(findByText<QAbstractButton>(player, "Exit Focus Mode") && findByText<QAbstractButton>(player, "Exit Focus Mode")->isVisible());
        findByText<QAbstractButton>(player, "Exit Focus Mode")->click();
        wait(400);
        CHECK(!window.focusMode() && window.sidebar()->isVisible() && window.topBar()->isVisible() && !player->focusMode());
    }

    // --- Command palette: everything in one place, keyboard driven, commands really run
    {
        CommandPalette* pal = window.palette();
        pal->open();
        CHECK(pal->isOpen());
        QStringList titles = pal->visibleTitles();
        CHECK(titles.contains("Dashboard") && titles.contains("Start playback") && titles.contains("Create new sheet"));
        pal->setQuery("trig");
        CHECK(!pal->visibleTitles().isEmpty() && pal->visibleTitles().first() == "Trigger key");
        QLineEdit* field = pal->findChild<QLineEdit*>();
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(field, &enter);
        wait(500);
        CHECK(!pal->isOpen() && window.current() == "settings" && settings->triggerRow()->highlighted());
        pal->open();
        CHECK(!pal->visibleTitles().isEmpty() && pal->visibleTitles().first() == "Trigger key");   // recent first
        pal->setQuery("nwsh");                                       // letters in order find "Create new sheet"
        CHECK(pal->visibleTitles().contains("Create new sheet"));
        pal->setQuery("pasted");
        CHECK(pal->visibleTitles().contains("Pasted sheet"));
        const QString first = pal->selectedId();
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(field, &down);
        CHECK(pal->visibleTitles().size() == 1 ? pal->selectedId() == first : pal->selectedId() != first);
        pal->setQuery("zzzz qqq");
        CHECK(pal->visibleTitles().isEmpty() && pal->isOpen());
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(field, &esc);
        wait(200);
        CHECK(!pal->isOpen());
        // Commands do what they say.
        CHECK(pal->runId("page:statistics") && window.current() == "statistics");
        CHECK(pal->runId("theme:onyx") && Theme::p().id == "onyx");
        CHECK(pal->runId("theme:midnight") && Theme::p().id == "midnight");
        CHECK(ap.total() > 0);
        pal->open();
        CHECK(pal->runId("action:loop") && ap.loopEnabled());
        pal->open();
        CHECK(pal->runId("action:loop") && !ap.loopEnabled());
        ap.clearLoop();
        pal->open();
        CHECK(pal->runId("action:start") && ap.active());
        pal->open();
        CHECK(pal->runId("action:pause") && ap.paused());
        pal->open();
        CHECK(pal->runId("action:stop") && !ap.inSession());
        const bool fav = SheetStore::instance().find(ap.sheetId()) && SheetStore::instance().find(ap.sheetId())->favorite;
        window.go("autoplayer", false);
        pal->open();
        CHECK(pal->runId("action:favorite"));
        CHECK(SheetStore::instance().find(ap.sheetId()) && SheetStore::instance().find(ap.sheetId())->favorite != fav);
        pal->open();
        CHECK(pal->runId("action:focus") && window.focusMode());
        pal->open();
        CHECK(pal->runId("action:focus") && !window.focusMode());
        wait(300);
        pal->open();
        CHECK(pal->runId("action:theme-creator") && window.current() == "settings" && settings->category() == "appearance"
              && window.findChild<ThemesPage*>()->creatorOpen());
        window.findChild<ThemesPage*>()->closeCreator();
        pal->open();
        CHECK(pal->runId("action:new-sheet") && window.current() == "sheets" && sheets->editing() && sheets->currentId().isEmpty());
        sheets->cancelEdit();
        CHECK(!pal->runId("no-such-command"));
    }

    // --- Notifications: kinds, and the same message doesn't stack
    {
        auto toastsWith = [&](const QString& text) {
            int n = 0;
            for (Toast* t : window.findChildren<Toast*>()) n += t->message() == text && t->isVisible();
            return n;
        };
        notifyError("Same problem");
        notifyError("Same problem");
        toast("Done!");
        wait(50);
        CHECK_EQ(toastsWith("Same problem"), 1);
        CHECK_EQ(toastsWith("Done!"), 1);
        CHECK(ToastHost::lifetime(Bus::Error) > ToastHost::lifetime(Bus::Success));
    }

    // --- Startup page preference
    {
        prefs.setStartPage("sheets");
        {
            MainWindow other;
            other.tray()->hide();
            CHECK_EQ(other.current(), QString("sheets"));
        }
        prefs.setStartPage("last");
        window.go("collections", false);
        {
            MainWindow other;
            other.tray()->hide();
            CHECK_EQ(other.current(), QString("collections"));
        }
        prefs.setStartPage("dashboard");
        window.go("autoplayer", false);
    }


    // --- Speed, presets, schedule and queue on the Autoplayer page; Key Repeater in Settings
    {
        window.go("autoplayer", false);
        auto* sessionTabs = player->findChild<TabBar*>("sessionTabs");
        CHECK(sessionTabs && sessionTabs->count() == 4 && sessionTabs->tabText(0) == "Playing" && sessionTabs->tabText(3) == "Target");
        if (sessionTabs) sessionTabs->setIndex(1);                          // Sound: speed, tempo and pitch
        wait(30);
        auto* speed = player->findChild<QSpinBox*>("speed");
        CHECK(speed && speed->value() == 100 && speed->isVisibleTo(player));
        if (speed) speed->setValue(150);
        CHECK_EQ(prefs.speedPercent(), 150);
        auto* speedReset = player->findChild<Button*>("speedReset");
        CHECK(speedReset && speedReset->isVisible());
        if (speedReset) speedReset->click();
        CHECK_EQ(prefs.speedPercent(), 100);
        auto* preset = player->findChild<Dropdown*>("preset");
        CHECK(preset && preset->currentIndex() < 0);
        prefs.setSpeedPercent(120);
        const QString pid = PresetStore::instance().add(PresetStore::capture("Slowish"));
        wait(20);
        CHECK(preset && preset->current() == "Slowish");                   // the preset in use is shown
        prefs.setSpeedPercent(100);
        wait(20);
        CHECK(preset && preset->currentIndex() < 0);
        if (preset) preset->setCurrent("Slowish");
        CHECK_EQ(prefs.speedPercent(), 120);
        PresetStore::instance().remove(pid);
        prefs.setSpeedPercent(100);
        if (sessionTabs) sessionTabs->setIndex(2);                          // Sheet: the preset and the queue
        auto* sched = player->findChild<Button*>("schedule");
        wait(30);
        CHECK(sched && !sched->isVisible());                               // Manual: no scheduling
        ap.setMode(Autoplayer::Mode::Automatic);                            // Automatic's, on by default
        wait(30);
        CHECK(sched && sched->isVisible());
        player->schedule(30);
        wait(20);
        CHECK(ap.scheduled() && sched && sched->text().startsWith("Starts in 0:3"));
        player->toggle();                                                   // the big button cancels it
        CHECK(!ap.scheduled() && !ap.inSession());
        ap.setMode(Autoplayer::Mode::Manual);
        QString err;
        const QString q1 = SheetStore::instance().create("Queue one", "a", &err), q2 = SheetStore::instance().create("Queue two", "s", &err);
        const QString q3 = SheetStore::instance().create("Queue three", "d", &err);
        ap.enqueue(q1);
        ap.enqueue(q2);
        ap.enqueue(q3);
        wait(20);
        // The queue panel: the count, numbered rows with a grip and an x, Previous and Next.
        auto* panel = player->findChild<QueuePanel*>("queuePanel");
        CHECK(panel && player->findChild<QWidget*>("queue-2") != nullptr);
        if (panel) {
            CHECK(panel->findChild<QLabel*>("queueCount")->text().contains("3 up next"));
            auto* row0 = panel->findChild<QWidget*>("queue-0");
            CHECK(row0 && row0->findChild<QLabel*>("queueGrip") && row0->findChild<QAbstractButton*>("queueRemove"));
            CHECK(panel->findChild<QAbstractButton*>("queuePlay")->isEnabled() && !panel->findChild<QAbstractButton*>("queuePrevious")->isEnabled());
            // Dragging a row: the first to the end, then the last to the top (as a drop does it).
            CHECK(panel->dropRow(0, 3) && ap.queue() == (QStringList{q2, q3, q1}));
            CHECK(panel->dropRow(2, 0) && ap.queue() == (QStringList{q1, q2, q3}));
            CHECK(!panel->dropRow(1, 1) && !panel->dropRow(1, 2));                     // onto itself: nothing moves
            {   // A real drop, through the list: the second row dropped below the third.
                auto* list = panel->findChild<QWidget*>("queue");
                auto* third = panel->findChild<QWidget*>("queue-2");
                CHECK(list && third);
                if (list && third) {
                    QMimeData mime;
                    mime.setData(QueuePanel::kRowMime, "1");
                    const QPointF at(10, third->geometry().bottom() - 2);
                    QDragEnterEvent enter(at, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(list, &enter);
                    QDropEvent drop(at, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(list, &drop);
                    wait(30);
                    CHECK(ap.queue() == (QStringList{q1, q3, q2}));
                }
            }
            // Its x takes one out.
            if (auto* x = panel->findChild<QWidget*>("queue-1")->findChild<QAbstractButton*>("queueRemove")) x->click();
            wait(20);
            CHECK(ap.queue() == (QStringList{q1, q2}) && panel->findChild<QLabel*>("queueCount")->text().contains("2 up next"));
            // Next plays the first; now playing shows it with its progress; Previous goes back.
            const QString before = ap.sheetId();
            panel->findChild<QAbstractButton*>("queuePlay")->click();
            wait(30);
            CHECK(ap.sheetId() == q1 && ap.queue() == QStringList{q2});
            auto* nowName = panel->findChild<QLabel*>("queueNowName");
            CHECK(!panel->findChild<QWidget*>("queueNow")->isHidden() && nowName->text() == "Queue one");
            CHECK(panel->findChild<QLabel*>("queueNowState")->text().contains("note 1 of 1"));
            CHECK(panel->findChild<QAbstractButton*>("queuePrevious")->isEnabled());
            // The wait-or-go switch is the same setting as the engine's.
            auto* advance = panel->findChild<Toggle*>("queueAdvance");
            CHECK(advance && advance->isChecked());
            if (advance) advance->click();
            CHECK(!ap.queueAdvances());
            if (advance) advance->click();
            CHECK(ap.queueAdvances());
            if (!before.isEmpty() && SheetStore::instance().find(before)) {
                CHECK(ap.playPreviousInQueue(&err));
                wait(20);
                CHECK(ap.sheetId() == before && ap.queue() == (QStringList{q1, q2}));
            }
            ap.stop();
            // Clear: empty, and it says what a queue is for.
            panel->findChild<QAbstractButton*>("queueClear")->click();
            wait(20);
            CHECK(ap.queue().isEmpty() && !panel->findChild<QWidget*>("queue-0"));
        }
        ap.enqueue(q1);
        ap.enqueue(q2);
        ap.moveInQueue(1, 0);
        CHECK(ap.queue() == (QStringList{q2, q1}));
        SheetStore::instance().remove(q3);
        SheetStore::instance().remove(q2);                                  // a deleted sheet leaves the queue
        CHECK(ap.queue() == QStringList{q1});
        ap.clearQueue();
        SheetStore::instance().remove(q1);
        CHECK(ap.queue().isEmpty());

        window.go("settings", false);
        wait(30);
        auto* krOn = settings->findChild<Toggle*>("repeaterEnabled");
        CHECK(krOn && !krOn->isChecked());
        auto* krInterval = settings->findChild<QSpinBox*>("repeaterInterval");
        CHECK(krInterval && !krInterval->parentWidget()->isEnabled());      // nothing to set while it's off
        if (krOn) krOn->click();
        wait(20);
        CHECK(prefs.keyRepeater().enabled && krInterval && krInterval->parentWidget()->isEnabled());
        if (krInterval) krInterval->setValue(90);
        CHECK_EQ(prefs.keyRepeater().intervalMs, 90);
        CHECK(settings->findChild<Toggle*>(QStringLiteral("repeaterKey-%1").arg(Keys::kDefaultTrigger)));
        if (krOn) krOn->click();
        CHECK(!prefs.keyRepeater().enabled);
        prefs.setKeyRepeater(KeyRepeater{});
        auto* delay = settings->findChild<QSpinBox*>("startDelay");
        CHECK(delay && delay->value() == 0 && delay->specialValueText() == "Off");
        CHECK(settings->findChild<Button*>("savePreset"));
        window.go("autoplayer", false);
    }

    // --- Humanizer page: two separate Humanizers, Manual first
    {
        auto* hp = window.findChild<HumanizerPage*>();
        CHECK(hp);
        if (hp) {
            hp->showAutomatic(false);
            window.go("humanizer", false);
            wait(30);
            auto* press = hp->findChild<QSpinBox*>("pressDelay");
            CHECK(press && !hp->findChild<QSpinBox*>("baseDelay"));          // only Manual's own controls
            if (press) press->setValue(35);
            CHECK(HumanizerStore::instance().manual().press.toString() == "35" && !HumanizerStore::instance().manual().builtin);
            CHECK(HumanizerStore::instance().findManual("manual-default")->press.isEmpty());
            hp->showAutomatic(true);
            wait(30);
            CHECK(!hp->findChild<QSpinBox*>("pressDelay") && hp->findChild<QSpinBox*>("baseDelay"));
            CHECK(HumanizerStore::instance().activeAutoId() == "auto-default");   // the other one is untouched
            const QByteArray before = QJsonDocument(HumanizerStore::instance().automatic().toJson()).toJson();
            const int basicSections = int(hp->findChildren<Panel*>().size());
            prefs.setDetailLevel(Preferences::DetailLevel::Expert);
            wait(30);
            CHECK(int(hp->findChildren<Panel*>().size()) > basicSections);   // more shown…
            CHECK(QJsonDocument(HumanizerStore::instance().automatic().toJson()).toJson() == before);   // …nothing changed
            CHECK(hp->findChild<QWidget*>("curveEditor") && hp->findChild<Slider*>("autoIntensity") && hp->findChild<QLabel*>("comparisonSummary"));
            auto* playTiming = hp->findChild<SegmentedControl*>("playTiming");
            CHECK(playTiming);
            if (playTiming) {
                playTiming->setIndex(1);
                CHECK(prefs.originalTiming() && ap.plan().original);   // play the original, to compare
                playTiming->setIndex(0);
                CHECK(!prefs.originalTiming() && !ap.plan().original);
            }
            hp->showAutomatic(false);
            wait(30);
            auto* brackets = hp->findChild<QLineEdit*>("bracketConfig");
            CHECK(brackets);
            if (brackets) {
                brackets->setText("<0-10> [8] {90;110}");
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QApplication::sendEvent(brackets, &enter);
                CHECK(HumanizerStore::instance().manual().run.toString() == "90;110" && HumanizerStore::instance().manual().roll.toString() == "8");
            }
            prefs.setDetailLevel(Preferences::DetailLevel::Basic);
            HumanizerStore::instance().removeManual(HumanizerStore::instance().activeManualId());
            CHECK(HumanizerStore::instance().activeManualId() == "manual-default");
            // Reset puts a panel's settings back; presets switch profiles in one click; panels fold and remember it.
            hp->showAutomatic(true);
            wait(30);
            auto* base = hp->findChild<QSpinBox*>("baseDelay");
            auto* resetPace = hp->findChild<QAbstractButton*>("reset-pace");
            CHECK(base && resetPace && !resetPace->isEnabled());
            if (base && resetPace) {
                base->setValue(420);
                CHECK(HumanizerStore::instance().automatic().baseDelayMs == 420 && resetPace->isEnabled());
                resetPace->click();
                wait(30);
                CHECK(HumanizerStore::instance().automatic().baseDelayMs == 300);
                HumanizerStore::instance().removeAuto(HumanizerStore::instance().activeAutoId());
            }
            wait(30);
            auto* random = hp->findChild<QAbstractButton*>("preset-auto-random");
            CHECK(random && !random->isChecked());
            if (random) random->click();
            wait(30);
            CHECK(HumanizerStore::instance().activeAutoId() == "auto-random");
            HumanizerStore::instance().setActiveAuto("auto-default");
            wait(30);
            auto* pace = hp->findChild<Panel*>("panel-pace");
            CHECK(pace && pace->expanded());
            if (pace) {
                pace->setExpanded(false, false);
                CHECK(!pace->expanded() && Paths::settings().value("humanizer/folded").toStringList().contains("pace"));
                pace->setExpanded(true, false);
                CHECK(!Paths::settings().value("humanizer/folded").toStringList().contains("pace"));
            }
            CHECK(hp->findChild<Panel*>("panel-preview") && hp->findChild<Panel*>("panel-presets"));
            hp->showAutomatic(false);
            wait(30);
        }
    }

    // --- Shared controls: slider and number in step, ranges kept, default on double-click, descriptions
    {
        ValueControl vc(0, 1000, 100, 50, " ms", 0, 200, 5);
        int got = -1;
        QObject::connect(&vc, &ValueControl::valueChanged, [&](int v) { got = v; });
        vc.field()->spin()->setValue(150);
        CHECK(got == 150 && vc.slider()->value() == 150);
        vc.field()->spin()->setValue(5000);                      // past the maximum: clamped
        CHECK(vc.value() == 1000 && vc.slider()->value() == 200 && got == 1000);
        vc.slider()->setValue(40);                               // dragging: the number follows, nothing chosen yet
        CHECK(vc.field()->value() == 40 && got == 1000);
        emit vc.slider()->committed(40);
        CHECK(got == 40);
        vc.resize(330, 40);
        QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(20, 10), vc.slider()->mapToGlobal(QPointF(20, 10)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(vc.slider(), &dbl);
        CHECK(vc.value() == 50 && got == 50);                    // double-click: the default
        NumberField nf(0, 10, 9);
        const auto steps = nf.findChildren<IconButton*>();
        CHECK(steps.size() == 2);
        if (steps.size() == 2) {
            steps[1]->click();
            CHECK(nf.value() == 10 && !steps[1]->isEnabled());   // at the maximum, + is off
            steps[0]->click();
            CHECK(nf.value() == 9 && steps[1]->isEnabled());
        }
        Dropdown dd({"A", "B"}, "B");
        dd.setDescriptions({"First", "Second"});
        CHECK(dd.toolTip() == "Second");
        dd.setCurrent("A");
        CHECK(dd.toolTip() == "First");
        Panel panel("info", "Title", "Line");
        panel.body()->addWidget(new QLabel("x"));
        bool toggled = true;
        QObject::connect(&panel, &Panel::toggled, [&](bool on) { toggled = on; });
        panel.setExpanded(false, false);
        CHECK(!panel.expanded() && !toggled);
    }

    // --- Visual Viewer: select, inspect, set timing, undo, bulk edits, bookmarks, jump
    {
        auto* vp = qobject_cast<ViewerPage*>(window.page("viewer"));
        CHECK(vp);
        QString err;
        const QString vid = SheetStore::instance().create("Viewer test", "t y u [tu] {yu} t", &err);
        CHECK(ap.loadSheet(vid, &err));
        ap.setMode(Autoplayer::Mode::Automatic);
        CHECK(player->findChild<SegmentedControl*>("playMode")->index() == 0);   // every view shows the same mode (Automatic first)
        if (vp) {
            window.go("viewer", false);
            wait(60);
            RollView* roll = vp->workspace()->roll();
            roll->fit();
            wait(30);
            const QRectF r = roll->noteRect(1);
            CHECK(!r.isEmpty());
            QMouseEvent press(QEvent::MouseButtonPress, r.center(), roll->mapToGlobal(r.center()), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, r.center(), roll->mapToGlobal(r.center()), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(roll, &press);
            QApplication::sendEvent(roll, &release);
            wait(30);
            CHECK(roll->selection() == QSet<int>{1} && roll->primary() == 1);
            CHECK(!vp->workspace()->editing() && !roll->timelineEditing());          // the viewer opens read-only
            CHECK_EQ(ap.position(), 1);                                  // clicking a note plays from it
            CHECK(ap.seek(0));
            auto* facts = vp->workspace()->findChild<QLabel*>("noteFacts");
            CHECK(facts && facts->text().contains("300 ms"));
            QMouseEvent dbl(QEvent::MouseButtonDblClick, r.center(), roll->mapToGlobal(r.center()), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(roll, &dbl);
            CHECK_EQ(ap.position(), 1);                                  // double-click jumps
            // Dragging the playhead (or anywhere on the ruler) moves playback with it.
            {
                const double x3 = roll->noteRect(3).left() + 2;
                QMouseEvent p0(QEvent::MouseButtonPress, QPointF(x3, 6), roll->mapToGlobal(QPointF(x3, 6)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent r0(QEvent::MouseButtonRelease, QPointF(x3, 6), roll->mapToGlobal(QPointF(x3, 6)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(roll, &p0);
                QApplication::sendEvent(roll, &r0);
                CHECK_EQ(ap.position(), 3);
                ap.seek(1);
            }
            // Viewing never changes anything.
            vp->workspace()->editSelection([](NoteOverride& o) { o.gapMode = NoteOverride::Gap::Fixed; o.gapMs = 900; }, "test");
            CHECK_EQ(ap.plan().notes[1].gapMs, 300);
            CHECK(!vp->workspace()->deleteSelection() && SheetStore::instance().find(vid)->text == "t y u [tu] {yu} t");
            vp->workspace()->setEditing(true);
            CHECK(vp->workspace()->editing() && roll->timelineEditing());
            {   // A note's many settings scroll inside their card: the page keeps its height.
                wait(80);
                auto* side = vp->workspace()->findChild<QWidget*>("noteSidePanel");
                auto* scroll = vp->workspace()->findChild<QScrollArea*>("noteSettingsScroll");
                CHECK(side && scroll);
                if (side && scroll && side->sizePolicy().verticalPolicy() == QSizePolicy::Ignored) {   // beside the notes
                    const int withPanel = vp->workspace()->sizeHint().height();
                    side->hide();
                    const int withoutPanel = vp->workspace()->sizeHint().height();
                    side->show();
                    wait(20);
                    CHECK(withPanel <= withoutPanel + 2);                                            // it adds no height
                    if (withPanel > withoutPanel + 2) std::printf("  FAILINFO page %d with the panel, %d without\n", withPanel, withoutPanel);
                    CHECK(scroll->widget()->sizeHint().height() > scroll->viewport()->height());     // more than fits…
                    CHECK(scroll->verticalScrollBar()->maximum() > 0);                               // …so it scrolls
                    CHECK(side->geometry().bottom() <= roll->window()->height());
                } else if (side && scroll) {
                    CHECK(scroll->height() <= 520);                                                  // below the notes: capped
                }
            }
            {   // The editing tools: Add, Cut and Delete over the notes — each one undo step, the pointer showing which.
                NoteWorkspace* ws = vp->workspace();
                SheetDocument* doc = roll->document();
                auto* bar = ws->findChild<QWidget*>("editTools");
                auto* addB = ws->findChild<QAbstractButton*>("toolAdd");
                auto* cutB = ws->findChild<QAbstractButton*>("toolCut");
                auto* delB = ws->findChild<QAbstractButton*>("toolDelete");
                CHECK(bar && addB && cutB && delB && !bar->isHidden() && ws->tool() == int(RollView::Tool::Select));
                if (bar && addB && cutB && delB) {
                    const QString start = doc->state().text;
                    const int notes = int(doc->plan().notes.size());
                    auto mouse = [roll](QEvent::Type type, const QPointF& at, Qt::MouseButtons buttons = Qt::NoButton) {
                        QMouseEvent ev(type, at, roll->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
                        QApplication::sendEvent(roll, &ev);
                    };
                    auto click = [&](const QPointF& at) {
                        mouse(QEvent::MouseButtonPress, at, Qt::LeftButton);
                        mouse(QEvent::MouseButtonRelease, at);
                        wait(20);
                    };
                    // Add: lit, the pointer a plus over the notes (and only there).
                    addB->click();
                    CHECK(ws->tool() == int(RollView::Tool::Add) && roll->tool() == RollView::Tool::Add && addB->isChecked() && !cutB->isChecked());
                    const QRectF n1 = roll->noteRect(1);
                    mouse(QEvent::MouseMove, n1.center());
                    CHECK(roll->cursor().shape() == Qt::BitmapCursor);
                    mouse(QEvent::MouseMove, QPointF(n1.center().x(), 4));                           // over the time ruler
                    CHECK(roll->cursor().shape() != Qt::BitmapCursor);
                    QEvent leave(QEvent::Leave);
                    QApplication::sendEvent(roll, &leave);
                    CHECK(roll->cursor().shape() == Qt::ArrowCursor);
                    // A click just after note 1, on its row: a note like it, right after it.
                    click(QPointF(n1.right() + 3, n1.center().y()));
                    CHECK_EQ(int(doc->plan().notes.size()), notes + 1);
                    CHECK(doc->sheet().events.size() > 2 && doc->sheet().events[2].steps.value(0).keys == doc->sheet().events[1].steps.value(0).keys);
                    CHECK(ws->undo() && doc->state().text == start);                              // exactly as it was
                    CHECK(ws->redo() && int(doc->plan().notes.size()) == notes + 1);
                    CHECK(ws->undo() && doc->state().text == start);
                    // Cut: the note clicked leaves the sheet and goes to the clipboard.
                    cutB->click();
                    CHECK(ws->tool() == int(RollView::Tool::Cut) && cutB->isChecked() && !addB->isChecked());
                    mouse(QEvent::MouseMove, roll->noteRect(3).center());
                    CHECK(roll->cursor().shape() == Qt::BitmapCursor);
                    click(roll->noteRect(3).center());                                             // [tu]
                    CHECK(int(doc->plan().notes.size()) == notes - 1 && ws->notesClipboard() == "[tu]");
                    CHECK(QGuiApplication::clipboard()->text() == "[tu]" && !doc->state().text.contains("[tu]"));
                    // Pasted back after the selected note (the one after the cut): all six again.
                    CHECK(ws->pasteNotes() && int(doc->plan().notes.size()) == notes && doc->state().text.contains("[tu]"));
                    CHECK(ws->undo() && ws->undo() && doc->state().text == start);
                    // A selection is cut whole by clicking any of its notes.
                    ws->selectNotes({0, 1}, 0);
                    click(roll->noteRect(1).center());
                    CHECK(int(doc->plan().notes.size()) == notes - 2 && ws->notesClipboard() == "t y");
                    CHECK(ws->undo() && doc->state().text == start);
                    // Delete: the note clicked is gone from the sheet itself.
                    delB->click();
                    CHECK(ws->tool() == int(RollView::Tool::Delete) && delB->isChecked() && !cutB->isChecked());
                    click(roll->noteRect(0).center());
                    CHECK(int(doc->plan().notes.size()) == notes - 1 && !doc->state().text.startsWith("t y"));
                    CHECK(ws->undo() && doc->state().text == start);
                    CHECK(ws->redo() && int(doc->plan().notes.size()) == notes - 1);
                    CHECK(ws->undo() && doc->state().text == start);
                    // The lit tool clicked again — or Esc — goes back to selecting.
                    delB->click();
                    CHECK(ws->tool() == int(RollView::Tool::Select) && !delB->isChecked());
                    addB->click();
                    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(roll, &esc);
                    CHECK(ws->tool() == int(RollView::Tool::Select) && !addB->isChecked());
                    // Selecting: a click selects as before (nothing added, cut or deleted).
                    click(roll->noteRect(2).center());
                    CHECK(roll->selection() == QSet<int>{2} && doc->state().text == start);
                    CHECK(SheetStore::instance().find(vid)->text == "t y u [tu] {yu} t" || !Preferences::instance().autoSave());
                }
                vp->workspace()->selectNotes({1}, 1);
            }
            vp->workspace()->editSelection([](NoteOverride& o) { o.gapMode = NoteOverride::Gap::Fixed; o.gapMs = 900; }, "test");
            wait(30);
            CHECK_EQ(ap.plan().notes[1].gapMs, 900);                     // playback timing follows
            CHECK(!vp->workspace()->assignedDelays().isEmpty() && SheetStateStore::instance().get(vid).manualDelays.isEmpty());
            CHECK(vp->workspace()->undo() && ap.plan().notes[1].gapMs == 300);
            CHECK(vp->workspace()->redo() && ap.plan().notes[1].gapMs == 900);
            vp->workspace()->copySettings();
            vp->workspace()->selectNotes({2, 3}, 2);
            vp->workspace()->pasteSettings();
            wait(30);
            CHECK(ap.plan().notes[2].gapMs == 900 && ap.plan().notes[3].gapMs == 900);
            vp->workspace()->resetSelection();
            CHECK(ap.plan().notes[2].gapMs == 300 && ap.plan().notes[1].gapMs == 900);
            CHECK(SheetStore::instance().find(vid)->text == "t y u [tu] {yu} t");   // the notation is never touched
            // Manual mode has settings of its own.
            ap.setMode(Autoplayer::Mode::Manual);
            wait(30);
            CHECK(vp->workspace()->assignedDelays().isEmpty());
            vp->workspace()->selectNotes({0}, 0);
            vp->workspace()->editSelection([](NoteOverride& o) { o.pressMs = 40; }, "press");
            CHECK(ap.plan().notes[0].manual.pressMs == 40 && ap.plan().notes[1].gapMs == 900);
            vp->workspace()->selectNotes({4}, 4);
            CHECK(!vp->workspace()->addBookmark("Run").isEmpty());
            CHECK(SheetStateStore::instance().get(vid).bookmarks.value(0).noteId == "{yu}#1");
            QLineEdit* search = nullptr;
            for (QLineEdit* l : vp->workspace()->findChildren<QLineEdit*>()) if (l->placeholderText().startsWith("Find notes")) search = l;
            CHECK(search);
            if (search) {
                search->setText("t");
                CHECK_EQ(roll->selection().size(), 3);                   // t, [tu] and the last t
                search->clear();
            }
            vp->workspace()->showTab(2);
            CHECK(vp->workspace()->diagnostics().join('\n').contains("6 notes"));
            vp->workspace()->showTab(0);

            // --- Note editing: length, moving on the time line, labels, groups, delete, insert, undo
            ap.setMode(Autoplayer::Mode::Automatic);
            wait(30);
            CHECK(roll->timelineEditing());
            vp->workspace()->selectNotes({2}, 2);
            wait(20);
            auto* hold = vp->workspace()->findChild<QSpinBox*>("holdMs");
            CHECK(hold);
            if (hold) hold->setValue(450);
            wait(20);
            CHECK(ap.plan().notes[2].automatic.holdMs == 450 && ap.plan().notes[2].customHold && ap.plan().notes[2].durationMs == 450);
            const int steps = vp->workspace()->undoSteps();
            vp->workspace()->selectNotes({2, 3}, 2);
            const qint64 s2 = ap.plan().notes[2].startMs, s4 = ap.plan().notes[4].startMs;
            CHECK(vp->workspace()->moveSelection(100));
            CHECK(ap.plan().notes[2].startMs == s2 + 100 && ap.plan().notes[3].startMs == ap.plan().notes[2].startMs + ap.plan().notes[3].gapMs
                  && ap.plan().notes[4].startMs == s4);                   // the notes after stay where they were
            CHECK(vp->workspace()->undoSteps() == steps + 1);
            CHECK(vp->workspace()->undo() && ap.plan().notes[2].startMs == s2);
            CHECK(vp->workspace()->redo() && ap.plan().notes[2].startMs == s2 + 100);
            vp->workspace()->moveSelection(-100000);
            CHECK(ap.plan().notes[2].startMs >= ap.plan().notes[1].startMs);   // never before the note ahead
            vp->workspace()->undo();
            vp->workspace()->selectNotes({0}, 0);
            CHECK(!vp->workspace()->moveSelection(50));                                // the first note starts the sheet
            // Dragging a selected note on the time line moves it.
            roll->fit();
            vp->workspace()->selectNotes({5}, 5);
            wait(30);
            {
                const qint64 before = ap.plan().notes[5].startMs;
                const QRectF nr = roll->noteRect(5);
                const QPointF from(nr.left() + 3, nr.center().y());
                const double dx = 120 * roll->zoom() / 1000.0;
                const QPointF to = from + QPointF(dx, 0);
                QMouseEvent p1(QEvent::MouseButtonPress, from, roll->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent m1(QEvent::MouseMove, to, roll->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent r1(QEvent::MouseButtonRelease, to, roll->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(roll, &p1);
                QApplication::sendEvent(roll, &m1);
                QApplication::sendEvent(roll, &r1);
                wait(30);
                CHECK(std::abs(ap.plan().notes[5].startMs - (before + 120)) <= 6);
                if (std::abs(ap.plan().notes[5].startMs - (before + 120)) > 6)
                    std::printf("    dragged to %lld, expected %lld\n", ap.plan().notes[5].startMs, before + 120);
                // …and dragging its end changes its length.
                const QRectF nr2 = roll->noteRect(5);
                const QPointF e0(nr2.right() - 2, nr2.center().y()), e1 = e0 + QPointF(dx, 0);
                const int lenBefore = ap.plan().notes[5].customHold ? ap.plan().notes[5].durationMs : -1;
                QMouseEvent p2(QEvent::MouseButtonPress, e0, roll->mapToGlobal(e0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent m2(QEvent::MouseMove, e1, roll->mapToGlobal(e1), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent r2(QEvent::MouseButtonRelease, e1, roll->mapToGlobal(e1), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(roll, &p2);
                QApplication::sendEvent(roll, &m2);
                QApplication::sendEvent(roll, &r2);
                wait(30);
                CHECK(ap.plan().notes[5].customHold && ap.plan().notes[5].durationMs != lenBefore);
            }
            // Labels: on a note or across several, shown above the notes; undoable.
            vp->workspace()->selectNotes({0, 1, 2}, 0);
            CHECK(vp->workspace()->setLabel("Intro"));
            {
                const SheetState sl = SheetStateStore::instance().get(vid);
                CHECK(sl.labels.size() == 1 && sl.labels[0].text == "Intro" && sl.labels[0].index == 0 && sl.labels[0].endIndex == 2);
            }
            CHECK(vp->workspace()->undo() && SheetStateStore::instance().get(vid).labels.isEmpty());
            CHECK(vp->workspace()->redo() && SheetStateStore::instance().get(vid).labels.size() == 1);
            // Groups: group, rename, ungroup — notes inherit what they leave unset.
            vp->workspace()->selectNotes({1, 2}, 1);
            CHECK(vp->workspace()->groupSelection("Soft"));
            {
                DelayProfile gp = *DelayStore::instance().find(vp->workspace()->assignedDelays());
                CHECK(gp.groups.contains("Soft") && gp.notes.value("y#1").group == "Soft" && gp.notes.value("u#1").group == "Soft");
                gp.groups["Soft"].settings.holdMs = 333;
                DelayStore::instance().save(gp);
                CHECK(ap.plan().notes[1].automatic.holdMs == 333 && ap.plan().notes[2].automatic.holdMs == 450);   // the note's own wins
            }
            CHECK(vp->workspace()->renameGroup("Soft", "Gentle"));
            CHECK(DelayStore::instance().find(vp->workspace()->assignedDelays())->notes.value("y#1").group == "Gentle");
            CHECK(vp->workspace()->ungroup("Gentle"));
            CHECK(DelayStore::instance().find(vp->workspace()->assignedDelays())->groups.isEmpty() && !ap.plan().notes[1].customHold && ap.plan().notes[1].automatic.holdMs != 333);
            // Delete: the notation changes, settings and bookmarks follow their notes; undo restores all.
            vp->workspace()->selectNotes({1}, 1);
            CHECK(vp->workspace()->deleteSelection());
            CHECK_EQ(SheetStore::instance().find(vid)->text, QString("t u [tu] {yu} t"));
            CHECK(ap.total() == 5 && roll->selection() == QSet<int>{1});
            CHECK(SheetStateStore::instance().get(vid).bookmarks.value(0).index == 3);
            CHECK(ap.plan().notes[1].automatic.holdMs == 450);            // u's own length moved with it
            CHECK(vp->workspace()->undo());
            CHECK(SheetStore::instance().find(vid)->text == "t y u [tu] {yu} t" && ap.total() == 6);
            CHECK(SheetStateStore::instance().get(vid).bookmarks.value(0).index == 4 && ap.plan().notes[2].automatic.holdMs == 450);
            CHECK(vp->workspace()->redo() && ap.total() == 5);
            CHECK(vp->workspace()->undo() && ap.total() == 6);
            // Insert after the selection.
            vp->workspace()->selectNotes({0}, 0);
            CHECK(vp->workspace()->insertNotes("[op]"));
            CHECK(SheetStore::instance().find(vid)->text == "t [op] y u [tu] {yu} t" && roll->selection() == QSet<int>{1});
            CHECK(!vp->workspace()->insertNotes("[o"));                                // invalid notation is refused
            CHECK(vp->workspace()->undo() && SheetStore::instance().find(vid)->text == "t y u [tu] {yu} t");
            auto* delBtn = vp->workspace()->findChild<Button*>("deleteNotes");
            CHECK(delBtn && delBtn->isEnabled());
            // Pitch: notes move up and down (Manual too); moving in time is Automatic's.
            vp->workspace()->selectNotes({0}, 0);
            CHECK(vp->workspace()->transposeSelection(1));
            CHECK(SheetStore::instance().find(vid)->text.startsWith(Notation::keyAt(Notation::pitchOf('t') + 1)));
            CHECK(vp->workspace()->undo() && SheetStore::instance().find(vid)->text == "t y u [tu] {yu} t");
            vp->workspace()->selectNotes({1}, 1);
            CHECK(vp->workspace()->replaceNote("[yu]") && SheetStore::instance().find(vid)->text == "t [yu] u [tu] {yu} t");
            CHECK(vp->workspace()->undo());
            ap.setMode(Autoplayer::Mode::Manual);
            wait(30);
            vp->workspace()->selectNotes({2}, 2);
            CHECK(!vp->workspace()->moveSelection(100));
            CHECK(vp->workspace()->transposeSelection(-1) && vp->workspace()->undo());
            // Sections: a label with a kind.
            vp->workspace()->selectNotes({3, 4, 5}, 3);
            CHECK(vp->workspace()->setLabel("Chorus", "Chorus"));
            CHECK(SheetStateStore::instance().get(vid).labels.last().kind == "Chorus");
            vp->workspace()->setEditing(false);
            CHECK(!roll->timelineEditing() && !vp->workspace()->editing());
            // Saving while editing: Auto-save on saves each change (Revert takes them back);
            // off, a working copy holds them until Save, Save as or Discard.
            {
                NoteWorkspace* ws = vp->workspace();
                const QString before = SheetStore::instance().find(vid)->text;
                ws->setEditing(true);
                auto* bar = ws->findChild<QWidget*>("viewerSaveBar");
                CHECK(bar && bar->isVisible() && !ws->hasChangesSinceEditing() && !ws->hasUnsavedChanges());
                ws->selectNotes({0}, 0);
                CHECK(ws->transposeSelection(1));
                CHECK(SheetStore::instance().find(vid)->text != before && ws->hasChangesSinceEditing() && !ws->hasUnsavedChanges());
                CHECK(ws->revert() && SheetStore::instance().find(vid)->text == before);
                ws->setEditing(false);
                CHECK(!bar->isVisible());
                prefs.setAutoSave(false);
                ws->setEditing(true);
                CHECK(ws->document() != &SheetDocument::live());
                ws->selectNotes({0}, 0);
                CHECK(ws->transposeSelection(1));
                CHECK(ws->hasUnsavedChanges() && SheetStore::instance().find(vid)->text == before);   // nothing saved yet
                CHECK(ws->findChild<QAbstractButton*>("viewerSave") && ws->findChild<QAbstractButton*>("viewerSave")->isEnabled());
                CHECK(ws->save() && !ws->hasUnsavedChanges());
                const QString afterSave = SheetStore::instance().find(vid)->text;
                CHECK(afterSave != before && ap.text() == afterSave);                                  // playback follows the saved sheet
                CHECK(ws->transposeSelection(1) && ws->hasUnsavedChanges());
                CHECK(ws->revert() && !ws->hasUnsavedChanges() && SheetStore::instance().find(vid)->text == afterSave);   // Discard
                ws->selectNotes({0}, 0);
                CHECK(ws->transposeSelection(1));
                ws->askLeave = [] { return 2; };                   // keep editing
                ws->setEditing(false);
                CHECK(ws->editing() && ws->hasUnsavedChanges());
                CHECK(window.hasUnsavedEdits());
                ws->askLeave = [] { return 1; };                   // discard
                ws->setEditing(false);
                CHECK(!ws->editing() && ws->document() == &SheetDocument::live() && SheetStore::instance().find(vid)->text == afterSave);
                ws->setEditing(true);
                ws->selectNotes({0}, 0);
                CHECK(ws->transposeSelection(-1));
                SheetMeta meta;
                meta.name = "Viewer copy";
                const QString copyId = ws->saveAs(meta);
                CHECK(!copyId.isEmpty() && ap.sheetId() == copyId && SheetStore::instance().find(vid)->text == afterSave);
                CHECK(SheetStore::instance().find(copyId) && SheetStore::instance().find(copyId)->text != afterSave && !ws->hasUnsavedChanges());
                ws->askLeave = {};
                ws->setEditing(false);
                prefs.setAutoSave(true);
                CHECK(ap.loadSheet(vid, &err));
                SheetStore::instance().remove(copyId);
                // Copy sheet (Autoplayer): the notation goes to the clipboard.
                QApplication::clipboard()->clear();
                if (auto* copy = player->findChild<QAbstractButton*>("copySheet")) copy->click();
                CHECK_EQ(QApplication::clipboard()->text(), ap.text());
                // Overlapping notes: a long key hold runs into the next note on the same key.
                ap.setMode(Autoplayer::Mode::Automatic);
                const QSet<int> overlapBefore = roll->overlapping();
                // A note whose key comes back later, and a hold long enough to reach it.
                const auto& pl = ap.plan();
                int from = -1, to = -1;
                for (int i = 0; i < pl.notes.size() && from < 0; ++i)
                    for (int j = i + 1; j < pl.notes.size() && from < 0; ++j)
                        if (const QChar k = [&] { for (QChar c : pl.notes[i].display) if (Notation::isNote(c)) return c; return QChar(); }();
                            !k.isNull() && pl.notes[j].display.contains(k) && !overlapBefore.contains(j)) { from = i; to = j; }
                CHECK(from >= 0);
                if (from >= 0) {
                    const int hold = int(pl.notes[to].startMs - pl.notes[from].startMs) + 400;
                    ws->setEditing(true);
                    ws->selectNotes({from}, from);
                    ws->editSelection([hold](NoteOverride& o) { o.holdMs = hold; }, "length");
                    CHECK(roll->overlapping().contains(to));        // the key is still down when it plays again
                    ws->resetSelection();
                    CHECK(roll->overlapping() == overlapBefore);
                    ws->setEditing(false);
                }
                ap.setMode(Autoplayer::Mode::Manual);
            }
        }
        // Clicking notes in the Autoplayer still jumps, in Automatic mode too.
        ap.setMode(Autoplayer::Mode::Automatic);
        CHECK(ap.seek(3) && ap.position() == 3);
        ap.setMode(Autoplayer::Mode::Manual);
    }

    // --- Floating viewer: its own window, on top, independent of the main window
    {
        window.setFloatingViewer(true);
        wait(150);
        FloatingViewer* fv = window.floatingViewer();
        CHECK(fv && fv->isVisible() && fv->parentWidget() == nullptr);
        if (fv) {
            CHECK((fv->windowFlags() & Qt::WindowStaysOnTopHint) && (fv->windowFlags() & Qt::WindowDoesNotAcceptFocus));
            CHECK(onDisk("floating/open").toBool());
            window.showMinimized();
            wait(150);
            CHECK(fv->isVisible());                                      // stays when the main window is minimized
            window.hide();
            wait(80);
            CHECK(fv->isVisible());                                      // and when it's hidden in the tray
            window.showNormal();
            wait(80);
            ap.seek(2);
            wait(30);
            auto* status = fv->findChild<QLabel*>("floatingStatus");
            CHECK(status && status->text().contains("3/6"));             // the same position as everything else
            const QRect area = fv->screen()->availableGeometry();
            CHECK(fv->snapped(QRect(area.left() + 7, area.top() + 9, 300, 120)).topLeft() == area.topLeft());
            fv->setGeometry(QRect(area.left() + 200, area.top() + 150, 320, 140));
            wait(700);
            CHECK(onDisk("floating/geometry").toRect() == fv->geometry());
            fv->setLayoutMode(FloatingSettings::Expanded);
            wait(50);
            CHECK(fv->findChild<RollView*>() != nullptr);
            CHECK(fv->findChild<ActivityTimeline*>("miniTimeline") != nullptr);   // the mini timeline, on by default
            fv->setLayoutMode(FloatingSettings::Bar);
            wait(50);
            CHECK(fv->findChild<RollView*>() == nullptr);
            FloatingSettings s = FloatingSettings::load();
            s.onTop = false;
            s.opacity = 0.7;
            s.save();
            emit Bus::instance().floatingSettingsChanged();
            wait(60);
            fv = window.floatingViewer();
            CHECK(fv && !(fv->windowFlags() & Qt::WindowStaysOnTopHint) && std::abs(fv->windowOpacity() - 0.7) < 0.02);
            s.onTop = true;
            s.opacity = 1.0;
            s.layout = FloatingSettings::Mini;
            s.save();
            emit Bus::instance().floatingSettingsChanged();
        }
        window.setFloatingViewer(false);
        wait(80);
        CHECK(!window.floatingViewer() && !onDisk("floating/open").toBool());
    }

    // --- Visual Viewer floaters: as many as you like, each its own window; one playback for all
    {
        auto& fvs = FloatingViewers::instance();
        CHECK(fvs.count() == 0);
        // In the palette's Floaters section, once; each run opens another.
        int entries = 0;
        for (const Command& c : window.commands()) {
            if (c.id == "floater:visual-viewer") { ++entries; CHECK(c.category == "Floaters" && c.title.contains("Visual Viewer")); }
            CHECK(c.id != "action:floating");                             // no longer an action of its own
        }
        CHECK_EQ(entries, 1);
        CommandPalette* pal = window.palette();
        pal->open();
        CHECK(pal->runId("floater:visual-viewer"));
        pal->open();
        CHECK(pal->runId("floater:visual-viewer"));
        pal->open();
        CHECK(pal->runId("floater:visual-viewer"));
        wait(150);
        const QVector<FloatingViewer*> v = fvs.viewers();
        CHECK(v.size() == 3);
        if (v.size() == 3) {
            CHECK(v[0]->instanceId() == "main" && v[1]->instanceId() == "v2" && v[2]->instanceId() == "v3");
            CHECK(v[0]->title() == "Visual Viewer" && v[2]->title() == "Visual Viewer 3");
            CHECK(v[0]->isVisible() && v[1]->isVisible() && v[2]->isVisible());
            CHECK(v[0]->geometry() != v[1]->geometry() && v[1]->geometry() != v[2]->geometry());   // none hides another
            // Each moves, resizes and keeps its own place.
            const QRect area = v[1]->screen()->availableGeometry();
            v[1]->setGeometry(QRect(area.left() + 40, area.top() + 60, 330, 150));
            v[2]->setGeometry(QRect(area.left() + 420, area.top() + 260, 410, 320));
            wait(700);
            CHECK(onDisk("floating/viewers/v2/geometry").toRect() == v[1]->geometry());
            CHECK(onDisk("floating/viewers/v3/geometry").toRect() == v[2]->geometry());
            CHECK(v[0]->geometry() != v[1]->geometry());
            // One playback position for all of them.
            ap.seek(3);
            wait(30);
            bool synced = true;
            for (FloatingViewer* f : v) {
                auto* status = f->findChild<QLabel*>("floatingStatus");
                synced &= status && status->text().contains("4/");
            }
            CHECK(synced);
            // Its own layout and keyboard; the others keep theirs.
            v[2]->setLayoutMode(FloatingSettings::Expanded);
            v[2]->setKeyboard(true);
            wait(30);
            CHECK(v[2]->keyboardShown() && !v[1]->keyboardShown() && !v[0]->keyboardShown());
            auto* expandedRoll = v[2]->findChild<RollView*>();
            CHECK(expandedRoll && expandedRoll->keyboard() && !v[2]->findChild<PianoKeyboard*>());   // the piano beside its notes
            CHECK(!v[1]->findChild<RollView*>());
            CHECK(onDisk("floating/viewers/v3/keyboard").toBool() && !onDisk("floating/keyboard").toBool());
            // Hidden, shown and closed one at a time.
            fvs.hide(v[1]);
            CHECK(!v[1]->isVisible() && v[0]->isVisible() && v[2]->isVisible() && fvs.hiddenCount() == 1);
            bool listed = false;
            for (const Command& c : window.commands()) listed |= c.id == "floater-show:viewer-v2";
            CHECK(listed);
            pal->open();
            CHECK(pal->runId("floater-show:viewer-v2") && v[1]->isVisible());
            QPointer<FloatingViewer> third = v[2];
            third->close();
            wait(60);
            CHECK(!third && fvs.count() == 2 && v[0]->isVisible() && v[1]->isVisible());
            CHECK(onDisk("floating/viewers/open").toStringList() == QStringList{"v2"});
            // The floaters' Hide all / Show all include them.
            FloaterManager::instance().hideAll();
            CHECK(!v[0]->isVisible() && !v[1]->isVisible());
            FloaterManager::instance().showAll();
            CHECK(v[0]->isVisible() && v[1]->isVisible());
            // shhh closing keeps which were open; they come back where they were.
            const QRect where = v[1]->geometry();
            fvs.shutdown();
            CHECK(fvs.count() == 0 && onDisk("floating/open").toBool() && onDisk("floating/viewers/open").toStringList() == QStringList{"v2"});
            fvs.restore();
            wait(60);
            CHECK(fvs.count() == 2 && fvs.first() && fvs.first()->instanceId() == "main");
            CHECK(fvs.viewers().size() == 2 && fvs.viewers()[1]->geometry() == where);
        }
        fvs.closeAll();
        wait(60);
        CHECK(fvs.count() == 0 && !onDisk("floating/open").toBool() && onDisk("floating/viewers/open").toStringList().isEmpty());
        Paths::settings().remove("floating/viewers");
    }

    // --- Two pianos, each its own feature. The Visual Viewer's: off by default (the view unchanged),
    // along the left or right side of the notes, a key on each row; on the left the notes travel
    // into the keys while playing. The Piano floater: notes falling onto 61 keys, as many as you like.
    {
        auto& sk = SoundingKeys::instance();
        auto* vp = qobject_cast<ViewerPage*>(window.page("viewer"));
        CHECK(vp && !Paths::settings().value("viewer/keyboard", false).toBool());
        if (vp) {
            window.go("viewer", false);
            wait(60);
            auto* button = vp->findChild<QAbstractButton*>("viewerKeyboard");
            RollView* roll = vp->workspace()->roll();
            CHECK(button && roll && !button->isChecked() && !roll->keyboard() && roll->keyboardRect().isEmpty());
            CHECK(!vp->findChild<PianoKeyboard*>());                    // no falling notes in the Visual Viewer
            if (button && roll) {
                const QRectF before = roll->noteRect(0);
                button->click();
                wait(30);
                CHECK(roll->keyboard() && Paths::settings().value("viewer/keyboard").toBool());
                ViewerStyle st = ViewerStyle::current();
                CHECK(st.pianoSide == ViewerStyle::Left);
                const QRectF keysL = roll->keyboardRect();
                CHECK(keysL.width() == st.pianoWidth && keysL.left() >= 0 && keysL.right() < roll->noteRect(0).left() + 2.5);   // the note box starts 2 px early
                // The right side: the keys close the rows; the notes start where they always did.
                st.pianoSide = ViewerStyle::Right;
                st.pianoWidth = 80;
                st.save();
                wait(30);
                const QRectF keysR = roll->keyboardRect();
                CHECK(keysR.width() == 80 && keysR.right() <= roll->width() && keysR.left() > roll->width() / 2);
                CHECK(std::abs(roll->noteRect(0).left() - before.left()) < 1.0 || before.isEmpty());
                // Resizing: the keys keep the height of the rows.
                const QRectF tall = roll->keyboardRect();
                window.resize(window.width() + 160, window.height() + 120);
                wait(150);
                CHECK(roll->keyboardRect().height() >= tall.height() && std::abs(roll->keyboardRect().right() - (roll->width() - 4)) < 1.5);
                window.resize(window.width() - 160, window.height() - 120);
                // Left again: while playing (Manual, listening) with Follow, the notes travel into the keys.
                st.pianoSide = ViewerStyle::Left;
                st.pianoWidth = 56;
                st.save();
                wait(30);
                QString e0;
                CHECK(ap.start(&e0));
                wait(60);
                CHECK(roll->gliding());
                ap.stop();
                wait(30);
                CHECK(!roll->gliding());
                // Off: exactly the view it was.
                button->click();
                wait(30);
                CHECK(!roll->keyboard() && roll->keyboardRect().isEmpty() && !Paths::settings().value("viewer/keyboard").toBool());
                CHECK(before.isEmpty() || std::abs(roll->noteRect(0).left() - before.left()) < 1.0);
            }
        }
        // The Piano floater: in the palette's Floaters, each run another window, apart from the Visual Viewer floaters.
        {
            int entries = 0;
            for (const Command& c : window.commands())
                if (c.id == "floater:piano") { ++entries; CHECK(c.category == "Floaters" && c.title == "Open floater: Piano"); }
            CHECK_EQ(entries, 1);
            auto& fm = FloaterManager::instance();
            const int viewersBefore = FloatingViewers::instance().count();
            CommandPalette* pal = window.palette();
            pal->open();
            CHECK(pal->runId("floater:piano"));
            pal->open();
            CHECK(pal->runId("floater:piano"));
            wait(100);
            QVector<FloaterWindow*> pianos;
            for (FloaterWindow* f : fm.openFloaters()) if (f->kindId() == "piano") pianos << f;
            CHECK(pianos.size() == 2 && FloatingViewers::instance().count() == viewersBefore);
            if (pianos.size() == 2) {
                CHECK(pianos[0]->title() == "Piano" && pianos[1]->title() == "Piano 2");
                CHECK(pianos[0]->isVisible() && pianos[1]->isVisible() && pianos[0]->geometry() != pianos[1]->geometry());
                auto* fall = pianos[1]->findChild<PianoKeyboard*>("floaterPiano");
                CHECK(fall && pianos[0]->findChild<PianoKeyboard*>("floaterPiano") != fall);
                if (fall) {
                    // It fills its window, keys at most 45% of it; resizing keeps every note on its key.
                    pianos[1]->resize(700, 420);
                    wait(60);
                    // (the names of the sounding notes run along the very bottom, under the keys)
                    CHECK(fall->keysRect().height() <= fall->height() * 0.45 + 1 && fall->keysRect().bottom() == fall->height() - fall->stripRect().height());
                    CHECK(std::abs(fall->layout().x(fall->layout().hi) + fall->layout().whiteW - fall->width()) < 0.01);
                }
                // A dialog a floater opens: owned by it (shhh's main window isn't brought forward),
                // centered on its screen — not over a small floater by the edge — and above it.
                {
                    FloaterWindow* small = pianos[1];
                    CHECK(small->property("shhhFloater").toBool());
                    small->resize(220, 120);
                    if (QScreen* sc = small->screen()) small->move(sc->availableGeometry().topLeft() + QPoint(4, 4));
                    wait(30);
                    QPointer<QMessageBox> box = new QMessageBox(QMessageBox::Question, "Test", "A question from a floater",
                                                                QMessageBox::Ok | QMessageBox::Cancel, small);
                    box->setAttribute(Qt::WA_DeleteOnClose);
                    box->show();
                    wait(60);
                    CHECK(box && FloaterPopups::floaterOf(box) == small && box->parentWidget() == small);
                    if (box && small->screen()) {
                        const QPoint mid = small->screen()->availableGeometry().center();
                        CHECK((box->frameGeometry().center() - mid).manhattanLength() <= 3);
                        if ((box->frameGeometry().center() - mid).manhattanLength() > 3)
                            std::printf("  FAILINFO dialog at %d,%d %dx%d, screen middle %d,%d, frame %d,%d\n", box->x(), box->y(), box->width(),
                                        box->height(), mid.x(), mid.y(), box->frameGeometry().x(), box->frameGeometry().y());
                        CHECK(!small->geometry().contains(box->geometry()));               // not inside the floater
                        if (small->windowFlags().testFlag(Qt::WindowStaysOnTopHint))
                            CHECK(box->windowHandle() && box->windowHandle()->flags().testFlag(Qt::WindowStaysOnTopHint));
                    }
                    if (box) box->close();
                    wait(30);
                    // Dialogs of shhh's own window are left as they were.
                    QMessageBox plain(QMessageBox::Information, "Test", "Not from a floater", QMessageBox::Ok, &window);
                    CHECK(!FloaterPopups::floaterOf(&plain));
                }
                QPointer<FloaterWindow> second = pianos[1];
                second->close();
                wait(60);
                CHECK(!second && pianos[0]->isVisible());
                pianos[0]->close();
                wait(60);
            }
        }
        // Keys light as they really go down, for exactly as long as they're held (While the key is
        // down — the Piano Visualizer's other way, beside lit for the note's length, tested with
        // it): every key of a chord together, a run's one after another, a key held with the trigger
        // until let go.
        const ViewerStyle styleBefore = ViewerStyle::current();
        {
            ViewerStyle v = styleBefore;
            v.keyHold = ViewerStyle::KeyDown;
            v.save();
        }
        QString e1;
        auto& st2 = SheetStore::instance();
        const QString before = ap.sheetId();
        const QString kid = st2.create("Keyboard test", "a [sd] {gh}", &e1);
        CHECK(ap.loadSheet(kid, &e1));
        auto& keysOut = KeySender::instance();
        const bool wasSim = keysOut.simulate;
        keysOut.simulate = true;
        sk.clear();
        CHECK(sk.active().isEmpty());
        keysOut.press("sd", 150);                                         // [sd] goes down…
        emit ap.noteStarted(1);                                           // …and is announced
        wait(20);
        CHECK(sk.isActive(Notation::pitchOf('s')) && sk.isActive(Notation::pitchOf('d')) && !sk.isActive(Notation::pitchOf('a')));
        CHECK(sk.active().value(Notation::pitchOf('s')) == int(SyntaxRole::ChordNote) && sk.heldBy(Notation::pitchOf('s'), 1));
        wait(35);   // a key goes down in about 45 ms
        CHECK(sk.level(Notation::pitchOf('s')) > 0.95 && sk.level(Notation::pitchOf('d')) > 0.95);   // both keys down together
        wait(200);
        CHECK(sk.active().isEmpty());                                     // up when the keys come up
        {   // …and eased back up
            QElapsedTimer up;
            up.start();
            // Eased to 0, and the animation stopped (a frame after it gets there).
            while ((sk.level(Notation::pitchOf('s')) > 0 || sk.animating()) && up.elapsed() < 600) wait(10);
            CHECK(sk.level(Notation::pitchOf('s')) == 0 && !sk.animating());
            if (!(sk.level(Notation::pitchOf('s')) == 0 && !sk.animating()))
                std::printf("  FAILINFO key level %.3f animating %d after %lld ms, active %d\n", sk.level(Notation::pitchOf('s')), int(sk.animating()),
                            qint64(up.elapsed()), int(sk.active().size()));
        }
        // A key held (as the trigger holds a note): lit as long as it's down, far past any length.
        {
            quint64 gen = 0;
            keysOut.press("g", -1, &gen);
            emit ap.noteStarted(2);
            wait(700);
            CHECK(sk.isActive(Notation::pitchOf('g')) && sk.heldBy(Notation::pitchOf('g'), 2));
            // Struck again while held (a repeated note): still lit, now from the new press.
            keysOut.press("g", 60);
            wait(20);
            CHECK(sk.isActive(Notation::pitchOf('g')));
            keysOut.releaseHeld(gen);                                     // the old press is long gone: nothing changes
            wait(20);
            CHECK(sk.isActive(Notation::pitchOf('g')));
            wait(120);
            CHECK(!sk.isActive(Notation::pitchOf('g')));                  // the new one let go after its own hold
            // Its history: two presses of g, each with its own down and up.
            int gs = 0;
            for (const SoundingKeys::Press& pr : sk.history()) gs += pr.pitch == Notation::pitchOf('g') && pr.up >= pr.down;
            CHECK_EQ(gs, 2);
        }
        // A quick tap is still seen (lit at least 90 ms); several held keys at once each end on their own.
        keysOut.press("h", 1);
        wait(30);
        CHECK(sk.isActive(Notation::pitchOf('h')));
        wait(120);
        CHECK(!sk.isActive(Notation::pitchOf('h')));
        {
            quint64 g1 = 0, g2 = 0;
            keysOut.press("a", -1, &g1);
            keysOut.press("s", -1, &g2);
            wait(30);
            CHECK(sk.isActive(Notation::pitchOf('a')) && sk.isActive(Notation::pitchOf('s')));
            keysOut.releaseHeld(g1);
            wait(120);
            CHECK(!sk.isActive(Notation::pitchOf('a')) && sk.isActive(Notation::pitchOf('s')));
            // Stopping lets every key go: nothing stays lit.
            emit ap.stateChanged(Autoplayer::State::Stopped);
            wait(120);
            CHECK(sk.active().isEmpty());
            keysOut.releaseHeld(g2);
        }
        // Ascending (the Piano floater's other way): each key played rises from its key, as tall
        // as it was held, drifting up once it's let go — drawn from those same presses.
        {
            ViewerStyle v = ViewerStyle::current();
            CHECK(v.pianoMotion == ViewerStyle::Falling);                 // falling is the default
            v.pianoMotion = ViewerStyle::Ascending;
            v.save();
            CHECK_EQ(onDisk("viewer/pianoMotion").toInt(), 1);
            PianoKeyboard piano(&window);   // inside the window (a window of its own would be a stray)
            piano.setFill(true);
            piano.resize(600, 300);
            piano.show();
            sk.clear();
            keysOut.press("t", 200);
            wait(120);
            const PianoLayout L = piano.layout();
            const int x = int(L.center(Notation::pitchOf('t'))), quiet = int(L.center(0));
            const int y = int(piano.keysRect().top()) - 3;
            QImage img = piano.grab().toImage();
            CHECK(img.pixelColor(x, y) != img.pixelColor(quiet, y));      // a bar on t, at its key, while it's held
            wait(500);                                                    // let go at 200 ms, risen since
            img = piano.grab().toImage();
            CHECK(img.pixelColor(x, y) == img.pixelColor(quiet, y));      // no longer at the key…
            // pressed ~620 ms ago, up ~420 ms ago: the bar spans those times above the keys
            const int risen = int(piano.keysRect().top() - 520 * piano.keysRect().top() / 2600.0);
            CHECK(img.pixelColor(x, risen) != img.pixelColor(quiet, risen));   // …but higher up
            v.pianoMotion = ViewerStyle::Falling;
            v.save();
        }
        keysOut.simulate = wasSim;
        keysOut.sent.clear();
        keysOut.sentTo.clear();
        ap.stop();
        sk.clear();
        CHECK(sk.active().isEmpty());
        {
            ViewerStyle v = ViewerStyle::current();
            v.keyHold = styleBefore.keyHold;
            v.save();
        }
        // One mapping for keys and falling notes: every note in its key's column, at every width.
        {
            const PianoLayout L = PianoLayout::make(0, Notation::keyCount() - 1, 0, 700);
            bool centered = true, ordered = true;
            for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
                if (Notation::isSharp(pitch)) {   // centered on the line between its white neighbors
                    const double line = L.x(pitch - 1) + L.whiteW;
                    centered &= std::abs(L.center(pitch) - line) < 0.01 && std::abs(L.x(pitch + 1) - line) < 0.01;
                } else if (pitch > L.lo) ordered &= L.x(pitch) > L.x(pitch - 1);
            }
            CHECK(centered && ordered && L.lo == 0 && L.hi == Notation::keyCount() - 1);
            CHECK(std::abs(L.x(L.hi) + L.whiteW - 700) < 0.01);           // the keys fill the width exactly
            CHECK(PianoLayout::make(1, 3, 0, 100).lo == 0 && PianoLayout::make(1, 3, 0, 100).hi == 4);   // whole keys at both ends
            PianoKeyboard fall;
            fall.resize(860, fall.height());
            for (int width : {860, 1240, 520}) {
                fall.resize(width, fall.height());
                const PianoLayout layout = fall.layout();
                bool aligned = true;
                for (int i = 0; i < ap.total(); ++i) {
                    const auto& ev = ap.sheet().events[i];
                    for (int st = 0; st < ev.steps.size(); ++st)
                        for (int k = 0; k < ev.steps[st].keys.size(); ++k) {
                            const QRectF r = fall.noteRect(i, st, k);
                            if (r.isEmpty()) continue;
                            aligned &= std::abs(r.center().x() - layout.center(Notation::pitchOf(ev.steps[st].keys[k]))) < 0.51;
                        }
                }
                CHECK(aligned);
                // Stopped: the next note sits on its key — its block ends right at the line where notes land.
                const QRectF next = fall.noteRect(ap.position(), 0, 0);
                CHECK(!next.isEmpty() && std::abs(next.bottom() - fall.keysRect().top()) < 0.51);
            }
        }
        if (!before.isEmpty()) ap.loadSheet(before, &e1);
        st2.remove(kid);
    }

    // --- Editing notes in the Sheets page: Text (a menu for each note) and Visual
    {
        QString err;
        const QString eid = SheetStore::instance().create("Editor test", "a s d f", &err);
        window.go("sheets", false);
        sheets->openSheet(eid);
        wait(30);
        SheetEditor* text = sheets->textEditor();
        CHECK(sheets->noteActions(0).isEmpty());                   // only while editing
        CHECK(sheets->beginEdit());
        auto* editView = sheets->findChild<SegmentedControl*>("editView");
        CHECK(editView && editView->isVisible() && !sheets->visualMode() && sheets->editMode() == SheetsPage::EditMode::Text);
        // Text is a plain editor: a click on a note is just a click in the text.
        {
            int seen = -1;
            auto c0 = QObject::connect(text, &SheetEditor::noteClicked, [&](int p) { seen = p; });
            QTextCursor c(text->document());
            c.setPosition(2);
            const QPoint at = text->cursorRect(c).center() + QPoint(3, 0);
            QMouseEvent p0(QEvent::MouseButtonPress, at, text->viewport()->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent r0(QEvent::MouseButtonRelease, at, text->viewport()->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(text->viewport(), &p0);
            QApplication::sendEvent(text->viewport(), &r0);
            QObject::disconnect(c0);
            CHECK_EQ(seen, -1);
            CHECK(!text->noteDragging());
        }
        sheets->setEditMode(SheetsPage::EditMode::InteractiveText);
        CHECK(text->isVisible() && text->noteDragging() && editView->index() == 2);
        // Interactive text: a plain click on a note reports it (here with the menu itself turned off).
        auto* clickMenu = sheets->findChild<Button*>("noteMenuOnClick");
        CHECK(clickMenu && !clickMenu->isChecked());               // Text works like any text editor by default
        if (clickMenu) clickMenu->setChecked(false);
        int clicked = -1;
        auto conn = QObject::connect(text, &SheetEditor::noteClicked, [&](int p) { clicked = p; });
        {
            QTextCursor c(text->document());
            c.setPosition(2);
            const QPoint at = text->cursorRect(c).center() + QPoint(3, 0);
            QMouseEvent p0(QEvent::MouseButtonPress, at, text->viewport()->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent r0(QEvent::MouseButtonRelease, at, text->viewport()->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(text->viewport(), &p0);
            QApplication::sendEvent(text->viewport(), &r0);
        }
        QObject::disconnect(conn);
        CHECK_EQ(clicked, 2);
        if (clickMenu) clickMenu->setChecked(true);
        // Typed notes stay, even when the working copy's timing is rebuilt or auto-save runs meanwhile.
        {
            QTextCursor c(text->document());
            c.movePosition(QTextCursor::End);
            c.insertText(" g h");
            Autoplayer::instance().newVariation();                 // rebuilds every plan, the copy's too
            sheets->flushAutoSave();
            wait(30);
            CHECK_EQ(text->toPlainText(), QString("a s d f g h"));
            CHECK(sheets->runNoteAction(10, "Delete"));            // a note action still works on what was typed
            CHECK_EQ(text->toPlainText(), QString("a s d f g"));
            c = QTextCursor(text->document());
            c.select(QTextCursor::Document);
            c.insertText("a s d f");
            sheets->flushAutoSave();
        }
        const QStringList actions = sheets->noteActions(2);       // the "s"
        CHECK(actions.contains("Change note…") && actions.contains("Move up a semitone") && actions.contains("Delete")
              && actions.contains("Length…") && actions.contains("Section: Chorus") && actions.contains("Edit in the Visual view"));
        const QString up = QString(Notation::keyAt(Notation::pitchOf('s') + 12));
        CHECK(sheets->runNoteAction(2, "Up an octave"));
        CHECK_EQ(text->toPlainText(), QStringLiteral("a %1 d f").arg(up));
        sheets->askValue = [](const QString&, const QString&, const QString&) -> std::optional<QString> { return QStringLiteral("[gh]"); };
        CHECK(sheets->runNoteAction(0, "Change note…"));
        CHECK_EQ(text->toPlainText(), QStringLiteral("[gh] %1 d f").arg(up));
        sheets->askValue = [](const QString&, const QString&, const QString&) -> std::optional<QString> { return QStringLiteral("450"); };
        CHECK(sheets->runNoteAction(7, "Length…"));               // the "d": a setting, not text
        CHECK(sheets->document()->dirty() && sheets->isDirty());
        // The Visual view edits the same copy.
        sheets->setVisualMode(true);
        CHECK(sheets->visualMode() && sheets->visualEditor()->isVisible() && sheets->visualEditor()->editing() && !text->isVisible());
        CHECK(sheets->document()->plan().notes[2].manual.holdMs == 450 || sheets->document()->plan().notes[2].automatic.holdMs == 450);
        sheets->visualEditor()->selectNotes({3}, 3);
        CHECK(sheets->visualEditor()->deleteSelection());          // the "f"
        CHECK_EQ(text->toPlainText(), QStringLiteral("[gh] %1 d").arg(up));
        CHECK(SheetStore::instance().find(eid)->text == "a s d f" || Preferences::instance().autoSave());
        sheets->setVisualMode(false);
        CHECK(text->isVisible());
        // Save: the text and the note settings together.
        CHECK(sheets->saveEdit() && !sheets->editing());
        CHECK_EQ(SheetStore::instance().find(eid)->text, QStringLiteral("[gh] %1 d").arg(up));
        auto storedHold = [&](const QString& id) {
            const SheetState st = SheetStateStore::instance().get(id);
            const DelayProfile* p = DelayStore::instance().find(Autoplayer::instance().automatic() ? st.autoDelays : st.manualDelays);
            return p ? p->notes.value("d#1").holdMs : -1;
        };
        CHECK_EQ(storedHold(eid), 450);
        // Save as: a new sheet; with Auto-save off the original isn't touched.
        prefs.setAutoSave(false);
        CHECK(sheets->beginEdit());
        CHECK(sheets->runNoteAction(7, "Delete"));
        SheetMeta meta;
        meta.name = "Editor test copy";
        meta.author = "Tester";
        const QString copy = sheets->saveAsNew(meta);
        CHECK(!copy.isEmpty() && SheetStore::instance().find(copy) && SheetStore::instance().find(copy)->text == QStringLiteral("[gh] %1").arg(up));
        CHECK(SheetStore::instance().find(copy) && SheetStore::instance().find(copy)->author == "Tester");
        CHECK_EQ(SheetStore::instance().find(eid)->text, QStringLiteral("[gh] %1 d").arg(up));
        CHECK(sheets->currentId() == copy && !sheets->editing());
        prefs.setAutoSave(true);
        // Cancel also puts back note settings auto-save had already stored.
        sheets->openSheet(eid);
        CHECK(sheets->beginEdit());
        sheets->askValue = [](const QString&, const QString&, const QString&) -> std::optional<QString> { return QStringLiteral("900"); };
        CHECK(sheets->runNoteAction(7, "Length…"));
        sheets->flushAutoSave();
        CHECK_EQ(storedHold(eid), 900);
        sheets->confirmCancel = [] { return true; };
        sheets->cancelEdit();
        CHECK_EQ(storedHold(eid), 450);
        CHECK(!sheets->editing());
        // "Edit this note" from the Autoplayer opens it here, in the Visual view.
        CHECK(ap.loadSheet(eid, &err));
        emit Bus::instance().editNote(1);
        wait(30);
        CHECK(window.current() == "sheets" && sheets->editing() && sheets->visualMode() && sheets->visualEditor()->roll()->selection() == QSet<int>{1});
        sheets->cancelEdit();
        const SheetState copyState = SheetStateStore::instance().get(copy);
        SheetStore::instance().remove(copy);
        DelayStore::instance().remove(copyState.manualDelays);
        DelayStore::instance().remove(copyState.autoDelays);
        SheetStore::instance().remove(eid);
        window.go("autoplayer", false);
    }

    // --- Chords, runs and moving notes in the Interactive view (and from the text's note menu)
    {
        auto* sheets = window.findChild<SheetsPage*>();
        QString err;
        const QString gid = SheetStore::instance().create("Grouping test", "q w e r t", &err);
        window.go("sheets", false);
        sheets->openSheet(gid);
        wait(30);
        CHECK(sheets->beginEdit());
        SheetEditor* text = sheets->textEditor();
        auto* view = sheets->findChild<SegmentedControl*>("editView");
        CHECK(view && view->index() == 2);                                     // editing opens in the text view used last
        sheets->setVisualMode(true);
        NoteWorkspace* ws = sheets->visualEditor();
        CHECK(sheets->visualMode() && ws->editing());
        ws->selectNotes({1, 2}, 1);
        CHECK(ws->combineSelection(false));
        CHECK_EQ(text->toPlainText(), QString("q [we] r t"));                 // the text follows at once
        CHECK(ws->undo());
        CHECK_EQ(text->toPlainText(), QString("q w e r t"));
        ws->selectNotes({2, 3}, 2);
        CHECK(ws->combineSelection(true));
        CHECK_EQ(text->toPlainText(), QString("q w {er} t"));
        ws->selectNotes({2}, 2);
        CHECK(ws->convertNote(false));
        CHECK_EQ(text->toPlainText(), QString("q w [er] t"));
        CHECK(ws->splitNote());
        CHECK_EQ(text->toPlainText(), QString("q w e r t"));
        ws->selectNotes({0, 2}, 0);
        CHECK(!ws->combineSelection(false));                                   // not next to each other
        CHECK_EQ(text->toPlainText(), QString("q w e r t"));
        // Moving: one note, a block, and a section by its label.
        ws->selectNotes({0}, 0);
        CHECK(ws->shiftSelection(1));
        CHECK_EQ(text->toPlainText(), QString("w q e r t"));
        CHECK(ws->roll()->selection() == QSet<int>{1});                       // the note moved is still selected
        ws->selectNotes({3, 4}, 3);
        CHECK(ws->moveNotesBefore(0));
        CHECK_EQ(text->toPlainText(), QString("r t w q e"));
        CHECK(ws->undo() && ws->undo());
        CHECK_EQ(text->toPlainText(), QString("q w e r t"));
        ws->selectNotes({1, 2}, 1);
        CHECK(ws->setLabel("Chorus", "Chorus"));
        emit ws->roll()->reorderRequested(5);                                  // the section dragged to the end
        wait(10);
        CHECK_EQ(text->toPlainText(), QString("q r t w e"));
        bool labelFollowed = false;
        for (const NoteLabel& l : sheets->document()->state().state.labels) labelFollowed |= l.text == "Chorus" && l.index == 3 && l.endIndex == 4;
        CHECK(labelFollowed);                                                  // its notes keep their label
        ws->selectNotes({0}, 0);
        CHECK(ws->duplicateSelection());
        CHECK_EQ(text->toPlainText(), QString("q q r t w e"));
        CHECK(ws->selectLine(2) && ws->roll()->selection().size() == 6);
        // Closer together (Automatic timing): the gaps between the selected notes, halved.
        {
            const auto& pl = sheets->document()->plan();
            const int g2 = pl.notes[2].gapMs, g3 = pl.notes[3].gapMs, g1 = pl.notes[1].gapMs;
            ws->selectNotes({1, 2, 3}, 1);
            CHECK(ws->closerTogether(50));
            const auto& after = sheets->document()->plan();
            CHECK(std::abs(after.notes[2].gapMs - g2 / 2) <= 1 && std::abs(after.notes[3].gapMs - g3 / 2) <= 1 && after.notes[1].gapMs == g1);
            CHECK(ws->undo());
            CHECK_EQ(sheets->document()->plan().notes[2].gapMs, g2);
            // Speed: one value, or a curve across the selection; 100% clears it.
            const bool autoMode = Autoplayer::instance().automatic();
            auto speedOf = [&](int i) {
                const DocState& st = sheets->document()->state();
                return (autoMode ? st.automatic : st.manual).notes.value(sheets->document()->plan().notes[i].id).speedPercent;
            };
            CHECK(ws->setSelectionSpeed(150));
            CHECK(speedOf(1) == 150 && speedOf(3) == 150);
            CHECK(ws->speedCurve(100, 200, 0));
            CHECK(speedOf(1) == -1 && speedOf(2) == 150 && speedOf(3) == 200);   // 100% is no setting at all
            CHECK(ws->setSelectionSpeed(100));
            CHECK(speedOf(2) == -1 && speedOf(3) == -1);
            CHECK(NoteWorkspace::curveShapes().size() == 4);
        }
        // The text's note menu offers the same, on the notes the text selection covers.
        sheets->setVisualMode(false);
        QTextCursor c(text->document());
        c.setPosition(4);
        c.setPosition(7, QTextCursor::KeepAnchor);                            // "r t"
        text->setTextCursor(c);
        const QStringList actions = sheets->noteActions(4);
        CHECK(actions.contains("Make a chord  [ ]") && actions.contains("Make a run  { }") && actions.contains("Move earlier"));
        CHECK(sheets->runNoteAction(4, "Make a chord  [ ]"));
        CHECK_EQ(text->toPlainText(), QString("q q [rt] w e"));
        c = QTextCursor(text->document());
        c.setPosition(5);
        text->setTextCursor(c);
        CHECK(sheets->noteActions(5).contains("Split the chord into notes"));
        CHECK(sheets->runNoteAction(5, "Turn into a run  { }"));
        CHECK_EQ(text->toPlainText(), QString("q q {rt} w e"));
        // Interactive text: a note — here the whole {run} — dragged to another place in the text.
        CHECK(sheets->editMode() == SheetsPage::EditMode::InteractiveText);
        c = QTextCursor(text->document());
        c.setPosition(0);
        text->setTextCursor(c);
        CHECK(sheets->dropNotes(5, 0));                                        // dropped before the first note
        CHECK_EQ(text->toPlainText(), QString("{rt} q q w e"));
        CHECK(!sheets->dropNotes(1, 2));                                       // dropped onto itself: nothing changes
        CHECK(sheets->dropNotes(0, int(text->toPlainText().size())));         // to the end
        CHECK_EQ(text->toPlainText(), QString("q q w e {rt}"));
        // Switching views keeps the sheet exactly as it is.
        sheets->setEditMode(SheetsPage::EditMode::Visual);
        CHECK(sheets->visualMode() && !text->isVisible());
        sheets->setEditMode(SheetsPage::EditMode::Text);
        CHECK(text->isVisible() && !text->noteDragging() && text->toPlainText() == "q q w e {rt}");
        sheets->cancelEdit();
        SheetStore::instance().remove(gid);
    }

    // --- A new sheet: every tab works before it's saved, and what's typed there is kept
    {
        auto* sheets = window.findChild<SheetsPage*>();
        window.go("sheets", false);
        sheets->newSheet();
        wait(20);
        SheetEditor* text = sheets->textEditor();
        text->setPlainText("a s d");
        sheets->showTab(1);
        auto* author = [&] { QLineEdit* a = nullptr; for (auto* l : sheets->findChildren<QLineEdit*>()) if (l->placeholderText() == "Composer or arranger") a = l; return a; }();
        CHECK(author && author->isVisible() && author->text().isEmpty());     // Details opens: no "save first" any more
        if (author) { author->setText("New Composer"); emit author->textEdited("New Composer"); }
        auto* keep = sheets->findChild<QAbstractButton*>("keepVersion");
        CHECK(keep && !keep->isEnabled());                                     // versions come once it's saved
        sheets->showTab(2);
        sheets->showTab(0);
        CHECK_EQ(text->toPlainText(), QString("a s d"));                      // nothing lost going back and forth
        CHECK(author && author->text() == "New Composer");
        auto* name = [&] { QLineEdit* n = nullptr; for (auto* l : sheets->findChildren<QLineEdit*>()) if (l->placeholderText() == "Sheet name") n = l; return n; }();
        if (name) name->setText("Tabs test sheet");
        CHECK(sheets->saveEdit());
        const SheetEntry* saved = nullptr;
        for (const SheetEntry& e : SheetStore::instance().all()) if (e.name == "Tabs test sheet") saved = &e;
        CHECK(saved && saved->text == "a s d" && saved->author == "New Composer");
        if (saved) SheetStore::instance().remove(saved->id);
        window.go("autoplayer", false);
    }

    // --- MIDI import: preview, then a sheet whose timing comes from the file
    {
        const Notation::Sheet sheet = Notation::parse("t y [tu]");
        writeFile(tmp + "/song.mid", Midi::write(sheet, planFor("t y [tu]", HumanizerStore::builtinManual().first(),
                                                                HumanizerStore::builtinAuto().first()), "Song", 30));
        MidiImportDialog dlg(tmp + "/song.mid", &window);
        CHECK(dlg.loaded() && dlg.conversion().events == 3 && dlg.conversion().text == "t y [tu]");
        const QString id = dlg.importSheet("From MIDI");
        const SheetEntry* e = SheetStore::instance().find(id);
        CHECK(e && !e->timing.isEmpty() && e->imported.isValid());
        QString err;
        CHECK(ap.loadSheet(id, &err) && ap.hasSourceTiming() && ap.plan().sourceTiming);
        CHECK(std::abs(ap.plan().notes[1].gapMs - 300) <= 1);
        MidiImportDialog bad(tmp + "/Imported Tune.txt", &window);
        CHECK(!bad.loaded() && !bad.error().isEmpty());
        // From the Autoplayer: the file becomes a sheet in the library and is loaded right there.
        auto* player = window.findChild<AutoplayerPage*>();
        CHECK(player && player->findChild<Button*>("autoplayerImportMidi"));
        int asked = 0;
        player->runMidiImport = [&](MidiImportDialog& d) { ++asked; return d.importSheet("Autoplayer MIDI"); };
        const int before = int(SheetStore::instance().all().size());
        player->importMidi(tmp + "/song.mid");
        CHECK(asked == 1 && int(SheetStore::instance().all().size()) == before + 1);
        CHECK(ap.sheetName() == "Autoplayer MIDI" && ap.hasSourceTiming() && ap.total() == 3);
        player->runMidiImport = [&](MidiImportDialog&) { ++asked; return QString(); };   // cancelled: nothing changes
        player->importMidi(tmp + "/song.mid");
        CHECK(asked == 2 && int(SheetStore::instance().all().size()) == before + 1 && ap.sheetName() == "Autoplayer MIDI");
        player->importMidi(tmp + "/Imported Tune.txt");                                // not a MIDI file: an error, nothing asked
        CHECK(asked == 2 && ap.sheetName() == "Autoplayer MIDI");
        player->runMidiImport = nullptr;
        // Humanized or original timing, switched from the Autoplayer while it plays.
        auto* timing = player->findChild<SegmentedControl*>("autoplayerTiming");
        CHECK(timing && timing->index() == 0 && !prefs.originalTiming());
        CHECK(ap.start());
        if (timing) timing->setIndex(1);
        CHECK(prefs.originalTiming() && ap.plan().original && ap.active());   // live, without stopping
        prefs.setOriginalTiming(false);
        wait(20);
        CHECK(timing && timing->index() == 0 && !ap.plan().original);
        ap.stop();
    }

    // --- Floaters: several kinds, several of one kind, each on its own
    {
        auto& fm = FloaterManager::instance();
        CHECK(fm.kinds().size() >= 4 && fm.kind("next-note") && fm.kind("collections") && fm.kind("sheets") && fm.kind("pitch"));
        QString err;
        const QString fid = SheetStore::instance().create("Floater test", "[tu] y {io} p", &err);
        CHECK(ap.loadSheet(fid, &err));
        FloaterWindow* next = fm.open("next-note");
        FloaterWindow* next2 = fm.open("next-note");
        FloaterWindow* pitch = fm.open("pitch");
        FloaterWindow* sheetsFloat = fm.open("sheets");
        FloaterWindow* colls = fm.open("collections");
        wait(40);
        CHECK(next && next2 && pitch && sheetsFloat && colls && fm.openFloaters().size() == 5);
        CHECK(next->isVisible() && next2->isVisible() && next->title() == "Next note" && next2->title() == "Next note 2");
        CHECK(next->geometry().topLeft() != next2->geometry().topLeft());            // not on top of each other
        // The next note, chords included, follows playback.
        auto shown = [](FloaterWindow* w) {
            QString text;
            for (QWidget* c : w->findChildren<QWidget*>()) if (c->objectName() == "nextNoteView") c->update();
            const auto& a = Autoplayer::instance();
            return a.total() ? a.sheet().events[std::min(a.position(), a.total() - 1)].display() : text;
        };
        CHECK_EQ(shown(next), QString("[tu]"));
        ap.seek(2);
        CHECK_EQ(shown(next2), QString("{io}"));
        CHECK(!next->grab().isNull() && !next2->grab().isNull());
        ap.seek(0);
        // Transpose and octave, changed from the floater, reach everything.
        auto* tUp = [&] { IconButton* b = nullptr; for (auto* x : pitch->findChildren<IconButton*>()) if (x->toolTip() == "Transpose up") b = x; return b; }();
        CHECK(tUp);
        if (tUp) tUp->click();
        CHECK_EQ(prefs.transpose(), 1);
        auto* tValue = pitch->findChild<QLabel*>("floaterTransposeValue");
        CHECK(tValue && tValue->text() == "+1");
        prefs.setTranspose(0);
        CHECK(tValue && tValue->text() == "0");
        // My sheets: search, then a click loads the sheet.
        auto* search = sheetsFloat->findChild<QLineEdit*>("floaterSheetSearch");
        CHECK(search);
        if (search) search->setText("Floater test");
        wait(20);                                                       // the old rows are gone
        int rows = 0;
        for (QWidget* c : sheetsFloat->findChildren<QWidget*>()) rows += c->objectName().startsWith("floaterSheet-");
        CHECK_EQ(rows, 1);
        if (search) search->setText("zzz no such sheet");
        wait(20);
        rows = 0;
        for (QWidget* c : sheetsFloat->findChildren<QWidget*>()) rows += c->objectName().startsWith("floaterSheet-");
        CHECK_EQ(rows, 0);
        if (search) search->clear();
        // Collections: a collection opens to its sheets; searching finds sheets inside.
        const QString cid = CollectionStore::instance().create("Floater shelf", &err);
        CollectionStore::instance().addSheet(cid, fid);
        wait(10);
        auto* head = colls->findChild<QAbstractButton*>("floaterCollection-" + cid);
        CHECK(head && !colls->findChild<QWidget*>("floaterCollectionSheet-" + fid));
        if (head) head->click();
        wait(20);
        CHECK(colls->findChild<QWidget*>("floaterCollectionSheet-" + fid));
        // Closing one leaves the others; each keeps its own place.
        const QRect g2 = next2->geometry();
        next->close();
        wait(20);
        CHECK(fm.openFloaters().size() == 4 && next2->isVisible() && next2->geometry() == g2);
        // Hidden from screen capture: what each says matches what Windows reports.
        next2->setHideFromCapture(true);
        CHECK(next2->hideFromCapture());
        CHECK_EQ(next2->capturedHidden(), CaptureExclusion::isExcluded(next2));
        CHECK(next2->capturedHidden() || !next2->captureNote().isEmpty() || !CaptureExclusion::supported());
        next2->setHideFromCapture(false);
        CHECK(!CaptureExclusion::isExcluded(next2));
        // The piano sheet viewer hides and shows with them.
        window.setFloatingViewer(true);
        wait(20);
        auto* piano = window.findChild<FloatingViewer*>() ? window.findChild<FloatingViewer*>() : nullptr;
        for (QWidget* w : QApplication::topLevelWidgets()) if (auto* f = qobject_cast<FloatingViewer*>(w)) piano = f;
        CHECK(piano && piano->isVisible());
        fm.hideAll();
        CHECK(piano && !piano->isVisible());
        fm.showAll();
        CHECK(piano && piano->isVisible());
        // Not streamable: one setting hides every floating viewer from recordings.
        fm.setHideAllFromCapture(true);
        CHECK(fm.hideNewFromCapture() && next2->hideFromCapture() && FloatingSettings::load().hideFromCapture);
        fm.setHideAllFromCapture(false);
        CHECK(!fm.hideNewFromCapture() && !next2->hideFromCapture() && !FloatingSettings::load().hideFromCapture);
        window.setFloatingViewer(false);
        wait(20);
        // Hide all / show all: every instance, even several of one kind.
        CHECK(fm.anyShown() && fm.hiddenCount() == 0);
        fm.hideAll();
        CHECK(!fm.anyShown() && fm.hiddenCount() == 4 && fm.openFloaters().size() == 4);
        fm.toggleAll();
        CHECK(fm.anyShown() && fm.hiddenCount() == 0 && next2->isVisible() && next2->geometry() == g2);
        fm.toggleAll();
        CHECK(!fm.anyShown());
        fm.showAll();
        CHECK(fm.hiddenCount() == 0);
        // The shortcut: one that works everywhere, checked before it's kept.
        CHECK(!fm.setHotkey(QKeySequence("Q")));                              // a bare letter would take a game key
        const QKeySequence before = fm.hotkey();
        if (fm.setHotkey(QKeySequence("Ctrl+Alt+Shift+F9"))) {
            CHECK(fm.hotkey() == QKeySequence("Ctrl+Alt+Shift+F9") && fm.hotkeyActive());
            CHECK(fm.setHotkey(before));
        }
        CHECK(fm.setHotkey(QKeySequence()) && !fm.hotkeyActive());            // none
        fm.setHotkey(before);
        // They're in the search bar: each kind to open, each open one to bring forward.
        QStringList ids;
        for (const Command& c : window.commands()) ids << c.id;
        CHECK(ids.contains("floater:next-note") && ids.contains("floater:pitch") && ids.contains("floater-show:" + next2->instanceId())
              && ids.contains("floater-close-all"));
        // And they come back after a restart, each where it was.
        QStringList remembered = Paths::settings().value("floaters/open").toStringList();
        CHECK_EQ(remembered.size(), 4);
        fm.closeAll();
        wait(20);
        CHECK(fm.openFloaters().isEmpty() && Paths::settings().value("floaters/open").toStringList().isEmpty());
        fm.showAll();                                                          // the set closed last comes back
        CHECK_EQ(int(fm.openFloaters().size()), 4);
        fm.closeAll();
        wait(20);
        CollectionStore::instance().remove(cid);
        SheetStore::instance().remove(fid);
    }

    // --- Settings: new options are there and persist
    {
        window.go("settings", false);
        auto* settings = window.findChild<SettingsPage*>();
        CHECK(settings);
        auto* holdNote = settings->findChild<Toggle*>("holdNote");
        auto* inRange = settings->findChild<Toggle*>("keepInRange");
        auto* pauseStarts = settings->findChild<Toggle*>("pauseKeyStarts");
        auto* record = settings->findChild<Toggle*>("historyEnabled");
        CHECK(holdNote && inRange && pauseStarts && record);
        prefs.setHoldNote(true);                                              // the default
        CHECK(holdNote->isChecked() && inRange->isChecked() && !pauseStarts->isChecked() && record->isChecked());
        if (holdNote) holdNote->click();
        CHECK(!prefs.holdNote() && !onDisk("keys/holdNote").toBool());
        if (holdNote) holdNote->click();
        CHECK(prefs.holdNote());
        if (record) record->click();
        CHECK(!prefs.historyEnabled() && !onDisk("history/enabled").toBool());
        // Off: a session that's played isn't recorded; the ones already there stay.
        const int sessions = int(PlaybackHistory::instance().all().size());
        QString err;
        const QString hid = SheetStore::instance().create("History off test", "a s d", &err);
        CHECK(ap.loadSheet(hid, &err) && ap.start());
        ap.advance();
        ap.stop();
        CHECK_EQ(int(PlaybackHistory::instance().all().size()), sessions);
        if (record) record->click();
        CHECK(prefs.historyEnabled());
        CHECK(ap.start());
        ap.advance();
        ap.stop();
        CHECK_EQ(int(PlaybackHistory::instance().all().size()), sessions + 1);
        SheetStore::instance().remove(hid);
        // Holding notes: one setting, in Settings › Playback (the Autoplayer's copy of it is gone).
        CHECK(!window.findChild<Toggle*>("autoplayerHoldNote"));
        CHECK(settings->categoryOf(settings->findChild<Toggle*>("holdNote")) == "playback");
        // Scheduling: one switch, beside the Autoplayer's controls (on by default) — Settings keeps
        // only how long it waits, and those rows follow the switch.
        CHECK(!settings->findChild<Toggle*>("autoScheduling"));
        CHECK(window.findChild<Button*>("autoScheduling") && prefs.autoScheduling());
        auto* countdownBox = settings->findChild<QSpinBox*>("autoCountdown");
        auto* delayBox = settings->findChild<QSpinBox*>("startDelay");
        CHECK(countdownBox && delayBox && settings->categoryOf(countdownBox) == "playback" && countdownBox->isEnabled());
        prefs.setAutoScheduling(false);
        wait(20);
        CHECK(!countdownBox->isEnabledTo(settings) && !delayBox->isEnabledTo(settings));
        prefs.setAutoScheduling(true);
        wait(20);
        CHECK(countdownBox->isEnabledTo(settings));
        // Humanization: a panel inside both the Manual and the Automatic tab (no tab of its own), off by default.
        if (auto* hp = window.findChild<HumanizerPage*>()) {
            window.go("humanizer", false);
            for (bool automatic : {false, true}) {
                hp->showAutomatic(automatic);
                wait(20);
                CHECK(hp->findChild<QWidget*>("panel-natural") && hp->findChild<QWidget*>("profileBar")->isVisible());
                CHECK(!hp->findChild<QWidget*>("naturalHumanizer"));   // the old third tab is gone
            }
            // Each tab sets its own mode: Manual's has no tempo drift and no "in Manual playback too".
            hp->showAutomatic(false);
            wait(20);
            CHECK(!hp->findChild<QWidget*>("naturalManual") && !hp->findChild<QWidget*>("naturalDrift"));
            CHECK(hp->findChild<QLabel*>("configurationScopeText")->text().contains("only to Manual"));
            if (auto* t = hp->findChild<Toggle*>("naturalEnabled")) t->click();
            wait(20);
            CHECK(prefs.natural().manual.enabled && !prefs.natural().enabled);
            if (auto* miss = hp->findChild<QSpinBox*>("naturalMiss"))
                if (auto* field = qobject_cast<NumberField*>(miss->parentWidget())) field->setValue(7, true);
            wait(20);
            CHECK(prefs.natural().manual.missPercent == 7 && prefs.natural().missPercent == 2);
            if (auto* t = hp->findChild<Toggle*>("naturalEnabled")) t->click();
            wait(20);
            CHECK(!prefs.natural().manual.enabled);
            { NaturalPlaying x = prefs.natural(); x.manual.missPercent = 2; prefs.setNatural(x); }
            hp->showAutomatic(true);
            wait(20);
            CHECK(hp->findChild<QWidget*>("naturalDrift") && hp->findChild<QLabel*>("configurationScopeText")->text().contains("only to Automatic"));
            hp->showNatural();
            wait(20);
            auto* natOn = hp->findChild<Toggle*>("naturalEnabled");
            CHECK(natOn && !natOn->isChecked());
            if (natOn) natOn->click();
            wait(20);
            CHECK(prefs.natural().enabled);
            if (auto* t = hp->findChild<Toggle*>("naturalEnabled")) t->click();
            wait(20);
            CHECK(!prefs.natural().enabled);
            // Harder passages miss more: an Advanced setting, off by default.
            const auto level = prefs.detailLevel();
            prefs.setDetailLevel(Preferences::DetailLevel::Basic);
            wait(20);
            CHECK(!hp->findChild<Toggle*>("naturalDifficulty"));
            prefs.setDetailLevel(Preferences::DetailLevel::Advanced);
            wait(20);
            auto* harder = hp->findChild<Toggle*>("naturalDifficulty");
            CHECK(harder && !harder->isChecked() && !prefs.natural().difficultyMisses);
            prefs.setDetailLevel(level);
            hp->showAutomatic(false);
            // Original timing: the page says Note Configuration is inactive, once, with a way to turn it on.
            prefs.setOriginalTiming(true);
            wait(20);
            auto* inactive = hp->findChild<QWidget*>("configurationInactive");
            CHECK(inactive && !inactive->isHidden());
            if (auto* x = hp->findChild<QAbstractButton*>("dismissInactive")) x->click();
            CHECK(inactive && inactive->isHidden());
            prefs.setSpeedPercent(prefs.speedPercent() == 100 ? 105 : 100);   // another change: stays dismissed
            wait(20);
            CHECK(inactive && inactive->isHidden());
            prefs.setSpeedPercent(100);
            prefs.setOriginalTiming(false);
            prefs.setOriginalTiming(true);                                    // switched off again: said again
            wait(20);
            CHECK(inactive && !inactive->isHidden());
            if (auto* on = hp->findChild<QAbstractButton*>("enableConfiguration")) on->click();
            wait(20);
            CHECK(!prefs.originalTiming() && inactive && inactive->isHidden());
            window.go("settings", false);
        }
        // Navigating to them from the search bar opens their category.
        emit Bus::instance().revealSetting("playbackHistory");
        wait(20);
        CHECK(settings->category() == "playhistory");
        emit Bus::instance().revealSetting("holdNote");
        wait(20);
        CHECK(settings->category() == "playback");
        // The navigator never hides its own rows, whatever category is shown.
        for (const QString& cat : {QStringLiteral("humanizer"), QStringLiteral("editing"), QStringLiteral("playhistory")}) {
            settings->showCategory(cat);
            wait(20);
            auto* nav = settings->findChild<QWidget*>("settingsNavigator");
            QWidget* lastRow = settings->findChild<QWidget*>("settingsCategory-" + SettingsPage::categoryKeys().last());
            CHECK(nav && lastRow && nav->height() >= lastRow->mapTo(nav, QPoint(0, lastRow->height())).y());
        }
        settings->showCategory("playback");
    }

    // --- Tray menu, close-to-tray and the two distinct ways of leaving
    {
        Tray* tray = window.tray();
        CHECK(tray);
        tray->rebuildMenu();
        QStringList items;
        bool exitRow = false;
        for (QAction* a : tray->menu()->actions()) {
            if (!a->text().isEmpty()) items << a->text().section('\t', 0, 0);
            if (auto* wa = qobject_cast<QWidgetAction*>(a))
                if (wa->defaultWidget() && wa->defaultWidget()->accessibleName() == "Exit shhh") exitRow = true;
        }
        CHECK(items.contains("Open shhh") && items.contains("Start listening") && items.contains("Sheet")
              && items.contains("Autoplayer") && items.contains("Settings"));
        CHECK(exitRow);
        int quits = 0, confirms = 0;
        bool confirmAnswer = false;
        window.quit = [&] { ++quits; };
        window.confirmExit = [&] { ++confirms; return confirmAnswer; };
        window.show();
        wait(30);
        // X with close-to-tray (default): hides, keeps running, tray stays.
        if (tray->available()) {
            window.close();
            wait(30);
            CHECK(!window.isVisible() && quits == 0 && tray->visible());
            window.showFromTray();
            wait(30);
            CHECK(window.isVisible());
        }
        // The sidebar's red Exit asks first, and Cancel keeps everything running.
        NavItem* exitButton = nullptr;
        for (NavItem* n : window.findChildren<NavItem*>()) if (n->key() == "exit") exitButton = n;
        CHECK(exitButton);
        CHECK(ap.start());
        if (exitButton) exitButton->click();
        CHECK(confirms == 1 && quits == 0 && ap.active() && window.isVisible());
        ap.stop();
        // Close-to-tray off: the X really exits (window, tray icon, autoplayer).
        prefs.setCloseToTray(false);
        CHECK_EQ(onDisk("window/closeToTray").toBool(), false);
        confirmAnswer = true;
        CHECK(ap.start());
        window.close();
        CHECK(quits == 1 && !ap.active() && !KeyListener::instance().installed());
        CHECK(!window.isVisible() && !tray->visible());
        prefs.setCloseToTray(true);
    }

    // --- Pages of sheets: 7 a page by default, the size kept, search and sort starting over
    {
        auto* lib = window.findChild<LibraryPage*>();
        CHECK(lib);
        if (lib) {
            window.go("library", false);
            lib->setCategory("all");
            lib->setQuery({});
            lib->setLevelFilter(-1);
            wait(30);
            Pager* pager = lib->pager();
            const int all = int(lib->visibleIds().size());
            CHECK(pager && pager->pageSize() == 7 && lib->pageIds() == lib->visibleIds().mid(0, 7));
            CHECK_EQ(pager->pageCount(), (all + 6) / 7);
            int cards = 0;
            for (QWidget* w : lib->findChildren<QWidget*>()) cards += w->objectName().startsWith("catalog-");
            CHECK_EQ(cards, 7);                                                    // only the page shown is built
            if (auto* next = pager->findChild<QAbstractButton*>("pagerNext")) next->click();
            CHECK(pager->page() == 1 && lib->pageIds() == lib->visibleIds().mid(7, 7));
            // The page number is typed in place; a page that doesn't exist is refused.
            auto* jump = pager->findChild<QLineEdit*>("pagerJump");
            CHECK(jump && !pager->findChild<NumberField*>());                    // no separate Go to or size field
            if (jump) {
                jump->setText("3");
                CHECK(pager->submitTypedPage());
                CHECK(pager->page() == 2 && jump->text() == "3");
                jump->setText(QString::number(pager->pageCount() + 1));
                CHECK(!pager->submitTypedPage() && pager->page() == 2 && jump->text() == "3");
                jump->setText("0");
                CHECK(!pager->submitTypedPage() && pager->page() == 2);
            }
            CHECK_EQ(pager->page(), 2);
            CHECK_EQ(pager->findChild<QLabel*>("pagerLabel")->text(), QStringLiteral("of %1").arg(pager->pageCount()));
            {   // one line, centered: as much room on each side
                auto* prev = pager->findChild<QAbstractButton*>("pagerPrevious");
                auto* size = pager->findChild<Dropdown*>("pagerSize");
                CHECK(prev && size && std::abs(prev->geometry().left() - (pager->width() - 1 - size->geometry().right())) <= 2);
                CHECK(prev && size && std::abs(prev->geometry().center().y() - size->geometry().center().y()) <= 2);
                // Per page is a dropdown; picking a size takes it (and keeps it).
                if (size) {
                    size->setCurrent("10", true);
                    CHECK(pager->pageSize() == 10 && onDisk("library/pageSize").toInt() == 10);
                    size->setCurrent("7", true);
                    CHECK_EQ(pager->pageSize(), 7);
                    pager->setPage(2);
                }
            }
            if (auto* prev = pager->findChild<QAbstractButton*>("pagerPrevious")) prev->click();
            CHECK_EQ(pager->page(), 1);
            pager->setPageSize(10);
            CHECK(onDisk("library/pageSize").toInt() == 10 && lib->pageIds().size() == std::min(10, all - 10 * pager->page()));
            lib->setQuery("beethoven");
            CHECK(pager->page() == 0 && lib->pageIds() == lib->visibleIds());   // a new search starts on page 1
            lib->setQuery({});
            lib->showPageOf(lib->visibleIds().last());
            CHECK(pager->page() == pager->pageCount() - 1);
            lib->setSortBy("Title");
            CHECK_EQ(pager->page(), 0);
            lib->setSortBy("Popularity");
            pager->setPageSize(Pager::kDefaultSize);
            CHECK_EQ(onDisk("library/pageSize").toInt(), 7);
        }
        // My sheets: the same pages, and the selected sheet moves to the page before or after.
        window.go("sheets", false);
        sheets->setFilter("all");
        sheets->setQuery({});
        QString err;
        QStringList made;
        for (int k = 0; k < 9; ++k) made << SheetStore::instance().create(QStringLiteral("Paging %1").arg(k), "a s d", &err);
        sheets->setSort(SheetsPage::Sort::Name);
        wait(30);
        Pager* sp = sheets->pager();
        CHECK(sp && sp->pageSize() == 7 && sheets->pageIds() == sheets->visibleIds().mid(0, 7) && sp->pageCount() >= 2);
        const QString moving = sheets->pageIds().value(3);
        sheets->openSheet(moving);
        wait(30);
        CHECK(sheets->moveToPage(1));
        CHECK(sp->page() == 1 && sheets->pageIds().value(0) == moving && sheets->visibleIds().indexOf(moving) == 7);
        CHECK(onDisk("sheets/sort").toInt() == int(SheetsPage::Sort::Custom) && sheets->customOrder().contains(moving));
        CHECK(sheets->moveToPage(-1));
        CHECK(sp->page() == 0 && sheets->pageIds().value(6) == moving);
        CHECK(!sheets->moveToPage(-1));                                            // nothing before the first page
        SheetStore::instance().markOpened(made.first());                         // a change elsewhere: the order stays
        wait(30);
        CHECK(sheets->visibleIds().indexOf(moving) == 6);
        sheets->setQuery("Paging");
        CHECK(sp->page() == 0 && sheets->visibleIds().size() == 9);
        sheets->setQuery({});
        for (const QString& id : made) SheetStore::instance().remove(id);
        sheets->setSort(SheetsPage::Sort::Name);
    }

    // --- Natural: a third mode, its own tab in Note Configuration, one click from the Autoplayer
    {
        auto* hp = window.findChild<HumanizerPage*>();
        window.go("autoplayer", false);
        wait(20);
        auto* gear = player->findChild<QAbstractButton*>("naturalSettings");
        auto* modes = player->findChild<SegmentedControl*>("playMode");
        CHECK(gear && modes && gear->isHidden());                                 // only in Natural
        if (modes) modes->setIndex(2);
        wait(20);
        CHECK(ap.natural() && gear && !gear->isHidden());
        CHECK(player->findChild<QWidget*>("naturalSkip") && !player->findChild<QWidget*>("naturalSkip")->isHidden());
        CHECK(player->findChild<QWidget*>("autoplayerAnyKeys")->parentWidget()->isHidden());   // a Manual setting
        if (gear) gear->click();
        wait(40);
        CHECK(window.current() == "humanizer" && hp && hp->showingNaturalMode());
        if (hp) {
            CHECK(hp->findChild<QWidget*>("panel-naturalPlayback") && hp->findChild<QWidget*>("panel-noteAssist")
                  && hp->findChild<QWidget*>("panel-naturalFeedback"));
            CHECK(hp->findChild<QLabel*>("configurationScopeText")->text().contains("only to Natural"));
            CHECK(hp->findChild<QWidget*>("profileBar")->isHidden() && !hp->findChild<QWidget*>("panel-natural"));
            auto* caseToggle = hp->findChild<Toggle*>("naturalIgnoreCase");
            CHECK(caseToggle && !caseToggle->isChecked());
            if (caseToggle) caseToggle->click();
            wait(20);
            CHECK(prefs.naturalMode().ignoreCase);
            if (auto* t = hp->findChild<Toggle*>("naturalIgnoreCase")) t->click();
            wait(20);
            CHECK(!prefs.naturalMode().ignoreCase);
            auto* assistOn = hp->findChild<Toggle*>("assistEnabled");
            CHECK(assistOn && !assistOn->isChecked() && !prefs.naturalMode().assist.enabled);   // off by default
            if (assistOn) assistOn->click();
            wait(40);
            CHECK(prefs.naturalMode().assist.enabled);
            if (auto* t = hp->findChild<Toggle*>("assistEnabled")) t->click();
            wait(40);
            CHECK(!prefs.naturalMode().assist.enabled);
            if (auto* skip = hp->findChild<Toggle*>("naturalAllowSkip")) { CHECK(skip->isChecked()); }
            else CHECK(false);
            // The Manual and Automatic tabs are as they were.
            hp->showAutomatic(false);
            wait(20);
            CHECK(!hp->showingNaturalMode() && hp->findChild<QWidget*>("panel-natural") && !hp->findChild<QWidget*>("panel-noteAssist"));
        }
        window.go("autoplayer", false);
        if (modes) modes->setIndex(0);
        wait(20);
        CHECK(!ap.natural() && gear && gear->isHidden());
        // Playing with any keys: one setting, in Settings › Playback and in the Autoplayer.
        auto* anyS = settings->findChild<Toggle*>("anyKeysEnabled");
        auto* anyA = player->findChild<Toggle*>("autoplayerAnyKeys");
        CHECK(anyS && anyA && !anyS->isChecked() && !anyA->isChecked() && settings->categoryOf(anyS) == "playback");
        if (anyA) anyA->click();
        wait(20);
        CHECK(prefs.anyKeys().enabled && anyS && anyS->isChecked());
        if (anyS) anyS->click();
        wait(20);
        CHECK(!prefs.anyKeys().enabled && anyA && !anyA->isChecked());
    }

    // --- Visual Viewer, editing a big sheet: one plan per edit, and Ctrl+Q puts in exactly one note
    {
        QString big;
        for (int k = 0; k < 400; ++k) big += QStringLiteral("t y u [tu] i ");
        QString err;
        const QString bid = SheetStore::instance().create("Big sheet", big, &err);
        CHECK(ap.loadSheet(bid, &err) && ap.total() == 2000);
        auto* vp = window.findChild<ViewerPage*>();
        window.go("viewer", false);
        wait(50);
        NoteWorkspace* ws = vp ? vp->workspace() : nullptr;
        CHECK(ws);
        if (ws) {
            ws->setEditing(true);
            wait(50);
            int plans = 0;
            const auto conn = QObject::connect(&ap, &Autoplayer::planChanged, [&plans] { ++plans; });
            QElapsedTimer t;
            t.start();
            CHECK(ws->insertNotes("e", 1000));
            const qint64 editMs = t.elapsed();
            CHECK_EQ(plans, 1);                                                    // one plan for one edit, not one per store
            CHECK(editMs < 1500);
            std::printf("  (an edit of a 2000-note sheet: %lld ms)\n", editMs);
            QObject::disconnect(conn);
            CHECK(ws->undo() && ap.total() == 2000);
            // Ctrl+Q away from the notes: one note right after the selection, on its lowest key.
            ws->selectNotes({13}, 13);                                             // [tu]
            wait(30);
            QShortcut* ctrlQ = nullptr;
            for (QShortcut* s : ws->findChildren<QShortcut*>()) if (s->key() == QKeySequence("Ctrl+Q")) ctrlQ = s;
            CHECK(ctrlQ && !ctrlQ->autoRepeat());
            const int steps = ws->undoSteps();
            if (ctrlQ) emit ctrlQ->activated();
            wait(30);
            CHECK(ap.total() == 2001 && ws->undoSteps() == steps + 1);
            // (Where the real pointer happens to be decides the place; away from the notes, after the selection.)
            if (!ws->roll()->underMouse()) CHECK(ap.sheet().events.value(14).display() == "t");
            CHECK(ws->undo() && ap.total() == 2000);
            // While typing in a field it does nothing.
            if (auto* search = ws->findChild<QLineEdit*>()) {
                search->setFocus();
                if (ctrlQ) emit ctrlQ->activated();
                wait(20);
                CHECK_EQ(ap.total(), 2000);
                ws->roll()->setFocus();
            }
            // At a place among the notes: the time decides where, the row which key.
            ws->selectNotes({20}, 20);
            wait(60);
            const QRectF r = ws->roll()->noteRect(20);
            CHECK(!r.isEmpty());
            int after = -1, pitch = -1;
            const QPointF at(r.center());                                         // inside the note: after it
            const bool spot = ws->roll()->spotAt(at, &after, &pitch);
            CHECK(spot && after == 20 && pitch == Notation::pitchOf('t'));
            if (!(spot && after == 20 && pitch == Notation::pitchOf('t')))
                std::printf("  FAILINFO spot %d after %d pitch %d (t is %d) rect %.0f,%.0f %.0fx%.0f roll %dx%d\n", spot, after, pitch,
                            Notation::pitchOf('t'), r.x(), r.y(), r.width(), r.height(), ws->roll()->width(), ws->roll()->height());
            CHECK(ws->insertNoteAtCursor(&at));
            CHECK(ap.total() == 2001 && ap.sheet().events.value(21).display() == "t");
            CHECK(ws->undo() && ap.total() == 2000);
            ws->setEditing(false);
        }
        SheetStore::instance().remove(bid);
        wait(30);
    }

    // --- No page runs wider than the window at any size: panels stack and controls wrap instead
    {
        const QSize original = window.size();
        window.show();
        for (int w : {1500, 1240, 1188, 1100, 960}) {
            window.resize(w, original.height());
            for (const QString& key : MainWindow::pageOrder()) {
                window.go(key, false);
                wait(60);
                Page* page = nullptr;
                for (Page* p : window.findChildren<Page*>()) if (p->key() == key) page = p;
                const bool fits = page && page->widget()->width() <= page->viewport()->width();
                CHECK(fits);
                if (!fits && page) {
                    std::printf("  FAILINFO %s is %d wide in a %d view (window %d)\n", qPrintable(key),
                                page->widget()->width(), page->viewport()->width(), w);
                    // The widgets holding it open: the deepest ones wider than the view.
                    int shown = 0;
                    for (QWidget* c : page->widget()->findChildren<QWidget*>()) {
                        if (!c->isVisible() || c->minimumSizeHint().width() < page->viewport()->width() - 120) continue;
                        bool deeper = false;
                        for (QWidget* k : c->findChildren<QWidget*>())
                            deeper |= k->isVisible() && k->minimumSizeHint().width() >= page->viewport()->width() - 120;
                        if (deeper || ++shown > 6) continue;
                        std::printf("    FAILINFO %s '%s' min %d\n", c->metaObject()->className(), qPrintable(c->objectName()), c->minimumSizeHint().width());
                    }
                }
            }
        }
        window.resize(original);
    }

    // --- Every theme renders the new pages
    for (const auto& theme : Theme::instance().themes()) {
        Theme::instance().setTheme(theme.id);
        for (const QString& key : MainWindow::pageOrder()) {
            window.go(key, false);
            wait(20);
            CHECK(!window.grab().isNull());
        }
    }
    Theme::instance().setTheme("midnight");
    ap.allowSelfTarget = false;
    // No window appeared that nobody asked for (startup, every page, the Humanizer, every theme).
    qApp->removeEventFilter(&stray);
    CHECK(stray.seen.isEmpty());
    for (const QString& w : stray.seen.mid(0, 12)) std::printf("  FAILINFO stray window: %s\n", qPrintable(w));
}

static void testSplash() {
    section("splash screen hands over to the window");
    SplashWindow splash;
    splash.setStatus("Initializing shhh");
    splash.show();
    splash.wait(150);
    CHECK(splash.isVisible() && splash.elapsed() >= 140);
    splash.setStatus("Loading components");
    CHECK_EQ(splash.status(), QString("Loading components"));
    CHECK(!splash.grab().isNull());
    QWidget mainWindow;
    mainWindow.resize(300, 200);
    QElapsedTimer timer;
    timer.start();
    splash.finishInto(&mainWindow);
    CHECK(mainWindow.isVisible() && qFuzzyCompare(mainWindow.windowOpacity(), 1.0));
    CHECK(!splash.isVisible());
    CHECK(splash.elapsed() >= 1400);         // the intro (serpent + "Shhh") always completes
    CHECK(splash.elapsed() < 2600);          // but the splash never lingers
}

// Dense sheets: how long each part takes with thousands of notes (printed; generous limits so a
// slow machine passes, a real regression doesn't). `--bench` runs only this.
static void testDenseSheets() {
    section("dense sheets: loading, timing, drawing, selecting and editing thousands of notes");
    QString err;
    // Rush E when it's there (19,000 notes); otherwise a made-up sheet as dense.
    QString text;
    QJsonObject timing;
    for (const QFileInfo& fi : QDir(QStringLiteral(SHHH_SOURCE_DIR)).entryInfoList({"Rush E*.mid"}, QDir::Files)) {
        Midi::File f;
        if (Midi::parseFile(fi.filePath(), &f, &err)) {
            const Midi::Conversion c = Midi::convert(f, Midi::Options{}, fi.fileName());
            text = c.text;
            timing = c.timing;
        }
    }
    if (text.isEmpty()) {
        QStringList parts;
        const QString keys = QStringLiteral("qwertyuiopasdfghjklzxcvbnm1234567890");
        for (int i = 0; i < 4500; ++i)
            parts << (i % 3 == 0 ? QStringLiteral("[%1%2%3%4]").arg(keys[i % 36]).arg(keys[(i + 5) % 36]).arg(keys[(i + 11) % 36]).arg(keys[(i + 17) % 36])
                                 : QString(keys[(i * 7) % 36]));
        text = parts.join(' ');
    }
    QElapsedTimer clock;
    auto lap = [&clock](const char* what) {
        const qint64 ms = clock.elapsed();
        std::printf("  %-52s %6lld ms\n", what, ms);
        clock.restart();
        return ms;
    };
    clock.start();
    const QString id = SheetStore::instance().create("Dense test", text, &err);
    if (!timing.isEmpty()) SheetStore::instance().setTiming(id, timing);
    lap("store the sheet");
    auto& ap = Autoplayer::instance();
    CHECK(ap.loadSheet(id, &err));
    const qint64 load = lap("load it into the Autoplayer (parse + plan)");
    std::printf("  (%d notes)\n", ap.total());
    SheetDocument doc;
    doc.loadSheet(id, text);
    const qint64 docLoad = lap("open it in a document (parse + plan)");
    NoteWorkspace ws(&doc, false);
    ws.resize(1400, 900);
    ws.show();
    wait(50);
    const qint64 wsShow = lap("show the Visual Viewer");
    RollView* roll = ws.roll();
    roll->fit();
    clock.restart();
    for (int i = 0; i < 5; ++i) roll->repaint();
    const qint64 fitPaint = lap("draw the whole sheet, 5 times") / 5;
    roll->setZoom(300);
    clock.restart();
    for (int i = 0; i < 20; ++i) roll->repaint();
    const qint64 zoomPaint = lap("draw a screenful, 20 times") / 20;
    QSet<int> all;
    for (int i = 0; i < ap.total(); ++i) all.insert(i);
    clock.restart();
    ws.selectNotes(all, 0);
    wait(1);
    const qint64 selectAll = lap("select every note");
    clock.restart();
    ws.selectNotes({5}, 5);
    wait(1);
    const qint64 selectOne = lap("select one note");
    clock.restart();
    for (int i = 0; i < 10; ++i) { ws.selectNotes({10 + i}, 10 + i); wait(0); }
    lap("select ten notes one after another");
    ws.setEditing(true);
    clock.restart();
    ws.editSelection([](NoteOverride& o) { o.gapMode = NoteOverride::Gap::Fixed; o.gapMs = 120; }, "bench");
    wait(1);
    const qint64 edit = lap("change one note's settings");
    PianoKeyboard piano;
    piano.setFill(true);
    piano.resize(900, 400);
    piano.show();
    clock.restart();
    for (int i = 0; i < 20; ++i) piano.repaint();
    const qint64 pianoPaint = lap("Piano floater frame, 20 times") / 20;
    std::printf("  per frame: whole sheet %lld ms, screenful %lld ms, piano %lld ms\n", fitPaint, zoomPaint, pianoPaint);
    // Generous: catches a real slowdown, not a slow machine.
    CHECK(load < 4000 && docLoad < 4000 && wsShow < 4000);
    CHECK(zoomPaint < 60 && pianoPaint < 60);
    CHECK(selectOne < 400 && edit < 4000 && selectAll < 4000);
    ws.setEditing(false);
    ap.stop();
    SheetStore::instance().remove(id);
}

static void testBackgroundTarget() {
    section("Target window: playing in the background (window messages), closed windows, honest pauses");
    auto& sender = KeySender::instance();
#ifdef Q_OS_WIN
    // The real path: keys reach a window that isn't in front, as typed characters.
    {
        HWND edit = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPED, 0, 0, 200, 30, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(edit != nullptr);
        auto text = [edit] {
            wchar_t buf[64] = {};
            GetWindowTextW(edit, buf, 63);
            return asTyped(QString::fromWCharArray(buf));
        };
        const bool was = sender.simulate;
        sender.simulate = false;
        sender.setBackgroundWindow(quintptr(edit));
        CHECK(sender.press("ab", 10) == 2 && sender.lastError().isEmpty());
        wait(80);
        CHECK_EQ(text(), QString("ab"));
        CHECK_EQ(sender.keysDown(), 0);                     // up again after the hold, in that window
        CHECK(sender.press("Q", 10) == 1);                  // a black key: its character
        wait(80);
        CHECK_EQ(text(), QString("abQ"));
        quint64 gen = 0;
        CHECK(sender.press("d", -1, &gen) == 1 && sender.keysDown() == 1);
        sender.releaseHeld(gen);
        CHECK_EQ(sender.keysDown(), 0);
        DestroyWindow(edit);
        CHECK(sender.press("c", 10) == 0 && sender.lastError().contains("closed"));   // never "sent" into nothing
        sender.setBackgroundWindow(0);
        sender.simulate = was;
    }
#endif
    // Automatic playback with the target elsewhere.
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    sender.simulate = true;
    sender.sent.clear();
    sender.sentTo.clear();
    QString err;
    AutoProfile quick = HumanizerStore::instance().automatic();
    quick.baseDelayMs = 60;
    quick.countdownSec = 0;
    quick.dashPauseMs = quick.linePauseMs = 0;
    const QString previousAuto = HumanizerStore::instance().activeAutoId();
    const QString autoId = HumanizerStore::instance().saveAuto(quick);
    HumanizerStore::instance().setActiveAuto(autoId);
    const QString id = SheetStore::instance().create("Background test", "a s d", &err);
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    prefs.setTargetMode(Preferences::TargetMode::Window);
    prefs.setTarget("absent-piano.exe", "Absent Piano");
    QStringList notices;
    auto conn = QObject::connect(&ap, &Autoplayer::notice, [&](const QString& n) { notices << n; });
    // Off (the default): it pauses, as before, and sends nothing.
    CHECK(!prefs.backgroundTarget());
    CHECK(ap.start(&err));
    wait(300);
    CHECK(ap.paused() && sender.sent.isEmpty() && !notices.isEmpty() && notices.last().contains("isn't the focused window"));
    ap.stop();
    // On, but the app isn't open: it pauses and says so — nothing claimed to play.
    prefs.setBackgroundTarget(true);
    CHECK(onDisk("target/background").toBool());
    ap.testBackgroundWindow = [] { return quintptr(0); };
    CHECK(ap.start(&err));
    wait(300);
    CHECK(ap.paused() && sender.sent.isEmpty() && notices.last().contains("isn't open"));
    ap.stop();
    // On, its window open: every note goes to that window, none to whatever is focused.
    ap.testBackgroundWindow = [] { return quintptr(0x5150); };
    notices.clear();
    CHECK(ap.start(&err));
    wait(600);
    CHECK(ap.state() == Autoplayer::State::Finished && sender.sent == (QStringList{"a", "s", "d"}));
    CHECK(sender.sentTo == (QList<quintptr>{0x5150, 0x5150, 0x5150}) && sender.backgroundWindow() == 0);
    CHECK(notices.size() >= 1 && notices.first().contains("background"));   // told once that it's background keys
    // Manual playback never plays into a window that isn't in front.
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(!ap.playsInBackground());
    QObject::disconnect(conn);
    ap.stop();
    ap.testBackgroundWindow = nullptr;
    prefs.setBackgroundTarget(false);
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setTarget({}, {});
    SheetStore::instance().remove(id);
    HumanizerStore::instance().setActiveAuto(previousAuto);
    HumanizerStore::instance().removeAuto(autoId);
    ap.setMode(Autoplayer::Mode::Manual);
    sender.sent.clear();
    sender.sentTo.clear();
}

static void testSongQueue() {
    section("song queue: moving on by itself, Next, Previous, waiting, reordering, deleted sheets, clearing");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    sender.simulate = true;
    sender.sent.clear();
    ap.allowSelfTarget = true;
    QString err;
    auto& store = SheetStore::instance();
    const QString a = store.create("Queue A", "a s", &err), b = store.create("Queue B", "d f", &err), c = store.create("Queue C", "g h", &err);
    ap.stop();
    ap.clearQueue();
    ap.setMode(Autoplayer::Mode::Manual);
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    const int speed = prefs.speedPercent();
    prefs.setSpeedPercent(150);
    CHECK(ap.loadSheet(a, &err));
    ap.enqueue(b);
    ap.enqueue(c);
    CHECK(ap.queue() == (QStringList{b, c}) && ap.queuePlayed().isEmpty() && ap.queueAdvances());
    int loads = 0;
    auto conn = QObject::connect(&ap, &Autoplayer::sheetChanged, [&] { ++loads; });
    auto playThrough = [&] {   // every note of the sheet loaded now, then its end
        for (int i = ap.position(); i < ap.total(); ++i) ap.advance();
        QElapsedTimer t;
        t.start();
        while (ap.state() != Autoplayer::State::Finished && t.elapsed() < 2000) wait(20);
        wait(80);
    };
    CHECK(ap.start(&err));
    playThrough();
    // On to B by itself — once — listening at its first note, the rest still waiting.
    CHECK(ap.sheetId() == b && ap.active() && ap.position() == 0 && ap.queue() == QStringList{c} && ap.queuePlayed() == QStringList{a});
    CHECK_EQ(loads, 1);
    CHECK(prefs.speedPercent() == 150 && ap.mode() == Autoplayer::Mode::Manual);   // nothing else reset
    wait(300);
    CHECK(ap.sheetId() == b && loads == 1);                                        // and it doesn't move on twice
    // Previous: back to A; B goes back to the front of the queue.
    CHECK(ap.playPreviousInQueue(&err));
    CHECK(ap.sheetId() == a && ap.queue() == (QStringList{b, c}) && ap.queuePlayed().isEmpty());
    CHECK(!ap.playPreviousInQueue(&err) && err.contains("Nothing played before"));
    CHECK(ap.sheetId() == a);
    // Next skips on.
    CHECK(ap.playNextInQueue(&err));
    CHECK(ap.sheetId() == b && ap.queue() == QStringList{c} && ap.queuePlayed() == QStringList{a});
    // Waiting: it stops at the end of B; turned back on, it goes on to C at once.
    ap.setQueueAdvances(false);
    CHECK(!prefs.queueAdvances() && onDisk("playback/queueAdvances").toBool() == false);
    playThrough();
    CHECK(ap.state() == Autoplayer::State::Finished && ap.sheetId() == b && ap.queue() == QStringList{c});
    ap.setQueueAdvances(true);
    wait(80);
    CHECK(ap.sheetId() == c && ap.active() && ap.queue().isEmpty() && ap.queuePlayed() == (QStringList{a, b}));
    // Stopping keeps the queue; a deleted sheet leaves it (and the ones played before).
    ap.enqueue(a);
    ap.enqueue(b);
    ap.stop();
    CHECK(ap.queue() == (QStringList{a, b}));
    ap.moveInQueue(1, 0);
    CHECK(ap.queue() == (QStringList{b, a}));
    const QString gone = store.create("Queue gone", "j", &err);
    ap.enqueue(gone);
    store.remove(gone);
    CHECK(ap.queue() == (QStringList{b, a}));
    // Clearing empties it, the history too.
    ap.clearQueue();
    CHECK(ap.queue().isEmpty() && ap.queuePlayed().isEmpty() && onDisk("playback/queue").toString().isEmpty());
    QObject::disconnect(conn);
    prefs.setSpeedPercent(speed);
    ap.stop();
    for (const QString& id : {a, b, c}) store.remove(id);
    sender.sent.clear();
}

static void testPianoKeyLight() {
    section("piano key light: each theme's own, yours on both pianos, the Piano floater's own, kept visible, in theme files");
    auto& th = Theme::instance();
    const QString themeBefore = th.currentId();
    const ViewerStyle styleBefore = ViewerStyle::current();
    ViewerStyle vs = styleBefore;
    vs.keyLight = QColor();
    vs.floaterKeyLight = QColor();
    vs.keyHighlight = ViewerStyle::HighlightColor;
    vs.save();
    // Each built-in theme has its own, chosen for it (not its near-white or near-black accent).
    const QHash<QString, QString> chosen = {{"midnight", "#6faef5"}, {"white", "#2f6fd6"}, {"onyx", "#8ca9d4"}};
    for (auto it = chosen.begin(); it != chosen.end(); ++it) {
        th.setTheme(it.key());
        CHECK(Theme::p().pianoKeys.name() == it.value());
        CHECK(ViewerStyle::current().keyLightFor(false).name() == it.value() && ViewerStyle::current().keyLightFor(true).name() == it.value());
    }
    for (const Palette& p : th.themes()) if (p.builtin()) CHECK(p.pianoKeys.isValid() && p.pianoKeys != p.accent);
    // Yours: both pianos, kept (as after a restart), and a theme change keeps it.
    vs = ViewerStyle::current();
    vs.keyLight = QColor("#FF8800");
    vs.save();
    CHECK(ViewerStyle::current().keyLightFor(false) == QColor("#FF8800") && ViewerStyle::current().keyLightFor(true) == QColor("#FF8800"));
    CHECK(onDisk("viewer/keyLight").toString() == "#ff8800" && ViewerStyle::load().keyLight == QColor("#FF8800"));
    th.setTheme("white");
    CHECK(ViewerStyle::current().keyLightFor(false) == QColor("#FF8800"));
    // The Piano floater's own, only when given one.
    vs = ViewerStyle::current();
    vs.floaterKeyLight = QColor("#22CC66");
    vs.save();
    CHECK(ViewerStyle::current().keyLightFor(true) == QColor("#22CC66") && ViewerStyle::current().keyLightFor(false) == QColor("#FF8800"));
    CHECK(ViewerStyle::load().floaterKeyLight == QColor("#22CC66"));
    // Theme files keep it; a file from before themes had one lights keys in its accent.
    {
        QString err;
        Palette mine = *th.find("midnight");
        mine.pianoKeys = QColor("#AA33CC");
        const QByteArray file = Theme::toFile(mine, {});
        const auto back = Theme::fromFile(file, &err);
        CHECK(back && back->palette.pianoKeys == QColor("#AA33CC"));
        QJsonObject o = QJsonDocument::fromJson(file).object();
        QJsonObject colors = o.value("colors").toObject();
        CHECK(colors.contains("pianoKeys"));
        colors.remove("pianoKeys");
        o["colors"] = colors;
        const auto old = Theme::fromFile(QJsonDocument(o).toJson(), &err);
        CHECK(old && old->palette.pianoKeys == old->palette.accent);
    }
    // On screen: a sounding key lit in that light, on the Visual Viewer's piano and on the Piano
    // floater (its own here) — and a light as pale as the keys still shows on them.
    {
        th.setTheme("midnight");
        auto& ap = Autoplayer::instance();
        auto& sender = KeySender::instance();
        sender.simulate = true;
        QString err;
        const QString id = SheetStore::instance().create("Key light test", "t y", &err);
        CHECK(ap.loadSheet(id, &err));
        RollView roll(false);
        roll.setKeyboard(true);
        roll.resize(700, 420);
        roll.show();
        roll.fit();
        PianoKeyboard piano;
        piano.setFill(true);
        piano.resize(700, 300);
        piano.show();
        wait(40);
        auto& sk = SoundingKeys::instance();
        auto litAt = [&](QColor light, QColor floaterLight, QColor* rollPx, QColor* pianoPx, QColor* rollOff, QColor* pianoOff) {
            ViewerStyle v = ViewerStyle::current();
            v.keyLight = light;
            v.floaterKeyLight = floaterLight;
            v.save();
            sk.clear();
            wait(20);
            const int pitch = Notation::pitchOf('t');
            const QRectF kr = roll.keyboardRect(), nr = roll.noteRect(0);
            const QPoint rp(int(kr.left() + kr.width() * 0.85), int(nr.center().y()));
            // On the key's own face: by its left edge (its black neighbour is on the right, its labels in the middle).
            const QPoint pp(int(piano.layout().x(pitch) + 3), int(piano.keysRect().top() + piano.keysRect().height() * 0.3));
            *rollOff = roll.grab().toImage().pixelColor(rp);
            *pianoOff = piano.grab().toImage().pixelColor(pp);
            sender.press("t", 900);
            wait(110);
            *rollPx = roll.grab().toImage().pixelColor(rp);
            *pianoPx = piano.grab().toImage().pixelColor(pp);
            wait(900);
        };
        auto hueNear = [](const QColor& c, const QColor& target) {
            int d = std::abs(c.hsvHue() - target.hsvHue());
            d = std::min(d, 360 - d);
            return c.hsvSaturation() > 35 && d <= 30;
        };
        QColor rOn, pOn, rOff, pOff;
        litAt(QColor("#FF8800"), QColor("#22CC66"), &rOn, &pOn, &rOff, &pOff);
        CHECK(rOn != rOff && hueNear(rOn, QColor("#FF8800")));                         // the Visual Viewer's piano: yours
        CHECK(pOn != pOff && hueNear(pOn, QColor("#22CC66")));                         // the floater: its own
        litAt(QColor("#FF8800"), QColor(), &rOn, &pOn, &rOff, &pOff);
        CHECK(hueNear(pOn, QColor("#FF8800")));                                        // without its own: the same as the other
        // As pale as the white keys: moved off their shade, so it still shows.
        litAt(QColor("#FFFFFF"), QColor(), &rOn, &pOn, &rOff, &pOff);
        auto apart = [](const QColor& a, const QColor& b) { return std::abs(a.lightness() - b.lightness()) + std::abs(a.red() - b.red()) >= 18; };
        CHECK(apart(pOn, pOff) && apart(rOn, rOff));
        if (!apart(pOn, pOff) || !apart(rOn, rOff))
            std::printf("  FAILINFO pale light: floater %s → %s, viewer %s → %s\n", qPrintable(pOff.name()), qPrintable(pOn.name()),
                        qPrintable(rOff.name()), qPrintable(rOn.name()));
        ap.stop();
        SheetStore::instance().remove(id);
        sender.sent.clear();
    }
    styleBefore.save();
    th.setTheme(themeBefore);
}

static void testAppShortcuts() {
    section("shhh's own shortcuts: defaults, changing, clashes, keys that can't work, saving");
    auto& k = AppShortcuts::instance();
    k.resetAll();
    CHECK(k.get("palette") == QKeySequence("Ctrl+K") && k.get("focus") == QKeySequence("F11"));
    const QList<QKeySequence> pages = k.sequences("pages");
    CHECK(pages.size() == 10 && pages.first() == QKeySequence("Ctrl+1") && pages.last() == QKeySequence("Ctrl+0"));
    CHECK_EQ(k.caps("pages"), QString("Ctrl 1–0"));
    CHECK_EQ(k.hint("settings"), QString("Ctrl+,"));
    CHECK_EQ(k.digitHint("pages", 2), QString("Ctrl+3"));
    // What can't be a shortcut at all.
    for (const char* no : {"Alt+F4", "Alt+Tab", "Ctrl+Esc", "Meta+K", "Ctrl+C", "Ctrl+V", "Ctrl+A", "K", "Shift+K", "Space", "Esc", "Ctrl+Alt+Del"})
        CHECK(!AppShortcuts::unusable(QKeySequence(no)).isEmpty());
    for (const char* yes : {"F5", "Shift+F7", "Ctrl+Alt+K", "Alt+P", "Ctrl+Shift+Z"}) CHECK(AppShortcuts::unusable(QKeySequence(yes)).isEmpty());
    // Changing one: kept, saved, announced.
    QStringList changed;
    auto conn = QObject::connect(&k, &AppShortcuts::changed, [&](const QString& id) { changed << id; });
    CHECK(k.set("sidebar", QKeySequence("Ctrl+Shift+B")).isEmpty());
    CHECK(k.get("sidebar") == QKeySequence("Ctrl+Shift+B") && !k.isDefault("sidebar") && changed == QStringList{"sidebar"});
    CHECK_EQ(onDisk("shortcuts/sidebar").toString(), QString("Ctrl+Shift+B"));
    // A clash: refused, nothing changed, and it says with what.
    const QString clash = k.set("sidebar", QKeySequence("Ctrl+K"));
    CHECK(clash.contains("Command palette") && k.get("sidebar") == QKeySequence("Ctrl+Shift+B"));
    CHECK(k.set("focus", QKeySequence("Ctrl+5")).contains("Go to a page"));          // one of the ten page keys
    CHECK(k.set("focus", FloaterManager::instance().hotkey()).contains("floaters"));  // the floaters' hotkey
    CHECK(k.set("focus", QKeySequence("Ctrl+C")).contains("copies"));
    CHECK(k.get("focus") == QKeySequence("F11"));
    // Removing: allowed, but not for the palette (the way to everything else).
    CHECK(!k.set("palette", {}).isEmpty() && k.get("palette") == QKeySequence("Ctrl+K"));
    CHECK(k.set("sidebar", {}).isEmpty() && k.get("sidebar").isEmpty() && k.sequences("sidebar").isEmpty() && k.hint("sidebar").isEmpty());
    // The page keys take their modifiers from a number key.
    CHECK(!k.set("pages", QKeySequence("Alt+K")).isEmpty());
    CHECK(k.set("pages", QKeySequence("Alt+7")).isEmpty() && k.sequences("pages").first() == QKeySequence("Alt+1") && k.caps("pages") == "Alt 1–0");
    // A QShortcut bound to one follows it.
    QWidget host;
    QShortcut* s = k.bind("newSheet", &host, Qt::WidgetWithChildrenShortcut, [] {});
    CHECK(s->keys() == QList<QKeySequence>{QKeySequence("Ctrl+N")});
    CHECK(k.set("newSheet", QKeySequence("Ctrl+Alt+N")).isEmpty() && s->keys() == QList<QKeySequence>{QKeySequence("Ctrl+Alt+N")});
    // Back to the default — unless another took it meanwhile.
    CHECK(k.set("import", QKeySequence("Ctrl+B")).isEmpty());
    CHECK(!k.reset("sidebar").isEmpty() && k.get("sidebar").isEmpty());
    CHECK(k.reset("import").isEmpty() && k.reset("sidebar").isEmpty() && k.get("sidebar") == QKeySequence("Ctrl+B"));
    k.resetAll();
    CHECK(s->keys() == QList<QKeySequence>{QKeySequence("Ctrl+N")} && k.isDefault("pages") && onDisk("shortcuts/sidebar").isNull());
    QObject::disconnect(conn);
    // Every default is usable and none clash.
    for (const AppShortcuts::Def& d : AppShortcuts::all()) {
        CHECK(AppShortcuts::unusable(d.fallback).isEmpty());
        CHECK(k.conflict(d.id, d.fallback).isEmpty());
    }
}

static void testKeyMap() {
    section("piano key map matches the player");
    using namespace Notation;
    CHECK_EQ(noteName(pitchOf('1')), QString("C2"));
    CHECK_EQ(noteName(pitchOf('!')), QString("C#2"));
    CHECK_EQ(noteName(pitchOf('2')), QString("D2"));
    CHECK_EQ(noteName(pitchOf('@')), QString("D#2"));
    CHECK_EQ(noteName(pitchOf('3')), QString("E2"));   // (not D3)
    CHECK_EQ(noteName(pitchOf('$')), QString("F#2"));
    CHECK_EQ(noteName(pitchOf('8')), QString("C3"));
    CHECK_EQ(noteName(pitchOf('t')), QString("C4"));
    CHECK_EQ(noteName(pitchOf('s')), QString("C5"));
    CHECK_EQ(noteName(pitchOf('l')), QString("C6"));
    CHECK_EQ(noteName(pitchOf('B')), QString("A#6"));
    CHECK_EQ(noteName(pitchOf('m')), QString("C7"));
    // A key is drawn as a sharp exactly when the player sends it with Shift.
    bool consistent = true;
    for (int i = 0; i < keyCount(); ++i) consistent &= isSharp(i) == needsShift(keyAt(i));
    CHECK(consistent);
    KeyMapDialog dlg;
    CHECK(!dlg.grab().isNull());
}

int main(int argc, char* argv[]) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // every line out at once, even if a test crashes
    QTemporaryDir tmp;
    // SHHH_SAMPLES_DATA (samples only): a data folder kept between runs, so a PDF already read
    // can be interpreted again without the recognizer.
    const bool keepData = qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("samples") && !qEnvironmentVariable("SHHH_SAMPLES_DATA").isEmpty();
    qputenv("SHHH_DATA_DIR", keepData ? qgetenv("SHHH_SAMPLES_DATA") : tmp.filePath("data").toUtf8());
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    Theme::instance().apply();
    // The tests' windows are often not in front: their notices stay in the window (the desktop
    // notifications are tested on their own, turned on there).
    Paths::settings().setValue("notifications/desktop", false);
    // Scheduling stays on (its default), but the tests' Automatic playback starts without the
    // 3 s countdown; the checks of the countdown set it themselves.
    Preferences::instance().setAutoCountdownSec(0);
    // Auto Resume stays off unless a check turns it on: the tests' windows come and go from the
    // front, and a pause in them must stay a pause.
    Preferences::instance().setAutoResume(false);
    if (app.arguments().contains("--bench")) {   // the dense-sheet timings alone
        testDenseSheets();
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // A new installation plays the original timing; the tests mostly exercise the Humanizer.
    if (!keepData) CHECK(Preferences::instance().originalTiming() && !Preferences::instance().originalTimingChosen());
    Preferences::instance().setOriginalTiming(false);
    CHECK(!Preferences::instance().originalTiming() && Preferences::instance().originalTimingChosen());

    // SHHH_TEST_ONLY=recording: only the recorder, folders and the new floaters/panel.
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("recording")) {
        testRecorderCore(tmp.path());
        testSheetsFolder(tmp.path());
        testRecordingUi(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // SHHH_TEST_ONLY=samples: the real recordings and PDFs in samples\ (or SHHH_SAMPLES), through
    // Audio Reader and Piano Sheet; SHHH_SAMPLES_ONLY=audio or pdf for one of them.
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("samples")) {
        if (qEnvironmentVariable("SHHH_SAMPLES_ONLY") != QLatin1String("pdf")) testSamplesAudio(tmp.path());
        if (qEnvironmentVariable("SHHH_SAMPLES_ONLY") != QLatin1String("audio")) testSamplesPdf(tmp.path());
        testSamplesPages(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // SHHH_TEST_ONLY=features: the features added together (FeatureTests.inc).
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("shots")) {   // pictures only (SHHH_SHOTS, SHHH_SHOTS_ONLY)
        testFeatureShots(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("features")) {
        testNoteAssistFeatures();
        testPlaybackModeFeatures();
        testSheetEditFeatures(tmp.path());
        testMidiTranscribeFeatures(tmp.path());
        testSheetTextFeatures();
        testVisualizerFeatures();
        testLayoutFeatures(tmp.path());
        testDesktopNotices();
        testAutoResume();
        testNaturalStrictness();
        testImprovementUi(tmp.path());
        testClippingAudit(tmp.path());
        testFeatureShots(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("natural")) {   // Natural playback and Note Assist
        testNatural();
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("improvements")) {   // Auto Resume, Natural, the interface, Glass
        testAutoResume();
        testNaturalStrictness();
        testImprovementUi(tmp.path());
        testClippingAudit(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // SHHH_TEST_ONLY=update: version 0.5.0 (UpdateTests.inc); SHHH_UPDATE_ONLY for one part of it.
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("update")) {
        testUpdate(tmp.path(), qEnvironmentVariable("SHHH_UPDATE_ONLY"));
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // SHHH_TEST_ONLY=readers: the Shhh Audio Engine and Synthesia Video Reader (ReaderTests.inc);
    // SHHH_UPDATE_ONLY for one part.
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("readers")) {
        testReaders(tmp.path(), qEnvironmentVariable("SHHH_UPDATE_ONLY"));
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // SHHH_TEST_ONLY=audio: only Audio Reader's tests.
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("audio")) {
        testAudioCore(tmp.path());
        testAudioUi(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    // SHHH_TEST_ONLY=transcribe: only Transcribe's tests (quick, while working on it).
    if (qEnvironmentVariable("SHHH_TEST_ONLY") == QLatin1String("transcribe")) {
        testTranscribeCore(tmp.path());
        testMeterRepair();
        testTranscribeEngine(tmp.path());
        testTranscribeUi(tmp.path());
        std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
        return g_failed ? 1 : 0;
    }
    testParser();
    testSyntax();
    testKeys();
    testProfiles();
    testStore(tmp.path());
    testLibrary(tmp.path());
    testServices(tmp.path());
    testDelayPatterns();
    testTiming();
    testSpeedAndLength();
    testDifficultyMisses();
    testNoteEdit();
    testHumanizerExtras();
    testCatalog(tmp.path());
    testConfigurations(tmp.path());
    testAnalysis();
    testPresets();
    testRepeaterPrefs();
    testHumanizerStore(tmp.path());
    testDelayStore(tmp.path());
    testMidi(tmp.path());
    testPlayback();
    testNatural();
    testTranscribeCore(tmp.path());
    testMeterRepair();
    testTranscribeEngine(tmp.path());
    testRecorderCore(tmp.path());
    testSheetsFolder(tmp.path());
    testAudioCore(tmp.path());
    testDenseSheets();
    testKeyMap();
    testBackgroundTarget();
    testSongQueue();
    testPianoKeyLight();
    testAppShortcuts();
    testSplash();
    testUi(tmp.path());
    testTranscribeUi(tmp.path());
    testRecordingUi(tmp.path());
    testAudioUi(tmp.path());
    testNoteAssistFeatures();
    testPlaybackModeFeatures();
    testSheetEditFeatures(tmp.path());
    testMidiTranscribeFeatures(tmp.path());
    testSheetTextFeatures();
    testVisualizerFeatures();
    testLayoutFeatures(tmp.path());
    testDesktopNotices();
    testAutoResume();
    testNaturalStrictness();
    testImprovementUi(tmp.path());
    testClippingAudit(tmp.path());
    testUpdate(tmp.path());
    testReaders(tmp.path());

    Autoplayer::instance().stop();
    std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
