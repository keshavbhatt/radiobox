#include "ui/parts/flow_row.h"

#include "tk/ui/style.h"

#include <QEvent>

#include <algorithm>

using namespace tk::ui;

namespace radiobird::ui {

FlowRow::FlowRow(QWidget* parent)
    : QWidget(parent)
{
    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] {
        updateGeometry();
        arrange(width(), true);
    });
}

FlowRow::~FlowRow() = default;

void FlowRow::addPart(QWidget* part)
{
    part->setParent(this);
    part->show();
    m_parts << part;
    updateGeometry();
    arrange(width(), true);
}

void FlowRow::clear()
{
    for (QWidget* part : std::as_const(m_parts)) {
        part->hide();
        part->deleteLater();
    }
    m_parts.clear();
    updateGeometry();
}

void FlowRow::setCentred(bool centred)
{
    m_centred = centred;
    arrange(width(), true);
}

void FlowRow::setLastAtEnd(bool atEnd)
{
    m_lastAtEnd = atEnd;
    arrange(width(), true);
}

void FlowRow::setGap(int pixels)
{
    m_gap = pixels;
    updateGeometry();
    arrange(width(), true);
}

int FlowRow::arrange(int width, bool apply) const
{
    const int gap = m_gap >= 0 ? m_gap : gap::related();
    const int down = gap::related();
    // Lines of parts: each part's place on its line, then the line's height.
    struct Placed
    {
        QWidget* part;
        int x;
        QSize size;
    };
    QList<QList<Placed>> lines(1);
    int x = 0;
    for (QWidget* part : m_parts) {
        // A hidden part takes no room; a part wider than the row is cut to it (its text elides).
        if (part->isHidden()) {
            continue;
        }
        QSize size = part->sizeHint();
        size.setWidth(std::min(size.width(), std::max(1, width)));
        if (x > 0 && x + size.width() > width) {
            lines.append(QList<Placed>());
            x = 0;
        }
        lines.last().append({part, x, size});
        x += size.width() + gap;
    }
    if (m_lastAtEnd && !lines.last().isEmpty()) {
        Placed& last = lines.last().last();
        last.x = std::max(last.x, width - last.size.width());
    }
    int y = 0;
    for (const QList<Placed>& line : std::as_const(lines)) {
        if (line.isEmpty()) {
            continue;
        }
        int high = 0;
        for (const Placed& p : line) {
            high = std::max(high, p.size.height());
        }
        const int used = line.last().x + line.last().size.width();
        const int shift = m_centred ? std::max(0, (width - used) / 2) : 0;
        if (apply) {
            for (const Placed& p : line) {
                p.part->setGeometry(p.x + shift, y + ((high - p.size.height()) / 2), p.size.width(), p.size.height());
            }
        }
        y += high + down;
    }
    return std::max(0, y - down);
}

int FlowRow::heightForWidth(int width) const
{
    return arrange(width, false);
}

QSize FlowRow::sizeHint() const
{
    int wide = 0;
    for (const QWidget* part : m_parts) {
        wide += part->sizeHint().width() + (m_gap >= 0 ? m_gap : gap::related());
    }
    return {wide, heightForWidth(std::max(1, width()))};
}

QSize FlowRow::minimumSizeHint() const
{
    int wide = 0;
    for (const QWidget* part : m_parts) {
        wide = std::max(wide, part->sizeHint().width());
    }
    return {wide, 0};
}

bool FlowRow::event(QEvent* event)
{
    // A part grew or shrank (a filter that now names its choice): the lines change.
    if (event->type() == QEvent::LayoutRequest) {
        updateGeometry();
        arrange(width(), true);
    }
    return QWidget::event(event);
}

void FlowRow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    arrange(width(), true);
}

} // namespace radiobird::ui
