#pragma once
#include "Controls.h"

class TargetPicker : public Dropdown {
    Q_OBJECT
public:
    explicit TargetPicker(QWidget* parent = nullptr);
    void refresh();
private:
    QStringList m_exes, m_titles;
};
