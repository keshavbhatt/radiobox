#include "app/adapters/choice_lists.h"

#include "app/adapters/convert.h"
#include "core/db/search_text.h"

#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobox::app::choice_lists {

namespace cat = services::catalogue;

namespace {

namespace text = core::db::text;

QSet<QString> setOf(const QString& list)
{
    const QStringList words = list.split(u';', Qt::SkipEmptyParts);
    return {words.cbegin(), words.cend()};
}

QHash<QString, QString> pairsOf(const QString& list)
{
    QHash<QString, QString> out;
    for (const QString& pair : list.split(u';', Qt::SkipEmptyParts)) {
        const qsizetype at = pair.indexOf(u'=');
        out.insert(pair.left(at), pair.mid(at + 1));
    }
    return out;
}

// Parts of the world, and countries by the names their own people give them.
const QSet<QString>& regions()
{
    static const QSet<QString> names = setOf(
        u"africa;asia;europe;america;americas;north america;south america;central america;latin america;"
        "latinoamerica;norteamerica;sudamerica;centroamerica;western europe;eastern europe;"
        "central europe;northern europe;southern europe;rest europe;rest asia;rest africa;rest america;"
        "rest world;middle east;caribbean;oceania;scandinavia;balkans;pacific;world;international;"
        "global;usa;us;uk;united states;north africa;east africa;west africa;southeast asia;south asia;"
        "east asia;far east;gulf;arab world;europa;latam;latino america;brasil;espana;deutschland;"
        "italia;mexique;holland;korea;turkey;england;scotland;wales;mexico city;cdmx;valle de mexico;"
        "estado de mexico;sureste;cataluna;c valenciana;galicia;ibiza;coahuila;michoacan;veracruz;"
        "guadalajara;monterrey;waynesboro;mexicali;willemstad;villahermosa;culiacan;leon"_s);
    return names;
}

// Words every kind of station uses, about the station rather than what it plays.
const QSet<QString>& generic()
{
    static const QSet<QString> words =
        setOf(u"music;musica;musique;musik;muzyka;muziek;radio;radios;local;variety;varied;various;variedad;"
              "variedades;variado;variada;entertainment;entretenimiento;information;informacion;culture;"
              "cultura;cultural;de;la;el;en;the;misc;miscellaneous;other;general;generalista;all;mix;mixed;"
              "community;comunitaria;public;publica;regional;full service;online;web;internet;free;"
              "commercial;non commercial;noncommercial;commercial free;no ads;college;university;student;"
              "campus;independent;network;live;vivo;en vivo;hd;digital;top;best;new;popular;mainstream;"
              "contemporary;crossover;party;club;traffic;traffic information;discography;local information;"
              "local programming;lifestyle;test;non stop;exclusive;decades;social;public service;love;"
              "freeform;populara;petrecere;concesion social;concesion publica;ok;economics;music variety;"
              "music only;programas en vivo;programas grabados;musica y noticias;musica actual;classics;soft;"
              "underground;youth;flashback;nostalgie;nostalgia;retro;weather;holiday;features;combo;deep;"
              "black;https;http;www;com;livestream;podcast;podcasts;multilingual;multicultural;ai generated;"
              "entrevistas;la mejor;en todas partes;aqui nomas;piraten;piratenhits;geheimezender;"
              "various genres;news and information;classic;actual;info;national;locale;adult;modern;sans pub;"
              "non profit;universitaria;srg ssr;only music;online only;metadata"_s);
    return words;
}

// A tag with one of these words names the station, not what it plays.
const QSet<QString>& stationWords()
{
    static const QSet<QString> words =
        setOf(u"radio;radios;fm;am;station;estacion;emisora;webradio;online;stream;streaming;grupo"_s);
    return words;
}

// Stations, networks and owners that tag their stations with their own name.
const QSet<QString>& names()
{
    static const QSet<QString> words =
        setOf(u"nrj;mvs;radiopolis;mediaset;la hora nacional;sipout ai;radcap;ponte exa;exa;acir;radiorama;"
              "pri;moi merino;npr;bbc;iheart;iheartradio;siriusxm;sirius;cbc;cbs;espn;audacy;cumulus;kiss;"
              "virgin;rtl;skyrock;energy;antenne;la ke buena;grupo zer;la bestia grupera;ac dc;aac;mp3;ogg;"
              "opus;flac;hls"_s);
    return words;
}

// A people's name alone is where a station is, not a style; with a style after it, it stays
// ("Greek pop").
const QSet<QString>& peoples()
{
    static const QSet<QString> words =
        setOf(u"american;canadian;mexican;brazilian;african;european;asian;arab;arabic;indian;british;german;"
              "french;italian;spanish;portuguese;russian;chinese;japanese;korean;turkish;greek;polish;dutch;"
              "latinoamericana;mexicana;mexicano;brasileira;brasileiro;argentina;argentino;chilena;"
              "colombiana;venezolana;peruana;cubana;espanola;italiana;francaise;deutsch;mex;australian;belge;"
              "latino america"_s);
    return words;
}

// Styles that a place or a short word would otherwise take away.
const QSet<QString>& keptStyles()
{
    static const QSet<QString> words = setOf(
        u"pop;rap;ska;dub;edm;mpb;emo;idm;rnb;rai;40s;50s;60s;70s;80s;90s;christmas;country;latin;soul"_s);
    return words;
}

// Spellings, translations and near names of one style.
const QHash<QString, QString>& styleNames()
{
    static const QHash<QString, QString> pairs = pairsOf(
        u"hiphop=hip hop;hip hop music=hip hop;rap hiphop rnb=hip hop;nachrichten=news;world news=news;"
        "international news=news;religion=religious;electronica=electronic;electro=electronic;"
        "classical music=classical;klassik=classical;musique classique=classical;clasica=classical;"
        "regional mexicana=regional mexican;mexicana=regional mexican;mexican music=regional mexican;"
        "popular mexicana=regional mexican;tradicional mexicana=regional mexican;"
        "traditional mexican=regional mexican;grupera=regional mexican;grupero=regional mexican;"
        "lofi=lo fi;lo fi hip hop=lo fi;r b=rnb;r n b=rnb;rhythm and blues=rnb;"
        "christian contemporary=christian;ccm=christian;cristiana=christian;cristiano=christian;"
        "christian gospel=gospel;evangelio=christian;catolica=catholic;talk radio=talk;news talk=news;"
        "talk speech=talk;local talk=talk;hablada=talk;talk show=talk;deportes=sports;sport=sports;"
        "futbol=sports;football=sports;sports news=sports;local sports=sports;live sports=sports;"
        "kids=children;childrens=children;kinder=children;oldie=oldies;golden oldies=oldies;"
        "goldies=oldies;del recuerdo=oldies;top40=top 40;top 40 pop=top 40;chart=top 40;charts=top 40;"
        "contemporary hits=top 40;top charts=top 40;top hits=hits;easy=easy listening;chill=chillout;"
        "chill out=chillout;chillout lounge=chillout;smooth=smooth jazz;ac=adult contemporary;"
        "hot ac=hot adult contemporary;latino=latin;latina=latin;latinoamericana=latin;eighties=80s;"
        "nineties=90s;seventies=70s;sixties=60s;00s=2000s;clasicos=classics;baladas=ballads;"
        "balada=ballads;balada romantica=ballads;balada pop=ballads;romantica=romantic;"
        "romanticas=romantic;love songs=romantic;lovesongs=romantic;amor=romantic;nortena=norteno;"
        "banda nortena=norteno;islam=islamic;juvenil=youth;ambient and relaxation=ambient;"
        "relaxing=relax;relaxation=relax;urbano=urban;urbana=urban;pop latino=latin pop;"
        "dj mixes=dj sets;dj remix=dj sets;christian worship=worship;educational=education;"
        "electronic dance=edm;rock n roll=rock and roll;synthpop=synth pop;club dance=dance;"
        "pop dance=dance pop;drum bass=drum and bass;drum n bass=drum and bass;dnb=drum and bass;"
        "rancheras=ranchera;sertaneja=sertanejo;xmas=christmas;weihnachten=christmas;"
        "soundtrack=soundtracks;film=soundtracks;movie=soundtracks;filmmusik=soundtracks;"
        "folclore=folklore;chansons francaises=chanson;ecletica=eclectic;afrobeat=afrobeats;"
        "поп музыка=pop;поп=pop;рок=rock;local news=news;religiosa=religious;religioso=religious;"
        "religios=religious;esportes=sports;cumbias=cumbia;dj mix=dj sets;r b urban=rnb;"
        "romance=romantic;orthodoxy=orthodox;christian praise worship=worship;"
        "debates y deportes=sports;pop clasico=classic hits"_s);
    return pairs;
}

const QHash<QString, QString>& styleLabels()
{
    static const QHash<QString, QString> pairs = pairsOf(
        u"rnb=R&B;edm=EDM;lo fi=Lo-fi;k pop=K-pop;kpop=K-pop;j pop=J-pop;jpop=J-pop;mpb=MPB;"
        "dj sets=DJ sets;idm=IDM;top 40=Top 40;hip hop=Hip hop;nu disco=Nu disco;a cappella=A cappella"_s);
    return pairs;
}

// Spellings, local names and scripts of one language.
const QHash<QString, QString>& languageNames()
{
    static const QHash<QString, QString> pairs =
        pairsOf(u"deutsch=german;deutch=german;gernan=german;francais=french;francaise=french;frances=french;"
                "franch=french;franzosich=french;portugues=portuguese;portugues do brasil=portuguese;"
                "portugues do braasil=portuguese;portugues br=portuguese;pt br=portuguese;"
                "portoguese=portuguese;portuguese brazil=portuguese;british english=english;ingles=english;"
                "angol=english;castellano=spanish;castilian=spanish;espanish=spanish;ukranian=ukrainian;"
                "turkce=turkish;turkisch=turkish;norsk=norwegian;cesky=czech;galego=galician;euskera=basque;"
                "shqip=albanian;panjabi=punjabi;bangla=bengali;sinhalese=sinhala;rus=russian;"
                "язык русскии=russian;русскии=russian;العربية=arabic;عربي=arabic;nederland=dutch;"
                "nederlandstalig=dutch;flammish=flemish;kurdi=kurdish;isizulu=zulu;"
                "schweizerdeutsch=swiss german;slovenski=slovenian;ภาษาไทย=thai;moldovian=romanian;"
                "haitian=haitian creole;creole=haitian creole;american english=english;англиискии=english;"
                "romana=romanian;francais letzebuergesch=luxembourgish;bahasa indonesia=indonesian;"
                "brasileiro=portuguese;kiswahili=swahili;jawa=javanese;romany=romani;setswana=tswana;"
                "norddeutsch=low german"_s);
    return pairs;
}

// Not a language, in the list of languages.
const QSet<QString>& notLanguages()
{
    static const QSet<QString> words =
        setOf(u"rock;global;multiculti;multilingual;indian;various;international;canadian;australian;belge;"
              "discography;only music;other;latino"_s);
    return words;
}

QString foldedLabel(const QString& label)
{
    QString out = text::key(label);
    if (out.startsWith(u"the "_s)) {
        out.remove(0, 4);
    }
    return out;
}

bool isDecade(const QString& key)
{
    static const QRegularExpression decade(u"^((19|20)?\\d0s|top 40)$"_s);
    return decade.match(key).hasMatch();
}

QString styleOf(QString key)
{
    if (key.startsWith(u"noticia"_s) || key.startsWith(u"noticiero"_s) || key.startsWith(u"informativ"_s) ||
        key.split(u' ').contains(u"noticias"_s)) {
        return u"news"_s;
    }
    for (const QString& ending : {u" en espanol"_s, u" en ingles"_s, u" en english"_s, u" en portugues"_s,
                                  u" en frances"_s, u" en italiano"_s}) {
        if (key.endsWith(ending)) {
            key.chop(ending.size());
        }
    }
    key = styleNames().value(key, key);
    for (const QString& start : {u"musica "_s, u"musique "_s, u"musik "_s}) {
        if (key.startsWith(start)) {
            key = key.mid(start.size());
            key = styleNames().value(key, key);
        }
    }
    for (const QString& end : {u" music"_s, u" musica"_s}) {
        if (key.endsWith(end) && key.size() > end.size()) {
            key.chop(end.size());
            key = styleNames().value(key, key);
        }
    }
    if (key.size() == 5 && key.startsWith(u"19"_s) && isDecade(key)) {
        key = key.mid(2);
    }
    return key;
}

bool isStyle(const QString& key, const QSet<QString>& spoken, const QSet<QString>& places)
{
    if (key.isEmpty()) {
        return false;
    }
    if (keptStyles().contains(key)) {
        return true;
    }
    if (places.contains(key) || spoken.contains(key) || languageNames().contains(key) ||
        generic().contains(key) || names().contains(key) || peoples().contains(key) ||
        key.endsWith(u" city"_s) || key.startsWith(u"ciudad "_s)) {
        return false;
    }
    const QStringList words = key.split(u' ');
    if (words.size() > 3 ||
        std::ranges::any_of(words, [](const QString& w) { return stationWords().contains(w); })) {
        return false;
    }
    if (QString(key).remove(u' ').size() <= 3) {
        return false;
    }
    return !std::ranges::any_of(key, [](QChar c) { return c.isDigit(); }) || isDecade(key);
}

QString labelFor(const QString& key)
{
    return styleLabels().value(key, convert::capitalised(key));
}

// Sorts and trims: most stations first, then by name.
QList<Group> ranked(QHash<QString, Group>&& groups, int least, int most)
{
    QList<Group> out;
    for (Group& group : groups) {
        if (group.count >= least) {
            out << std::move(group);
        }
    }
    std::ranges::sort(out, [](const Group& a, const Group& b) {
        return a.count != b.count ? a.count > b.count : a.label < b.label;
    });
    if (most >= 0 && out.size() > most) {
        out.resize(most);
    }
    return out;
}

} // namespace

QSet<QString> placeNames(const QList<cat::Facet>& countries, const QStringList& states)
{
    QSet<QString> out = regions();
    for (int t = QLocale::AnyTerritory + 1; t <= QLocale::LastTerritory; ++t) {
        const auto territory = static_cast<QLocale::Territory>(t);
        out << foldedLabel(QLocale::territoryToString(territory))
            << QLocale::territoryToCode(territory).toLower();
    }
    for (const cat::Facet& country : countries) {
        out << foldedLabel(country.label) << country.key.toLower();
    }
    for (const QByteArray& zone : QTimeZone::availableTimeZoneIds()) {
        const QString city = QString::fromLatin1(zone.mid(zone.lastIndexOf('/') + 1)).replace(u'_', u' ');
        out << text::key(city);
    }
    for (const QString& state : states) {
        out << state;
    }
    out.remove(QString());
    for (const QString& kept : keptStyles()) {
        out.remove(kept);
    }
    return out;
}

QList<Group> styles(const QList<cat::Facet>& tags, const QList<cat::Facet>& languages,
                    const QSet<QString>& places, int least, int most)
{
    QSet<QString> spoken;
    for (const cat::Facet& language : languages) {
        if (language.count >= least) {
            spoken << language.key;
        }
    }
    // One group for the spellings that differ only in their spaces ("hip hop", "hiphop"); it
    // takes the name of the spelling most stations use.
    QHash<QString, Group> groups;
    QHash<QString, QHash<QString, int>> spellings;
    for (const cat::Facet& tag : tags) {
        const QString key = styleOf(tag.key);
        if (!isStyle(key, spoken, places)) {
            continue;
        }
        const QString joined = QString(key).remove(u' ');
        Group& group = groups[joined];
        group.keys << tag.key;
        group.count += tag.count;
        spellings[joined][key] += tag.count;
    }
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        int top = -1;
        const QHash<QString, int>& seen = spellings[it.key()];
        for (auto spelling = seen.cbegin(); spelling != seen.cend(); ++spelling) {
            if (spelling.value() > top || (spelling.value() == top && spelling.key() < it->key)) {
                top = spelling.value();
                it->key = spelling.key();
            }
        }
        it->label = labelFor(it->key);
    }
    return ranked(std::move(groups), least, most);
}

bool isStationStyle(const QString& tag, const QStringList& ownPlaces)
{
    // Built once, on whichever thread asks first: C++ makes that safe.
    static const QSet<QString> places = placeNames({}, {});
    static const QSet<QString> spoken = [] {
        QSet<QString> out;
        for (int l = QLocale::AnyLanguage + 1; l <= QLocale::LastLanguage; ++l) {
            out << foldedLabel(QLocale::languageToString(static_cast<QLocale::Language>(l)));
        }
        out.remove(QString());
        return out;
    }();
    const QString key = text::key(tag);
    if (std::ranges::any_of(ownPlaces, [&key](const QString& place) { return text::key(place) == key; })) {
        return false;
    }
    return isStyle(styleOf(key), spoken, places);
}

QList<Group> languages(const QList<cat::Facet>& languages, const QSet<QString>& places, int least)
{
    QSet<QString> named;
    for (const cat::Facet& language : languages) {
        named << language.key;
    }
    QHash<QString, Group> groups;
    for (const cat::Facet& language : languages) {
        QString key = language.key;
        if (key.startsWith(u"espanol"_s) || key.startsWith(u"castellano"_s)) {
            key = u"spanish"_s;
        }
        key = languageNames().value(key, key);
        // "ingles espanol": stations in two languages, not a language of its own.
        QSet<QString> spoken;
        bool allLanguages = true;
        for (const QString& word : key.split(u' ', Qt::SkipEmptyParts)) {
            if (word == u"e"_s || word == u"y"_s || word == u"and"_s) {
                continue;
            }
            const QString name = languageNames().value(word, word);
            allLanguages = allLanguages && named.contains(name);
            spoken << name;
        }
        const bool several = allLanguages && spoken.size() > 1;
        if (key.size() <= 3 || places.contains(key) || regions().contains(key) ||
            notLanguages().contains(key) || several) {
            continue;
        }
        Group& group = groups[key];
        group.key = key;
        group.label = convert::capitalised(key);
        group.keys << language.key;
        group.count += language.count;
    }
    return ranked(std::move(groups), least, -1);
}

} // namespace radiobox::app::choice_lists
