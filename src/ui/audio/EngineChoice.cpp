#include "EngineChoice.h"
#include "core/Paths.h"
#include "core/audio/AdvancedEngine.h"
#include "core/audio/NoteModel.h"
#include "ui/components/Controls.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace Audio;
using TranscribeUi::label;

namespace {
int indexOf(Engine e) { return e == Engine::Advanced ? 0 : e == Engine::Legacy ? 1 : 2; }
Engine engineAt(int i) { return i == 0 ? Engine::Advanced : i == 1 ? Engine::Legacy : Engine::Off; }

// "about 4 minutes", for three minutes of music.
QString howLong(double speed) {
    const double s = 180 / speed;
    if (s < 90) return QStringLiteral("about a minute");
    return QStringLiteral("about %1 minutes").arg(int(std::lround(s / 60)));
}
} // namespace

EngineChoice::EngineChoice(const QString& name, bool forVideo, Engine engine)
    : Card(QMargins(18, 14, 18, 14), false, 8), m_engine(engine), m_forVideo(forVideo) {
    setObjectName(name + QStringLiteral("EngineCard"));
    auto* row = new ResponsiveRow(720, 10);
    auto* head = new QWidget;
    auto* t = new QVBoxLayout(head);
    t->setContentsMargins(0, 0, 0, 0);
    t->setSpacing(2);
    t->addWidget(label(forVideo ? QStringLiteral("The video's sound") : QStringLiteral("Audio engine"), 13, QFont::DemiBold));
    t->addWidget(label(forVideo ? QStringLiteral("Who listens to it, to check and complete what the keys show") : QStringLiteral("Who listens to the recording"), 12, QFont::Normal, "3", true));
    row->box()->addWidget(head, 1);
    QStringList names{QStringLiteral("Shhh Audio Engine (Default)"), QStringLiteral("Legacy Audio Engine")};
    if (forVideo) names << QStringLiteral("Picture only");
    m_pick = new SegmentedControl(names, indexOf(engine));
    m_pick->setObjectName(name + QStringLiteral("Engine"));
    auto* pick = new QWidget;
    auto* ph = new QHBoxLayout(pick);
    ph->setContentsMargins(0, 0, 0, 0);
    ph->addWidget(m_pick);
    ph->addStretch(1);
    row->box()->addWidget(pick, 0);
    const auto place = [this, row, ph] {
        // Beside each other while there's room for their whole names, else one under another, as wide as the card.
        m_pick->setStacked(!row->horizontal() && row->width() < m_pick->besideWidth());
        ph->setStretch(0, m_pick->stacked() ? 1 : 0);
        ph->setStretch(1, row->horizontal() || m_pick->stacked() ? 0 : 1);
    };
    connect(row, &ResponsiveRow::directionChanged, this, place);
    m_place = place;
    body()->addWidget(row);
    m_about = label({}, 12, QFont::Normal, "2", true);
    m_about->setObjectName(name + QStringLiteral("EngineAbout"));
    body()->addWidget(m_about);

    m_trouble = new QWidget;
    {
        auto* h = new QHBoxLayout(m_trouble);
        h->setContentsMargins(0, 4, 0, 0);
        h->setSpacing(10);
        h->addWidget(new IconTile("info", 30, 16), 0, Qt::AlignTop);
        m_troubleText = label({}, 12, QFont::Normal, nullptr, true);
        m_troubleText->setObjectName(name + QStringLiteral("EngineTrouble"));
        h->addWidget(m_troubleText, 1);
        m_vc = new Button(QStringLiteral("Get it from Microsoft"), "arrow-up-right", Button::Secondary, true);
        m_vc->setToolTip(QStringLiteral("Microsoft's page for the Visual C++ Redistributable (x64)"));
        connect(m_vc, &QAbstractButton::clicked, this, [] {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist")));
        });
        h->addWidget(m_vc, 0, Qt::AlignVCenter);
        m_other = new Button({}, "refresh", Button::Secondary, true);
        m_other->setObjectName(name + QStringLiteral("EngineOther"));
        connect(m_other, &QAbstractButton::clicked, this, [this] { m_pick->setIndex(m_engine == Engine::Advanced ? 1 : 0); });
        h->addWidget(m_other, 0, Qt::AlignVCenter);
    }
    body()->addWidget(m_trouble);
    m_again = new QWidget;
    {
        auto* h = new QHBoxLayout(m_again);
        h->setContentsMargins(0, 4, 0, 0);
        h->setSpacing(10);
        m_againText = label({}, 12, QFont::Normal, "2", true);
        h->addWidget(m_againText, 1);
        auto* again = new Button(QStringLiteral("Read it again"), "refresh", Button::Secondary, true);
        again->setObjectName(name + QStringLiteral("ReadAgain"));
        again->setToolTip(QStringLiteral("With the engine chosen here. Your corrections are replaced: Undo brings the notes back"));
        connect(again, &QAbstractButton::clicked, this, &EngineChoice::readAgain);
        h->addWidget(again, 0, Qt::AlignVCenter);
    }
    body()->addWidget(m_again);
    connect(m_pick, &SegmentedControl::changed, this, [this](int i) {
        m_engine = engineAt(i);
        refresh();
        emit changed(m_engine);
    });
    refresh();
}

void EngineChoice::resizeEvent(QResizeEvent* e) {
    Card::resizeEvent(e);
    QTimer::singleShot(0, this, m_place);   // (once its rows have their widths)
}

void EngineChoice::setEngine(Engine e) {
    m_engine = e;
    m_pick->setIndex(indexOf(e), false);
    refresh();
}

bool EngineChoice::ready(QString* why) const {
    if (m_engine == Engine::Off) return true;
    return m_engine == Engine::Advanced ? AdvancedEngine::available(why) : NoteModel::available(why);
}

void EngineChoice::refresh() {
    QString about;
    switch (m_engine) {
    case Engine::Advanced: {
        about = QStringLiteral("Slower, but significantly more accurate than the older engine: fast runs, chords, soft and repeated notes, when each key is let go, and the pedal. ");
        const double speed = Paths::settings().value(QStringLiteral("audioReader/advancedSpeed")).toDouble();
        about += speed > 0.01 ? QStringLiteral("On this PC, three minutes of music take %1.").arg(howLong(speed))
                              : QStringLiteral("How long it takes depends on the PC; the time left is shown while it listens.");
        if (!AdvancedEngine::quick()) about += QStringLiteral(" This processor lacks AVX2, so it takes several times as long here.");
        break;
    }
    case Engine::Legacy:
        about = QStringLiteral("The older engine, Basic Pitch: a song in seconds, but it misses more notes and hears more that weren't played. Good for a quick look.");
        break;
    case Engine::Off:
        about = QStringLiteral("Notes come from the keys seen lit alone. Quickest, and all a video without sound has; how hard notes are struck isn't known.");
        break;
    }
    m_about->setText(about);
    QString why;
    const bool there = ready(&why);
    const bool vc = there && m_engine == Engine::Legacy && NoteModel::missingVcRuntime();
    if (vc)
        why = QStringLiteral("It runs on ONNX Runtime, which needs the Microsoft Visual C++ Redistributable (x64). It's free and most PCs have it; this one doesn't yet. "
                             "Install it, then read the recording again.");
    m_trouble->setVisible(!there || vc);
    m_troubleText->setText(why);
    m_vc->setVisible(vc);
    // The other one, if that can run.
    const bool otherThere = m_engine == Engine::Advanced ? NoteModel::available() : AdvancedEngine::available();
    m_other->setVisible((!there || vc) && otherThere);
    m_other->setText(m_engine == Engine::Advanced ? QStringLiteral("Use the Legacy engine") : QStringLiteral("Use the Shhh Audio Engine"));
    setReadBy(m_readBy);
}

void EngineChoice::setReadBy(const QString& engine) {
    m_readBy = engine;
    const bool differs = !engine.isEmpty() && engine != engineTitle(m_engine);
    m_again->setVisible(differs && ready());
    if (differs) m_againText->setText(QStringLiteral("These notes were read by the %1.").arg(engine == engineTitle(Engine::Off) ? QStringLiteral("picture alone") : engine));
}

void EngineChoice::remember(double speed) {
    if (!(speed > 0.001)) return;
    const QString key = QStringLiteral("audioReader/advancedSpeed");
    const double before = Paths::settings().value(key).toDouble();
    Paths::settings().setValue(key, before > 0 ? 0.5 * before + 0.5 * speed : speed);
}
