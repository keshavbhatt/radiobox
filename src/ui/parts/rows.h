#pragma once

#include "ui/model/station.h"

#include <QAbstractButton>

#include <utility>

class QHBoxLayout;
class QLabel;
class QPushButton;
class QToolButton;

namespace tk::ui {
class Badge;
class ElidedLabel;
} // namespace tk::ui

namespace radiobox::ui {

class Line;
class StationArt;

/// Where `match` stands in `name`, case and accents aside as the search finds it ("cafe" in
/// "Café del Mar"): its first letter and the one after its last, in `name`; {-1, -1} when not.
[[nodiscard]] std::pair<qsizetype, qsizetype> matchIn(const QString& name, const QString& match);

/// The ground of a row in a list: room at its sides, a shade under the pointer, the app's soft
/// colour while it is the one in use. One click acts; Enter and Space too.
class RowFrame : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RowFrame)

public:
    explicit RowFrame(QWidget* parent = nullptr);
    ~RowFrame() override;

    /// The row in use (the station that plays): the app's soft colour under it.
    void setCurrent(bool current);
    [[nodiscard]] bool isCurrent() const { return m_current; }
    /// Draws the row as under the pointer whatever the pointer does: for grabs and tests.
    void setForcedHover(bool hover);
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

Q_SIGNALS:
    void menuRequested(QWidget* anchor, const QPoint& globalPos);

protected:
    [[nodiscard]] QHBoxLayout* row() const { return m_row; }
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    QHBoxLayout* m_row;
    bool m_current = false;
    bool m_forcedHover = false;
};

/// A name with the part that matched a search in the app colour, cut at the end with the whole
/// name in a tooltip when it does not fit.
class MarkedName : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MarkedName)

public:
    explicit MarkedName(QWidget* parent = nullptr);
    ~MarkedName() override;

    void setName(const QString& name, const QString& match = {});
    /// Draws a pin before the name, for a pinned favourite.
    void setPinned(bool pinned);
    [[nodiscard]] QString name() const { return m_name; }
    [[nodiscard]] bool isCut() const;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    [[nodiscard]] int pinRoom() const;

    QString m_name;
    QString m_match;
    bool m_pinned = false;
};

/// A station in a list: its picture, its name (the searched words marked), where it is from, the
/// format, the heart and More. A station that has not answered lately is faint, says so, and
/// offers Try anyway; one just found online carries New.
class StationRow : public RowFrame
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(StationRow)

public:
    explicit StationRow(const model::Station& station, QWidget* parent = nullptr);
    ~StationRow() override;

    [[nodiscard]] const model::Station& station() const { return m_station; }
    /// Shows another station, as a list reusing its rows does; an empty station leaves the row
    /// blank until its station is read.
    void setStation(const model::Station& station);
    void setMatch(const QString& match);
    void setFavourite(bool favourite);
    void setPlaying(bool playing);
    /// The value at the right in place of the format: when and how long it played (History).
    void setMeta(const QString& meta);
    void setPinShown(bool shown);
    /// The drag handle before the picture, in Favourites.
    void setGripShown(bool shown);
    [[nodiscard]] QWidget* grip() const { return m_grip; }
    [[nodiscard]] QToolButton* heart() const { return m_heart; }
    [[nodiscard]] QToolButton* moreButton() const { return m_more; }
    [[nodiscard]] QPushButton* tryAnyway() const { return m_try; }

Q_SIGNALS:
    void favouriteToggled(bool favourite);

private:
    void refresh();

    model::Station m_station;
    StationArt* m_art;
    MarkedName* m_name;
    tk::ui::ElidedLabel* m_place;
    QWidget* m_dead;
    tk::ui::Badge* m_new;
    QWidget* m_live;
    QWidget* m_grip = nullptr;
    bool m_pinShown = false;
    QLabel* m_meta;
    QPushButton* m_try;
    QToolButton* m_heart;
    QToolButton* m_more;
};

/// A song as a station named it: its picture, title and artist, the station, the time, and the
/// actions to copy it, look it up and play the station again.
class SongRow : public RowFrame
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SongRow)

public:
    struct Options
    {
        /// The song's picture at the left (History); none in Now playing's list.
        bool picture = true;
        /// The station's name in its own column; empty to leave it out.
        QString station;
        /// The station's hue, for the song's picture.
        int hue = -1;
        /// The time it played, "21:42".
        QString time;
        /// Play the station again, at the end of the actions.
        bool playAction = true;
        /// The station's column shown; left out when every row is the same station's.
        bool stationColumn = true;
        /// The station it played on: its picture stands in for a song with no cover.
        model::Station from = {};
    };

    SongRow(const model::Song& song, const Options& options, QWidget* parent = nullptr);
    ~SongRow() override;

    [[nodiscard]] const model::Song& song() const { return m_song; }
    /// The song's picture; null in a list without pictures.
    [[nodiscard]] StationArt* art() const { return m_art; }
    /// Shows another song, as a list reusing its rows does. The parts the row was made without
    /// (the picture, the station's column, the time) stay out.
    void setSong(const model::Song& song, const Options& options);

Q_SIGNALS:
    void copyRequested();
    void searchRequested();
    void playRequested();

private:
    model::Song m_song;
    StationArt* m_art = nullptr;
    Line* m_title;
    Line* m_artist;
    Line* m_station = nullptr;
    QLabel* m_time = nullptr;
    QToolButton* m_play = nullptr;
};

/// A recording in Recordings: the file's name, the station, length and day under it, its size,
/// and Play, Show in folder and Delete. The one being made has a red mark and Stop.
class RecordingRow : public RowFrame
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecordingRow)

public:
    /// A file. `hue` is its station's, for the song's picture.
    RecordingRow(const QString& name, const QString& line, int hue, const QString& size, QWidget* parent = nullptr);
    /// The recording being made, with its Stop; or (`saving`) the last song of one that stopped,
    /// with a turning ring while its file is written.
    RecordingRow(const QString& name, const QString& line, QWidget* parent = nullptr, bool saving = false);
    ~RecordingRow() override;

    [[nodiscard]] bool isLive() const { return m_live; }
    void setLine(const QString& line);
    /// Shows another file, for a list that fills its rows again as they scroll.
    void setFile(const QString& name, const QString& line, int hue, const QString& size);

Q_SIGNALS:
    void playRequested();
    void showRequested();
    void removeRequested();
    void stopRequested();

private:
    void build(const QString& name, const QString& line);

    bool m_live;
    Line* m_title = nullptr;
    Line* m_line = nullptr;
    StationArt* m_art = nullptr;
    QLabel* m_size = nullptr;
};

} // namespace radiobox::ui
