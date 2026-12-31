// Copyright (c) 2009-2016 The Bitcoin Core developers
// Copyright (c) 2014-2020 The GoByte Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/gobyte-config.h>
#endif

#include <chainparams.h>
#include <qt/test/compattests.h>
#include <qt/test/rpcnestedtests.h>
#include <qt/test/themetests.h>
#include <qt/test/trafficgraphdatatests.h>
#include <qt/test/uritests.h>
#include <util.h>
#include <utiltime.h>

#ifdef ENABLE_WALLET
#include <qt/test/masternodedialogtests.h>
#include <qt/test/paymentservertests.h>
#include <qt/test/wallettests.h>
#endif

#include <QApplication>
#include <QObject>
#include <QTest>

#include <string>

#if defined(QT_STATICPLUGIN)
#include <QtPlugin>
#if defined(QT_QPA_PLATFORM_MINIMAL)
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin);
#endif
#if defined(QT_QPA_PLATFORM_XCB)
Q_IMPORT_PLUGIN(QXcbIntegrationPlugin);
#elif defined(QT_QPA_PLATFORM_WINDOWS)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin);
#elif defined(QT_QPA_PLATFORM_COCOA)
Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin);
#endif
#endif

extern void noui_connect();

namespace {
#ifdef __linux__
//! Whether a thread of Qt's global thread pool or of QTest still exists, even if Qt says that it has finished
bool HasQtThreads()
{
    boost::system::error_code ec;
    for (fs::directory_iterator it("/proc/self/task", ec), end; !ec && it != end; it.increment(ec)) {
        std::string name;
        fs::ifstream file(it->path() / "comm");
        if (std::getline(file, name) && (name == "Thread (pooled)" || name == "QThread")) return true;
    }
    return false;
}
#endif

/**
 * Waits until the threads of Qt have ended. Create it before the QApplication, so that it is destroyed after it.
 *
 * QThread::wait() of Qt 5 returns before the thread has released its QThreadData. If main() returns first, Qt's
 * static destructors delete the key that the thread needs for that, and LeakSanitizer reports a leak in
 * QThread::QThread. The thread pool is used to convert large images, and stops in the destructor of QApplication.
 */
struct QtThreadsWaiter {
    ~QtThreadsWaiter()
    {
#ifdef __linux__
        for (int i = 0; i < 10000 && HasQtThreads(); ++i) {
            MilliSleep(1);
        }
#endif
    }
};
} // namespace

// This is all you need to run all the tests
int main(int argc, char* argv[])
{
    SetupEnvironment();
    SetupNetworking();
    SelectParams(CBaseChainParams::MAIN);
    noui_connect();
    ClearDatadirCache();
    fs::path pathTemp = fs::temp_directory_path() / strprintf("test_gobyte-qt_%lu_%i", (unsigned long)GetTime(), (int)GetRand(100000));
    fs::create_directories(pathTemp);
    gArgs.ForceSetArg("-datadir", pathTemp.string());

    bool fInvalid = false;

// Prefer the "minimal" platform for the test instead of the normal default
// platform ("xcb", "windows", or "cocoa") so tests can't unintentionally
// interfere with any background GUIs and don't require extra resources.
#if defined(WIN32)
    _putenv_s("QT_QPA_PLATFORM", "minimal");
#else
    setenv("QT_QPA_PLATFORM", "minimal", 0);
#endif

    QtThreadsWaiter qt_threads_waiter;

    // Don't remove this, it's needed to access
    // QApplication:: and QCoreApplication:: in the tests
    QApplication app(argc, argv);
    app.setApplicationName("GoByte-Qt-test");
    Q_INIT_RESOURCE(gobyte); // style sheets and images

    URITests test1;
    if (QTest::qExec(&test1) != 0) {
        fInvalid = true;
    }
#ifdef ENABLE_WALLET
    PaymentServerTests test2;
    if (QTest::qExec(&test2) != 0) {
        fInvalid = true;
    }
#endif
    RPCNestedTests test3;
    if (QTest::qExec(&test3) != 0) {
        fInvalid = true;
    }
    CompatTests test4;
    if (QTest::qExec(&test4) != 0) {
        fInvalid = true;
    }
#ifdef ENABLE_WALLET
    WalletTests test5;
    if (QTest::qExec(&test5) != 0) {
        fInvalid = true;
    }
#endif

    TrafficGraphDataTests test6;
    if (QTest::qExec(&test6) != 0)
        fInvalid = true;

    ThemeTests test7;
    if (QTest::qExec(&test7) != 0) {
        fInvalid = true;
    }
#ifdef ENABLE_WALLET
    MasternodeDialogTests test8;
    if (QTest::qExec(&test8) != 0) {
        fInvalid = true;
    }
#endif
    return fInvalid;
}
