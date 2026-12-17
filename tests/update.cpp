#include "../src/update.h"
#include <source_location>
static void require(bool valid, std::source_location loc = std::source_location::current()) {
    if (!valid)
        qFatal("Update check failed at %u", loc.line());
}
int main() {
    using namespace Update;
    require(newer("1.0.0", "1.0.0-rc.2"));
    require(newer("1.1.0", "1.0.9"));
    require(newer("1.10.0", "1.9.9"));
    require(!newer("1.9.9", "1.10.0"));
    QString name = "Tuxync-1.10.0-x86_64.AppImage";
    QJsonObject asset{{"name", name},
                      {"state", "uploaded"},
                      {"size", 12345},
                      {"digest", "sha256:" + QString(64, 'a')},
                      {"browser_download_url",
                       "https://github.com/pacmanics/tuxync/releases/download/v1.10.0/" + name}};
    QJsonObject data{{"tag_name", "v1.10.0"},
                     {"draft", false},
                     {"prerelease", false},
                     {"assets", QJsonArray{asset}}};
    require(release(data).version == "1.10.0" && release(data).digest.size() == 32);
    for (auto key : {"draft", "prerelease"}) {
        auto invalid = data;
        invalid[key] = true;
        require(release(invalid).version.isEmpty());
    }
    for (auto key : {"name", "browser_download_url", "size", "digest", "state"}) {
        auto invalid = asset;
        invalid[key] = "invalid";
        data["assets"] = QJsonArray{invalid};
        require(release(data).version.isEmpty());
    }
    require(newer("2.0.0", "1.9.9"));
    require(!newer("1.0.0", "1.0.0"));
    require(!newer("1.1.0-rc.1", "1.0.0"));
    require(!newer("1.0.0", "1.0.1"));
    require(!newer("1.0.0", ""));
    require(!newer("1.0.0", "1.0.0other"));
    require(busy({{"job", QJsonObject{{"done", 1}}}}));
    require(busy({{"pending", QJsonObject{{"peer", true}}}}));
    require(busy({{"transfer", "Preparing transfer…"}}));
    require(busy({{"updateBusy", true}}));
    require(!busy({{"updateBusy", false}}));
    require(!busy({{"transfer", "Received and verified · update.AppImage"}}));
}
