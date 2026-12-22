/*
Copyright (c) 2017-2021,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/
#include "gmlc/networking/AsioContextManager.h"
#include "gmlc/networking/TcpHelperClasses.h"
#include "helics/common/GuardedTypes.hpp"
#include "helics/core/ActionMessage.hpp"
#include "helics/core/BrokerFactory.hpp"
#include "helics/core/Core.hpp"
#include "helics/core/CoreFactory.hpp"
#include "helics/core/CoreTypes.hpp"
#include "helics/network/networkDefaults.hpp"
#include "helics/network/tcp/TcpBroker.h"
#include "helics/network/tcp/TcpCommsSS.h"
#include "helics/network/tcp/TcpCore.h"

#include "gtest/gtest.h"
#include <algorithm>
#include <future>
#include <mutex>
#include <numeric>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace std::literals::chrono_literals;

using asio::ip::tcp;
using gmlc::networking::AsioContextManager;
using helics::Core;

#define TCP_BROKER_PORT_STRING "33133"

constexpr int TCP_BROKER_PORT_ALT = 33134;

TEST(TcpSSCore, tcpSSComms_broker)
{
    std::atomic<int> counter{0};
    std::string host = "localhost";
    helics::tcp::TcpCommsSS comm;
    comm.loadTargetInfo(host, host);

    auto srv = AsioContextManager::getContextPointer();

    auto server = gmlc::networking::TcpServer::create(srv->getBaseContext(),
                                                      helics::network::DEFAULT_TCPSS_PORT);
    auto contextLoop = srv->startContextLoop();
    std::vector<char> data(1024);
    server->setDataCall([&counter](const gmlc::networking::TcpConnection::pointer& /*unused*/,
                                   const char* /*unused*/,
                                   size_t data_avail) {
        ++counter;
        return data_avail;
    });
    server->start();

    comm.setCallback([&counter](const helics::ActionMessage& /*m*/) { ++counter; });
    comm.setBrokerPort(helics::network::DEFAULT_TCPSS_PORT);
    comm.setName("tests");
    comm.setTimeout(1000ms);
    comm.setServerMode(false);
    auto confut = std::async(std::launch::async, [&comm]() { return comm.connect(); });

    std::this_thread::sleep_for(100ms);
    int cnt = 0;
    while (counter < 1) {
        std::this_thread::sleep_for(100ms);
        ++cnt;
        if (cnt > 30) {
            break;
        }
    }
    EXPECT_EQ(counter, 1);
    EXPECT_TRUE(confut.get());

    server->close();
    comm.disconnect();
    std::this_thread::sleep_for(100ms);
}

TEST(TcpSSCore, tcpSSComms_broker_test_transmit)
{
    std::this_thread::sleep_for(400ms);
    std::atomic<int> counter{0};
    std::atomic<size_t> len{0};
    std::string host = "localhost";
    helics::tcp::TcpCommsSS comm;
    comm.loadTargetInfo(host, host);

    auto srv = AsioContextManager::getContextPointer();
    auto contextLoop = srv->startContextLoop();

    auto server = gmlc::networking::TcpServer::create(srv->getBaseContext(),
                                                      host,
                                                      helics::network::DEFAULT_TCPSS_PORT);

    std::vector<char> data(1024);
    server->setDataCall(
        [&data, &counter, &len](const gmlc::networking::TcpConnection::pointer& /*unused*/,
                                const char* data_rec,
                                size_t data_Size) {
            std::copy(data_rec, data_rec + data_Size, data.begin());
            len = data_Size;
            ++counter;
            return data_Size;
        });
    ASSERT_TRUE(server->isReady());
    auto res = server->start();
    EXPECT_TRUE(res);
    std::this_thread::sleep_for(100ms);
    comm.setCallback([](const helics::ActionMessage& /*m*/) {});
    comm.setBrokerPort(helics::network::DEFAULT_TCPSS_PORT);
    comm.setName("tests");
    comm.setServerMode(false);
    bool connected = comm.connect();
    ASSERT_TRUE(connected);
    comm.transmit(helics::parent_route_id, helics::CMD_IGNORE);

    asio::error_code error;
    int cnt = 0;
    while (counter < 2) {
        if (len > 130) {
            break;
        }
        std::this_thread::sleep_for(100ms);
        ++cnt;
        if (cnt > 30) {
            break;
        }
    }
    EXPECT_GE(counter, 1);

    EXPECT_GT(len.load(), 50U);
    helics::ActionMessage receivedMessage;
    auto loc = receivedMessage.depacketize(data.data(), static_cast<int>(len));
    if ((counter == 1) && (loc < len.load())) {
        receivedMessage.depacketize(data.data() + loc, static_cast<int>(len.load() - loc));
    }
    EXPECT_TRUE(receivedMessage.action() == helics::action_message_def::action_t::cmd_ignore);
    server->close();
    comm.disconnect();
    std::this_thread::sleep_for(100ms);
}

TEST(TcpSSCore, tcpSSComms_rx)
{
    std::this_thread::sleep_for(400ms);
    // std::atomic<int> ServerCounter{0};
    std::atomic<int> CommCounter{0};
    // std::atomic<size_t> len{0};
    helics::ActionMessage act;
    std::string host = "127.0.0.1";
    helics::tcp::TcpCommsSS comm;
    comm.loadTargetInfo(host, "");
    std::mutex actguard;
    auto srv = AsioContextManager::getContextPointer();
    auto contextLoop = srv->startContextLoop();
    comm.setCallback([&CommCounter, &act, &actguard](const helics::ActionMessage& message) {
        ++CommCounter;
        std::scoped_lock lock(actguard);
        act = message;
    });
    comm.setBrokerPort(helics::network::DEFAULT_TCPSS_PORT);
    comm.setName("tests");
    comm.setServerMode(true);

    bool connected = comm.connect();
    ASSERT_TRUE(connected);

    auto txconn = gmlc::networking::TcpConnection::create(srv->getBaseContext(),
                                                          host,
                                                          TCP_BROKER_PORT_STRING,
                                                          1024);
    auto res = txconn->waitUntilConnected(1000ms);
    ASSERT_EQ(res, true);

    ASSERT_TRUE(txconn->isConnected());

    helics::ActionMessage cmd(helics::CMD_ACK);
    std::string buffer = cmd.packetize();

    txconn->send(buffer);

    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(CommCounter, 1);
    std::scoped_lock lock(actguard);
    EXPECT_TRUE(act.action() == helics::action_message_def::action_t::cmd_ack);
    txconn->close();
    comm.disconnect();
    std::this_thread::sleep_for(100ms);
}

TEST(TcpSSCore, tcpSSComm_transmit_through)
{
    std::this_thread::sleep_for(400ms);
    std::atomic<int> counter{0};
    std::atomic<int> counter2{0};
    guarded<helics::ActionMessage> act;
    guarded<helics::ActionMessage> act2;
    auto srv = AsioContextManager::getContextPointer();
    auto contextLoop = srv->startContextLoop();

    std::string host = "localhost";
    helics::tcp::TcpCommsSS comm;
    helics::tcp::TcpCommsSS comm2;
    comm.loadTargetInfo(host, host);
    // comm2 is the broker
    comm2.loadTargetInfo(host, std::string());

    comm.setBrokerPort(helics::network::DEFAULT_TCPSS_PORT);
    comm.setName("tests");
    comm.setServerMode(false);
    comm2.setName("test2");
    comm2.setPortNumber(helics::network::DEFAULT_TCPSS_PORT);
    comm2.setServerMode(true);

    comm.setCallback([&counter, &act](const helics::ActionMessage& message) {
        ++counter;
        act = message;
    });
    comm2.setCallback([&counter2, &act2](const helics::ActionMessage& message) {
        ++counter2;
        act2 = message;
    });
    // need to launch the connection commands at the same time since they depend on each other in
    // this case
    auto connected_fut = std::async(std::launch::async, [&comm] { return comm.connect(); });
    bool connected1 = comm2.connect();
    ASSERT_TRUE(connected1);
    bool connected2 = connected_fut.get();
    if (!connected2) {  // lets just try again if it is not connected
        connected2 = comm.connect();
    }
    ASSERT_TRUE(connected2);

    comm.transmit(helics::parent_route_id, helics::CMD_ACK);
    std::this_thread::sleep_for(250ms);
    if (counter2 != 1) {
        std::this_thread::sleep_for(500ms);
    }
    ASSERT_EQ(counter2, 1);
    EXPECT_TRUE(act2.lock()->action() == helics::action_message_def::action_t::cmd_ack);

    comm2.disconnect();
    EXPECT_TRUE(!comm2.isConnected());
    comm.disconnect();
    EXPECT_TRUE(!comm.isConnected());

    std::this_thread::sleep_for(100ms);
}

TEST(TcpSSCore, tcpSSComm_transmit_add_route)
{
    std::this_thread::sleep_for(500ms);
    std::atomic<int> counter{0};
    std::atomic<int> counter2{0};
    std::atomic<int> counter3{0};

    std::string host = "localhost";
    helics::tcp::TcpCommsSS comm;
    helics::tcp::TcpCommsSS comm2;
    helics::tcp::TcpCommsSS comm3;
    auto srv = AsioContextManager::getContextPointer();
    auto contextLoop = srv->startContextLoop();
    comm.loadTargetInfo(host, host);
    comm2.loadTargetInfo(host, std::string());
    comm3.loadTargetInfo(host, host);

    comm.setBrokerPort(helics::network::DEFAULT_TCPSS_PORT);
    comm.setName("tests");
    comm.setServerMode(false);
    comm2.setName("broker");
    comm2.setServerMode(true);
    comm3.setName("test3");
    comm3.setServerMode(false);
    comm3.setBrokerPort(helics::network::DEFAULT_TCPSS_PORT);

    comm2.setPortNumber(helics::network::DEFAULT_TCPSS_PORT);

    guarded<helics::ActionMessage> act;
    guarded<helics::ActionMessage> act2;
    guarded<helics::ActionMessage> act3;

    comm.setCallback([&counter, &act](const helics::ActionMessage& message) {
        ++counter;
        act = message;
    });
    comm2.setCallback([&counter2, &act2](const helics::ActionMessage& message) {
        ++counter2;
        act2 = message;
    });
    comm3.setCallback([&counter3, &act3](const helics::ActionMessage& message) {
        ++counter3;
        act3 = message;
    });

    // need to launch the connection commands at the same time since they depend on each other in
    // this case auto connected_fut = std::async(std::launch::async, [&comm] {return comm.connect();
    // });

    bool connected = comm2.connect();
    ASSERT_TRUE(connected);
    // connected = connected_fut.get();
    connected = comm.connect();
    ASSERT_TRUE(connected);
    connected = comm3.connect();
    ASSERT_TRUE(connected);
    comm.transmit(helics::route_id(0), helics::CMD_ACK);

    std::this_thread::sleep_for(250ms);
    ASSERT_EQ(counter2, 1);
    EXPECT_TRUE(act2.lock()->action() == helics::action_message_def::action_t::cmd_ack);

    comm3.transmit(helics::route_id(0), helics::CMD_ACK);

    std::this_thread::sleep_for(250ms);
    ASSERT_EQ(counter2, 2);
    EXPECT_TRUE(act2.lock()->action() == helics::action_message_def::action_t::cmd_ack);

    comm2.addRoute(helics::route_id(3), comm3.getAddress());

    comm2.transmit(helics::route_id(3), helics::CMD_ACK);

    std::this_thread::sleep_for(250ms);
    if (counter3 != 1) {
        std::this_thread::sleep_for(250ms);
    }
    ASSERT_EQ(counter3, 1);
    EXPECT_TRUE(act3.lock()->action() == helics::action_message_def::action_t::cmd_ack);

    comm2.addRoute(helics::route_id(4), comm.getAddress());

    comm2.transmit(helics::route_id(4), helics::CMD_ACK);

    std::this_thread::sleep_for(250ms);
    ASSERT_EQ(counter, 1);
    EXPECT_TRUE(act.lock()->action() == helics::action_message_def::action_t::cmd_ack);

    comm.disconnect();
    comm3.disconnect();
    comm2.disconnect();
    std::this_thread::sleep_for(100ms);
}

TEST(TcpSSCore, tcpSSComm_registration_priority)
{
    std::promise<void> txPaused;
    std::promise<void> registrationQueued;
    std::promise<helics::ActionMessage> ackReceived;
    auto paused = txPaused.get_future();
    auto queued = registrationQueued.get_future();
    auto acknowledged = ackReceived.get_future();

    helics::tcp::TcpCommsSS broker;
    helics::tcp::TcpCommsSS client;
    // Destroy the promise before the comms objects so even a failed assertion releases TX.
    std::promise<void> resumeTx;
    auto resume = resumeTx.get_future().share();

    broker.loadTargetInfo("127.0.0.1", "");
    broker.setName("broker");
    broker.setServerMode(true);
    broker.setPortNumber(TCP_BROKER_PORT_ALT);
    broker.setFlag("allow_outgoing", false);  // Require the route to use the accepted socket.
    broker.setTimeout(2s);

    // Pause the transmit loop on a message to an unknown route.
    broker.setLoggingCallback([&txPaused, resume](int, std::string_view, std::string_view message) {
        if (message.starts_with("(tcpss) unknown message destination message dropped ack")) {
            txPaused.set_value();
            resume.wait();
        }
    });
    broker.setCallback([&broker, &registrationQueued](const helics::ActionMessage& message) {
        if (message.action() == helics::CMD_REG_BROKER) {
            helics::route_id route(1);
            broker.addRoute(route, message.getString(0));
            helics::ActionMessage ack(helics::CMD_BROKER_ACK);
            ack.name(message.name());
            broker.transmit(route, std::move(ack));
            registrationQueued.set_value();
        }
    });

    client.loadTargetInfo("127.0.0.1", "127.0.0.1");
    client.setName("client");
    client.setServerMode(false);
    client.setBrokerPort(TCP_BROKER_PORT_ALT);
    client.setTimeout(2s);
    client.setCallback([&ackReceived](helics::ActionMessage&& message) {
        if (message.action() == helics::CMD_BROKER_ACK) {
            ackReceived.set_value(std::move(message));
        }
    });

    ASSERT_TRUE(broker.connect());
    broker.transmit(helics::route_id(99), helics::CMD_ACK);
    ASSERT_EQ(paused.wait_for(5s), std::future_status::ready);

    ASSERT_TRUE(client.connect());
    helics::ActionMessage registration(helics::CMD_REG_BROKER);
    registration.name(client.getAddress());
    registration.setStringData(client.getAddress());
    client.transmit(helics::parent_route_id, registration);
    ASSERT_EQ(queued.wait_for(5s), std::future_status::ready);

    // The connection information, route request and ACK are all queued before TX resumes.
    resumeTx.set_value();
    ASSERT_EQ(acknowledged.wait_for(5s), std::future_status::ready);
    EXPECT_EQ(acknowledged.get().name(), client.getAddress());

    client.disconnect();
    broker.disconnect();
}

TEST(TcpSSCore, tcpSSCore_initialization)
{
    std::this_thread::sleep_for(400ms);
    std::atomic<int> counter{0};
    std::string initializationString = "-f 1 --name=core1";
    auto core = helics::CoreFactory::create(helics::CoreType::TCP_SS, initializationString);

    ASSERT_TRUE(core);
    EXPECT_TRUE(core->isConfigured());
    auto srv = AsioContextManager::getContextPointer();
    auto contextLoop = srv->startContextLoop();

    auto server = gmlc::networking::TcpServer::create(srv->getBaseContext(),
                                                      "localhost",
                                                      helics::network::DEFAULT_TCPSS_PORT);
    std::vector<char> data(1024);
    std::atomic<size_t> len{0};
    server->setDataCall(
        [&data, &counter, &len](const gmlc::networking::TcpConnection::pointer& /*unused*/,
                                const char* data_rec,
                                size_t data_Size) {
            std::copy(data_rec, data_rec + data_Size, data.begin() + len);
            len += data_Size;
            ++counter;
            return len.load();
        });
    auto started = server->start();

    EXPECT_TRUE(started);
    std::this_thread::sleep_for(100ms);
    bool connected = core->connect();
    EXPECT_TRUE(connected);

    if (connected) {
        int cnt = 0;
        while (counter == 0) {
            std::this_thread::sleep_for(100ms);
            ++cnt;
            if (cnt > 30) {
                break;
            }
        }
        EXPECT_GE(counter, 1);

        EXPECT_GT(len, 32U);
        helics::ActionMessage connectionMessage;
        helics::ActionMessage registrationMessage;
        auto used = connectionMessage.depacketize(data.data(), static_cast<int>(len.load()));
        if (used < len.load()) {
            auto use2 = registrationMessage.depacketize(data.data() + used,
                                                        static_cast<int>(len.load() - used));
            if (use2 == 0) {
                while (counter != 2) {
                    std::this_thread::sleep_for(100ms);
                    ++cnt;
                    if (cnt > 30) {
                        break;
                    }
                }
            }
            registrationMessage.depacketize(data.data() + used,
                                            static_cast<int>(len.load() - used));
        } else {
            while (counter != 2) {
                std::this_thread::sleep_for(100ms);
                ++cnt;
                if (cnt > 30) {
                    break;
                }
            }
            registrationMessage.depacketize(data.data() + used,
                                            static_cast<int>(len.load() - used));
        }
        EXPECT_EQ(connectionMessage.name(), "core1");
        EXPECT_TRUE(connectionMessage.action() ==
                    helics::action_message_def::action_t::cmd_protocol);

        EXPECT_EQ(registrationMessage.name(), "core1");
        EXPECT_TRUE(registrationMessage.action() ==
                    helics::action_message_def::action_t::cmd_reg_broker);
    }
    core->disconnect();
    server->close();
    core = nullptr;
    helics::CoreFactory::cleanUpCores(100ms);
}

/** test case checks default values and makes sure they all mesh together
also tests the automatic port determination for cores
*/

TEST(TcpSSCore, tcpSSCore_core_broker_default)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    std::string initializationString = "-f 1";

    auto broker = helics::BrokerFactory::create(helics::CoreType::TCP_SS, initializationString);
    ASSERT_TRUE(broker);
    auto core = helics::CoreFactory::create(helics::CoreType::TCP_SS, initializationString);
    ASSERT_TRUE(core);
    bool connected = broker->isConnected();
    EXPECT_TRUE(connected);
    connected = core->connect();
    EXPECT_TRUE(connected);

    auto ccore = static_cast<helics::tcp::TcpCoreSS*>(core.get());
    // this will test the automatic port allocation
    EXPECT_EQ(ccore->getAddress(), ccore->getIdentifier());
    core->disconnect();
    broker->disconnect();
    core = nullptr;
    broker = nullptr;
    helics::CoreFactory::cleanUpCores(100ms);
    helics::BrokerFactory::cleanUpBrokers(100ms);
}

TEST(TcpSSCore, commFactory)
{
    auto comm = helics::CommFactory::create("tcpss");
    auto comm2 = helics::CommFactory::create(helics::CoreType::TCP_SS);

    EXPECT_TRUE(dynamic_cast<helics::tcp::TcpCommsSS*>(comm.get()) != nullptr);
    EXPECT_TRUE(dynamic_cast<helics::tcp::TcpCommsSS*>(comm2.get()) != nullptr);
}
