#include <QFile>
#include <QRegularExpression>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

/// Release and store text never speaks of accounts, licences, paid editions, trials, checkout or
/// activation, and never uses the long dashes.
const QRegularExpression kForbidden(
    u"[\\x{2013}\\x{2014}]|licen[cs]\\w*|\\baccounts?\\b|checkout|evaluation|\\btrials?\\b|supporters?|"
    u"\\bpro\\b|activat\\w*|purchase|subscription"_s,
    QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);

/// Store text stays away from the technology underneath.
const QRegularExpression kTechnology(u"\\b(lib)?mpv\\b|\\bffmpeg\\b|\\bQt\\b|radio-browser"_s,
                                     QRegularExpression::CaseInsensitiveOption);

QString read(const char* path)
{
    QFile file(QString::fromUtf8(path));
    return file.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(file.readAll()) : QString();
}

QString version()
{
    return QString::fromLatin1(RADIOBIRD_VERSION);
}

/// The text people see in the store: names, summaries, paragraphs, list items, keywords,
/// captions; not the licence tags.
QString metainfoText()
{
    static const QRegularExpression kText(
        u"<(name|summary|p|li|keyword|caption)\\b[^>]*>([\\s\\S]*?)</\\1>"_s);
    QString text;
    auto it = kText.globalMatch(read(RADIOBIRD_METAINFO_PATH));
    while (it.hasNext()) {
        text += it.next().captured(2) + u'\n';
    }
    return text;
}

} // namespace

class TestChangelog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void changelogHasThisVersion()
    {
        const QString text = read(RADIOBIRD_CHANGELOG_PATH);
        QVERIFY(!text.isEmpty());
        const QRegularExpression heading(u"^## \\["_s + QRegularExpression::escape(version()) +
                                             u"\\] - (\\d{4}-\\d{2}-\\d{2}|unreleased)$"_s,
                                         QRegularExpression::MultilineOption);
        QVERIFY2(heading.match(text).hasMatch(), "CHANGELOG.md has no heading for the project version");
    }

    void metainfoListsThisVersion()
    {
        const QString text = read(RADIOBIRD_METAINFO_PATH);
        QVERIFY(!text.isEmpty());
        QVERIFY2(text.contains(u"<release version=\""_s + version() + u'"'),
                 "the metainfo has no release entry for the project version");
    }

    void changelogFollowsTheTextPolicy()
    {
        const QRegularExpressionMatch m = kForbidden.match(read(RADIOBIRD_CHANGELOG_PATH));
        QVERIFY2(!m.hasMatch(), qPrintable(u"CHANGELOG.md says: "_s + m.captured(0)));
    }

    void readmeFollowsTheTextPolicy()
    {
        // The README names the program's licence in its last section; nothing else of the kind.
        QString text = read(RADIOBIRD_README_PATH);
        QVERIFY(!text.isEmpty());
        text.remove(QRegularExpression(u"^## Licen[cs]e[\\s\\S]*"_s, QRegularExpression::MultilineOption));
        const QRegularExpressionMatch m = kForbidden.match(text);
        QVERIFY2(!m.hasMatch(), qPrintable(u"README.md says: "_s + m.captured(0)));
    }

    void storeTextFollowsTheTextPolicy()
    {
        const QString store = metainfoText() + read(RADIOBIRD_DESKTOP_PATH);
        QVERIFY(store.contains(u"Radiobird"_s));
        const QRegularExpressionMatch m = kForbidden.match(store);
        QVERIFY2(!m.hasMatch(), qPrintable(u"store text says: "_s + m.captured(0)));
        const QRegularExpressionMatch tech = kTechnology.match(store);
        QVERIFY2(!tech.hasMatch(), qPrintable(u"store text names: "_s + tech.captured(0)));
    }
};

QTEST_GUILESS_MAIN(TestChangelog)
#include "tst_changelog.moc"
