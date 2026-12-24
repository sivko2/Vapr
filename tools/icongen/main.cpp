#include <QBuffer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
#include <QtEndian>

#include <cstdio>

// Icon sizes written into the .ico file
static const int ICON_SIZES[] = { 16, 20, 24, 32, 40, 48, 64, 128, 256 };

/*
 * Renders an SVG into a square ARGB image.
 *
 * Parameters:
 * - renderer: Loaded SVG.
 * - size: Edge length in pixels.
 * - background: Fill colour (transparent for icons).
 *
 * Returns: Rendered image.
 */
static QImage render(QSvgRenderer &renderer, int size, const QColor &background)
{
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(background);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.end();

    return image.convertToFormat(QImage::Format_ARGB32);
}

/*
 * Writes a multi-size .ico file with PNG compressed entries.
 *
 * Parameters:
 * - renderer: Loaded SVG.
 * - path: Output file.
 *
 * Returns: True on success.
 */
static bool writeIco(QSvgRenderer &renderer, const QString &path)
{
    QList<QByteArray> pngs;

    for (int size : ICON_SIZES)
    {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        render(renderer, size, Qt::transparent).save(&buffer, "PNG");
        pngs.append(png);
    }

    QByteArray ico;
    auto put16 = [&ico](quint16 value)
    {
        char bytes[2];
        qToLittleEndian(value, bytes);
        ico.append(bytes, 2);
    };
    auto put32 = [&ico](quint32 value)
    {
        char bytes[4];
        qToLittleEndian(value, bytes);
        ico.append(bytes, 4);
    };

    const int count = static_cast<int>(pngs.size());
    put16(0);
    put16(1);
    put16(static_cast<quint16>(count));
    quint32 offset = 6 + 16 * count;

    for (int i = 0; i < count; ++i)
    {
        const int size = ICON_SIZES[i];
        ico.append(static_cast<char>(size >= 256 ? 0 : size));
        ico.append(static_cast<char>(size >= 256 ? 0 : size));
        ico.append('\0');
        ico.append('\0');
        put16(1);
        put16(32);
        put32(static_cast<quint32>(pngs.at(i).size()));
        put32(offset);
        offset += static_cast<quint32>(pngs.at(i).size());
    }

    for (const QByteArray &png : pngs)
    {
        ico.append(png);
    }

    QFile file(path);

    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }

    return file.write(ico) == ico.size();
}

/*
 * Generates the Windows icon and installer bitmaps from the Vapr SVG.
 *
 * Parameters:
 * - argc: Number of arguments.
 * - argv_ptr_ptr: icongen <vapr.svg> <out.ico> <installer-dir>
 *
 * Returns: 0 on success.
 */
int main(int argc, char **argv_ptr_ptr)
{
    QGuiApplication app(argc, argv_ptr_ptr);

    if (argc < 4)
    {
        std::fprintf(stderr, "usage: icongen <vapr.svg> <out.ico> <installer-dir>\n");

        return 2;
    }

    QSvgRenderer renderer(QString::fromLocal8Bit(argv_ptr_ptr[1]));

    if (!renderer.isValid())
    {
        std::fprintf(stderr, "invalid svg\n");

        return 1;
    }

    if (!writeIco(renderer, QString::fromLocal8Bit(argv_ptr_ptr[2])))
    {
        std::fprintf(stderr, "cannot write ico\n");

        return 1;
    }

    // Inno Setup small wizard images (100 % and 200 % scaling)
    const QString dir = QString::fromLocal8Bit(argv_ptr_ptr[3]);
    const struct { int width; int height; const char *name; } images[] =
    {
        { 55, 58, "wizard-small-100.bmp" },
        { 110, 116, "wizard-small-200.bmp" }
    };

    for (const auto &image : images)
    {
        QImage canvas(image.width, image.height, QImage::Format_RGB32);
        canvas.fill(Qt::white);
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::Antialiasing);
        const int edge = qMin(image.width, image.height);
        renderer.render(&painter, QRectF((image.width - edge) / 2.0, (image.height - edge) / 2.0, edge, edge));
        painter.end();
        canvas.save(dir + QLatin1Char('/') + QString::fromLatin1(image.name), "BMP");
    }

    return 0;
}
