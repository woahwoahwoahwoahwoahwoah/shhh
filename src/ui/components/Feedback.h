#pragma once
#include <QFrame>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <functional>

class QWidgetAction;
class Tween;

// Rounded, translucent popup menu used for every dropdown and context menu in the app. It
// fades in (unless motion is reduced); destructive items are red.
class Menu : public QMenu {
    Q_OBJECT
public:
    explicit Menu(QWidget* parent = nullptr);
    QAction* add(const QString& text, const QString& icon = {}, const QString& shortcut = {},
                 std::function<void()> callback = {}, bool danger = false, bool reserveIcon = false);
    // A choice with a line saying what it does; the current one is checked.
    QAction* addChoice(const QString& title, const QString& description, bool current, std::function<void()> callback);
    QWidgetAction* addWidget(QWidget* w);
    // Below the anchor — or above it, when there's more room there — and never off the screen.
    void popupBelow(QWidget* anchor, bool alignRight = false);
    // At most this many rows show at once — fewer on a screen too low for them; a longer menu
    // scrolls (wheel, keys, or its arrows), the row under the pointer or the keyboard always in view.
    static constexpr int kMaxRows = 14;
    bool scrolls() const;   // longer than it shows
    bool moreAbove() const; // rows out of view, above or below
    bool moreBelow() const;
    void scrollRows(int rows);             // down (or up, negative), as far as there are any
    void ensureVisible(QAction* a);        // scrolled just enough for it to be in view
    QSize sizeHint() const override;       // never taller than it may get, so it opens where it belongs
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
    int scrollOffset() const;              // how far it's scrolled: 0 (the top) or less
    void scrollTo(int offset);
    QAction* edgeRow(bool last) const;     // the first or last row shown
    int margin() const;                    // its frame: above the first row, and under the last
    int m_wheel = 0;                       // wheel turned, not yet a whole row
    bool m_hasPanel = false;               // holds a widget of its own (addWidget)
    QWidget* m_up = nullptr;               // the arrows at its top and bottom, over the rows
    QWidget* m_down = nullptr;
};

// Tooltips stay inside shhh's window they belong to: a long one wraps to the window's width,
// and one that would cross an edge moves in (above the pointer, near the bottom).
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
    // Bottom-right, newest at the bottom, at most three. A repeat of a message already
    // showing refreshes it instead of stacking. Errors stay longest.
    void showToast(int kind, const QString& message, const QString& icon);
    static int lifetime(int kind);
    void relayout();
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    void dismiss(Toast* t, bool fast = false);
    QVector<QPointer<Toast>> m_toasts;
};
