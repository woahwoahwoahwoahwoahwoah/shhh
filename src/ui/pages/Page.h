#pragma once
#include "ui/components/Containers.h"

#include <QScrollArea>

class QHBoxLayout;
class QVBoxLayout;
class QGraphicsOpacityEffect;
class PageHeader;
class Tween;

// Base for every section: scrolling, centered column, header and entrance motion.
// Subclasses build their content in their constructor using body() and header().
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
    void finish(); // call at the end of a subclass constructor
    void resizeEvent(QResizeEvent* e) override;

private:
    void setEnter(double v);
    QString m_key, m_title;
    QHBoxLayout* m_outer;
    QVBoxLayout* m_body;
    PageHeader* m_header;
    QGraphicsOpacityEffect* m_fx = nullptr;
    Tween* m_enter;
    int m_side = 40;
    static constexpr int Top = 32;
};
