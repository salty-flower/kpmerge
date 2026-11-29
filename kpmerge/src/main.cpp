// kpmerge: review a KeePassXC merge item by item before anything is written.
#include "MainWindow.h"

#include "core/Config.h"
#include "crypto/Crypto.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QMessageBox>
#include <QStandardPaths>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("kpmerge"));
    QApplication::setDesktopFileName(QStringLiteral("kpmerge"));
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("keepassxc"), QIcon::fromTheme(QStringLiteral("vcs-merge"))));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Review a KeePassXC database merge item by item."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("A"), QStringLiteral("First database (.kdbx)"), QStringLiteral("[A]"));
    parser.addPositionalArgument(QStringLiteral("B"), QStringLiteral("Second database (.kdbx)"), QStringLiteral("[B]"));
    parser.process(app);

    if (!Crypto::init()) {
        QMessageBox::critical(nullptr, QStringLiteral("kpmerge"),
                              QStringLiteral("Cryptographic self-test failed:\n%1").arg(Crypto::errorString()));
        return 1;
    }
    // KeePassXC's core reads a few settings through Config. Point it at kpmerge's own file
    // so KeePassXC's real configuration is never read or written.
    const QDir configDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    Config::createConfigFromFile(configDir.filePath(QStringLiteral("keepassxc-core.ini")));

    kpmerge::MainWindow window;
    const auto args = parser.positionalArguments();
    window.setPaths(args.value(0), args.value(1));
    window.show();
    return QApplication::exec();
}
