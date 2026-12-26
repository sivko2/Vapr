#include "Language.h"

#include "Settings.h"

#include <QCoreApplication>
#include <QLocale>

// Registry value of the language (ISO 639-1 code)
static const char *const LANGUAGE_KEY = "Language";

// Folder of the translations inside the executable
static const char *const TRANSLATIONS_PATH = ":/i18n";

// Language of the texts in the source code
static const char *const SOURCE_LANGUAGE = "en";

// One language of the user interface
struct LanguageEntry
{
    // ISO 639-1 code
    const char *code_ptr;
    // Name in the language itself (UTF-8)
    const char *name_ptr;
};

// Official languages of the European Union, sorted by their own names
static const LanguageEntry LANGUAGES[] =
{
    { "bg", "Български" },
    { "cs", "Čeština" },
    { "da", "Dansk" },
    { "de", "Deutsch" },
    { "et", "Eesti" },
    { "el", "Ελληνικά" },
    { "en", "English" },
    { "es", "Español" },
    { "fr", "Français" },
    { "ga", "Gaeilge" },
    { "hr", "Hrvatski" },
    { "it", "Italiano" },
    { "lv", "Latviešu" },
    { "lt", "Lietuvių" },
    { "hu", "Magyar" },
    { "mt", "Malti" },
    { "nl", "Nederlands" },
    { "pl", "Polski" },
    { "pt", "Português" },
    { "ro", "Română" },
    { "sk", "Slovenčina" },
    { "sl", "Slovenščina" },
    { "fi", "Suomi" },
    { "sv", "Svenska" }
};

// Number of languages
static const int LANGUAGE_COUNT = static_cast<int>(sizeof(LANGUAGES) / sizeof(LANGUAGES[0]));

/*
 * Loads the stored language, or the one of Windows at the first start.
 *
 * Parameters:
 * - settings_ptr: Settings used as storage.
 * - parent_ptr: Owning QObject.
 */
Language::Language(Settings *settings_ptr, QObject *parent_ptr)
    : QObject(parent_ptr)
    , m_settings_ptr(settings_ptr)
    , m_current(-1)
{
    const QString key = QString::fromLatin1(LANGUAGE_KEY);
    m_current = indexOf(m_settings_ptr->readValue(key, QString()).toString());

    if (m_current < 0)
    {
        m_current = systemLanguage();
        m_settings_ptr->writeValue(key, code());
    }

    load();
}

/*
 * Returns: Names of the languages, each in its own language.
 */
QStringList Language::names() const
{
    QStringList list;

    for (const LanguageEntry &entry : LANGUAGES)
    {
        list.append(QString::fromUtf8(entry.name_ptr));
    }

    return list;
}

/*
 * Returns: Index of the language in use.
 */
int Language::current() const
{
    return m_current;
}

/*
 * Changes and stores the language.
 *
 * Parameters:
 * - index: Index into names.
 */
void Language::setCurrent(int index)
{
    if (index == m_current || index < 0 || index >= LANGUAGE_COUNT)
    {
        return;
    }

    m_current = index;
    m_settings_ptr->writeValue(QString::fromLatin1(LANGUAGE_KEY), code());
    load();
    emit changed();
}

/*
 * Returns: ISO 639-1 code of the language in use ("en").
 */
QString Language::code() const
{
    return QString::fromLatin1(LANGUAGES[m_current].code_ptr);
}

/*
 * Finds a language.
 *
 * Parameters:
 * - code: ISO 639-1 code.
 *
 * Returns: Index of the language or -1.
 */
int Language::indexOf(const QString &code)
{
    for (int i = 0; i < LANGUAGE_COUNT; ++i)
    {
        if (code == QLatin1String(LANGUAGES[i].code_ptr))
        {
            return i;
        }
    }

    return -1;
}

/*
 * Returns: Index of the display language of Windows, English when it is not supported.
 */
int Language::systemLanguage()
{
    // The first entry is the display language; QLocale::system().language() would be the regional format
    const QStringList languages = QLocale::system().uiLanguages();
    const QString first = languages.isEmpty() ? QString() : languages.first();
    const int index = indexOf(first.section(QLatin1Char('-'), 0, 0).toLower());

    return index >= 0 ? index : indexOf(QString::fromLatin1(SOURCE_LANGUAGE));
}

/*
 * Loads the texts of the language in use.
 */
void Language::load()
{
    QCoreApplication::removeTranslator(&m_translator);

    // Dates and numbers follow the language; the regional format of Windows is kept when it is the same language
    const QLocale locale(code());
    const QLocale system = QLocale::system();
    QLocale::setDefault(system.language() == locale.language() ? system : locale);

    // English texts are in the source code
    if (code() != QLatin1String(SOURCE_LANGUAGE)
        && m_translator.load(QStringLiteral("vapr_") + code(), QString::fromLatin1(TRANSLATIONS_PATH)))
    {
        QCoreApplication::installTranslator(&m_translator);
    }
}
