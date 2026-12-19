#include "ui/shell/shortcuts.h"

#include "tk/ui/buttons.h"
#include "tk/ui/text.h"

#include <QCoreApplication>
#include <QLayout>
#include <QLineEdit>

using namespace Qt::StringLiterals;

namespace radiobird::ui::shortcuts {

namespace {

constexpr int kPresets = 9;

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobird::ui::shortcuts", text);
}

Line line(const QString& id, const QString& text, QList<Binding> bindings)
{
    QStringList keys;
    for (const Binding& b : bindings) {
        keys << b.key.toString(QKeySequence::PortableText);
    }
    return Line{.id = id, .text = text, .keys = keys.join(u';'), .bindings = std::move(bindings)};
}

Line one(const QString& id, const QString& text, const QKeySequence& key, Command command)
{
    return line(id, text, {Binding{.key = key, .command = command}});
}

QList<Group> build()
{
    QList<Binding> presets;
    for (int i = 0; i < kPresets; ++i) {
        presets << Binding{.key = QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_1 + i)),
                           .command = Command::Preset,
                           .index = i};
    }
    Line presetLine{.id = u"presets"_s,
                    .text = tr("Favourites 1 to 9"),
                    .keys = tr("%1 to %2")
                                .arg(QKeySequence(Qt::CTRL | Qt::Key_1).toString(QKeySequence::PortableText),
                                     QKeySequence(Qt::CTRL | Qt::Key_9).toString(QKeySequence::PortableText)),
                    .bindings = presets};
    return {
        Group{.id = u"playing"_s,
              .name = tr("Playing"),
              .lines = {one(u"playOrStop"_s, tr("Play or stop"), QKeySequence(Qt::Key_Space), Command::PlayOrStop),
                        line(u"nextPrevious"_s, tr("Next favourite, previous favourite"),
                             {Binding{.key = QKeySequence(Qt::CTRL | Qt::Key_Right), .command = Command::NextFavourite},
                              Binding{.key = QKeySequence(Qt::CTRL | Qt::Key_Left),
                                      .command = Command::PreviousFavourite}}),
                        presetLine,
                        line(u"louderQuieter"_s, tr("Louder, quieter"),
                             {Binding{.key = QKeySequence(Qt::CTRL | Qt::Key_Up), .command = Command::Louder},
                              Binding{.key = QKeySequence(Qt::CTRL | Qt::Key_Down), .command = Command::Quieter}}),
                        one(u"mute"_s, tr("Mute"), QKeySequence(Qt::Key_M), Command::Mute),
                        one(u"record"_s, tr("Record"), QKeySequence(Qt::CTRL | Qt::Key_R), Command::Record),
                        one(u"equalizer"_s, tr("Equalizer"), QKeySequence(Qt::CTRL | Qt::Key_E), Command::Equalizer),
                        one(u"nowPlaying"_s, tr("Now playing"), QKeySequence(Qt::CTRL | Qt::Key_L), Command::NowPlaying),
                        one(u"fullVisualizer"_s, tr("Visualizer full screen"), QKeySequence(Qt::Key_F11),
                            Command::FullVisualizer),
                        one(u"smallPlayer"_s, tr("Small player"), QKeySequence(Qt::CTRL | Qt::Key_M),
                            Command::SmallPlayer)}},
        Group{.id = u"stations"_s,
              .name = tr("Stations"),
              .lines = {one(u"search"_s, tr("Search"), QKeySequence(Qt::CTRL | Qt::Key_K), Command::Search),
                        one(u"addToFavourites"_s, tr("Add to Favourites"), QKeySequence(Qt::CTRL | Qt::Key_D),
                            Command::AddToFavourites),
                        one(u"addStation"_s, tr("Add a station"), QKeySequence(Qt::CTRL | Qt::Key_N),
                            Command::AddStation),
                        one(u"edit"_s, tr("Edit"), QKeySequence(Qt::Key_F2), Command::Edit),
                        one(u"searchHistory"_s, tr("Search in History"), QKeySequence(Qt::CTRL | Qt::Key_F),
                            Command::SearchHistory)}},
        Group{.id = u"general"_s,
              .name = tr("General"),
              .lines = {one(u"back"_s, tr("Back"), QKeySequence(Qt::ALT | Qt::Key_Left), Command::Back),
                        one(u"mainMenu"_s, tr("Main menu"), QKeySequence(Qt::Key_F10), Command::MainMenu),
                        one(u"settings"_s, tr("Settings"), QKeySequence(Qt::CTRL | Qt::Key_Comma), Command::Settings),
                        one(u"shortcuts"_s, tr("Keyboard shortcuts"), QKeySequence(Qt::CTRL | Qt::Key_Slash),
                            Command::Shortcuts),
                        one(u"quit"_s, tr("Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), Command::Quit)}},
    };
}

} // namespace

const QList<Group>& table()
{
    static const QList<Group> kTable = build();
    return kTable;
}

QList<Binding> bindings()
{
    QList<Binding> all;
    for (const Group& g : table()) {
        for (const Line& l : g.lines) {
            all << l.bindings;
        }
    }
    return all;
}

QList<tk::ui::ShortcutGroup> sheetGroups()
{
    QList<tk::ui::ShortcutGroup> groups;
    for (const Group& g : table()) {
        tk::ui::ShortcutGroup group{.id = g.id, .name = g.name, .rows = {}};
        for (const Line& l : g.lines) {
            group.rows << tk::ui::ShortcutRow{.id = l.id, .text = l.text, .keys = l.keys};
        }
        groups << group;
    }
    return groups;
}

QStringList capsOf(const Line& line)
{
    if (line.bindings.size() > 2) {
        // A range: written out, the first and last key in the desktop's words.
        return {tr("%1 to %2").arg(tk::ui::keyText(line.bindings.constFirst().key),
                                   tk::ui::keyText(line.bindings.constLast().key))};
    }
    QStringList caps;
    for (const Binding& b : line.bindings) {
        caps << tk::ui::keyText(b.key);
    }
    return caps;
}

QList<QKeySequence> keysOf(Command command)
{
    QList<QKeySequence> keys;
    for (const Binding& b : bindings()) {
        if (b.command == command && b.index == 0) {
            keys << b.key;
        }
    }
    return keys;
}

void showRanges(tk::ui::ShortcutSheet* sheet)
{
    const auto patch = [sheet] {
        for (const Group& g : table()) {
            for (const Line& l : g.lines) {
                if (l.bindings.size() <= 2) {
                    continue;
                }
                // What the sheet made of the range: the cap of a key it could not read.
                const QString drawn = tk::ui::keyText(QKeySequence::fromString(l.keys, QKeySequence::PortableText));
                for (QWidget* cap : sheet->findChildren<QWidget*>(u"keyCap"_s)) {
                    if (cap->accessibleName() != drawn || cap->parentWidget() == nullptr ||
                        cap->parentWidget()->layout() == nullptr) {
                        continue;
                    }
                    QWidget* range = tk::ui::keyCaps(l.keys, cap->parentWidget());
                    range->setAccessibleName(capsOf(l).join(u' '));
                    delete cap->parentWidget()->layout()->replaceWidget(cap, range);
                    cap->hide();
                    cap->deleteLater();
                }
            }
        }
    };
    patch();
    QObject::connect(sheet->searchField(), &QLineEdit::textChanged, sheet, patch);
}

} // namespace radiobird::ui::shortcuts
