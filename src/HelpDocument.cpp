#include "HelpDocument.h"

#include <QColor>
#include <QFile>
#include <QRegularExpression>

// Built-in help text (English)
static const char *const HELP_PATH = ":/qt/qml/Vapr/resources/help/help.html";

// Built-in help text of another language (%1 = ISO 639-1 code)
static const char *const TRANSLATED_HELP_PATH = ":/qt/qml/Vapr/resources/help/help_%1.html";

/*
 * Creates the help document.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
HelpDocument::HelpDocument(QObject *parent_ptr)
    : QObject(parent_ptr)
{
    setLanguage(QString());
}

/*
 * Loads the help text of a language, the English one when there is none.
 *
 * Parameters:
 * - language: ISO 639-1 code.
 */
void HelpDocument::setLanguage(const QString &language)
{
    const QString translated = QString::fromLatin1(TRANSLATED_HELP_PATH).arg(language);
    QFile file(QFile::exists(translated) ? translated : QString::fromLatin1(HELP_PATH));
    m_source.clear();

    if (file.open(QIODevice::ReadOnly))
    {
        m_source = QString::fromUtf8(file.readAll());
    }

    // Only the <body> is used when present
    const qsizetype bodyStart = m_source.indexOf(QStringLiteral("<body"), 0, Qt::CaseInsensitive);

    if (bodyStart >= 0)
    {
        const qsizetype contentStart = m_source.indexOf(QLatin1Char('>'), bodyStart) + 1;
        const qsizetype bodyEnd = m_source.indexOf(QStringLiteral("</body>"), contentStart, Qt::CaseInsensitive);
        m_source = m_source.mid(contentStart, bodyEnd < 0 ? -1 : bodyEnd - contentStart);
    }
}

/*
 * Builds the sections for the help window.
 *
 * Parameters:
 * - colors: Theme colours by placeholder name (e.g. {"accent": "#00897b"}).
 *
 * Returns: List of {title, blocks: [{type, ...}]} maps.
 */
QVariantList HelpDocument::sections(const QVariantMap &colors) const
{
    QString html = m_source;

    for (auto it = colors.constBegin(); it != colors.constEnd(); ++it)
    {
        const QColor color = it.value().value<QColor>();
        const QString value = color.isValid() ? color.name(QColor::HexRgb) : it.value().toString();
        html.replace(QStringLiteral("{{%1}}").arg(it.key()), value);
    }

    static const QRegularExpression heading(QStringLiteral("<h2[^>]*>(.*?)</h2>"),
                                            QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    QVariantList result;
    QRegularExpressionMatchIterator it = heading.globalMatch(html);
    QString title;
    qsizetype bodyStart = -1;

    while (it.hasNext())
    {
        const QRegularExpressionMatch match = it.next();

        if (bodyStart >= 0)
        {
            result.append(QVariantMap { { QStringLiteral("title"), title },
                                        { QStringLiteral("blocks"), parseBlocks(html.mid(bodyStart, match.capturedStart() - bodyStart)) } });
        }

        title = plainText(match.captured(1));
        bodyStart = match.capturedEnd();
    }

    if (bodyStart >= 0)
    {
        result.append(QVariantMap { { QStringLiteral("title"), title },
                                    { QStringLiteral("blocks"), parseBlocks(html.mid(bodyStart)) } });
    }

    return result;
}

/*
 * Splits the body of a section into blocks.
 *
 * Parameters:
 * - html: Section body.
 *
 * Returns: List of block maps.
 */
QVariantList HelpDocument::parseBlocks(const QString &html)
{
    static const QRegularExpression special(
        QStringLiteral("<div\\s+class=\"(callout\\s+(tip|note|ok)|cards|defs|trust)\"([^>]*)>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression levelAttribute(QStringLiteral("level=\"([^\"]*)\""));
    static const QRegularExpression card(
        QStringLiteral("<div\\s+class=\"card\"[^>]*>(.*?)</div>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression cardTitle(
        QStringLiteral("<h3[^>]*>(.*?)</h3>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression definition(
        QStringLiteral("<dt[^>]*>(.*?)</dt>\\s*<dd[^>]*>(.*?)</dd>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);

    QVariantList blocks;
    qsizetype position = 0;

    // Appends ordinary HTML when it contains more than whitespace
    auto appendHtml = [&blocks](const QString &fragment)
    {
        if (!plainText(fragment).isEmpty())
        {
            blocks.append(QVariantMap { { QStringLiteral("type"), QStringLiteral("html") },
                                        { QStringLiteral("html"), fragment.trimmed() } });
        }
    };

    while (position < html.size())
    {
        const QRegularExpressionMatch match = special.match(html, position);

        if (!match.hasMatch())
        {
            appendHtml(html.mid(position));

            break;
        }

        appendHtml(html.mid(position, match.capturedStart() - position));
        const qsizetype close = matchingClose(html, match.capturedEnd());
        const qsizetype innerEnd = close < 0 ? html.size() : close;
        const QString inner = html.mid(match.capturedEnd(), innerEnd - match.capturedEnd()).trimmed();
        const QString kind = match.captured(1).toLower();
        QVariantMap block;

        if (kind.startsWith(QLatin1String("callout")))
        {
            block[QStringLiteral("type")] = QStringLiteral("callout");
            block[QStringLiteral("variant")] = match.captured(2).toLower();
            block[QStringLiteral("html")] = inner;
        }
        else if (kind == QLatin1String("cards"))
        {
            QVariantList items;
            QRegularExpressionMatchIterator cards = card.globalMatch(inner);

            while (cards.hasNext())
            {
                const QString content = cards.next().captured(1);
                const QRegularExpressionMatch titleMatch = cardTitle.match(content);
                QString body = content;

                if (titleMatch.hasMatch())
                {
                    body.remove(titleMatch.capturedStart(), titleMatch.capturedLength());
                }

                items.append(QVariantMap { { QStringLiteral("title"), titleMatch.hasMatch() ? plainText(titleMatch.captured(1)) : QString() },
                                           { QStringLiteral("html"), body.trimmed() } });
            }

            block[QStringLiteral("type")] = QStringLiteral("cards");
            block[QStringLiteral("items")] = items;
        }
        else if (kind == QLatin1String("defs"))
        {
            QVariantList items;
            QRegularExpressionMatchIterator rows = definition.globalMatch(inner);

            while (rows.hasNext())
            {
                const QRegularExpressionMatch row = rows.next();
                items.append(QVariantMap { { QStringLiteral("term"), plainText(row.captured(1)) },
                                           { QStringLiteral("html"), row.captured(2).trimmed() } });
            }

            block[QStringLiteral("type")] = QStringLiteral("defs");
            block[QStringLiteral("items")] = items;
        }
        else
        {
            const QRegularExpressionMatch level = levelAttribute.match(match.captured(3));
            block[QStringLiteral("type")] = QStringLiteral("trust");
            block[QStringLiteral("level")] = level.hasMatch() ? level.captured(1).toLower() : QStringLiteral("medium");
            block[QStringLiteral("html")] = inner;
        }

        blocks.append(block);
        position = close < 0 ? html.size() : close + 6;
    }

    return blocks;
}

/*
 * Finds the end of a <div> element, honouring nested divs.
 *
 * Parameters:
 * - html: Document.
 * - openEnd: Position just after the opening tag.
 *
 * Returns: Position of the matching "</div>" or -1.
 */
qsizetype HelpDocument::matchingClose(const QString &html, qsizetype openEnd)
{
    int depth = 1;
    qsizetype position = openEnd;

    while (position < html.size())
    {
        const qsizetype nextOpen = html.indexOf(QStringLiteral("<div"), position, Qt::CaseInsensitive);
        const qsizetype nextClose = html.indexOf(QStringLiteral("</div>"), position, Qt::CaseInsensitive);

        if (nextClose < 0)
        {
            return -1;
        }

        if (nextOpen >= 0 && nextOpen < nextClose)
        {
            ++depth;
            position = nextOpen + 4;

            continue;
        }

        --depth;

        if (depth == 0)
        {
            return nextClose;
        }

        position = nextClose + 6;
    }

    return -1;
}

/*
 * Returns: Text with tags removed and whitespace simplified.
 *
 * Parameters:
 * - html: Markup.
 */
QString HelpDocument::plainText(const QString &html)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    QString text = html;
    text.remove(tags);
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"))
        .replace(QStringLiteral("&lt;"), QStringLiteral("<"))
        .replace(QStringLiteral("&gt;"), QStringLiteral(">"))
        .replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));

    return text.simplified();
}
