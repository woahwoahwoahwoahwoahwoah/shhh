#include "BindingEditor.h"
#include "Controls.h"
#include "core/Bus.h"
#include "core/Keys.h"

#include <QBoxLayout>
#include <QTimer>

namespace {
constexpr int kBriefKey = 58;

void report(const QString& err, const QString& ok) { toast(err.isEmpty() ? ok : err, err.isEmpty() ? "keyboard" : "info"); }
}

BindingEditor::BindingEditor(Preferences::Action action, bool brief, QWidget* parent) : QWidget(parent), m_action(action), m_brief(brief) {
    m_layout = new QBoxLayout(brief ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(brief ? 4 : 6);
    if (brief) setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    else setFixedWidth(220);
    connect(&Preferences::instance(), &Preferences::changed, this, [this] {
        if (!m_adding && Preferences::instance().keys(m_action) != m_shown) rebuild();
    });
    rebuild();
}

void BindingEditor::rebuildLater() {
    QTimer::singleShot(0, this, [this] { rebuild(); });
}

void BindingEditor::rebuild() {
    while (QLayoutItem* it = m_layout->takeAt(0)) {
        if (it->widget()) it->widget()->deleteLater();
        else if (it->layout()) {
            while (QLayoutItem* sub = it->layout()->takeAt(0)) { if (sub->widget()) sub->widget()->deleteLater(); delete sub; }
        }
        delete it;
    }
    const QList<quint32> keys = Preferences::instance().keys(m_action);
    m_shown = keys;
    if (m_brief) addBrief(keys);
    else addFull(keys);
}

void BindingEditor::remove(int index) {
    const QString name = Keys::name(m_shown.value(index));
    report(Preferences::instance().removeKey(m_action, index), QStringLiteral("Removed %1 from %2").arg(name, Preferences::actionName(m_action)));
}

void BindingEditor::record() {
    m_adding = true;
    auto* rec = new KeyRecorder(false);
    rec->setAccessibleName(Preferences::actionName(m_action));
    rec->setBrief(m_brief);
    rec->setFixedWidth(m_brief ? kBriefKey : 176);
    m_layout->addWidget(rec, 0, m_brief ? Qt::AlignVCenter : Qt::AlignLeft);
    connect(rec, &KeyRecorder::recorded, this, [this](quint32 vk) {
        m_adding = false;
        const QString err = Preferences::instance().addKey(m_action, vk);
        report(err, QStringLiteral("Added %1 as a %2 key").arg(Keys::name(vk), Preferences::actionName(m_action)));
        if (!err.isEmpty()) rebuildLater();
    });
    connect(rec, &KeyRecorder::cancelled, this, [this] {
        m_adding = false;
        rebuildLater();
    });
    rec->show();
    rec->startRecording();
}

void BindingEditor::addFull(const QList<quint32>& keys) {
    const QString what = Preferences::actionName(m_action);
    for (int i = 0; i < keys.size(); ++i) {
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        auto* rec = new KeyRecorder(false);
        rec->setAccessibleName(what);
        rec->setKeyName(Keys::name(keys[i]));
        rec->setFixedWidth(176);
        rec->setToolTip("Click, then press a new key");
        connect(rec, &KeyRecorder::recorded, this, [this, i, what](quint32 vk) {
            report(Preferences::instance().replaceKey(m_action, i, vk), QStringLiteral("%1 key set to %2").arg(what, Keys::name(vk)));
        });
        row->addWidget(rec);
        auto* drop = new IconButton("x", QStringLiteral("Remove %1").arg(Keys::name(keys[i])), 32, 16);
        const bool last = m_action == Preferences::Action::Trigger && keys.size() == 1;
        drop->setEnabled(!last);
        if (last) drop->setToolTip("Playback needs at least one trigger key");
        connect(drop, &QAbstractButton::clicked, this, [this, i] { remove(i); });
        row->addWidget(drop);
        m_layout->addLayout(row);
    }
    if (keys.isEmpty()) m_layout->addWidget(makeLabel("No keys bound", 12, QFont::Normal, "3"));
    auto* add = new Button("Add bind", "plus", Button::Ghost, true);
    add->setToolTip(QStringLiteral("Bind another key to %1").arg(what));
    if (keys.size() >= Preferences::kMaxKeys) {
        add->setEnabled(false);
        add->setToolTip(QStringLiteral("%1 can have up to %2 keys").arg(what).arg(Preferences::kMaxKeys));
        m_layout->addWidget(makeLabel(QStringLiteral("Maximum of %1 keys reached").arg(Preferences::kMaxKeys),
                                      12, QFont::Normal, "3"), 0, Qt::AlignLeft);
    }
    connect(add, &QAbstractButton::clicked, this, [this, add] {
        add->hide();
        record();
    });
    m_layout->addWidget(add, 0, Qt::AlignLeft);
}

void BindingEditor::addBrief(const QList<quint32>& keys) {
    const QString what = Preferences::actionName(m_action);
    for (int i = 0; i < keys.size(); ++i) {
        const bool last = m_action == Preferences::Action::Trigger && keys.size() == 1;
        auto* rec = new KeyRecorder(!last);
        rec->setObjectName(QStringLiteral("bind-%1-%2").arg(int(m_action)).arg(i));
        rec->setAccessibleName(what);
        rec->setBrief(true);
        rec->setKeyName(Keys::name(keys[i]));
        rec->setFixedWidth(kBriefKey);
        rec->setToolTip(last ? QStringLiteral("%1: %2. Click, then press a new key").arg(what, Keys::name(keys[i]))
                             : QStringLiteral("%1: %2. Click, then press a new key, or Backspace to remove it").arg(what, Keys::name(keys[i])));
        connect(rec, &KeyRecorder::recorded, this, [this, i, what](quint32 vk) {
            report(Preferences::instance().replaceKey(m_action, i, vk), QStringLiteral("%1 key set to %2").arg(what, Keys::name(vk)));
        });
        connect(rec, &KeyRecorder::cleared, this, [this, i] { remove(i); });
        m_layout->addWidget(rec, 0, Qt::AlignVCenter);
    }
    if (keys.size() >= Preferences::kMaxKeys) return;
    auto* add = new IconButton("plus", QStringLiteral("Bind another key to %1").arg(what), 28, 14);
    add->setObjectName(QStringLiteral("bindAdd-%1").arg(int(m_action)));
    connect(add, &QAbstractButton::clicked, this, [this, add] {
        add->hide();
        record();
    });
    m_layout->addWidget(add, 0, Qt::AlignVCenter);
}
