#include "services/catalogue/dedupe.h"

#include <QHash>

#include <numeric>

using namespace Qt::StringLiterals;

namespace radiobird::services::catalogue::dedupe {

namespace {

class DisjointSets
{
public:
    explicit DisjointSets(std::size_t size)
        : m_parent(size)
    {
        std::iota(m_parent.begin(), m_parent.end(), std::size_t{0});
    }

    std::size_t find(std::size_t x)
    {
        while (m_parent[x] != x) {
            m_parent[x] = m_parent[m_parent[x]];
            x = m_parent[x];
        }
        return x;
    }

    void join(std::size_t a, std::size_t b)
    {
        a = find(a);
        b = find(b);
        if (a != b) {
            m_parent[std::max(a, b)] = std::min(a, b);
        }
    }

private:
    std::vector<std::size_t> m_parent;
};

// Joins the listings that share a key; empty keys join nothing.
void joinBy(const std::vector<QString>& keys, DisjointSets& sets)
{
    QHash<QString, std::size_t> first;
    first.reserve(static_cast<qsizetype>(keys.size()));
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (keys[i].isEmpty()) {
            continue;
        }
        const auto [it, inserted] = first.tryEmplace(keys[i], i);
        if (!inserted) {
            sets.join(*it, i);
        }
    }
}

} // namespace

std::vector<Group> groups(const std::vector<Listing>& listings)
{
    const std::size_t n = listings.size();
    DisjointSets sets(n);
    std::vector<QString> byCountry(n);
    std::vector<QString> byStream(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Listing& l = listings[i];
        if (l.nameKey.isEmpty()) {
            continue;
        }
        byCountry[i] = l.nameKey + u'\x1f' + l.countryCode;
        if (!l.streamKey.isEmpty()) {
            byStream[i] = l.nameKey + u'\x1f' + l.streamKey;
        }
    }
    joinBy(byCountry, sets);
    joinBy(byStream, sets);

    // The best listing of each group, and its size.
    std::vector<std::size_t> best(n, n);
    std::vector<int> size(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t root = sets.find(i);
        ++size[root];
        const std::size_t current = best[root];
        if (current == n || listings[i].popularity > listings[current].popularity ||
            (listings[i].popularity == listings[current].popularity &&
             listings[i].id < listings[current].id)) {
            best[root] = i;
        }
    }

    std::vector<Group> result;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t root = sets.find(i);
        if (size[root] < 2) {
            continue;
        }
        const std::size_t shown = best[root];
        result.push_back(Group{.id = listings[i].id,
                               .groupId = listings[shown].id,
                               .primary = shown == i,
                               .otherStreams = shown == i ? size[root] - 1 : 0});
    }
    return result;
}

} // namespace radiobird::services::catalogue::dedupe
