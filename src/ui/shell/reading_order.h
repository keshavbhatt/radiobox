#pragma once

#include <QList>

class QWidget;

namespace radiobird::ui {

/// The parts Tab stops at inside `regions`, in the order they are read: region by region, then
/// line by line from the top, each line from the leading edge; a part inside another stop (a
/// card's More, a row's heart) right after it. Parts made late (a shelf's cards that come after
/// its Show all) still fall in their place.
[[nodiscard]] QList<QWidget*> readingOrder(const QList<QWidget*>& regions);

/// The stop after `from` (before it, with `next` false), going round; null when there is none.
/// From a part that is no stop (a page that holds the keyboard) it is the first stop inside it.
[[nodiscard]] QWidget* nextInReadingOrder(const QList<QWidget*>& regions, const QWidget* from, bool next);

} // namespace radiobird::ui
