#include "ui/shell/reading_order.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QWidget>

#include <algorithm>

namespace radiobird::ui {

namespace {

bool isStop(const QWidget* w, const QWidget* window)
{
    if ((w->focusPolicy() & Qt::TabFocus) == 0 || w->focusProxy() != nullptr || !w->isEnabled() ||
        !w->isVisibleTo(window)) {
        return false;
    }
    // Of a group where one is chosen, only the chosen one: the arrows move between them.
    if (const auto* button = qobject_cast<const QAbstractButton*>(w); button != nullptr && button->isCheckable()) {
        const QButtonGroup* group = button->group();
        const bool exclusive = (group != nullptr && group->exclusive()) || button->autoExclusive();
        if (exclusive && !button->isChecked() && group != nullptr && group->checkedButton() != nullptr) {
            return false;
        }
    }
    return true;
}

QRect boxOf(const QWidget* w, const QWidget* window)
{
    return {w->mapTo(window, QPoint(0, 0)), w->size()};
}

// Line by line from the top; parts on one line when each one's middle is within the other's
// height, from the leading edge.
void sortByLines(QList<QWidget*>& parts, const QWidget* window)
{
    std::stable_sort(parts.begin(), parts.end(), [window](const QWidget* a, const QWidget* b) {
        return boxOf(a, window).top() < boxOf(b, window).top();
    });
    const bool rtl = window->layoutDirection() == Qt::RightToLeft;
    QList<QWidget*> out;
    QList<QWidget*> line;
    QRect first;
    const auto flush = [&] {
        std::stable_sort(line.begin(), line.end(), [window, rtl](const QWidget* a, const QWidget* b) {
            return rtl ? boxOf(a, window).right() > boxOf(b, window).right()
                       : boxOf(a, window).left() < boxOf(b, window).left();
        });
        out += line;
        line.clear();
    };
    for (QWidget* w : std::as_const(parts)) {
        const QRect box = boxOf(w, window);
        const bool together = !line.isEmpty() && box.top() <= first.center().y() && first.center().y() <= box.bottom() &&
                              first.top() <= box.center().y() && box.center().y() <= first.bottom();
        if (!together) {
            flush();
            first = box;
        }
        line.append(w);
    }
    flush();
    parts = out;
}

void emitInOrder(QWidget* stop, const QMultiHash<QWidget*, QWidget*>& inside, const QWidget* window,
                 QList<QWidget*>& out)
{
    out.append(stop);
    QList<QWidget*> children = inside.values(stop);
    sortByLines(children, window);
    for (QWidget* child : std::as_const(children)) {
        emitInOrder(child, inside, window, out);
    }
}

} // namespace

QList<QWidget*> readingOrder(const QList<QWidget*>& regions)
{
    QList<QWidget*> out;
    for (QWidget* region : regions) {
        if (region == nullptr || !region->isVisible()) {
            continue;
        }
        const QWidget* window = region->window();
        QList<QWidget*> stops;
        const auto all = region->findChildren<QWidget*>();
        for (QWidget* w : all) {
            if (isStop(w, window)) {
                stops.append(w);
            }
        }
        // Each stop under the nearest stop that holds it.
        QMultiHash<QWidget*, QWidget*> inside;
        QList<QWidget*> top;
        for (QWidget* w : std::as_const(stops)) {
            QWidget* holder = nullptr;
            for (QWidget* up = w->parentWidget(); up != nullptr && up != region; up = up->parentWidget()) {
                if (stops.contains(up)) {
                    holder = up;
                    break;
                }
            }
            if (holder != nullptr) {
                inside.insert(holder, w);
            } else {
                top.append(w);
            }
        }
        sortByLines(top, window);
        for (QWidget* w : std::as_const(top)) {
            emitInOrder(w, inside, window, out);
        }
    }
    return out;
}

QWidget* nextInReadingOrder(const QList<QWidget*>& regions, const QWidget* from, bool next)
{
    const QList<QWidget*> stops = readingOrder(regions);
    if (stops.isEmpty()) {
        return nullptr;
    }
    const qsizetype at = stops.indexOf(const_cast<QWidget*>(from));
    if (at < 0) {
        if (from != nullptr) {
            const auto held = std::find_if(stops.begin(), stops.end(), [from](const QWidget* w) {
                return from->isAncestorOf(w);
            });
            if (held != stops.end()) {
                return next ? *held : stops.constLast();
            }
        }
        return next ? stops.constFirst() : stops.constLast();
    }
    const qsizetype count = stops.size();
    return stops.at((at + (next ? 1 : count - 1)) % count);
}

} // namespace radiobird::ui
