#pragma once
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

class QPropertyAnimation;

class DesktopNotice : public QWidget {
    Q_OBJECT
public:
    DesktopNotice(int kind, const QString& message, const QString& icon, const QString& title);
    int kind() const { return m_kind; }
    QString message() const { return m_message; }
    QString title() const { return m_title; }
    void moveTo(const QPoint& at, bool animate);
    void dismiss();
    bool dismissing() const { return m_dismissing; }
    bool hiddenFromCapture() const;
    int margin() const { return testAttribute(Qt::WA_TranslucentBackground) ? kShadow : 0; }
    void refit();
    static constexpr int kShadow = 12;
    static constexpr int kWidth = 360;
signals:
    void gone(DesktopNotice* self);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void showEvent(QShowEvent* e) override;
private:
    QRectF card() const;
    int m_kind;
    int m_cardHeight = 64;
    QString m_message, m_icon, m_title;
    QTimer m_life;
    qint64 m_remaining = 0;
    bool m_hover = false, m_dismissing = false;
    QPropertyAnimation* m_move = nullptr;
};

class DesktopNotices : public QObject {
    Q_OBJECT
public:
    static DesktopNotices& instance();
    bool enabled() const;
    void setEnabled(bool on);
    bool streamable() const;
    void setStreamable(bool on);
    static bool captureHidingSupported();
    static QString captureNote();
    bool show(int kind, const QString& message, const QString& icon = {}, const QString& title = {});
    bool route(int kind, const QString& message, const QString& icon = {});
    std::function<bool()> windowInFront;
    QVector<DesktopNotice*> shown() const;
    void closeAll();
    static constexpr int kMaxShown = 3;
signals:
    void changed();
private:
    DesktopNotices() = default;
    void relayout(bool animate);
    QVector<QPointer<DesktopNotice>> m_shown;
};
