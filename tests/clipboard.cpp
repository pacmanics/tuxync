#include <QBuffer>
#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrl>
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    auto clipboard = app.clipboard();
    if (argc == 1) {
        auto bytes = clipboard->text().toUtf8();
        fwrite(bytes.data(), 1, bytes.size(), stdout);
        return 0;
    }
    if (QByteArray(argv[1]) == "--urls") {
        auto data = clipboard->mimeData();
        if (data)
            for (const auto &url : data->urls())
                puts(url.toLocalFile().toUtf8().constData());
        return 0;
    }
    if (QByteArray(argv[1]) == "--digest" && argc == 3) {
        auto mime = clipboard->mimeData();
        auto bytes = mime ? mime->data(argv[2]) : QByteArray();
        if (!bytes.isEmpty())
            puts(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().constData());
        return 0;
    }
    if (QByteArray(argv[1]) == "--screenshot") {
        QImage image(1920, 1080, QImage::Format_RGB32);
        image.fill(QColor("#256469"));
        clipboard->setImage(image);
    } else if (QByteArray(argv[1]) == "--rich") {
        QImage image(640, 480, QImage::Format_RGB32);
        QRandomGenerator random(42);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                image.setPixel(x, y, random.generate() | 0xff000000);
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG") || buffer.size() < 80000)
            return 1;
        auto data = new QMimeData;
        data->setData("image/png", buffer.data());
        data->setHtml("<b>test</b>");
        data->setText(QString(150000, 'a'));
        clipboard->setMimeData(data);
    } else if (QByteArray(argv[1]) == "--too-large") {
        clipboard->setText(QString(8 * 1024 * 1024 + 1, 'b'));
    } else if (QByteArray(argv[1]) == "--file" && argc == 3) {
        auto data = new QMimeData;
        data->setUrls({QUrl::fromLocalFile(argv[2])});
        data->setData("x-special/gnome-copied-files",
                      "copy\n" + QUrl::fromLocalFile(argv[2]).toEncoded());
        data->setText("private-file-selection");
        clipboard->setMimeData(data);
    } else
        clipboard->setText(argv[1]);
    QTimer::singleShot(10000, &app, &QCoreApplication::quit);
    return app.exec();
}
