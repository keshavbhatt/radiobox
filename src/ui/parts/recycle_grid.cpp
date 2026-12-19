#include "ui/parts/recycle_grid.h"

#include "tk/ui/style.h"

#include <QApplication>
#include <QEvent>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>

#include <algorithm>
#include <utility>

namespace radiobox::ui {

namespace {

/// Rows of cards made above and below those in sight, so a short scroll shows cards already filled.
constexpr int kAroundRows = 2;
/// Cards kept out of sight for later; more are deleted.
constexpr int kSpare = 12;

} // namespace

RecycleGrid::RecycleGrid(Make make, Fill fill, int gap, QWidget* parent)
    : QWidget(parent)
    , m_make(std::move(make))
    , m_fill(std::move(fill))
    , m_gap(gap)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    connect(tk::ui::notifier(), &tk::ui::StyleNotifier::scaleChanged, this, [this] {
        m_measuredAt = -1;
        measure();
        place();
    });
}

RecycleGrid::~RecycleGrid() = default;

int RecycleGrid::gapPx() const
{
    return tk::ui::scaled(m_gap);
}

int RecycleGrid::columnWidth() const
{
    return std::max(1, (width() - ((m_columns - 1) * gapPx())) / m_columns);
}

void RecycleGrid::setCount(int count)
{
    m_count = std::max(0, count);
    handOverFocus(m_count, this);
    for (auto it = m_cards.begin(); it != m_cards.end();) {
        if (it.key() >= m_count) {
            it.value()->hide();
            m_spare.append(it.value());
            it = m_cards.erase(it);
        } else {
            m_fill(it.value(), it.key());
            ++it;
        }
    }
    measure();
    place();
}

void RecycleGrid::setColumns(int columns)
{
    columns = std::max(1, columns);
    if (columns == m_columns) {
        return;
    }
    m_columns = columns;
    m_measuredAt = -1;
    measure();
    place();
}

void RecycleGrid::refill()
{
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) {
        m_fill(it.value(), it.key());
    }
}

void RecycleGrid::measure()
{
    if (m_count > 0 && m_measuredAt != columnWidth()) {
        m_measuredAt = columnWidth();
        QWidget* sample = m_cards.isEmpty() ? nullptr : m_cards.first();
        const bool borrowed = sample == nullptr;
        if (borrowed) {
            sample = take(0);
        }
        sample->ensurePolished();
        const int own = sample->heightForWidth(m_measuredAt);
        m_high = std::max(1, own > 0 ? own : sample->sizeHint().height());
        if (borrowed) {
            sample->hide();
            m_spare.append(sample);
        }
    }
    const int high = m_count == 0 ? 0 : (rows() * m_high) + ((rows() - 1) * gapPx());
    if (high != minimumHeight() || high != maximumHeight()) {
        setFixedHeight(high);
        updateGeometry();
    }
}

QRect RecycleGrid::cardRect(int index) const
{
    const int column = columnWidth();
    const int spare = width() - (m_columns * column) - ((m_columns - 1) * gapPx());
    const int col = index % m_columns;
    const int row = index / m_columns;
    // The pixels the division leaves over go to the first columns, one each.
    const int x = (col * (column + gapPx())) + std::min(col, std::max(0, spare));
    return {x, row * (m_high + gapPx()), column + (col < spare ? 1 : 0), m_high};
}

int RecycleGrid::indexAt(const QPoint& pos) const
{
    if (m_count == 0 || pos.y() < 0 || pos.x() < 0 || pos.x() >= width()) {
        return -1;
    }
    const int row = pos.y() / (m_high + gapPx());
    const int col = std::min(m_columns - 1, pos.x() / std::max(1, columnWidth() + gapPx()));
    const int index = (row * m_columns) + col;
    return index < m_count && cardRect(index).contains(pos) ? index : -1;
}

QSize RecycleGrid::sizeHint() const
{
    return {0, m_count == 0 ? 0 : (rows() * m_high) + ((rows() - 1) * gapPx())};
}

void RecycleGrid::reveal(int index)
{
    if (m_area == nullptr || index < 0 || index >= m_count) {
        return;
    }
    const QRect wanted = cardRect(index).translated(mapTo(m_area->widget(), QPoint()));
    QScrollBar* bar = m_area->verticalScrollBar();
    const int room = m_area->viewport()->height();
    if (wanted.top() < bar->value()) {
        bar->setValue(wanted.top());
    } else if (wanted.bottom() >= bar->value() + room) {
        bar->setValue(wanted.bottom() + 1 - room);
    }
}

void RecycleGrid::attach()
{
    QScrollArea* area = nullptr;
    for (QWidget* up = parentWidget(); up != nullptr && area == nullptr; up = up->parentWidget()) {
        area = qobject_cast<QScrollArea*>(up);
    }
    if (area == m_area) {
        return;
    }
    if (m_area != nullptr) {
        m_area->viewport()->removeEventFilter(this);
        disconnect(m_area->verticalScrollBar(), nullptr, this, nullptr);
    }
    m_area = area;
    if (m_area != nullptr) {
        m_area->viewport()->installEventFilter(this);
        connect(m_area->verticalScrollBar(), &QScrollBar::valueChanged, this, &RecycleGrid::place);
    }
}

QWidget* RecycleGrid::take(int index)
{
    QWidget* card = nullptr;
    if (!m_spare.isEmpty()) {
        card = m_spare.takeLast();
    } else {
        card = m_make(this);
        ++m_made;
    }
    m_fill(card, index);
    return card;
}

bool RecycleGrid::holdsFocus(const QWidget* card) const
{
    // The card the keyboard is in stays, or the next key would go nowhere.
    return card->hasFocus() || card->isAncestorOf(focusWidget());
}

void RecycleGrid::handOverFocus(int from, QWidget* fallback)
{
    // Hidden with the keyboard in it, a card would pass it on to the next control in the window
    // as Tab does, and light that control's focus ring (unfavouriting the last card lit the
    // rail's Settings).
    // The keyboard as it is now: a grid's own focusWidget() remembers its last one even while
    // its place is not shown, and taking that would pull the keyboard into a hidden place.
    const QWidget* now = QApplication::focusWidget();
    if (now == nullptr || !isAncestorOf(now)) {
        return;
    }
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) {
        if (it.key() >= from && (it.value() == now || it.value()->isAncestorOf(now))) {
            QWidget* before = from > 0 ? m_cards.value(std::min(from, it.key()) - 1) : nullptr;
            QWidget* to = before != nullptr ? before : fallback;
            if (to != nullptr) {
                to->setFocus(tk::ui::focusReasonNow());
            }
            return;
        }
    }
}

void RecycleGrid::place()
{
    if (m_placing || !isVisible()) {
        return;
    }
    const QScopedValueRollback placing(m_placing, true);
    measure();
    bool changed = false;
    if (m_count > 0) {
        int top = 0;
        int bottom = height();
        if (m_area != nullptr) {
            top = mapFrom(m_area->viewport(), QPoint()).y();
            bottom = top + m_area->viewport()->height();
        }
        const int step = m_high + gapPx();
        const int firstRow = std::max(0, (top / step) - kAroundRows);
        const int lastRow = std::max(0, (bottom / step) + kAroundRows);
        const int first = std::min(m_count - 1, firstRow * m_columns);
        const int last = std::min(m_count - 1, ((lastRow + 1) * m_columns) - 1);
        // Cards leaving sight are kept unhidden while the cards coming in take them, so a scroll
        // hides and shows nothing.
        for (auto it = m_cards.begin(); it != m_cards.end();) {
            if ((it.key() >= first && it.key() <= last) || holdsFocus(it.value())) {
                it.value()->setGeometry(cardRect(it.key()));
                ++it;
                continue;
            }
            m_spare.append(it.value());
            it = m_cards.erase(it);
            changed = true;
        }
        for (int i = first; i <= last; ++i) {
            if (m_cards.contains(i)) {
                continue;
            }
            QWidget* card = take(i);
            card->setGeometry(cardRect(i));
            if (card->isHidden()) {
                card->show();
            }
            m_cards.insert(i, card);
            changed = true;
        }
    }
    for (QWidget* card : std::as_const(m_spare)) {
        if (!card->isHidden()) {
            card->hide();
        }
    }
    while (m_spare.size() > kSpare) {
        QWidget* extra = m_spare.takeFirst();
        extra->deleteLater();
        --m_made;
    }
    if (changed) {
        chainFocus();
    }
}

// Cards are filled in the order they come into sight; Tab still goes from first to last.
void RecycleGrid::chainFocus()
{
    QWidget* before = nullptr;
    for (QWidget* card : std::as_const(m_cards)) {
        QList<QWidget*> stops{card};
        stops += card->findChildren<QWidget*>();
        for (QWidget* stop : std::as_const(stops)) {
            if ((stop->focusPolicy() & Qt::TabFocus) != 0 && stop->focusProxy() == nullptr &&
                stop->isVisibleTo(card)) {
                if (before != nullptr) {
                    setTabOrder(before, stop);
                }
                before = stop;
            }
        }
    }
}

void RecycleGrid::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    attach();
    place();
}

void RecycleGrid::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    place();
}

void RecycleGrid::moveEvent(QMoveEvent* event)
{
    QWidget::moveEvent(event);
    place();
}

void RecycleGrid::hideEvent(QHideEvent* event)
{
    handOverFocus(0, parentWidget());
    QWidget::hideEvent(event);
}

void RecycleGrid::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        m_measuredAt = -1;
        QMetaObject::invokeMethod(this, &RecycleGrid::place, Qt::QueuedConnection);
    }
}

bool RecycleGrid::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize) {
        QMetaObject::invokeMethod(this, &RecycleGrid::place, Qt::QueuedConnection);
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace radiobox::ui
