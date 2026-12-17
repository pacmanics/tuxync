#include "../src/files.h"
#include <source_location>

static void require(bool valid, std::source_location where = std::source_location::current()) {
    if (!valid)
        qFatal("File panel check failed at line %u", where.line());
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    qputenv("TUXYNC_APPIMAGE", "/tmp/example.AppImage");
    Files panel;
    panel.show();
    Json peer{{"name", "Office"},       {"files", true},       {"online", true},
              {"remoteFolders", false}, {"remoteFiles", true}, {"dataConnected", true},
              {"autoCopy", true},       {"input", true},       {"directDrop", true},
              {"clipboard", true}};
    Json state{{"input", true}, {"fileSwitch", true}, {"job", Json{}}};
    auto update = [&] {
        state["peers"] = Json{{"test", peer}};
        panel.sync(state, "test");
    };
    auto visible = [&](const QString &text) {
        for (auto label : panel.findChildren<QLabel *>())
            if (label->isVisible() && label->text().contains(text))
                return true;
        return false;
    };
    auto buttons = [&] {
        QStringList result;
        for (auto button : panel.findChildren<QPushButton *>())
            if (button->isVisible() && button->isEnabled())
                result << button->text();
        return result;
    };
    update();
    require(visible("On this computer") && buttons().isEmpty());
    state["files"] = true;
    update();
    require(buttons() == QStringList{"Choose files…"});
    peer["remoteFolders"] = true;
    update();
    require(buttons() == QStringList{"Choose files…", "Choose folder…"});
    require(visible("On this computer, enable clipboard"));
    state["clipboard"] = true;
    update();
    require(visible("other computer"));
    peer["remoteAutoCopy"] = true;
    peer["filePaste"] = true;
    update();
    require(visible("30 seconds"));
    peer["versionMismatch"] = true;
    update();
    require(buttons().isEmpty() && visible("Install the same version"));
    state["launcher"] = "/installed/Tuxync.AppImage";
    state["serviceVersion"] = "2.0.0";
    peer["serviceVersion"] = "1.0.0";
    peer["canSendUpdate"] = true;
    update();
    require(buttons() == QStringList{"Send update"} && visible("Send Tuxync 2.0.0 to Office"));
    int sent = 0;
    panel.send = [&](Json command) {
        require(command == Json{{"op", "send"},
                                {"id", "test"},
                                {"paths", Array{"/installed/Tuxync.AppImage"}}});
        ++sent;
    };
    for (auto button : panel.findChildren<QPushButton *>())
        if (button->text() == "Send update") {
            button->click();
            button->click();
        }
    require(sent == 1 && buttons().isEmpty());
    state["updateBusy"] = true;
    update();
    require(buttons().isEmpty());
    state["updateBusy"] = false;
    peer["remoteFiles"] = false;
    update();
    require(buttons().isEmpty());
    peer["remoteFiles"] = true;
    peer["versionMismatch"] = false;
    peer["canSendUpdate"] = false;
    state["job"] =
        Json{{"direction", "Sending"}, {"name", "example"}, {"size", 3661000}, {"rate", 1000}};
    update();
    require(visible("1 h 1 min left") && buttons().contains("Cancel transfers"));
    state["job"] = Json{};
    peer["paused"] = true;
    update();
    require(visible("Resume") && buttons().isEmpty());
}
