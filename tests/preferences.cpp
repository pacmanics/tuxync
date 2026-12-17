#include "../src/preferences.h"
#include <source_location>
static void require(bool valid, std::source_location where = std::source_location::current()) {
    if (!valid)
        qFatal("Preference test failed at line %u", where.line());
}
int main() {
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
