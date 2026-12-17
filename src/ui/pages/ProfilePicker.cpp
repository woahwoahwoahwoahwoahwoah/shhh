#include "ProfilePicker.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/Glass.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

namespace {
// One profile in the list: its name (and whether it's built in, in use), what it does. A click
// picks it; a double-click picks it and closes the dialog with it.
class ProfileRow : public Interactive {
public:
    ProfileRow(const PlaybackProfile& p, bool inUse, QWidget* parent = nullptr) : Interactive(parent) {
        setObjectName(QStringLiteral("profileChoice-") + p.id);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAccessibleName(p.name);
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(14, 10, 14, 10);
        h->setSpacing(12);
        m_mark = new IconView(inUse ? QStringLiteral("check-circle") : QStringLiteral("circle"), 16, inUse ? "1" : "3");
        h->addWidget(m_mark, 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(2);
        auto* line = new QHBoxLayout;
        line->setSpacing(8);
        auto* name = new ElidedLabel;
        name->setElideMode(Qt::ElideRight);
        name->setFullText(p.name);
        name->setFont(uiFont(13, QFont::DemiBold));
        name->setMinimumWidth(60);
        line->addWidget(name, 1);
        if (inUse) {
            auto* tag = new Tag(QStringLiteral("In use"), Tag::Success, true);
            tag->setObjectName(QStringLiteral("profileInUse"));
            line->addWidget(tag, 0, Qt::AlignVCenter);
        }
        line->addWidget(new Tag(p.builtin ? QStringLiteral("Built in") : QStringLiteral("Yours"), p.builtin ? Tag::Neutral : Tag::Accent), 0, Qt::AlignVCenter);
        text->addLayout(line);
        text->addWidget(makeLabel(ProfilePicker::summary(p), 12, QFont::Normal, "2", true));
        const QString purpose = ProfilePicker::purpose(p);
        if (!purpose.isEmpty()) text->addWidget(makeLabel(purpose, 12, QFont::Normal, "3", true));
        h->addLayout(text, 1);
        for (QWidget* w : findChildren<QWidget*>()) w->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    std::function<void()> activated;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isChecked()) roundRect(p, r, 10, withAlpha(t.accent, t.dark ? 0.14 : 0.10), withAlpha(t.accent, 0.7));
        else Glass::instance().paint(p, this, r, 10, mix(t.panel, t.hover, m_hover), mix(t.border, t.borderHover, m_hover), Glass::Layer::Card);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && activated) activated();
    }
private:
    IconView* m_mark;
};
} // namespace

QString ProfilePicker::summary(const PlaybackProfile& p) {
    return QStringLiteral("Keys held %1 ms · %2 · runs %3 ms apart")
        .arg(p.holdMs)
        .arg(p.repeat == 1 ? QStringLiteral("struck once") : QStringLiteral("struck %1 times").arg(p.repeat))
        .arg(p.runSpacingMs);
}

QString ProfilePicker::purpose(const PlaybackProfile& p) {
    if (!p.builtin) return {};
    if (p.id == QLatin1String("normal")) return QStringLiteral("For most games: what shhh plays with until you choose another.");
    if (p.id == QLatin1String("slow")) return QStringLiteral("Longer key presses, wider runs: for games that drop quick notes.");
    if (p.id == QLatin1String("fast")) return QStringLiteral("Short key presses, tight runs: for games that keep up with fast playing.");
    return {};
}

ProfilePicker::ProfilePicker(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Playback profiles"));
    setObjectName(QStringLiteral("profilePicker"));
    applyNativeTitleBar(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    v->addWidget(makeLabel(QStringLiteral("Playback profiles"), 18, QFont::DemiBold, "1", false, true));
    v->addWidget(makeLabel(QStringLiteral("How each note is performed: how long its keys are held, how many times each is struck, how far "
                                          "apart the notes of a run are. Choose one and use it — nothing changes until you do."),
                           12, QFont::Normal, "3", true));
    m_current = makeLabel({}, 12, QFont::Medium, "2", true);
    m_current->setObjectName(QStringLiteral("profilePickerCurrent"));
    v->addWidget(m_current);
    auto* scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("profilePickerScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* host = new QWidget;
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 6, 0);
    m_list->setSpacing(6);
    scroll->setWidget(host);
    v->addWidget(scroll, 1);
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    auto* edit = new Button(QStringLiteral("Edit in Settings"), "pen", Button::Ghost);
    edit->setObjectName(QStringLiteral("profilePickerEdit"));
    m_edit = edit;
    connect(edit, &QAbstractButton::clicked, this, [this] {
        auto& prefs = Preferences::instance();
        QString id = m_selected;
        const QVector<PlaybackProfile> all = prefs.profiles();
        for (const PlaybackProfile& p : all)
            if (p.id == id && p.builtin) {   // built in: its values can't change — a copy of yours can
                const QString copyName = prefs.uniqueProfileName(p.name + QStringLiteral(" copy"));
                id = prefs.createProfile(copyName, p);
                toast(QStringLiteral("Made “%1” to edit").arg(copyName), "copy");
                break;
            }
        reject();
        navigateTo("settings");
        emit Bus::instance().revealSetting(QStringLiteral("profile:") + id);
    });
    foot->addWidget(edit);
    foot->addStretch();
    auto* cancel = new Button(QStringLiteral("Cancel"), {}, Button::Secondary);
    cancel->setObjectName(QStringLiteral("profilePickerCancel"));
    connect(cancel, &QAbstractButton::clicked, this, &QDialog::reject);
    foot->addWidget(cancel);
    auto* use = new Button(QStringLiteral("Use this profile"), "check", Button::Primary);
    use->setObjectName(QStringLiteral("profilePickerUse"));
    m_use = use;
    connect(use, &QAbstractButton::clicked, this, &QDialog::accept);
    foot->addWidget(use);
    v->addLayout(foot);
    m_selected = Preferences::instance().activeProfileId();
    // Made, renamed or removed meanwhile (here or in Settings): the list follows at once.
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { rebuild(); });
    rebuild();
    // Its size: room for the list, never more than the window it's over.
    QSize size(560, 600);
    if (parent) size = size.boundedTo(parent->window()->size() - QSize(40, 40));
    setMinimumSize(380, 320);
    resize(size.expandedTo(minimumSize()));
}

void ProfilePicker::select(const QString& id) {
    for (const PlaybackProfile& p : Preferences::instance().profiles())
        if (p.id == id) {
            m_selected = id;
            for (auto* row : findChildren<QAbstractButton*>(QRegularExpression(QStringLiteral("^profileChoice-"))))
                if (!row->isHidden()) row->setChecked(row->objectName() == QStringLiteral("profileChoice-") + id);
            refreshActions();
            return;
        }
}

void ProfilePicker::rebuild() {
    auto& prefs = Preferences::instance();
    const QString active = prefs.activeProfileId();
    const QVector<PlaybackProfile> all = prefs.profiles();
    bool selectedExists = false;
    for (const PlaybackProfile& p : all) selectedExists |= p.id == m_selected;
    if (!selectedExists) m_selected = active;   // removed meanwhile: back to the one in use
    Library::clearLayout(m_list);
    // Yours first, the newest at the top; then the built-in ones.
    QVector<PlaybackProfile> mine, builtin;
    for (const PlaybackProfile& p : all) (p.builtin ? builtin : mine) << p;
    std::reverse(mine.begin(), mine.end());
    auto section = [this](const QString& title) {
        auto* l = new SectionLabel(title);
        l->setContentsMargins(2, 6, 0, 2);
        m_list->addWidget(l);
    };
    auto add = [this, active](const PlaybackProfile& p) {
        auto* row = new ProfileRow(p, p.id == active);
        row->setChecked(p.id == m_selected);
        const QString id = p.id;
        connect(row, &QAbstractButton::clicked, this, [this, id] { select(id); });
        row->activated = [this, id] { select(id); accept(); };
        m_list->addWidget(row);
    };
    if (!mine.isEmpty()) {
        section(QStringLiteral("Your profiles"));
        for (const PlaybackProfile& p : mine) add(p);
    }
    section(QStringLiteral("Built in"));
    for (const PlaybackProfile& p : builtin) add(p);
    m_list->addStretch(1);
    m_current->setText(QStringLiteral("In use now: %1").arg(prefs.activeProfile().name));
    refreshActions();
}

void ProfilePicker::refreshActions() {
    bool builtin = false;
    QString name;
    for (const PlaybackProfile& p : Preferences::instance().profiles())
        if (p.id == m_selected) { builtin = p.builtin; name = p.name; }
    const bool current = m_selected == Preferences::instance().activeProfileId();
    m_use->setText(current ? QStringLiteral("Keep this profile") : QStringLiteral("Use this profile"));
    m_use->setToolTip(current ? QStringLiteral("“%1” is in use already").arg(name) : QStringLiteral("Play with “%1” from now on").arg(name));
    m_edit->setText(builtin ? QStringLiteral("Duplicate to edit") : QStringLiteral("Edit in Settings"));
    m_edit->setToolTip(builtin ? QStringLiteral("Built-in profiles stay as they are: edit a copy of “%1” in Settings").arg(name)
                               : QStringLiteral("Change “%1” in Settings › Playback profiles").arg(name));
}

void ProfilePicker::keyPressEvent(QKeyEvent* e) {
    // Up and Down move through the list; Enter uses the one picked.
    if (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down) {
        QStringList order;
        for (auto* row : findChildren<QAbstractButton*>(QRegularExpression(QStringLiteral("^profileChoice-"))))
            if (!row->isHidden()) order << row->objectName().mid(14);   // (rows being replaced are hidden)
        // In the order shown (findChildren follows creation, which is the list's order).
        const int at = int(order.indexOf(m_selected));
        const int next = std::clamp(at + (e->key() == Qt::Key_Down ? 1 : -1), 0, int(order.size()) - 1);
        if (!order.isEmpty()) select(order.value(next));
        return;
    }
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) { accept(); return; }
    QDialog::keyPressEvent(e);
}

bool ProfilePicker::choose(QWidget* parent) {
    ProfilePicker dlg(parent ? parent->window() : nullptr);
    if (dlg.exec() != QDialog::Accepted) return false;
    auto& prefs = Preferences::instance();
    const QString chosen = dlg.selected();
    if (chosen.isEmpty()) return false;
    if (chosen != prefs.activeProfileId()) {
        prefs.setActiveProfile(chosen);
        toast(QStringLiteral("Profile: %1").arg(prefs.activeProfile().name), "activity");
    }
    return true;
}
