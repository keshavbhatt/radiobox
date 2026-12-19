#pragma once

#include "ui/model/station.h"

#include <QAbstractButton>
#include <QList>
#include <QWidget>

class QPushButton;

namespace radiobird::ui {

class StationCard;

/// Parts of equal width in rows of `columns`, one row unless told otherwise; those past the rows
/// are hidden. Each row as tall as its tallest part at that width.
class EvenRow : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(EvenRow)

public:
    /// `gap` between the parts, in px at the base text size.
    explicit EvenRow(int gap, QWidget* parent = nullptr);
    ~EvenRow() override;

    void addPart(QWidget* part);
    void clear();
    /// Deletes the parts after the first `count`.
    void truncate(int count);
    void setColumns(int columns);
    [[nodiscard]] int columns() const { return m_columns; }
    /// How many rows show; 0 for as many as the parts need.
    void setRows(int rows);
    [[nodiscard]] int rows() const { return m_rows; }
    [[nodiscard]] const QList<QWidget*>& parts() const { return m_parts; }

    [[nodiscard]] int heightForWidth(int width) const override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    [[nodiscard]] int columnWidth(int width) const;
    [[nodiscard]] int rowsShown() const;
    [[nodiscard]] int rowHeight(int column) const;
    void place();

    QList<QWidget*> m_parts;
    int m_gap;
    int m_columns = 6;
    int m_rows = 1;
};

/// A style to browse by, as a coloured tile with its name.
class StyleTile : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(StyleTile)

public:
    StyleTile(const model::Style& style, QWidget* parent = nullptr);
    ~StyleTile() override;

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    model::Style m_style;
};

/// A heading with an optional link at its right end ("Show all"), and under it a row of station
/// cards or style tiles. The cards reach a card's padding past the heading at both sides, so their
/// pictures line up with the heading's words.
class Shelf : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Shelf)

public:
    enum class Kind
    {
        Stations,
        Styles,
    };

    Shelf(const QString& title, const QString& link, Kind kind, QWidget* parent = nullptr);
    ~Shelf() override;

    void setTitle(const QString& title);
    void setStations(const model::Stations& stations);
    void setStyles(const QList<model::Style>& styles);
    /// Marks the card of the station that plays.
    void setPlaying(const QString& stationId);
    void setColumns(int columns);
    /// How many rows of cards or tiles show; 0 for all of them.
    void setRows(int rows);
    [[nodiscard]] QList<StationCard*> cards() const;
    [[nodiscard]] QPushButton* link() const { return m_link; }
    /// How far the cards reach past the heading at each side.
    [[nodiscard]] static int bleed();

Q_SIGNALS:
    void stationClicked(const radiobird::ui::model::Station& station);
    void stationMenuRequested(const radiobird::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);
    void styleClicked(const QString& style);
    void linkClicked();

private:
    /// Cards for the stations that show at these columns and rows, filled again when there are
    /// already some, so a new list makes no widgets.
    void showStations();

    Kind m_kind;
    QWidget* m_title;
    QPushButton* m_link = nullptr;
    EvenRow* m_row;
    QString m_playing;
    model::Stations m_stations;
};

} // namespace radiobird::ui
