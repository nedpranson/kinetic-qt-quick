#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QUrl>

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);

    QQmlApplicationEngine engine;
    engine.load(QUrl::fromLocalFile("examples/split_scroll.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    return app.exec();
}
