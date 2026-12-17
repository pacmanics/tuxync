#include "../src/fileclipboard.h"
#include <cstdlib>

static void require(bool ok) {
    if (!ok)
        std::abort();
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QMimeData data;
    data.setUrls({QUrl("https://example.invalid/a")});
    require(FileClipboard::selection(&data).isEmpty());
    data.setUrls({QUrl("file://remote/a")});
    require(FileClipboard::selection(&data).isEmpty());
    data.setUrls({QUrl("file:///example/a%20b")});
    require(FileClipboard::selection(&data) == QStringList{"/example/a b"});
    data.setData("application/x-kde-cutselection", "1");
    require(FileClipboard::selection(&data).isEmpty());
    data.clear();
    data.setData("x-special/gnome-copied-files", "cut\nfile:///example/a");
    require(FileClipboard::selection(&data).isEmpty());

    data.clear();
    const auto copied = QByteArray("copy\nfile:///example/a");
    data.setData("x-special/gnome-copied-files", copied + '\0');
    require(FileClipboard::selection(&data) == QStringList{"/example/a"});
    data.setData("x-special/mate-copied-files", "cut\nfile:///example/a");
    require(FileClipboard::selection(&data).isEmpty());
    data.setData("x-special/mate-copied-files", copied);
    require(FileClipboard::selection(&data) == QStringList{"/example/a"});
    data.setData("x-special/gnome-copied-files", copied + '\0' + "suffix");
    require(FileClipboard::selection(&data).isEmpty());
    data.clear();
    data.setData("x-special/mate-copied-files", copied);
    require(FileClipboard::selection(&data) == QStringList{"/example/a"});

    QTemporaryDir root;
    require(root.isValid());
    QDir dir(root.path());
    FileClipboard batch;
    require(!batch.begin("one", dir, 0));
    require(batch.begin("one", dir, 10001));
    require(!batch.begin("one", dir, 10000));
    batch.reset();
    require(batch.begin("one", dir, 2));
    require(!batch.begin("two", dir, 2));
    require(!batch.begin("one", dir, 1));
    auto path = batch.directory();
    bool published = false;
    QFile file(path + "/first");
    require(file.open(QIODevice::WriteOnly));
    file.close();
    require(batch.commit(file.fileName(), published) && !published);
    require(batch.begin("one", dir, 1));
    app.clipboard()->setText("newer selection");
    batch.clipboardChanged();
    file.setFileName(path + "/second");
    require(file.open(QIODevice::WriteOnly));
    file.close();
    require(batch.commit(file.fileName(), published) && !published);
    require(app.clipboard()->text() == "newer selection");
    require(!batch.begin("one", dir, 1, "../invalid"));
    require(batch.begin("one", dir, 1, "folder"));
    require(!batch.begin("one", dir, 1, "other"));
    require(!batch.begin("one", dir, 1));
    QDir stage(batch.directory());
    require(stage.mkdir("folder"));
    // A folder appearing after the initial collision check must survive.
    require(dir.mkdir("folder"));
    require(!batch.commit(stage.filePath("folder"), published));
    batch.reset();
    require(dir.exists("folder") && !stage.exists());
    require(dir.entryList({"Copy-*"}, QDir::Dirs).size() == 1);
}
