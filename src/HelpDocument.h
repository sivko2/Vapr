#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

// Loads the built-in help text (resources/help/help.html and
// its translations help_xx.html, compiled into the
// executable, never loaded from the web) and splits it for the help window:
// one section per <h2> heading, and inside every section a list of blocks.
// Ordinary HTML becomes "html" blocks (rich text); the special blocks
// <div class="callout tip|note|ok">, <div class="cards">, <div class="defs">
// and <div class="trust" level="..."> become styled components. Colour
// placeholders {{name}} are replaced with the colours of the current theme.
class HelpDocument : public QObject
{
    Q_OBJECT

public:
    /*
     * Creates the help document.
     *
     * Parameters:
     * - parent_ptr: Owning QObject.
     */
    explicit HelpDocument(QObject *parent_ptr = nullptr);

    /*
     * Loads the help text of a language, the English one when there is none.
     *
     * Parameters:
     * - language: ISO 639-1 code.
     */
    void setLanguage(const QString &language);

    /*
     * Builds the sections for the help window.
     *
     * Parameters:
     * - colors: Theme colours by placeholder name (e.g. {"accent": "#00897b"}).
     *
     * Returns: List of {title, blocks: [{type, ...}]} maps.
     */
    Q_INVOKABLE QVariantList sections(const QVariantMap &colors) const;

private:
    /*
     * Splits the body of a section into blocks.
     *
     * Parameters:
     * - html: Section body.
     *
     * Returns: List of block maps.
     */
    static QVariantList parseBlocks(const QString &html);

    /*
     * Finds the end of a <div> element, honouring nested divs.
     *
     * Parameters:
     * - html: Document.
     * - openEnd: Position just after the opening tag.
     *
     * Returns: Position of the matching "</div>" or -1.
     */
    static qsizetype matchingClose(const QString &html, qsizetype openEnd);

    /*
     * Returns: Text with tags removed and whitespace simplified.
     *
     * Parameters:
     * - html: Markup.
     */
    static QString plainText(const QString &html);

    // Help text with placeholders
    QString m_source;
};
