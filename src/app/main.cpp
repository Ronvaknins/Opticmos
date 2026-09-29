#include "ConfigStore.h"
#include "MainWindow.h"
#include "Theme.h"

#include "core/Engine.h"
#include "core/FormatCatalog.h"
#include "core/Log.h"
#include "core/Platform.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QIcon>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>

#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace opticmos;

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Opticmos"));
    QApplication::setOrganizationName(QStringLiteral("Opticmos"));
    QApplication::setApplicationVersion(QStringLiteral(OPTICMOS_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/logo.svg")));
    theme::apply(app);

    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("Opticmos multi-channel ingest recorder"));
    cli.addHelpOption();
    cli.addVersionOption();
    const QCommandLineOption configDirOpt(QStringLiteral("config-dir"),
                                          QStringLiteral("Keep channels.json and logs in <dir> (portable mode)."),
                                          QStringLiteral("dir"));
    const QCommandLineOption recordOpt(QStringLiteral("record"),
                                       QStringLiteral("Start recording every channel once its input is live "
                                                      "(unattended restart after a power cut)."));
    cli.addOption(configDirOpt);
    cli.addOption(recordOpt);
    cli.process(app);
    if (cli.isSet(configDirOpt)) configstore::setConfigDirectory(cli.value(configDirOpt));

    // Two instances of the same setup would fight over capture devices and
    // output files. Separate --config-dir profiles each get their own lock.
    QDir().mkpath(configstore::configDirectory());
    QLockFile instanceLock(configstore::configDirectory() + QStringLiteral("/opticmos.lock"));
    if (!instanceLock.tryLock(200)) {
        QMessageBox::warning(nullptr, QStringLiteral("Opticmos"), QObject::tr("Opticmos is already running."));
        return 1;
    }

    const QString dataDir = cli.isSet(configDirOpt) ? configstore::configDirectory()
                                                    : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    Log::openFile((dataDir + QStringLiteral("/logs")).toStdWString());
    platform::installCrashHandler((dataDir + QStringLiteral("/crashdumps")).toStdWString());
    installFfmpegLogBridge();
    logInfo("app", "Opticmos {} starting - {}, Qt {}", OPTICMOS_VERSION, ffmpegVersionString(), qVersion());

#ifdef _WIN32
    // Capture and encoding must win against desktop apps competing for CPU.
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
#endif

    // Hardware encoder detection takes a moment; don't hold up the window.
    std::thread probe([] { FormatCatalog::probeHardware(); });

    Engine engine;
    QString error;
    const auto configs = configstore::loadChannels(&error);
    if (!error.isEmpty())
        logError("app", "Could not read {}: {}", configstore::configPath().toStdString(), error.toStdString());
    for (const auto& c : configs) engine.addChannel(c);

    int rc = 0;
    {
        MainWindow window(engine);
        window.show();
        engine.startAllInputs();
        if (cli.isSet(recordOpt)) window.recordWhenLive();
        rc = QApplication::exec();
    }
    probe.join();
    engine.shutdown();
    logInfo("app", "Opticmos exited");
    return rc;
}
