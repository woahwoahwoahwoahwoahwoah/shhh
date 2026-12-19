#pragma once
#include "core/Midi.h"

#include <QWidget>

class ControlRow;
class Dropdown;
class NumberField;
class Toggle;

namespace KeyRange {
Dropdown* make(int keys);
int chosen(const Dropdown* d);
void show(Dropdown* d, int keys);
QString summary();
QString help();
}

class BracketOptions : public QWidget {
    Q_OBJECT
public:
    explicit BracketOptions(const Midi::Brackets& start, bool compact = false, QWidget* parent = nullptr);
    Midi::Brackets value() const { return m_value; }
    void setValue(const Midi::Brackets& value);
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
