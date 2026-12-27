#pragma once
#include <QMargins>
#include <QString>

class QTextBrowser;
class QWidget;

QString readingCss();
QTextBrowser* readingView(const char* name);
QWidget* readingPane(QWidget* content, QMargins margins = QMargins(18, 16, 18, 16));
