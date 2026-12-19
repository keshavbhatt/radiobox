#include "ui/parts/choice_box.h"

#include "tk/ui/fields.h"
#include "tk/ui/icons.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/parts/text_lines.h"

#include <QAction>
#include <QActionGroup>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

// In px at the base text size, as the mocks draw a filter: room for the arrow and the sides
// beside the words, and the narrowest box.
constexpr int kBesideWords = 72;
constexpr int kLeastWidth = 104;
// The widest a list's menu gets, in px at the base text size: a filter's menu in the mocks. A
// longer name is cut short with an ellipsis, its whole in the tooltip.
constexpr int kMostWidth = 240;
// The rows in sight at most; the rest scroll.
constexpr int kRowsShown = 12;
// The choices measured for the menu's width: past them the menu is at its widest anyway.
constexpr int kMeasured = 400;
// A choice's words folded for the field that narrows the list.
constexpr int kFoldedRole = Qt::UserRole + 1;

QString folded(const QString& text)
{
    QString out = text.normalized(QString::NormalizationForm_KD).toCaseFolded();
    out.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    return out;
}

int rowHeight()
{
    return size::control() + gap::tight();
}

// The rows of the list: the current choice ticked and in strong text, the one under the pointer
// or the keys on a soft fill, a name too long for the menu cut short.
class ChoiceRows : public QStyledItemDelegate
{
public:
    ChoiceRows(const ChoiceBox* box, QObject* parent)
        : QStyledItemDelegate(parent)
        , m_box(box)
    {}

    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& /*option*/,
                                 const QModelIndex& /*index*/) const override
    {
        return {0, rowHeight()};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const Tokens& t = tokens();
        const int half = gap::tight() / 2;
        const QRect row = option.rect.adjusted(0, half, 0, -(gap::tight() - half));
        const bool current = index.data(Qt::UserRole).toString() == m_box->currentKey();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (option.state.testFlag(QStyle::State_Selected) || option.state.testFlag(QStyle::State_MouseOver)) {
            QPainterPath fill;
            fill.addRoundedRect(QRectF(row), radius::control, radius::control);
            painter->fillPath(fill, t.hover);
        }
        int left = row.left() + pad::row();
        if (current) {
            painter->drawPixmap(
                left, row.center().y() + 1 - (size::icon() / 2),
                icons::pixmap(u"check"_s, t.accent, size::icon(), painter->device()->devicePixelRatioF()));
        }
        left += size::icon() + gap::items();
        painter->setFont(font(current ? Role::BodyStrong : Role::Body));
        painter->setPen(t.text);
        const QRect words(left, row.top(), row.right() + 1 - pad::row() - left, row.height());
        painter->drawText(words, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                          isolated(painter->fontMetrics().elidedText(index.data(Qt::DisplayRole).toString(),
                                                                     Qt::ElideRight, words.width())));
        painter->restore();
    }

private:
    const ChoiceBox* m_box;
};

// The choices the typed words are found in, at the start of a word or anywhere; "any" only while
// nothing is typed.
class Narrowed : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setWords(const QString& words)
    {
        beginFilterChange();
        m_words = folded(words.trimmed());
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
    }

protected:
    [[nodiscard]] bool filterAcceptsRow(int row, const QModelIndex& parent) const override
    {
        if (m_words.isEmpty()) {
            return true;
        }
        return row > 0 && sourceModel()->index(row, 0, parent).data(kFoldedRole).toString().contains(m_words);
    }

private:
    QString m_words;
};

// What the menu holds, as big as it is told: a menu asks the size of what it holds once.
class Holder : public QWidget
{
public:
    using QWidget::QWidget;

    void setSize(const QSize& size)
    {
        m_size = size;
        setFixedSize(size);
    }
    [[nodiscard]] QSize sizeHint() const override { return m_size; }
    [[nodiscard]] QSize minimumSizeHint() const override { return m_size; }

private:
    QSize m_size;
};

// The keys that move in a list, sent to it from the field over it: one types and walks the list
// without leaving the field.
class KeysToList : public QObject
{
public:
    KeysToList(QListView* list, QObject* parent)
        : QObject(parent)
        , m_list(list)
    {}

protected:
    bool eventFilter(QObject* /*watched*/, QEvent* event) override
    {
        if (event->type() != QEvent::KeyPress) {
            return false;
        }
        switch (static_cast<QKeyEvent*>(event)->key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
            QCoreApplication::sendEvent(m_list, event);
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (m_list->currentIndex().isValid()) {
                Q_EMIT m_list->activated(m_list->currentIndex());
            }
            return true;
        default:
            return false;
        }
    }

private:
    QListView* m_list;
};

} // namespace

ChoiceBox::ChoiceBox(QWidget* parent, bool asMenu)
    : QComboBox(parent)
    , m_asMenu(asMenu)
{
    setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setMaxVisibleItems(kRowsShown);
    styleComboPopup(this);
    connect(this, &QComboBox::activated, this, [this] { Q_EMIT chosen(); });
    connect(this, &QComboBox::currentIndexChanged, this, [this] {
        setToolTip(tk::ui::plainTip(currentText()));
        updateGeometry();
    });
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] { updateGeometry(); });
}

ChoiceBox::~ChoiceBox()
{
    delete m_menu.data();
}

void ChoiceBox::setChoices(const QStringList& names, const QStringList& keys)
{
    const QString key = currentKey();
    const QSignalBlocker block(this);
    // All in one insertion, not one by one: hundreds of countries and styles.
    auto* choices = new QStandardItemModel(this);
    QList<QStandardItem*> items;
    items.reserve(names.size());
    for (qsizetype i = 0; i < names.size(); ++i) {
        auto* item = new QStandardItem(names.at(i));
        item->setData(keys.value(i), Qt::UserRole);
        item->setData(folded(names.at(i)), kFoldedRole);
        item->setToolTip(tk::ui::plainTip(names.at(i)));
        item->setEditable(false);
        items << item;
    }
    choices->invisibleRootItem()->appendRows(items);
    // QComboBox deletes the list it had when that list is its own child: nothing to free here,
    // and the old list must not be touched after this line.
    setModel(choices);
    setCurrentKey(key);
    updateGeometry();
}

QString ChoiceBox::currentKey() const
{
    return currentData().toString();
}

void ChoiceBox::setCurrentKey(const QString& key)
{
    const QSignalBlocker block(this);
    int at = findData(key);
    if (at < 0 && !key.isEmpty()) {
        // Asked for by the name it shows ("lo-fi" for Lo-fi, whose key is "lo fi").
        at = findText(key, Qt::MatchFixedString);
    }
    setCurrentIndex(std::max(0, at));
    setToolTip(tk::ui::plainTip(currentText()));
    updateGeometry();
}

void ChoiceBox::setFindText(const QString& text)
{
    m_findText = text;
}

QSize ChoiceBox::sizeHint() const
{
    const int words = fontMetrics().horizontalAdvance(currentText());
    // A long name makes the box no wider than its menu; the name is cut short, whole in the tooltip.
    return {std::clamp(words + scaled(kBesideWords), scaled(kLeastWidth), scaled(kMostWidth)),
            size::control()};
}

QSize ChoiceBox::minimumSizeHint() const
{
    return sizeHint();
}

void ChoiceBox::showPopup()
{
    if (m_menu != nullptr) {
        return;
    }
    if (m_asMenu) {
        showAsMenu();
    } else {
        showList();
    }
}

void ChoiceBox::hidePopup()
{
    if (m_menu != nullptr) {
        m_menu->close();
    }
}

void ChoiceBox::choose(int index)
{
    if (index >= 0 && index != currentIndex()) {
        setCurrentIndex(index);
        Q_EMIT activated(index);
    }
    hidePopup();
}

void ChoiceBox::showAsMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setMinimumWidth(width());
    auto* group = new QActionGroup(menu);
    for (int i = 0; i < count(); ++i) {
        QAction* item = menu->addAction(itemText(i));
        item->setCheckable(true);
        item->setChecked(i == currentIndex());
        item->setActionGroup(group);
        connect(item, &QAction::triggered, this, [this, i] { choose(i); });
    }
    m_menu = menu;
    connect(menu, &QMenu::aboutToHide, this, [this] { m_menu = nullptr; });
    popUnder(menu, this);
}

void ChoiceBox::showList()
{
    // The window's, not the box's: the design system draws a box's own drop-down list, framed,
    // and this list is the menu's.
    auto* menu = new QMenu(window());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setAccessibleName(accessibleName());
    auto* holder = new Holder(menu);
    auto* column = new QVBoxLayout(holder);
    // Inset as a menu's own items are, so the field and the rows keep off its edge.
    column->setContentsMargins(gap::tight(), gap::tight(), gap::tight(), gap::tight());
    column->setSpacing(gap::small());

    auto* narrowed = new Narrowed(holder);
    narrowed->setSourceModel(model());
    auto* list = new QListView(holder);
    list->setModel(narrowed);
    list->setItemDelegate(new ChoiceRows(this, list));
    list->setUniformItemSizes(true);
    list->setMouseTracking(true);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setFrameShape(QFrame::NoFrame);
    list->setAutoFillBackground(false);
    list->viewport()->setAutoFillBackground(false);
    list->setAccessibleName(accessibleName());

    // A list longer than the menu shows gets a field on top that narrows it.
    QLineEdit* find = nullptr;
    QLabel* nothing = nullptr;
    if (count() > kRowsShown) {
        find = searchField(m_findText, {}, holder);
        column->addWidget(find);
        find->installEventFilter(new KeysToList(list, find));
        nothing = label(tr("Nothing by that name"), Role::Body, Tone::Muted, holder);
        nothing->setContentsMargins(pad::row(), 0, pad::row(), 0);
        nothing->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        nothing->hide();
    }
    column->addWidget(list);
    if (nothing != nullptr) {
        column->addWidget(nothing);
    }

    // As wide as the longest name needs, between the box's own width and a menu's.
    const QFontMetrics strong(tk::ui::font(Role::BodyStrong));
    int widest = 0;
    for (int i = 0; i < std::min(count(), kMeasured); ++i) {
        widest = std::max(widest, strong.horizontalAdvance(itemText(i)));
    }
    const int scrollBar = count() > kRowsShown ? list->verticalScrollBar()->sizeHint().width() : 0;
    const int wanted =
        widest + (2 * pad::row()) + size::icon() + gap::items() + scrollBar + (2 * gap::tight());

    const QWidget* window = this->window();
    const QRect inWindow(window->mapToGlobal(QPoint(0, 0)), window->size());
    const QRect from(mapToGlobal(QPoint(0, 0)), size());
    const int edge = gap::small();
    const int apart = gap::tight();
    const int room = inWindow.width() - (2 * edge);

    // Polished first: the style gives the menu its shadow's margins then.
    menu->ensurePolished();
    auto* item = new QWidgetAction(menu);
    item->setDefaultWidget(holder);
    // The menu's own sides and ends around what it holds, read from the menu itself.
    const QMargins inset = column->contentsMargins();
    const int fieldTall = find != nullptr ? find->sizeHint().height() + column->spacing() : 0;
    const auto measure = [&](int wide, int tall) {
        list->setFixedHeight(tall);
        holder->setSize({wide, inset.top() + fieldTall + tall + inset.bottom()});
        menu->removeAction(item);
        menu->addAction(item);
        const QMargins shadow = menu->contentsMargins();
        return menu->sizeHint().shrunkBy(shadow);
    };
    const int rows = std::max(1, std::min(count(), kRowsShown));
    QSize box = measure(scaled(kMostWidth), rows * rowHeight());
    const int sides = box.width() - scaled(kMostWidth);
    const int ends = box.height() - (rows * rowHeight());
    // A list with a field to narrow it is always at its widest, as drawn: the field keeps room
    // for its words, and the width does not jump from one filter to the next.
    const int least = find != nullptr ? std::max(width(), scaled(kMostWidth)) : width();
    const int boxWidth = std::min(std::clamp(wanted + sides, least, std::max(width(), scaled(kMostWidth))), room);

    // Under the box, or above it when there is more room there; never past the window's ends.
    const int below = inWindow.bottom() - edge - (from.bottom() + apart);
    const int above = (from.top() - apart) - (inWindow.top() + edge);
    const bool up = rows * rowHeight() + ends > below && above > below;
    const int fits = std::max(rowHeight(), (up ? above : below) - ends);
    const int listHeight = std::min(rows * rowHeight(), fits - (fits % rowHeight()));
    box = measure(boxWidth - sides, std::max(rowHeight(), listHeight));
    if (nothing != nullptr) {
        // In the list's place and as tall, so the menu keeps its size while one types.
        nothing->setFixedHeight(list->maximumHeight());
    }

    int left = layoutDirection() == Qt::RightToLeft ? from.right() + 1 - box.width() : from.left();
    left = std::clamp(left, inWindow.left() + edge,
                      std::max(inWindow.left() + edge, inWindow.right() + 1 - edge - box.width()));
    const int top = up ? from.top() - apart - box.height() : from.bottom() + 1 + apart;

    const QModelIndex chosenNow = narrowed->mapFromSource(model()->index(currentIndex(), modelColumn()));
    list->setCurrentIndex(chosenNow);
    connect(list, &QAbstractItemView::clicked, this,
            [this, narrowed](const QModelIndex& index) { choose(narrowed->mapToSource(index).row()); });
    connect(list, &QAbstractItemView::activated, this,
            [this, narrowed](const QModelIndex& index) { choose(narrowed->mapToSource(index).row()); });
    if (find != nullptr) {
        connect(find, &QLineEdit::textChanged, list, [list, narrowed, nothing](const QString& words) {
            narrowed->setWords(words);
            list->setCurrentIndex(narrowed->index(0, 0));
            list->scrollToTop();
            list->setVisible(narrowed->rowCount() > 0);
            nothing->setVisible(narrowed->rowCount() == 0);
        });
    }

    m_menu = menu;
    connect(menu, &QMenu::aboutToHide, this, [this] { m_menu = nullptr; });
    m_list = list;
    m_find = find;
    menu->popup(QPoint(left, top));
    list->scrollTo(chosenNow, QAbstractItemView::PositionAtCenter);
    if (find != nullptr) {
        find->setFocus(Qt::PopupFocusReason);
    } else {
        list->setFocus(Qt::PopupFocusReason);
    }
}

} // namespace radiobird::ui
