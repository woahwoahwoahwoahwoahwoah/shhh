#pragma once
#include "ui/components/Containers.h"

#include <QList>
#include <QPointer>
#include <QStringList>

class Dropdown;
class QLabel;
class QSpinBox;
class QStackedWidget;
class RangeControl;
class SegmentedControl;
class SliderField;
class TabBar;
class Toggle;
class Button;
class BriefRow;
class FieldGroup;
class IconButton;
class KeyRecorder;

QString sustainWarning();

class SessionBox : public Card {
    Q_OBJECT
public:
    explicit SessionBox(bool floating = false, QWidget* parent = nullptr);
    ~SessionBox() override;
    bool floating() const { return m_floating; }
    void showTab(int i, bool animate);
    int tab() const;
    TabBar* tabs() const { return m_tabs; }
    void refresh();
    static void setEditing(bool editing);
    static bool editing() { return s_editing; }
    static QList<SessionBox*> all();
    static constexpr int kHeight = 540, kGutter = 12;

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    void refreshSheets();
    void refreshProfiles();
    void refreshPresets();
    void refreshHumanization();
    void showGroup(QWidget* group);
    QString tabKey() const;

    static inline QList<QPointer<SessionBox>> s_boxes;
    static inline bool s_editing = false;
    bool m_floating = false;
    TabBar* m_tabs = nullptr;
    QStackedWidget* m_pages = nullptr;
    SegmentedControl* m_pressMode = nullptr;
    QWidget* m_pressRow = nullptr;
    Toggle* m_holdToRun = nullptr;
    BriefRow* m_holdRow = nullptr;
    QWidget* m_anyKeysRow = nullptr;
    Toggle* m_anyKeys = nullptr;
    Toggle* m_noDoubles = nullptr;
    Toggle* m_fullKeyboard = nullptr;
    Dropdown* m_profile = nullptr;
    QStringList m_profileIds;
    QLabel* m_profileNote = nullptr;
    SegmentedControl* m_timingMode = nullptr;
    BriefRow* m_timingRow = nullptr;
    BriefRow* m_humanizeRow = nullptr;
    BriefRow* m_humanizeEvery = nullptr;
    Toggle* m_humanizeParts[3] = {};
    BriefRow* m_humanizeRandom = nullptr;
    BriefRow* m_humanizeConfig = nullptr;
    QWidget* m_humanizeOffer = nullptr;
    SliderField* m_speed = nullptr;
    Button* m_speedReset = nullptr;
    QSpinBox* m_bpm = nullptr;
    QWidget* m_tempoRow = nullptr;
    RangeControl* m_transpose = nullptr;
    RangeControl* m_octave = nullptr;
    Toggle* m_smartTranspose = nullptr;
    QLabel* m_pitchNote = nullptr;
    FieldGroup* m_midiPlayGroup = nullptr;
    Toggle* m_keepMidi = nullptr;
    Toggle* m_sustain = nullptr;
    Dropdown* m_sustainMode = nullptr;
    KeyRecorder* m_pedalKey = nullptr;
    Toggle* m_sustainInverted = nullptr;
    QWidget* m_invertedRow = nullptr;
    QList<QWidget*> m_sustainRows;
    SliderField* m_sustainCutoff = nullptr;
    QLabel* m_sustainNote = nullptr;
    Dropdown* m_sheets = nullptr;
    QStringList m_sheetIds;
    Dropdown* m_preset = nullptr;
    QStringList m_presetIds;
    SegmentedControl* m_mode = nullptr;
    QWidget* m_targetBox = nullptr;
    QLabel* m_targetNote = nullptr;
    Toggle* m_autoResume = nullptr;
    QLabel* m_restartNote = nullptr;
};
