/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include "../application_api/testFixtures.hpp"
#include "helics/common/JsonProcessingFunctions.hpp"
#include "helics/core/core-exceptions.hpp"

#include "gtest/gtest.h"
#include <complex>

/** these test cases test out the value converters
 */
#include "helics/application_api.hpp"
#include "helics/network/test/TestBroker.h"
#include "helics/network/test/TestComms.h"
#include "helics/network/test/TestCore.h"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>

#define CORE_TYPE_TO_TEST helics::CoreType::TEST

// the state a broker reports for one of the cores it knows
static std::string coreState(helics::Broker& brk, const std::string& coreName)
{
    auto state = helics::fileops::loadJsonStr(brk.query(brk.getIdentifier(), "current_state"));
    for (const auto& core : state["cores"]) {
        if (core["attributes"]["name"] == coreName) {
            return core["state"].get<std::string>();
        }
    }
    return "missing";
}

// wait until a condition holds, for at most the given time; returns whether it held
template<typename Condition>
static bool waitForCondition(Condition condition,
                             std::chrono::milliseconds timeout,
                             std::chrono::milliseconds poll = std::chrono::milliseconds(20))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!condition()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(poll);
    }
    return true;
}

TEST(broker_timeout, configured_timeout_is_not_shortened)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=10s --tick=500ms");
    ASSERT_TRUE(brk->connect());

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "timeout_units_core";
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier() + " --timeout=20s";
    helics::Federate fed("timeout_units_federate", fedInfo);
    fed.enterExecutingMode();

    auto core = std::dynamic_pointer_cast<helics::testcore::TestCore>(fed.getCorePointer());
    ASSERT_TRUE(core);
    auto comms = core->getCommsObjectPointer();
    comms->pauseComms(true);
    // Several broker heartbeats may pass without a reply, but not its 10 s timeout.
    EXPECT_FALSE(brk->waitForDisconnect(std::chrono::seconds(3)));
    comms->pauseComms(false);

    EXPECT_TRUE(brk->isConnected());
    EXPECT_TRUE(core->isConnected());
    if (brk->isConnected() && core->isConnected()) {
        EXPECT_EQ(fed.requestTime(1.0), helics::Time(1.0));
    }
    fed.finalize();
    brk->disconnect();
}

TEST(broker_timeout, core_fail_timeout)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=100ms --tick 30ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "c1";

    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreName = "c2";
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    Fed1->finalize();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    bool val = brk->waitForDisconnect(std::chrono::milliseconds(1000));
    if (!val) {
        val = brk->waitForDisconnect(std::chrono::milliseconds(2000));
    }
    if (!val) {
        brk->waitForDisconnect(std::chrono::milliseconds(1000));
    }
    EXPECT_TRUE(val);
    core->disconnect();
    Fed2->finalize();
}
// this test is exactly like the previous one except the core was specified with no_ping so it won't
// fail
TEST(broker_timeout, core_fail_timeout_no_ping_ci_skip)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=200ms --tick 50ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "c1";

    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreName = "c2";
    fedInfo.coreInitString = "--slow_responding";

    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    Fed1->finalize();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    bool val = brk->waitForDisconnect(std::chrono::milliseconds(2000));
    EXPECT_FALSE(val);
    brk->disconnect();

    core->disconnect();
    Fed1->finalize();
    Fed2->finalize();
}

// this test is exactly like the previous one except the core was specified with debugging so it
// won't fail
TEST(broker_timeout, core_fail_debugging_ci_skip)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=200ms --tick 50ms ");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "c1";

    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreName = "c2";
    fedInfo.coreInitString = "--debugging";

    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    Fed1->finalize();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    bool val = brk->waitForDisconnect(std::chrono::milliseconds(2000));
    EXPECT_FALSE(val);
    brk->disconnect();

    core->disconnect();
    Fed1->finalize();
    Fed2->finalize();
}

// this test is similar in concept to the previous two but using --disable_timer flag
TEST(broker_timeout, core_fail_timeout_no_timer_ci_skip)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--timeout=200ms --tick 50ms --disable_timer");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "c1";

    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreName = "c2";

    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    Fed1->finalize();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    bool val = brk->waitForDisconnect(std::chrono::milliseconds(2000));
    EXPECT_FALSE(val);
    brk->disconnect();

    core->disconnect();
    Fed1->finalize();
    Fed2->finalize();
}

// a broker that never sees an idle tick must still notice a core that stopped responding
TEST(broker_timeout, core_fail_timeout_with_traffic)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=500ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "ctraffic1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreName = "ctraffic2";
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    fedInfo.coreName = "ctraffic3";
    auto Fed3 = std::make_shared<helics::Federate>("test3", fedInfo);

    auto& pub1 = Fed1->registerGlobalPublication<double>("traffic1");
    auto& pub2 = Fed2->registerGlobalPublication<double>("traffic2");
    Fed1->registerSubscription("traffic2");
    Fed2->registerSubscription("traffic1");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed2->enterExecutingModeComplete();

    // keep values and time messages flowing through the broker in every tick period
    std::atomic<bool> stop{false};
    std::atomic<int> steps{0};
    auto traffic = [&stop, &steps](helics::ValueFederate* fed, helics::Publication* pub) {
        try {
            while (!stop.load()) {
                pub->publish(fed->getCurrentTime());
                fed->requestNextStep();
                ++steps;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        catch (const helics::HelicsException&) {
            // the federation errors once the lost core is detected
            stop = true;
        }
    };
    std::thread traffic1(traffic, Fed1.get(), &pub1);
    std::thread traffic2(traffic, Fed2.get(), &pub2);

    EXPECT_TRUE(waitForCondition([&steps]() { return steps.load() >= 20; },
                                 std::chrono::milliseconds(5000)));
    auto core = Fed3->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    bool val = brk->waitForDisconnect(std::chrono::milliseconds(6000));
    EXPECT_TRUE(val);
    stop.store(true);
    if (!val) {
        brk->disconnect();
    }
    traffic1.join();
    traffic2.join();
    core->disconnect();
    Fed1->finalize();
    Fed2->finalize();
    Fed3->finalize();
}

// a core with steady traffic of its own must still notice that its broker is gone
TEST(broker_timeout, broker_fail_timeout_with_core_traffic)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "cbtraffic1";
    fedInfo.coreInitString = "--timeout=1s --tick=200ms";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    auto& pub1 = Fed1->registerGlobalPublication<double>("btraffic1");
    Fed1->enterExecutingMode();

    // the federate has no dependencies, so its core grants it on its own and stays busy
    std::atomic<int> steps{0};
    std::atomic<bool> errored{false};
    std::atomic<bool> stop{false};
    std::thread traffic([&]() {
        try {
            while (!stop.load()) {
                pub1.publish(Fed1->getCurrentTime());
                Fed1->requestNextStep();
                ++steps;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        catch (const helics::HelicsException&) {
            errored.store(true);
        }
    });

    EXPECT_TRUE(waitForCondition([&steps]() { return steps.load() >= 20; },
                                 std::chrono::milliseconds(5000)));
    auto tbrk = std::dynamic_pointer_cast<helics::testcore::TestBroker>(brk);
    ASSERT_TRUE(tbrk);
    tbrk->getCommsObjectPointer()->haltComms();  // the broker goes silent

    // detection takes at most two timeouts and a tick
    EXPECT_TRUE(
        waitForCondition([&errored]() { return errored.load(); }, std::chrono::milliseconds(6000)));
    stop.store(true);
    traffic.join();
    Fed1->finalize();
    brk->disconnect();
}

// a broker that has handled one lost core must still notice the next one
TEST(broker_timeout, core_fail_timeout_second_core)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "csecond1";
    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreName = "csecond2";
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    fedInfo.coreName = "csecond3";
    auto Fed3 = std::make_shared<helics::Federate>("test3", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed2->enterExecutingModeComplete();

    // a clean disconnect first, so the lost cores are handled as disconnects
    Fed1->finalize();

    auto core2 = Fed2->getCorePointer();
    auto tcr2 = std::dynamic_pointer_cast<helics::testcore::TestCore>(core2);
    EXPECT_TRUE(tcr2);
    tcr2->getCommsObjectPointer()->haltComms();
    tcr2.reset();

    // let the broker detect and drop the first lost core
    EXPECT_TRUE(waitForCondition([&brk]() { return coreState(*brk, "csecond2") == "disconnected"; },
                                 std::chrono::milliseconds(10000)));
    EXPECT_TRUE(brk->isConnected());

    auto core3 = Fed3->getCorePointer();
    auto tcr3 = std::dynamic_pointer_cast<helics::testcore::TestCore>(core3);
    EXPECT_TRUE(tcr3);
    tcr3->getCommsObjectPointer()->haltComms();
    tcr3.reset();

    bool val = brk->waitForDisconnect(std::chrono::milliseconds(10000));
    EXPECT_TRUE(val);
    if (!val) {
        brk->disconnect();
    }
    core2->disconnect();
    core3->disconnect();
    Fed2->finalize();
    Fed3->finalize();
}

TEST(broker_timeout, core_fail_error)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--timeout=200ms --tick 50ms");
    brk->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.coreName = "c3";

    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreName = "c4";
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed1->registerPublication("p1", "double");
    Fed2->registerSubscription("test1/p1");
    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed1->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    EXPECT_THROW(Fed2->requestTime(1.0), helics::HelicsException);
    core->disconnect();
    Fed2->finalize();
    Fed1->finalize();
}

#ifdef HELICS_ENABLE_ZMQ_CORE
TEST(broker_timeout, maintain_connection_ci_skip)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::ZMQ, "--timeout=100ms");
    brk->connect();

    helics::FederateInfo fedInfo(helics::CoreType::ZMQ);
    fedInfo.coreName = "c3";
    fedInfo.setProperty(HELICS_PROPERTY_TIME_DELTA, 0.01);
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    Fed1->registerGlobalPublication<std::string>("pub1");
    auto& sub1 = Fed1->registerSubscription("pub1");
    sub1.setDefault(std::string("String1"));

    Fed1->enterExecutingMode();
    int counter = 50;
    while (counter > 0) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        --counter;
    }
    EXPECT_TRUE(brk->isConnected());
    EXPECT_TRUE(Fed1->getCorePointer()->isConnected());
    Fed1->finalize();
    brk->waitForDisconnect();
}
#endif

TEST(broker_timeout, max_duration)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--maxcosimduration=300ms --tick 50ms");
    brk->connect();
    // the query is just to force the thread to be operating
    auto str = brk->query(brk->getIdentifier(), "exists");
    EXPECT_EQ(str, "true");

    auto res = brk->waitForDisconnect(std::chrono::milliseconds(900));
    if (!res) {
        // this may get to this condition in some slower CI test systems
        res = brk->waitForDisconnect(std::chrono::milliseconds(500));
    }
    EXPECT_TRUE(res);
    if (!res) {
        brk->disconnect();
    }
}

TEST(broker_timeout, max_duration_core)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--maxcosimduration=300ms --tick 50ms");
    brk->connect();
    // the query is just to force the thread to be operating
    auto str = brk->query(brk->getIdentifier(), "exists");
    EXPECT_EQ(str, "true");

    auto core = helics::CoreFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    EXPECT_TRUE(core->connect());
    auto res = core->waitForDisconnect(std::chrono::milliseconds(600));
    if (!res) {
        res = core->waitForDisconnect(std::chrono::milliseconds(400));
    }
    EXPECT_TRUE(res);
    if (!res) {
        brk->disconnect();
    }
}
