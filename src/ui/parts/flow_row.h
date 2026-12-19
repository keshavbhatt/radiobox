#pragma once

#include <QList>
#include <QWidget>

namespace radiobird::ui {

/// Parts side by side at their own width, going on to a new line where the row is full: the
/// countries and languages of Browse, the suggestions of a search that found nothing.
class FlowRow : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FlowRow)

public:
    explicit FlowRow(QWidget* parent = nullptr);
    ~FlowRow() override;

    void addPart(QWidget* part);
    void clear();
    [[nodiscard]] const QList<QWidget*>& parts() const { return m_parts; }
    /// Lines up the parts in the middle of each line, not at its start.
    void setCentred(bool centred);
    /// Puts the last part at the end of its line, as an order beside a row of filters.
    void setLastAtEnd(bool atEnd);
    /// The room between parts on a line; the related gap unless set. Lines keep the related gap.
    void setGap(int pixels);

    [[nodiscard]] bool hasHeightForWidth() const override { return true; }
    [[nodiscard]] int heightForWidth(int width) const override;
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    bool event(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    /// Places the parts in `width` (when `apply`) and returns the height they take.
    int arrange(int width, bool apply) const;

    QList<QWidget*> m_parts;
    bool m_centred = false;
    bool m_lastAtEnd = false;
    int m_gap = -1;
};

} // namespace radiobird::ui
