#pragma once
#include "ui/components/Controls.h"

#include <QHash>
#include <QRectF>
#include <QVector>
#include <QWidget>

class QButtonGroup;
class QScrollArea;

class NavItem : public Interactive {
    Q_OBJECT
public:
    NavItem(const QString& key, const QString& text, const QString& icon, bool checkable = true, QWidget* parent = nullptr);
    QString key() const { return m_key; }
    void setBadge(int n) { m_badge = n; update(); }
    void setDanger(bool on) { m_danger = on; update(); }   // red: the exit button
    void setProgress(double t);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_key, m_icon;
    int m_badge = 0;
    bool m_danger = false;
    double m_t = 1.0;
};

// Autoplayer status at the top of the sidebar; opens the Autoplayer.
class StatusChip : public Interactive {
    Q_OBJECT
public:
    explicit StatusChip(QWidget* parent = nullptr);
    void setProgress(double t);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    double m_t = 1.0;
};

class SidebarHeading : public QWidget {
    Q_OBJECT
public:
    // `first`: the top one (less room above it).
    explicit SidebarHeading(const QString& text, bool first = false, QWidget* parent = nullptr);
    void setProgress(double t) { m_t = t; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_text;
    double m_t = 1.0;
};

class Sidebar : public QWidget {
    Q_OBJECT
public:
    static constexpr int Expanded = 236;
    static constexpr int Collapsed = 64;

    explicit Sidebar(QWidget* parent = nullptr);
    bool collapsed() const { return m_collapsed; }
    void setCollapsed(bool collapsed, bool animate = true);
    void setActive(const QString& key);
    QString active() const { return m_active; }
    NavItem* item(const QString& key) const { return m_items.value(key); }
protected:
    void resizeEvent(QResizeEvent* e) override;

signals:
    void navigated(const QString& key);

private:
    NavItem* addNav(const QString& key, const QString& text, const QString& icon);
    SidebarHeading* addHeading(const QString& text);
    void applyWidth(double w);
    void placeIndicator(bool animate);

    bool m_collapsed = false;
    Tween* m_tween;
    QButtonGroup* m_group;
    QHash<QString, NavItem*> m_items;
    QList<NavItem*> m_allItems;
    StatusChip* m_status;
    QList<SidebarHeading*> m_headings;
    QWidget* m_indicator;          // accent bar beside the active page; glides between items
    Tween* m_indicatorTween;
    QString m_active;
    double m_indicatorY = -1;
    NavItem* m_toggle;
    NavItem* m_exit;
    QScrollArea* m_scroll;         // the categorized pages, which scroll when the window is short
};
