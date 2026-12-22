#pragma once
#include <QFrame>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <functional>

class QWidgetAction;
class Tween;

class Menu : public QMenu {
    Q_OBJECT
public:
    explicit Menu(QWidget* parent = nullptr);
    QAction* add(const QString& text, const QString& icon = {}, const QString& shortcut = {},
                 std::function<void()> callback = {}, bool danger = false, bool reserveIcon = false);
    QAction* addChoice(const QString& title, const QString& description, bool current, std::function<void()> callback);
    QWidgetAction* addWidget(QWidget* w);
    void popupBelow(QWidget* anchor, bool alignRight = false);
    static constexpr int kMaxRows = 14;
    static constexpr int kMaxWidth = 340;
    bool scrolls() const;
    bool moreAbove() const;
    bool moreBelow() const;
    void scrollRows(int rows);
    void ensureVisible(QAction* a);
    QSize sizeHint() const override;
protected:
    bool event(QEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
private:
    void updateCap();
    void updateBands();
    void fit(QAction* a);
    bool m_fitting = false;
    int scrollOffset() const;
    void scrollTo(int offset);
    QAction* edgeRow(bool last) const;
    int margin() const;
    int m_wheel = 0;
    bool m_hasPanel = false;
    QWidget* m_up = nullptr;
    QWidget* m_down = nullptr;
};

class TooltipKeeper : public QObject {
    Q_OBJECT
public:
    static void install();
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    using QObject::QObject;
    void fit(QWidget* tip);
    bool m_fitting = false;
};

class Toast : public QWidget {
    Q_OBJECT
public:
    static constexpr int Shadow = 14;
    Toast(QWidget* parent, int kind, const QString& message, const QString& icon);
    double progress = 0.0;
    Tween* tween;
    QTimer* life;
    int kind() const { return m_kind; }
    QString message() const { return m_message; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    int m_kind;
    QString m_message, m_icon;
};

class ToastHost : public QWidget {
    Q_OBJECT
public:
    explicit ToastHost(QWidget* parent);
    void showToast(int kind, const QString& message, const QString& icon);
    static int lifetime(int kind);
    void relayout();
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    void dismiss(Toast* t, bool fast = false);
    QVector<QPointer<Toast>> m_toasts;
};
