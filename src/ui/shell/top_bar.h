#pragma once

#include <QWidget>

class QLineEdit;
class QPushButton;
class QToolButton;

namespace radiobird::ui {

/// The bar over every place: the search, Add station, and the main menu.
class TopBar : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(TopBar)

public:
    explicit TopBar(int stationCount, QWidget* parent = nullptr);
    ~TopBar() override;

    void setStationCount(int count);
    /// Below 1000 px of window: Add station keeps only its icon and the search is narrower.
    void setNarrow(bool narrow);
    /// The Back button before the search, on a page opened from a place (search results).
    void setBackShown(bool shown);
    /// Empties the search without asking for a search: the field still shows its key again.
    void clearSearchQuietly();
    [[nodiscard]] QLineEdit* search() const { return m_search; }
    [[nodiscard]] QPushButton* addStation() const { return m_add; }
    [[nodiscard]] QToolButton* menuButton() const { return m_menu; }

Q_SIGNALS:
    void searchChanged(const QString& text);
    void addStationRequested();
    void backRequested();
    void menuRequested(QWidget* anchor);

private:
    int m_count;
    QLineEdit* m_search;
    QPushButton* m_add;
    QToolButton* m_back;
    QToolButton* m_menu;
    bool m_narrow = false;
    bool m_quiet = false;
};

} // namespace radiobird::ui
