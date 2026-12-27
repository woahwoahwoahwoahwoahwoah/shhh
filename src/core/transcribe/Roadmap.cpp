#include "Roadmap.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <climits>

namespace Transcribe {

namespace {
enum class Sign { Start, EndingOpens, EndingCloses, RepeatEnd, Jump, Mark, Stop };

struct Step {
    Sign sign = Sign::Start;
    int measure = 0;
    int at = 0;
    int passes = 0;
    int played = 0;
};

struct Place {
    int section = -1, step = -1;
    bool isSet() const { return section >= 0; }
    bool operator==(const Place& o) const { return section == o.section && step == o.step; }
};

QVector<RoadEnding> separate(QVector<RoadEnding> endings) {
    std::stable_sort(endings.begin(), endings.end(), [](const RoadEnding& a, const RoadEnding& b) { return a.first < b.first; });
    QList<int> edges;
    for (const RoadEnding& e : endings) edges << e.first << e.last + 1;
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    QVector<RoadEnding> out;
    for (int i = 0; i + 1 < edges.size(); ++i) {
        RoadEnding piece{edges[i], edges[i + 1] - 1, {}, true};
        bool any = false;
        for (const RoadEnding& e : endings) {
            if (e.first > piece.first || e.last < piece.last) continue;
            if (!any) piece.passes = e.passes;
            else piece.passes.removeIf([&](int pass) { return !e.passes.contains(pass); });
            if (e.last == piece.last) piece.closed = e.closed;
            any = true;
        }
        if (any) out << piece;
    }
    return out;
}

class Reader {
public:
    Reader(const Roadmap& map) : m_map(map), m_endings(separate(map.endings)) { collect(); }
    QVector<int> order();

private:
    using Section = QVector<Step>;
    const Roadmap& m_map;
    QVector<RoadEnding> m_endings;
    QVector<Section> m_sections;
    QVector<int> m_order;

    void collect();
    const RoadMark& markOf(const Step& s) const { return m_map.measures[s.measure].marks[s.at]; }
    const RoadJump& jumpOf(const Step& s) const { return m_map.measures[s.measure].jumps[s.at]; }
    Place find(const QString& label, const Place& from) const;
};

void Reader::collect() {
    const int n = int(m_map.measures.size());
    Section section;
    int start = -1, open = -1, next = 0;
    auto add = [&](Sign sign, int measure, int at = 0) { section << Step{sign, measure, at, sign == Sign::Start ? 1 : 0, 0}; };
    auto close = [&](int measure) {
        if (open >= 0) add(Sign::EndingCloses, measure, open);
        open = -1;
    };
    for (int i = 0; i < n; ++i) {
        const RoadMeasure& m = m_map.measures[i];
        if (section.isEmpty()) { add(Sign::Start, i); start = 0; }
        if (next < m_endings.size() && m_endings[next].first == i) {
            close(i - 1);
            open = next++;
            add(Sign::EndingOpens, i, open);
        }
        if (m.repeatStart) {
            if (open >= 0 && m_endings[open].first != i) close(i - 1);
            add(Sign::Start, i);
            start = int(section.size()) - 1;
        }
        for (const bool atEnd : {false, true})
            for (int k = 0; k < m.marks.size(); ++k)
                if (m.marks[k].atEnd == atEnd) add(Sign::Mark, i, k);
        for (int k = 0; k < m.jumps.size(); ++k) {
            add(Sign::Jump, i, k);
            if (open < 0 || m.repeatEnd > 0) continue;
            const RoadEnding& e = m_endings[open];
            if (e.last < i || (e.last == i && !e.closed)) close(i);
        }
        if (m.repeatEnd > 0) {
            add(Sign::RepeatEnd, i);
            section[start].passes += m.repeatEnd - 1;
            close(i);
        }
        if (open >= 0 && m_endings[open].last == i && m_endings[open].closed) close(i);
        if (m.sectionEnd || i == n - 1) {
            close(i);
            add(Sign::Stop, i);
            m_sections << section;
            section.clear();
        }
    }
}

Place Reader::find(const QString& label, const Place& from) const {
    if (label.isEmpty()) return {};
    if (label == QLatin1String("start")) return {from.section, 0};
    if (label == QLatin1String("end")) return {from.section, int(m_sections[from.section].size()) - 1};
    auto is = [&](int section, int step) {
        const Step& s = m_sections[section][step];
        return s.sign == Sign::Mark && markOf(s).label == label;
    };
    for (int k = from.step - 1; k >= 0; --k) if (is(from.section, k)) return {from.section, k};
    for (int k = from.step + 1; k < m_sections[from.section].size(); ++k) if (is(from.section, k)) return {from.section, k};
    for (int s = from.section - 1; s >= 0; --s)
        for (int k = int(m_sections[s].size()) - 1; k >= 0; --k) if (is(s, k)) return {s, k};
    for (int s = from.section + 1; s < m_sections.size(); ++s)
        for (int k = 0; k < m_sections[s].size(); ++k) if (is(s, k)) return {s, k};
    return {};
}

QVector<int> Reader::order() {
    const int n = int(m_map.measures.size());
    Place until, then;
    const RoadJump* active = nullptr;
    bool lastPass = false;
    QSet<QPair<const RoadJump*, int>> taken;
    int guard = 0;
    const int most = n * 64 + 4096;

    for (int s = 0; s < m_sections.size(); ++s) {
        int pass = 1, region = 0, ending = -1, k = 1;
        int next = m_sections[s][0].measure;
        bool playing = true;
        until = then = {};
        lastPass = false;
        int madeFor = 1;

        auto passes = [&] { return m_sections[s][region].passes; };
        auto playThrough = [&](int measure) {
            while (playing && next <= measure && m_order.size() < most) m_order << next++;
        };
        auto begin = [&](int measure) { playing = measure < n; next = measure; madeFor = pass; };
        auto last = [&](int e) { const QList<int>& p = m_endings[e].passes; return p.isEmpty() ? 0 : *std::max_element(p.begin(), p.end()); };
        auto first = [&](int e) { const QList<int>& p = m_endings[e].passes; return p.isEmpty() ? 0 : *std::min_element(p.begin(), p.end()); };
        auto finalPass = [&] { return pass == passes() || (ending >= 0 && pass == last(ending)); };
        auto arrive = [&](const Place& at, bool fromFirstPass) {
            const Section& target = m_sections[at.section];
            ending = -1;
            region = 0;
            for (int j = 0; j < at.step; ++j) {
                if (target[j].sign == Sign::EndingOpens) ending = target[j].at;
                else if (target[j].sign == Sign::EndingCloses) ending = -1;
                else if (target[j].sign == Sign::Start) region = j;
            }
            const int chosen = ending < 0 ? 0 : fromFirstPass ? first(ending) : last(ending);
            pass = chosen ? chosen : fromFirstPass ? 1 : target[region].passes;
            s = at.section;
            k = at.step;
        };

        while (k < m_sections[s].size() && guard++ < most) {
            Section& section = m_sections[s];
            Step& step = section[k];
            if (step.sign == Sign::EndingOpens) {
                playThrough(step.measure - 1);
                ending = step.at;
                const RoadEnding& e = m_endings[ending];
                const bool after = pass > 1 && pass >= passes() && first(ending) > pass;
                if (!e.passes.contains(pass) && !after) {
                    int skipped = e.last;
                    do {
                        ++k;
                        const Sign passed = section[k].sign;
                        if (passed == Sign::Start || passed == Sign::RepeatEnd || passed == Sign::Jump) skipped = std::max(skipped, section[k].measure);
                    } while (section[k].sign != Sign::EndingCloses);
                    if (section[k + 1].sign != Sign::Stop) skipped = section[k].measure;
                    ending = -1;
                    begin(skipped + 1);
                    ++k;
                    continue;
                }
            } else if (step.sign == Sign::EndingCloses) {
                playThrough(step.measure);
                ending = -1;
            } else if (step.sign == Sign::Start) {
                if (!playing) {
                    begin(step.measure);
                    playThrough(step.measure);
                } else {
                    playThrough(step.measure - 1);
                    const int wanted = lastPass ? step.passes : 1;
                    if (madeFor != wanted) {
                        pass = wanted;
                        begin(step.measure);
                    }
                    playThrough(step.measure);
                    region = k;
                }
            } else if (step.sign == Sign::RepeatEnd) {
                playThrough(step.measure);
                ++step.played;
                if (pass < passes() && step.played < m_map.measures[step.measure].repeatEnd) {
                    playing = false;
                    do {
                        --k;
                        if (section[k].sign == Sign::EndingOpens) ending = -1;
                        else if (section[k].sign == Sign::EndingCloses) ending = section[k].at;
                    } while (k != region);
                    ++pass;
                    continue;
                }
            } else if (step.sign == Sign::Jump) {
                playThrough(step.measure);
                const RoadJump* jump = &jumpOf(step);
                if (active == jump) lastPass = false;
                const Place here{s, k};
                if ((pass >= passes() || (ending >= 0 && pass == last(ending))) && !taken.contains({jump, pass})) {
                    taken.insert({jump, pass});
                    const Place to = find(jump->to, here);
                    until = find(jump->until, here);
                    then = find(jump->then, here);
                    if (to.isSet()) {
                        active = jump;
                        arrive(to, jump->repeats);
                        lastPass = !jump->repeats;
                        Section& target = m_sections[s];
                        if (until.isSet())
                            for (int j = k + 1; j < target.size(); ++j)
                                if (target[j].sign == Sign::RepeatEnd && target[j].played)
                                    target[j].played = lastPass ? m_map.measures[target[j].measure].repeatEnd : 0;
                        if (ending >= 0 && pass < passes()) {
                            int reference = -1, counted = 1;
                            for (int j = region + 1; j < target.size() && target[j].sign != Sign::Start && counted < passes(); ++j) {
                                if (target[j].sign == Sign::EndingOpens) reference = last(target[j].at) < pass ? -1 : target[j].at;
                                else if (target[j].sign == Sign::RepeatEnd) {
                                    const int times = m_map.measures[target[j].measure].repeatEnd;
                                    if (reference >= 0) {
                                        const QList<int>& p = m_endings[reference].passes;
                                        target[j].played = times - int(std::count_if(p.begin(), p.end(), [&](int x) { return x >= pass; })) - 1;
                                    }
                                    counted += times - 1;
                                }
                            }
                        }
                        begin(target[k].measure);
                        playThrough(target[k].measure);
                        ++k;
                        continue;
                    }
                }
            } else if (step.sign == Sign::Mark) {
                playThrough(step.measure);
                if (until == Place{s, k} && finalPass()) {
                    until = {};
                    lastPass = false;
                    if (!then.isSet()) { playing = false; break; }
                    const Place to = then;
                    then = {};
                    arrive(to, true);
                    if (m_sections[s][region].measure != m_sections[s][k].measure) region = k;
                    begin(m_sections[s][k].measure);
                    playThrough(m_sections[s][k].measure);
                    ++k;
                    continue;
                }
            } else {
                playThrough(step.measure);
            }
            ++k;
        }
    }
    return m_order;
}
}

bool Roadmap::isPlain() const {
    return endings.isEmpty() && std::all_of(measures.begin(), measures.end(), [](const RoadMeasure& m) {
        return !m.repeatStart && m.repeatEnd <= 0 && m.jumps.isEmpty();
    });
}

QVector<int> Roadmap::order() const {
    if (!isPlain()) return measures.isEmpty() ? QVector<int>() : Reader(*this).order();
    QVector<int> all(measures.size());
    for (int i = 0; i < all.size(); ++i) all[i] = i;
    return all;
}

}
