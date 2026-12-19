#pragma once
#include "ui/components/Controls.h"

class PreviewChoice : public Interactive {
    Q_OBJECT
public:
    PreviewChoice(const QString& title, const QString& detail, bool current, QWidget* parent = nullptr);
    bool current() const { return m_current; }
    QSize sizeHint() const override { return {kWidth, kHeight}; }
    QSize minimumSizeHint() const override { return sizeHint(); }
    static constexpr int kWidth = 124, kHeight = 76;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_title, m_detail;
    bool m_current;
};
