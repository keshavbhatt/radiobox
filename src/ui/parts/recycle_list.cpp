#include "ui/parts/recycle_list.h"

#include "tk/ui/style.h"

#include <QApplication>
#include <QEvent>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>

#include <algorithm>
#include <utility>

using namespace tk::ui;

namespace radiobox::ui {

namespace {

/// Rows made above and below those in sight, so a short scroll shows rows already filled.
constexpr int kAround = 4;
/// Rows of one kind kept out of sight for later; more are deleted.
constexpr int kSpare = 8;

} // namespace

RecycleList::RecycleList(Make make, Fill fill, QWidget* parent)
    : QWidget(parent)
    , m_make(std::move(make))
    , m_fill(std::move(fill))
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

RecycleList::~RecycleList() = default;

void RecycleList::setKinds(KindOf kindOf)
{
    m_kindOf = std::move(kindOf);
}

void RecycleList::setCount(int count)
{
    m_count = std::max(0, count);
    for (auto it = m_rows.begin(); it != m_rows.end();) {
        if (it.key() >= m_count || m_kinds.value(it.value()) != kindOf(it.key())) {
            handOverFocus(it.key(), this);
            release(it.value());
            it = m_rows.erase(it);
        } else {
            ++it;
        }
    }
    measure();
    for (auto it = m_rows.cbegin(); it != m_rows.cend(); ++it) {
        m_fill(it.value(), it.key());
        it.value()->setGeometry(rowRect(it.key()));
    }
    updateGeometry();
    place();
}

void RecycleList::refill()
{
    for (auto it = m_rows.begin(); it != m_rows.end();) {
        if (m_kinds.value(it.value()) != kindOf(it.key())) {
            release(it.value());
            it = m_rows.erase(it);
            continue;
        }
        m_fill(it.value(), it.key());
        ++it;
    }
    place();
}

void RecycleList::refill(int index)
{
    if (QWidget* r = m_rows.value(index)) {
        m_fill(r, index);
    }
}

void RecycleList::measure()
{
    m_tops.clear();
    if (m_count == 0) {
        return;
    }
    QList<int> kinds;
    QHash<int, int> firstOf;
    if (m_kindOf) {
        for (int i = 0; i < m_count; ++i) {
            const int kind = m_kindOf(i);
            if (!firstOf.contains(kind)) {
                firstOf.insert(kind, i);
                kinds << kind;
            }
        }
    } else {
        kinds << 0;
        firstOf.insert(0, 0);
    }
    for (const int kind : std::as_const(kinds)) {
        if (m_heights.contains(kind)) {
            continue;
        }
        QWidget* r = take(kind, firstOf.value(kind));
        r->ensurePolished();
        m_heights.insert(kind, std::max(1, r->sizeHint().height()));
        release(r);
    }
    if (m_kindOf) {
        m_tops.reserve(static_cast<std::size_t>(m_count) + 1);
        int y = 0;
        for (int i = 0; i < m_count; ++i) {
            m_tops.push_back(y);
            y += heightOf(m_kindOf(i)) + gap::tight();
        }
        m_tops.push_back(y);
    }
}

QRect RecycleList::rowRect(int index) const
{
    if (!m_tops.empty() && index >= 0 && std::cmp_less(index, m_tops.size())) {
        return {0, m_tops[static_cast<std::size_t>(index)], width(), heightOf(kindOf(index))};
    }
    return {0, index * (heightOf(0) + gap::tight()), width(), heightOf(0)};
}

int RecycleList::indexAt(int y) const
{
    if (!m_tops.empty()) {
        const auto at = std::upper_bound(m_tops.cbegin(), m_tops.cend() - 1, y);
        return static_cast<int>(std::distance(m_tops.cbegin(), at)) - 1;
    }
    return y / (heightOf(0) + gap::tight());
}

QSize RecycleList::sizeHint() const
{
    if (m_count == 0) {
        return {0, 0};
    }
    if (!m_tops.empty()) {
        return {0, m_tops.back() - gap::tight()};
    }
    return {0, (m_count * (heightOf(0) + gap::tight())) - gap::tight()};
}

void RecycleList::reveal(int index)
{
    if (m_area == nullptr || index < 0 || index >= m_count) {
        return;
    }
    const QRect wanted = rowRect(index).translated(mapTo(m_area->widget(), QPoint()));
    QScrollBar* bar = m_area->verticalScrollBar();
    const int room = m_area->viewport()->height();
    if (wanted.top() < bar->value()) {
        bar->setValue(wanted.top());
    } else if (wanted.bottom() >= bar->value() + room) {
        bar->setValue(wanted.bottom() + 1 - room);
    }
}

void RecycleList::attach()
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
    if (m_content != nullptr) {
        m_content->removeEventFilter(this);
    }
    m_area = area;
    m_content = area != nullptr ? area->widget() : nullptr;
    if (m_content != nullptr) {
        // A new count makes the page shorter or taller a moment later, and it may settle at
        // another place in the view than the one the rows were placed for (owner, 2026-12-20:
        // a country's 721 stations after all 64,969 showed one row until the sort was changed).
        m_content->installEventFilter(this);
    }
    if (m_area != nullptr) {
        m_area->viewport()->installEventFilter(this);
        connect(m_area->verticalScrollBar(), &QScrollBar::valueChanged, this, &RecycleList::place);
    }
}

QWidget* RecycleList::take(int kind, int index)
{
    QList<QWidget*>& spare = m_spare[kind];
    QWidget* r = nullptr;
    if (!spare.isEmpty()) {
        r = spare.takeLast();
    } else {
        r = m_make(kind, this);
        m_kinds.insert(r, kind);
        ++m_made;
    }
    m_fill(r, index);
    return r;
}

void RecycleList::release(QWidget* row)
{
    row->hide();
    m_spare[m_kinds.value(row)].append(row);
}

bool RecycleList::holdsFocus(const QWidget* row) const
{
    // The row the keyboard is in stays, or the next key would go nowhere.
    return row->hasFocus() || row->isAncestorOf(focusWidget());
}

void RecycleList::handOverFocus(int index, QWidget* fallback)
{
    // Hidden with the keyboard in it, a row would pass it on to the next control in the window as
    // Tab does, and light that control's focus ring.
    // The keyboard as it is now: a list's own focusWidget() remembers its last one even while its
    // place is not shown, and taking that would pull the keyboard into a hidden place.
    const QWidget* now = QApplication::focusWidget();
    QWidget* row = m_rows.value(index);
    if (row == nullptr || now == nullptr || (row != now && !row->isAncestorOf(now))) {
        return;
    }
    QWidget* before = m_rows.value(std::min(index, m_count) - 1);
    QWidget* to = before != nullptr && before != row ? before : fallback;
    if (to != nullptr) {
        to->setFocus(tk::ui::focusReasonNow());
    }
}

void RecycleList::place()
{
    if (m_placing || !isVisible()) {
        return;
    }
    const QScopedValueRollback placing(m_placing, true);
    bool changed = false;
    if (m_count > 0) {
        int top = 0;
        int bottom = height();
        if (m_area != nullptr) {
            top = mapFrom(m_area->viewport(), QPoint()).y();
            bottom = top + m_area->viewport()->height();
        }
        const int first = std::clamp(indexAt(top) - kAround, 0, m_count - 1);
        const int last = std::clamp(indexAt(bottom) + kAround, 0, m_count - 1);
        // Rows leaving sight are kept unhidden while the rows coming in take them, so a scroll
        // hides and shows nothing.
        for (auto it = m_rows.begin(); it != m_rows.end();) {
            if ((it.key() >= first && it.key() <= last) || holdsFocus(it.value())) {
                ++it;
                continue;
            }
            m_spare[m_kinds.value(it.value())].append(it.value());
            it = m_rows.erase(it);
            changed = true;
        }
        for (int i = first; i <= last; ++i) {
            if (m_rows.contains(i)) {
                continue;
            }
            QWidget* r = take(kindOf(i), i);
            r->setGeometry(rowRect(i));
            if (r->isHidden()) {
                r->show();
            }
            m_rows.insert(i, r);
            changed = true;
        }
    }
    for (QList<QWidget*>& spare : m_spare) {
        for (QWidget* r : std::as_const(spare)) {
            if (!r->isHidden()) {
                r->hide();
            }
        }
        while (spare.size() > kSpare) {
            QWidget* extra = spare.takeFirst();
            m_kinds.remove(extra);
            extra->deleteLater();
            --m_made;
        }
    }
    if (changed) {
        chainFocus();
    }
}

// Rows are filled in the order they come into sight; Tab still goes from top to bottom.
void RecycleList::chainFocus()
{
    QWidget* before = nullptr;
    for (QWidget* r : std::as_const(m_rows)) {
        QList<QWidget*> stops{r};
        stops += r->findChildren<QWidget*>();
        for (QWidget* stop : std::as_const(stops)) {
            if ((stop->focusPolicy() & Qt::TabFocus) != 0 && stop->focusProxy() == nullptr && stop->isVisibleTo(r)) {
                if (before != nullptr) {
                    setTabOrder(before, stop);
                }
                before = stop;
            }
        }
    }
}

void RecycleList::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    attach();
    place();
}

void RecycleList::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    for (auto it = m_rows.cbegin(); it != m_rows.cend(); ++it) {
        it.value()->setGeometry(rowRect(it.key()));
    }
    place();
}

void RecycleList::moveEvent(QMoveEvent* event)
{
    QWidget::moveEvent(event);
    place();
}

void RecycleList::hideEvent(QHideEvent* event)
{
    // Every row goes with the list, so the keyboard goes to what holds it.
    if (parentWidget() != nullptr && isAncestorOf(QApplication::focusWidget())) {
        parentWidget()->setFocus(tk::ui::focusReasonNow());
    }
    QWidget::hideEvent(event);
}

void RecycleList::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange && m_count > 0) {
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_heights.clear();
                setCount(m_count);
            },
            Qt::QueuedConnection);
    }
}

bool RecycleList::eventFilter(QObject* watched, QEvent* event)
{
    if ((event->type() == QEvent::Resize || (event->type() == QEvent::Move && watched == m_content)) &&
        !m_placeQueued) {
        m_placeQueued = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_placeQueued = false;
                place();
            },
            Qt::QueuedConnection);
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace radiobox::ui
