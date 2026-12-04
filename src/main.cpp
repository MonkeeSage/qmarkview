#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QIcon>

#include <cstdio>
#include <unistd.h>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("qmarkview"));
    QApplication::setApplicationName(QStringLiteral("qmarkview"));
    QApplication::setApplicationDisplayName(QStringLiteral("QMarkView"));
    QApplication::setApplicationVersion(QStringLiteral(QMARKVIEW_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("qmarkview"));
    QApplication::setWindowIcon(QIcon::fromTheme(
            QStringLiteral("text-markdown"), QIcon::fromTheme(QStringLiteral("text-x-generic"))));

    QCommandLineParser parser;
    parser.setApplicationDescription(
            QStringLiteral("A minimal Markdown viewer.\n\n"
                           "Reads standard input when FILE is \"-\", or when no FILE is given\n"
                           "and standard input is not a terminal (e.g. piped text)."));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption watchOption(
            {QStringLiteral("w"), QStringLiteral("watch")},
            QStringLiteral("Reload the file automatically when it changes on disk."));
    parser.addOption(watchOption);
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QStringLiteral("Markdown file to open, or - for standard input."),
                                 QStringLiteral("[file]"));
    parser.process(app);

    const QStringList args = parser.positionalArguments();
    if (args.size() > 1) {
        std::fputs("qmarkview: too many arguments; expected at most one file\n", stderr);
        return 1;
    }

    MainWindow window;
    window.setWatchEnabled(parser.isSet(watchOption));
    window.show();

    if (!args.isEmpty()) {
        if (args.first() == QLatin1String("-"))
            window.openStdin(MainWindow::StdinMode::Explicit);
        else
            window.openFile(args.first());
    } else if (!isatty(STDIN_FILENO)) {
        window.openStdin(MainWindow::StdinMode::Auto);
    }

    return app.exec();
}
