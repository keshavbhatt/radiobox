#pragma once

#include "ui/model/station.h"

#include <QAbstractButton>

namespace radiobird::ui {

class PictureButton;

/// A station as a card: its picture, its name and where it is from. One click plays it. Under the
/// pointer the card brightens, the Play button shows on the picture and More at its corner; the
/// station that plays says so on its picture and in its name's colour.
class StationCard : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(StationCard)

public:
    explicit StationCard(const model::Station& station, QWidget* parent = nullptr);
    ~StationCard() override;

    [[nodiscard]] const model::Station& station() const { return m_station; }
    void setStation(const model::Station& station);
    /// The station plays: the "Playing" pill, the name in the app colour, no Play button.
    void setPlaying(bool playing);
    [[nodiscard]] bool isPlaying() const { return m_playing; }
    /// Shows the pin before a pinned favourite's name (in Favourites).
    void setPinShown(bool shown);
    /// Shows the drag handle on the picture while the card is under the pointer (in Favourites).
    void setGripShown(bool shown);
    [[nodiscard]] QAbstractButton* gripButton() const;
    /// Draws the card as under the pointer whatever the pointer does: for grabs and tests.
    void setForcedHover(bool hover);
    [[nodiscard]] bool looksHovered() const;
    [[nodiscard]] QAbstractButton* moreButton() const;

    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] int heightForWidth(int width) const override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// More was pressed, or the card was right-clicked: the station's menu, under `anchor` or at
    /// `globalPos` when `anchor` is null.
    void menuRequested(QWidget* anchor, const QPoint& globalPos);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool event(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    [[nodiscard]] QRectF artRect() const;
    void paintPill(QPainter* painter, const QRectF& art) const;
    void paintGo(QPainter* painter, const QRectF& art) const;
    void paintWords(QPainter* painter, const QRectF& art) const;
    void refresh();

    model::Station m_station;
    PictureButton* m_more;
    PictureButton* m_grip;
    bool m_playing = false;
    bool m_pinShown = false;
    bool m_gripShown = false;
    bool m_forcedHover = false;
};

} // namespace radiobird::ui
