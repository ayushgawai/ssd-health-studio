#include "ui/window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <cstdio>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("ssd-health-studio");
    QCommandLineParser parser;
    parser.setApplicationDescription("NVMe health monitor. Opens a simulated drive by default.");
    parser.addHelpOption();
    parser.addOption({QStringLiteral("device"), "Read a native NVMe device.", "path"});
    parser.process(app);
    if (!parser.positionalArguments().isEmpty() ||
        (parser.isSet("device") && parser.value("device").isEmpty())) parser.showHelp(2);
    Window window(parser.value("device"));
    window.show();
    return app.exec();
}
