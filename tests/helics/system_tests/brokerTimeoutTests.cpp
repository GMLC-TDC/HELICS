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

// losing a core whose federates are all reentrant is treated as a disconnect so they can rejoin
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

    fedInfo.coreName = "crent3" + tag;
    fedInfo.coreInitString = "--dynamic --broker=" + brk->getIdentifier();
    std::unique_ptr<helics::ValueFederate> Fed2Redo;
    EXPECT_NO_THROW(Fed2Redo = std::make_unique<helics::ValueFederate>("test2", fedInfo));
    if (Fed2Redo && brk->isConnected()) {
        auto& pub2redo = Fed2Redo->registerGlobalPublication<double>("pub2");
        Fed2Redo->enterExecutingMode();
        pub2redo.publish(-19.45);
        Fed2Redo->requestTimeAsync(5.0);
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
    EXPECT_EQ(coreState(*brk, "csflaglost" + tag), "disconnected");
    EXPECT_EQ(coreState(*sub, "csflaglost" + tag), "disconnected");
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
    EXPECT_EQ(coreState(*brk, "cresumelost"), "disconnected");
    EXPECT_EQ(coreState(*sub, "cresumelost"), "disconnected");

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
