/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/
#include "exeTestHelper.h"
#include "helics/application_api/BrokerApp.hpp"
#include "helics/application_api/CoreApp.hpp"
#include "helics/application_api/Federate.hpp"
#include "helics/core/BrokerFactory.hpp"
#include "helics/core/CoreFactory.hpp"
#include "helics/core/core-exceptions.hpp"
#include "helics/core/coreTypeOperations.hpp"

#include "gtest/gtest.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#    include <csignal>
#    include <sys/types.h>
#endif

TEST(BrokerAppTests, constructor1)
{
    helics::BrokerApp App(helics::CoreType::TEST, "brk1", std::vector<std::string>{});

    // Brokers connect automatically
    EXPECT_TRUE(App.isConnected());
    EXPECT_TRUE(App.isOpenToNewFederates());
    EXPECT_EQ(App.getIdentifier(), "brk1");
    App.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor2)
{
    helics::BrokerApp App(helics::CoreType::TEST, std::vector<std::string>{"brk2", "--name"});

    EXPECT_TRUE(App.connect());
    EXPECT_TRUE(App.isConnected());
    EXPECT_TRUE(App.isOpenToNewFederates());
    EXPECT_EQ(App.getIdentifier(), "brk2");
    App.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor3)
{
    helics::BrokerApp App(std::vector<std::string>{"brk3", "--name", "test", "--coretype"});

    EXPECT_TRUE(App.connect());
    EXPECT_TRUE(App.isConnected());
    EXPECT_TRUE(App.isOpenToNewFederates());
    EXPECT_EQ(App.getIdentifier(), "brk3");
    App.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor4)
{
    std::vector<std::string> args{"constructor4", "--name", "brk4"};
    char* argv[3];
    argv[0] = args[0].data();
    argv[1] = args[1].data();
    argv[2] = args[2].data();

    helics::BrokerApp App(helics::CoreType::TEST, 3, argv);

    EXPECT_TRUE(App.connect());
    EXPECT_TRUE(App.isConnected());
    EXPECT_TRUE(App.isOpenToNewFederates());
    EXPECT_EQ(App.getIdentifier(), "brk4");
    App.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor5)
{
    std::vector<std::string> args{"constructor4", "--name", "brk5", "--coretype", "test"};
    char* argv[5];
    argv[0] = args[0].data();
    argv[1] = args[1].data();
    argv[2] = args[2].data();
    argv[3] = args[3].data();
    argv[4] = args[4].data();

    helics::BrokerApp App(5, argv);

    EXPECT_TRUE(App.connect());
    EXPECT_TRUE(App.isConnected());
    EXPECT_TRUE(App.isOpenToNewFederates());
    EXPECT_EQ(App.getIdentifier(), "brk5");
    App.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor6)
{
    helics::BrokerApp App(helics::CoreType::TEST, "brk6", std::vector<std::string>{});

    EXPECT_TRUE(App.connect());
    EXPECT_EQ(App.getIdentifier(), "brk6");

    helics::BrokerApp App2("brk6");
    EXPECT_TRUE(App2.isConnected());
    // App2 should point to the same core
    EXPECT_EQ(App2.getCopyofBrokerPointer().get(), App.getCopyofBrokerPointer().get());
    App2.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor8)
{
    helics::BrokerApp App(helics::CoreType::TEST, "brk8", std::vector<std::string>{});

    EXPECT_TRUE(App.connect());
    EXPECT_EQ(App.getIdentifier(), "brk8");

    helics::BrokerApp App2(App);
    EXPECT_TRUE(App2.isConnected());
    // App2 should point to the same core
    EXPECT_EQ(App2.getCopyofBrokerPointer().get(), App.getCopyofBrokerPointer().get());
    App2.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor9)
{
    helics::BrokerApp App(helics::CoreType::TEST, "brk9", std::vector<std::string>{});

    helics::BrokerApp App2(std::move(App));

    EXPECT_TRUE(App2.isConnected());
    EXPECT_TRUE(App2.isOpenToNewFederates());
    EXPECT_EQ(App2.getIdentifier(), "brk9");
    App2.forceTerminate();
    EXPECT_FALSE(App2.isConnected());
}

TEST(BrokerAppTests, constructor10)
{
    helics::BrokerApp App(helics::CoreType::TEST, "brk10", std::vector<std::string>{});

    helics::BrokerApp App2(App.getCopyofBrokerPointer());
    EXPECT_TRUE(App2.isConnected());
    // App2 should point to the same core
    EXPECT_EQ(App2.getCopyofBrokerPointer().get(), App.getCopyofBrokerPointer().get());
    App2.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor11)
{
    helics::BrokerApp App(helics::CoreType::TEST, "brk11", std::vector<std::string>{});

    helics::BrokerApp App2(helics::CoreType::TEST, "brk11", std::vector<std::string>{});

    EXPECT_TRUE(App2.isConnected());
    // App2 should point to the same core
    EXPECT_EQ(App2.getCopyofBrokerPointer().get(), App.getCopyofBrokerPointer().get());
    App2.forceTerminate();
    EXPECT_FALSE(App.isConnected());
}

TEST(BrokerAppTests, constructor12)
{
    EXPECT_THROW(helics::BrokerApp(helics::CoreType::NULLCORE, "brk12", std::vector<std::string>{}),
                 helics::HelicsException);
}

#ifdef HELICS_ENABLE_ZMQ_CORE
TEST(BrokerAppTests, constructorZMQNoConnect)
{
    std::vector<std::string> input{"10.7.5.5", "--local_interface"};
    /// test for connection error with zmq to connect with higher level broker
    EXPECT_THROW(helics::BrokerApp(helics::CoreType::ZMQ, "brk13", input),
                 helics::ConnectionFailure);
}
#endif

TEST(BrokerAppTests, null)
{
    helics::BrokerApp app;
    EXPECT_FALSE(app.isOpenToNewFederates());
    EXPECT_FALSE(app.isConnected());
    EXPECT_FALSE(app.connect());
    EXPECT_NO_THROW(app.forceTerminate());
    EXPECT_TRUE(app.getAddress().empty());
    EXPECT_TRUE(app.getIdentifier().empty());
    EXPECT_TRUE(app.waitForDisconnect());
    helics::BrokerFactory::terminateAllBrokers();
    helics::CoreFactory::terminateAllCores();
}

TEST(BrokerAppTests, help)
{
    helics::BrokerApp app("--coretype=test --help");
    EXPECT_FALSE(app.isOpenToNewFederates());
    EXPECT_FALSE(app.isConnected());
    EXPECT_FALSE(app.connect());
    EXPECT_NO_THROW(app.forceTerminate());
    EXPECT_TRUE(app.getAddress().empty());
    EXPECT_TRUE(app.getIdentifier().empty());
    helics::BrokerFactory::terminateAllBrokers();
    helics::CoreFactory::terminateAllCores();
}

TEST(BrokerAppTests, file_logging_p2)
{
    helics::BrokerApp app("--name=loggerBrk1 --coretype=test");
    app.setLoggingLevel(HELICS_LOG_LEVEL_TIMING);
    const std::string lfilename = "logfile3.txt";
    app.setLogFile("logfile3.txt");
    app.connect();

    helics::FederateInfo fedInfo;
    fedInfo.broker = "loggerBrk1";
    fedInfo.coreType = helics::CoreType::TEST;
    auto Fed = std::make_shared<helics::Federate>("test1", fedInfo);

    Fed->enterExecutingMode();
    Fed->finalize();

    Fed.reset();
    EXPECT_TRUE(std::filesystem::exists(lfilename));
    app.waitForDisconnect();
    app.reset();
    helics::cleanupHelicsLibrary();
    std::error_code errorType;
    bool res = std::filesystem::remove(lfilename, errorType);
    int tries = 0;
    while (!res) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        res = std::filesystem::remove(lfilename, errorType);
        ++tries;
        if (tries > 15) {
            break;
        }
    }
    EXPECT_TRUE(res);
    helics::BrokerFactory::terminateAllBrokers();
    helics::CoreFactory::terminateAllCores();
}

#if !defined(DISABLE_SYSTEM_CALL_TESTS) && !defined(_WIN32)
/** stop a program started in the background by its process id and wait for it to end*/
static void stopProgram(const std::string& pidFile, std::future<int>& res)
{
    int pid{0};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (pid <= 0 && std::chrono::steady_clock::now() < deadline) {
        std::ifstream pidIn(pidFile);
        pidIn >> pid;
        if (pid <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    ASSERT_GT(pid, 0) << "no process id for the program";
    ::kill(pid, SIGTERM);
    if (res.wait_for(std::chrono::seconds(10)) != std::future_status::ready) {
        ::kill(pid, SIGKILL);
    }
    res.wait();
    std::filesystem::remove(pidFile);
}

/** a broker started again by helics_broker --autorestart keeps the name and core type it was
given; the federations use the default port of the core type. With a log file, each broker
writes to it*/
static void autorestartKeepsName(const std::string& coreTypeName, const std::string& logFile = "")
{
    exeTestRunner brokerExe(HELICS_INSTALL_LOC, HELICS_BUILD_LOC, "helics_broker");
    if (!brokerExe.isActive()) {
        GTEST_SKIP() << "helics_broker not found";
    }
    const std::string pidFile = "autorestart_" + coreTypeName + ".pid";
    std::filesystem::remove(pidFile);
    std::string logArgs;
    if (!logFile.empty()) {
        std::filesystem::remove(logFile);
        logArgs = " --loglevel=summary --logfile=" + logFile;
    }
    // run it in the background of a shell so it can be stopped by its process id
    auto res = brokerExe.runAsync("--autorestart -f 1 --coretype=" + coreTypeName +
                                  " --name=restart_broker" + logArgs +
                                  " > /dev/null 2>&1 & echo $! > " + pidFile + "; wait $!");
    const auto coreType = helics::core::coreTypeFromString(coreTypeName);

    // each federation ends the broker, which starts again 3 seconds later; a core that reaches
    // the broker while it is still stopping fails, so try again until the broker is back
    auto runFederation = [coreType]() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (true) {
            try {
                helics::FederateInfo fedInfo(coreType);
                fedInfo.forceNewCore = true;
                fedInfo.coreInitString = "--timeout=4s";
                helics::Federate fed("fed", fedInfo);
                auto brokerName = fed.query("root", "name");
                fed.enterExecutingMode();
                fed.finalize();
                return brokerName;
            }
            catch (const helics::HelicsException&) {
                if (std::chrono::steady_clock::now() > deadline) {
                    return std::string("no federation");
                }
            }
            helics::CoreFactory::cleanUpCores(std::chrono::milliseconds(100));
        }
    };
    EXPECT_EQ(runFederation(), "\"restart_broker\"");
    // the second federation also needs the restarted broker to have kept its core type
    EXPECT_EQ(runFederation(), "\"restart_broker\"");

    stopProgram(pidFile, res);
    if (!logFile.empty()) {
        int started{0};
        std::ifstream log(logFile);
        for (std::string line; std::getline(log, line);) {
            if (line.find("Broker restart_broker connected on") != std::string::npos) {
                ++started;
            }
        }
        EXPECT_GE(started, 2) << "the restarted broker did not write to the log file";
        log.close();
        std::filesystem::remove(logFile);
    }
    helics::BrokerFactory::terminateAllBrokers();
    helics::CoreFactory::terminateAllCores();
}

#    ifdef HELICS_ENABLE_ZMQ_CORE
TEST(BrokerAppTests, autorestart_keeps_name_exe)
{
    autorestartKeepsName("zmq");
}

TEST(BrokerAppTests, autorestart_keeps_log_file_exe)
{
    autorestartKeepsName("zmq", "autorestart_log.txt");
}
#    endif

#    ifdef HELICS_ENABLE_TCP_CORE
TEST(BrokerAppTests, autorestart_keeps_name_tcp_exe)
{
    autorestartKeepsName("tcp");
}
#    endif
#endif
