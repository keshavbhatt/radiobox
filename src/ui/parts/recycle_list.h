#pragma once

#include <QHash>
#include <QMap>
#include <QPointer>
#include <QWidget>

#include <functional>
#include <vector>

class QScrollArea;

namespace radiobox::ui {

/// A list of any length on a page that scrolls. It is as tall as all its rows, so the scroll bar
/// covers every one of them, but only the rows in sight, with a few around them, are widgets.
/// A row that goes out of sight is kept and filled again with the row that comes in, so
/// scrolling, a new count or a change to what the rows show makes no new widget once the first
/// screen is made. Rows may be of several kinds (a day's heading and a song), each as tall as
/// the first row of its kind; the rows are a tight gap apart.
///
/// `make` gives an empty row of a kind, `fill` puts a row's content in it. What the user chose
/// in a row belongs to the app, not to the row widget: the widget shows another row later.
class RecycleList : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecycleList)

public:
    using Make = std::function<QWidget*(int kind, QWidget* parent)>;
    using Fill = std::function<void(QWidget* row, int index)>;
    using KindOf = std::function<int(int index)>;

    RecycleList(Make make, Fill fill, QWidget* parent = nullptr);
    ~RecycleList() override;

    /// The kind of each row; all rows are of kind 0 unless set. Set before setCount().
    void setKinds(KindOf kindOf);
    /// How many rows there are; the rows in sight are filled again.
    void setCount(int count);
    [[nodiscard]] int count() const { return m_count; }
    /// Fills the rows in sight again, after a change to what they show.
    void refill();
    /// Fills one row again, when it is in sight.
    void refill(int index);
    /// The row at an index; null while it is out of sight.
    [[nodiscard]] QWidget* row(int index) const { return m_rows.value(index); }
    /// The rows in sight, by index.
    [[nodiscard]] const QMap<int, QWidget*>& rowsInSight() const { return m_rows; }
    /// The row widgets made, in sight or kept for later.
    [[nodiscard]] int madeRows() const { return m_made; }
    /// Where a row is in the list, in sight or not.
    [[nodiscard]] QRect rowRect(int index) const;
    /// Scrolls until the row is in sight.
    void reveal(int index);

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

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
    void release(QWidget* row);
    void chainFocus();
    [[nodiscard]] QWidget* take(int kind, int index);
    [[nodiscard]] int kindOf(int index) const { return m_kindOf ? m_kindOf(index) : 0; }
    [[nodiscard]] int indexAt(int y) const;
    [[nodiscard]] int heightOf(int kind) const { return m_heights.value(kind, 1); }
    [[nodiscard]] bool holdsFocus(const QWidget* row) const;
    /// Before `row` goes: if it has the keyboard, gives it to the row before, or to `fallback`.
    void handOverFocus(int index, QWidget* fallback);

    Make m_make;
    Fill m_fill;
    KindOf m_kindOf;
    QMap<int, QWidget*> m_rows;
    QHash<int, QList<QWidget*>> m_spare;
    QHash<const QWidget*, int> m_kinds;
    QHash<int, int> m_heights;
    /// Where each row starts, when the rows are of several kinds.
    std::vector<int> m_tops;
    QPointer<QScrollArea> m_area;
    int m_count = 0;
    int m_made = 0;
    bool m_placing = false;
    /// The page the list is on, watched: it moves under the list when the list's height changes,
    /// which tells the list nothing.
    QPointer<QWidget> m_content;
    bool m_placeQueued = false;
};

} // namespace radiobox::ui
