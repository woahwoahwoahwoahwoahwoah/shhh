#pragma once
#include "ui/components/Controls.h"

class QHBoxLayout;

class CategoryTab : public Interactive {
    Q_OBJECT
public:
    CategoryTab(const QString& text, const QString& icon, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_icon;
};

class CategoryTabs : public QWidget {
    Q_OBJECT
public:
    explicit CategoryTabs(QWidget* parent = nullptr);
    void add(CategoryTab* tab);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QHBoxLayout* m_row;
};
