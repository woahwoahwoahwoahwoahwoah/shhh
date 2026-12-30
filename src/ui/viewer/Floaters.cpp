#include "Floaters.h"
#include "ui/Pacer.h"
#include "SessionFloaters.h"
#include "ListeningFloater.h"
#include "FloatingViewer.h"
#include "PianoKeyboard.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Collections.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/SheetStore.h"
#include "core/library/SheetLibrary.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/FocusKeeper.h"
#include "ui/components/SessionBox.h"
#include "ui/library/LibraryList.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/Glass.h"

#include <QAbstractNativeEventFilter>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QPointer>
#include <QTimer>
#include <QCoreApplication>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QOperatingSystemVersion>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSizeGrip>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <memory>

#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

static constexpr UINT kStill = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
static bool topmost(HWND h) { return GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST; }
static QVector<HWND> frontToBack() {
    QVector<HWND> all;
    EnumWindows([](HWND h, LPARAM out) -> BOOL {
        reinterpret_cast<QVector<HWND>*>(out)->append(h);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&all));
    return all;
}
#endif

namespace {
constexpr int kMargin = 10;
constexpr int kGrip = 28;
constexpr int kRise = 12;
constexpr int kOpening = 200;

QString key(const QString& id, const char* name) { return QStringLiteral("floaters/%1/%2").arg(id, QString::fromLatin1(name)); }
}

namespace CaptureExclusion {
bool supported() {
#ifdef Q_OS_WIN
    return QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows10_2004;
#else
    return false;
#endif
}

QString unsupportedReason() {
#ifdef Q_OS_WIN
    return QStringLiteral("Needs Windows 10 (version 2004) or later. On this version, recordings would still show it.");
#else
    return QStringLiteral("Only possible on Windows.");
#endif
}

bool isExcluded(QWidget* window) {
#ifdef Q_OS_WIN
    if (!window || !window->windowHandle()) return false;
    DWORD affinity = 0;
    if (!GetWindowDisplayAffinity(HWND(window->winId()), &affinity)) return false;
    return affinity == WDA_EXCLUDEFROMCAPTURE;
#else
    Q_UNUSED(window);
    return false;
#endif
}

static QString systemMessage(unsigned long code) {
#ifdef Q_OS_WIN
    wchar_t* buf = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
    QString text = n && buf ? QString::fromWCharArray(buf, int(n)).trimmed() : QString();
    if (buf) LocalFree(buf);
    return text;
#else
    Q_UNUSED(code);
    return {};
#endif
}

void setOpaque(QWidget* window, bool opaque) {
    if (!window || window->testAttribute(Qt::WA_TranslucentBackground) != opaque) return;
    window->setAttribute(Qt::WA_TranslucentBackground, !opaque);
    if (opaque) window->setAttribute(Qt::WA_NoSystemBackground, false);
    QWindow* handle = window->windowHandle();
    if (!handle) return;
    const bool visible = window->isVisible();
    const QRect geometry = window->geometry();
    const double opacity = window->windowOpacity();
    if (visible) window->hide();
    QSurfaceFormat format = handle->format();
    format.setAlphaBufferSize(opaque ? -1 : 8);
    handle->setFormat(format);
    handle->destroy();
    if (visible) {
        window->setGeometry(geometry);
        window->show();
        window->setWindowOpacity(opacity < 0.99 ? opacity + 0.01 : 0.99);
        window->setWindowOpacity(opacity);
    }
}

bool isOpaque(const QWidget* window) { return window && !window->testAttribute(Qt::WA_TranslucentBackground); }

static void roundCorners(QWidget* window, bool round) {
#ifdef Q_OS_WIN
    if (!window->windowHandle()) return;
    const DWORD preference = round ? 2 : 0;
    DwmSetWindowAttribute(HWND(window->winId()), 33 , &preference, sizeof preference);
#else
    Q_UNUSED(window);
    Q_UNUSED(round);
#endif
}

bool apply(QWidget* window, bool exclude, QString* why) {
    if (!window) return false;
    if (!exclude) {
#ifdef Q_OS_WIN
        if (window->windowHandle()) SetWindowDisplayAffinity(HWND(window->winId()), WDA_NONE);
#endif
        setOpaque(window, false);
        roundCorners(window, false);
        return true;
    }
    if (!supported()) {
        if (why) *why = unsupportedReason();
        return false;
    }
#ifdef Q_OS_WIN
    setOpaque(window, true);
    if (!window->windowHandle()) return false;
    roundCorners(window, true);
    const HWND hwnd = HWND(window->winId());
    if (!SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)) {
        const DWORD code = GetLastError();
        if (why) *why = QStringLiteral("Windows didn't allow it for this window (error %1: %2), so recordings may still show it.")
                            .arg(code).arg(systemMessage(code));
        return false;
    }
    if (!isExcluded(window)) {
        if (why) *why = QStringLiteral("Windows accepted it but still shows this window to capture (it needs desktop composition), "
                                       "so recordings may still show it.");
        return false;
    }
    return true;
#else
    if (why) *why = unsupportedReason();
    return false;
#endif
}
}

namespace {
bool matches(const SheetEntry& e, const QString& q) {
    if (q.isEmpty()) return true;
    if (e.name.contains(q, Qt::CaseInsensitive) || e.author.contains(q, Qt::CaseInsensitive)) return true;
    for (const QString& t : e.tags) if (t.contains(q, Qt::CaseInsensitive)) return true;
    return false;
}

QString sheetLine(const SheetEntry& e) {
    QStringList parts;
    if (e.id == Autoplayer::instance().sheetId()) parts << QStringLiteral("Loaded");
    if (!e.author.isEmpty()) parts << e.author;
    parts << Library::noteCount(e);
    return parts.join(QStringLiteral(" · "));
}

class NextNoteView : public QWidget {
public:
    NextNoteView() {
        setObjectName("nextNoteView");
        setMinimumSize(160, 70);
        auto& ap = Autoplayer::instance();
        for (auto sig : {&Autoplayer::sheetChanged, &Autoplayer::planChanged, &Autoplayer::loopChanged})
            connect(&ap, sig, this, qOverload<>(&QWidget::update));
        Pacer::onNotes(this, [this] { update(); });
        connect(&ap, &Autoplayer::stateChanged, this, qOverload<>(&QWidget::update));
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }
    QString shownText() const {
        const auto& ap = Autoplayer::instance();
        const int i = nextIndex();
        return i >= 0 ? ap.sheet().events[i].display() : QString();
    }
protected:
    int nextIndex() const {
        const auto& ap = Autoplayer::instance();
        if (!ap.total() || ap.state() == Autoplayer::State::Finished) return -1;
        return std::clamp(ap.position(), 0, ap.total() - 1);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        const int i = nextIndex();
        const QRectF r = rect();
        if (i < 0) {
            p.setFont(uiFont(13, QFont::Medium));
            p.setPen(t.text3);
            p.drawText(r, Qt::AlignCenter, ap.total() ? QStringLiteral("Played to the end") : QStringLiteral("No sheet loaded"));
            return;
        }
        const QString text = ap.sheet().events[i].display();
        const double big = std::clamp(r.height() * 0.42, 18.0, 96.0);
        QFont f = sheetFont(int(big));
        f.setWeight(QFont::DemiBold);
        p.setFont(uiFont(12, QFont::Medium));
        p.setPen(t.text2);
        p.drawText(QRectF(4, 1, r.width() * 0.6, 18), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Note %1 of %2").arg(i + 1).arg(ap.total()));
        const double upcomingW = r.width() >= 260 ? r.width() * 0.34 : 0;
        const QRectF main(4, 18, r.width() - upcomingW - 8, r.height() - 40);
        p.setFont(f);
        p.setPen(t.accent);
        p.drawText(main, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(text, Qt::ElideRight, int(main.width())));
        QStringList names;
        for (const auto& st : ap.sheet().events[i].steps)
            for (QChar c : st.keys) names << Notation::noteName(Notation::pitchOf(c));
        p.setFont(uiFont(11));
        p.setPen(t.text2);
        p.drawText(QRectF(4, r.height() - 20, r.width() - upcomingW - 8, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(p.font()).elidedText(names.join(QStringLiteral("  ")), Qt::ElideRight, int(r.width() - upcomingW - 8)));
        if (upcomingW > 0) {
            const double x = r.width() - upcomingW;
            p.fillRect(QRectF(x - 14, 2, 1, r.height() - 4), t.border);
            p.setFont(uiFont(12, QFont::Medium));
            p.setPen(t.text2);
            p.drawText(QRectF(x, 1, upcomingW, 18), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Then"));
            QFont small = sheetFont(int(std::clamp(r.height() * 0.17, 12.0, 26.0)));
            p.setFont(small);
            const double lineH = QFontMetricsF(small).height() + 2;
            double y = 20;
            for (int k = i + 1; k < std::min(ap.total(), i + 4) && y + lineH <= r.height(); ++k) {
                p.setPen(k == i + 1 ? t.text : t.text3);
                p.drawText(QRectF(x, y, upcomingW, lineH), Qt::AlignLeft | Qt::AlignVCenter,
                           QFontMetrics(small).elidedText(ap.sheet().events[k].display(), Qt::ElideRight, int(upcomingW)));
                y += lineH;
            }
        }
    }
};

void buildNextNote(FloaterWindow*, QVBoxLayout* body) {
    body->addWidget(new NextNoteView, 1);
}

void buildSession(FloaterWindow* w, QVBoxLayout* body) {
    body->addWidget(new SessionBox(true, w), 1);
    const auto name = [w] { w->setTitleDetail(Autoplayer::instance().sheetName()); };
    QObject::connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, w, name);
    name();
}

void buildPitch(FloaterWindow* w, QVBoxLayout* body) {
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(6);
    struct Row { const char* name; int min, max; std::function<int()> get; std::function<void(int)> set; const char* unit; };
    const Row rows[] = {
        {"Transpose", Preferences::kTransposeMin, Preferences::kTransposeMax, [] { return Preferences::instance().transpose(); },
         [](int v) { Preferences::instance().setTranspose(v); }, "semitones"},
        {"Octave", Preferences::kOctaveMin, Preferences::kOctaveMax, [] { return Preferences::instance().octave(); },
         [](int v) { Preferences::instance().setOctave(v); }, "octaves"},
    };
    QVector<std::function<void()>> syncs;
    int r = 0;
    for (const Row& row : rows) {
        grid->addWidget(makeLabel(row.name, 12, QFont::Medium, "2"), r, 0);
        auto* minus = new IconButton("minus", QStringLiteral("%1 down").arg(row.name), 26, 14);
        auto* value = makeLabel("", 16, QFont::DemiBold);
        value->setObjectName(QStringLiteral("floater%1Value").arg(row.name));
        value->setAlignment(Qt::AlignCenter);
        value->setMinimumWidth(44);
        auto* plus = new IconButton("plus", QStringLiteral("%1 up").arg(row.name), 26, 14);
        for (auto* b : {minus, plus}) b->setFocusPolicy(Qt::NoFocus);
        const auto get = row.get;
        const auto set = row.set;
        const int lo = row.min, hi = row.max;
        QObject::connect(minus, &QAbstractButton::clicked, w, [get, set, lo] { if (get() > lo) set(get() - 1); });
        QObject::connect(plus, &QAbstractButton::clicked, w, [get, set, hi] { if (get() < hi) set(get() + 1); });
        grid->addWidget(minus, r, 1);
        grid->addWidget(value, r, 2);
        grid->addWidget(plus, r, 3);
        const QString unit = QString::fromLatin1(row.unit);
        syncs << [get, value, minus, plus, lo, hi, unit] {
            const int v = get();
            value->setText(v > 0 ? QStringLiteral("+%1").arg(v) : QString::number(v));
            value->setToolTip(QStringLiteral("%1 %2").arg(v).arg(unit));
            minus->setEnabled(v > lo);
            plus->setEnabled(v < hi);
        };
        ++r;
    }
    grid->setColumnStretch(0, 1);
    body->addLayout(grid);
    auto* foot = new QHBoxLayout;
    auto* note = makeLabel("", 11, QFont::Normal, "3", true);
    note->setObjectName("floaterPitchNote");
    foot->addWidget(note, 1);
    auto* reset = new Button("Reset", "undo", Button::Ghost, true);
    reset->setFocusPolicy(Qt::NoFocus);
    QObject::connect(reset, &QAbstractButton::clicked, w, [] {
        Preferences::instance().setTranspose(0);
        Preferences::instance().setOctave(0);
    });
    foot->addWidget(reset, 0, Qt::AlignTop);
    body->addLayout(foot);
    body->addStretch(1);
    auto sync = [syncs, note, reset] {
        for (const auto& s : syncs) s();
        const auto& ap = Autoplayer::instance();
        const auto& p = Preferences::instance();
        reset->setEnabled(p.transpose() || p.octave());
        note->setText(ap.droppedNotes() ? QStringLiteral("%1 key%2 out of range are left out").arg(ap.droppedNotes()).arg(ap.droppedNotes() == 1 ? "" : "s")
                      : ap.foldedNotes() ? QStringLiteral("%1 key%2 moved by octaves into range").arg(ap.foldedNotes()).arg(ap.foldedNotes() == 1 ? "" : "s")
                                         : QStringLiteral("Applies from the next note, everywhere."));
    };
    sync();
    QObject::connect(&Preferences::instance(), &Preferences::changed, w, sync);
    QObject::connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, w, sync);
}

class TitleSwitch : public Interactive {
public:
    TitleSwitch(const QString& text, bool on, QWidget* parent = nullptr) : Interactive(parent) {
        setText(text);
        setAccessibleName(text);
        setCheckable(true);
        setChecked(on);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(QFontMetrics(face()).horizontalAdvance(text) + 16, 20);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        roundRect(p, r, Corner::Thumb, isChecked() ? withAlpha(t.accent, 0.20) : withAlpha(t.hover, 0.75 * m_hover),
                  isChecked() ? withAlpha(t.accent, 0.65) : t.border);
        p.setFont(face());
        p.setPen(isChecked() ? t.text : mix(t.text3, t.text2, m_hover));
        p.drawText(rect(), Qt::AlignCenter, text());
    }
private:
    static QFont face() { return uiFont(11, QFont::DemiBold); }
};

TitleSwitch* midiOnlySwitch(FloaterWindow* w, const QString& tip) {
    const QString id = w->instanceId();
    auto* only = new TitleSwitch(QStringLiteral("MIDI Only"), Paths::settings().value(key(id, "midiOnly"), false).toBool());
    only->setObjectName("floaterMidiOnly");
    only->setToolTip(tip);
    QObject::connect(only, &QAbstractButton::toggled, w, [id](bool on) { Paths::settings().setValue(key(id, "midiOnly"), on); });
    w->addTitleWidget(only);
    return only;
}

class DropCatcher : public QObject {
public:
    DropCatcher(QWidget* target, QWidget* hint) : QObject(target), m_target(target), m_hint(hint) {
        target->setAcceptDrops(true);
        target->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        if (o != m_target) return false;
        switch (e->type()) {
        case QEvent::DragEnter: {
            auto* d = static_cast<QDragEnterEvent*>(e);
            if (!Library::hasDropPlayable(d->mimeData())) return false;
            d->acceptProposedAction();
            m_hint->show();
            return true;
        }
        case QEvent::DragMove:
            static_cast<QDragMoveEvent*>(e)->acceptProposedAction();
            return true;
        case QEvent::DragLeave:
            m_hint->hide();
            return true;
        case QEvent::Drop: {
            auto* d = static_cast<QDropEvent*>(e);
            m_hint->hide();
            const QStringList paths = Library::dropPaths(d->mimeData());
            if (paths.isEmpty()) return false;
            d->acceptProposedAction();
            QPointer<QWidget> target = m_target;
            QTimer::singleShot(0, [target, paths] { if (target) Library::importAndLoad(paths, target); });
            return true;
        }
        default:
            return false;
        }
    }
private:
    QWidget* m_target;
    QWidget* m_hint;
};

void buildSheets(FloaterWindow* w, QVBoxLayout* body) {
    const QString id = w->instanceId();
    auto* search = searchField("Search your sheets", "floaterSheetSearch");
    search->setText(Paths::settings().value(key(id, "search")).toString());
    body->addWidget(search);
    auto* dropHint = makeLabel("Drop a MIDI (.mid, .midi) or text (.txt) file to import it and load it", 12, QFont::Medium, "1", true);
    dropHint->setObjectName("floaterDropHint");
    dropHint->setAlignment(Qt::AlignCenter);
    dropHint->setContentsMargins(6, 6, 6, 6);
    dropHint->hide();
    body->addWidget(dropHint);
    search->setAcceptDrops(false);
    new DropCatcher(w, dropHint);
    QVBoxLayout* list = nullptr;
    body->addWidget(listArea(&list), 1);
    auto* midiOnly = midiOnlySwitch(w, QStringLiteral("Show only your sheets with MIDI data: imported from a MIDI file, or made by a transcriber"));
    auto rebuild = [w, list, search, midiOnly] {
        Library::clearLayout(list);
        const QString q = search->text().trimmed();
        QVector<SheetEntry> all = SheetStore::instance().all();
        std::stable_sort(all.begin(), all.end(), [](const SheetEntry& a, const SheetEntry& b) {
            const QDateTime x = a.lastOpened.isValid() ? a.lastOpened : a.modified, y = b.lastOpened.isValid() ? b.lastOpened : b.modified;
            return x > y;
        });
        int shown = 0;
        for (const SheetEntry& e : all) {
            if (!matches(e, q) || (midiOnly->isChecked() && e.timing.isEmpty())) continue;
            if (++shown > 300) break;
            auto* row = new PickRow(e.favorite ? "star-filled" : "sheets", e.name, sheetLine(e), e.id == Autoplayer::instance().sheetId());
            row->setObjectName("floaterSheet-" + e.id);
            row->setToolTip(QStringLiteral("Load “%1” into the Autoplayer").arg(e.name));
            const QString sid = e.id;
            QObject::connect(row, &QAbstractButton::clicked, w, [w, sid] { Library::loadIntoAutoplayer(sid, w, false); });
            list->addWidget(row);
        }
        if (!shown) list->addWidget(makeLabel(!q.isEmpty() ? QStringLiteral("No sheet matches “%1”.").arg(q)
                                              : midiOnly->isChecked() ? QStringLiteral("No sheets with MIDI data yet.") : QStringLiteral("No sheets yet."),
                                              12, QFont::Normal, "3", true));
        list->addStretch(1);
    };
    rebuild();
    QObject::connect(search, &QLineEdit::textChanged, w, [rebuild, id](const QString& t) {
        Paths::settings().setValue(key(id, "search"), t);
        rebuild();
    });
    QObject::connect(midiOnly, &QAbstractButton::toggled, w, rebuild);
    QObject::connect(&SheetStore::instance(), &SheetStore::changed, w, rebuild);
    QObject::connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, w, rebuild);
}

void buildLibrary(FloaterWindow* w, QVBoxLayout* body) {
    LibraryList::Setup setup;
    setup.prefix = QStringLiteral("floaterLibrary");
    setup.settings = QStringLiteral("floaters/%1/").arg(w->instanceId());
    setup.midiOnly = midiOnlySwitch(w, QStringLiteral("Show only the library's MIDI sheets"));
    setup.showCard = [](const QString& card) {
        emit Bus::instance().showMainWindow();
        emit Bus::instance().openLibraryCard(card);
    };
    setup.unread = [] { emit Bus::instance().showMainWindow(); navigateTo("library"); };
    auto* list = new LibraryList(setup);
    list->layout()->setSpacing(body->spacing());
    body->addWidget(list, 1);
}

void buildPiano(FloaterWindow* w, QVBoxLayout* body) {
    auto* piano = new PianoKeyboard;
    piano->setObjectName("floaterPiano");
    piano->setFill(true);
    QSettings& s = Paths::settings();
    piano->setStyleChoice(PianoLook::styleFrom(s.value(key(w->instanceId(), "pianoStyle"), s.value(QStringLiteral("piano/floaterStyle"))).toString()));
    body->addWidget(piano, 1);
}

void pickPianoStyle(FloaterWindow* w, PianoKeyboard* piano, int style) {
    const QString kept = style < 0 ? QStringLiteral("same") : PianoLook::styleKey(style);
    Paths::settings().setValue(key(w->instanceId(), "pianoStyle"), kept);
    Paths::settings().setValue(QStringLiteral("piano/floaterStyle"), kept);
    piano->setStyleChoice(style);
}

void buildCollections(FloaterWindow* w, QVBoxLayout* body) {
    const QString id = w->instanceId();
    auto* search = searchField("Search collections and sheets", "floaterCollectionSearch");
    search->setText(Paths::settings().value(key(id, "search")).toString());
    body->addWidget(search);
    QVBoxLayout* list = nullptr;
    body->addWidget(listArea(&list), 1);
    auto open = std::make_shared<QSet<QString>>();
    for (const QString& c : Paths::settings().value(key(id, "open")).toStringList()) open->insert(c);
    auto rebuild = std::make_shared<std::function<void()>>();
    *rebuild = [w, list, search, open, rebuild, id] {
        Library::clearLayout(list);
        const QString q = search->text().trimmed();
        int shown = 0;
        for (const Collection& c : CollectionStore::instance().all()) {
            const bool nameMatch = q.isEmpty() || c.name.contains(q, Qt::CaseInsensitive);
            QVector<const SheetEntry*> sheets;
            for (const QString& sid : c.sheetIds)
                if (const SheetEntry* e = SheetStore::instance().find(sid); e && (nameMatch || matches(*e, q))) sheets << e;
            if (!nameMatch && sheets.isEmpty()) continue;
            ++shown;
            const bool expanded = !q.isEmpty() || open->contains(c.id);
            auto* head = new PickRow(expanded ? "chevron-down" : "chevron-right", c.name,
                                     QStringLiteral("%1 sheet%2").arg(c.sheetIds.size()).arg(c.sheetIds.size() == 1 ? "" : "s"), true);
            head->setObjectName("floaterCollection-" + c.id);
            const QString cid = c.id;
            QObject::connect(head, &QAbstractButton::clicked, w, [open, cid, rebuild, id] {
                if (open->contains(cid)) open->remove(cid); else open->insert(cid);
                Paths::settings().setValue(key(id, "open"), QStringList(open->begin(), open->end()));
                QTimer::singleShot(0, [rebuild] { (*rebuild)(); });
            });
            list->addWidget(head);
            if (!expanded) continue;
            if (sheets.isEmpty()) {
                auto* none = makeLabel("No sheets in it yet.", 11, QFont::Normal, "3");
                none->setContentsMargins(32, 2, 0, 6);
                list->addWidget(none);
            }
            for (const SheetEntry* e : sheets) {
                auto* row = new PickRow(e->favorite ? "star-filled" : "sheets", e->name, sheetLine(*e), e->id == Autoplayer::instance().sheetId());
                row->setObjectName("floaterCollectionSheet-" + e->id);
                row->setContentsMargins(18, 0, 0, 0);
                row->setToolTip(QStringLiteral("Load “%1” into the Autoplayer").arg(e->name));
                const QString sid = e->id;
                QObject::connect(row, &QAbstractButton::clicked, w, [w, sid] { Library::loadIntoAutoplayer(sid, w, false); });
                auto* indent = new QHBoxLayout;
                indent->setContentsMargins(18, 0, 0, 0);
                indent->addWidget(row);
                list->addLayout(indent);
            }
        }
        if (!shown) list->addWidget(makeLabel(q.isEmpty() ? QStringLiteral("No collections yet.") : QStringLiteral("Nothing matches “%1”.").arg(q),
                                              12, QFont::Normal, "3", true));
        list->addStretch(1);
    };
    (*rebuild)();
    QObject::connect(search, &QLineEdit::textChanged, w, [rebuild, id](const QString& t) {
        Paths::settings().setValue(key(id, "search"), t);
        (*rebuild)();
    });
    QObject::connect(&CollectionStore::instance(), &CollectionStore::changed, w, [rebuild] { (*rebuild)(); });
    QObject::connect(&SheetStore::instance(), &SheetStore::changed, w, [rebuild] { (*rebuild)(); });
    QObject::connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, w, [rebuild] { (*rebuild)(); });
}
}

FloaterWindow::FloaterWindow(const FloaterKind& kind, const QString& instanceId, int number)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint), m_kind(kind), m_id(instanceId), m_number(number) {
    setProperty("shhhFloater", true);
    if (kind.classic) setProperty("plainControls", true);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName("floater-" + kind.id);
    setWindowTitle(QStringLiteral("shhh - %1").arg(title()));
    setMinimumSize(200, 110);
    QSettings& s = Paths::settings();
    m_onTop = s.value(key(m_id, "onTop"), true).toBool();
    m_opacity = std::clamp(s.value(key(m_id, "opacity"), 1.0).toDouble(), 0.3, 1.0);
    m_hideCapture = s.value(key(m_id, "hideFromCapture"), FloaterManager::instance().hideNewFromCapture()).toBool();

    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(kMargin + 6, kMargin, kMargin + 6, kMargin + 6);
    v->setSpacing(6);
    m_grip = new QWidget;
    m_grip->setFixedHeight(kGrip);
    m_grip->setCursor(Qt::SizeAllCursor);
    auto* gh = new QHBoxLayout(m_grip);
    m_titleRow = gh;
    gh->setContentsMargins(2, 0, 0, 0);
    gh->setSpacing(6);
    gh->addWidget(new IconView(kind.icon, 14, "2"));
    m_titleLabel = makeLabel(title(), 12, QFont::DemiBold);
    m_titleLabel->setMinimumWidth(30);
    gh->addWidget(m_titleLabel);
    m_detail = new ElidedLabel;
    m_detail->setObjectName("floaterDetail");
    m_detail->setElideMode(Qt::ElideRight);
    m_detail->setFont(uiFont(12));
    m_detail->setProperty("tone", "3");
    m_detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_detail->hide();
    gh->addWidget(m_detail, 1);
    m_captureMark = new IconView("shield", 13, "2");
    m_captureMark->setToolTip("Hidden from screen capture");
    gh->addWidget(m_captureMark);
    auto add = [&](const QString& icon, const QString& tip, std::function<void()> fn, const char* name) {
        auto* b = new IconButton(icon, tip, 22, 13);
        b->setObjectName(name);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QAbstractButton::clicked, this, std::move(fn));
        gh->addWidget(b);
    };
    add("more", "Floater options", [this] { showMenu(QCursor::pos()); }, "floaterMenu");
    add("x", "Close this floater", [this] { close(); }, "floaterClose");
    v->addWidget(m_grip);
    auto* host = new QWidget;
    m_body = new QVBoxLayout(host);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(6);
    v->addWidget(host, 1);
    m_sizeGrip = new QSizeGrip(this);
    m_sizeGrip->resize(14, 14);
    m_save.setSingleShot(true);
    m_save.setInterval(400);
    connect(&m_save, &QTimer::timeout, this, &FloaterWindow::saveState);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    m_opening = new Tween(this, [this](double t) { rise(t); }, kOpening);
    connect(m_opening, &Tween::finished, this, &FloaterWindow::settle);
    if (kind.build) kind.build(this, m_body);
    applyFlags();
    if (kind.takesFocus) new FocusKeeper(this);
    setWindowOpacity(m_opacity);
    m_captureMark->setVisible(false);
    if (!kind.resizable && kind.size.isValid()) {
        setMinimumSize(kind.size);
        setFixedSize(kind.size);
        m_sizeGrip->hide();
    }
}

void FloaterWindow::addTitleWidget(QWidget* w) { m_titleRow->insertWidget(m_titleRow->count() - 2, w); }

QString FloaterWindow::settingKey(const QString& instanceId, const char* name) { return key(instanceId, name); }

void FloaterWindow::setTitleDetail(const QString& text) {
    m_detail->setFullText(text);
    m_detail->setVisible(!text.isEmpty());
}

void FloaterWindow::setLocked(bool on) {
    m_locked = on;
    m_grip->setCursor(on ? Qt::ArrowCursor : Qt::SizeAllCursor);
    m_sizeGrip->setVisible(!on && (m_kind.resizable || !m_kind.size.isValid()));
    if (on) m_dragging = false;
}

void FloaterWindow::setClickThrough(bool on) {
    if (on == m_clickThrough) return;
    m_clickThrough = on;
    applyFlags();
}

QString FloaterWindow::title() const { return m_number > 1 ? QStringLiteral("%1 %2").arg(m_kind.title).arg(m_number) : m_kind.title; }

void FloaterWindow::applyFlags() {
    Qt::WindowFlags f = Qt::Tool | Qt::FramelessWindowHint;
    if (!m_kind.takesFocus && !m_takesKeyboard) f |= Qt::WindowDoesNotAcceptFocus;
    if (m_onTop) f |= Qt::WindowStaysOnTopHint;
    if (m_clickThrough) f |= Qt::WindowTransparentForInput;
    if (windowFlags() == f) return;
    settle();
    const bool visible = isVisible();
    const QRect g = geometry();
    setWindowFlags(f);
    if (visible) {
        setGeometry(g);
        show();
    }
}

void FloaterWindow::applyCapture() {
    if (!windowHandle()) return;
    QString why;
    m_captureApplied = m_hideCapture && CaptureExclusion::apply(this, true, &why);
    if (!m_hideCapture) CaptureExclusion::apply(this, false);
    m_captureNote = !m_hideCapture ? QString() : m_captureApplied ? QStringLiteral("Hidden from screen capture and recording") : why;
    m_captureMark->setVisible(m_captureApplied);
    m_captureMark->setToolTip(m_captureNote);
}

void FloaterWindow::setOnTop(bool on) {
    if (on == m_onTop) return;
    m_onTop = on;
    applyFlags();
    saveState();
}

void FloaterWindow::setOpacityLevel(double v) {
    settle();
    m_opacity = std::clamp(v, 0.3, 1.0);
    setWindowOpacity(m_opacity);
    saveState();
}

void FloaterWindow::setHideFromCapture(bool on, bool quiet) {
    m_hideCapture = on;
    applyCapture();
    saveState();
    if (quiet) return;
    if (on && !m_captureApplied) notifyInfo(QStringLiteral("“%1” can't be hidden from capture: %2").arg(title(), m_captureNote), "shield");
    else toast(on ? QStringLiteral("“%1” is hidden from screen capture").arg(title()) : QStringLiteral("“%1” shows in screen capture again").arg(title()), "shield");
}

void FloaterWindow::saveState() const {
    QSettings& s = Paths::settings();
    s.setValue(key(m_id, "geometry"), restingPlace());
    s.setValue(key(m_id, "onTop"), m_onTop);
    s.setValue(key(m_id, "opacity"), m_opacity);
    s.setValue(key(m_id, "hideFromCapture"), m_hideCapture);
}

QRect FloaterWindow::freePlace(const QSize& size) const {
    QScreen* screen = QGuiApplication::primaryScreen();
    const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    QVector<QRect> taken;
    for (FloaterWindow* f : FloaterManager::instance().openFloaters())
        if (f != this && f->isVisible()) taken << f->restingPlace();
    QPoint at(area.right() - size.width() - 16, area.top() + 16);
    for (int step = 0; step < 24; ++step) {
        const QRect r(at, size);
        const bool clash = std::any_of(taken.begin(), taken.end(), [&](const QRect& t) {
            return std::abs(t.left() - r.left()) < 28 && std::abs(t.top() - r.top()) < 28;
        });
        if (!clash && area.contains(r)) return r;
        at += QPoint(-32, 40);
        if (at.y() + size.height() > area.bottom()) at = QPoint(at.x() - size.width() / 2, area.top() + 16);
        if (at.x() < area.left()) at.setX(area.left() + 16);
    }
    return QRect(at, size).intersected(area);
}

void FloaterWindow::present() {
    if (!isVisible()) {
        const QRect saved = Paths::settings().value(key(m_id, "geometry")).toRect();
        bool onScreen = false;
        for (QScreen* sc : QGuiApplication::screens()) onScreen |= saved.isValid() && sc->availableGeometry().intersects(saved);
        QRect place = onScreen ? saved : freePlace(m_preferred.isValid() ? m_preferred : m_kind.size.isValid() ? m_kind.size : QSize(320, 220));
        if (!m_kind.resizable && m_kind.size.isValid()) place.setSize(m_kind.size);
        setGeometry(place);
        if (Theme::motion()) {
            m_rest = place.topLeft();
            m_drop = kRise;
            m_rising = m_waiting = true;
            rise(0);
            QTimer::singleShot(kOpening, this, &FloaterWindow::startOpening);
        }
    }
    show();
    raise();
}

void FloaterWindow::startOpening() {
    if (!m_waiting || !isVisible()) return;
    m_waiting = false;
    m_opening->to(0.0, 1.0);
}

void FloaterWindow::rise(double t) {
    if (!m_rising) return;
    setWindowOpacity(m_opacity * t);
    move(m_rest + QPoint(0, qRound(m_drop * (1.0 - t))));
}

void FloaterWindow::settle() {
    if (!m_rising) return;
    m_rising = m_waiting = false;
    m_opening->stop();
    move(m_rest);
    setWindowOpacity(m_opacity);
}

QRect FloaterWindow::restingPlace() const { return m_rising ? QRect(m_rest, size()) : geometry(); }

void FloaterWindow::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    applyCapture();
    QMetaObject::invokeMethod(&FloaterManager::instance(), &FloaterManager::restack, Qt::QueuedConnection);
}

void FloaterWindow::paintEvent(QPaintEvent*) {
    if (m_waiting) QTimer::singleShot(0, this, &FloaterWindow::startOpening);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    if (CaptureExclusion::isOpaque(this)) {
        Glass::instance().paint(p, this, rect(), 0, t.menu, QColor(), Glass::Layer::Floating);
        p.setPen(t.borderStrong);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
        
        return;
    }
    const QRectF body = QRectF(rect()).adjusted(kMargin, kMargin / 2.0, -kMargin, -kMargin);
    const double corner = cornerFor(this, Corner::Popover, 12);
    p.setPen(Qt::NoPen);
    for (int i = kMargin; i > 0; i -= 2) {
        p.setBrush(withAlpha(Qt::black, t.dark ? 0.05 : 0.02));
        p.drawRoundedRect(body.adjusted(-i / 2.0, 0, i / 2.0, i), corner + i / 2.0, corner + i / 2.0);
    }
    Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), corner, t.menu, t.borderStrong, Glass::Layer::Floating);
}

void FloaterWindow::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && !m_locked && m_grip->geometry().contains(e->position().toPoint())) {
        settle();
        m_dragging = true;
        m_dragOffset = e->globalPosition().toPoint() - frameGeometry().topLeft();
    }
}

void FloaterWindow::mouseMoveEvent(QMouseEvent* e) {
    if (m_dragging) move(e->globalPosition().toPoint() - m_dragOffset);
}

void FloaterWindow::mouseReleaseEvent(QMouseEvent*) {
    if (!m_dragging) return;
    m_dragging = false;
    QScreen* screen = QGuiApplication::screenAt(geometry().center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect area = screen->availableGeometry();
    QRect r = geometry();
    constexpr int snap = 18;
    if (std::abs(r.left() - area.left()) < snap) r.moveLeft(area.left());
    if (std::abs(r.right() - area.right()) < snap) r.moveRight(area.right());
    if (std::abs(r.top() - area.top()) < snap) r.moveTop(area.top());
    if (std::abs(r.bottom() - area.bottom()) < snap) r.moveBottom(area.bottom());
    r.moveTop(std::clamp(r.top(), area.top(), area.bottom() - kGrip - kMargin));
    r.moveLeft(std::clamp(r.left(), area.left() - r.width() + 80, area.right() - 80));
    setGeometry(r);
}

void FloaterWindow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    m_sizeGrip->move(width() - m_sizeGrip->width() - kMargin - 2, height() - m_sizeGrip->height() - kMargin - 2);
    m_sizeGrip->raise();
    if (isVisible()) m_save.start();
}

void FloaterWindow::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    if (!e->spontaneous() && !m_waiting) settle();
}

void FloaterWindow::moveEvent(QMoveEvent* e) {
    QWidget::moveEvent(e);
    if (m_rising) {
        const QPoint off = pos() - m_rest;
        if (off.x() == 0 && off.y() >= 0 && off.y() <= m_drop) return;
        m_rest = pos();
        m_drop = 0;
    }
    if (isVisible()) m_save.start();
}

void FloaterWindow::contextMenuEvent(QContextMenuEvent* e) { showMenu(e->globalPos()); }

void FloaterWindow::showMenu(const QPoint& globalPos) {
    Menu m(this);
    m.add("Always on top", m_onTop ? "check" : QString(), {}, [this] { setOnTop(!m_onTop); }, false, true);
    auto* op = new Menu(&m);
    op->setTitle("Opacity");
    for (int pct : {100, 90, 75, 60, 45})
        op->add(QStringLiteral("%1%").arg(pct), qRound(m_opacity * 100) == pct ? "check" : QString(), {}, [this, pct] { setOpacityLevel(pct / 100.0); }, false, true);
    m.addMenu(op);
    QAction* capture = m.add("Hide from screen capture", m_hideCapture ? "check" : QString(), {}, [this] { setHideFromCapture(!m_hideCapture); }, false, true);
    if (!CaptureExclusion::supported()) {
        capture->setEnabled(false);
        capture->setToolTip(CaptureExclusion::unsupportedReason());
    }
    if (m_hideCapture && !m_captureNote.isEmpty()) m.addCaption(m_captureNote);
    if (auto* piano = findChild<PianoKeyboard*>(QStringLiteral("floaterPiano"))) {
        auto* style = new Menu(&m);
        style->setTitle("Style");
        style->add("Same as the Piano Visualizer", piano->styleChoice() < 0 ? "check" : QString(), {}, [this, piano] { pickPianoStyle(this, piano, -1); }, false, true);
        style->addSeparator();
        const QStringList styles = PianoLook::styleNames();
        for (int i = 0; i < styles.size(); ++i)
            style->add(styles[i], piano->styleChoice() == i ? "check" : QString(), {}, [this, piano, i] { pickPianoStyle(this, piano, i); }, false, true);
        m.addMenu(style);
        auto* motion = new Menu(&m);
        motion->setTitle("Direction");
        const QStringList names{QStringLiteral("Notes fall down"), QStringLiteral("Notes rise up")};
        for (int i = 0; i < names.size(); ++i)
            motion->add(names[i], piano->look().motion == i ? "check" : QString(), {}, [piano, i] {
                PianoLook l = piano->look();
                l.motion = i;
                PianoLooks::instance().set(l);
            }, false, true);
        m.addMenu(motion);
        m.add("Look…", "faders", {}, [] {
            emit Bus::instance().showMainWindow();
            emit Bus::instance().openPianoLook();
        });
    }
    if (m_kind.options) {
        m.addSeparator();
        m_kind.options(this, m);
    }
    m.addSeparator();
    const QString kindId = m_kind.id;
    m.add(QStringLiteral("Another %1 floater").arg(m_kind.title), "plus", {}, [kindId] { FloaterManager::instance().open(kindId); });
    m.add("Close", "x", {}, [this] { close(); });
    m.exec(globalPos);
}

void FloaterWindow::setTakesKeyboard(bool on) {
    if (on == m_takesKeyboard) return;
    m_takesKeyboard = on;
    applyFlags();
    if (on && isVisible()) {
        raise();
        activateWindow();
    }
}

void FloaterWindow::closeEvent(QCloseEvent* e) {
    if (canClose && !canClose()) { e->ignore(); return; }
    Paths::settings().remove(QStringLiteral("floaters/%1").arg(m_id));
    emit closed(m_id);
    e->accept();
}

FloaterManager& FloaterManager::instance() {
    static FloaterManager m;
    return m;
}

namespace {
constexpr int kHotkeyId = 0x5A11;

class HotkeyFilter : public QObject, public QAbstractNativeEventFilter {
public:
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override {
#ifdef Q_OS_WIN
        if (type != "windows_generic_MSG") return false;
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_HOTKEY && msg->wParam == kHotkeyId) {
            QTimer::singleShot(0, [] { FloaterManager::instance().toggleAll(); });
            return true;
        }
#else
        Q_UNUSED(type);
        Q_UNUSED(message);
#endif
        return false;
    }
};

#ifdef Q_OS_WIN
UINT virtualKey(int key) {
    if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9)) return UINT(key);
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24) return UINT(VK_F1 + (key - Qt::Key_F1));
    switch (key) {
    case Qt::Key_Space: return VK_SPACE;
    case Qt::Key_Insert: return VK_INSERT;
    case Qt::Key_Delete: return VK_DELETE;
    case Qt::Key_Home: return VK_HOME;
    case Qt::Key_End: return VK_END;
    case Qt::Key_PageUp: return VK_PRIOR;
    case Qt::Key_PageDown: return VK_NEXT;
    case Qt::Key_Pause: return VK_PAUSE;
    case Qt::Key_ScrollLock: return VK_SCROLL;
    default: return 0;
    }
}
#endif
}

namespace FloaterPopups {
namespace {
class Filter : public QObject {
public:
    using QObject::QObject;
protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() != QEvent::Show || !o->isWidgetType()) return false;
        auto* w = static_cast<QWidget*>(o);
        if (!w->isWindow() || w->windowType() == Qt::Popup || w->windowType() == Qt::ToolTip || !floaterOf(w)) return false;
        if (w->property("shhhFloater").toBool()) return false;
        place(w);
        QPointer<QWidget> guard(w);
        QMetaObject::invokeMethod(w, [guard] { if (guard && guard->isVisible()) place(guard); }, Qt::QueuedConnection);
        return false;
    }
};
}

void install() {
    static bool done = false;
    if (done || !QCoreApplication::instance()) return;
    done = true;
    QCoreApplication::instance()->installEventFilter(new Filter(QCoreApplication::instance()));
}

QWidget* floaterOf(const QWidget* dialog) {
    if (!dialog || !dialog->parentWidget()) return nullptr;
    QWidget* owner = dialog->parentWidget()->window();
    return owner && owner != dialog && owner->property("shhhFloater").toBool() ? owner : nullptr;
}

void place(QWidget* dialog) {
    QWidget* floater = floaterOf(dialog);
    if (!floater) return;
    QScreen* screen = floater->screen() ? floater->screen() : QGuiApplication::primaryScreen();
    if (screen) {
        QRect g = dialog->frameGeometry();
        g.moveCenter(screen->availableGeometry().center());
        dialog->move(g.topLeft());
    }
    bool above = floater->windowFlags().testFlag(Qt::WindowStaysOnTopHint);
#ifdef Q_OS_WIN
    above |= topmost(reinterpret_cast<HWND>(floater->winId()));
#endif
    if (above)
        if (QWindow* h = dialog->windowHandle()) h->setFlags(h->flags() | Qt::WindowStaysOnTopHint);
}
}

FloaterManager::FloaterManager() {
    FloaterPopups::install();
    VisualViewers::migrate();
    FloaterKind viewer{VisualViewers::kKind, "Visual Viewer", "eye",
                       "The notes around the one playing, with playback controls, as a bar, a mini sheet or the full note view.",
                       QSize(360, 168), false, buildVisualViewerFloater};
    viewer.options = [](FloaterWindow* w, Menu& m) { if (auto* p = VisualViewers::pane(w)) p->addOptions(m); };
    viewer.classic = true;
    FloaterKind listening{"listening", "Listening", "listen", "Hears the piano music this PC plays and writes it down as a sheet while it plays.",
                          QSize(390, 340), false, buildListeningFloater};
    listening.options = listeningFloaterOptions;
    m_kinds = {
        viewer,
        {"next-note", "Next note", "play", "The note the next press plays (chords too) and the ones after it.", QSize(320, 160), false, buildNextNote},
        {"collections", "Collections", "layers", "Your collections and their sheets, searchable. Click a sheet to load it.", QSize(320, 380), true, buildCollections},
        {"sheets", "My sheets", "sheets", "Every sheet you have, searchable. Click one to load it.", QSize(320, 380), true, buildSheets},
        {"library", "Sheet Library", "library", "The community's sheets, searchable over your game. Click one to load it.", QSize(340, 440), true, buildLibrary},
        {"pitch", "Transpose & octave", "sound", "Transpose and Octave, shown and changed from over your game.", QSize(280, 170), false, buildPitch, false},
        {"piano", "Piano", "piano", "Notes falling onto a piano keyboard, each key lit as it plays.", QSize(560, 300), false, buildPiano},
        {"current-sheet", "Current sheet", "list", "The loaded sheet as written, following playback. Click a note to play from it.", QSize(380, 320), false, buildCurrentSheetFloater},
        {"session", "Session", "settings", "The Autoplayer's Session box (playing, sound, MIDI, sheet and target), kept in sync with the one in the Autoplayer.",
         QSize(380, 600), true, buildSession},
        {"recorder", "Recorder", "record", "Record your session (what shhh plays and the keys you play), then keep it or make it a sheet.", QSize(340, 200), false, buildRecorderFloater, false},
        listening,
    };
    auto* filter = new HotkeyFilter;
    filter->setParent(this);
    m_filter = filter;
    if (QCoreApplication::instance()) QCoreApplication::instance()->installNativeEventFilter(filter);
    registerHotkey(hotkey(), nullptr);
}

const FloaterKind* FloaterManager::kind(const QString& id) const {
    for (const FloaterKind& k : m_kinds) if (k.id == id) return &k;
    return nullptr;
}

void FloaterManager::registerKind(const FloaterKind& k) {
    if (k.id.isEmpty() || kind(k.id)) return;
    m_kinds << k;
    emit changed();
}

QVector<FloaterWindow*> FloaterManager::openFloaters() const {
    QVector<FloaterWindow*> out;
    for (const auto& w : m_open) if (w) out << w.data();
    return out;
}

FloaterWindow* FloaterManager::find(const QString& instanceId) const {
    for (FloaterWindow* w : openFloaters()) if (w->instanceId() == instanceId) return w;
    return nullptr;
}

FloaterWindow* FloaterManager::open(const QString& kindId) {
    const FloaterKind* k = kind(kindId);
    if (!k) return nullptr;
    QSet<int> used;
    for (FloaterWindow* w : openFloaters()) if (w->kindId() == kindId) used.insert(w->property("number").toInt());
    int number = 1;
    while (used.contains(number)) ++number;
    const QString id = QUuid::createUuid().toString(QUuid::Id128).left(10);
    auto* w = new FloaterWindow(*k, id, number);
    w->setProperty("number", number);
    m_open << w;
    connect(w, &FloaterWindow::closed, this, [this, w](const QString&) {
        m_open.removeAll(QPointer<FloaterWindow>(w));
        remember();
        emit changed();
    });
    w->present();
    remember();
    emit changed();
    return w;
}

void FloaterManager::closeAll() {
    QStringList kinds;
    for (FloaterWindow* w : openFloaters()) kinds << w->kindId();
    if (!kinds.isEmpty()) Paths::settings().setValue("floaters/lastSet", kinds);
    for (FloaterWindow* w : openFloaters()) w->close();
}

void FloaterManager::remember() {
    if (m_restoring) return;
    QStringList list;
    for (FloaterWindow* w : openFloaters()) list << QStringLiteral("%1|%2|%3").arg(w->kindId(), w->instanceId()).arg(w->property("number").toInt());
    Paths::settings().setValue("floaters/open", list);
}

void FloaterManager::restore() {
    m_restoring = true;
    for (const QString& entry : Paths::settings().value("floaters/open").toStringList()) {
        const QStringList parts = entry.split('|');
        const FloaterKind* k = kind(parts.value(0));
        if (!k || parts.value(1).isEmpty() || find(parts.value(1))) continue;
        const int number = std::max(1, parts.value(2).toInt());
        auto* w = new FloaterWindow(*k, parts.value(1), number);
        w->setProperty("number", number);
        m_open << w;
        connect(w, &FloaterWindow::closed, this, [this, w](const QString&) {
            m_open.removeAll(QPointer<FloaterWindow>(w));
            remember();
            emit changed();
        });
        w->present();
    }
    m_restoring = false;
    remember();
    emit changed();
}

void FloaterManager::hideAll() {
    for (FloaterWindow* w : openFloaters()) if (w->isVisible()) { w->saveState(); w->hide(); }
    emit changed();
}

void FloaterManager::setHideAllFromCapture(bool on) {
    setHideNewFromCapture(on);
    for (FloaterWindow* w : openFloaters()) w->setHideFromCapture(on, true);
    emit changed();
}

void FloaterManager::showAll() {
    const QVector<FloaterWindow*> windows = openFloaters();
    if (windows.isEmpty()) {
        for (const QString& k : Paths::settings().value("floaters/lastSet").toStringList()) open(k);
        return;
    }
    for (FloaterWindow* w : windows) if (!w->isVisible()) w->present();
    emit changed();
}

void FloaterManager::toggleAll() {
    if (anyShown()) hideAll();
    else showAll();
}

void FloaterManager::setUnder(QWidget* window) {
    m_under = window;
    restack();
}

void FloaterManager::restack() {
#ifdef Q_OS_WIN
    const bool shown = m_under && m_under->isVisible() && !m_under->isMinimized();
    const HWND under = shown ? reinterpret_cast<HWND>(m_under->winId()) : nullptr;
    const bool lifted = under && topmost(under);
    QSet<HWND> beside;
    for (FloaterWindow* w : openFloaters()) {
        if (!w->isVisible()) continue;
        const HWND h = reinterpret_cast<HWND>(w->winId());
        const bool above = w->onTop() || lifted;
        if (topmost(h) != above) SetWindowPos(h, above ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, kStill);
        if (above == lifted) beside << h;
    }
    if (!under || beside.isEmpty()) return;
    const QVector<HWND> order = frontToBack();
    const auto at = order.indexOf(under);
    if (at < 0) return;
    const HWND above = at > 0 ? order[at - 1] : HWND_TOP;
    for (auto i = order.size(); --i > at;)
        if (beside.contains(order[i])) SetWindowPos(order[i], above, 0, 0, 0, 0, kStill);
#endif
}

bool FloaterManager::anyShown() const {
    for (FloaterWindow* w : openFloaters()) if (w->isVisible()) return true;
    return false;
}

int FloaterManager::hiddenCount() const {
    int n = 0;
    for (FloaterWindow* w : openFloaters()) n += !w->isVisible();
    return n;
}

QKeySequence FloaterManager::hotkey() const {
    return QKeySequence(Paths::settings().value("floaters/hotkey", QStringLiteral("Ctrl+Alt+H")).toString());
}

bool FloaterManager::setHotkey(const QKeySequence& keys, QString* error) {
    if (!registerHotkey(keys, error)) {
        registerHotkey(hotkey(), nullptr);
        return false;
    }
    Paths::settings().setValue("floaters/hotkey", keys.toString());
    emit changed();
    return true;
}

bool FloaterManager::registerHotkey(const QKeySequence& keys, QString* error) {
#ifdef Q_OS_WIN
    if (m_hotkeyOn) UnregisterHotKey(nullptr, kHotkeyId);
    m_hotkeyOn = false;
    if (keys.isEmpty()) return true;
    const QKeyCombination combo = keys[0];
    const UINT vk = virtualKey(combo.key());
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    if (!vk) { if (error) *error = QStringLiteral("Use a letter, a digit, F1 to F24 or a key like Insert or Pause"); return false; }
    if (!(mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && !(vk >= VK_F1 && vk <= VK_F24)) {
        if (error) *error = QStringLiteral("Add Ctrl or Alt, so the shortcut doesn't take a key the game needs");
        return false;
    }
    if (!(mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier)) && Preferences::instance().isAnyBound(vk)) {
        if (error) *error = QStringLiteral("%1 is one of your playback keys (Keyboard Shortcuts › Keys)").arg(keys.toString(QKeySequence::NativeText));
        return false;
    }
    UINT m = MOD_NOREPEAT;
    if (mods & Qt::ControlModifier) m |= MOD_CONTROL;
    if (mods & Qt::AltModifier) m |= MOD_ALT;
    if (mods & Qt::ShiftModifier) m |= MOD_SHIFT;
    if (mods & Qt::MetaModifier) m |= MOD_WIN;
    if (!RegisterHotKey(nullptr, kHotkeyId, m, vk)) {
        if (error) *error = QStringLiteral("%1 is already used by another app").arg(keys.toString(QKeySequence::NativeText));
        return false;
    }
    m_hotkeyOn = true;
    return true;
#else
    Q_UNUSED(keys);
    if (error) *error = QStringLiteral("Only possible on Windows");
    return false;
#endif
}

bool FloaterManager::hideNewFromCapture() const { return Paths::settings().value("floaters/hideNewFromCapture", false).toBool(); }
void FloaterManager::setHideNewFromCapture(bool on) { Paths::settings().setValue("floaters/hideNewFromCapture", on); }
