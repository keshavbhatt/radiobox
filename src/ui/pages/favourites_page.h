#pragma once

#include "ui/model/station.h"
#include "ui/pages/page.h"

#include <QHash>
#include <QList>
#include <QPoint>

class QButtonGroup;
class QScrollArea;
class QHBoxLayout;
class QMenu;
class QPushButton;
class QToolButton;

namespace tk::ui {
class EmptyState;
class SegmentBox;
class StatusLine;
} // namespace tk::ui

namespace radiobox::ui {

namespace model {
class Library;
struct Folder;
} // namespace model

class RecycleGrid;
class RecycleList;
class StationCard;
class StationRow;

/// The favourites, as cards or as a list, a folder at a time: pinned ones first, the rest in
/// the user's order, which Move up and Move down in a station's menu change.
class FavouritesPage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FavouritesPage)

public:
    enum class View
    {
        Cards,
        List,
    };

    explicit FavouritesPage(model::Library& library, QWidget* parent = nullptr);
    ~FavouritesPage() override;

    void setNarrow(bool narrow) override;
    void setPlaying(const QString& stationId);

    [[nodiscard]] QString folder() const { return m_folder; }
    /// Opens a folder; an empty id: all the favourites.
    void openFolder(const QString& folderId);
    [[nodiscard]] View view() const { return m_view; }
    void setView(View view);
    /// Scrolls until the station is in sight.
    void reveal(const QString& stationId);

    /// The cards in sight (only those are made).
    [[nodiscard]] QList<StationCard*> cards() const;
    [[nodiscard]] StationCard* card(const QString& stationId) const;
    [[nodiscard]] RecycleGrid* grid() const { return m_cards; }
    [[nodiscard]] RecycleList* list() const { return m_list; }
    /// The row at `index` while it is in sight, else null.
    [[nodiscard]] StationRow* row(int index) const;
    [[nodiscard]] QToolButton* moreButton() const { return m_more; }
    [[nodiscard]] bool isEmpty() const;
    /// The More menu of the head: import, export, sort.
    QMenu* openMoreMenu();
    /// A folder's menu, Rename... and Delete folder..., under `anchor` or at `globalPos`.
    QMenu* openFolderMenu(const QString& folderId, QWidget* anchor, const QPoint& globalPos = {});
    /// The "..." beside the folders, shown while a folder (not All) is open.
    [[nodiscard]] QToolButton* folderMoreButton() const { return m_folderMore; }
    /// Gives the keyboard to the open folder's name, when the part that had it is gone (a folder
    /// renamed or deleted is made anew).
    void takeKeyboardAtFolders();
    /// The folders' choices: All first, then each folder.
    [[nodiscard]] tk::ui::SegmentBox* folderChoices() const { return m_folders; }

Q_SIGNALS:
    /// The user chose cards or a list.
    void viewChosen(radiobox::ui::FavouritesPage::View view);
    void playRequested(const radiobox::ui::model::Station& station);
    /// A station's menu, opened here: pin, move and folder entries come with it.
    void stationMenuRequested(const radiobox::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);
    void favouriteChangeRequested(const radiobox::ui::model::Station& station, bool favourite);
    void browseRequested();
    void importRequested();
    void exportRequested();
    void newFolderRequested();
    void renameFolderRequested(const QString& folderId);
    void deleteFolderRequested(const QString& folderId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void fitColumns() override;

private:
    /// The imported stations being tried: `done` of `total`, `failed` did not play.
    void showImportCheck(int done, int total, int failed);
    QWidget* m_check = nullptr;
    QWidget* m_reading = nullptr;
    tk::ui::StatusLine* m_checkLine = nullptr;
    bool m_checkDone = false;
    /// Lets the station of the card or row `grip` is in be dragged by it, to another place in the
    /// order or onto a folder.
    void dragFrom(QWidget* grip);
    [[nodiscard]] static model::Station stationOf(const QObject* grip);
    void startDrag(const model::Station& station);
    /// Where a drop at `pos` (in the page's widget) puts the station: a folder's id in `folder`,
    /// or an index in the order; -1 for neither.
    [[nodiscard]] int dropIndex(const QPoint& pos, QString* folder) const;
    void rebuildFolders();
    void rebuild();
    QWidget* makeCard(QWidget* parent);
    void fillCard(QWidget* widget, int index);
    QWidget* makeRow(QWidget* parent);
    void fillRow(QWidget* widget, int index);
    [[nodiscard]] int indexOf(const QString& stationId) const;
    [[nodiscard]] int columns() const;

    model::Library& m_library;
    QString m_folder;
    View m_view = View::Cards;
    QString m_playing;
    model::Stations m_shown;
    QPoint m_pressedAt;

    QToolButton* m_more;
    QWidget* m_bar;
    QHBoxLayout* m_barRow;
    tk::ui::SegmentBox* m_folders = nullptr;
    QScrollArea* m_folderStrip = nullptr;
    QButtonGroup* m_folderGroup = nullptr;
    QList<QString> m_folderIds;
    QPushButton* m_newFolder;
    /// The open folder's menu: rename, delete.
    QToolButton* m_folderMore;
    tk::ui::SegmentBox* m_views;
    RecycleGrid* m_cards;
    QWidget* m_listHolder;
    RecycleList* m_list;
    tk::ui::StatusLine* m_hint;
    tk::ui::EmptyState* m_empty;
    /// Said in a folder that holds no station yet, where the page would be blank.
    QWidget* m_folderEmpty;
};

} // namespace radiobox::ui
