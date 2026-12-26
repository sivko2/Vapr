#pragma once

#include <QObject>
#include <QString>

// Product, version and copyright information shown in the user interface.
// The version has the form v[MAJOR].[MINOR]-b[BUILDRUN].
class AppInfo : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString productName READ productName CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString fullTitle READ fullTitle CONSTANT)
    Q_PROPERTY(QString company READ company CONSTANT)
    Q_PROPERTY(QString copyright READ copyright NOTIFY textsChanged)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString tagline READ tagline NOTIFY textsChanged)
    Q_PROPERTY(int buildRun READ buildRun CONSTANT)

public:
    /*
     * Creates the information object.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit AppInfo(QObject *parent_ptr = nullptr);

    /*
     * Returns: Short application name ("Vapr").
     */
    QString name() const;

    /*
     * Returns: Product name ("Vapr - Private Browser").
     */
    QString productName() const;

    /*
     * Returns: Version text "[MAJOR].[MINOR]-b[BUILDRUN]".
     */
    QString version() const;

    /*
     * Returns: Title "Vapr - Private Browser v[MAJOR].[MINOR]-b[BUILDRUN]".
     */
    QString fullTitle() const;

    /*
     * Returns: Company name.
     */
    QString company() const;

    /*
     * Returns: Copyright line.
     */
    QString copyright() const;

    /*
     * Returns: Version of the Qt run-time.
     */
    QString qtVersion() const;

    /*
     * Returns: Meaning of the name Vapr.
     */
    QString tagline() const;

    /*
     * Returns: Build run number.
     */
    int buildRun() const;

    /*
     * Announces the texts again after the language changed.
     */
    void retranslate();

signals:
    // Emitted when the language of the texts changes
    void textsChanged();
};
