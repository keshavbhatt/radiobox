#include "services/catalogue/catalogue_reader.h"

#include "core/db/connection.h"
#include "core/db/gui_guard.h"
#include "core/db/search_text.h"
#include "services/catalogue/catalogue_writer.h"

#include <QSqlRecord>
#include <QTimeZone>
#include <QVariant>

#include <algorithm>
#include <cstdlib>
#include <utility>

using namespace Qt::StringLiterals;

namespace radiobox::services::catalogue {

namespace text = core::db::text;
using core::db::Connection;

namespace {

constexpr qint64 kSecondsPerDay = 86400;
// Words longer than this may have two typos, shorter ones one.
constexpr int kTwoTypoLength = 6;

// "abc" -> "abd": the first string after every string that starts with `prefix`.
QString prefixEnd(const QString& prefix)
{
    QString end = prefix;
    end.back() = QChar(static_cast<char16_t>(end.back().unicode() + 1));
    return end;
}

QString escapeLike(QString value)
{
    return value.replace(u'\\', u"\\\\"_s).replace(u'%', u"\\%"_s).replace(u'_', u"\\_"_s);
}

QString orderBy(Sort sort, bool hasWords, bool fullText)
{
    switch (sort) {
    case Sort::Relevance:
        if (!hasWords) {
            break;
        }
        // The name itself first, then names that start with the words, then the best match
        // weighed with how much the station is played.
        return u"CASE WHEN s.name_key = :key THEN 0 WHEN s.name_key LIKE :keyprefix ESCAPE '\\' THEN 1 "
               "ELSE 2 END, "_s +
               (fullText ? u"bm25(stations_fts, 10.0, 3.0, 1.0, 1.0) - s.popularity * 0.6"_s
                         : u"s.popularity DESC"_s);
    case Sort::Popular:
        break;
    case Sort::Votes:
        return u"s.votes DESC"_s;
    case Sort::Name:
        return u"s.name_key, s.name"_s;
    case Sort::Bitrate:
        return u"s.bitrate DESC"_s;
    case Sort::RecentlyChanged:
        return u"s.lastchange DESC"_s;
    case Sort::Trending:
        return u"s.clicktrend DESC"_s;
    }
    return u"s.popularity DESC"_s;
}

} // namespace

struct CatalogueReader::Sql
{
    QString statement;
    QList<std::pair<QString, QVariant>> values;
};

CatalogueReader::CatalogueReader(const Connection& connection)
    : m_connection(connection)
    , m_fullText(schema::hasFullText(connection))
{}

QDateTime CatalogueReader::now() const
{
    return m_now.isValid() ? m_now : QDateTime::currentDateTimeUtc();
}

CatalogueReader::Sql CatalogueReader::build(const StationQuery& query, bool counting) const
{
    Sql sql;
    const QStringList words = text::words(query.text);
    const bool useFullText = m_fullText && !words.isEmpty();
    QStringList where{u"s.uuid NOT IN (SELECT uuid FROM hidden)"_s};
    auto bind = [&sql](const QString& name, const QVariant& value) { sql.values.append({name, value}); };

    if (useFullText) {
        const auto term = [](const QString& w) { return u'"' + w + u"\"*"_s; };
        QStringList terms;
        for (const QString& w : words) {
            // "radio1" also finds "Radio 1", as people type it.
            const QStringList parts = text::gluedParts(w);
            if (parts.size() > 1) {
                QStringList each;
                for (const QString& part : parts) {
                    each << term(part);
                }
                terms << u"(%1 OR (%2))"_s.arg(term(w), each.join(u" AND "_s));
            } else {
                terms << term(w);
            }
        }
        where << u"stations_fts MATCH :match"_s;
        bind(u":match"_s, terms.join(u" AND "_s));
    } else {
        for (qsizetype i = 0; i < words.size(); ++i) {
            const QString name = u":w%1"_s.arg(i);
            where << u"s.search_key LIKE %1 ESCAPE '\\'"_s.arg(name);
            bind(name, QString(u"% "_s + escapeLike(words[i]) + u'%'));
        }
    }
    if (query.onePerStation) {
        where << u"s.is_primary = 1"_s;
    }
    if (!query.countryCode.isEmpty()) {
        where << u"s.countrycode = :country"_s;
        bind(u":country"_s, query.countryCode.toUpper());
    }
    if (!query.language.isEmpty()) {
        where << u"s.id IN (SELECT station_id FROM station_languages WHERE language = :language)"_s;
        bind(u":language"_s, text::key(query.language));
    }
    if (!query.tag.isEmpty()) {
        where << u"s.id IN (SELECT station_id FROM station_tags WHERE tag = :tag)"_s;
        bind(u":tag"_s, text::key(query.tag));
    }
    const auto anyOf = [&](const QString& table, const QString& column, const QStringList& keys) {
        QStringList names;
        for (qsizetype i = 0; i < keys.size(); ++i) {
            names << u":%1%2"_s.arg(column).arg(i);
            bind(names.last(), text::key(keys[i]));
        }
        where << u"s.id IN (SELECT station_id FROM %1 WHERE %2 IN (%3))"_s.arg(table, column,
                                                                               names.join(u", "_s));
    };
    if (!query.languages.isEmpty()) {
        anyOf(u"station_languages"_s, u"language"_s, query.languages);
    }
    if (!query.tags.isEmpty()) {
        anyOf(u"station_tags"_s, u"tag"_s, query.tags);
    }
    if (!query.codec.isEmpty()) {
        where << u"s.codec = :codec"_s;
        bind(u":codec"_s, query.codec.toUpper());
    }
    if (!query.codecs.isEmpty()) {
        QStringList names;
        for (qsizetype i = 0; i < query.codecs.size(); ++i) {
            names << u":codec%1"_s.arg(i);
            bind(names.last(), query.codecs[i].toUpper());
        }
        where << u"s.codec IN (%1)"_s.arg(names.join(u", "_s));
    }
    if (query.minBitrate > 0) {
        where << u"s.bitrate >= :bitrate"_s;
        bind(u":bitrate"_s, query.minBitrate);
    }
    if (query.hideDead) {
        where << u"(h.fail_days IS NULL OR h.fail_days < %1)"_s.arg(kHideAfterFailedDays);
    }
    bind(u":recent"_s, now().toSecsSinceEpoch() - (kHealthMemoryDays * kSecondsPerDay));

    const QString from = (useFullText ? u"stations_fts CROSS JOIN stations s ON s.id = stations_fts.rowid"_s
                                      : u"stations s"_s) +
                         u" LEFT JOIN health h ON h.uuid = s.uuid AND h.last_fail_at >= :recent"_s;
    if (counting) {
        sql.statement = u"SELECT COUNT(*) FROM %1 WHERE %2"_s.arg(from, where.join(u" AND "));
        return sql;
    }
    const QString order = orderBy(query.sort, !words.isEmpty(), useFullText);
    if (query.sort == Sort::Relevance && !words.isEmpty()) {
        const QString key = words.join(u' ');
        bind(u":key"_s, key);
        bind(u":keyprefix"_s, QString(escapeLike(key) + u'%'));
    }
    sql.statement =
        u"SELECT %1, COALESCE(h.failures, 0) FROM %2 WHERE %3 ORDER BY %4, s.popularity DESC, s.id "
        "LIMIT :limit OFFSET :offset"_s.arg(schema::selectColumns(), from, where.join(u" AND "), order);
    bind(u":limit"_s, query.limit);
    bind(u":offset"_s, query.offset);
    return sql;
}

StationList CatalogueReader::search(const StationQuery& query) const
{
    RADIOBOX_DB_GUARD();
    const Sql sql = build(query, false);
    QSqlQuery q = m_connection.query();
    q.prepare(sql.statement);
    for (const auto& [name, value] : sql.values) {
        q.bindValue(name, value);
    }
    StationList result;
    if (!q.exec()) {
        Connection::logError(q);
        return result;
    }
    const int failuresColumn = q.record().count() - 1;
    while (q.next()) {
        Station s = schema::readStation(q);
        s.notAnswering = q.value(failuresColumn).toInt() >= kNotAnsweringFailures;
        result.append(std::move(s));
    }
    return result;
}

int CatalogueReader::count(const StationQuery& query) const
{
    RADIOBOX_DB_GUARD();
    const Sql sql = build(query, true);
    QSqlQuery q = m_connection.query();
    q.prepare(sql.statement);
    for (const auto& [name, value] : sql.values) {
        if (sql.statement.contains(name)) {
            q.bindValue(name, value);
        }
    }
    if (!q.exec() || !q.next()) {
        Connection::logError(q);
        return 0;
    }
    return q.value(0).toInt();
}

QList<Facet> CatalogueReader::facets(schema::FacetKind kind, int limit) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT key, label, count FROM facets WHERE kind = ? ORDER BY count DESC, key LIMIT ?"_s);
    q.addBindValue(static_cast<int>(kind));
    q.addBindValue(limit);
    QList<Facet> result;
    if (!q.exec()) {
        Connection::logError(q);
        return result;
    }
    while (q.next()) {
        result.append(
            Facet{.key = q.value(0).toString(), .label = q.value(1).toString(), .count = q.value(2).toInt()});
    }
    return result;
}

QStringList CatalogueReader::stateNames(int least) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT state FROM stations WHERE state <> '' GROUP BY lower(state) HAVING count(*) >= ?"_s);
    q.addBindValue(least);
    QStringList result;
    if (!q.exec()) {
        Connection::logError(q);
        return result;
    }
    while (q.next()) {
        result << text::key(q.value(0).toString());
    }
    result.removeAll(QString());
    result.removeDuplicates();
    return result;
}

std::optional<Station> CatalogueReader::station(const QString& uuid) const
{
    RADIOBOX_DB_GUARD();
    const StationList found = stations({uuid});
    if (found.isEmpty()) {
        return std::nullopt;
    }
    return found.first();
}

std::optional<Station> CatalogueReader::stationAt(const QString& address) const
{
    RADIOBOX_DB_GUARD();
    const QString trimmed = address.trimmed();
    if (trimmed.isEmpty()) {
        return std::nullopt;
    }
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT uuid FROM stations WHERE url_key = ? ORDER BY is_primary DESC, popularity DESC LIMIT 1"_s);
    q.addBindValue(schema::streamKey(trimmed));
    if (!q.exec() || !q.next()) {
        return std::nullopt;
    }
    return station(q.value(0).toString());
}

StationList CatalogueReader::stations(const QStringList& uuids) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT %1, COALESCE(h.failures, 0) FROM stations s LEFT JOIN health h ON h.uuid = s.uuid "
              "AND h.last_fail_at >= ? WHERE s.uuid = ?"_s.arg(schema::selectColumns()));
    const qint64 recent = now().toSecsSinceEpoch() - (kHealthMemoryDays * kSecondsPerDay);
    StationList result;
    for (const QString& uuid : uuids) {
        q.addBindValue(recent);
        q.addBindValue(uuid);
        if (!q.exec()) {
            Connection::logError(q);
            return result;
        }
        if (q.next()) {
            Station s = schema::readStation(q);
            s.notAnswering = q.value(q.record().count() - 1).toInt() >= kNotAnsweringFailures;
            result.append(std::move(s));
        }
        q.finish();
    }
    return result;
}

StationList CatalogueReader::alternatives(const QString& uuid) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT %1 FROM stations s WHERE s.group_id = (SELECT group_id FROM stations WHERE uuid = ?) "
              "ORDER BY s.is_primary DESC, s.bitrate DESC, s.id"_s.arg(schema::selectColumns()));
    q.addBindValue(uuid);
    StationList result;
    if (!q.exec()) {
        Connection::logError(q);
        return result;
    }
    while (q.next()) {
        result.append(schema::readStation(q));
    }
    return result;
}

QString CatalogueReader::correctedWord(const QString& word, bool other) const
{
    if (!m_fullText || word.size() < 3) {
        return word;
    }
    const int limit = word.size() > kTwoTypoLength ? 2 : 1;
    // Typos rarely hit the first letter; looking only under it keeps this quick.
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT term, doc FROM stations_vocab WHERE term >= ? AND term < ?"_s);
    q.addBindValue(word.left(1));
    q.addBindValue(prefixEnd(word.left(1)));
    if (!q.exec()) {
        Connection::logError(q);
        return word;
    }
    // Two letters swapped ("kxep" for "kexp") is the commonest slip: among equally near words,
    // the one with the same letters wins over a more used one ("keep").
    const auto letters = [](QString w) {
        std::ranges::sort(w);
        return w;
    };
    const QString sameLetters = letters(word);
    QString best = word;
    int bestDistance = limit + 1;
    bool bestSwapped = false;
    int bestDocs = 0;
    while (q.next()) {
        const QString term = q.value(0).toString();
        if (std::abs(term.size() - word.size()) > limit || (other && term == word)) {
            continue;
        }
        const int distance = text::editDistance(word, term, limit);
        if (distance > limit) {
            // Too far to be a typo; without this check the commonest far word won ties with
            // "too far" and "zzqqx" offered "zambia".
            continue;
        }
        const int docs = q.value(1).toInt();
        const bool swapped = term.size() == word.size() && letters(term) == sameLetters;
        if (distance < bestDistance ||
            (distance == bestDistance && (swapped != bestSwapped ? swapped : docs > bestDocs))) {
            best = term;
            bestDistance = distance;
            bestSwapped = swapped;
            bestDocs = docs;
        }
    }
    return best;
}

QStringList CatalogueReader::suggestions(const QString& searched, int max) const
{
    RADIOBOX_DB_GUARD();
    const QStringList words = text::words(searched);
    const auto finds = [this](const QString& candidate) {
        StationQuery q;
        q.text = candidate;
        return count(q) > 0;
    };
    QStringList corrected;
    for (const QString& w : words) {
        corrected << (finds(w) ? w : correctedWord(w));
    }
    QStringList candidates;
    if (corrected != words) {
        candidates << corrected.join(u' ');
    }
    // Each word that finds stations alone but not with the others may be the typo: "bcc radio 1"
    // offers "bbc radio 1" before dropping words.
    if (corrected.size() > 1 && !finds(corrected.join(u' '))) {
        for (qsizetype i = 0; i < corrected.size(); ++i) {
            QStringList changed = corrected;
            changed[i] = correctedWord(corrected.at(i), true);
            if (changed[i] != corrected.at(i)) {
                candidates << changed.join(u' ');
            }
        }
    }
    // Then the longest runs of words that find something on their own.
    for (qsizetype length = corrected.size() - 1; length > 0; --length) {
        for (qsizetype from = 0; from + length <= corrected.size(); ++from) {
            candidates << corrected.mid(from, length).join(u' ');
        }
    }
    QStringList result;
    for (const QString& candidate : std::as_const(candidates)) {
        if (result.size() >= max) {
            break;
        }
        const bool coveredByEarlier =
            std::any_of(result.cbegin(), result.cend(),
                        [&candidate](const QString& r) { return r.split(u' ').contains(candidate); });
        if (!result.contains(candidate) && !coveredByEarlier && finds(candidate)) {
            result << candidate;
        }
    }
    return result;
}

int CatalogueReader::stationCount() const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    if (!q.exec(u"SELECT COUNT(*) FROM stations WHERE is_primary = 1"_s) || !q.next()) {
        return 0;
    }
    return q.value(0).toInt();
}

QString CatalogueReader::meta(QStringView key) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT value FROM meta WHERE key = ?"_s);
    q.addBindValue(key.toString());
    if (!q.exec() || !q.next()) {
        return {};
    }
    return q.value(0).toString();
}

QList<HiddenStation> CatalogueReader::hidden() const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    QList<HiddenStation> result;
    if (!q.exec(u"SELECT uuid, name, hidden_at FROM hidden ORDER BY hidden_at DESC"_s)) {
        Connection::logError(q);
        return result;
    }
    while (q.next()) {
        result.append(HiddenStation{
            .uuid = q.value(0).toString(),
            .name = q.value(1).toString(),
            .hiddenAt = QDateTime::fromSecsSinceEpoch(q.value(2).toLongLong(), QTimeZone::UTC)});
    }
    return result;
}

} // namespace radiobox::services::catalogue
