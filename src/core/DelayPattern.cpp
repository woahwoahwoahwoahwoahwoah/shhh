#include "DelayPattern.h"

#include <QStringList>
#include <algorithm>

quint64 mixSeed(quint64 x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

int seededRange(quint64 seed, int min, int max) {
    if (min > max) std::swap(min, max);
    if (min == max) return min;
    const quint64 span = quint64(max - min) + 1;
    return min + int(mixSeed(seed) % span);
}

bool DelayPattern::parse(const QString& text, DelayPattern* out, QString* error, int* errorPos) {
    auto fail = [&](int pos, const QString& msg) {
        if (error) *error = msg;
        if (errorPos) *errorPos = pos;
        return false;
    };
    DelayPattern result;
    const QString t = text;
    int i = 0, itemNo = 0;
    auto skipSpace = [&] { while (i < t.size() && t[i].isSpace()) ++i; };
    auto number = [&](int* value) {
        skipSpace();
        const int start = i;
        while (i < t.size() && t[i].isDigit()) ++i;
        if (i == start) return false;
        bool ok = false;
        const int v = t.mid(start, i - start).toInt(&ok);
        if (!ok) return false;
        *value = v;
        return true;
    };
    skipSpace();
    if (i >= t.size()) { if (out) *out = result; return true; }   // empty: no pattern
    while (true) {
        ++itemNo;
        Item item;
        const int itemStart = i;
        if (!number(&item.min))
            return fail(i, QStringLiteral("Delay %1: expected a number of milliseconds").arg(itemNo));
        item.max = item.min;
        skipSpace();
        if (i < t.size() && t[i] == u'-') {
            ++i;
            if (!number(&item.max)) return fail(i, QStringLiteral("Delay %1: a range needs a number after the dash, like 30-50").arg(itemNo));
            if (item.max < item.min) return fail(itemStart, QStringLiteral("Delay %1: the range %2-%3 goes backwards").arg(itemNo).arg(item.min).arg(item.max));
            skipSpace();
        }
        if (i < t.size() && (t[i] == u'*' || t[i] == u'x' || t[i] == u'×')) {
            ++i;
            if (!number(&item.count) || item.count < 1)
                return fail(i, QStringLiteral("Delay %1: a repeat count needs a whole number, like 80*3").arg(itemNo));
            if (item.count > 1000) return fail(i, QStringLiteral("Delay %1: repeat counts go up to 1000").arg(itemNo));
            skipSpace();
        }
        if (item.max > kMaxMs) return fail(itemStart, QStringLiteral("Delay %1: delays go up to %2 ms").arg(itemNo).arg(kMaxMs));
        result.m_items.push_back(item);
        if (result.m_items.size() > 256) return fail(i, QStringLiteral("A pattern can have up to 256 delays"));
        if (i >= t.size()) break;
        if (t[i] != u';') return fail(i, QStringLiteral("Unexpected “%1”: separate delays with ;").arg(t[i]));
        ++i;
        skipSpace();
        if (i >= t.size()) break;   // a trailing ; is fine
    }
    if (out) *out = result;
    return true;
}

DelayPattern DelayPattern::parseOr(const QString& text, const DelayPattern& fallback) {
    DelayPattern p;
    return parse(text, &p) ? p : fallback;
}

QString DelayPattern::toString() const {
    QStringList parts;
    for (const Item& it : m_items) {
        QString s = it.min == it.max ? QString::number(it.min) : QStringLiteral("%1-%2").arg(it.min).arg(it.max);
        if (it.count > 1) s += QStringLiteral("*%1").arg(it.count);
        parts << s;
    }
    return parts.join(QStringLiteral(";"));
}

bool DelayPattern::randomized() const {
    return std::any_of(m_items.begin(), m_items.end(), [](const Item& i) { return i.min != i.max; });
}

int DelayPattern::length() const {
    int n = 0;
    for (const Item& it : m_items) n += it.count;
    return n;
}

int DelayPattern::at(int position, quint64 seed) const {
    if (m_items.isEmpty()) return 0;
    int p = position % length();
    if (p < 0) p += length();
    for (const Item& it : m_items) {
        if (p < it.count) return seededRange(mixSeed(seed ^ quint64(position) * 0x2545F4914F6CDD1Dull), it.min, it.max);
        p -= it.count;
    }
    return 0;
}

int DelayPattern::minValue() const {
    int v = m_items.isEmpty() ? 0 : kMaxMs;
    for (const Item& it : m_items) v = std::min(v, it.min);
    return v;
}

int DelayPattern::maxValue() const {
    int v = 0;
    for (const Item& it : m_items) v = std::max(v, it.max);
    return v;
}
