#include "../src/preferences.h"
#include "../src/autostart.h"
#include <source_location>
static void require(bool valid, std::source_location where = std::source_location::current()) {
    if (!valid)
        qFatal("Preference test failed at line %u", where.line());
}
static void checkAutostart() {
    QTemporaryDir home;
    require(home.isValid());
    require(qputenv("XDG_CONFIG_HOME", home.path().toUtf8()));
    require(Autostart::path() == home.filePath("autostart/tuxync.desktop"));
    const auto target = home.filePath("Tuxync 100%.AppImage");
    require(!Autostart::setEnabled(target, true));
    require(QFile::link("/bin/true", target));
    require(Autostart::setEnabled(target, true));
    require(Autostart::enabled(target));
    require(!Autostart::enabled("/bin/true"));
    QFile entry(Autostart::path());
    require(entry.open(QIODevice::ReadWrite));
    auto original = entry.readAll();
    require(original.contains("Tuxync 100%%.AppImage") && !original.contains(" --service\n"));
    require(entry.write("Hidden=true\n") > 0);
    entry.close();
    Autostart::migrate(target);
    require(!Autostart::enabled(target));
    require(Autostart::setEnabled(target, true));
    require(entry.open(QIODevice::WriteOnly));
    require(entry.write(original.replace("enabled=true", "enabled=false")) > 0);
    entry.close();
    Autostart::migrate(target);
    require(!Autostart::enabled(target));
    require(Autostart::setEnabled(target, true));
    require(QFile::remove(target));
    require(!Autostart::enabled(target));
    require(Autostart::setEnabled(target, false));
    require(!entry.exists());
    require(entry.open(QIODevice::WriteOnly));
    require(entry.write("[Desktop Entry]\nType=Application\nName=Tuxync\n"
                        "Exec=\"/old path/Tuxync.AppImage\" --service\n") > 0);
    entry.close();
    require(QFile::link("/bin/true", target));
    Autostart::migrate(target);
    require(Autostart::enabled(target));
}

int main() {
    checkAutostart();
    using namespace Preferences;
    QJsonObject local{{"escape", 2},   {"port", 65000},  {"destination", "private"},
                      {"files", true}, {"client", true}, {"peers", QJsonObject{{"private", true}}}};
    auto bytes = encodeBackup(local);
    auto imported = decodeBackup(bytes);
    require(imported && *imported == portable(local) && !bytes.contains("private") &&
            !bytes.contains("files") && !bytes.contains("client"));
    require(preview(*imported).contains("F2") && preview(*imported).contains("65000"));
    auto defaults = portable({});
    require(defaults["escape"] == 12 && defaults["port"] == 0 && defaults["resistance"] == 2 &&
            defaults["margin"] == 0);
    require(decodeBackup(encodeBackup({})) == defaults);
    require(!decodeBackup(bytes + QByteArray(fileLimit, ' ')) && !decodeBackup("not json"));
    auto invalid = [&](QString key, QJsonValue value) {
        auto doc = QJsonDocument::fromJson(bytes).object();
        auto settings = doc["preferences"].toObject();
        settings[key] = value;
        doc["preferences"] = settings;
        require(!decodeBackup(QJsonDocument(doc).toJson()));
    };
    invalid("escape", 13);
    invalid("port", 80);
    invalid("port", "24830");
    invalid("discoveryPort", 65536);
    invalid("margin", -1);
    invalid("resistance", 1.5);
    invalid("files", true);
    invalid("escape", QJsonValue::Undefined);
}
