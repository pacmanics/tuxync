#include "../src/help.h"
#include <source_location>

static void require(bool valid, std::source_location where = std::source_location::current()) {
    if (!valid)
        qFatal("Help check failed at line %u", where.line());
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QWidget parent;
    HelpDialog guide(&parent);
    auto topics = guide.findChild<QListWidget *>();
    auto search = guide.findChild<QLineEdit *>();
    auto article = guide.findChild<QTextBrowser *>();
    require(topics && search && article);
    const QStringList pages{"Devices", "Displays", "Sharing",    "Clipboard",
                            "Files",   "Network",  "Preferences"};
    const QStringList headings{"Pair your first computer",     "Arrange screens",
                               "Why two sets of permissions?", "What did you copy?",
                               "File sharing checklist",       "Find a missing computer",
                               "Role and visibility"};
    require(topics->count() == pages.size());
    for (const auto &page : pages) {
        guide.showTopic(page);
        app.processEvents();
        require(topics->currentItem()->text() == page &&
                article->toPlainText().startsWith(headings[pages.indexOf(page)]));
        require(topics->visualItemRect(topics->currentItem()).height() >
                topics->fontMetrics().height());
    }
    guide.showTopic("Files");
    search->setText("DRAG-and-drop");
    require(article->toPlainText().contains("Direct file sharing"));
    search->setText("hidden contents");
    require(article->toPlainText().contains("Include hidden contents"));
    require(!article->toPlainText().contains("Send an update"));
    search->setText("Spectacle");
    require(topics->currentItem()->text() == "Clipboard");
    require(article->toPlainText().contains("Images and screenshots"));
    search->setText("no_such_topic");
    require(article->toPlainText().startsWith("No matching topics"));
    search->setText("UFW");
    require(topics->currentItem()->text() == "Network");
    guide.showTopic("Sharing");
    require(search->text().isEmpty() && article->toPlainText().contains("Use input only"));
    guide.showTopic("Files");
    require(article->toPlainText().startsWith("File sharing checklist"));
}
