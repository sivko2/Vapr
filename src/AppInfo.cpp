#include "AppInfo.h"

#include "vapr_buildrun.h"

#include <QDate>

/*
 * Creates the information object.
 *
 * Parameters:
 * - parent_ptr: Owning QObject.
 */
AppInfo::AppInfo(QObject *parent_ptr)
    : QObject(parent_ptr)
{
}

/*
 * Returns: Short application name ("Vapr").
 */
QString AppInfo::name() const
{
    return QStringLiteral("Vapr");
}

/*
 * Returns: Product name ("Vapr - Private Browser").
 */
QString AppInfo::productName() const
{
    return QStringLiteral("Vapr - Private Browser");
}

/*
 * Returns: Version text "[MAJOR].[MINOR]-b[BUILDRUN]".
 */
QString AppInfo::version() const
{
    return QStringLiteral("%1.%2-b%3").arg(VAPR_VERSION_MAJOR).arg(VAPR_VERSION_MINOR).arg(VAPR_BUILDRUN);
}

/*
 * Returns: Title "Vapr - Private Browser v[MAJOR].[MINOR]-b[BUILDRUN]".
 */
QString AppInfo::fullTitle() const
{
    return productName() + QStringLiteral(" v") + version();
}

/*
 * Returns: Company name.
 */
QString AppInfo::company() const
{
    return QStringLiteral("Pronic Apps, Roman Verhovšek s.p.");
}

/*
 * Returns: Copyright line.
 */
QString AppInfo::copyright() const
{
    // The company name ends with a full stop
    return tr("Copyright © %1 %2 All rights reserved.").arg(QDate::currentDate().year()).arg(company());
}

/*
 * Returns: Version of the Qt run-time.
 */
QString AppInfo::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

/*
 * Returns: Meaning of the name Vapr.
 */
QString AppInfo::tagline() const
{
    return tr("Everything disappears the moment you close it.");
}

/*
 * Announces the texts again after the language changed.
 */
void AppInfo::retranslate()
{
    emit textsChanged();
}

/*
 * Returns: Build run number.
 */
int AppInfo::buildRun() const
{
    return VAPR_BUILDRUN;
}
