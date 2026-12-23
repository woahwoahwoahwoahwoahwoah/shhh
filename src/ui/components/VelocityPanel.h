#pragma once
#include "core/Velocity.h"

#include <QDialog>
#include <QWidget>

class Dropdown;
class NumberField;
class SliderField;
class QLabel;
class QStackedWidget;
class SegmentedControl;
class Slider;
class Toggle;

class VelocityCurve : public QWidget {
    Q_OBJECT
public:
    explicit VelocityCurve(bool editable, QWidget* parent = nullptr);
    QVector<Velocity::Point> points() const { return m_points; }
    void setPoints(const QVector<Velocity::Point>& points);
    bool smooth() const { return m_smooth; }
    void setSmooth(bool on);
    QSize sizeHint() const override { return m_editable ? QSize(520, 260) : QSize(200, 56); }
signals:
    void changed();
    void clicked();
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
private:
    QRectF plot() const;
    QPointF at(const Velocity::Point& p) const;
    int pointAt(const QPointF& pos) const;
    Velocity::Point valueAt(const QPointF& pos) const;
    bool m_editable;
    bool m_smooth = false;
    QVector<Velocity::Point> m_points;
    int m_drag = -1;
};

class VelocityCurveDialog : public QDialog {
    Q_OBJECT
public:
    VelocityCurveDialog(const QVector<Velocity::Point>& points, bool smooth, QWidget* parent = nullptr);
    QVector<Velocity::Point> points() const;
    bool smooth() const;
private:
    void showPreset();
    void readout();
    VelocityCurve* m_curve;
    Dropdown* m_preset;
    Toggle* m_smooth;
    QLabel* m_readout;
};

class VelocityPanel : public QWidget {
    Q_OBJECT
public:
    enum class Part { Basic, Full };
    explicit VelocityPanel(Part part = Part::Basic, QWidget* parent = nullptr);
private:
    void sync();
    void save(const Velocity::Settings& s);
    Part m_part;
    Velocity::Settings m_shown;
    Toggle* m_on = nullptr;
    QLabel* m_offText = nullptr;
    Dropdown* m_mode = nullptr;
    QStackedWidget* m_pages = nullptr;
    SliderField* m_fallback = nullptr;
    Slider* m_constant = nullptr;
    QLabel* m_constantText = nullptr;
    SliderField* m_min = nullptr;
    SliderField* m_max = nullptr;
    Dropdown* m_shape = nullptr;
    SliderField* m_from = nullptr;
    SliderField* m_to = nullptr;
    VelocityCurve* m_curve = nullptr;
    Dropdown* m_curvePreset = nullptr;
    Toggle* m_curveSmooth = nullptr;
    SliderField* m_speedMin = nullptr;
    SliderField* m_speedMax = nullptr;
    QWidget* m_moreBox = nullptr;
    QLabel* m_moreTitle = nullptr;
    QStackedWidget* m_more = nullptr;
    SliderField* m_step = nullptr;
    NumberField* m_wave = nullptr;
    NumberField* m_every = nullptr;
    Slider* m_sensitivity = nullptr;
    Slider* m_response = nullptr;
    Slider* m_smoothing = nullptr;
};
