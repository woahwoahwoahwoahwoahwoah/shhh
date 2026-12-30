#pragma once
#include "Controls.h"

class ConfigPick : public Dropdown {
    Q_OBJECT
public:
    explicit ConfigPick(const char* name, QWidget* parent = nullptr);
private:
    void sync();
    QStringList m_ids;
};
