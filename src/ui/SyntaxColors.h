#pragma once
#include "core/Notation.h"

#include <QColor>
#include <QHash>
#include <QObject>

enum class SyntaxRole {
    Note, ChordBracket, ChordNote, RunBracket, RunNote,
    DashLight, DashDark, BarLight, BarDark, Unsupported, Invalid,
    Count
};

class SyntaxColors : public QObject {
    Q_OBJECT
public:
    static SyntaxColors& instance();

    static QString key(SyntaxRole r);
    static QString name(SyntaxRole r);

    QColor color(SyntaxRole r) const;
    QColor defaultColor(SyntaxRole r) const;
    static QColor defaultFor(SyntaxRole r, const struct Palette& theme);
    QHash<int, QColor> overridesFor(const QString& themeId) const;
    void setOverridesFor(const QString& themeId, const QHash<int, QColor>& colors);
    bool isCustom(SyntaxRole r) const;
    bool anyCustom() const;
    void setColor(SyntaxRole r, const QColor& c);
    void reset(SyntaxRole r);
    void resetAll();

    QColor forKind(Notation::Syntax k) const;
    QColor played(const QColor& c, double amount = 1.0) const;

signals:
    void changed();

private:
    SyntaxColors();
    QHash<int, QColor>& overrides();
    const QHash<int, QColor>& overrides() const;
    void save(SyntaxRole r);
    QHash<QString, QHash<int, QColor>> m_byTheme;
};
