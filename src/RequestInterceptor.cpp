#include "RequestInterceptor.h"

#include "EventLog.h"
#include "RequestFilter.h"
#include "Settings.h"

#include <QDateTime>
#include <QRandomGenerator>
#include <QUrl>

/*
 * Returns: Random decimal digits.
 *
 * Parameters:
 * - count: Number of digits.
 */
static QByteArray randomDigits(int count)
{
    QByteArray digits;
    digits.reserve(count);

    for (int i = 0; i < count; ++i)
    {
        digits.append(static_cast<char>('0' + QRandomGenerator::system()->bounded(10)));
    }

    return digits;
}

/*
 * Creates the policy.
 *
 * Parameters:
 * - settings_ptr: User settings (decoy cookies).
 * - filter_ptr: Request filter.
 * - log_ptr: Event log.
 * - parent_ptr: Owning QObject.
 */
RequestInterceptor::RequestInterceptor(Settings *settings_ptr, RequestFilter *filter_ptr, EventLog *log_ptr, QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_settings_ptr(settings_ptr)
    , m_filter_ptr(filter_ptr)
    , m_log_ptr(log_ptr)
{
}

/*
 * Decides what happens to a request before it is sent.
 *
 * Parameters:
 * - url: Address of the request.
 * - mainFrame: True for a page load.
 *
 * Returns: The decision.
 */
RequestDecision RequestInterceptor::decide(const QString &url, bool mainFrame)
{
    RequestDecision decision;
    const QUrl address(url);
    const QString scheme = address.scheme().toLower();
    const QString host = address.host().toLower();

    // Secure connections only: page loads are upgraded, insecure sub-resources dropped
    if (scheme == QLatin1String("http") || scheme == QLatin1String("ws"))
    {
        if (mainFrame)
        {
            QUrl secure = address;
            secure.setScheme(QStringLiteral("https"));

            if (secure.port() == 80)
            {
                secure.setPort(-1);
            }

            decision.action = RequestAction::Redirect;
            decision.redirect = secure.toString(QUrl::FullyEncoded);
            m_log_ptr->append(QStringLiteral("insecure"), host, tr("Page load upgraded to HTTPS"));
        }
        else
        {
            decision.action = RequestAction::Block;
            m_log_ptr->append(QStringLiteral("insecure"), host, tr("Insecure (HTTP) sub-resource blocked"));
        }

        return decision;
    }

    // Internal schemes (data:, blob:, about:) never reach the network
    if (scheme != QLatin1String("https") && scheme != QLatin1String("wss"))
    {
        return decision;
    }

    const FilterVerdict verdict = m_filter_ptr->classify(host, m_settings_ptr->useDecoys());

    if (verdict.block)
    {
        decision.action = RequestAction::Block;
        m_log_ptr->append(QStringLiteral("blocked"), host, tr("%1 (rule %2), stopped in the browser").arg(verdict.category, verdict.rule));

        return decision;
    }

    if (verdict.decoy)
    {
        decision.decoy = true;
        m_log_ptr->append(QStringLiteral("decoy"), host, tr("Decoy cookies sent to tracker"));
    }

    return decision;
}

/*
 * Returns: A fresh, uncorrelatable decoy cookie header in common analytics formats.
 */
QByteArray RequestInterceptor::decoyCookie()
{
    const QByteArray now = QByteArray::number(QDateTime::currentSecsSinceEpoch());

    return "_ga=GA1.1." + randomDigits(10) + "." + now + "; _gid=GA1.1." + randomDigits(10) + "." + now +
           "; _fbp=fb.1." + now + randomDigits(3) + "." + randomDigits(10) + "; uid=" + randomDigits(16);
}

/*
 * Returns: Fresh decoy cookies in Set-Cookie form, one per entry.
 */
QList<QByteArray> RequestInterceptor::decoySetCookies()
{
    QList<QByteArray> cookies;
    const QList<QByteArray> pairs = decoyCookie().split(';');

    for (const QByteArray &pair : pairs)
    {
        cookies.append(pair.trimmed() + "; Path=/; Secure");
    }

    return cookies;
}
