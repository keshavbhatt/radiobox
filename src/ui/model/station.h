#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

namespace radiobox::ui::model {

/// One station as the interface shows it. Filled by the catalogue or the library; the interface
/// never asks for more than this.
struct Station
{
    /// Stable for the life of the station (the directory's id, or one given to a station added
    /// by its address). Favourites, history and the player refer to a station by it.
    QString id;
    QString name;
    /// The country's name in the user's language ("India"), empty when unknown.
    QString country;
    /// The styles to show, most telling first, already joined ("Swing, Jazz"); empty when none.
    QString styles;
    /// The stream's format as people know it: "AAC", "MP3", "Opus", "FLAC". Empty when unknown.
    QString codec;
    /// Kilobits per second; 0 when unknown.
    int bitrate = 0;
    /// A picture file on this computer with the station's logo; empty when it has none (then a
    /// tile is drawn from its name).
    QString logoFile;
    /// Where the station list says its logo is (an http or https address), fetched when there is
    /// no logoFile; empty when it names none.
    QString logoAddress;
    /// The hue (0 to 359) of the tile drawn when there is no logo. -1: worked out from the name,
    /// which is what a real station uses; a set value is for invented stations only.
    int hue = -1;
    /// False when the station has not answered on several recent tries.
    bool answering = true;
    /// Came from the online list during this search, not from the saved one.
    bool isNew = false;
    /// A favourite pinned to the top of Favourites.
    bool pinned = false;
    /// The stream's address as listed (Copy stream address); empty when not known.
    QString address;
    /// The station's own website; empty when it has none.
    QString homepage;
    /// Added by the user by its address, not from the station list.
    bool own = false;
    /// The favourite's folder, empty for none.
    QString folderId;
    /// -100 to 100: percent louder or quieter than the other stations.
    int loudness = 0;

    [[nodiscard]] bool isValid() const { return !id.isEmpty(); }
    /// "France · Jazz": what a card and a row show under the name.
    [[nodiscard]] QString placeAndStyle() const;
    /// "AAC · 192 kbps", or what of it is known.
    [[nodiscard]] QString format() const;
};

/// A song as a station names it.
struct Song
{
    QString artist;
    QString title;
    /// A cover picture file on this computer; empty when there is none.
    QString coverFile;
    /// Where the cover came from, as the listener is told ("MusicBrainz", "iTunes", "Deezer").
    QString coverFrom;

    [[nodiscard]] bool isEmpty() const { return artist.isEmpty() && title.isEmpty(); }
    /// "Camille Darcy Trio - Blue Hour in Lyon", or the part that is known.
    [[nodiscard]] QString line() const;
};

/// A style to browse by, with the hue of its tile.
struct Style
{
    QString name;
    int hue = -1;
};

using Stations = QList<Station>;

/// The favourite Previous (`by` -1) or Next (`by` 1) plays after the station `playingId`, round
/// the list: from a station that is not a favourite, Next is the first and Previous the last.
/// -1 with no favourites.
[[nodiscard]] qsizetype favouriteStep(const Stations& favourites, const QString& playingId, int by);
/// The name of that favourite, for the button's tooltip; empty with none, or when it is the
/// station playing (the only favourite).
[[nodiscard]] QString favouriteStepName(const Stations& favourites, const QString& playingId, int by);

} // namespace radiobox::ui::model

Q_DECLARE_METATYPE(radiobox::ui::model::Station)
