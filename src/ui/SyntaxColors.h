#pragma once
#include "core/Notation.h"

#include <QColor>
#include <QHash>
#include <QObject>

// The color roles a user can change. Dash and bar runs are a light → dark
// pair; the five run lengths sit in between.
enum class SyntaxRole {
    Note, ChordBracket, ChordNote, RunBracket, RunNote,
    DashLight, DashDark, BarLight, BarDark, Unsupported, Invalid,
    Count
};

// Syntax colors: shhh's built-in defaults for the current theme, plus any
// colors the user picked (saved per theme). Everything that colors notation
// asks here, so a change shows up everywhere at once.
class SyntaxColors : public QObject {
    Q_OBJECT
public:
    static SyntaxColors& instance();

    static QString key(SyntaxRole r);
    static QString name(SyntaxRole r);

    QColor color(SyntaxRole r) const;          // what is used now
    QColor defaultColor(SyntaxRole r) const;   // built-in for the current theme
    static QColor defaultFor(SyntaxRole r, const struct Palette& theme);   // built-in for any theme
    // A theme's own note colors (the theme editor saves them with the theme).
    QHash<int, QColor> overridesFor(const QString& themeId) const;
    void setOverridesFor(const QString& themeId, const QHash<int, QColor>& colors);
    bool isCustom(SyntaxRole r) const;
    bool anyCustom() const;
    void setColor(SyntaxRole r, const QColor& c);
    void reset(SyntaxRole r);
    void resetAll();

    QColor forKind(Notation::Syntax k) const;   // color of a parsed character
    // A played note: the same color, eased toward grey (amount 0..1 animates the change).
    QColor played(const QColor& c, double amount = 1.0) const;

signals:
    void changed();

private:
    SyntaxColors();
    QHash<int, QColor>& overrides();
    const QHash<int, QColor>& overrides() const;
    void save(SyntaxRole r);
    QHash<QString, QHash<int, QColor>> m_byTheme;   // theme id -> role -> color
};
