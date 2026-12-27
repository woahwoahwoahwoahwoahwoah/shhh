#pragma once
#include <QAbstractNativeEventFilter>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QWidget;

class FocusKeeper : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    explicit FocusKeeper(QWidget* window);
    ~FocusKeeper() override;
    static FocusKeeper* of(const QWidget* w);
    static void lend(QWidget* field);
    static void returned(QWidget* field);
    static bool stepAside();
    bool owns(const QWidget* w) const;
    bool typing() const { return m_field; }
    static constexpr int kIdleMs = 4000;
    static constexpr int kAnswerMs = 1500;
    void giveBackSoon(int ms = 0) { m_give.start(ms); }
    bool giveBack();
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override;
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    static QWidget* fieldAt(QWidget* w, bool* number);
    bool asks(const QWidget* dialog) const;
    bool inFront() const;
    void borrow(QWidget* field);
    void setField(QWidget* field);
    void standIn(bool on);
    void finish();
    void noteFront();
    void watchPopup();
    QWidget* m_window;
    QPointer<QWidget> m_field;
    bool m_standsIn = false;
    QTimer m_give, m_watch, m_idle;
    QElapsedTimer m_pressed;
    quintptr m_before = 0, m_frontAtOpen = 0;
};
