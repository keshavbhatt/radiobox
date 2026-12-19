#pragma once

#include <QScrollArea>

class QVBoxLayout;

namespace tk::ui {
class PageHead;
} // namespace tk::ui

namespace radiobird::ui {

/// A place of the window: its title, and under it what it holds, scrolling when it is long. The
/// ground shows through it.
class Page : public QScrollArea
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Page)

public:
    explicit Page(const QString& title, QWidget* parent = nullptr);
    ~Page() override;

    [[nodiscard]] tk::ui::PageHead* head() const { return m_head; }
    /// Puts `line` under the title, where a second line goes, for one that is more than words
    /// (a count with a state beside it).
    void setHeadLine(QWidget* line);
    /// The line of words under the title ("214 songs in the last 30 days").
    void setSubtitle(const QString& subtitle);
    [[nodiscard]] QString title() const { return m_title; }
    /// Below 1000 px of window. Pages that change with it override this.
    virtual void setNarrow(bool narrow);
    [[nodiscard]] bool isNarrow() const { return m_narrow; }
    /// Cards in a row: six, five in a narrow window, and more in a wide one, so a card never
    /// grows much past the size the mocks draw it at.
    [[nodiscard]] int cardColumns() const;

protected:
    /// The width changed how many cards fit in a row. Pages with cards override this.
    virtual void fitColumns() {}
    void resizeEvent(QResizeEvent* event) override;

    /// The column under the title. Its sides are a card's padding inside the page's margin:
    /// parts that are not cards add that padding themselves, as Shelf does.
    [[nodiscard]] QVBoxLayout* body() const { return m_body; }

private:
    void fitMargins();

    QString m_title;
    QWidget* m_content;
    QVBoxLayout* m_outer;
    QVBoxLayout* m_body;
    tk::ui::PageHead* m_head;
    bool m_narrow = false;
    int m_columns = 0;
    /// The head ends with a line under the title, not with the title's tails.
    bool m_lined = false;
};

} // namespace radiobird::ui
