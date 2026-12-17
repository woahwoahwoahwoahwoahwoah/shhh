#pragma once
#include <QTimer>
#include <QWidget>
#include <functional>

class QLabel;
class QGraphicsOpacityEffect;
class QScrollArea;
class Button;
class Tween;

// The Control Panel (the round button at the top right; it was "Local profile"): a second way
// around shhh, inside the window, under the button that opens it —
//   Now playing       the sheet loaded and how far along; load another, open it in the
//                     Autoplayer, the Visual Viewer or Sheets
//   Recording         Record / Pause / Stop, and the recordings kept
//   Floating viewers  open any of them; show, hide or close them all
//   Go to             the pages used most
//   Quick actions     on top, Focus Mode, the sheets and data folders, Themes, Backups
// with the command palette and Settings at its top and Exit shhh at its foot. It eases in and
// out; Esc, the button again or a click elsewhere in the window closes it. When the window is
// short, its content scrolls.
class ControlPanel : public QWidget {
    Q_OBJECT
public:
    explicit ControlPanel(QWidget* anchor);
    void popup();                      // eases in under its anchor
    void dismiss();                    // eases out, then goes
    bool closing() const { return m_closing; }
protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    void sync();
    void place();
    QWidget* section(const QString& title, QWidget* trailing = nullptr);
    void act(const std::function<void()>& fn, bool close = true);
    QWidget* m_anchor;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_content = nullptr;
    QGraphicsOpacityEffect* m_fade = nullptr;
    Tween* m_tween = nullptr;
    double m_shown = 0;                // 0 hidden … 1 shown
    bool m_closing = false;
    QLabel* m_sheet = nullptr;
    QLabel* m_sheetWhere = nullptr;
    QWidget* m_progress = nullptr;
    QLabel* m_recState = nullptr;
    QWidget* m_recDot = nullptr;
    Button* m_record = nullptr;
    Button* m_pause = nullptr;
    QLabel* m_floaters = nullptr;
    Button* m_showAll = nullptr;
    Button* m_onTop = nullptr;
    QTimer m_tick;
    static constexpr int kShadow = 14;   // room around the panel for its shadow
    static constexpr int kWidth = 368;
};
