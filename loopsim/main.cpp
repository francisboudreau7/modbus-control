// modbus_loop_sim: loop simulator (level 101, flow 201, temperature 301; window + Modbus TCP server).

#include "Language.h"
#include "LoopController.h"
#include "LoopWindow.h"
#include "PortableSettings.h"
#include "Scenario.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QLocale>
#include <QMessageBox>
#include <QSettings>
#include <QString>
#include <QTimer>

#include <modbus.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#endif

#ifndef MBLOOP_VERSION
#define MBLOOP_VERSION "0.0.0"
#endif

namespace {

std::atomic<bool> g_stop{false};

#ifdef _WIN32
BOOL WINAPI consoleHandler(DWORD ctrlType)
{
    switch (ctrlType) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        g_stop = true;
        if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT) {
            return TRUE;
        }
        Sleep(1000); // Windows kills the process shortly after we return
        return TRUE;
    default:
        return FALSE;
    }
}

/// The executable is a GUI-subsystem program: connect stdout/stderr to the parent console when
/// they are not redirected. Called only for --help, --version, command-line errors and
/// --headless; a normal GUI run never attaches, so Ctrl+C or closing the console window does not
/// kill the simulator window.
void attachParentConsole()
{
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE) {
        return; // redirected to a file or pipe
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE *f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
}
#else
void signalHandler(int)
{
    g_stop = true;
}
void attachParentConsole() {}
#endif

bool g_headless = false;

/// Reports a fatal command-line / startup problem: stderr when headless, a message box otherwise.
int fail(const QString &message, int code)
{
    if (g_headless) {
        std::fprintf(stderr, "modbus_loop_sim: %s\n", qPrintable(message));
    } else {
        attachParentConsole(); // also show it on the console it was started from
        std::fprintf(stderr, "modbus_loop_sim: %s\n", qPrintable(message));
        QMessageBox::critical(nullptr, QCoreApplication::translate("mbloop::main", "Modbus Loop Simulator"), message);
    }
    return code;
}

} // namespace

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--headless") == 0) {
            g_headless = true;
        }
    }
    if (g_headless) {
        attachParentConsole();
    }

    std::unique_ptr<QCoreApplication> app;
    if (g_headless) {
        app = std::make_unique<QCoreApplication>(argc, argv);
    } else {
        app = std::make_unique<QApplication>(argc, argv);
    }
    QCoreApplication::setApplicationName(QStringLiteral("Modbus Loop Simulator"));
    QCoreApplication::setApplicationVersion(QStringLiteral(MBLOOP_VERSION));
    // Portable copy (portable.txt next to the executable): same settings folder as Modbus Control.
    mb::enablePortableSettings(QCoreApplication::applicationDirPath());
    // v1.3.4: the simulator follows Modbus Control's Options > Language setting.
    if (!g_headless) {
        const QSettings clientSettings(QSettings::defaultFormat(), QSettings::UserScope,
                                       QStringLiteral("ModbusControl"), QStringLiteral("Modbus Control"));
        mb::installTranslators(
            mb::resolveLanguage(mb::readUiLanguage(clientSettings), QLocale::system().uiLanguages()));
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Loop simulator (level, flow and temperature loops) with the regulator as a Modbus TCP server"));
    const QCommandLineOption helpOption({QStringLiteral("h"), QStringLiteral("help")}, QStringLiteral("Show this help."));
    const QCommandLineOption versionOption(QStringLiteral("version"), QStringLiteral("Show version."));
    const QCommandLineOption portOption(QStringLiteral("port"),
                                        QStringLiteral("TCP port, 0 = let the OS choose (default 1601)."),
                                        QStringLiteral("port"));
    const QCommandLineOption hostOption(QStringLiteral("host"),
                                        QStringLiteral("Address to listen on (default 127.0.0.1; use 0.0.0.0 to accept remote clients)."),
                                        QStringLiteral("address"));
    const QCommandLineOption scenarioOption(QStringLiteral("scenario"), QStringLiteral("Scenario file (.mbloop) to load."),
                                            QStringLiteral("file"));
    const QCommandLineOption loopOption(QStringLiteral("loop"),
                                        QStringLiteral("Loop to run: level (default), flow or temperature."),
                                        QStringLiteral("loop"));
    const QCommandLineOption speedOption(QStringLiteral("speed"), QStringLiteral("Simulation speed factor: 1 (real time), 2 or 5."),
                                         QStringLiteral("factor"));
    const QCommandLineOption headlessOption(QStringLiteral("headless"),
                                            QStringLiteral("No window: run the loop and the Modbus server only."));
    parser.addOptions({helpOption, versionOption, portOption, hostOption, scenarioOption, loopOption, speedOption, headlessOption});

    if (!parser.parse(QCoreApplication::arguments())) {
        return fail(parser.errorText(), 2);
    }
    if (parser.isSet(versionOption)) {
        attachParentConsole();
        std::printf("modbus_loop_sim %s (libmodbus %s)\n", qPrintable(QCoreApplication::applicationVersion()),
                    LIBMODBUS_VERSION_STRING);
        return 0;
    }
    if (parser.isSet(helpOption)) {
        attachParentConsole();
        std::printf("%s", qPrintable(parser.helpText()));
        return 0;
    }
    if (!parser.positionalArguments().isEmpty()) {
        return fail(QCoreApplication::translate("mbloop::main", "unexpected argument '%1'").arg(parser.positionalArguments().first()), 2);
    }

    bool ok = true;
    quint16 port = 1601;
    if (parser.isSet(portOption)) {
        const int p = parser.value(portOption).toInt(&ok);
        if (!ok || p < 0 || p > 65535) {
            return fail(QCoreApplication::translate("mbloop::main", "--port must be 0..65535"), 2);
        }
        port = static_cast<quint16>(p);
    }
    const QString host = parser.isSet(hostOption) ? parser.value(hostOption) : QStringLiteral("127.0.0.1");
    double speed = 0.0;
    if (parser.isSet(speedOption)) {
        const int s = parser.value(speedOption).toInt(&ok);
        if (!ok || (s != 1 && s != 2 && s != 5)) {
            return fail(QCoreApplication::translate("mbloop::main", "--speed must be 1, 2 or 5"), 2);
        }
        speed = s;
    }

    mbloop::ProcessKind loopKind = mbloop::ProcessKind::Level;
    if (parser.isSet(loopOption) && !mbloop::processKindFromId(parser.value(loopOption), &loopKind)) {
        return fail(QCoreApplication::translate("mbloop::main", "--loop must be level, flow or temperature"), 2);
    }

    mbloop::LoopController controller;
    if (parser.isSet(scenarioOption)) {
        QString error;
        const auto scenario = mbloop::loadScenario(parser.value(scenarioOption), &error);
        if (!scenario) {
            return fail(error, 2);
        }
        // The scenario's process wins; --loop must agree with it when both are given.
        if (parser.isSet(loopOption) && loopKind != scenario->process) {
            return fail(QCoreApplication::translate("mbloop::main", "--loop and the scenario's process differ"), 2);
        }
        controller.loadScenario(*scenario);
    } else if (parser.isSet(loopOption)) {
        controller.setProcess(loopKind);
    }
    if (speed > 0.0) {
        controller.setSpeedFactor(speed);
    }

    QString serverError;
    const bool serverOk = controller.startServer(host, port, &serverError);

    if (g_headless) {
        if (!serverOk) {
            return fail(serverError, 1);
        }
#ifdef _WIN32
        SetConsoleCtrlHandler(consoleHandler, TRUE);
#else
        std::signal(SIGINT, signalHandler);
        std::signal(SIGTERM, signalHandler);
#endif
        std::printf("Listening on %s:%u\n", qPrintable(host), static_cast<unsigned>(controller.server().port()));
        std::fflush(stdout);
        QTimer stopPoll;
        QObject::connect(&stopPoll, &QTimer::timeout, app.get(), [&] {
            if (g_stop.load()) {
                QCoreApplication::quit();
            }
        });
        stopPoll.start(100);
        return app->exec();
    }

    mbloop::LoopWindow window(&controller);
    window.setServerStatus(serverOk ? QCoreApplication::translate("mbloop::main", "Modbus server on %1:%2")
                                          .arg(host)
                                          .arg(controller.server().port())
                                    : serverError);
    window.show();
    return app->exec();
}
