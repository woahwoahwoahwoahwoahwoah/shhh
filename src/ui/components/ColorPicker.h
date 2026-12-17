#pragma once
#include "Controls.h"

#include <QColor>
#include <QWidget>

class QLineEdit;

// Small rounded color button; clicking opens a ColorPopover below it.
class ColorSwatch : public Interactive {
    Q_OBJECT
public:
    explicit ColorSwatch(const QColor& color = Qt::white, QWidget* parent = nullptr);
    QColor color() const { return m_color; }
    void setColor(const QColor& c) { m_color = c; update(); }
    void setDefaultColor(const QColor& c) { m_default = c; }
signals:
    void picked(const QColor& color);
    void resetRequested();
protected:
    void paintEvent(QPaintEvent*) override;
private:
    void openPopover();
    QColor m_color, m_default;
};

// Preset grid, hex field, "More colors…" (full picker) and "Use default".
class ColorPopover : public QWidget {
    Q_OBJECT
public:
    ColorPopover(const QColor& current, const QColor& fallback, QWidget* parent = nullptr);
signals:
    void picked(const QColor& color);
    void resetRequested();
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QLineEdit* m_hex;
};
