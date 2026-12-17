#pragma once
#include "core/Midi.h"

#include <QWidget>

class ControlRow;
class NumberField;
class Toggle;

// What an import puts in [ ] and { }: the same rows, with the same words, for a MIDI file, a PDF
// and a recording. Each importer keeps its own choice. `compact`: names only (beside a preview);
// what each does is under its ⓘ.
class BracketOptions : public QWidget {
    Q_OBJECT
public:
    explicit BracketOptions(const Midi::Brackets& start, bool compact = false, QWidget* parent = nullptr);
    Midi::Brackets value() const { return m_value; }
    void setValue(const Midi::Brackets& value);  // shown without `changed`
signals:
    void changed(const Midi::Brackets& value);
private:
    void refresh();
    Midi::Brackets m_value;
    Toggle* m_chords = nullptr;
    Toggle* m_runs = nullptr;
    NumberField* m_gap = nullptr;
    ControlRow* m_gapRow = nullptr;
};
