/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include "../application_api/testFixtures.hpp"
#include "../sequencing_tests/sequencingHelpers.hpp"
#include "helics/common/JsonProcessingFunctions.hpp"
#include "helics/core/core-exceptions.hpp"

#include "gtest/gtest.h"
#include <complex>

/** these test cases test out the value converters
 */
#include "helics/application_api.hpp"
#include "helics/core/ActionMessage.hpp"
#include "helics/core/CommonCore.hpp"
#include "helics/core/CoreBroker.hpp"
#include "helics/network/test/TestComms.h"
#include "helics/network/test/TestCore.h"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#define CORE_TYPE_TO_TEST helics::CoreType::TEST

// the state a broker reports for one of the cores it knows
static std::string coreState(helics::Broker& brk, const std::string& coreName)
{
    auto reply = brk.query(brk.getIdentifier(), "current_state");
    if (reply.starts_with('#')) {
        // the broker no longer answers queries
        return reply;
    }
    auto state = helics::fileops::loadJsonStr(reply);
    for (const auto& core : state["cores"]) {
        if (core["attributes"]["name"] == coreName) {
            return core["state"].get<std::string>();
        }
    }
    return "missing";
}

// the state a broker reports for a federate
static std::string federateState(helics::Broker& broker, std::string_view name)
{
    auto state =
        helics::fileops::loadJsonStr(broker.query(broker.getIdentifier(), "current_state"));
    for (const auto& fed : state["federates"]) {
        if (fed["attributes"]["name"].get<std::string>() == name) {
            return fed["state"].get<std::string>();
        }
    }
    return std::string{};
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

// wait until a counter has not changed for 100 ms, for at most the given time
static bool waitForCountToSettle(const std::atomic<int>& count, std::chrono::milliseconds timeout)
{
    int last{-1};
    return waitForCondition(
        [&count, &last]() {
            const int now = count.load();
            const bool settled = (now == last);
            last = now;
            return settled;
        },
        timeout,
        std::chrono::milliseconds(100));
}

// counts the trace lines of a broker or core that contain a given string
template<typename Source>
static std::shared_ptr<std::atomic<int>> countTraceLines(Source& source, const std::string& part)
{
    auto count = std::make_shared<std::atomic<int>>(0);
    auto callback = [count,
                     part](int /*level*/, std::string_view /*source*/, std::string_view message) {
        if (message.find(part) != std::string_view::npos) {
            ++(*count);
        }
    };
    if constexpr (std::is_base_of_v<helics::Core, Source>) {
        source.setLoggingCallback(helics::gLocalCoreId, callback);
    } else {
        source.setLoggingCallback(callback);
    }
    source.setLoggingLevel(HELICS_LOG_LEVEL_TRACE);
    return count;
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
    // hold everything the broker sends, so it goes silent without disconnecting
    auto held = helics::delayMessages(brk.get(), 0, 8000);

    // detection takes at most two timeouts and a tick
    EXPECT_TRUE(
        waitForCondition([&errored]() { return errored.load(); }, std::chrono::milliseconds(6000)));
    stop.store(true);
    traffic.join();
    held.wait();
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

// a reentrant federate that comes back on a new core before the broker has noticed that its old
// core is gone replaces the old connection, and the later timeout is not an error
TEST(broker_timeout, reentrant_rejoin_before_core_fail)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=2s --tick=200ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "cearly1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreName = "cearly2";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in1 = Fed1->registerSubscription("early2");
    Fed2->registerGlobalPublication<double>("early2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    // rejoin right away, well inside the broker timeout
    fedInfo.coreName = "cearly3";
    fedInfo.coreInitString = "--dynamic --broker=" + brk->getIdentifier();
    std::unique_ptr<helics::ValueFederate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = std::make_unique<helics::ValueFederate>("test2", fedInfo));
    if (Fed2Redo) {
        auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("early2");
        EXPECT_NO_THROW(Fed2Redo->enterExecutingMode());
        if (Fed2Redo->getCurrentMode() == helics::Federate::Modes::EXECUTING) {
            pub2redo.publish(-7.25);
            Fed2Redo->requestTimeAsync(5.0);
            helics::Time granted{helics::timeZero};
            EXPECT_NO_THROW(granted = Fed1->requestTime(5.0));
            EXPECT_GT(granted, helics::timeZero);
            EXPECT_DOUBLE_EQ(in1.getDouble(), -7.25);
            Fed2Redo->requestTimeComplete();
        }
        Fed2Redo->finalize();
    }

    // the old core's timeout passes; it is dropped as a disconnect and does not end the federation
    EXPECT_TRUE(waitForCondition([&brk]() { return coreState(*brk, "cearly2") == "disconnected"; },
                                 std::chrono::milliseconds(10000)));
    EXPECT_TRUE(brk->isConnected());
    EXPECT_NO_THROW(Fed1->requestTime(10.0));
    Fed1->finalize();
    core->disconnect();
    brk->disconnect();
}

// a second process with the same reentrant name is refused while the first one is still connected
TEST(broker_timeout, reentrant_rejoin_while_connected)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=2s --tick=200ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "clive1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreName = "clive2";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    auto& in1 = Fed1->registerSubscription("live2");
    auto& pub2 = Fed2->registerGlobalPublication<double>("live2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    fedInfo.coreName = "clive3";
    fedInfo.coreInitString = "--dynamic --broker=" + brk->getIdentifier();
    EXPECT_THROW(helics::ValueFederate("test2", fedInfo), helics::RegistrationFailure);

    // the first one is untouched
    pub2.publish(3.5);
    Fed2->requestTimeAsync(2.0);
    EXPECT_GT(Fed1->requestTime(2.0), helics::timeZero);
    EXPECT_DOUBLE_EQ(in1.getDouble(), 3.5);
    EXPECT_EQ(Fed2->requestTimeComplete(), 2.0);
    Fed2->finalize();
    Fed1->finalize();
    brk->disconnect();
}

// the old instance leaves cleanly, but its disconnect reaches the broker only after the new
// registration; the core still answers the ping, and the registration goes through
TEST(broker_timeout, reentrant_rejoin_disconnect_after_registration)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=2s --tick=200ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "cslow1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    // on the same core, which stays up after it leaves
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in1 = Fed1->registerSubscription("slow2");
    Fed2->registerGlobalPublication<double>("slow2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(Fed2->getCorePointer());
    ASSERT_TRUE(tcr);
    auto comms = tcr->getCommsObjectPointer();
    // hold back what the core sends so its disconnect arrives after the new registration
    auto disconnects = countTraceLines(*tcr, "|| cmd:disconnect");
    auto registrations = countTraceLines(*brk, "reg_fed:test2");
    comms->pauseComms(true);
    Fed2->finalizeAsync();
    EXPECT_TRUE(waitForCondition([&disconnects]() { return disconnects->load() >= 1; },
                                 std::chrono::milliseconds(2000)));

    fedInfo.coreName = "cslow2";
    fedInfo.coreInitString = "--dynamic --broker=" + brk->getIdentifier();
    auto redo = std::async(std::launch::async, [&fedInfo]() {
        return std::make_unique<helics::ValueFederate>("test2", fedInfo);
    });
    EXPECT_TRUE(waitForCondition([&registrations]() { return registrations->load() >= 1; },
                                 std::chrono::milliseconds(2000)));
    comms->pauseComms(false);

    std::unique_ptr<helics::ValueFederate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = redo.get());
    Fed2->finalizeComplete();
    if (Fed2Redo) {
        auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("slow2");
        EXPECT_NO_THROW(Fed2Redo->enterExecutingMode());
        if (Fed2Redo->getCurrentMode() == helics::Federate::Modes::EXECUTING) {
            pub2redo.publish(4.5);
            Fed2Redo->requestTimeAsync(5.0);
            EXPECT_GT(Fed1->requestTime(5.0), helics::timeZero);
            EXPECT_DOUBLE_EQ(in1.getDouble(), 4.5);
            Fed2Redo->requestTimeComplete();
        }
        Fed2Redo->finalize();
    }
    Fed1->finalize();
    brk->disconnect();
}

// a reentrant federate under a subbroker registers again through that subbroker on a new core
// before its old core is found to be lost
TEST(broker_timeout, reentrant_rejoin_before_core_fail_subbroker)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=30s --tick=200ms");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=2s --tick=200ms --broker=" +
                                                 brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "csubearly1";
    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "csubearly2";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    fedInfo.coreName = "csubearly3";
    fedInfo.coreInitString = "--dynamic --broker=" + sub->getIdentifier();
    std::unique_ptr<helics::Federate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = std::make_unique<helics::Federate>("test2", fedInfo));
    if (Fed2Redo) {
        EXPECT_NO_THROW(Fed2Redo->enterExecutingMode());
    }
    // the subbroker dropped the old core and told the root
    EXPECT_EQ(coreState(*sub, "csubearly2"), "disconnected");
    EXPECT_EQ(coreState(*brk, "csubearly2"), "disconnected");
    EXPECT_TRUE(brk->isConnected());
    EXPECT_NO_THROW(Fed1->requestTime(2.0));
    if (Fed2Redo) {
        Fed2Redo->finalize();
    }
    Fed1->finalize();
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
}

// the subbroker that dropped the old instance tells the root on the normal queue, while the new
// registration goes up on the priority queue; a disconnect of the old registration that reaches
// the root after the new one must leave the federate connected
TEST(broker_timeout, reentrant_rejoin_late_disconnect_subbroker)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=30s --tick=200ms");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=2s --tick=200ms --broker=" +
                                                 brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "csublate1";
    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "csublate2";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();
    tcr.reset();

    fedInfo.coreName = "csublate3";
    fedInfo.coreInitString = "--dynamic --broker=" + sub->getIdentifier();
    auto Fed2Redo = std::make_unique<helics::Federate>("test2", fedInfo);
    Fed2Redo->enterExecutingMode();

    // the state and id the root reports for the federate
    auto rootFederate = [&brk]() {
        auto state = helics::fileops::loadJsonStr(brk->query("root", "current_state"));
        for (const auto& fed : state["federates"]) {
            if (fed["attributes"]["name"] == "test2") {
                return std::make_pair(fed["state"].get<std::string>(),
                                      fed["attributes"]["id"].get<int>());
            }
        }
        return std::make_pair(std::string("missing"), -1);
    };
    ASSERT_TRUE(waitForCondition(
        [&]() {
            const auto state = rootFederate().first;
            return state != "disconnected" && state != "missing";
        },
        std::chrono::milliseconds(2000)));
    // the disconnect of the first registration, numbered 1 by the root, arrives late
    helics::ActionMessage late(helics::CMD_DISCONNECT_FED);
    late.source_id = helics::GlobalFederateId(rootFederate().second);
    late.dest_id = helics::parent_broker_id;
    late.counter = 1;
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    root->addActionMessage(late);
    // an ordered query is handled after the injected disconnect
    brk->query("root", "current_state", HELICS_SEQUENCING_MODE_ORDERED);
    EXPECT_NE(rootFederate().first, "disconnected");

    Fed2Redo->finalize();
    Fed1->finalize();
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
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

// losing a core whose federates are all reentrant is treated as a disconnect so they can rejoin,
// and their dependents get the time disconnect
static void loseReentrantCoreAndRejoin(const std::string& tag, const std::string& brokerArgs)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=500ms " + brokerArgs);
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "crent1" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreName = "crent2" + tag;
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in1 = Fed1->registerSubscription("pub2");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);

    auto cms = tcr->getCommsObjectPointer();
    cms->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    // wait for the broker to detect the lost core
    EXPECT_TRUE(
        waitForCondition([&brk,
                          &tag]() { return coreState(*brk, "crent2" + tag) == "disconnected"; },
                         std::chrono::milliseconds(4000)));
    EXPECT_TRUE(brk->isConnected());
    EXPECT_NE(Fed1->getCurrentMode(), helics::Federate::Modes::ERROR_STATE);
    // the broker sends the time disconnect of the lost federate, so Fed1 does not wait for it
    Fed1->requestTimeAsync(1.0);
    EXPECT_TRUE(waitForCondition([&Fed1]() { return Fed1->isAsyncOperationCompleted(); },
                                 std::chrono::milliseconds(4000)));

    fedInfo.coreName = "crent3" + tag;
    fedInfo.coreInitString = "--dynamic --broker=" + brk->getIdentifier();
    std::unique_ptr<helics::ValueFederate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = std::make_unique<helics::ValueFederate>("test2", fedInfo));
    if (Fed2Redo && brk->isConnected()) {
        auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("pub2");
        Fed2Redo->enterExecutingMode();
        pub2redo.publish(-19.45);
        Fed2Redo->requestTimeAsync(5.0);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTimeComplete()), 1.0);
        helics::Time granted{helics::timeZero};
        EXPECT_NO_THROW(granted = Fed1->requestTime(5.0));
        EXPECT_GT(granted, helics::timeZero);
        EXPECT_DOUBLE_EQ(in1.getDouble(), -19.45);
        Fed2Redo->requestTimeComplete();
        Fed2Redo->finalize();
    }
    Fed1->finalize();
    core->disconnect();
    brk->disconnect();
}

TEST(broker_timeout, reentrant_core_fail_rejoin)
{
    loseReentrantCoreAndRejoin("", "");
}

// the lost federate is disconnected for its dependents too, and still rejoins
TEST(broker_timeout, reentrant_core_fail_rejoin_lost_connection_flag)
{
    loseReentrantCoreAndRejoin("flag", "--disconnect_on_lost_connection");
}

// lose the core of one federate under a subbroker that also holds a federate on another core;
// subArgs sets the subbroker timers: with its default 30 s timeout only the root can see the loss
// within the test, with a shorter one than the root the subbroker sees it first
static void
    loseCoreUnderSubbroker(const std::string& tag, const std::string& subArgs, bool reentrant)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=1s --tick=200ms");
    brk->connect();
    auto sub =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                      "--dynamic --broker=" + brk->getIdentifier() + " " + subArgs);
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "csubroot" + tag;
    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "csubother" + tag;
    auto Fed3 = std::make_shared<helics::Federate>("test3", fedInfo);

    fedInfo.coreName = "csublost" + tag;
    if (reentrant) {
        fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    }
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    if (reentrant) {
        // wait for both brokers to drop the lost core
        EXPECT_TRUE(waitForCondition(
            [&brk, &sub, &tag]() {
                return coreState(*brk, "csublost" + tag) == "disconnected" &&
                    coreState(*sub, "csublost" + tag) == "disconnected";
            },
            std::chrono::milliseconds(15000)));
        EXPECT_TRUE(brk->isConnected());
        EXPECT_TRUE(sub->isConnected());
        EXPECT_EQ(coreState(*brk, "csublost" + tag), "disconnected");
        EXPECT_EQ(coreState(*sub, "csublost" + tag), "disconnected");
    } else {
        EXPECT_TRUE(brk->waitForDisconnect(std::chrono::milliseconds(15000)));
    }
    Fed1->finalize();
    Fed3->finalize();
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
}

// a lost core whose federates are all reentrant is a disconnect also under a subbroker, even
// though another federate of that subbroker is not reentrant
TEST(broker_timeout, reentrant_core_fail_subbroker)
{
    // only the root can see the loss
    loseCoreUnderSubbroker("rt", "", true);
}

TEST(broker_timeout, reentrant_core_fail_subbroker_detects)
{
    // the subbroker sees the loss first
    loseCoreUnderSubbroker("st", "--timeout=1s --tick=200ms", true);
}

// losing a core with a federate that is not reentrant under a subbroker still errors
TEST(broker_timeout, core_fail_subbroker_error)
{
    loseCoreUnderSubbroker("re", "", false);
    loseCoreUnderSubbroker("se", "--timeout=1s --tick=200ms", false);
}

// a subbroker of an earlier version passes a lost connection up to the root addressed to
// parent_broker_id, also when the root asked it about the loss; the root ends the federation
// as it did before rather than ignoring it
TEST(broker_timeout, core_fail_subbroker_error_from_older_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=30s");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreInitString = "-f 1 --broker=" + brk->getIdentifier();
    fedInfo.coreName = "colderroot";
    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);
    fedInfo.coreInitString = "-f 1 --broker=" + sub->getIdentifier();
    fedInfo.coreName = "coldersub";
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);
    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    int coreId{-1};
    auto state = helics::fileops::loadJsonStr(brk->query("root", "current_state"));
    for (const auto& core : state["cores"]) {
        if (core["attributes"]["name"] == "coldersub") {
            coreId = core["attributes"]["id"].get<int>();
        }
    }
    ASSERT_GT(coreId, 0);
    helics::ActionMessage lost(helics::CMD_CONNECTION_ERROR);
    lost.source_id = helics::GlobalFederateId(coreId);
    lost.dest_id = helics::parent_broker_id;
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    root->addActionMessage(lost);

    EXPECT_TRUE(brk->waitForDisconnect(std::chrono::milliseconds(5000)));
    Fed1->finalize();
    Fed2->finalize();
    sub->disconnect();
    brk->disconnect();
}

// a dynamic subbroker, levels below the root, is told by the root that its only core is lost; it
// stays up for the federate to rejoin through it and leaves once the rest of the federation is
// done. With more than one level a federate on the first subbroker leaves first, so the subbrokers
// in between have nothing left either
static void loseOnlyCoreOfSubbroker(const std::string& tag, bool rejoin, int levels = 1)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=200ms -f 2");
    brk->connect();
    std::vector<std::shared_ptr<helics::Broker>> subs;
    for (int ii = 0; ii < levels; ++ii) {
        const auto& parent = subs.empty() ? brk : subs.back();
        subs.push_back(
            helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                          "--dynamic --broker=" + parent->getIdentifier()));
        subs.back()->connect();
    }
    auto sub = subs.back();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "onlyroot" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fedInfo.coreName = "onlysub" + tag;
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    std::unique_ptr<helics::ValueFederate> Fed3;
    if (levels > 1) {
        fedInfo.coreName = "onlymid" + tag;
        fedInfo.coreInitString = "--broker=" + subs.front()->getIdentifier();
        fedInfo.setFlagOption(HELICS_FLAG_REENTRANT, false);
        Fed3 = std::make_unique<helics::ValueFederate>("fed3", fedInfo);
        Fed3->enterExecutingModeAsync();
    }
    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in2 = Fed1->registerSubscription("pub2");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    if (Fed3) {
        Fed3->enterExecutingModeComplete();
        Fed3->finalize();
    }

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    EXPECT_TRUE(waitForCondition([&brk]() { return federateState(*brk, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(8000),
                                 std::chrono::milliseconds(200)));
    EXPECT_TRUE(sub->isConnected());
    EXPECT_TRUE(brk->isConnected());

    if (rejoin) {
        helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
        fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                                  sub->getIdentifier());
        std::unique_ptr<helics::ValueFederate> Fed2Redo;
        EXPECT_NO_THROW(Fed2Redo = std::make_unique<helics::ValueFederate>("fed2", fedInfo2));
        if (Fed2Redo) {
            auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("pub2");
            EXPECT_NO_THROW(Fed2Redo->enterExecutingMode());
            pub2redo.publish(-4.5);
            Fed2Redo->requestTimeAsync(5.0);
            EXPECT_GT(Fed1->requestTime(5.0), helics::timeZero);
            EXPECT_DOUBLE_EQ(in2.getDouble(), -4.5);
            Fed2Redo->requestTimeComplete();
            Fed2Redo->finalize();
        }
    }
    Fed1->finalize();
    // with nothing else left the root lets the subbrokers go and all finish
    for (auto& subbroker : subs) {
        EXPECT_TRUE(subbroker->waitForDisconnect(std::chrono::milliseconds(3000)));
    }
    EXPECT_TRUE(brk->waitForDisconnect(std::chrono::milliseconds(3000)));
    core->disconnect();
    for (auto& subbroker : subs) {
        subbroker->disconnect();
    }
    brk->disconnect();
}

TEST(broker_timeout, reentrant_fed_lost_only_core_of_subbroker_rejoin)
{
    loseOnlyCoreOfSubbroker("rj", true);
}

TEST(broker_timeout, reentrant_fed_lost_only_core_of_subbroker_no_rejoin)
{
    loseOnlyCoreOfSubbroker("nr", false);
}

TEST(broker_timeout, reentrant_fed_lost_only_core_two_subbrokers_down_rejoin)
{
    loseOnlyCoreOfSubbroker("rj2", true, 2);
}

TEST(broker_timeout, reentrant_fed_lost_only_core_two_subbrokers_down_no_rejoin)
{
    loseOnlyCoreOfSubbroker("nr2", false, 2);
}

// a core that stopped past the timeout (its process was frozen, say) runs again and leaves; the
// subbroker already dropped it and must stay up for the federate to rejoin through it
TEST(broker_timeout, reentrant_fed_late_disconnect_of_dropped_core)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=200ms -f 2");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "latedisroot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fedInfo.coreName = "latedissub";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in2 = Fed1->registerSubscription("pub2");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    const auto coreId = tcr->getGlobalId();
    tcr->getCommsObjectPointer()->haltComms();  // the core stops answering
    tcr.reset();

    EXPECT_TRUE(waitForCondition([&brk]() { return federateState(*brk, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(8000)));
    EXPECT_TRUE(sub->isConnected());

    // what the core sends once it runs again and leaves
    auto tsub = std::dynamic_pointer_cast<helics::CoreBroker>(sub);
    ASSERT_TRUE(tsub);
    helics::ActionMessage bye(helics::CMD_DISCONNECT);
    bye.source_id = coreId;
    bye.dest_id = helics::parent_broker_id;
    tsub->addActionMessage(bye);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_TRUE(sub->isConnected());

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    std::unique_ptr<helics::ValueFederate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = std::make_unique<helics::ValueFederate>("fed2", fedInfo2));
    if (Fed2Redo) {
        auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("pub2");
        EXPECT_NO_THROW(Fed2Redo->enterExecutingMode());
        pub2redo.publish(-4.5);
        Fed2Redo->requestTimeAsync(5.0);
        EXPECT_GT(Fed1->requestTime(5.0), helics::timeZero);
        EXPECT_DOUBLE_EQ(in2.getDouble(), -4.5);
        Fed2Redo->requestTimeComplete();
        Fed2Redo->finalize();
    }
    Fed1->finalize();
    EXPECT_TRUE(sub->waitForDisconnect(std::chrono::milliseconds(3000)));
    EXPECT_TRUE(brk->waitForDisconnect(std::chrono::milliseconds(3000)));
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
}

// a subbroker that loses its parent ends, so its process can exit and be started again
TEST(broker_timeout, subbroker_that_lost_its_parent_terminates)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=200ms -f 1");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=200ms --broker=" +
                                                 brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "lostparentcore";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    Fed1->registerGlobalPublication<double>("pub1");
    Fed1->enterExecutingMode();

    // hold everything the root sends, so the parent stops answering
    auto held = helics::delayMessages(brk.get(), 0, 4000);

    EXPECT_TRUE(sub->waitForDisconnect(std::chrono::milliseconds(8000)));
    EXPECT_FALSE(sub->isConnected());
    Fed1->getCorePointer()->disconnect();
    sub->disconnect();
    held.wait();
    brk->disconnect();
}

// without --dynamic the subbroker still leaves with its last core
TEST(broker_timeout, reentrant_fed_lost_only_core_of_static_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms -f 2");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "staticroot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fedInfo.coreName = "staticsub";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    EXPECT_TRUE(sub->waitForDisconnect(std::chrono::milliseconds(6000)));
    EXPECT_TRUE(brk->isConnected());
    Fed1->finalize();
    EXPECT_TRUE(brk->waitForDisconnect(std::chrono::milliseconds(3000)));
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
}

// lose the core of a federate that is not reentrant while two others depend on it; with
// --disconnect_on_lost_connection the lost federate is disconnected and the others keep going
static void loseCoreWithFlag(const std::string& tag, bool flag)
{
    const std::string flagArg = flag ? " --disconnect_on_lost_connection" : "";
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms" + flagArg);
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cflag1" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    fedInfo.coreName = "cflag3" + tag;
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    fedInfo.coreName = "cflaglost" + tag;
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed2->registerGlobalPublication<double>("pflag2");
    Fed1->registerSubscription("pflag2");
    Fed3->registerSubscription("pflag2");

    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    if (flag) {
        // both wait on the lost federate until the broker finds it gone, then carry on
        for (int step = 1; step <= 5; ++step) {
            Fed3->requestTimeAsync(step);
            EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
            EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTimeComplete()), step);
        }
        EXPECT_TRUE(brk->isConnected());
        EXPECT_EQ(coreState(*brk, "cflaglost" + tag), "disconnected");
    } else {
        EXPECT_THROW(Fed1->requestTime(1.0), helics::HelicsException);
    }
    Fed1->finalize();
    Fed3->finalize();
    core->disconnect();
    brk->disconnect();
}

// with --disconnect_on_lost_connection the root would pass the loss down again, but an older
// subbroker sends it straight back, so the two would pass it between them; the root cannot
// disconnect federates it does not know, so it ends the federation as before
TEST(broker_timeout, core_fail_subbroker_error_from_older_subbroker_with_option)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--timeout=30s --disconnect_on_lost_connection");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreInitString = "-f 1 --broker=" + brk->getIdentifier();
    fedInfo.coreName = "colderoptroot";
    auto Fed1 = std::make_shared<helics::Federate>("test1", fedInfo);
    fedInfo.coreInitString = "-f 1 --broker=" + sub->getIdentifier();
    fedInfo.coreName = "colderoptsub";
    auto Fed2 = std::make_shared<helics::Federate>("test2", fedInfo);
    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    int coreId{-1};
    auto state = helics::fileops::loadJsonStr(brk->query("root", "current_state"));
    for (const auto& core : state["cores"]) {
        if (core["attributes"]["name"] == "colderoptsub") {
            coreId = core["attributes"]["id"].get<int>();
        }
    }
    ASSERT_GT(coreId, 0);
    helics::ActionMessage lost(helics::CMD_CONNECTION_ERROR);
    lost.source_id = helics::GlobalFederateId(coreId);
    lost.dest_id = helics::parent_broker_id;
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    root->addActionMessage(lost);

    EXPECT_TRUE(brk->waitForDisconnect(std::chrono::milliseconds(5000)));
    Fed1->finalize();
    Fed2->finalize();
    sub->disconnect();
    brk->disconnect();
}

TEST(broker_timeout, lost_connection_disconnect)
{
    loseCoreWithFlag("on", true);
}

TEST(broker_timeout, lost_connection_error_without_flag)
{
    loseCoreWithFlag("off", false);
}

// the same under a subbroker; rootArgs and subArgs say which broker has the flag. Only the root
// pings the cores, so the root finds the loss and the subbroker decides on it
static void loseCoreUnderSubbrokerWithFlag(const std::string& tag,
                                           const std::string& rootArgs,
                                           const std::string& subArgs)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms " + rootArgs);
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--broker=" + brk->getIdentifier() + " " + subArgs);
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "csflagroot" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "csflagother" + tag;
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    fedInfo.coreName = "csflaglost" + tag;
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed2->registerGlobalPublication<double>("psflag2");
    Fed1->registerSubscription("psflag2");
    Fed3->registerSubscription("psflag2");

    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    EXPECT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    for (int step = 1; step <= 5; ++step) {
        Fed3->requestTimeAsync(step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTimeComplete()), step);
    }
    EXPECT_TRUE(brk->isConnected());
    EXPECT_TRUE(sub->isConnected());
    EXPECT_EQ(coreState(*sub, "csflaglost" + tag), "disconnected");
    // the root learns of it from the subbroker
    EXPECT_TRUE(
        waitForCondition([&]() { return coreState(*brk, "csflaglost" + tag) == "disconnected"; },
                         std::chrono::milliseconds(10000)));
    Fed1->finalize();
    Fed3->finalize();
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
}

TEST(broker_timeout, lost_connection_disconnect_subbroker)
{
    // flag on the root, which tells the subbroker to disconnect the core
    loseCoreUnderSubbrokerWithFlag("root", "--disconnect_on_lost_connection", "");
    // flag on the subbroker only
    loseCoreUnderSubbrokerWithFlag("sub", "", "--disconnect_on_lost_connection");
}

// a core that holds no federate stops answering while the federation runs and nothing has left
// it before: it takes nothing with it, so the root drops it instead of ending the federation
static void loseCoreWithoutFederate(const std::string& tag, bool underSubbroker)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=1s --tick=200ms");
    brk->connect();
    std::shared_ptr<helics::Broker> sub;
    if (underSubbroker) {
        sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                            "--dynamic --broker=" + brk->getIdentifier());
        sub->connect();
    }
    auto& near = underSubbroker ? *sub : *brk;

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cnofedroot" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    fedInfo.coreInitString = "--broker=" + near.getIdentifier();
    fedInfo.coreName = "cnofedother" + tag;
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                            "cnofedlost" + tag,
                                            "--dynamic --broker=" + near.getIdentifier());
    ASSERT_TRUE(core->connect());
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();
    tcr.reset();

    waitForCondition(
        [&]() {
            return Fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE ||
                coreState(*brk, "cnofedlost" + tag) == "disconnected";
        },
        std::chrono::milliseconds(5000));
    ASSERT_NE(Fed1->getCurrentMode(), helics::Federate::Modes::ERROR_STATE);
    EXPECT_EQ(coreState(*brk, "cnofedlost" + tag), "disconnected");
    for (int step = 1; step <= 3; ++step) {
        Fed3->requestTimeAsync(step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTimeComplete()), step);
    }
    Fed1->finalize();
    Fed3->finalize();
    core->disconnect();
    if (underSubbroker) {
        sub->disconnect();
    }
    brk->disconnect();
}

TEST(broker_timeout, lost_core_without_federate_is_dropped)
{
    loseCoreWithoutFederate("root", false);
}

TEST(broker_timeout, lost_core_without_federate_is_dropped_subbroker)
{
    loseCoreWithoutFederate("sub", true);
}

// a core that registers and then stops answering before init, as one whose process died or that
// never got the broker's answer; the federation must not wait for it
static void loseCoreBeforeInit(const std::string& tag, bool underSubbroker, bool withFederate)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "-f2 --timeout=1s --tick=200ms");
    brk->connect();
    std::shared_ptr<helics::Broker> sub;
    if (underSubbroker) {
        sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                            "--timeout=1s --tick=200ms --broker=" +
                                                brk->getIdentifier());
        sub->connect();
    }
    auto& near = underSubbroker ? *sub : *brk;

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cdeadroot" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    Fed1->enterExecutingModeAsync();

    std::shared_ptr<helics::ValueFederate> deadFed;
    std::shared_ptr<helics::Core> core;
    if (withFederate) {
        fedInfo.coreInitString = "--broker=" + near.getIdentifier();
        fedInfo.coreName = "cdead" + tag;
        deadFed = std::make_shared<helics::ValueFederate>("test2", fedInfo);
        core = deadFed->getCorePointer();
    } else {
        core = helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                           "cdead" + tag,
                                           "--broker=" + near.getIdentifier());
        ASSERT_TRUE(core->connect());
    }
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();
    tcr.reset();

    std::shared_ptr<helics::ValueFederate> Fed2;
    if (!withFederate) {
        // what a retry does: the federate comes back on a new core
        fedInfo.coreInitString = "--broker=" + near.getIdentifier();
        fedInfo.coreName = "cnew" + tag;
        Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);
        Fed2->enterExecutingModeAsync();
    }
    const bool settled = waitForCondition(
        [&]() {
            return Fed1->isAsyncOperationCompleted() ||
                Fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE;
        },
        std::chrono::milliseconds(10000));
    EXPECT_TRUE(settled);
    if (withFederate) {
        // its federate cannot be told apart from a broken one, so the federation errors
        EXPECT_THROW(Fed1->enterExecutingModeComplete(), helics::HelicsException);
    } else if (settled) {
        EXPECT_EQ(coreState(*brk, "cdead" + tag), "disconnected");
        Fed1->enterExecutingModeComplete();
        Fed2->enterExecutingModeComplete();
        for (int step = 1; step <= 3; ++step) {
            Fed2->requestTimeAsync(step);
            EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
            EXPECT_DOUBLE_EQ(static_cast<double>(Fed2->requestTimeComplete()), step);
        }
        Fed2->finalize();
    }
    Fed1->finalize();
    if (Fed2) {
        Fed2->finalize();
    }
    core->disconnect();
    if (underSubbroker) {
        sub->disconnect();
    }
    brk->disconnect();
}

TEST(broker_timeout, dead_core_before_init_is_dropped)
{
    loseCoreBeforeInit("root", false, false);
}

TEST(broker_timeout, dead_core_before_init_is_dropped_subbroker)
{
    loseCoreBeforeInit("sub", true, false);
}

TEST(broker_timeout, dead_core_with_federate_before_init_errors)
{
    loseCoreBeforeInit("fed", false, true);
}

// a core that is still alive may register its first federate long after it connected, also
// once another member has left; it answers the pings in between and is not dropped
static void registerFirstFederateLate(const std::string& tag, bool earlierLeave)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=1s --tick=200ms");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "clatefirst" + tag;
    auto Fed0 = std::make_shared<helics::ValueFederate>("test0", fedInfo);
    fedInfo.coreName = "clateroot" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    Fed0->enterExecutingModeAsync();
    Fed1->enterExecutingMode();
    Fed0->enterExecutingModeComplete();
    if (earlierLeave) {
        Fed0->finalize();
    }

    auto core = helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                            "clatecore" + tag,
                                            "--dynamic --broker=" + brk->getIdentifier());
    // the root keeps checking the core before it gets its federate; a core that answers its pings
    // must not be dropped, so wait for a few rounds of replies
    auto replies = countTraceLines(*brk, "cmd:ping reply");
    ASSERT_TRUE(core->connect());
    EXPECT_TRUE(waitForCondition([&replies]() { return replies->load() >= 12; },
                                 std::chrono::milliseconds(15000)));
    brk->setLoggingLevel(HELICS_LOG_LEVEL_WARNING);
    EXPECT_TRUE(brk->isConnected());
    EXPECT_EQ(coreState(*brk, "clatecore" + tag), "connected");

    fedInfo.coreInitString = "";
    fedInfo.coreName = "clatecore" + tag;
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);
    Fed2->enterExecutingMode();
    for (int step = 1; step <= 3; ++step) {
        Fed2->requestTimeAsync(step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed2->requestTimeComplete()), step);
    }
    EXPECT_NE(coreState(*brk, "clatecore" + tag), "disconnected");

    Fed2->finalize();
    Fed1->finalize();
    if (!earlierLeave) {
        Fed0->finalize();
    }
    core.reset();
    brk->disconnect();
}

TEST(broker_timeout, first_federate_registered_late)
{
    registerFirstFederateLate("alone", false);
}

TEST(broker_timeout, first_federate_registered_late_after_leave)
{
    registerFirstFederateLate("left", true);
}

// counts the commands a broker handles that are addressed to one core
static std::shared_ptr<std::atomic<int>> countCommandsTo(helics::Broker& broker,
                                                         helics::GlobalBrokerId coreId)
{
    auto count = std::make_shared<std::atomic<int>>(0);
    const std::string ending = " to " + std::to_string(coreId.baseValue());
    broker.setLoggingCallback(
        [count, ending](int /*level*/, std::string_view /*source*/, std::string_view message) {
            if (message.starts_with("|| cmd:") && message.ends_with(ending)) {
                ++(*count);
            }
        });
    broker.setLoggingLevel(HELICS_LOG_LEVEL_TRACE);
    return count;
}

// a core under a subbroker stops sending for longer than the timeout and then carries on. The
// subbroker has closed its route by then, so what is still sent to the core must be dropped
// instead of going to the root, which would send it back
TEST(broker_timeout, lost_core_resumes_under_subbroker)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                      "--timeout=1s --tick=200ms --disconnect_on_lost_connection");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cresumeroot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "cresumeother";
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    fedInfo.coreName = "cresumelost";
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed2->registerGlobalPublication<double>("presume2");
    Fed1->registerSubscription("presume2");
    Fed3->registerSubscription("presume2");

    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    auto toCore = countCommandsTo(*sub, tcr->getGlobalId());
    // the core still receives but nothing it sends gets out
    tcr->getCommsObjectPointer()->pauseComms();

    for (int step = 1; step <= 3; ++step) {
        Fed3->requestTimeAsync(step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTimeComplete()), step);
    }
    EXPECT_EQ(coreState(*sub, "cresumelost"), "disconnected");
    // the root learns of it from the subbroker
    EXPECT_TRUE(
        waitForCondition([&brk]() { return coreState(*brk, "cresumelost") == "disconnected"; },
                         std::chrono::milliseconds(10000)));

    // what the core held back goes out now, and it leaves; the subbroker acknowledges that
    tcr->getCommsObjectPointer()->pauseComms(false);
    core->disconnect();
    tcr.reset();
    // wait until what the core held back has been handled
    EXPECT_TRUE(waitForCountToSettle(*toCore, std::chrono::milliseconds(3000)));
    const int afterResume = toCore->load();
    for (int step = 4; step <= 6; ++step) {
        Fed3->requestTimeAsync(step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTimeComplete()), step);
    }
    // a fixed window: a message going round between the brokers would keep the count rising
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    // a handful of commands may be addressed to it; a message going round between the two
    // brokers shows as thousands and never stops
    EXPECT_LT(afterResume, 50);
    EXPECT_EQ(toCore->load(), afterResume);
    EXPECT_TRUE(brk->isConnected());
    EXPECT_TRUE(sub->isConnected());

    sub->setLoggingLevel(HELICS_LOG_LEVEL_WARNING);
    Fed1->finalize();
    Fed3->finalize();
    sub->disconnect();
    brk->disconnect();
}

// a core under a subbroker leaves cleanly while a message for it is still on its way
TEST(broker_timeout, late_message_for_core_that_left_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "clateroot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "clateother";
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    fedInfo.coreName = "clateleft";
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    auto tcr = std::dynamic_pointer_cast<helics::CommonCore>(Fed2->getCorePointer());
    ASSERT_TRUE(tcr);
    const auto coreId = tcr->getGlobalId();
    tcr.reset();
    auto toCore = countCommandsTo(*sub, coreId);

    Fed2->finalize();
    Fed2.reset();
    EXPECT_TRUE(
        waitForCondition([&sub]() { return coreState(*sub, "clateleft") == "disconnected"; },
                         std::chrono::milliseconds(2000)));

    // the root answers a ping the core sent just before it left
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    helics::ActionMessage late(helics::CMD_PING_REPLY);
    late.source_id = root->getGlobalId();
    late.dest_id = coreId;
    const int before = toCore->load();
    root->addActionMessage(late);

    for (int step = 1; step <= 3; ++step) {
        Fed3->requestTimeAsync(step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(step)), step);
        EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTimeComplete()), step);
    }
    EXPECT_TRUE(waitForCondition([&toCore, before]() { return toCore->load() > before; },
                                 std::chrono::milliseconds(2000)));
    // a fixed window: a message going round would be counted again within it
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    // the subbroker sees it once and drops it
    EXPECT_EQ(toCore->load() - before, 1);

    sub->setLoggingLevel(HELICS_LOG_LEVEL_WARNING);
    Fed1->finalize();
    Fed3->finalize();
    sub->disconnect();
    brk->disconnect();
}

// a reentrant federate under a subbroker is lost and then rejoins through the same subbroker
TEST(broker_timeout, reentrant_fed_lost_under_subbroker_ci_skip)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=3s --tick 100ms -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=3s --tick 100ms --broker=" +
                                                 brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "lost_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    // a federate that leaves cleanly so the lost one is disconnected instead of erroring
    fedInfo.coreName = "lost_c2";
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    fedInfo.coreName = "lost_c3";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed3 = std::make_shared<helics::ValueFederate>("fed3", fedInfo);

    auto& pub1 = Fed1->registerGlobalPublication<double>("pub1");
    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in3 = Fed1->registerSubscription("pub3");
    Fed3->registerSubscription("pub1");
    Fed3->registerGlobalPublication<double>("pub3");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed2->enterExecutingModeComplete();
    Fed2->finalize();

    auto core = Fed3->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    // wait for the root broker to drop the lost federate; poll slowly, the broker skips timer
    // ticks while it is getting messages
    ASSERT_TRUE(waitForCondition([&brk]() { return federateState(*brk, "fed3") == "disconnected"; },
                                 std::chrono::milliseconds(20000),
                                 std::chrono::milliseconds(2500)));
    // the subbroker should know as well
    EXPECT_EQ(federateState(*sub, "fed3"), "disconnected");

    // fed1 still waits on the lost federate until it comes back
    Fed1->requestTimeAsync(1.0);

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    helics::ValueFederate Fed3Redo("fed3", fedInfo2);
    auto& in1redo = Fed3Redo.registerSubscription("pub1");
    auto& pub3redo = Fed3Redo.registerGlobalPublication<double>("pub3");
    EXPECT_NO_THROW(Fed3Redo.enterExecutingMode());

    pub3redo.publish(-19.45);
    Fed3Redo.requestTimeAsync(2.0);
    EXPECT_EQ(Fed1->requestTimeComplete(), 1.0);
    EXPECT_DOUBLE_EQ(in3.getDouble(), -19.45);

    pub1.publish(19.45);
    Fed1->requestTimeAsync(2.0);
    EXPECT_EQ(Fed3Redo.requestTimeComplete(), 1.0);
    EXPECT_DOUBLE_EQ(in1redo.getDouble(), 19.45);
    EXPECT_EQ(Fed3Redo.requestTime(2.0), 2.0);
    EXPECT_EQ(Fed1->requestTimeComplete(), 2.0);

    Fed1->finalize();
    Fed3Redo.finalize();
    core->disconnect();
    Fed3->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a reentrant federate under a subbroker is lost and comes back on a core connected straight to
// the root, which records it against the subbroker
TEST(broker_timeout, reentrant_fed_lost_under_subbroker_rejoins_at_root)
{
    // the root finds the loss and leaves the decision to the subbroker, which has its default
    // timeout
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=200ms -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "lostroot_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    // keeps the subbroker up
    fedInfo.coreName = "lostroot_c2";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    fedInfo.coreName = "lostroot_c3";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed3 = std::make_shared<helics::ValueFederate>("fed3", fedInfo);

    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in3 = Fed1->registerSubscription("pub3");
    Fed3->registerGlobalPublication<double>("pub3");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed2->enterExecutingModeComplete();

    auto core = Fed3->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    ASSERT_TRUE(waitForCondition([&brk]() { return federateState(*brk, "fed3") == "disconnected"; },
                                 std::chrono::milliseconds(10000),
                                 std::chrono::milliseconds(1000)));

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::ValueFederate Fed3Redo("fed3", fedInfo2);
    auto& pub3redo = Fed3Redo.registerGlobalPublication<double>("pub3");
    EXPECT_NO_THROW(Fed3Redo.enterExecutingMode());

    pub3redo.publish(-19.45);
    Fed3Redo.requestTimeAsync(2.0);
    EXPECT_EQ(Fed1->requestTime(2.0), 1.0);
    EXPECT_DOUBLE_EQ(in3.getDouble(), -19.45);
    Fed3Redo.requestTimeComplete();

    Fed3Redo.finalize();
    Fed2->finalize();
    Fed1->finalize();
    core->disconnect();
    Fed3->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a reentrant federate under a subbroker rejoins before the loss of its old core is noticed; the
// subbroker checks the old core when the federate registers again, the root does not notice
TEST(broker_timeout, reentrant_fed_rejoin_before_loss_under_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=60s -f 2");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=2s --tick=200ms --broker=" +
                                                 brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "early_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);

    fedInfo.coreName = "early_c2";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    auto& pub1 = Fed1->registerGlobalPublication<double>("pub1");
    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in2 = Fed1->registerSubscription("pub2");
    Fed2->registerSubscription("pub1");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // this will terminate communications abruptly
    tcr.reset();

    Fed1->requestTimeAsync(1.0);

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    helics::ValueFederate Fed2Redo("fed2", fedInfo2);
    auto& in1redo = Fed2Redo.registerSubscription("pub1");
    auto& pub2redo = Fed2Redo.registerGlobalPublication<double>("pub2");
    EXPECT_NO_THROW(Fed2Redo.enterExecutingMode());

    pub2redo.publish(-19.45);
    Fed2Redo.requestTimeAsync(2.0);
    // fed1 only gets a grant once the new registration is used, so do not wait for the root's
    // 60 s timeout to find out
    if (!waitForCondition([&Fed1]() { return Fed1->isAsyncOperationCompleted(); },
                          std::chrono::milliseconds(5000),
                          std::chrono::milliseconds(100))) {
        ADD_FAILURE() << "fed1 got no grant after the rejoin";
        brk->disconnect();
        return;
    }
    EXPECT_EQ(Fed1->requestTimeComplete(), 1.0);
    EXPECT_DOUBLE_EQ(in2.getDouble(), -19.45);

    pub1.publish(19.45);
    Fed1->requestTimeAsync(2.0);
    EXPECT_EQ(Fed2Redo.requestTimeComplete(), 1.0);
    EXPECT_DOUBLE_EQ(in1redo.getDouble(), 19.45);
    EXPECT_EQ(Fed2Redo.requestTime(2.0), 2.0);
    EXPECT_EQ(Fed1->requestTimeComplete(), 2.0);
    // both brokers still see the federate that came back
    EXPECT_NE(federateState(*brk, "fed2"), "disconnected");
    EXPECT_NE(federateState(*sub, "fed2"), "disconnected");

    Fed1->finalize();
    Fed2Redo.finalize();
    core->disconnect();
    Fed2->finalize();
    sub->disconnect();
    brk->disconnect();
}

// the id a broker reports for a federate
static int federateId(helics::Broker& broker, std::string_view name)
{
    auto state =
        helics::fileops::loadJsonStr(broker.query(broker.getIdentifier(), "current_state"));
    for (const auto& fed : state["federates"]) {
        if (fed["attributes"]["name"].get<std::string>() == name) {
            return fed["attributes"]["id"].get<int>();
        }
    }
    return -1;
}

// a disconnect sent up for the old registration of a reentrant federate under a subbroker
// reaches the root only after the federate has registered again
TEST(broker_timeout, reentrant_fed_late_disconnect_under_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "late_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);

    // a federate that keeps the subbroker up
    fedInfo.coreName = "late_c2";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);

    fedInfo.coreName = "late_c3";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    auto& pub1 = Fed1->registerGlobalPublication<double>("pub1");
    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in2 = Fed1->registerSubscription("pub2");
    Fed2->registerSubscription("pub1");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();
    // the subbroker marks it disconnected and tells the root, numbered with the registration
    Fed2->finalize();
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    helics::ValueFederate Fed2Redo("fed2", fedInfo2);
    auto& in1redo = Fed2Redo.registerSubscription("pub1");
    auto& pub2redo = Fed2Redo.registerGlobalPublication<double>("pub2");
    EXPECT_NO_THROW(Fed2Redo.enterExecutingMode());
    // make sure the new links have reached both cores
    Fed2Redo.query("root", "global_flush");

    // the root numbered the first registration 1; its disconnect arrives late
    helics::ActionMessage late(helics::CMD_DISCONNECT_FED);
    late.source_id = helics::GlobalFederateId(federateId(*brk, "fed2"));
    late.counter = 1;
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    root->addActionMessage(late);

    pub2redo.publish(-19.45);
    Fed2Redo.requestTimeAsync(2.0);
    EXPECT_EQ(Fed1->requestTime(2.0), 2.0);
    EXPECT_EQ(Fed2Redo.requestTimeComplete(), 2.0);
    EXPECT_DOUBLE_EQ(in2.getDouble(), -19.45);

    pub1.publish(19.45);
    Fed2Redo.requestTimeAsync(3.0);
    EXPECT_EQ(Fed1->requestTime(3.0), 3.0);
    EXPECT_EQ(Fed2Redo.requestTimeComplete(), 3.0);
    EXPECT_DOUBLE_EQ(in1redo.getDouble(), 19.45);
    // the root still sees the federate that came back
    EXPECT_NE(federateState(*brk, "fed2"), "disconnected");

    FedX->finalize();
    Fed1->finalize();
    Fed2Redo.finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a reentrant federate under a subbroker is refused on a new core while its old instance still
// runs, and comes back once the old instance has left
TEST(broker_timeout, reentrant_fed_old_instance_leaves_under_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "old_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);

    // the old core holds the reentrant federate and one that stays
    fedInfo.coreName = "old_c2";
    fedInfo.coreInitString = "-f 2 --broker=" + sub->getIdentifier();
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    auto& pub1 = Fed1->registerGlobalPublication<double>("pub1");
    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in2 = Fed1->registerSubscription("pub2");
    Fed2->registerSubscription("pub1");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    // the old instance is still running
    fedInfo2.coreName = "old_c3";
    EXPECT_THROW(helics::ValueFederate("fed2", fedInfo2), helics::RegistrationFailure);
    auto refusedCore = helics::CoreFactory::findCore("old_c3");
    if (refusedCore) {
        refusedCore->disconnect();
    }

    Fed2->finalize();
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);
    fedInfo2.coreName = "old_c4";
    helics::ValueFederate Fed2Redo("fed2", fedInfo2);
    auto& in1redo = Fed2Redo.registerSubscription("pub1");
    auto& pub2redo = Fed2Redo.registerGlobalPublication<double>("pub2");
    EXPECT_NO_THROW(Fed2Redo.enterExecutingMode());
    Fed2Redo.query("root", "global_flush");
    EXPECT_NE(federateState(*sub, "fed2"), "disconnected");
    EXPECT_NE(federateState(*brk, "fed2"), "disconnected");

    pub2redo.publish(-19.45);
    Fed2Redo.requestTimeAsync(2.0);
    EXPECT_EQ(Fed1->requestTime(2.0), 2.0);
    EXPECT_EQ(Fed2Redo.requestTimeComplete(), 2.0);
    EXPECT_DOUBLE_EQ(in2.getDouble(), -19.45);

    pub1.publish(19.45);
    Fed2Redo.requestTimeAsync(3.0);
    EXPECT_EQ(Fed1->requestTime(3.0), 3.0);
    EXPECT_EQ(Fed2Redo.requestTimeComplete(), 3.0);
    EXPECT_DOUBLE_EQ(in1redo.getDouble(), 19.45);

    FedX->finalize();
    Fed1->finalize();
    Fed2Redo.finalize();
    sub->disconnect();
    brk->disconnect();
}

// as reentrant_rejoin_disconnect_after_registration, with both cores under a subbroker that
// holds the new registration
TEST(broker_timeout, reentrant_fed_disconnect_after_registration_under_subbroker)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=2s --tick=200ms");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=2s --tick=200ms --broker=" +
                                                 brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "subslow1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);

    // the old core holds the reentrant federate and one that stays
    fedInfo.coreName = "subslow2";
    fedInfo.coreInitString = "-f 2 --broker=" + sub->getIdentifier();
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    Fed1->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& in2 = Fed1->registerSubscription("pub2");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();

    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(Fed2->getCorePointer());
    ASSERT_TRUE(tcr);
    auto comms = tcr->getCommsObjectPointer();
    // hold back what the core sends so its disconnect arrives after the new registration
    auto disconnects = countTraceLines(*tcr, "|| cmd:disconnect");
    // the subbroker holds the new registration
    auto registrations = countTraceLines(*sub, "reg_fed:fed2");
    comms->pauseComms(true);
    Fed2->finalizeAsync();
    EXPECT_TRUE(waitForCondition([&disconnects]() { return disconnects->load() >= 1; },
                                 std::chrono::milliseconds(2000)));

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    fedInfo2.coreName = "subslow3";
    auto redo = std::async(std::launch::async, [&fedInfo2]() {
        return std::make_unique<helics::ValueFederate>("fed2", fedInfo2);
    });
    EXPECT_TRUE(waitForCondition([&registrations]() { return registrations->load() >= 1; },
                                 std::chrono::milliseconds(2000)));
    comms->pauseComms(false);

    std::unique_ptr<helics::ValueFederate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = redo.get());
    Fed2->finalizeComplete();
    if (Fed2Redo) {
        auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("pub2");
        EXPECT_NO_THROW(Fed2Redo->enterExecutingMode());
        if (Fed2Redo->getCurrentMode() == helics::Federate::Modes::EXECUTING) {
            pub2redo.publish(-4.5);
            Fed2Redo->requestTimeAsync(5.0);
            EXPECT_GT(Fed1->requestTime(5.0), helics::timeZero);
            EXPECT_DOUBLE_EQ(in2.getDouble(), -4.5);
            Fed2Redo->requestTimeComplete();
        }
        Fed2Redo->finalize();
    }
    FedX->finalize();
    Fed1->finalize();
    sub->disconnect();
    brk->disconnect();
}

// the root drops a lost core that is connected through a subbroker; the subbroker then closes
// its route to that core. The test comms keep the core alive for as long as a route to it exists
TEST(broker_timeout, subbroker_closes_route_of_core_dropped_by_root)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "croutefirst";
    auto Fed0 = std::make_shared<helics::ValueFederate>("test0", fedInfo);
    fedInfo.coreName = "crouteroot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "crouteother";
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    fedInfo.coreName = "croutelost";
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed0->enterExecutingModeAsync();
    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed0->enterExecutingModeComplete();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    // once a member has left, the root takes a lost core as disconnected and tells the subbroker
    Fed0->finalize();
    Fed0.reset();
    EXPECT_TRUE(
        waitForCondition([&brk]() { return coreState(*brk, "croutefirst") == "disconnected"; },
                         std::chrono::milliseconds(2000)));

    auto core = Fed2->getCorePointer();
    std::weak_ptr<helics::Core> lostCore = core;
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();
    tcr.reset();

    waitForCondition([&sub]() { return coreState(*sub, "croutelost") == "disconnected"; },
                     std::chrono::milliseconds(5000));
    EXPECT_EQ(coreState(*brk, "croutelost"), "disconnected");
    EXPECT_EQ(coreState(*sub, "croutelost"), "disconnected");
    EXPECT_TRUE(brk->isConnected());

    core->disconnect();
    core.reset();
    Fed2.reset();
    for (int wait = 0; wait < 50 && !lostCore.expired(); ++wait) {
        helics::CoreFactory::cleanUpCores(std::chrono::milliseconds(100));
    }
    EXPECT_TRUE(lostCore.expired());

    EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(1.0)), 1.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTime(1.0)), 1.0);
    Fed1->finalize();
    Fed3->finalize();
    sub->disconnect();
    brk->disconnect();
}

// the same for a core that only stopped sending for a while: once the route is closed, what the
// subbroker still sends to the core when it carries on must not go round through the root
TEST(broker_timeout, core_dropped_by_root_resumes_under_subbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--timeout=1s --tick=200ms");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cdropfirst";
    auto Fed0 = std::make_shared<helics::ValueFederate>("test0", fedInfo);
    fedInfo.coreName = "cdroproot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "cdropother";
    auto Fed3 = std::make_shared<helics::ValueFederate>("test3", fedInfo);
    fedInfo.coreName = "cdroplost";
    auto Fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);

    Fed0->enterExecutingModeAsync();
    Fed1->enterExecutingModeAsync();
    Fed3->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed0->enterExecutingModeComplete();
    Fed1->enterExecutingModeComplete();
    Fed3->enterExecutingModeComplete();

    Fed0->finalize();
    Fed0.reset();
    EXPECT_TRUE(
        waitForCondition([&brk]() { return coreState(*brk, "cdropfirst") == "disconnected"; },
                         std::chrono::milliseconds(2000)));

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    auto toCore = countCommandsTo(*sub, tcr->getGlobalId());
    tcr->getCommsObjectPointer()->pauseComms();
    waitForCondition([&sub]() { return coreState(*sub, "cdroplost") == "disconnected"; },
                     std::chrono::milliseconds(5000));
    EXPECT_EQ(coreState(*brk, "cdroplost"), "disconnected");
    EXPECT_EQ(coreState(*sub, "cdroplost"), "disconnected");

    tcr->getCommsObjectPointer()->pauseComms(false);
    core->disconnect();
    tcr.reset();
    // wait until what the core held back has been handled
    EXPECT_TRUE(waitForCountToSettle(*toCore, std::chrono::milliseconds(3000)));
    const int afterResume = toCore->load();
    EXPECT_DOUBLE_EQ(static_cast<double>(Fed1->requestTime(1.0)), 1.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(Fed3->requestTime(1.0)), 1.0);
    // a fixed window: a message going round between the brokers would keep the count rising
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    EXPECT_LT(afterResume, 50);
    EXPECT_EQ(toCore->load(), afterResume);
    EXPECT_TRUE(brk->isConnected());
    EXPECT_TRUE(sub->isConnected());

    sub->setLoggingLevel(HELICS_LOG_LEVEL_WARNING);
    Fed1->finalize();
    Fed3->finalize();
    sub->disconnect();
    brk->disconnect();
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

// after another member has left cleanly, a lost core with a federate that is not reentrant is
// taken as one that finished without its disconnect getting through; the federate that depends on
// it is told it is gone and steps on instead of waiting for it for ever
static void loseCoreAfterLeave(const std::string& tag, bool underSubbroker)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=1s --tick=200ms");
    brk->connect();
    std::shared_ptr<helics::Broker> sub;
    if (underSubbroker) {
        sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                            "--dynamic --broker=" + brk->getIdentifier());
        sub->connect();
    }
    auto& near = underSubbroker ? *sub : *brk;

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cleaveroot" + tag;
    auto FedC = std::make_shared<helics::ValueFederate>("testc", fedInfo);
    auto& inB = FedC->registerSubscription("pleave" + tag);
    fedInfo.coreInitString = "--broker=" + near.getIdentifier();
    fedInfo.coreName = "cleaveleft" + tag;
    auto FedA = std::make_shared<helics::ValueFederate>("testa", fedInfo);
    fedInfo.coreName = "cleavelost" + tag;
    auto FedB = std::make_shared<helics::ValueFederate>("testb", fedInfo);
    auto& pubB = FedB->registerGlobalPublication<double>("pleave" + tag);

    FedC->enterExecutingModeAsync();
    FedA->enterExecutingModeAsync();
    FedB->enterExecutingMode();
    FedC->enterExecutingModeComplete();
    FedA->enterExecutingModeComplete();
    pubB.publish(3.5);
    FedB->requestTimeAsync(1.0);
    EXPECT_EQ(FedC->requestTime(1.0), 1.0);
    FedB->requestTimeComplete();
    EXPECT_DOUBLE_EQ(inB.getDouble(), 3.5);
    FedA->finalize();
    EXPECT_TRUE(
        waitForCondition([&near,
                          &tag]() { return coreState(near, "cleaveleft" + tag) == "disconnected"; },
                         std::chrono::milliseconds(5000)));

    auto core = FedB->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();
    tcr.reset();

    // without the time disconnect testc waits for testb for ever
    FedC->requestTimeAsync(3.0);
    EXPECT_TRUE(waitForCondition([&FedC]() { return FedC->isAsyncOperationCompleted(); },
                                 std::chrono::milliseconds(15000)));
    if (FedC->isAsyncOperationCompleted()) {
        EXPECT_EQ(FedC->requestTimeComplete(), 3.0);
        EXPECT_EQ(FedC->requestTime(4.0), 4.0);
    } else {
        FedC->getCorePointer()->localError(FedC->getID(), -1, "no grant");
    }
    EXPECT_TRUE(brk->isConnected());
    try {
        FedC->finalize();
    }
    catch (const helics::HelicsException&) {
        // the federate may already be in an error state
        ;
    }
    core->disconnect();
    if (underSubbroker) {
        sub->disconnect();
    }
    brk->disconnect();
}

TEST(broker_timeout, lost_core_after_clean_leave_disconnects_federate)
{
    loseCoreAfterLeave("root", false);
}

// wait for an async call of a federate, for at most the given time
static bool asyncDone(helics::Federate& fed, int waitMs = 5000)
{
    return waitForCondition([&fed]() { return fed.isAsyncOperationCompleted(); },
                            std::chrono::milliseconds(waitMs));
}

// fed2 (reentrant, on its own core) moves through the brokers named in path ("root", "sub1",
// "sub2"); fedx stays under sub1 and exchanges a value with fed2 after every move. With halt,
// fed2's first instance is lost (its comms halted) instead of leaving; with pending, the others
// are waiting in a time request while fed2 comes back
static void rejoinAlong(const std::string& tag,
                        const std::vector<std::string>& path,
                        const std::string& rootArgs = "",
                        bool halt = false,
                        bool pending = false)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic -f 3 " + rootArgs);
    brk->connect();
    auto sub1 = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                              "--dynamic --broker=" + brk->getIdentifier());
    sub1->connect();
    auto sub2 = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                              "--dynamic --broker=" + brk->getIdentifier());
    sub2->connect();
    auto addr = [&](const std::string& where) {
        if (where == "root") {
            return brk->getIdentifier();
        }
        return where == "sub1" ? sub1->getIdentifier() : sub2->getIdentifier();
    };
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "ra_c1" + tag;
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fedInfo.coreInitString = "--broker=" + sub1->getIdentifier();
    fedInfo.coreName = "ra_cx" + tag;
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);
    auto& pubx = FedX->registerGlobalPublication<double>("pubx" + tag);
    FedX->setFlagOption(HELICS_HANDLE_OPTION_RECONNECTABLE);
    auto& inx2 = FedX->registerSubscription("pub2" + tag);
    // keeps sub2 in use
    fedInfo.coreInitString = "--broker=" + sub2->getIdentifier();
    fedInfo.coreName = "ra_cy" + tag;
    auto FedY = std::make_shared<helics::ValueFederate>("fedy", fedInfo);

    fedInfo.coreInitString = "--broker=" + addr(path[0]);
    if (halt) {
        // the halted core is disconnected at the end and waits three ticks for a reply it never
        // gets; a short tick keeps that wait short
        fedInfo.coreInitString += " --tick=200ms";
    }
    fedInfo.coreName = "ra_c2" + tag;
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_unique<helics::ValueFederate>("fed2", fedInfo);
    Fed2->registerSubscription("pubx" + tag);
    Fed2->registerGlobalPublication<double>("pub2" + tag);

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    FedY->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();
    FedY->enterExecutingModeComplete();

    std::vector<helics::Federate*> others{Fed1.get(), FedX.get(), FedY.get()};
    auto requestAll = [&others](double now) {
        for (auto* fed : others) {
            fed->requestTimeAsync(now);
        }
    };
    auto completeAll = [&others]() {
        bool done{true};
        for (auto* fed : others) {
            done = asyncDone(*fed) && done;
        }
        if (done) {
            for (auto* fed : others) {
                fed->requestTimeComplete();
            }
        }
        return done;
    };
    std::vector<std::shared_ptr<helics::Core>> oldCores;
    double now = 0.0;
    bool good{true};
    for (std::size_t step = 1; step < path.size() && good; ++step) {
        bool othersPending{false};
        if (halt && step == 1) {
            auto core = Fed2->getCorePointer();
            auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
            ASSERT_TRUE(tcr);
            tcr->getCommsObjectPointer()->haltComms();
            oldCores.push_back(core);
            good =
                waitForCondition([&brk]() { return federateState(*brk, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(20000));
            EXPECT_TRUE(good) << tag << ": the root never dropped the lost fed2";
            if (good && pending) {
                now += 1.0;
                requestAll(now);
                othersPending = true;
            } else if (good && rootArgs.find("disconnect_on") != std::string::npos) {
                // with the option the others go on without it
                now += 1.0;
                requestAll(now);
                good = completeAll();
                EXPECT_TRUE(good) << tag << ": the others did not step without fed2";
            }
        } else {
            Fed2->finalize();
            good =
                waitForCondition([&brk]() { return federateState(*brk, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(5000));
            EXPECT_TRUE(good) << tag << ": the root never saw fed2 leave";
            if (good) {
                now += 1.0;
                requestAll(now);
                good = completeAll();
                EXPECT_TRUE(good) << tag << " step " << step << ": the others did not step";
            }
        }
        if (!good) {
            break;
        }
        helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
        fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                                  addr(path[step]));
        Fed2 = std::make_unique<helics::ValueFederate>("fed2", fedInfo2);
        auto& in2 = Fed2->registerSubscription("pubx" + tag);
        auto& pub2 = Fed2->registerGlobalPublication<double>("pub2" + tag);
        Fed2->enterExecutingModeAsync();
        good = asyncDone(*Fed2);
        EXPECT_TRUE(good) << tag << " step " << step << " (" << path[step]
                          << "): fed2 did not enter executing mode";
        if (!good) {
            break;
        }
        Fed2->enterExecutingModeComplete();
        if (othersPending) {
            Fed2->requestTimeAsync(now);
            good = asyncDone(*Fed2) && completeAll();
            EXPECT_TRUE(good) << tag << ": the waiting federates were not granted";
            if (!good) {
                break;
            }
            Fed2->requestTimeComplete();
        }
        const double valX = 10.0 * static_cast<double>(step);
        const double val2 = -valX;
        for (int round = 0; round < 2 && good; ++round) {
            pubx.publish(valX);
            pub2.publish(val2);
            now += 1.0;
            requestAll(now);
            Fed2->requestTimeAsync(now);
            good = asyncDone(*Fed2) && completeAll();
            EXPECT_TRUE(good) << tag << " step " << step << " round " << round << ": no grant";
            if (good) {
                Fed2->requestTimeComplete();
            }
        }
        if (good) {
            EXPECT_DOUBLE_EQ(in2.getDouble(), valX) << tag << " step " << step << " fedx -> fed2";
            EXPECT_DOUBLE_EQ(inx2.getDouble(), val2) << tag << " step " << step << " fed2 -> fedx";
        }
    }
    if (!good) {
        // release whatever still waits so the test ends
        Fed1->globalError(-1, "end test");
    }
    for (helics::Federate* fed : {static_cast<helics::Federate*>(Fed2.get()),
                                  static_cast<helics::Federate*>(FedX.get()),
                                  static_cast<helics::Federate*>(FedY.get()),
                                  static_cast<helics::Federate*>(Fed1.get())}) {
        try {
            if (!fed->isAsyncOperationCompleted()) {
                asyncDone(*fed, 2000);
            }
            fed->finalize();
        }
        catch (const helics::HelicsException&) {
            // the federate may already be in an error state
            ;
        }
    }
    for (auto& core : oldCores) {
        core->disconnect();
    }
    sub1->disconnect();
    sub2->disconnect();
    brk->disconnect();
}

// a reentrant federate that left under one subbroker comes back under another, and then at the
// root; data flows both ways each time
TEST(broker_timeout, reentrant_fed_rejoins_through_another_subbroker_ci_skip)
{
    rejoinAlong("other", {"sub1", "sub2", "root"});
}

// with --disconnect_on_lost_connection the lost federate is reported up by the subbroker, which
// then passes up what the federates under it send to it, so it reaches the rejoined federate
TEST(broker_timeout, lost_reentrant_fed_rejoins_at_root_with_option_ci_skip)
{
    rejoinAlong("lroot",
                {"sub1", "root"},
                "--timeout=1s --tick=200ms --disconnect_on_lost_connection",
                true);
}

TEST(broker_timeout, lost_reentrant_fed_rejoins_under_another_subbroker_with_option_ci_skip)
{
    rejoinAlong("lsub2",
                {"sub1", "sub2"},
                "--timeout=1s --tick=200ms --disconnect_on_lost_connection",
                true);
}

// without the option the others wait for the lost reentrant federate; while they wait in a time
// request it rejoins and they all step on
TEST(broker_timeout, lost_reentrant_fed_rejoins_while_others_wait_ci_skip)
{
    rejoinAlong("lwait", {"sub1", "root"}, "--timeout=1s --tick=200ms", true, true);
}

// a known limit: without the option, a rejoined instance of a lost reentrant federate enters
// executing mode only once the federates it depends on make a time request, since they still hold
// the time of its old instance and answer the new one only while processing a request
TEST(broker_timeout, lost_reentrant_fed_rejoin_waits_for_idle_dependents)
{
    auto brk =
        helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic --timeout=1s --tick=200ms");
    brk->connect();
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cidle1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    auto& pub1 = Fed1->registerGlobalPublication<double>("pidle1");
    fedInfo.coreName = "cidle2";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);
    Fed2->registerSubscription("pidle1");
    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();
    tcr.reset();
    ASSERT_TRUE(waitForCondition([&brk]() { return federateState(*brk, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(20000)));

    helics::FederateInfo fedInfo2(CORE_TYPE_TO_TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::ValueFederate Fed2Redo("fed2", fedInfo2);
    auto& in1 = Fed2Redo.registerSubscription("pidle1");
    Fed2Redo.enterExecutingModeAsync();
    // fed1 sits in executing mode without a request: a fixed window, the new instance waits
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    EXPECT_FALSE(Fed2Redo.isAsyncOperationCompleted());
    // once fed1 asks for time the new instance enters and both step on
    pub1.publish(2.5);
    Fed1->requestTimeAsync(1.0);
    EXPECT_TRUE(asyncDone(Fed2Redo));
    if (Fed2Redo.isAsyncOperationCompleted()) {
        Fed2Redo.enterExecutingModeComplete();
        Fed2Redo.requestTimeAsync(1.0);
        EXPECT_TRUE(asyncDone(Fed2Redo));
        EXPECT_TRUE(asyncDone(*Fed1));
        if (Fed2Redo.isAsyncOperationCompleted() && Fed1->isAsyncOperationCompleted()) {
            Fed2Redo.requestTimeComplete();
            Fed1->requestTimeComplete();
            EXPECT_DOUBLE_EQ(in1.getDouble(), 2.5);
        }
    }
    if (!Fed2Redo.isAsyncOperationCompleted() || !Fed1->isAsyncOperationCompleted()) {
        Fed1->globalError(-1, "end test");
    }
    try {
        Fed2Redo.finalize();
        Fed1->finalize();
    }
    catch (const helics::HelicsException&) {
        // the federate may already be in an error state
        ;
    }
    core->disconnect();
    brk->disconnect();
}

// a subbroker of an earlier version sends a disconnect the root passed down for one of its cores
// straight back up; the root takes it once and does not send it down again (here the root has not
// seen the core leave, so it passes the first one down)
TEST(broker_timeout, disconnect_core_bounced_by_subbroker_is_not_resent)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cbounce1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "cbounce2";
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);
    fedInfo.coreName = "cbounce3";
    auto Fed3 = std::make_shared<helics::ValueFederate>("fed3", fedInfo);
    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed2->enterExecutingModeComplete();
    Fed3->finalize();
    ASSERT_TRUE(waitForCondition([&sub]() { return coreState(*sub, "cbounce3") == "disconnected"; },
                                 std::chrono::milliseconds(5000)));
    int coreId{-1};
    auto state = helics::fileops::loadJsonStr(brk->query("root", "current_state"));
    for (const auto& core : state["cores"]) {
        if (core["attributes"]["name"] == "cbounce3") {
            coreId = core["attributes"]["id"].get<int>();
        }
    }
    ASSERT_GT(coreId, 0);
    auto atSub = countTraceLines(*sub, "cmd:disconnect_core");
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    for (int ii = 0; ii < 3; ++ii) {
        helics::ActionMessage bounced(helics::CMD_DISCONNECT_CORE);
        bounced.source_id = helics::GlobalFederateId(coreId);
        bounced.dest_id = helics::GlobalFederateId(coreId);
        root->addActionMessage(bounced);
    }
    brk->query("root", "current_state", HELICS_SEQUENCING_MODE_ORDERED);
    // a fixed window: a disconnect sent down would reach the subbroker within it; the root
    // passes the first one on, as it had not dropped the core yet, and none after it
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_LE(atSub->load(), 1);
    sub->setLoggingLevel(HELICS_LOG_LEVEL_WARNING);
    Fed2->requestTimeAsync(1.0);
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);
    EXPECT_EQ(Fed2->requestTimeComplete(), 1.0);
    Fed1->finalize();
    Fed2->finalize();
    sub->disconnect();
    brk->disconnect();
}

TEST(broker_timeout, lost_core_after_clean_leave_disconnects_federate_subbroker)
{
    loseCoreAfterLeave("sub", true);
}

// the federate of a core that stopped past the timeout runs again, finds its core has lost the
// broker and sends its local error on; the brokers dropped it already and must keep dropping what
// is sent to it, instead of passing it between the root and the subbroker for good
TEST(broker_timeout, late_error_from_dropped_federate_keeps_it_dropped)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --timeout=1s --tick=200ms -f 2");
    brk->connect();
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "lateerrroot";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fedInfo.coreName = "lateerrsub";
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    Fed1->registerSubscription("pub2");
    Fed1->registerGlobalPublication<double>("pub1");
    Fed2->registerGlobalPublication<double>("pub2");
    Fed2->registerSubscription("pub1");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();

    const int fed1Id = federateId(*brk, "fed1");
    const int fed2Id = federateId(*brk, "fed2");
    ASSERT_GT(fed1Id, 0);
    ASSERT_GT(fed2Id, 0);

    auto core = Fed2->getCorePointer();
    auto tcr = std::dynamic_pointer_cast<helics::testcore::TestCore>(core);
    ASSERT_TRUE(tcr);
    tcr->getCommsObjectPointer()->haltComms();  // the core stops answering
    tcr.reset();

    ASSERT_TRUE(waitForCondition([&brk]() { return federateState(*brk, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(8000)));
    ASSERT_TRUE(waitForCondition([&sub]() { return federateState(*sub, "fed2") == "disconnected"; },
                                 std::chrono::milliseconds(3000)));

    // what the federate sends once it runs again: its time coordinator's local error, with no text
    auto tsub = std::dynamic_pointer_cast<helics::CoreBroker>(sub);
    ASSERT_TRUE(tsub);
    helics::ActionMessage lateError(helics::CMD_LOCAL_ERROR);
    lateError.source_id = helics::GlobalFederateId(fed2Id);
    lateError.dest_id = helics::GlobalFederateId(fed1Id);
    tsub->addActionMessage(lateError);
    sub->query("root", "current_state", HELICS_SEQUENCING_MODE_ORDERED);
    brk->query("root", "current_state", HELICS_SEQUENCING_MODE_ORDERED);
    EXPECT_EQ(federateState(*brk, "fed2"), "disconnected");
    EXPECT_EQ(federateState(*sub, "fed2"), "disconnected");

    // something still on its way to the dropped federate
    auto atSub = countTraceLines(*sub, " to " + std::to_string(fed2Id));
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    helics::ActionMessage request(helics::CMD_TIME_REQUEST);
    request.source_id = helics::GlobalFederateId(fed1Id);
    request.dest_id = helics::GlobalFederateId(fed2Id);
    request.actionTime = 1.0;
    root->addActionMessage(request);
    // a fixed window: a message going round between the two brokers passes the subbroker many
    // times within it
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_LE(atSub->load(), 2);
    sub->setLoggingLevel(HELICS_LOG_LEVEL_WARNING);

    Fed1->finalize();
    core->disconnect();
    sub->disconnect();
    brk->disconnect();
}

// the state the root reports for a subbroker
static std::string brokerState(helics::Broker& root, std::string_view name)
{
    auto state = helics::fileops::loadJsonStr(root.query(root.getIdentifier(), "current_state"));
    for (const auto& brk : state["brokers"]) {
        if (brk["attributes"]["name"].get<std::string>() == name) {
            return brk["state"].get<std::string>();
        }
    }
    return "missing";
}

// a subbroker that lost its parent is started again under the same name, as helics_broker
// --autorestart does; the root dropped the first one and takes the new one in its place, so the
// federate under it can come back. The subbroker starts with subFeds federates, each on its own
// core, and its minimum federate count set to that; only fed1 comes back
static void restartSubbroker(const std::string& tag, int subFeds)
{
    auto brk = helics::BrokerFactory::create(
        CORE_TYPE_TO_TEST,
        "--dynamic --disconnect_on_lost_connection --timeout=1s --tick=200ms -f " +
            std::to_string(subFeds + 1));
    brk->connect();
    const std::string subArgs =
        "--dynamic --disconnect_on_lost_connection --timeout=1s --tick=200ms --name=againsub" +
        tag + " --broker=" + brk->getIdentifier() + " -f " + std::to_string(subFeds);
    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, subArgs);
    sub->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    // a federate on the root keeps the federation going
    fedInfo.coreName = "againcore0" + tag;
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    auto Fed0 = std::make_shared<helics::ValueFederate>("fed0", fedInfo);
    fedInfo.coreName = "againcore1" + tag;
    fedInfo.coreInitString = "--broker=againsub" + tag;
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    Fed1->registerGlobalPublication<double>("pub1");
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT, false);
    std::vector<std::shared_ptr<helics::ValueFederate>> others;
    for (int ii = 1; ii < subFeds; ++ii) {
        fedInfo.coreName = "againcorex" + std::to_string(ii) + tag;
        others.push_back(
            std::make_shared<helics::ValueFederate>("fedx" + std::to_string(ii), fedInfo));
    }
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    Fed0->enterExecutingModeAsync();
    for (auto& other : others) {
        other->enterExecutingModeAsync();
    }
    Fed1->enterExecutingMode();
    Fed0->enterExecutingModeComplete();
    for (auto& other : others) {
        other->enterExecutingModeComplete();
    }

    // the subbroker stops answering the root: hold everything it sends
    auto held = helics::delayMessages(sub.get(), 0, 4000);
    ASSERT_TRUE(sub->waitForDisconnect(std::chrono::milliseconds(8000)));
    ASSERT_TRUE(
        waitForCondition([&brk,
                          &tag]() { return brokerState(*brk, "againsub" + tag) == "disconnected"; },
                         std::chrono::milliseconds(8000)));
    Fed1->getCorePointer()->disconnect();
    Fed1.reset();
    for (auto& other : others) {
        other->getCorePointer()->disconnect();
    }
    others.clear();
    held.wait();
    sub.reset();
    helics::BrokerFactory::cleanUpBrokers(std::chrono::milliseconds(500));

    auto sub2 = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, subArgs);
    ASSERT_TRUE(sub2->connect());
    fedInfo.coreName = "againcore2" + tag;
    auto Fed1Again = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    Fed1Again->registerGlobalPublication<double>("pub1");
    Fed1Again->enterExecutingModeAsync();
    EXPECT_TRUE(asyncDone(*Fed1Again));
    EXPECT_NE(brokerState(*brk, "againsub" + tag), "disconnected");
    if (Fed1Again->isAsyncOperationCompleted()) {
        Fed1Again->enterExecutingModeComplete();
        Fed0->requestTimeAsync(1.0);
        EXPECT_EQ(Fed1Again->requestTime(1.0), 1.0);
        EXPECT_EQ(Fed0->requestTimeComplete(), 1.0);
        Fed1Again->finalize();
    } else {
        Fed1Again->getCorePointer()->disconnect();
    }
    Fed0->finalize();
    sub2->disconnect();
    brk->disconnect();
}

TEST(broker_timeout, restarted_subbroker_registers_again_under_its_name)
{
    restartSubbroker("name", 1);
}

// the restarted subbroker joins a federation that is already executing: the minimum federate
// count it was started with, for the start of the federation, must not hold back the one
// federate that comes back
TEST(broker_timeout, restarted_subbroker_lets_federates_in_below_its_minimum)
{
    restartSubbroker("min", 3);
}

// a new subbroker that joins a running dynamic federation, unlike a replacement, keeps its
// minimum federate count, so its federates enter together
TEST(broker_timeout, late_subbroker_keeps_its_minimum)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic -f 1");
    brk->connect();
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreName = "latesubcore0";
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    auto Fed0 = std::make_shared<helics::ValueFederate>("fed0", fedInfo);
    Fed0->enterExecutingMode();

    auto sub = helics::BrokerFactory::create(CORE_TYPE_TO_TEST,
                                             "--dynamic --name=latesub -f 2 --broker=" +
                                                 brk->getIdentifier());
    ASSERT_TRUE(sub->connect());
    fedInfo.coreInitString = "--broker=latesub";
    fedInfo.coreName = "latesubcore1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    Fed1->enterExecutingModeAsync();
    EXPECT_FALSE(asyncDone(*Fed1, 500));

    fedInfo.coreName = "latesubcore2";
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);
    Fed2->enterExecutingModeAsync();
    EXPECT_TRUE(asyncDone(*Fed1));
    EXPECT_TRUE(asyncDone(*Fed2));
    Fed1->enterExecutingModeComplete();
    Fed2->enterExecutingModeComplete();

    Fed2->finalize();
    Fed1->finalize();
    Fed0->finalize();
    sub->disconnect();
    brk->disconnect();
}
