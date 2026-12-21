#pragma once

#include "ui/model/sources.h"

#include <QHash>

#include <QStringList>

#include <optional>
#include <utility>

namespace radiobox::ui::model {

/// Invented stations, the same ones the approved mocks draw, so a grab of the window can be laid
/// beside its mock. Stands in for the services until they are wired in.
class FakeCatalogue : public Catalogue
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakeCatalogue)

public:
    using Catalogue::Catalogue;
    ~FakeCatalogue() override;

    [[nodiscard]] int stationCount() const override;
    [[nodiscard]] bool isSettingUp() const override { return m_settingUp; }
    /// The first start's two seconds, for grabs and tests: counts are partial meanwhile.
    void setSettingUp(bool settingUp);
    [[nodiscard]] QString homeCountry() const override;
    [[nodiscard]] QString homeCountryCode() const override;
    /// For tests: another home country, by its code; changed() follows.
    void setHomeCountryCode(const QString& code);
    [[nodiscard]] Stations popularIn(const QString& country, int count) const override;
    [[nodiscard]] Stations trending(int count) const override;
    [[nodiscard]] QList<Style> topStyles(int count) const override;
    [[nodiscard]] Stations topVoted(int count) const override;
    [[nodiscard]] QList<Choice> choices(ChoiceKind kind, int count = -1) const override;
    [[nodiscard]] int choiceCount(ChoiceKind kind) const override;
    [[nodiscard]] Stations search(const SearchQuery& query, int count, int offset = 0) const override;
    quint64 requestSearch(const SearchQuery& query, int offset, int count, bool withCount) override;
    void dropSearches() override { m_dropBelow = m_ticket; }
    [[nodiscard]] int searchCount(const SearchQuery& query) const override;
    [[nodiscard]] QStringList suggestions(const QString& text) const override;
    void requestSuggestions(const QString& text) override;
    void searchOnline(const SearchQuery& query) override;
    void cancelOnlineSearch() override;
    void vote(const Station& station) override;
    void hide(const Station& station) override;

    /// The first start orders India's popular stations differently in the mocks.
    void setFirstStart(bool firstStart);
    /// Answers the last online search as the mocks show: "checking", "found" or "offline".
    void answerOnline(const QString& how);

private:
    bool m_settingUp = false;
    QString m_homeCode = QStringLiteral("IN");
    [[nodiscard]] QStringList keysFor(const SearchQuery& query) const;

    bool m_firstStart = false;
    QString m_onlineText;
    quint64 m_ticket = 0;
    quint64 m_dropBelow = 0;
};

class FakeLibrary : public Library
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakeLibrary)

public:
    explicit FakeLibrary(QObject* parent = nullptr);
    ~FakeLibrary() override;

    [[nodiscard]] Stations favourites() const override;
    [[nodiscard]] Stations favouritesIn(const QString& folderId) const override;
    [[nodiscard]] int favouriteCount(const QString& folderId) const override;
    [[nodiscard]] bool isFavourite(const QString& stationId) const override;
    void setFavourite(const Station& station, bool favourite) override;
    void undoRemove(const Station& station) override;
    void setPinned(const Station& station, bool pinned) override;
    void moveFavourite(const Station& station, int index, const QString& folderId) override;
    void moveToFolder(const Station& station, const QString& folderId) override;
    void sortFavourites(FavouriteOrder order) override;
    [[nodiscard]] QList<Folder> folders() const override;
    QString addFolder(const QString& name) override;
    bool renameFolder(const QString& folderId, const QString& name) override;
    bool removeFolder(const QString& folderId) override;
    void undoRemoveFolder() override;
    void checkAddress(const QString& address) override;
    void cancelAddressCheck() override;
    Station addStation(const StationDetails& details) override;
    void editStation(const Station& station, const StationDetails& details) override;
    void setLoudness(const Station& station, int percent) override;
    void removeStation(const Station& station) override;
    ImportRead readImport(const QString& path, const QString& app = {}) override;
    TransferResult importRead(const QString& folderId, const QString& newFolder, bool check) override;
    TransferResult exportFavourites(const QString& folderId, ExportFormat format, const QString& path) override;
    TransferResult backUp(const QString& path) override;
    [[nodiscard]] Stations recentlyPlayed(int count) const override;
    [[nodiscard]] QList<SongPlay> songHistory(const QString& search = {}, const QString& stationId = {}) const override;
    [[nodiscard]] int songHistoryCount(const QString& search = {}, const QString& stationId = {}) const override;
    [[nodiscard]] QString coverFile(const Song& song) const override { return m_covers.value(song.line()); }
    /// A cover kept for a song, for tests.
    void setCoverFile(const Song& song, const QString& file) { m_covers.insert(song.line(), file); }
    [[nodiscard]] QList<StationPlay> stationHistory(const QString& search = {}) const override;
    [[nodiscard]] int stationHistoryCount() const override;
    void clearSongHistory() override;
    void clearStationHistory() override;
    TransferResult exportSongs(const QString& path, bool csv, const QString& search,
                               const QString& stationId = {}) override;
    quint64 requestHistoryDays(bool songs, const QString& search, const QString& stationId = {}) override;
    quint64 requestHistoryPage(bool songs, const QString& search, int offset, int count,
                               const QString& stationId = {}) override;

    /// Address checks wait for answerCheck(), for pictures of a check under way.
    void setChecksHeld(bool held) { m_checksHeld = held; }
    void answerCheck();

    /// No favourites and no history, as at the first start.
    void clear();
    /// What the mocks show after importing a file: 27 more favourites in "my-stations".
    void addImported();

private:
    struct FakeFolder
    {
        QString id;
        QString name;
        QStringList keys;
    };
    [[nodiscard]] QStringList ordered(const QStringList& keys) const;

    QStringList m_favourites;
    QStringList m_pinned;
    QList<FakeFolder> m_folders;
    /// The folder deleted last and where it stood, for Undo.
    std::optional<std::pair<FakeFolder, int>> m_removedFolder;
    QHash<QString, int> m_removedAt;
    bool m_imported = false;
    bool m_checksHeld = false;
    QString m_checking;
    QHash<QString, Station> m_own;
    QHash<QString, int> m_loudness;
    QStringList m_recent;
    QHash<QString, QString> m_covers;
    bool m_songsCleared = false;
    bool m_stationsCleared = false;
    quint64 m_historyTicket = 0;
};

class FakePlayer : public Player
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakePlayer)

public:
    explicit FakePlayer(const FakeLibrary& library, QObject* parent = nullptr);
    ~FakePlayer() override;

    [[nodiscard]] PlayingState state() const override { return m_state; }
    void play(const Station& station) override;
    void stop() override;
    void playOrStop() override;
    void retry() override;
    void playPreviousFavourite() override;
    void playNextFavourite() override;
    void setVolume(int volume) override;
    void setMuted(bool muted) override;
    void setRecording(bool recording) override;

    /// Puts the whole state at once, for the named states below.
    void setState(const PlayingState& state);

private:
    void step(int by);

    const FakeLibrary& m_library;
    PlayingState m_state;
};

/// The three stand-ins together, with the named states the debug hooks and the tests set.
/// The recordings the mocks draw: five songs and the whole recordings that make up the rest.
class FakeRecordings : public Recordings
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakeRecordings)

public:
    explicit FakeRecordings(QObject* parent = nullptr);
    ~FakeRecordings() override;

    [[nodiscard]] QList<Recording> recordings() const override { return m_list; }
    [[nodiscard]] qint64 totalBytes() const override;
    [[nodiscard]] QString folder() const override;
    bool remove(const QString& path) override;
    bool undoRemove() override;
    void clear();

private:
    QList<Recording> m_list;
    QList<std::pair<int, Recording>> m_removed;
};

class FakeData
{
public:
    FakeData();

    [[nodiscard]] FakeCatalogue* catalogue() { return &m_catalogue; }
    [[nodiscard]] FakeLibrary* library() { return &m_library; }
    [[nodiscard]] FakePlayer* player() { return &m_player; }
    [[nodiscard]] FakeRecordings* recordings() { return &m_recordings; }

    /// The station the mocks call by `key` ("jazz", "gold", ...); invalid for an unknown key.
    [[nodiscard]] static Station station(const QString& key);
    /// The states of the playing bar, by the names `bar:<name>` takes: nothing, stopped,
    /// connecting, playing, nosong, reconnecting, error, recording, sleep, equalizer, rec-wait, saving,
    /// muted.
    [[nodiscard]] static QStringList barStates();
    /// Sets `bar:<name>`, `home:first-start` or `online:<checking|found|offline>`; false for a
    /// name it does not know.
    bool apply(const QString& name);

private:
    FakeCatalogue m_catalogue;
    FakeLibrary m_library;
    FakePlayer m_player;
    FakeRecordings m_recordings;
};

} // namespace radiobox::ui::model
