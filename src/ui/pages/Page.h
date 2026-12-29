#pragma once
#include "ui/components/Containers.h"

#include <QScrollArea>

class QHBoxLayout;
class QVBoxLayout;
class QGraphicsOpacityEffect;
class PageHeader;
class Tween;

class Page : public SteadyScroll {
    Q_OBJECT
public:
    Page(const QString& key, const QString& title, const QString& subtitle, int maxWidth = 1120, QWidget* parent = nullptr);
    QString key() const { return m_key; }
    QString title() const { return m_title; }
    void animateIn();
    virtual void activated() {}

protected:
    QVBoxLayout* body() const { return m_body; }
    PageHeader* header() const { return m_header; }
    void finish();
    void setCompact();
    void setTight();
    void setFull();
    QVBoxLayout* addFooter();
    QWidget* footer() const { return m_footer; }
    int topSpace() const { return m_top; }
    int bottomSpace() const { return m_bottom; }
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void setEnter(double v);
    void placeFooter();
    QWidget* m_footer = nullptr;
    QHBoxLayout* m_footerRow = nullptr;
    int m_maxWidth, m_footerHeight = 0;
    QString m_key, m_title;
    QHBoxLayout* m_outer;
    QVBoxLayout* m_body;
    PageHeader* m_header;
    QGraphicsOpacityEffect* m_fx = nullptr;
    Tween* m_enter;
    int m_side = 40;
    int m_top = Top, m_bottom = 48;
    bool m_compact = false;
    bool m_full = false;
    static constexpr int Top = 32;
};
