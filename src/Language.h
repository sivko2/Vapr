#pragma once

#include <QObject>
#include <QStringList>
#include <QTranslator>

class Settings;

// Language of the user interface: one of the 24 official languages of the
// European Union. The first start takes the display language of Windows (English
// when it is not one of them) and stores it; after that the stored one is used.
// A change is applied at once. Web pages never learn it: they always see en-US,
// like in every other Vapr (resources/engine/shield.js).
class Language : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList names READ names CONSTANT)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY changed)
    Q_PROPERTY(QString code READ code NOTIFY changed)

public:
    /*
     * Loads the stored language, or the one of Windows at the first start.
     *
     * Parameters:
     * - settings_ptr: Settings used as storage.
     * - parent_ptr: Owning QObject.
     */
    explicit Language(Settings *settings_ptr, QObject *parent_ptr = nullptr);

    /*
     * Returns: Names of the languages, each in its own language.
     */
    QStringList names() const;

    /*
     * Returns: Index of the language in use.
     */
    int current() const;

    /*
     * Changes and stores the language.
     *
     * Parameters:
     * - index: Index into names.
     */
    void setCurrent(int index);

    /*
     * Returns: ISO 639-1 code of the language in use ("en").
     */
    QString code() const;

signals:
    // Emitted after the texts of the new language were loaded
    void changed();

private:
    /*
     * Finds a language.
     *
     * Parameters:
     * - code: ISO 639-1 code.
     *
     * Returns: Index of the language or -1.
     */
    static int indexOf(const QString &code);

    /*
     * Returns: Index of the display language of Windows, English when it is not supported.
     */
    static int systemLanguage();

    /*
     * Loads the texts of the language in use.
     */
    void load();

    // Settings used as storage
    Settings *m_settings_ptr;
    // Texts of the language in use
    QTranslator m_translator;
    // Index of the language in use
    int m_current;
};
