#pragma once
#include "Page.h"

class Button;
class Card;
class ElidedLabel;
class HumanizationSettings;
class HumanizePicture;
class IconButton;
class QBoxLayout;
class QLabel;
class QScrollArea;
class SegmentedControl;
class StartStopButton;

class HumanizationPage : public Page {
    Q_OBJECT
public:
    HumanizationPage();
    void activated() override;
    HumanizePicture* picture() const { return m_picture; }
    bool sideBySide() const { return m_beside; }

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    class Frame;
    class Legend;
    class StageBar;
    class State;
    QWidget* buildSheetLine();
    QWidget* buildPicture();
    QWidget* buildActions();
    void arrange();
    void reload();
    void refresh();
    void refreshZoom();
    void start();

    QBoxLayout* m_columns;
    QWidget* m_line;
    QScrollArea* m_scroll;
    HumanizationSettings* m_settings;
    SegmentedControl* m_level;
    ElidedLabel* m_name;
    QLabel* m_size;
    State* m_state;
    SegmentedControl* m_shows;
    Legend* m_legend;
    IconButton *m_less, *m_more, *m_all;
    HumanizePicture* m_picture;
    QWidget* m_nothing;
    QWidget* m_tools;
    QLabel* m_summary;
    StartStopButton* m_start;
    Button* m_back;
    StageBar* m_stages;
    QLabel* m_why;
    QLabel* m_everyText;
    QString m_shownText;
    bool m_beside = true, m_stale = true;
};
