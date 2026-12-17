#include <QGuiApplication>
#include <QWaylandCompositor>
#include <QWaylandOutput>
#include <QWaylandOutputMode>
#include <QWaylandXdgShell>

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QWaylandCompositor compositor;
    compositor.setSocketName("wayland-test");
    QWaylandXdgShell shell(&compositor);
    QWaylandOutput output(&compositor, nullptr);
    QWaylandOutputMode mode({800, 600}, 60000);
    output.addMode(mode, true);
    output.setCurrentMode(mode);
    compositor.create();
    return app.exec();
}
