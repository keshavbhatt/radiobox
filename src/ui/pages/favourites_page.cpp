#include "ui/pages/favourites_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/overlays.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/model/sources.h"
#include "ui/parts/controls.h"
#include "ui/parts/recycle_grid.h"
#include "ui/parts/recycle_list.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCursor>
#include <QDrag>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QAction>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLocale>
#include <QMenu>
#include <QTimer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

/// Reading the favourites longer than this shows that it is under way.
constexpr int kReadingAfterMs = 300;

/// The gap between cards, as on the shelves of Home.
constexpr int kCardGap = 4;
constexpr int kMoreMenuWidth = 230;
/// Marks a grip that drags its station.
constexpr char kGrip[] = "dragsStation";

/// What a drag of a favourite carries: its id.
const QString kStationMime = u"application/x-radiobox-station"_s;

/// The folders' segments in a strip as wide as the room left beside them: with more folders than
/// fit, it scrolls sideways instead of widening the page.
class FolderStrip : public QScrollArea
{
public:
    explicit FolderStrip(QWidget* parent)
        : QScrollArea(parent)
    {
        setObjectName(u"folderStrip"_s);
        setFrameShape(QFrame::NoFrame);
        setWidgetResizable(false);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // As wide as the segments when there is room, narrower when there is not.
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        viewport()->setAutoFillBackground(false);
        setAutoFillBackground(false);
    }

    void hold(QWidget* segments)
    {
        setWidget(segments);
        segments->adjustSize();
        fit();
        // A folder renamed or deleted makes the strip narrower: the bar closes up.
        updateGeometry();
    }

    [[nodiscard]] QSize sizeHint() const override
    {
        return widget() == nullptr ? QSize() : widget()->sizeHint();
    }
    [[nodiscard]] QSize minimumSizeHint() const override { return {0, height()}; }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QScrollArea::resizeEvent(event);
        fit();
    }

private:
    void fit()
    {
        if (widget() == nullptr) {
            return;
        }
        const QSize wanted = widget()->sizeHint();
        const bool over = wanted.width() > width();
        const int high = wanted.height() + (over ? horizontalScrollBar()->sizeHint().height() : 0);
        if (high != height()) {
            setFixedHeight(high);
        }
    }
};

QString countText(int count)
{
    return FavouritesPage::tr("%Ln station(s)", nullptr, count);
}

} // namespace

FavouritesPage::FavouritesPage(model::Library& library, QWidget* parent)
    : Page(tr("Favourites"), parent)
    , m_library(library)
    , m_more(iconButton(u"ellipsis"_s, tr("More"), {}, tk::ui::Kind::Default, Size::Default, this))
    , m_bar(new QWidget(widget()))
    , m_barRow(new QHBoxLayout(m_bar))
    , m_newFolder(button(tr("New folder"), tk::ui::Kind::Flat, Size::Default, u"folder-plus"_s, m_bar))
    , m_folderMore(iconButton(u"ellipsis"_s, tr("Folder: rename or delete"), {}, tk::ui::Kind::Flat, Size::Default,
                              m_bar))
    , m_views(new SegmentBox({tr("Cards"), tr("List")}, 0, nullptr, m_bar, SegmentFit::Content,
                             {u"layout-grid"_s, u"list"_s}))
    , m_cards(new RecycleGrid([this](QWidget* holder) { return makeCard(holder); },
                              [this](QWidget* card, int index) { fillCard(card, index); }, kCardGap, widget()))
    , m_listHolder(new QWidget(widget()))
    , m_list(new RecycleList([this](int /*kind*/, QWidget* holder) { return makeRow(holder); },
                             [this](QWidget* row, int index) { fillRow(row, index); }, m_listHolder))
    , m_hint(new StatusLine(State::Note,
                            tr("Drag a station, or use Move up and Move down in its menu, to change the order. "
                               "Pinned stations stay first. The first nine also play with Ctrl+1 to Ctrl+9."),
                            {}, m_listHolder))
    , m_empty(new EmptyState(u"heart"_s, tr("No favourites yet"),
                             tr("Click the heart on a station to keep it here. Your first nine favourites are also in "
                                "the tray menu."),
                             EmptyKind::Neutral, widget()))
    , m_folderEmpty(new QWidget(widget()))
{
    setObjectName(u"favouritesPage"_s);
    head()->addAction(m_more);
    connect(m_more, &QToolButton::clicked, this, &FavouritesPage::openMoreMenu);

    m_barRow->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    m_barRow->setSpacing(gap::related());
    m_barRow->addWidget(m_folderMore);
    m_barRow->addWidget(m_newFolder);
    m_barRow->addStretch(1);
    m_folderMore->setObjectName(u"folderMore"_s);
    m_folderMore->hide();
    connect(m_folderMore, &QToolButton::clicked, this, [this] { openFolderMenu(m_folder, m_folderMore); });
    m_barRow->addWidget(m_views);
    m_views->setAccessibleName(tr("Show as"));
    connect(m_newFolder, &QPushButton::clicked, this, &FavouritesPage::newFolderRequested);
    connect(m_views, &SegmentBox::currentChanged, this,
            [this](int index) {
                setView(index == 0 ? View::Cards : View::List);
                Q_EMIT viewChosen(m_view);
            });

    auto* listColumn = new QVBoxLayout(m_listHolder);
    listColumn->setContentsMargins(0, 0, 0, 0);
    listColumn->setSpacing(gap::sections());
    auto* listRow = new QHBoxLayout;
    listRow->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    listRow->addWidget(m_list);
    listColumn->addLayout(listRow);
    auto* hintRow = new QHBoxLayout;
    hintRow->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    hintRow->addWidget(m_hint);
    listColumn->addLayout(hintRow);
    m_hint->setIcon(u"grip-vertical"_s);

    QPushButton* browse = button(tr("Browse stations"), tk::ui::Kind::Primary, Size::Default, u"compass"_s);
    QPushButton* import = button(tr("Import stations..."), tk::ui::Kind::Default, Size::Default, u"download"_s);
    connect(browse, &QPushButton::clicked, this, &FavouritesPage::browseRequested);
    connect(import, &QPushButton::clicked, this, &FavouritesPage::importRequested);
    m_empty->addAction(browse);
    m_empty->addAction(import);

    auto* folderEmptyRow = new QHBoxLayout(m_folderEmpty);
    folderEmptyRow->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    auto* folderEmpty =
        new StatusLine(State::Note,
                       tr("Nothing in this folder yet. Drag a station onto its name, or choose Move to a folder "
                          "in a favourite's menu."),
                       {}, m_folderEmpty);
    folderEmpty->setIcon(u"folder"_s);
    folderEmptyRow->addWidget(folderEmpty);

    // Imported stations being tried, then how it went; the stations can be played meanwhile. The
    // result stays until another folder is chosen.
    m_check = new QWidget(widget());
    auto* checkRow = new QHBoxLayout(m_check);
    checkRow->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    m_checkLine = new StatusLine(State::Busy, {}, {}, m_check);
    m_checkLine->setObjectName(u"importCheck"_s);
    checkRow->addWidget(m_checkLine);
    m_check->hide();
    connect(&m_library, &model::Library::importCheckProgress, this, &FavouritesPage::showImportCheck);

    body()->addWidget(m_bar);
    body()->addWidget(m_check);
    body()->addWidget(m_folderEmpty);
    body()->addWidget(m_cards);
    body()->addWidget(m_listHolder);
    body()->addWidget(m_empty, 1);
    // A large list or a slow disk: past 300 ms of reading, a ring with words where the stations
    // will appear, never a blank page.
    m_reading = busyLine(tr("Reading your favourites..."), true, widget());
    m_reading->hide();
    body()->addWidget(m_reading, 1);
    body()->addStretch(0);
    QTimer::singleShot(kReadingAfterMs, this, [this] { m_reading->setVisible(!m_library.favouritesKnown()); });

    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    connect(&m_library, &model::Library::favouritesChanged, this, &FavouritesPage::rebuild);
    connect(&m_library, &model::Library::foldersChanged, this, &FavouritesPage::rebuildFolders);
    rebuildFolders();
    rebuild();
}

FavouritesPage::~FavouritesPage()
{
    // The grips go after this part of the page: they must not reach it while they do.
    const QList<QWidget*> parts = findChildren<QWidget*>();
    for (QWidget* part : parts) {
        part->removeEventFilter(this);
    }
}

void FavouritesPage::rebuildFolders()
{
    const QList<model::Folder> folders = m_library.folders();
    QStringList names{tr("All %1").arg(m_library.favouriteCount({}))};
    m_folderIds = {QString()};
    for (const model::Folder& f : folders) {
        names << tr("%1 %2").arg(f.name, QString::number(f.count));
        m_folderIds << f.id;
    }
    if (!m_folderIds.contains(m_folder)) {
        m_folder.clear();
    }
    // The folders are made anew: the keyboard on one of them, or on "...", stays at the folders.
    const QWidget* focus = QApplication::focusWidget();
    const bool hadKeyboard =
        focus != nullptr && (focus == m_folderMore || (m_folders != nullptr && m_folders->isAncestorOf(focus)));
    const Qt::FocusReason reason = focus != nullptr && showsFocusRing(focus) ? Qt::ShortcutFocusReason
                                                                            : Qt::OtherFocusReason;
    delete m_folders;
    delete m_folderGroup;
    m_folderGroup = new QButtonGroup(this);
    if (m_folderStrip == nullptr) {
        m_folderStrip = new FolderStrip(m_bar);
        m_barRow->insertWidget(0, m_folderStrip);
    }
    m_folders = new SegmentBox(names, static_cast<int>(m_folderIds.indexOf(m_folder)), m_folderGroup, nullptr);
    m_folders->setAccessibleName(tr("Folders"));
    // A folder's own menu comes with a right click, the Menu key or Shift+F10 on its name.
    for (int i = 1; i < m_folderIds.size(); ++i) {
        if (QAbstractButton* segment = m_folders->segment(i)) {
            segment->setProperty("folderId", m_folderIds.at(i));
            segment->setContextMenuPolicy(Qt::PreventContextMenu);
            segment->installEventFilter(this);
        }
    }
    m_folderMore->setVisible(!m_folder.isEmpty());
    static_cast<FolderStrip*>(m_folderStrip)->hold(m_folders);
    connect(m_folders, &SegmentBox::currentChanged, this, [this](int index) {
        if (index >= 0 && index < m_folderIds.size()) {
            m_folder = m_folderIds.at(index);
            m_folderMore->setVisible(!m_folder.isEmpty());
            if (m_checkDone) {
                m_check->hide();
            }
            rebuild();
        }
    });
    setSubtitle(isEmpty() ? QString() : countText(m_library.favouriteCount({})));
    if (hadKeyboard) {
        if (QAbstractButton* chosen = m_folders->segment(static_cast<int>(m_folderIds.indexOf(m_folder)))) {
            chosen->setFocus(reason);
        }
    }
}

void FavouritesPage::showImportCheck(int done, int total, int failed)
{
    m_checkDone = done >= total;
    if (!m_checkDone) {
        m_checkLine->setState(State::Busy);
        m_checkLine->setText(tr("Checking that the imported stations play: %1 of %Ln...", nullptr, total)
                                 .arg(QLocale().toString(done)));
    } else if (failed > 0) {
        m_checkLine->setState(State::Warning);
        // Not "marked": a station is marked only after tries on different days.
        m_checkLine->setText(tr("%1 of the %Ln imported stations did not play just now. They may answer later.",
                                nullptr, total)
                                 .arg(QLocale().toString(failed)));
    } else {
        m_checkLine->setState(State::Success);
        m_checkLine->setText(tr("All %Ln imported stations play.", nullptr, total));
    }
    m_check->show();
}

void FavouritesPage::openFolder(const QString& folderId)
{
    const auto index = m_folderIds.indexOf(folderId);
    if (index < 0) {
        return;
    }
    m_folder = folderId;
    m_folders->setCurrent(static_cast<int>(index));
    m_folderMore->setVisible(!m_folder.isEmpty());
    rebuild();
}

void FavouritesPage::setView(View view)
{
    if (view == m_view) {
        return;
    }
    m_view = view;
    {
        const QSignalBlocker quiet(m_views);
        m_views->setCurrent(view == View::Cards ? 0 : 1);
    }
    rebuild();
}

int FavouritesPage::columns() const
{
    return cardColumns();
}

bool FavouritesPage::isEmpty() const
{
    return m_library.favouriteCount({}) == 0;
}

void FavouritesPage::rebuild()
{
    m_shown = m_library.favouritesIn(m_folder);
    // Until the favourites are read the page shows nothing, not that there are none.
    const bool known = m_library.favouritesKnown();
    const bool empty = known && isEmpty();
    setSubtitle(!known || empty ? QString() : countText(m_library.favouriteCount({})));
    m_more->setVisible(known && !empty);
    m_bar->setVisible(known && !empty);
    m_empty->setVisible(empty);
    m_cards->setVisible(known && !empty && m_view == View::Cards);
    m_listHolder->setVisible(known && !empty && m_view == View::List);
    m_folderEmpty->setVisible(known && !empty && m_shown.isEmpty());
    m_hint->setVisible(!m_shown.isEmpty());
    if (known) {
        m_reading->hide();
    }
    const int count = known && !empty ? static_cast<int>(m_shown.size()) : 0;
    m_cards->setColumns(columns());
    m_cards->setCount(m_view == View::Cards ? count : 0);
    m_list->setCount(m_view == View::List ? count : 0);
}

QWidget* FavouritesPage::makeCard(QWidget* parent)
{
    auto* card = new StationCard({}, parent);
    card->setPinShown(true);
    card->setGripShown(true);
    dragFrom(card->gripButton());
    connect(card, &StationCard::clicked, this, [this, card] { Q_EMIT playRequested(card->station()); });
    connect(card, &StationCard::menuRequested, this, [this, card](QWidget* anchor, const QPoint& at) {
        Q_EMIT stationMenuRequested(card->station(), anchor, at);
    });
    return card;
}

void FavouritesPage::fillCard(QWidget* widget, int index)
{
    auto* card = static_cast<StationCard*>(widget);
    const model::Station station = m_shown.value(index);
    card->setStation(station);
    card->setPlaying(!m_playing.isEmpty() && station.id == m_playing);
}

QWidget* FavouritesPage::makeRow(QWidget* parent)
{
    auto* row = new StationRow({}, parent);
    row->setGripShown(true);
    dragFrom(row->grip());
    row->setPinShown(true);
    row->setFavourite(true);
    connect(row, &StationRow::clicked, this, [this, row] { Q_EMIT playRequested(row->station()); });
    connect(row, &StationRow::menuRequested, this, [this, row](QWidget* anchor, const QPoint& at) {
        Q_EMIT stationMenuRequested(row->station(), anchor, at);
    });
    connect(row, &StationRow::favouriteToggled, this,
            [this, row](bool favourite) { Q_EMIT favouriteChangeRequested(row->station(), favourite); });
    return row;
}

void FavouritesPage::fillRow(QWidget* widget, int index)
{
    auto* row = static_cast<StationRow*>(widget);
    const model::Station station = m_shown.value(index);
    row->setStation(station);
    row->setFavourite(true);
    row->setPlaying(!m_playing.isEmpty() && station.id == m_playing);
}

int FavouritesPage::indexOf(const QString& stationId) const
{
    for (int i = 0; i < m_shown.size(); ++i) {
        if (m_shown.at(i).id == stationId) {
            return i;
        }
    }
    return -1;
}

QList<StationCard*> FavouritesPage::cards() const
{
    QList<StationCard*> out;
    for (QWidget* part : m_cards->cardsInSight()) {
        out << static_cast<StationCard*>(part);
    }
    return out;
}

StationCard* FavouritesPage::card(const QString& stationId) const
{
    for (StationCard* c : cards()) {
        if (c->station().id == stationId) {
            return c;
        }
    }
    return nullptr;
}

StationRow* FavouritesPage::row(int index) const
{
    return qobject_cast<StationRow*>(m_list->row(index));
}

void FavouritesPage::reveal(const QString& stationId)
{
    const int index = indexOf(stationId);
    if (m_view == View::List) {
        m_list->reveal(index);
    } else {
        m_cards->reveal(index);
    }
}

void FavouritesPage::setPlaying(const QString& stationId)
{
    if (stationId == m_playing) {
        return;
    }
    m_playing = stationId;
    for (StationCard* c : cards()) {
        c->setPlaying(!stationId.isEmpty() && c->station().id == stationId);
    }
    for (QWidget* widget : m_list->rowsInSight()) {
        auto* row = static_cast<StationRow*>(widget);
        row->setPlaying(!stationId.isEmpty() && row->station().id == stationId);
    }
}

void FavouritesPage::setNarrow(bool narrow)
{
    Page::setNarrow(narrow);
    m_cards->setColumns(columns());
}

void FavouritesPage::fitColumns()
{
    m_cards->setColumns(columns());
}

model::Station FavouritesPage::stationOf(const QObject* grip)
{
    for (const QObject* up = grip; up != nullptr; up = up->parent()) {
        if (const auto* card = qobject_cast<const StationCard*>(up)) {
            return card->station();
        }
        if (const auto* row = qobject_cast<const StationRow*>(up)) {
            return row->station();
        }
    }
    return {};
}

void FavouritesPage::dragFrom(QWidget* grip)
{
    if (grip == nullptr) {
        return;
    }
    grip->setProperty(kGrip, true);
    grip->installEventFilter(this);
    if (auto* button = qobject_cast<QAbstractButton*>(grip)) {
        // Pressed alone it does nothing; held and moved it carries the station.
        connect(button, &QAbstractButton::pressed, this,
                [this, button] { m_pressedAt = button->mapFromGlobal(QCursor::pos()); });
    }
}

bool FavouritesPage::eventFilter(QObject* watched, QEvent* event)
{
    if (const QString folderId = watched->property("folderId").toString(); !folderId.isEmpty()) {
        auto* segment = static_cast<QWidget*>(watched);
        if (event->type() == QEvent::MouseButtonPress &&
            static_cast<QMouseEvent*>(event)->button() == Qt::RightButton) {
            openFolderMenu(folderId, segment, static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
            return true;
        }
        if (isMenuKey(event)) {
            openFolderMenu(folderId, segment);
            return true;
        }
        return false;
    }
    if (watched->property(kGrip).toBool()) {
        if (event->type() == QEvent::MouseButtonPress) {
            m_pressedAt = static_cast<QMouseEvent*>(event)->position().toPoint();
        } else if (event->type() == QEvent::MouseMove) {
            const auto* move = static_cast<QMouseEvent*>(event);
            if ((move->buttons() & Qt::LeftButton) != 0 &&
                (move->position().toPoint() - m_pressedAt).manhattanLength() >= QApplication::startDragDistance()) {
                const model::Station station = stationOf(watched);
                if (auto* button = qobject_cast<QAbstractButton*>(watched)) {
                    button->setDown(false);
                }
                startDrag(station);
                return true;
            }
        }
    }
    return Page::eventFilter(watched, event);
}

void FavouritesPage::startDrag(const model::Station& station)
{
    auto* drag = new QDrag(this);
    auto* carried = new QMimeData;
    carried->setData(kStationMime, station.id.toUtf8());
    drag->setMimeData(carried);
    QWidget* source = card(station.id);
    if (source == nullptr) {
        source = m_list->row(indexOf(station.id));
    }
    if (source != nullptr) {
        drag->setPixmap(source->grab());
        drag->setHotSpot(source->mapFromGlobal(QCursor::pos()));
    }
    drag->exec(Qt::MoveAction);
}

int FavouritesPage::dropIndex(const QPoint& pos, QString* folder) const
{
    folder->clear();
    if (m_folderGroup != nullptr) {
        const QList<QAbstractButton*> segments = m_folderGroup->buttons();
        for (QAbstractButton* segment : segments) {
            const QRect box(segment->mapTo(widget(), QPoint()), segment->size());
            const int id = m_folderGroup->id(segment);
            if (box.contains(pos) && id > 0 && id < m_folderIds.size()) {
                *folder = m_folderIds.at(id);
                return -1;
            }
        }
    }
    if (m_view == View::Cards) {
        return m_cards->indexAt(m_cards->mapFrom(widget(), pos));
    }
    const QPoint inList = m_list->mapFrom(widget(), pos);
    for (int i = 0; i < m_shown.size(); ++i) {
        if (m_list->rowRect(i).contains(inList)) {
            return i;
        }
    }
    return -1;
}

void FavouritesPage::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasFormat(kStationMime)) {
        event->acceptProposedAction();
    }
}

void FavouritesPage::dragMoveEvent(QDragMoveEvent* event)
{
    QString folder;
    const QPoint pos = widget()->mapFrom(viewport(), event->position().toPoint());
    if (event->mimeData()->hasFormat(kStationMime) && (dropIndex(pos, &folder) >= 0 || !folder.isEmpty())) {
        event->acceptProposedAction();
    } else {
        event->ignore();
    }
}

void FavouritesPage::dropEvent(QDropEvent* event)
{
    const QString id = QString::fromUtf8(event->mimeData()->data(kStationMime));
    model::Station station;
    for (const model::Station& s : std::as_const(m_shown)) {
        if (s.id == id) {
            station = s;
        }
    }
    if (!station.isValid()) {
        return;
    }
    QString folder;
    const int index = dropIndex(widget()->mapFrom(viewport(), event->position().toPoint()), &folder);
    if (!folder.isEmpty()) {
        m_library.moveToFolder(station, folder);
    } else if (index >= 0) {
        m_library.moveFavourite(station, index, m_folder);
    }
    event->acceptProposedAction();
}

void FavouritesPage::takeKeyboardAtFolders()
{
    // The keyboard is nowhere, or on a toast's Undo, which goes with the toast.
    const QWidget* now = QApplication::focusWidget();
    while (now != nullptr && qobject_cast<const Toast*>(now) == nullptr) {
        now = now->parentWidget();
    }
    if ((QApplication::focusWidget() != nullptr && now == nullptr) || !isVisible() || m_folders == nullptr) {
        return;
    }
    if (QAbstractButton* chosen = m_folders->segment(static_cast<int>(m_folderIds.indexOf(m_folder)))) {
        chosen->setFocus(focusReasonNow());
    }
}

QMenu* FavouritesPage::openFolderMenu(const QString& folderId, QWidget* anchor, const QPoint& globalPos)
{
    auto* menu = new QMenu(this);
    menu->setObjectName(u"folderMenu"_s);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(addMenuItem(menu, u"pencil"_s, tr("Rename...")), &QAction::triggered, this,
            [this, folderId] { Q_EMIT renameFolderRequested(folderId); });
    connect(addDangerItem(menu, u"trash"_s, tr("Delete folder...")), &QAction::triggered, this,
            [this, folderId] { Q_EMIT deleteFolderRequested(folderId); });
    if (auto* button = qobject_cast<QAbstractButton*>(anchor); button == m_folderMore) {
        m_folderMore->setDown(true);
        connect(menu, &QMenu::aboutToHide, m_folderMore, [this] { m_folderMore->setDown(false); });
    }
    if (globalPos.isNull()) {
        popUnder(menu, anchor);
    } else {
        menu->popup(globalPos);
    }
    return menu;
}

QMenu* FavouritesPage::openMoreMenu()
{
    auto* menu = new QMenu(this);
    menu->setObjectName(u"favouritesMenu"_s);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setMinimumWidth(scaled(kMoreMenuWidth));
    connect(addMenuItem(menu, u"download"_s, tr("Import stations...")), &QAction::triggered, this,
            &FavouritesPage::importRequested);
    connect(addMenuItem(menu, u"upload"_s, tr("Export or back up...")), &QAction::triggered, this,
            &FavouritesPage::exportRequested);
    menu->addSeparator();
    connect(addMenuItem(menu, u"arrow-up-down"_s, tr("Sort by name")), &QAction::triggered, this,
            [this] { m_library.sortFavourites(model::FavouriteOrder::Name); });
    connect(addMenuItem(menu, u"flame"_s, tr("Sort by most played")), &QAction::triggered, this,
            [this] { m_library.sortFavourites(model::FavouriteOrder::MostPlayed); });
    m_more->setDown(true);
    connect(menu, &QMenu::aboutToHide, m_more, [this] { m_more->setDown(false); });
    popUnder(menu, m_more);
    return menu;
}

} // namespace radiobox::ui
