#pragma once
#include <QString>
#include <QVector>

class DelayPattern {
public:
    static constexpr int kMaxMs = 10000;
    struct Item { int min = 0; int max = 0; int count = 1; };

    DelayPattern() = default;
    explicit DelayPattern(int fixedMs) { if (fixedMs >= 0) m_items.push_back({fixedMs, fixedMs, 1}); }
    static bool parse(const QString& text, DelayPattern* out, QString* error = nullptr, int* errorPos = nullptr);
    static DelayPattern parseOr(const QString& text, const DelayPattern& fallback);

    QString toString() const;
    bool isEmpty() const { return m_items.isEmpty(); }
    bool randomized() const;
    int length() const;
    int at(int position, quint64 seed) const;
    int minValue() const;
    int maxValue() const;
    const QVector<Item>& items() const { return m_items; }
    bool operator==(const DelayPattern& o) const { return toString() == o.toString(); }

private:
    QVector<Item> m_items;
};

quint64 mixSeed(quint64 x);
int seededRange(quint64 seed, int min, int max);
