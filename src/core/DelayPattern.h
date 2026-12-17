#pragma once
#include <QString>
#include <QVector>

// A delay pattern: semicolon-separated delays in milliseconds, used by both Humanizers.
//
//   80                one value
//   40;60;80          a sequence; position 0 → 40, 1 → 60, 2 → 80, 3 → 40 again (it cycles)
//   30-50             a range: a value between 30 and 50, chosen per position
//   100*2;50          a repeat count: 100, 100, 50
//   0;20-30*3         combined
//
// Ranges are resolved with a seed, so the same seed always gives the same values: a
// preview shows exactly what playback will use. Patterns are Humanizer settings, never
// part of a sheet's notation, so sheets keep their established [chord] {run} meaning.
class DelayPattern {
public:
    static constexpr int kMaxMs = 10000;
    struct Item { int min = 0; int max = 0; int count = 1; };

    DelayPattern() = default;
    explicit DelayPattern(int fixedMs) { if (fixedMs >= 0) m_items.push_back({fixedMs, fixedMs, 1}); }
    // Parses `text`; on failure returns false and explains, with the character position.
    static bool parse(const QString& text, DelayPattern* out, QString* error = nullptr, int* errorPos = nullptr);
    static DelayPattern parseOr(const QString& text, const DelayPattern& fallback);

    QString toString() const;
    bool isEmpty() const { return m_items.isEmpty(); }
    bool randomized() const;
    int length() const;                     // positions before it repeats
    int at(int position, quint64 seed) const;   // empty pattern → 0
    int minValue() const;
    int maxValue() const;
    const QVector<Item>& items() const { return m_items; }
    bool operator==(const DelayPattern& o) const { return toString() == o.toString(); }

private:
    QVector<Item> m_items;
};

// Deterministic pseudo-random numbers for humanizing (SplitMix64).
quint64 mixSeed(quint64 x);
int seededRange(quint64 seed, int min, int max);   // inclusive; min > max is swapped
