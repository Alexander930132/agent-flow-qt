#include "app/mainwindow.hpp"

#include <QApplication>
#include <QFontDatabase>
#include <QStyleFactory>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("PSD Read-only"));
    QApplication::setApplicationDisplayName(QStringLiteral("PSD 单镜采集台"));
    QApplication::setApplicationVersion(QStringLiteral(PSD_APP_VERSION));
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    if (QFontDatabase::families().contains(QStringLiteral("Microsoft YaHei UI")))
        app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));
    psd::MainWindow window;
    window.show();
    const auto args = app.arguments();
    if (args.size() == 2)
        window.loadReplay(args.at(1));
    return app.exec();
}
