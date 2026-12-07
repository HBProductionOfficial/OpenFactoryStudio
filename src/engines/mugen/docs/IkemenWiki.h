#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

class QNetworkAccessManager;

namespace OFS::Mugen {

// Pages are fetched when first opened and kept in the user's data folder. Only the Ikemen GO wiki is fetched.
class IkemenWiki : public QObject
{
    Q_OBJECT

public:
    struct Section
    {
        QString title;
        QString html; // rebuilt from the Markdown with text tags only
        QString summary;
        bool pending = false;
        QString error;
    };

    static IkemenWiki& instance();
    void setCacheFolder(const QString& folder) { m_cacheFolder = folder; }

    // Without a saved copy of the page, `fetch` starts getting it and the section comes back pending.
    Section section(const QString& docUrl, bool fetch);

    // False for anything outside Ikemen GO's wiki.
    static bool parseUrl(const QString& docUrl, QString* page, QString* anchor);
    // The entry under the heading that holds <a name="anchor">, up to the next heading of the same level or higher.
    static Section extract(const QString& markdown, const QString& anchor);

private:
    explicit IkemenWiki(QObject* parent = nullptr);
    QString cacheFile(const QString& page) const;
    void fetch(const QString& page);

    QNetworkAccessManager* m_network = nullptr;
    QString m_cacheFolder;
    QSet<QString> m_fetching;
    QHash<QString, QString> m_errors;
};

} // namespace OFS::Mugen
