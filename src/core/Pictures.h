#pragma once
#include <QImage>
#include <QString>

namespace Pictures {
QImage readWithWindows(const QString& path, QString* error = nullptr);
}
