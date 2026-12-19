#pragma once

#include <QHash>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QWidget>

#include <functional>

class QScrollArea;

namespace radiobox::ui {

/// Cards of any number in rows of equal columns, on a page that scrolls: RecycleList's way for a
/// grid. It is as tall as all its rows, but only the cards in sight, with a few rows around them,
/// are widgets; a card that goes out of sight is filled again with one that comes in. A new
/// width makes the cards wider or narrower and a new number of columns puts them in other
/// places, without making a card. Every card is as tall as the first one is at the column's
/// width (its heightForWidth).
class RecycleGrid : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecycleGrid)

public:
    using Make = std::function<QWidget*(QWidget* parent)>;
    using Fill = std::function<void(QWidget* card, int index)>;

    /// `gap` between the cards, in px at the base text size.
    RecycleGrid(Make make, Fill fill, int gap, QWidget* parent = nullptr);
    ~RecycleGrid() override;

    void setCount(int count);
    [[nodiscard]] int count() const { return m_count; }
    void setColumns(int columns);
    [[nodiscard]] int columns() const { return m_columns; }
    /// Fills the cards in sight again, after a change to what they show.
    void refill();
    /// The card at an index; null while it is out of sight.
    [[nodiscard]] QWidget* card(int index) const { return m_cards.value(index); }
    [[nodiscard]] const QMap<int, QWidget*>& cardsInSight() const { return m_cards; }
    /// The card widgets made, in sight or kept for later.
    [[nodiscard]] int madeCards() const { return m_made; }
    /// Where a card is in the grid, in sight or not.
    [[nodiscard]] QRect cardRect(int index) const;
    /// The card under `pos` (in the grid), or -1.
    [[nodiscard]] int indexAt(const QPoint& pos) const;
    /// Scrolls until the card is in sight.
    void reveal(int index);

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return {0, sizeHint().height()}; }

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void changeEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void attach();
    void measure();
    void place();
    void chainFocus();
    [[nodiscard]] QWidget* take(int index);
    [[nodiscard]] int gapPx() const;
    [[nodiscard]] int columnWidth() const;
    [[nodiscard]] int rows() const { return (m_count + m_columns - 1) / m_columns; }
    [[nodiscard]] bool holdsFocus(const QWidget* card) const;
    /// Before the cards from `from` on go: if one has the keyboard, gives it to the card before,
    /// or to `fallback`.
    void handOverFocus(int from, QWidget* fallback);

    Make m_make;
    Fill m_fill;
    int m_gap;
    QMap<int, QWidget*> m_cards;
    QList<QWidget*> m_spare;
    QPointer<QScrollArea> m_area;
    int m_count = 0;
    int m_columns = 1;
    int m_made = 0;
    /// A card's height at the column's width, and the width it was measured at.
    int m_high = 1;
    int m_measuredAt = -1;
    bool m_placing = false;
};

} // namespace radiobox::ui
