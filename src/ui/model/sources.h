#pragma once

#include "ui/model/playing_state.h"
#include "ui/model/search.h"
#include "ui/model/station.h"

#include <QDateTime>
#include <QObject>
#include <QStringList>

/// What the interface needs from the services, and nothing more. The services implement these
/// (or adapters over them do); the interface holds only these pointers. No call blocks: what is
/// not known yet comes later with a changed signal.
namespace radiobox::ui::model {

/// The station directory: what is popular, what is new, what there is to browse.
class Catalogue : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Catalogue)

public:
    using QObject::QObject;
    ~Catalogue() override = default;

    /// How many stations the list holds.
    [[nodiscard]] virtual int stationCount() const = 0;
    /// The first start: the list that comes with the app is being put in, so counts are only
    /// part of the truth. changed() comes when it is done.
    [[nodiscard]] virtual bool isSettingUp() const { return false; }
    /// The country Home shows popular stations from: the user's choice, else the desktop's
    /// region. Never looked up from the network.
    [[nodiscard]] virtual QString homeCountry() const = 0;
    /// Its code, as a search's country is given.
    [[nodiscard]] virtual QString homeCountryCode() const = 0;
    /// The most played stations of `country`, best first, at most `count`.
    [[nodiscard]] virtual Stations popularIn(const QString& country, int count) const = 0;
    /// The stations played most worldwide lately, at most `count`.
    [[nodiscard]] virtual Stations trending(int count) const = 0;
    /// The styles with the most stations, at most `count`.
    [[nodiscard]] virtual QList<Style> topStyles(int count) const = 0;
    /// The stations with the most votes, at most `count`.
    [[nodiscard]] virtual Stations topVoted(int count) const = 0;

    /// The countries, languages, styles or formats, those with the most stations first; all of
    /// them when `count` is negative.
    [[nodiscard]] virtual QList<Choice> choices(ChoiceKind kind, int count = -1) const = 0;
    /// How many countries, languages, styles or formats there are.
    [[nodiscard]] virtual int choiceCount(ChoiceKind kind) const = 0;

    /// The stations a query finds in the list on this computer, at most `count`, from `offset`.
    [[nodiscard]] virtual Stations search(const SearchQuery& query, int count, int offset = 0) const = 0;
    /// How many stations the query finds, without a limit.
    [[nodiscard]] virtual int searchCount(const SearchQuery& query) const = 0;
    /// Asks for the stations `query` finds from `offset`, at most `count`, and with `withCount`
    /// how many it finds in all, without waiting: searchAnswered() brings them with the number
    /// returned here. A list reads its rows this way, so the window never waits for the list.
    virtual quint64 requestSearch(const SearchQuery& query, int offset, int count, bool withCount) = 0;
    /// The answers to the searches asked so far are not wanted any more.
    virtual void dropSearches() = 0;
    /// Searches to offer when `text` finds nothing, each of which finds something.
    [[nodiscard]] virtual QStringList suggestions(const QString& text) const = 0;
    /// suggestions() without waiting: suggestionsAnswered() brings them.
    virtual void requestSuggestions(const QString& text) = 0;

    /// Sends the query to the online list too, after a short pause in typing; what it finds
    /// comes with onlineSearchFinished(). A newer call replaces an older one.
    virtual void searchOnline(const SearchQuery& query) = 0;
    virtual void cancelOnlineSearch() = 0;

    /// "Vote for this station".
    virtual void vote(const Station& station) = 0;
    /// "Never show this station".
    virtual void hide(const Station& station) = 0;

Q_SIGNALS:
    /// The list was updated: everything above may answer differently.
    void changed();
    /// The online list is being asked for `text` (after the typing pause).
    void onlineSearchStarted(const QString& text);
    /// The online list answered for `text`; `added` are the stations it had that this computer
    /// did not, now kept here too.
    void onlineSearchFinished(const QString& text, const radiobox::ui::model::Stations& added);
    /// A vote for `name` was answered: counted, refused (`answered` but not `ok`), or radio-browser.info
    /// did not answer.
    void voteAnswered(const QString& name, bool ok, bool answered);
    /// The online list could not be reached: the results are the saved list's alone.
    void onlineSearchUnavailable(const QString& text);
    /// The answer to requestSearch() number `ticket`: `total` is -1 when the count was not asked.
    void searchAnswered(quint64 ticket, int total, const radiobox::ui::model::Stations& stations);
    /// The answer to requestSuggestions(`text`).
    void suggestionsAnswered(const QString& text, const QStringList& offers);
    /// Something went wrong that the listener must know about, said in plain words with what to
    /// do: the window shows it as a toast that stays until it is put away.
    void problem(const QString& text);
};

/// The user's own stations: favourites and what was played.
/// A folder of favourites.
struct Folder
{
    QString id;
    QString name;
    int count = 0;
};

/// What a stream address turned out to be, once checked.
struct AddressCheck
{
    QString address;
    bool plays = false;
    QString codec;
    int bitrate = 0;
    /// 1 or 2 when the stream says, else 0.
    int channels = 0;
    /// What the stream calls itself and its style, when it says.
    QString name;
    QString style;
    /// The station the station list knows at this address, kept as that station when added;
    /// invalid when the list does not know the address.
    Station listed;
};

/// A station as the user describes it in Add a station or Edit station.
struct StationDetails
{
    QString address;
    QString name;
    QString folderId;
    QString style;
    /// A picture file, or empty for the station's own.
    QString picture;
    /// Add a station: the id of the listed station the address belongs to (AddressCheck::listed),
    /// which is kept instead of a station of the user's own. Empty for none.
    QString listedId;
};

/// The folder id importRead() takes to keep the stations in the folders the file has.
inline constexpr QStringView kSourceFolders = u"source";

/// A file or app read for import, waiting for the user's word.
struct ImportRead
{
    QString path;
    /// Why nothing could be read; empty when it worked.
    QString error;
    int stations = 0;
    /// Already favourites: they are left out.
    int alreadyThere = 0;
    /// Entries of the file with no address a radio can play (a local file, a web page, nothing):
    /// left out.
    int skipped = 0;
    /// The folders the file keeps its stations in, when it has any.
    QStringList sourceFolders;
    /// The folder the stations would go into, named after the file or the app.
    QString folderName;
    /// A Radiobox full backup: importing it replaces what the library holds.
    bool backup = false;
};

/// What an import, export or backup did.
struct TransferResult
{
    QString error;
    int count = 0;
    QString folderId;
    /// A full backup was restored: count is its favourites, songs its songs.
    bool restored = false;
    int songs = 0;
    /// Imported stations left out: already favourites, or the same station twice in the file.
    int alreadyThere = 0;
    [[nodiscard]] bool ok() const { return error.isEmpty(); }
};

enum class ExportFormat
{
    Opml,
    M3u,
    Json,
};

/// A song a station named, in History.
struct SongPlay
{
    Song song;
    /// The station that played it, for its name and its picture's hue.
    Station station;
    QDateTime playedAt;
};

/// A time a station played, in History.
struct StationPlay
{
    Station station;
    QDateTime startedAt;
    /// How long it played; 0 while it still plays.
    int seconds = 0;
};

/// How far back History looks, as its subtitle says.
inline constexpr int kHistoryDays = 30;

/// How many songs, or station plays, of History fall on a day.
struct HistoryDay
{
    QDate day;
    int count = 0;
};

enum class FavouriteOrder
{
    Name,
    MostPlayed,
};

class Library : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Library)

public:
    using QObject::QObject;
    ~Library() override = default;

    /// False until the favourites and folders are first read: a place shows nothing until then,
    /// not "No favourites yet".
    [[nodiscard]] virtual bool favouritesKnown() const { return true; }
    /// Every favourite in the user's order, pinned ones first.
    [[nodiscard]] virtual Stations favourites() const = 0;
    /// The favourites in a folder, in the same order; an empty id: all of them.
    [[nodiscard]] virtual Stations favouritesIn(const QString& folderId) const = 0;
    /// How many favourites a folder holds; an empty id: all of them.
    [[nodiscard]] virtual int favouriteCount(const QString& folderId) const = 0;
    [[nodiscard]] virtual bool isFavourite(const QString& stationId) const = 0;
    /// Removing one can be undone with undoRemove().
    virtual void setFavourite(const Station& station, bool favourite) = 0;
    virtual void undoRemove(const Station& station) = 0;
    virtual void setPinned(const Station& station, bool pinned) = 0;
    /// Moves a favourite to `index` among favouritesIn(folderId).
    virtual void moveFavourite(const Station& station, int index, const QString& folderId) = 0;
    /// Puts a favourite in a folder (an empty id: in none).
    virtual void moveToFolder(const Station& station, const QString& folderId) = 0;
    /// Sorts the favourites once; they can be moved by hand again after.
    virtual void sortFavourites(FavouriteOrder order) = 0;

    /// The folders, in the user's order, with how many favourites each holds.
    [[nodiscard]] virtual QList<Folder> folders() const = 0;
    /// A new folder; its id.
    virtual QString addFolder(const QString& name) = 0;
    /// A folder's new name; false when the name is empty or the folder is gone.
    virtual bool renameFolder(const QString& folderId, const QString& name) = 0;
    /// Deletes a folder; its stations stay in Favourites, in no folder. undoRemoveFolder() makes
    /// the last one deleted again, in its place and with its stations.
    virtual bool removeFolder(const QString& folderId) = 0;
    virtual void undoRemoveFolder() = 0;

    /// Checks whether an address plays; addressChecked() answers.
    virtual void checkAddress(const QString& address) = 0;
    virtual void cancelAddressCheck() = 0;
    /// A station added by its address: it goes into Favourites, at the end.
    virtual Station addStation(const StationDetails& details) = 0;
    /// Renames a station, moves it to a folder, gives it another style or picture; the change
    /// stays on this computer.
    virtual void editStation(const Station& station, const StationDetails& details) = 0;
    virtual void setLoudness(const Station& station, int percent) = 0;
    /// A station added by address is forgotten; another leaves Favourites.
    virtual void removeStation(const Station& station) = 0;

    /// Reads a file, or an app's list when `app` is given, and keeps it until importRead().
    virtual ImportRead readImport(const QString& path, const QString& app = {}) = 0;
    /// Imports what readImport() read into a folder (an empty id: `newFolder`, or none when
    /// that is empty too; kSourceFolders: the folders the file has, made when missing). With
    /// `check`, each station's address is tried after, and those that do not play are marked.
    virtual TransferResult importRead(const QString& folderId, const QString& newFolder, bool check) = 0;
    virtual TransferResult exportFavourites(const QString& folderId, ExportFormat format, const QString& path) = 0;
    /// Favourites, folders, histories and pictures in one file.
    virtual TransferResult backUp(const QString& path) = 0;
    /// The stations played, latest first, each once, at most `count`.
    [[nodiscard]] virtual Stations recentlyPlayed(int count) const = 0;

    /// The songs of the last kHistoryDays, newest first; every word of `search` must be in the
    /// artist, title or station. With `stationId`, only the songs that station played (History
    /// opened from Now playing's Show all).
    [[nodiscard]] virtual QList<SongPlay> songHistory(const QString& search = {}, const QString& stationId = {}) const = 0;
    [[nodiscard]] virtual int songHistoryCount(const QString& search = {}, const QString& stationId = {}) const = 0;
    /// The cover kept on this computer for a song, a picture file, or empty.
    [[nodiscard]] virtual QString coverFile(const Song& song) const
    {
        Q_UNUSED(song)
        return {};
    }
    /// The stations played in the last kHistoryDays, newest first.
    [[nodiscard]] virtual QList<StationPlay> stationHistory(const QString& search = {}) const = 0;
    /// How many stations, each counted once.
    [[nodiscard]] virtual int stationHistoryCount() const = 0;
    virtual void clearSongHistory() = 0;
    /// Forgets the stations played; favourites stay.
    virtual void clearStationHistory() = 0;
    /// The songs `search` finds (every song when it is empty) as text
    /// ("21:42  Artist - Title  (Station)") or CSV.
    virtual TransferResult exportSongs(const QString& path, bool csv, const QString& search,
                                       const QString& stationId = {}) = 0;

    /// Asks how many of the songs (`songs`), or of the station plays, of the last kHistoryDays that
    /// `search` finds fall on each day, newest first, without waiting: historyDaysAnswered() brings
    /// them with the number returned here. History reads its rows this way, a page at a time.
    /// `stationId` keeps only that station's songs.
    virtual quint64 requestHistoryDays(bool songs, const QString& search, const QString& stationId = {}) = 0;
    /// Asks for `count` of them from `offset`: historyPageAnswered() brings them.
    virtual quint64 requestHistoryPage(bool songs, const QString& search, int offset, int count,
                                       const QString& stationId = {}) = 0;

Q_SIGNALS:
    void favouritesChanged();
    void foldersChanged();
    void addressChecked(const radiobox::ui::model::AddressCheck& check);
    /// Imported stations being tried after an import with the check: `done` of `total` tried,
    /// `failed` of them did not play. Done when `done` equals `total`.
    void importCheckProgress(int done, int total, int failed);
    void historyChanged();
    /// The answer to requestHistoryDays() number `ticket`.
    void historyDaysAnswered(quint64 ticket, const QList<radiobox::ui::model::HistoryDay>& days);
    /// The answer to requestHistoryPage() number `ticket`: songs or station plays, as asked.
    void historyPageAnswered(quint64 ticket, const QList<radiobox::ui::model::SongPlay>& songs,
                             const QList<radiobox::ui::model::StationPlay>& stations);
    /// Something went wrong that the listener must know about, said in plain words with what to
    /// do: the window shows it as a toast that stays until it is put away.
    void problem(const QString& text);
};

/// The player, as far as the playing bar and the places see it.
/// A file a recording made.
struct Recording
{
    QString path;
    Station station;
    int seconds = 0;
    qint64 bytes = 0;
    QDateTime finishedAt;
    /// A whole recording, until Stop; else one song.
    bool whole = false;
};

/// Stations' logos fetched from the addresses the station list gives, kept on this computer.
class Logos : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Logos)

public:
    using QObject::QObject;
    ~Logos() override = default;

    /// Asks for the logo at `address`, without waiting: fetched() brings the file it is kept in,
    /// failed() says there is none to show. A logo kept already answers without going online.
    virtual void fetch(const QString& address) = 0;
    /// Stops fetching it: nothing on the screen wants it any more.
    virtual void cancel(const QString& address) = 0;

Q_SIGNALS:
    void fetched(const QString& address, const QString& file);
    void failed(const QString& address);
};

/// The recordings made, as the Recordings place shows them.
class Recordings : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Recordings)

public:
    using QObject::QObject;
    ~Recordings() override = default;

    /// Newest first.
    [[nodiscard]] virtual QList<Recording> recordings() const = 0;
    [[nodiscard]] virtual qint64 totalBytes() const = 0;
    /// Where new recordings go.
    [[nodiscard]] virtual QString folder() const = 0;
    /// Moves the file to the desktop's bin; false when it could not.
    virtual bool remove(const QString& path) = 0;
    /// Brings back the file remove() took last.
    virtual bool undoRemove() = 0;

Q_SIGNALS:
    void changed();
};

class Player : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Player)

public:
    using QObject::QObject;
    ~Player() override = default;

    [[nodiscard]] virtual PlayingState state() const = 0;

    virtual void play(const Station& station) = 0;
    virtual void stop() = 0;
    /// Stops what plays, or plays the last station again.
    virtual void playOrStop() = 0;
    /// Tries a station that did not answer once more.
    virtual void retry() = 0;
    virtual void playPreviousFavourite() = 0;
    virtual void playNextFavourite() = 0;
    /// 0 to 100.
    virtual void setVolume(int volume) = 0;
    virtual void setMuted(bool muted) = 0;
    /// Records the station that plays, or stops recording it.
    virtual void setRecording(bool recording) = 0;

Q_SIGNALS:
    /// Any part of state() changed.
    void stateChanged();
    /// Something went wrong that the listener must know about, said in plain words with what to
    /// do: the window shows it as a toast that stays until it is put away.
    void problem(const QString& text);
    /// A recording stopped and its files are written: `files` songs, or with `wholeSeconds` > 0
    /// one whole file of that length.
    void recordingSaved(const QString& station, int files, int wholeSeconds);
    /// A recording stopped and kept nothing: no song began from its start while it ran, and
    /// songs joined in the middle are left out (Settings, Recording).
    void recordingKeptNothing(const QString& station);
};

} // namespace radiobox::ui::model
