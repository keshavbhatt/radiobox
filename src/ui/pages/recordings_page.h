#pragma once

#include "ui/model/sources.h"
#include "ui/pages/page.h"

class QPushButton;
class QVBoxLayout;

namespace tk::ui {
class EmptyState;
class PathLine;
class SegmentBox;
} // namespace tk::ui

namespace radiobird::ui {

class RecycleList;
class RowFrame;

/// Recordings: the one being made, then the files, newest first, songs or whole recordings, and
/// the folder they are in.
class RecordingsPage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecordingsPage)

public:
    /// `recordings` may be missing (a window without them shows none).
    RecordingsPage(model::Recordings* recordings, model::Player& player, QWidget* parent = nullptr);
    ~RecordingsPage() override;

    /// Songs (true) or whole recordings.
    void setSongs(bool songs);
    /// The one being made and the files in sight (only those are made).
    [[nodiscard]] QList<RowFrame*> rows() const;
    [[nodiscard]] RecycleList* files() const { return m_files; }
    [[nodiscard]] RowFrame* liveRow() const { return m_live; }
    [[nodiscard]] bool isEmpty() const;
    /// A narrow window keeps the icon of Open folder only.
    void setNarrow(bool narrow) override;

    /// "7.4 MB", "96 MB": one decimal below ten.
    [[nodiscard]] static QString sizeText(qint64 bytes);
    /// "Jazz Cellar · 5:08 · today 21:37".
    [[nodiscard]] static QString fileLine(const model::Recording& recording, const QDate& today);
    /// "04:12".
    [[nodiscard]] static QString clockText(int seconds);

Q_SIGNALS:
    void playRequested(const QString& path);
    void showRequested(const QString& path);
    void removeRequested(const QString& path);
    void openFolderRequested(const QString& folder);
    void stopRecordingRequested();
    /// The recording being made was clicked.
    void nowPlayingRequested();
    void settingsRequested();

private:
    void rebuild();
    void refreshLive();
    QWidget* makeRow(QWidget* parent);
    void fillRow(QWidget* widget, int index);

    model::Recordings* m_recordings;
    model::Player& m_player;
    bool m_songs = true;
    tk::ui::SegmentBox* m_kinds;
    QPushButton* m_openFolder;
    QWidget* m_list;
    QVBoxLayout* m_listColumn;
    RowFrame* m_live = nullptr;
    RecycleList* m_files;
    /// The files shown, and whether there are any of either kind.
    QList<model::Recording> m_shown;
    bool m_anyFiles = false;
    /// The files there were at the last rebuild: one more means a recording has just arrived.
    qsizetype m_knownCount = 0;
    QDate m_today;
    tk::ui::PathLine* m_path;
    tk::ui::EmptyState* m_empty;
};

} // namespace radiobird::ui
