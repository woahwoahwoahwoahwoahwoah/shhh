#include "ScoreLists.h"
#include "SheetExtract.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUrl>

using Players = ScoreListing::Players;

namespace {
QString encoded(const QString& path) { return QString::fromLatin1(QUrl::toPercentEncoding(path, "/")); }

QString unslug(QString s) { return s.replace(QLatin1Char('_'), QLatin1Char(' ')).simplified(); }

QString clean(QString s) {
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    s.replace(tag, QStringLiteral(" "));
    s.replace(QLatin1String("&amp;"), QLatin1String("&")).replace(QLatin1String("&middot;"), QLatin1String("·"));
    s = s.simplified();
    while (s.endsWith(QLatin1Char(';')) || s.endsWith(QLatin1Char(','))) s = s.chopped(1).trimmed();
    return s;
}

QString catalogueNumber(QString s) {
    static const QRegularExpression glued(QStringLiteral("\\b(Op|op|KV|K|S|M|L|D|Wq|Sz)\\.?(?=\\d)"));
    static const QRegularExpression pair(QStringLiteral("\\bOp\\. (\\d+)/(\\d+)"));
    static const QRegularExpression count(QStringLiteral("\\b([Nn]o)\\.(?=\\d)"));
    s = clean(s);
    s.replace(glued, QStringLiteral("\\1. "));
    s.replace(QRegularExpression(QStringLiteral("\\bop\\.")), QStringLiteral("Op."));
    s.replace(pair, QStringLiteral("Op. \\1 no. \\2"));
    s.replace(count, QStringLiteral("\\1. "));
    return s;
}

QString joined(const QStringList& parts, const QString& with = QStringLiteral(", ")) {
    QStringList out;
    for (const QString& p : parts) if (!p.isEmpty()) out << p;
    return out.join(with);
}

QString personName(const QString& sorted) {
    static const QRegularExpression aside(QStringLiteral("^(.*?)\\s*(\\(.*\\))$"));
    static const QRegularExpression alias(QStringLiteral("^(.*?) - aka (.*)$"));
    const qsizetype comma = sorted.indexOf(QLatin1Char(','));
    if (comma < 0) return sorted;
    const QString last = sorted.left(comma).trimmed();
    QString first = sorted.mid(comma + 1).trimmed(), extra;
    if (const auto m = aside.match(first); m.hasMatch()) {
        first = m.captured(1);
        extra = QLatin1Char(' ') + m.captured(2);
    } else if (const auto a = alias.match(first); a.hasMatch()) {
        first = a.captured(1);
        extra = QStringLiteral(" (%1)").arg(a.captured(2));
    }
    if (first.startsWith(QLatin1String("Queen "))) return sorted;
    const bool tied = first.endsWith(QChar(0x2019)) || first.endsWith(QLatin1Char('\''));
    return (first + (tied ? QString() : QStringLiteral(" ")) + last + extra).trimmed();
}

QVector<QStringList> table(const QByteArray& data, QChar separator) {
    QVector<QStringList> rows;
    QStringList row;
    QString cell;
    bool quoted = false, fresh = true;
    const QString text = QString::fromUtf8(data);
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c != QLatin1Char('"')) cell += c;
            else if (i + 1 < text.size() && text[i + 1] == QLatin1Char('"')) { cell += c; ++i; }
            else quoted = false;
            continue;
        }
        if (c == QLatin1Char('"') && fresh) { quoted = true; fresh = false; continue; }
        if (c == separator) { row << cell; cell.clear(); fresh = true; continue; }
        if (c == QLatin1Char('\r')) continue;
        if (c == QLatin1Char('\n')) {
            row << cell;
            if (row.size() > 1 || !row.first().isEmpty()) rows << row;
            row.clear();
            cell.clear();
            fresh = true;
            continue;
        }
        cell += c;
        fresh = false;
    }
    if (!cell.isEmpty() || !row.isEmpty()) rows << (row << cell);
    return rows;
}

class Records {
public:
    Records(const QByteArray& data, QChar separator) : m_rows(table(data, separator)) {
        if (m_rows.isEmpty()) return;
        for (int i = 0; i < m_rows.first().size(); ++i) m_columns.insert(m_rows.first()[i].trimmed(), i);
        m_rows.removeFirst();
    }
    int count() const { return int(m_rows.size()); }
    QString at(int row, const char* column) const {
        const int c = m_columns.value(QLatin1String(column), -1);
        return c < 0 ? QString() : m_rows[row].value(c);
    }
private:
    QVector<QStringList> m_rows;
    QHash<QString, int> m_columns;
};

QVector<ScoreListing> readLieder(const QByteArray& data) {
    QVector<ScoreListing> out;
    QString id;
    QHash<QString, QString> f;
    static const QRegularExpression counted(QStringLiteral("^\\d+[a-z]?_"));
    auto flush = [&] {
        const QStringList path = f.value(QStringLiteral("path")).split(QLatin1Char('/'));
        if (!id.isEmpty() && path.size() == 3) {
            ScoreListing s;
            s.id = QStringLiteral("lieder/") + id;
            const QString number = f.value(QStringLiteral("number"));
            QString title = path[2];
            if (!number.isEmpty()) title.remove(counted);
            s.title = catalogueNumber(f.contains(QStringLiteral("name")) ? f.value(QStringLiteral("name")) : unslug(title));
            s.composer = personName(unslug(path[0]));
            const QString set = path[1] == QLatin1String("_") ? QString() : catalogueNumber(unslug(path[1]));
            s.work = joined({set, !set.isEmpty() && !number.isEmpty() && number != QLatin1String("0") ? QStringLiteral("no. ") + number : QString()});
            s.words = f.value(QStringLiteral("lyricist"));
            const QString with = f.value(QStringLiteral("instruments"));
            s.players = with.isEmpty() ? Players::Song : with == QLatin1String("Piano") ? Players::Piano
                        : with.contains(QLatin1String("Piano")) ? Players::Song : Players::Ensemble;
            s.url = QStringLiteral("https://raw.githubusercontent.com/OpenScore/Lieder/main/scores/%1/lc%2.mscx").arg(encoded(path.join(QLatin1Char('/'))), id);
            s.page = QStringLiteral("https://musescore.com/openscore-lieder-corpus/scores/") + id;
            out << s;
        }
        f.clear();
    };
    for (const QByteArray& raw : data.split('\n')) {
        const QString line = QString::fromUtf8(raw);
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (line.isEmpty() || line[0] == QLatin1Char('#') || colon < 0) continue;
        if (line[0] != QLatin1Char(' ')) {
            flush();
            id = line.left(colon).trimmed();
            continue;
        }
        QString value = line.mid(colon + 1).trimmed();
        if (value.size() > 1 && (value[0] == QLatin1Char('\'') || value[0] == QLatin1Char('"')) && value.back() == value[0]) {
            const QChar quote = value[0];
            value = value.mid(1, value.size() - 2).replace(QString(2, quote), QString(quote));
        }
        f.insert(line.left(colon).trimmed(), value);
    }
    flush();
    return out;
}

QVector<ScoreListing> readQuartets(const QByteArray& data) {
    QVector<ScoreListing> out;
    const Records r(data, QLatin1Char('\t'));
    for (int i = 0; i < r.count(); ++i) {
        const QString id = r.at(i, "id"), path = r.at(i, "path");
        const QStringList parts = path.split(QLatin1Char('/'));
        if (id.isEmpty() || parts.size() < 2) continue;
        ScoreListing s;
        s.id = QStringLiteral("quartets/") + id;
        s.title = catalogueNumber(r.at(i, "name").isEmpty() ? unslug(parts.last()) : r.at(i, "name"));
        s.composer = personName(unslug(parts.first()));
        s.players = Players::Ensemble;
        s.url = QStringLiteral("https://raw.githubusercontent.com/OpenScore/StringQuartets/main/scores/%1/sq%2.mscx").arg(encoded(path), id);
        s.page = r.at(i, "link");
        out << s;
    }
    return out;
}

bool plainMovement(const QString& movement) {
    static const QSet<QString> words = {
        "adagio", "adagissimo", "affettuoso", "air", "aire", "alla", "allabreve", "allegretto", "allegro", "allemanda", "allemande", "andante", "andantino", "anglaise", "animato",
        "animé", "aria", "assai", "badinage", "balletto", "bourree", "capriccio", "cadenza", "canzon", "canzone", "chaconne", "christe", "ciaccona", "con", "corrente", "courante", "credo", "double",
        "echo", "ecossaise", "energico", "etwas", "fantaisie", "fantasia", "finale", "fuga", "fugue", "furioso", "fuge", "gaiement", "gavotta", "gavotte", "gayement", "giga", "gigue", "grave", "introduction", "introduzione", "intermezzo", "kyrie",
        "langsam", "largamente", "larghetto", "largo", "lebhaft", "legerement", "leggiero", "lent", "lento", "loure", "maestoso", "marcia", "massig", "menuet", "menuett", "menuetto", "minuet", "minuetto",
        "moderato", "modere", "molto", "movement", "musette", "non", "overture", "ouverture", "passacaglia", "passepied", "pastorale", "plainte", "poco", "polacca", "polonaise", "prelude", "preludio", "prestissimo", "presto", "quasi",
        "recercar", "ricercar", "rondeau", "rondo", "sarabanda", "sarabande", "scherzando", "scherzo", "schnell", "sehr", "semplice", "siciliana", "siciliano", "siciliene", "sicilienne", "sostenuto", "stretta", "tema", "tempo", "theme", "thema", "toccata", "tocata", "tres", "trio",
        "un", "variatio", "variation", "variations", "variazione", "viste", "vif", "vite", "vivace", "vivo", "ziemlich"};
    static const QRegularExpression lead(QStringLiteral("^[^\\p{L}]*(\\p{L}+)"));
    const auto m = lead.match(SheetExtract::fold(movement));
    return !m.hasMatch() || words.contains(m.captured(1));
}

QString oneOf(const QString& set) {
    static const QRegularExpression many(QStringLiteral("^(Mazurka|Prelude|Étude|Etude|Bagatelle|Waltze|Nocturne|Impromptu|Sonata|Silhouette|Ballade|Lyric Piece|Sonatina|Fugue|Suite|Romance)s\\b"));
    return QString(set).replace(many, QStringLiteral("\\1"));
}

QString titled(QString name) {
    static const QRegularExpression opus(QStringLiteral("\\bop\\. ?(?=\\d)"));
    return name.replace(opus, QStringLiteral("Op. "));
}

Players playersOf(const QString& corpus) {
    static const QSet<QString> songs = {"schubert_winterreise", "c_schumann_lieder", "schumann_liederkreis", "mahler_kindertotenlieder"};
    static const QSet<QString> groups = {"ABC", "corelli", "couperin_concerts", "bach_solo", "kleine_geistliche_konzerte", "mendelssohn_quartets",
                                         "monteverdi_madrigals", "pergolesi_stabat_mater", "peri_euridice", "pleyel_quartets"};
    static const QRegularExpression alone(QStringLiteral("piano|sonatas|keyboard|clavecin|suites|suite|mazurkas|lyric_pieces|fiori_musicali|pelerinage|tales|bagatelles|"
                                                         "kinderszenen|silhouettes|seasons|mouvements|overtures"));
    if (songs.contains(corpus)) return Players::Song;
    if (groups.contains(corpus)) return Players::Ensemble;
    return alone.match(corpus).hasMatch() ? Players::Piano : Players::Ensemble;
}

QVector<ScoreListing> readCorpus(const QByteArray& data) {
    QVector<ScoreListing> out;
    const Records r(data, QLatin1Char('\t'));
    static const QRegularExpression quartet(QStringLiteral("^n(\\d+)op(\\d+)(?:-(\\d+))?_(\\d+)$"));
    static const QRegularExpression shortKey(QStringLiteral("\\bin ([A-Ha-h][#b]?),"));
    static const QRegularExpression word(QStringLiteral("^\\p{L}+"));
    static const QRegularExpression called(QStringLiteral("[‘']([^‘’']+)[’']\\)?$"));
    for (int i = 0; i < r.count(); ++i) {
        const QString corpus = r.at(i, "corpus"), file = r.at(i, "rel_path"), piece = r.at(i, "piece");
        if (corpus.isEmpty() || !file.startsWith(corpus + QLatin1Char('/'))) continue;
        ScoreListing s;
        s.id = QStringLiteral("corpus/%1/%2").arg(corpus, piece);
        s.composer = clean(r.at(i, "composer"));
        s.key = ScoreLists::keyName(r.at(i, "annotated_key"));
        s.notes = int(r.at(i, "n_onsets").toDouble());
        s.players = playersOf(corpus);
        const QString number = catalogueNumber(r.at(i, "workNumber")), movement = clean(r.at(i, "movementTitle"));
        const QString nth = clean(r.at(i, "movementNumber")).section(QLatin1Char('.'), 0, 0);
        QString work = catalogueNumber(r.at(i, "workTitle"));
        if (corpus == QLatin1String("beethoven_piano_sonatas")) {
            const auto nick = called.match(work);
            work = QStringLiteral("Piano Sonata No. %1").arg(piece.section(QLatin1Char('-'), 0, 0).toInt());
            if (nick.hasMatch()) work += QStringLiteral(" “%1”").arg(nick.captured(1));
        }
        if (!number.isEmpty() && !SheetExtract::fold(work).contains(SheetExtract::fold(number).trimmed())) work = joined({work, number});
        const QString inWork = !nth.isEmpty() && nth != QLatin1String("0") ? QStringLiteral("no. ") + nth : QString();
        if (const auto q = quartet.match(piece); corpus == QLatin1String("ABC") && q.hasMatch()) {
            s.title = QStringLiteral("String Quartet No. %1, Op. %2%3").arg(q.captured(1).toInt()).arg(q.captured(2),
                          q.captured(3).isEmpty() ? QString() : QStringLiteral(" no. ") + q.captured(3));
            s.work = QStringLiteral("%1 movement").arg(ScoreLists::ordinal(q.captured(4).toInt()));
        } else if (movement.isEmpty()) {
            QString under = clean(r.at(i, "subtitle_text"));
            const QString kind = word.match(work).captured(0);
            const bool named = kind.size() > 3 && under.startsWith(kind.chopped(1));
            if (const auto k = shortKey.match(under); named && k.hasMatch())
                under.replace(k.capturedStart(0), k.capturedLength(0), QStringLiteral("in %1,").arg(ScoreLists::keyName(k.captured(1))));
            if (named) s.title = titled(under);
            else if (inWork.isEmpty() || SheetExtract::fold(work).contains(SheetExtract::fold(inWork).trimmed())) s.title = work;
            else s.title = QStringLiteral("%1 %2").arg(oneOf(work), inWork);
        } else if (plainMovement(movement) && !work.isEmpty()) {
            s.title = work;
            s.work = nth.isEmpty() || nth == QLatin1String("0") ? movement : QStringLiteral("%1. %2").arg(nth, movement);
        } else {
            s.title = movement;
            s.work = joined({work, inWork});
        }
        if (s.title.isEmpty()) s.title = unslug(piece);
        s.url = QStringLiteral("https://raw.githubusercontent.com/DCMLab/%1/main/%2").arg(encoded(corpus), encoded(file.mid(corpus.size() + 1)));
        s.page = QStringLiteral("https://github.com/DCMLab/") + corpus;
        out << s;
    }
    return out;
}

struct Named {
    const char* folder;
    const char* title;
    const char* work;
};

QVector<ScoreListing> readPerformed(const QByteArray& data) {
    static const QHash<QString, QString> people = {
        {"Bach", "Johann Sebastian Bach"}, {"Balakirev", "Mily Balakirev"}, {"Beethoven", "Ludwig van Beethoven"}, {"Brahms", "Johannes Brahms"},
        {"Chopin", "Frédéric Chopin"}, {"Debussy", "Claude Debussy"}, {"Glinka", "Mikhail Glinka"}, {"Haydn", "Joseph Haydn"}, {"Liszt", "Franz Liszt"},
        {"Mozart", "Wolfgang Amadeus Mozart"}, {"Prokofiev", "Sergei Prokofiev"}, {"Rachmaninoff", "Sergei Rachmaninoff"}, {"Ravel", "Maurice Ravel"},
        {"Schubert", "Franz Schubert"}, {"Schumann", "Robert Schumann"}, {"Scriabin", "Alexander Scriabin"}};
    static const Named names[] = {
        {"Beethoven/Piano_Sonatas", "Piano Sonata No. %1", "%2 movement"},
        {"Mozart/Piano_Sonatas", "Piano Sonata No. %1", "%2 movement"},
        {"Schubert/Piano_Sonatas", "Piano Sonata, D. %1", "%2 movement"},
        {"Haydn/Keyboard_Sonatas", "Keyboard Sonata, Hob. XVI:%1", "%2 movement"},
        {"Scriabin/Sonatas", "Piano Sonata No. %1", ""},
        {"Chopin/Sonata_2", "Piano Sonata No. 2, Op. 35", "%2 movement"},
        {"Chopin/Sonata_3", "Piano Sonata No. 3, Op. 58", "%2 movement"},
        {"Chopin/Ballades", "Ballade No. %1", ""},
        {"Chopin/Polonaises", "Polonaise, Op. %1", ""},
        {"Chopin/Scherzos", "Scherzo, Op. %1", ""},
        {"Chopin/Etudes_op_10", "Étude, Op. 10 no. %1", ""},
        {"Chopin/Etudes_op_25", "Étude, Op. 25 no. %1", ""},
        {"Scriabin/Etudes_op_8", "Étude, Op. 8 no. %1", ""},
        {"Brahms/Six_Pieces_op_118", "Six Pieces, Op. 118 no. %1", ""},
        {"Debussy/Images_Book_1", "", "Images, Book 1, no. %1"},
        {"Debussy/Pour_le_Piano", "Pour le piano", "no. %1"},
        {"Liszt/Annees_de_pelerinage_2", "", "Années de pèlerinage, Venezia e Napoli, no. %1"},
        {"Liszt/Concert_Etude_S145", "Concert Étude, S. 145 no. %1", ""},
        {"Liszt/Gran_Etudes_de_Paganini", "", "Grandes études de Paganini, no. %1"},
        {"Liszt/Hungarian_Rhapsodies", "Hungarian Rhapsody No. %1", ""},
        {"Liszt/Transcendental_Etudes", "Transcendental Étude No. %1", ""},
        {"Rachmaninoff/Preludes_op_23", "Prelude, Op. 23 no. %1", ""},
        {"Rachmaninoff/Preludes_op_32", "Prelude, Op. 32 no. %1", ""},
        {"Ravel/Gaspard_de_la_Nuit", "", "Gaspard de la nuit, no. %1"},
        {"Ravel/Miroirs", "", "Miroirs, no. %1"},
        {"Schubert/Impromptu_op.90_D.899", "Impromptu, Op. 90 no. %1", "D. 899"},
        {"Schubert/Impromptu_op142", "Impromptu, Op. 142 no. %1", "D. 935"},
        {"Schumann/Kreisleriana", "Kreisleriana", "no. %1"}};
    static const QRegularExpression shorter(QStringLiteral("_no(_\\w+)?_repeat$|_no_trio$|_repeat$"));
    static const QRegularExpression parts(QStringLiteral("^(\\d+)(?:-(\\d+)|(?:st|nd|rd|th))?(?:_(\\d+))?(?:_(.+))?$"));
    const Records r(data, QLatin1Char(','));
    QStringList order;
    QHash<QString, int> kept;
    QVector<ScoreListing> out;
    for (int i = 0; i < r.count(); ++i) {
        const QString file = r.at(i, "xml_score");
        if (file.isEmpty()) continue;
        const QString folder = file.section(QLatin1Char('/'), 0, -2);
        const QString whole = QString(folder).remove(shorter);
        const bool complete = whole == folder;
        if (const int seen = kept.value(whole, -1); seen >= 0) {
            if (complete) out[seen].url = QStringLiteral("https://raw.githubusercontent.com/fosfrancesco/asap-dataset/master/") + encoded(file);
            continue;
        }
        ScoreListing s;
        s.id = QStringLiteral("performed/") + whole;
        const QString person = whole.section(QLatin1Char('/'), 0, 0), set = whole.section(QLatin1Char('/'), 0, 1), last = whole.section(QLatin1Char('/'), -1);
        s.composer = people.value(person, person);
        if (last.startsWith(QLatin1String("bwv_"))) {
            const int bwv = last.mid(4).toInt();
            s.title = QStringLiteral("%1, BWV %2").arg(unslug(whole.section(QLatin1Char('/'), 1, 1)), last.mid(4));
            if (bwv >= 846 && bwv <= 893) s.work = QStringLiteral("The Well-Tempered Clavier, Book %1").arg(bwv < 870 ? 1 : 2);
        } else {
            const auto m = parts.match(last);
            const Named* named = nullptr;
            for (const Named& n : names) if (set == QLatin1String(n.folder)) named = &n;
            if (named && m.hasMatch()) {
                const QString one = m.captured(1), own = unslug(m.captured(4));
                const int movement = m.captured(2).isEmpty() ? one.toInt() : m.captured(2).toInt();
                const QString nth = m.captured(3).isEmpty() ? ScoreLists::ordinal(movement) : QStringLiteral("%1 and %2").arg(ScoreLists::ordinal(movement), ScoreLists::ordinal(m.captured(3).toInt()));
                auto fill = [&](const char* pattern) { return QString::fromUtf8(pattern).replace(QLatin1String("%1"), one).replace(QLatin1String("%2"), nth); };
                s.title = *named->title ? fill(named->title) : own;
                s.work = fill(named->work);
                if (!m.captured(3).isEmpty()) s.work += QLatin1Char('s');
            } else {
                s.title = catalogueNumber(unslug(r.at(i, "title").remove(shorter)));
            }
        }
        static const QHash<QString, QString> better = {
            {"Une Barque", "Une barque sur l’océan"}, {"Reflets dans lEau", "Reflets dans l’eau"}, {"Pavane", "Pavane pour une infante défunte"}, {"Sonata", "Piano Sonata in B minor"},
            {"Fantasie 475", "Fantasia, K. 475"}, {"Berceuse op 57", "Berceuse, Op. 57"}, {"Barcarolle", "Barcarolle, Op. 60"}, {"Ballade 2", "Ballade No. 2"},
            {"Wanderer fantasie", "Wanderer Fantasy, D. 760"}, {"Moment Musical no 1", "Moment musical No. 1, D. 780"}, {"Moment musical no 3", "Moment musical No. 3, D. 780"},
            {"Mephisto Waltz", "Mephisto Waltz No. 1"}, {"Arabeske", "Arabeske, Op. 18"}};
        s.title = better.value(s.title, s.title);
        if (s.title == QLatin1String("The Lark")) s.work = QStringLiteral("For piano by Mily Balakirev");
        s.url = QStringLiteral("https://raw.githubusercontent.com/fosfrancesco/asap-dataset/master/") + encoded(file);
        s.page = QStringLiteral("https://github.com/fosfrancesco/asap-dataset");
        kept.insert(whole, int(out.size()));
        out << s;
    }
    return out;
}

QVector<ScoreListing> readTrainer(const QByteArray& data) {
    struct Known {
        const char* file;
        const char* title;
        const char* composer;
        const char* work;
    };
    static const char* const kBach = "Johann Sebastian Bach";
    static const char* const kBeethoven = "Ludwig van Beethoven";
    static const char* const kChopin = "Frédéric Chopin";
    static const char* const kMozart = "Wolfgang Amadeus Mozart";
    static const char* const kTchaikovsky = "Pyotr Ilyich Tchaikovsky";
    static const Known known[] = {
        {"Fur_Elise", "Für Elise", kBeethoven, "Bagatelle in A minor, WoO 59"},
        {"Fur_Elise_fingered", "Für Elise", kBeethoven, "With fingering"},
        {"Fur_Elise_Easy_Piano", "Für Elise", kBeethoven, "Easy version"},
        {"Fur_Elise_-_Beethoven_-_for_beginner_piano", "Für Elise", kBeethoven, "For beginners"},
        {"Clair_de_Lune__Debussy", "Clair de lune", "Claude Debussy", "Suite bergamasque, no. 3"},
        {"Clair_de_lune_-_Claude_Debussy", "Clair de lune", "Claude Debussy", "Suite bergamasque, no. 3, another version"},
        {"Canon_in_D", "Canon in D", "Johann Pachelbel", "For piano"},
        {"Canon_in_D_3", "Canon in D", "Johann Pachelbel", "For piano, another arrangement"},
        {"Canon_in_D_easy", "Canon in D", "Johann Pachelbel", "Easy version"},
        {"Sonate_No._14_Moonlight_1st_Movement", "Moonlight Sonata", kBeethoven, "Piano Sonata No. 14, 1st movement"},
        {"Sonate_No._14_Moonlight_3rd_Movement", "Moonlight Sonata", kBeethoven, "Piano Sonata No. 14, 3rd movement"},
        {"moonlight_sonata_3rd_movement", "Moonlight Sonata", kBeethoven, "Piano Sonata No. 14, 3rd movement, another version"},
        {"Chopin_-_Nocturne_Op_9_No_2_E_Flat_Major", "Nocturne in E flat major, Op. 9 no. 2", kChopin, ""},
        {"Nocturne_in_E-flat_Major_Op._9_No._2_Easy", "Nocturne in E flat major, Op. 9 no. 2", kChopin, "Easy version"},
        {"Chopin_-_Nocturne_Op._9_No._1", "Nocturne in B flat minor, Op. 9 no. 1", kChopin, ""},
        {"Nocturne_No._20_in_C_Minor", "Nocturne No. 20 in C sharp minor", kChopin, "Op. posth."},
        {"Nocturne_in_C_sharp_Minor", "Nocturne No. 20 in C sharp minor", kChopin, "Op. posth., another version"},
        {"Chopin_-_Ballade_no._1_in_G_minor_Op._23", "Ballade No. 1 in G minor", kChopin, "Op. 23"},
        {"Prlude_Opus_28_No._4_in_E_Minor__Chopin", "Prelude in E minor, Op. 28 no. 4", kChopin, ""},
        {"Prlude_No._4_in_E_Minor_Op._28_-_Frdric_Chopin", "Prelude in E minor, Op. 28 no. 4", kChopin, "Another version"},
        {"Waltz_Opus_64_No._2_in_C_Minor", "Waltz in C sharp minor, Op. 64 no. 2", kChopin, ""},
        {"Waltz_in_A_MinorChopin", "Waltz in A minor", kChopin, "B. 150"},
        {"Piano_Sonata_No._11_K._331_3rd_Movement_Rondo_alla_Turca", "Rondo alla Turca", kMozart, "Piano Sonata No. 11, K. 331, 3rd movement"},
        {"WA_Mozart_Marche_Turque_Turkish_March_fingered", "Rondo alla Turca", kMozart, "Turkish March, with fingering"},
        {"Sonata_No._16_1st_Movement_K._545", "Piano Sonata No. 16, K. 545", kMozart, "1st movement"},
        {"Mozart_-_Piano_Sonata_No._16_-_Allegro", "Piano Sonata No. 16, K. 545", kMozart, "1st movement, another version"},
        {"12_Variations_of_Twinkle_Twinkle_Little_Star", "Twinkle, Twinkle, Little Star", kMozart, "12 Variations, K. 265"},
        {"Lacrimosa_-_Requiem", "Lacrimosa", kMozart, "Requiem, K. 626, for piano"},
        {"Gymnopdie_No._1__Satie", "Gymnopédie No. 1", "Erik Satie", ""},
        {"Erik_Satie_-_Gymnopedie_No.1", "Gymnopédie No. 1", "Erik Satie", "Another version"},
        {"Gnossienne_No._1", "Gnossienne No. 1", "Erik Satie", ""},
        {"The_Entertainer_-_Scott_Joplin", "The Entertainer", "Scott Joplin", ""},
        {"The_Entertainer_-_Scott_Joplin_-_1902", "The Entertainer", "Scott Joplin", "1902 edition"},
        {"Maple_Leaf_Rag_Scott_Joplin", "Maple Leaf Rag", "Scott Joplin", ""},
        {"La_Campanella_-_Grandes_Etudes_de_Paganini_No._3_-_Franz_Liszt", "La campanella", "Franz Liszt", "Grandes études de Paganini, no. 3"},
        {"Liebestraum_No._3_in_A_Major", "Liebestraum No. 3", "Franz Liszt", "A flat major"},
        {"Schubert_Serenade_-_Standchen_-_By_Lizst", "Serenade (Ständchen)", "Franz Schubert", "For piano by Franz Liszt"},
        {"Ave_Maria_D839_-_Schubert_-_Solo_Piano_Arrg.", "Ave Maria", "Franz Schubert", "D. 839, for piano"},
        {"J._S._Bach_-_Air_on_the_G_String_Piano_arrangement", "Air on the G String", kBach, "For piano"},
        {"Bach_Minuet_in_G_Major_BWV_Anh._114", "Minuet in G major", "Christian Petzold", "BWV Anh. 114, long thought to be by Bach"},
        {"Minuet_in_G_Major_Bach", "Minuet in G major", "Christian Petzold", "BWV Anh. 114, another version"},
        {"Bach_Toccata_and_Fugue_in_D_Minor_Piano_solo", "Toccata and Fugue in D minor", kBach, "BWV 565, for piano"},
        {"Prelude_I_in_C_major_BWV_846_-_Well_Tempered_Clavier_First_Book", "Prelude in C major, BWV 846", kBach, "The Well-Tempered Clavier, Book 1"},
        {"Prelude_No._2_BWV_847_in_C_Minor", "Prelude in C minor, BWV 847", kBach, "The Well-Tempered Clavier, Book 1"},
        {"Sonate_No._8_Pathetique_2nd_Movement", "Pathétique Sonata", kBeethoven, "Piano Sonata No. 8, 2nd movement"},
        {"Beethoven_Symphony_No._5_1st_movement_Piano_solo", "Symphony No. 5", kBeethoven, "1st movement, for piano"},
        {"Ode_to_Joy_Easy_variation", "Ode to Joy", kBeethoven, "Easy version"},
        {"DANSE_VILLAGEOISE_Beethoven", "Danse villageoise No. 2", kBeethoven, ""},
        {"Arabesque_L._66_No._1_in_E_Major", "Arabesque No. 1", "Claude Debussy", "L. 66"},
        {"Flight_of_the_Bumblebee", "Flight of the Bumblebee", "Nikolai Rimsky-Korsakov", "For piano"},
        {"Hungarian_Dance_No_5_in_G_Minor", "Hungarian Dance No. 5", "Johannes Brahms", ""},
        {"Dance_of_the_sugar_plum_fairy", "Dance of the Sugar Plum Fairy", kTchaikovsky, "The Nutcracker, for piano"},
        {"Waltz_of_the_Flowers", "Waltz of the Flowers", kTchaikovsky, "The Nutcracker, for piano"},
        {"Swan_Lake", "Swan Lake", kTchaikovsky, "For piano"},
        {"Carol_of_the_Bells", "Carol of the Bells", "Mykola Leontovych", "For piano"},
        {"Carol_of_the_Bells_easy_piano", "Carol of the Bells", "Mykola Leontovych", "Easy version"},
        {"Greensleeves_for_Piano_easy_and_beautiful", "Greensleeves", "Traditional", "For piano"},
        {"Bella_Ciao", "Bella ciao", "Traditional", "For piano"},
        {"Happy_Birthday_To_You_Piano", "Happy Birthday to You", "Traditional", "For piano"},
        {"Happy_Birthday_To_You_C_Major", "Happy Birthday to You", "Traditional", "C major"},
        {"Passacaglia", "Passacaglia", "Johan Halvorsen", "After Handel, for piano"}};
    static const QSet<QString> doubtful = {"Mariage_dAmour", "Chopin_-_Spring_Waltz", "Spring_Waltz_Mariage_dAmour_-_Chopin", "Hungarian_Sonata",
                                           "Bella_Ciao_-_La_Casa_de_Papel", "G_Minor_Bach", "G_Minor_Bach_Original", "Passacaglia2"};
    static const QRegularExpression line(QStringLiteral("^- (.*?) &middot;.*\\[Download\\]\\((https://musetrainer\\.github\\.io/library/scores/([^)]+)\\.(?:mxl|musicxml))\\)\\s*$"),
                                         QRegularExpression::MultilineOption);
    QHash<QString, ScoreListing> found;
    QStringList others;
    for (auto it = line.globalMatch(QString::fromUtf8(data)); it.hasNext();) {
        const auto m = it.next();
        const QString file = QUrl::fromPercentEncoding(m.captured(3).toUtf8());
        if (doubtful.contains(file) || found.contains(file)) continue;
        ScoreListing s;
        s.id = QStringLiteral("trainer/") + file;
        s.title = clean(m.captured(1));
        s.url = m.captured(2);
        s.page = QStringLiteral("https://musetrainer.github.io/library/");
        found.insert(file, s);
        others << file;
    }
    QVector<ScoreListing> out;
    for (const Known& k : known) {
        const QString file = QString::fromUtf8(k.file);
        if (!found.contains(file)) continue;
        ScoreListing s = found.take(file);
        s.title = QString::fromUtf8(k.title);
        s.composer = QString::fromUtf8(k.composer);
        s.work = QString::fromUtf8(k.work);
        out << s;
    }
    for (const QString& file : std::as_const(others)) if (found.contains(file)) out << found.value(file);
    return out;
}

QByteArray haystackOf(const ScoreListing& s, const QString& source) {
    static const QRegularExpression number(QStringLiteral("\\b(op|k|kv|bwv|d|s|m|l|wq|hwv|no|anh)\\b[. ]*(\\d+)"));
    const QString title = SheetExtract::fold(s.title);
    QString rest = QStringList{s.work, s.composer, s.words, s.key, source}.join(QLatin1Char(' '));
    QString again;
    for (auto it = number.globalMatch(title + SheetExtract::fold(rest)); it.hasNext();) {
        const auto m = it.next();
        again += QStringLiteral(" %1%2 %1.%2 %1 %2").arg(m.captured(1), m.captured(2));
    }
    return (title + QLatin1Char('|') + SheetExtract::fold(rest + again)).toUtf8();
}
}

namespace ScoreLists {

const QVector<Source>& sources() {
    static const QVector<Source> all = {
        {QStringLiteral("trainer"), QStringLiteral("MuseTrainer library"), QStringLiteral("Well known piano pieces"), QStringLiteral("Public domain"),
         QStringLiteral("https://musetrainer.github.io/library/"), QStringLiteral("https://raw.githubusercontent.com/musetrainer/library/master/README.md"), readTrainer},
        {QStringLiteral("corpus"), QStringLiteral("Distant Listening Corpus"), QStringLiteral("Piano and chamber music from Bach to Ravel"), QStringLiteral("CC BY-NC-SA 4.0"),
         QStringLiteral("https://github.com/DCMLab/distant_listening_corpus"),
         QStringLiteral("https://raw.githubusercontent.com/DCMLab/distant_listening_corpus/main/distant_listening_corpus.metadata.tsv"), readCorpus},
        {QStringLiteral("performed"), QStringLiteral("ASAP dataset"), QStringLiteral("Concert pieces for piano"), QStringLiteral("CC BY-NC-SA 4.0"),
         QStringLiteral("https://github.com/fosfrancesco/asap-dataset"), QStringLiteral("https://raw.githubusercontent.com/fosfrancesco/asap-dataset/master/metadata.csv"), readPerformed},
        {QStringLiteral("lieder"), QStringLiteral("OpenScore Lieder Corpus"), QStringLiteral("Songs for voice and piano"), QStringLiteral("CC0"),
         QStringLiteral("https://musescore.com/openscore-lieder-corpus"), QStringLiteral("https://raw.githubusercontent.com/OpenScore/Lieder/main/data/scores.yaml"), readLieder},
        {QStringLiteral("quartets"), QStringLiteral("OpenScore String Quartets"), QStringLiteral("String quartets"), QStringLiteral("CC0"),
         QStringLiteral("https://musescore.com/openscore-string-quartets"), QStringLiteral("https://raw.githubusercontent.com/OpenScore/StringQuartets/main/data/scores.tsv"), readQuartets},
    };
    return all;
}

QVector<ScoreListing> read(int source, const QByteArray& data) {
    if (source < 0 || source >= sources().size()) return {};
    const Source& from = sources()[source];
    QVector<ScoreListing> out = from.read(data);
    for (ScoreListing& s : out) {
        s.source = source;
        s.haystack = haystackOf(s, from.name);
    }
    return out;
}

QString keyName(const QString& key) {
    static const QRegularExpression shape(QStringLiteral("^([A-Ga-g])([#b]?)$"));
    const auto m = shape.match(key.trimmed());
    if (!m.hasMatch()) return {};
    const QString sign = m.captured(2) == QLatin1String("#") ? QStringLiteral(" sharp") : m.captured(2).isEmpty() ? QString() : QStringLiteral(" flat");
    return m.captured(1).toUpper() + sign + (m.captured(1)[0].isUpper() ? QStringLiteral(" major") : QStringLiteral(" minor"));
}

QString ordinal(int n) {
    const int tens = n % 100;
    const char* tail = tens >= 11 && tens <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
    return QString::number(n) + QLatin1String(tail);
}

}
