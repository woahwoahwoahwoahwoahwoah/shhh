#include "BracketOptions.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

namespace KeyRange {
namespace {
QStringList names() {
    QStringList out;
    for (int k : Midi::Options::keyChoices()) {
        QString n = Midi::Options::keyRangeText(k);
        if (k == 61) n += QStringLiteral(" (the game's)");
        if (k == 88) n += QStringLiteral(" (a whole piano)");
        out << n;
    }
    return out;
}
}

Dropdown* make(int keys) {
    const QStringList n = names();
    const int at = std::max<qsizetype>(0, Midi::Options::keyChoices().indexOf(keys));
    auto* d = new Dropdown(n, n.value(at, n.value(1)));
    d->setObjectName(QStringLiteral("importKeys"));
    d->setDescriptions({QStringLiteral("Only the middle of the keyboard; notes beyond it move in by octaves, or are left out"),
                        QStringLiteral("The 61 keys a game piano has, what every shhh sheet plays"),
                        QStringLiteral("Also the notes just beyond C2 to C7: shown an octave in, played where they are with 88 Keys"),
                        QStringLiteral("Every key of a piano, A0 to C8: notes beyond C2 to C7 are shown an octave in, played where they are with 88 Keys")});
    return d;
}

int chosen(const Dropdown* d) {
    return Midi::Options::keyChoices().value(std::max(0, d->currentIndex()), 61);
}

void show(Dropdown* d, int keys) {
    d->setCurrent(names().value(std::max<qsizetype>(0, Midi::Options::keyChoices().indexOf(keys)), names().value(1)), false);
}

QString summary() {
    return QStringLiteral("The range of notes the sheet keeps, up to all 88 keys of a piano");
}

QString help() {
    return QStringLiteral("A shhh sheet has the game's 61 keys, C2 to C7. With 76 or 88, the notes beyond them are kept too: the sheet "
                          "shows each an octave (or more) in, so it plays in the game as before, and remembers where it really is: a "
                          "MIDI output plays it there when 88 Keys is on in the Session box (Playing). Notes outside the keys imported "
                          "follow the next row.");
}
}

#include <QVBoxLayout>

BracketOptions::BracketOptions(const Midi::Brackets& start, bool compact, QWidget* parent) : QWidget(parent), m_value(start) {
    setObjectName("bracketOptions");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(compact ? 8 : 12);
    auto say = [compact](const QString& text) { return compact ? QString() : text; };
    m_chords = new Toggle(start.chords);
    m_chords->setObjectName("bracketChords");
    m_chords->setAccessibleName(QStringLiteral("Chords in [ ]"));
    v->addWidget(new ControlRow(QStringLiteral("Chords in [ ]"), say(QStringLiteral("Keys that start together are written as one [chord]")), m_chords,
        Help{QStringLiteral("Finds the notes that start together and puts them in square brackets: one press plays them all."),
             QStringLiteral("Off: no square brackets. The notes are written one after another, in the order they start."), {},
             QStringLiteral("Automatic playback sounds the same either way: every note keeps its own time.")}));
    m_runs = new Toggle(start.runs);
    m_runs->setObjectName("bracketRuns");
    m_runs->setAccessibleName(QStringLiteral("Quick groups in { }"));
    v->addWidget(new ControlRow(QStringLiteral("Quick groups in { }"), say(QStringLiteral("Rolled chords and quick ornaments are written as one {group}")), m_runs,
        Help{QStringLiteral("Finds keys struck one right after another with a space around them, such as a rolled chord or a grace note, and puts them in curly brackets: one press plays them in order."),
             QStringLiteral("Off: no curly brackets. Those notes stay separate."), {},
             QStringLiteral("Fast passages and repeated keys are never grouped. Automatic playback keeps every note's own time.")}));
    m_gap = new NumberField(Midi::Brackets::kRunGapMin, Midi::Brackets::kRunGapMax, start.runGapMs, QStringLiteral(" ms"), 5);
    m_gap->setObjectName("bracketRunGap");
    m_gap->setAccessibleName(QStringLiteral("Keys of a { } group at most this far apart"));
    m_gapRow = new ControlRow(QStringLiteral("Space inside { }"), say(QStringLiteral("The most time between one key of a group and the next")), m_gap,
        Help{QStringLiteral("How close together keys must start to be one { } group."), QStringLiteral("Only very quick groups."),
             QStringLiteral("Slower rolled chords too."), QStringLiteral("60 ms suits most music.")});
    v->addWidget(m_gapRow);
    connect(m_chords, &QAbstractButton::toggled, this, [this](bool on) { m_value.chords = on; emit changed(m_value); });
    connect(m_runs, &QAbstractButton::toggled, this, [this](bool on) { m_value.runs = on; refresh(); emit changed(m_value); });
    connect(m_gap, &NumberField::valueChanged, this, [this](int ms) {
        if (ms == m_value.runGapMs) return;
        m_value.runGapMs = ms;
        emit changed(m_value);
    });
    refresh();
}

void BracketOptions::setValue(const Midi::Brackets& value) {
    m_value = value;
    m_chords->setCheckedSilently(value.chords);
    m_runs->setCheckedSilently(value.runs);
    m_gap->setValue(value.runGapMs, false);
    refresh();
}

void BracketOptions::refresh() { m_gapRow->setVisible(m_value.runs); }
