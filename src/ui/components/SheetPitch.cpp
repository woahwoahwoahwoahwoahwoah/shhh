#include "SheetPitch.h"
#include "Feedback.h"
#include "core/Notation.h"
#include "core/Preferences.h"

#include <QGridLayout>
#include <QLabel>
#include <QVBoxLayout>

SheetPitchButton::SheetPitchButton(QWidget* parent) : Button(QStringLiteral("Transpose sheet"), "transpose", Button::Ghost, true, parent) {
    setObjectName("sheetPitch");
    setToolTip(QStringLiteral("Move every note of this sheet up or down, by semitones (Transpose) or octaves (Octave). The chords, runs, "
                              "spacing and lines stay as they are, and each step can be undone."));
    connect(this, &QAbstractButton::clicked, this, &SheetPitchButton::openPanel);
}

void SheetPitchButton::resetMoved() {
    m_semis = 0;
    m_octaves = 0;
    refreshLabel();
}

void SheetPitchButton::refreshLabel() {
    const int total = m_semis + 12 * m_octaves;
    setText(total == 0 ? QStringLiteral("Transpose sheet")
                       : QStringLiteral("Transpose sheet · %1%2").arg(total > 0 ? QStringLiteral("+") : QString()).arg(total));
    updateGeometry();
    update();
}

bool SheetPitchButton::canMove(int semitones) const {
    if (semitones == 0 || !sheetText) return false;
    if (Preferences::instance().keepInRange()) {
        const Notation::Sheet s = Notation::parse(sheetText());
        return !s.events.isEmpty();
    }
    const QPair<int, int> range = Notation::shiftRange(sheetText());
    return semitones < 0 ? semitones >= range.first : semitones <= range.second;
}

bool SheetPitchButton::apply(int semitones) {
    if (semitones == 0 || !shift) return false;
    if (!shift(semitones)) return false;
    emit moved();
    return true;
}

bool SheetPitchButton::transposeBy(int semitones) {
    if (!apply(semitones)) return false;
    m_semis += semitones;
    refreshLabel();
    return true;
}

bool SheetPitchButton::octaveBy(int octaves) {
    if (!apply(12 * octaves)) return false;
    m_octaves += octaves;
    refreshLabel();
    return true;
}

bool SheetPitchButton::moveBack() {
    const int total = m_semis + 12 * m_octaves;
    if (total == 0) return true;
    if (!apply(-total)) return false;
    m_semis = 0;
    m_octaves = 0;
    refreshLabel();
    return true;
}

void SheetPitchButton::openPanel() {
    Menu menu(this);
    auto* panel = new QWidget;
    panel->setObjectName("sheetPitchPanel");
    panel->setMinimumWidth(300);
    auto* v = new QVBoxLayout(panel);
    v->setContentsMargins(14, 10, 14, 10);
    v->setSpacing(8);
    v->addWidget(makeLabel(QStringLiteral("The whole sheet"), 13, QFont::DemiBold));
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(6);
    struct Row { QString name, unit; int step; };
    const Row rows[] = {{QStringLiteral("Transpose"), QStringLiteral("semitone"), 1}, {QStringLiteral("Octave"), QStringLiteral("octave"), 12}};
    QVector<std::function<void()>> syncs;
    int r = 0;
    for (const Row& row : rows) {
        grid->addWidget(makeLabel(row.name, 12, QFont::Medium, "2"), r, 0);
        auto* down = new IconButton("minus", QStringLiteral("The whole sheet a%1 %2 down").arg(row.step == 1 ? QString() : QStringLiteral("n"), row.unit), 26, 14);
        auto* value = makeLabel({}, 15, QFont::DemiBold);
        value->setAlignment(Qt::AlignCenter);
        value->setMinimumWidth(44);
        auto* up = new IconButton("plus", QStringLiteral("The whole sheet a%1 %2 up").arg(row.step == 1 ? QString() : QStringLiteral("n"), row.unit), 26, 14);
        down->setObjectName(QStringLiteral("sheet%1Down").arg(row.name));
        up->setObjectName(QStringLiteral("sheet%1Up").arg(row.name));
        value->setObjectName(QStringLiteral("sheet%1Value").arg(row.name));
        const int step = row.step;
        connect(down, &QAbstractButton::clicked, panel, [this, step] { step == 1 ? transposeBy(-1) : octaveBy(-1); });
        connect(up, &QAbstractButton::clicked, panel, [this, step] { step == 1 ? transposeBy(1) : octaveBy(1); });
        grid->addWidget(down, r, 1);
        grid->addWidget(value, r, 2);
        grid->addWidget(up, r, 3);
        syncs << [this, step, down, up, value] {
            const int n = step == 1 ? m_semis : m_octaves;
            value->setText(n > 0 ? QStringLiteral("+%1").arg(n) : QString::number(n));
            down->setEnabled(canMove(-step));
            up->setEnabled(canMove(step));
            const QString off = QStringLiteral("A note would go past the keyboard. Turn on Keep transposed notes in range (Settings › Playback) to allow it");
            down->setToolTip(down->isEnabled() ? QStringLiteral("Every note %1 down").arg(step == 1 ? QStringLiteral("a semitone") : QStringLiteral("an octave")) : off);
            up->setToolTip(up->isEnabled() ? QStringLiteral("Every note %1 up").arg(step == 1 ? QStringLiteral("a semitone") : QStringLiteral("an octave")) : off);
        };
        ++r;
    }
    grid->setColumnStretch(0, 1);
    v->addLayout(grid);
    auto* note = makeLabel({}, 11, QFont::Normal, "3", true);
    note->setObjectName("sheetPitchNote");
    v->addWidget(note);
    auto* back = new Button(QStringLiteral("Back to where it was"), "undo", Button::Ghost, true);
    back->setObjectName("sheetPitchBack");
    connect(back, &QAbstractButton::clicked, panel, [this] { moveBack(); });
    v->addWidget(back, 0, Qt::AlignLeft);
    auto sync = [this, syncs, note, back] {
        for (const auto& s : syncs) s();
        const bool fold = Preferences::instance().keepInRange();
        note->setText(fold ? QStringLiteral("Every note moves; brackets, runs and spacing stay. Notes pushed past the keyboard move by octaves "
                                            "into range. Each step can be undone.")
                           : QStringLiteral("Every note moves; brackets, runs and spacing stay. A step that would push a note past the "
                                            "keyboard is off. Each step can be undone."));
        back->setEnabled(m_semis || m_octaves);
    };
    sync();
    connect(this, &SheetPitchButton::moved, panel, sync);
    menu.addWidget(panel);
    menu.popupBelow(this);
}
