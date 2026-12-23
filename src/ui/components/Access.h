#pragma once
#include <QString>
#include <QVariant>

class QWidget;

void teachScreenReaders();
void tellChoice(QWidget* w, int index);
void tellValue(QWidget* w, const QVariant& value);
void tellName(QWidget* w);
void nameControl(QWidget* control, const QString& name);
