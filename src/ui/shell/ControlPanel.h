#pragma once
#include <QTimer>
#include <QWidget>
#include <functional>

class QLabel;
class QGraphicsOpacityEffect;
class QScrollArea;
class Button;
class Tween;

class ControlPanel : public QWidget {
    Q_OBJECT
public:
    explicit ControlPanel(QWidget* anchor);
    void popup();
    void dismiss();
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
    double m_shown = 0;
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
    static constexpr int kShadow = 14;
    static constexpr int kWidth = 368;
};
