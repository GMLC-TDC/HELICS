/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include "helics/application_api/Publications.hpp"
#include "helics/application_api/Subscriptions.hpp"

#include "gtest/gtest.h"
#include <complex>
#include <future>
#include <iostream>
#include <memory>
#include <string>

/** these test cases test out the value converters
 */
#include "../application_api/testFixtures.hpp"
#include "helics/common/JsonProcessingFunctions.hpp"
#include "helics/core/ActionMessage.hpp"
#include "helics/core/CoreBroker.hpp"
#include "helics/helics-config.h"
#include "helics/helics.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>
#include <vector>

struct dynFed: public FederateTestFixture, public ::testing::Test {};

/** just a check that in the simple case we do actually get the time back we requested*/
TEST_F(dynFed, simple_observer)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    vFed1->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    vFed2->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    auto& pub = vFed1->registerGlobalPublication<double>("pub1");
    vFed2->registerSubscription("pub1");
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    pub.publish(0.27);
    auto res = vFed1->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 0.5);  // the result should show up at the next available time point
    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.observer = true;
    // now we try to join the federation with an observer
    auto bname = brokers[0]->getIdentifier();
    auto cdyn = helics::CoreFactory::create(helics::CoreType::TEST,
                                            "coredyn",
                                            std::string("--observer --broker=") + bname);

    EXPECT_TRUE(cdyn->connect());
    fedInfo.coreName = "coredyn";

    std::shared_ptr<helics::ValueFederate> fobs;
    EXPECT_NO_THROW(fobs = std::make_shared<helics::ValueFederate>("fedObs", fedInfo));

    if (fobs) {
        EXPECT_NO_THROW(fobs->enterInitializingMode());

        EXPECT_NO_THROW(fobs->enterExecutingMode());

        EXPECT_EQ(fobs->getCurrentTime(), helics::timeZero);
        fobs->disconnect();
    }

    cdyn->disconnect();

    vFed1->finalize();
    vFed2->finalize();
}

/** just a check that in the simple case we do actually get the time back we requested*/
TEST_F(dynFed, observer_subscriber)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    vFed1->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    vFed2->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    auto& pub = vFed1->registerGlobalPublication<double>("pub1");
    vFed2->registerSubscription("pub1");
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    pub.publish(0.27);
    auto res = vFed1->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 0.5);  // the result should show up at the next available time point
    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.observer = true;

    auto bname = brokers[0]->getIdentifier();
    auto cdyn = helics::CoreFactory::create(helics::CoreType::TEST,
                                            "coredyn",
                                            std::string("--observer --broker=") + bname);

    EXPECT_TRUE(cdyn->connect());
    fedInfo.coreName = "coredyn";

    std::shared_ptr<helics::ValueFederate> fobs;
    EXPECT_NO_THROW(fobs = std::make_shared<helics::ValueFederate>("fedObs", fedInfo));
    // now we try to join the federation with an observer
    if (fobs) {
        fobs->registerSubscription("pub1");
        fobs->query("root", "global_flush");

        EXPECT_NO_THROW(fobs->enterInitializingMode());

        EXPECT_NO_THROW(fobs->enterExecutingMode());
        // should be a 1 time delta(1 ns) before 2.0
        EXPECT_NEAR(static_cast<double>(fobs->getCurrentTime()),
                    static_cast<double>(helics::Time(2.0)),
                    0.000000002);
        fobs->disconnect();
    }

    cdyn->disconnect();

    vFed1->finalize();
    vFed2->finalize();
}

/** now make sure we can get the values properly*/
TEST_F(dynFed, observer_subscriber_value)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    vFed1->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    vFed2->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    auto& pub = vFed1->registerGlobalPublication<double>("pub1");
    auto& sub = vFed2->registerSubscription("pub1");
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    pub.publish(0.27);
    auto res = vFed1->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 0.5);  // the result should show up at the next available time point
    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.observer = true;

    auto bname = brokers[0]->getIdentifier();
    auto cdyn = helics::CoreFactory::create(helics::CoreType::TEST,
                                            "coredyn",
                                            std::string("--observer --broker=") + bname);

    EXPECT_TRUE(cdyn->connect());
    fedInfo.coreName = "coredyn";
    // now we try to join the federation with an observer
    std::shared_ptr<helics::ValueFederate> fobs;
    EXPECT_NO_THROW(fobs = std::make_shared<helics::ValueFederate>("fedObs", fedInfo));

    if (!fobs) {
        cdyn->disconnect();

        vFed1->finalize();
        vFed2->finalize();
        ASSERT_TRUE(fobs);
        return;
    }
    auto& obsSubs = fobs->registerSubscription("pub1");
    fobs->query("root", "global_flush");

    EXPECT_NO_THROW(fobs->enterInitializingMode());

    EXPECT_NO_THROW(fobs->enterExecutingMode());
    res = vFed1->requestTime(3.0);
    EXPECT_EQ(res, 3.0);
    pub.publish(0.8987);
    res = vFed1->requestTime(4.0);
    EXPECT_EQ(res, 4.0);

    res = vFed2->requestTime(4.0);
    EXPECT_EQ(res, 3.0);

    EXPECT_DOUBLE_EQ(sub.getValue<double>(), 0.8987);

    res = fobs->requestTime(4.0);
    EXPECT_EQ(res, 3.0);
    EXPECT_DOUBLE_EQ(obsSubs.getValue<double>(), 0.8987);

    fobs->finalize();
    cdyn->disconnect();

    vFed1->finalize();
    vFed2->finalize();
}

/** now make sure we can get the values properly*/
TEST_F(dynFed, observer_subscriber_value_with_buffer)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    vFed1->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    vFed2->setProperty(HELICS_PROPERTY_TIME_PERIOD, 0.5);
    auto& pub = vFed1->registerGlobalPublication<double>("pub1");
    pub.setOption(HELICS_HANDLE_OPTION_BUFFER_DATA);
    auto& sub = vFed2->registerSubscription("pub1");
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    pub.publish(0.27);
    auto res = vFed1->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 0.5);  // the result should show up at the next available time point
    res = vFed2->requestTime(2.0);
    EXPECT_EQ(res, 2.0);

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.observer = true;

    auto bname = brokers[0]->getIdentifier();
    auto cdyn = helics::CoreFactory::create(helics::CoreType::TEST,
                                            "coredyn",
                                            std::string("--observer --broker=") + bname);

    EXPECT_TRUE(cdyn->connect());
    fedInfo.coreName = "coredyn";
    // now we try to join the federation with an observer
    std::shared_ptr<helics::ValueFederate> fobs;
    EXPECT_NO_THROW(fobs = std::make_shared<helics::ValueFederate>("fedObs", fedInfo));

    if (!fobs) {
        cdyn->disconnect();

        vFed1->finalize();
        vFed2->finalize();
        ASSERT_TRUE(fobs);
        return;
    }
    auto& obsSubs = fobs->registerSubscription("pub1");
    fobs->query("root", "global_flush");

    EXPECT_NO_THROW(fobs->enterInitializingMode());

    EXPECT_NO_THROW(fobs->enterExecutingMode());
    EXPECT_DOUBLE_EQ(obsSubs.getValue<double>(), 0.27);
    res = vFed1->requestTime(3.0);
    EXPECT_EQ(res, 3.0);
    pub.publish(0.8987);
    res = vFed1->requestTime(4.0);
    EXPECT_EQ(res, 4.0);

    res = vFed2->requestTime(4.0);
    EXPECT_EQ(res, 3.0);

    EXPECT_DOUBLE_EQ(sub.getValue<double>(), 0.8987);

    res = fobs->requestTime(4.0);
    EXPECT_EQ(res, 4.0);
    EXPECT_DOUBLE_EQ(obsSubs.getValue<double>(), 0.8987);

    fobs->finalize();
    cdyn->disconnect();

    vFed1->finalize();
    vFed2->finalize();
}

// the state and id a broker reports for a federate
static std::pair<std::string, int> brokerFedInfo(helics::Broker& broker, std::string_view name)
{
    auto state =
        helics::fileops::loadJsonStr(broker.query(broker.getIdentifier(), "current_state"));
    for (const auto& fed : state["federates"]) {
        if (fed["attributes"]["name"].get<std::string>() == name) {
            return {fed["state"].get<std::string>(), fed["attributes"]["id"].get<int>()};
        }
    }
    return {std::string{}, -1};
}

// the state and id a broker reports for a core
static std::pair<std::string, int> brokerCoreInfo(helics::Broker& broker, std::string_view name)
{
    auto state =
        helics::fileops::loadJsonStr(broker.query(broker.getIdentifier(), "current_state"));
    for (const auto& core : state["cores"]) {
        if (core["attributes"]["name"].get<std::string>() == name) {
            return {core["state"].get<std::string>(), core["attributes"]["id"].get<int>()};
        }
    }
    return {std::string{}, -1};
}

// wait until a condition holds, for at most the given time; returns whether it held
template<typename Condition>
static bool waitForCondition(Condition condition,
                             std::chrono::milliseconds timeout = std::chrono::milliseconds(2000))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!condition()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return true;
}

// counts the trace lines of a broker that contain one string and end with another; the broker
// may still call the callback after the counter is gone, so the callback holds what it counts
class TraceCounter {
  public:
    TraceCounter(helics::Broker& broker, std::string part, std::string suffix):
        mBroker(broker), mState(std::make_shared<State>())
    {
        mBroker.setLoggingCallback(
            [state = mState, part = std::move(part), suffix = std::move(suffix)](
                int /*level*/, std::string_view /*source*/, std::string_view message) {
                ++state->lines;
                if (message.find(part) != std::string_view::npos && message.ends_with(suffix)) {
                    ++state->count;
                }
            });
        mBroker.setLoggingLevel(HELICS_LOG_LEVEL_TRACE);
        // the level is set through the broker's queue; a query traced after it shows it is on
        for (int ii = 0; ii < 100 && mState->lines.load() == 0; ++ii) {
            mBroker.query(mBroker.getIdentifier(), "current_state");
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    ~TraceCounter()
    {
        mBroker.setLoggingLevel(HELICS_LOG_LEVEL_WARNING);
        mBroker.setLoggingCallback({});
    }
    TraceCounter(const TraceCounter&) = delete;
    TraceCounter& operator=(const TraceCounter&) = delete;
    [[nodiscard]] int count() const { return mState->count.load(); }

  private:
    struct State {
        std::atomic<int> count{0};
        std::atomic<int> lines{0};
    };
    helics::Broker& mBroker;
    std::shared_ptr<State> mState;
};

// a reentrant federate leaves from under a subbroker and takes its core with it; a value, a query
// reply or a command still addressed to it, or a ping to its core, must not travel between the
// subbroker and the root
TEST(dynamic_federation, gone_federate_under_subbroker_no_route_loop)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "loop_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);

    // a federate on its own core that keeps the subbroker up
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "loop_c2";
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);

    fedInfo.coreName = "loop_c3";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);

    auto& pub1 = Fed1->registerGlobalPublication<double>("pub1");
    Fed2->registerSubscription("pub1");
    Fed2->registerGlobalPublication<double>("pub2");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();
    Fed2->finalize();

    ASSERT_TRUE(
        waitForCondition([&sub]() { return brokerFedInfo(*sub, "fed2").first == "disconnected"; }));
    const int fed2Id = brokerFedInfo(*brk, "fed2").second;
    ASSERT_GT(fed2Id, 0);
    const int fed1Id = brokerFedInfo(*brk, "fed1").second;
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);

    {
        const std::string toFed2 = " to " + std::to_string(fed2Id);
        TraceCounter atRoot(*brk, "|| cmd:", toFed2);
        TraceCounter atSub(*sub, "|| cmd:", toFed2);
        // a value from fed1 that was still on its way to fed2
        helics::ActionMessage late(helics::CMD_PUB);
        late.source_id = helics::GlobalFederateId(fed1Id);
        late.source_handle = pub1.getHandle();
        late.dest_id = helics::GlobalFederateId(fed2Id);
        late.dest_handle = helics::InterfaceHandle(0);
        late.payload = std::string_view("late");
        root->addActionMessage(late);
        EXPECT_TRUE(waitForCondition([&atRoot]() { return atRoot.count() >= 1; }));
        // a fixed window: a message going round would show up again within it
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        // each broker sees it at most once
        EXPECT_LE(atRoot.count(), 1);
        EXPECT_LE(atSub.count(), 1);
    }

    // priority commands take another path through the broker
    for (auto action : {helics::CMD_QUERY_REPLY, helics::CMD_SEND_COMMAND}) {
        helics::ActionMessage late(action);
        late.source_id = helics::GlobalFederateId(fed1Id);
        late.dest_id = helics::GlobalFederateId(fed2Id);
        late.payload = std::string_view("late");
        const std::string line = "|| priority_cmd:" + helics::prettyPrintString(late);
        const std::string fromFed1 = " from " + std::to_string(fed1Id);
        TraceCounter atRoot(*brk, line, fromFed1);
        TraceCounter atSub(*sub, line, fromFed1);
        root->addActionMessage(late);
        EXPECT_TRUE(waitForCondition([&atRoot]() { return atRoot.count() >= 1; })) << line;
        // a fixed window: a message going round would show up again within it
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        EXPECT_LE(atRoot.count(), 1) << line;
        EXPECT_LE(atSub.count(), 1) << line;
    }

    // a ping from the root to the core that left with fed2
    ASSERT_TRUE(waitForCondition(
        [&sub]() { return brokerCoreInfo(*sub, "loop_c3").first == "disconnected"; }));
    const int coreId = brokerCoreInfo(*brk, "loop_c3").second;
    ASSERT_GT(coreId, 0);
    {
        const std::string toCore = " to " + std::to_string(coreId);
        TraceCounter atRoot(*brk, "|| cmd:ping", toCore);
        TraceCounter atSub(*sub, "|| cmd:ping", toCore);
        helics::ActionMessage ping(helics::CMD_PING);
        ping.source_id = helics::gRootBrokerID;
        ping.dest_id = helics::GlobalFederateId(coreId);
        root->addActionMessage(ping);
        EXPECT_TRUE(waitForCondition([&atRoot]() { return atRoot.count() >= 1; }));
        // a fixed window: a ping going round would show up again within it
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        EXPECT_LE(atRoot.count(), 1);
        EXPECT_LE(atSub.count(), 1);
    }

    pub1.publish(19.45);
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);
    FedX->finalize();
    Fed1->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a subbroker without the drop for gone destinations sends a ping for a core it no longer has
// back up to the root; the root routes a ping of its own at most once and drops one that comes back
// a second time (with such a subbroker the two would pass it between them)
TEST(dynamic_federation, own_ping_coming_back_is_dropped)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 1");
    brk->connect();
    auto sub = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();
    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "ownping_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    Fed1->enterExecutingMode();
    const int coreId = brokerCoreInfo(*brk, "ownping_c1").second;
    ASSERT_GT(coreId, 0);
    auto root = std::dynamic_pointer_cast<helics::CoreBroker>(brk);
    ASSERT_TRUE(root);
    {
        TraceCounter atSub(*sub, "|| cmd:ping", " to " + std::to_string(coreId));
        TraceCounter atRoot(*brk, "|| cmd:ping", " to " + std::to_string(coreId));
        helics::ActionMessage ping(helics::CMD_PING);
        ping.source_id = helics::gRootBrokerID;
        ping.dest_id = helics::GlobalFederateId(coreId);
        // the first one is routed on as usual, so the core still gets it
        root->addActionMessage(ping);
        EXPECT_TRUE(waitForCondition([&atSub]() { return atSub.count() >= 1; }));
        // one the root has routed before comes back
        ping.counter = 1;
        root->addActionMessage(ping);
        EXPECT_TRUE(waitForCondition([&atRoot]() { return atRoot.count() >= 2; }));
        // a fixed window: a ping sent down would show up at the subbroker within it
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        EXPECT_EQ(atSub.count(), 1);
    }
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);
    Fed1->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a reentrant federate that left from under a subbroker, and that the root has marked
// disconnected, still gets data both ways after it rejoins through the root
TEST(dynamic_federation, gone_federate_under_subbroker_rejoins)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 2");
    brk->connect();
    auto sub = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "back_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);

    // fed2 shares its core with fedx, so it leaves as a federate, not with its core
    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "back_c2";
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
    Fed2->finalize();

    ASSERT_TRUE(
        waitForCondition([&brk]() { return brokerFedInfo(*brk, "fed2").first == "disconnected"; }));
    pub1.publish(1.5);
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);

    helics::FederateInfo fedInfo2(helics::CoreType::TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::ValueFederate Fed2Redo("fed2", fedInfo2);
    auto& in1redo = Fed2Redo.registerSubscription("pub1");
    auto& pub2redo = Fed2Redo.registerGlobalPublication<double>("pub2");
    EXPECT_NO_THROW(Fed2Redo.enterExecutingMode());
    Fed2Redo.query("root", "global_flush");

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

    Fed2Redo.finalize();
    FedX->finalize();
    Fed1->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// enter executing mode; a federate that is still waiting after the timeout is released with an
// error so the test can end
static bool entersExecutingMode(helics::Federate& fed,
                                std::chrono::seconds timeout = std::chrono::seconds(10))
{
    fed.enterExecutingModeAsync();
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!fed.isAsyncOperationCompleted() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!fed.isAsyncOperationCompleted()) {
        fed.getCorePointer()->localError(fed.getID(), -1, "no grant for executing mode");
    }
    try {
        fed.enterExecutingModeComplete();
    }
    catch (const helics::HelicsException&) {
        return false;
    }
    return fed.getCurrentMode() == helics::Federate::Modes::EXECUTING;
}

// both federates step on together after a late federate entered executing mode
static void stepTogether(helics::Federate& fed1, helics::Federate& fed2, helics::Time next)
{
    if (fed2.getCurrentMode() != helics::Federate::Modes::EXECUTING) {
        return;
    }
    fed2.requestTimeAsync(next);
    EXPECT_EQ(fed1.requestTime(next), next);
    EXPECT_EQ(fed2.requestTimeComplete(), next);
}

// a federate with an endpoint has the root broker as a time dependency; one that joins the
// running federation gets the time of the root and enters executing mode
TEST(dynamic_federation, late_endpoint_federate_enters_executing_mode)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 1");
    brk->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "late_c1";
    auto Fed1 = std::make_shared<helics::MessageFederate>("fed1", fedInfo);
    Fed1->registerGlobalEndpoint("ept1");
    Fed1->enterExecutingMode();
    EXPECT_EQ(Fed1->requestTime(2.0), 2.0);

    helics::FederateInfo fedInfo2(helics::CoreType::TEST);
    fedInfo2.loadInfoFromArgs("--force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::MessageFederate Fed2("fed2", fedInfo2);
    Fed2.registerGlobalEndpoint("ept2");
    EXPECT_TRUE(entersExecutingMode(Fed2));
    EXPECT_GE(Fed2.getCurrentTime(), helics::timeZero);
    stepTogether(*Fed1, Fed2, 3.0);

    Fed2.finalize();
    Fed1->finalize();
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a reentrant federate with an endpoint that left cleanly enters executing mode when it rejoins
TEST(dynamic_federation, endpoint_federate_rejoins_after_finalize)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 2");
    brk->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "rejoin_c1";
    auto Fed1 = std::make_shared<helics::MessageFederate>("fed1", fedInfo);
    Fed1->registerGlobalEndpoint("ept1");

    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    fedInfo.coreName = "rejoin_c2";
    auto Fed2 = std::make_shared<helics::MessageFederate>("fed2", fedInfo);
    Fed2->registerGlobalEndpoint("ept2");

    Fed1->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    Fed2->finalize();
    ASSERT_TRUE(waitForCondition([&brk]() {
        return brk->query("fed2", "state").find("disconnected") != std::string::npos;
    }));
    EXPECT_EQ(Fed1->requestTime(2.0), 2.0);

    helics::FederateInfo fedInfo2(helics::CoreType::TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::MessageFederate Fed2Redo("fed2", fedInfo2);
    Fed2Redo.registerGlobalEndpoint("ept2");
    EXPECT_TRUE(entersExecutingMode(Fed2Redo));
    EXPECT_GE(Fed2Redo.getCurrentTime(), helics::timeZero);
    stepTogether(*Fed1, Fed2Redo, 3.0);

    Fed2Redo.finalize();
    Fed1->finalize();
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// a late federate with an endpoint sends a message as soon as it is executing: the federate that
// was alone in the federation waits for it instead of running ahead on its own
TEST(dynamic_federation, late_endpoint_federate_message_is_waited_for)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 1");
    brk->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "latemsg_c1";
    helics::MessageFederate Fed1("fed1", fedInfo);
    auto& ept1 = Fed1.registerGlobalEndpoint("ept1");
    Fed1.enterExecutingMode();
    EXPECT_EQ(Fed1.requestTime(2.0), 2.0);

    helics::FederateInfo fedInfo2(helics::CoreType::TEST);
    fedInfo2.loadInfoFromArgs("--force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::MessageFederate Fed2("fed2", fedInfo2);
    auto& ept2 = Fed2.registerGlobalEndpoint("ept2");
    ASSERT_TRUE(entersExecutingMode(Fed2));
    // like a federate whose endpoint has targets, it does not enter before time zero
    EXPECT_GE(Fed2.getCurrentTime(), helics::timeZero);

    Fed1.requestTimeAsync(5.0);
    EXPECT_EQ(Fed2.requestTime(1.0), 1.0);
    ept2.sendTo("hello", "ept1");
    Fed2.requestTimeAsync(5.0);
    const auto granted = Fed1.requestTimeComplete();
    EXPECT_LT(granted, 5.0);
    EXPECT_TRUE(ept1.hasMessage());
    EXPECT_EQ(Fed1.requestTime(5.0), 5.0);
    EXPECT_EQ(Fed2.requestTimeComplete(), 5.0);

    Fed2.finalize();
    Fed1.finalize();
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// the ids of the time dependencies a federate reports
static std::vector<int> timeDependencies(helics::Federate& fed)
{
    std::vector<int> ids;
    for (const auto& dep : helics::fileops::loadJsonStr(fed.query("dependencies"))) {
        ids.push_back(dep.is_string() ? std::stoi(dep.get<std::string>()) : dep.get<int>());
    }
    return ids;
}

// a subbroker whose only federate has an endpoint takes itself out of the time dependency chain
// at the start; when that federate rejoins the running federation it is linked to the root again
TEST(dynamic_federation, endpoint_federate_rejoining_under_subbroker_depends_on_root)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "chain_c1";
    auto Fed1 = std::make_shared<helics::MessageFederate>("fed1", fedInfo);
    Fed1->registerGlobalEndpoint("ept1");

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "chain_c2";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::MessageFederate>("fed2", fedInfo);
    Fed2->registerGlobalEndpoint("ept2");
    // a value federate keeps the subbroker in the federation; it is not in the time chain
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT, false);
    fedInfo.coreName = "chain_c3";
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);
    FedX->registerGlobalPublication<double>("pubx");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();
    Fed2->finalize();

    ASSERT_TRUE(
        waitForCondition([&brk]() { return brokerFedInfo(*brk, "fed2").first == "disconnected"; }));

    helics::FederateInfo fedInfo2(helics::CoreType::TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    helics::MessageFederate Fed2Redo("fed2", fedInfo2);
    Fed2Redo.registerGlobalEndpoint("ept2");
    Fed2Redo.enterInitializingMode();

    const int rootId = helics::gRootBrokerID.baseValue();
    const int subId = helics::fileops::loadJsonStr(
                          sub->query(sub->getIdentifier(), "dependencies"))["attributes"]["id"]
                          .get<int>();
    std::vector<int> deps;
    waitForCondition([&Fed2Redo, &deps, rootId]() {
        Fed2Redo.query("root", "global_flush");
        deps = timeDependencies(Fed2Redo);
        return std::ranges::find(deps, rootId) != deps.end();
    });
    EXPECT_NE(std::ranges::find(deps, rootId), deps.end());
    EXPECT_EQ(std::ranges::find(deps, subId), deps.end());

    Fed2Redo.finalize();
    FedX->finalize();
    Fed1->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}

// wait until an async call of a federate has completed, for at most the given time
static bool waitForAsync(helics::Federate& fed,
                         std::chrono::milliseconds timeout = std::chrono::milliseconds(5000))
{
    return waitForCondition([&fed]() { return fed.isAsyncOperationCompleted(); }, timeout);
}

// a reentrant federate leaves from under a subbroker with its core and rejoins at the root; a
// federate that stays under the subbroker publishes to it, so what that federate sends must
// reach the rejoined federate through the root
TEST(dynamic_federation, rejoin_at_root_gets_data_from_subbroker_federate)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "atroot_c1";
    auto Fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    Fed1->registerGlobalPublication<double>("pub1");

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.coreName = "atroot_c2";
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);
    auto& pubx = FedX->registerGlobalPublication<double>("pubx");

    fedInfo.coreName = "atroot_c3";
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    auto Fed2 = std::make_shared<helics::ValueFederate>("fed2", fedInfo);
    Fed2->registerSubscription("pubx");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed2->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();
    Fed2->finalize();
    ASSERT_TRUE(
        waitForCondition([&brk]() { return brokerFedInfo(*brk, "fed2").first == "disconnected"; }));
    ASSERT_TRUE(
        waitForCondition([&sub]() { return brokerFedInfo(*sub, "fed2").first == "disconnected"; }));

    FedX->requestTimeAsync(1.0);
    EXPECT_EQ(Fed1->requestTime(1.0), 1.0);
    EXPECT_EQ(FedX->requestTimeComplete(), 1.0);

    helics::FederateInfo fedInfo2(helics::CoreType::TEST);
    fedInfo2.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              brk->getIdentifier());
    helics::ValueFederate Fed2Redo("fed2", fedInfo2);
    auto& inx = Fed2Redo.registerSubscription("pubx");
    // entering executing mode needs the time of fedx, which comes through the subbroker
    Fed2Redo.enterExecutingModeAsync();
    const bool entered = waitForAsync(Fed2Redo);
    EXPECT_TRUE(entered) << "the rejoined federate got no time from the subbroker";
    bool got{false};
    if (entered) {
        Fed2Redo.enterExecutingModeComplete();
        Fed1->requestTimeAsync(2.0);
        Fed2Redo.requestTimeAsync(1.0);
        pubx.publish(7.0);
        FedX->requestTimeAsync(2.0);
        if (waitForAsync(Fed2Redo)) {
            Fed2Redo.requestTimeComplete();
            Fed2Redo.requestTimeAsync(2.0);
            if (waitForAsync(Fed2Redo)) {
                Fed2Redo.requestTimeComplete();
                got = (inx.getDouble() == 7.0);
            }
        }
    }
    EXPECT_TRUE(got) << "no value from the federate under the subbroker";
    for (helics::Federate* fed :
         {static_cast<helics::Federate*>(Fed1.get()), static_cast<helics::Federate*>(FedX.get())}) {
        if (waitForAsync(*fed, std::chrono::milliseconds(2000))) {
            try {
                fed->requestTimeComplete();
            }
            catch (const helics::HelicsException&) {
                // the federate may already be in an error state
                ;
            }
        }
    }
    if (!got) {
        // release whatever still waits so the test ends
        Fed1->globalError(-1, "end test");
    }
    try {
        Fed2Redo.finalize();
        FedX->finalize();
        Fed1->finalize();
    }
    catch (const helics::HelicsException&) {
        // the federate may already be in an error state
        ;
    }
    sub->disconnect();
    brk->disconnect();
}

// a reentrant federate with an endpoint under a subbroker leaves cleanly, rejoins through the
// same subbroker and enters executing mode; messages then go both ways between it and a federate
// on the root, and a value federate keeps the subbroker in the federation
TEST(dynamic_federation, endpoint_federate_rejoins_after_finalize_under_subbroker)
{
    auto brk = helics::BrokerFactory::create(helics::CoreType::TEST, "--dynamic -f 3");
    brk->connect();
    auto sub = helics::BrokerFactory::create(helics::CoreType::TEST,
                                             "--dynamic --broker=" + brk->getIdentifier());
    sub->connect();

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "subrejoin_c1";
    auto Fed1 = std::make_shared<helics::MessageFederate>("fed1", fedInfo);
    auto& ept1 = Fed1->registerGlobalEndpoint("ept1");

    fedInfo.coreInitString = "--broker=" + sub->getIdentifier();
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT);
    fedInfo.coreName = "subrejoin_c3";
    auto Fed3 = std::make_shared<helics::MessageFederate>("fed3", fedInfo);
    Fed3->registerGlobalEndpoint("ept3");
    fedInfo.setFlagOption(HELICS_FLAG_REENTRANT, false);
    fedInfo.coreName = "subrejoin_c4";
    auto FedX = std::make_shared<helics::ValueFederate>("fedx", fedInfo);
    FedX->registerGlobalPublication<double>("pubx");

    Fed1->enterExecutingModeAsync();
    FedX->enterExecutingModeAsync();
    Fed3->enterExecutingMode();
    Fed1->enterExecutingModeComplete();
    FedX->enterExecutingModeComplete();
    Fed3->finalize();
    ASSERT_TRUE(waitForCondition([&brk]() {
        return brk->query("fed3", "state").find("disconnected") != std::string::npos;
    }));
    EXPECT_EQ(Fed1->requestTime(2.0), 2.0);

    helics::FederateInfo fedInfo3(helics::CoreType::TEST);
    fedInfo3.loadInfoFromArgs("--reentrant --force_new_core --dynamic --period=1.0s --broker=" +
                              sub->getIdentifier());
    helics::MessageFederate Fed3Redo("fed3", fedInfo3);
    auto& ept3 = Fed3Redo.registerGlobalEndpoint("ept3");
    EXPECT_TRUE(entersExecutingMode(Fed3Redo));
    EXPECT_GE(Fed3Redo.getCurrentTime(), helics::timeZero);

    ept1.sendTo("to fed3", "ept3");
    ept3.sendTo("to fed1", "ept1");
    // a message can be granted early, so each asks for time 4 until it is there
    auto stepTo = [](helics::Federate& fed, helics::Time target) {
        while (fed.getCurrentTime() < target) {
            fed.requestTimeAsync(target);
            if (!waitForCondition([&fed]() { return fed.isAsyncOperationCompleted(); },
                                  std::chrono::milliseconds(5000))) {
                return false;
            }
            fed.requestTimeComplete();
        }
        return true;
    };
    auto other = std::async(std::launch::async, [&]() { return stepTo(Fed3Redo, 4.0); });
    EXPECT_TRUE(stepTo(*Fed1, 4.0));
    EXPECT_TRUE(other.get());
    ASSERT_TRUE(ept3.hasMessage());
    EXPECT_EQ(ept3.getMessage()->to_string(), "to fed3");
    ASSERT_TRUE(ept1.hasMessage());
    EXPECT_EQ(ept1.getMessage()->to_string(), "to fed1");

    Fed3Redo.finalize();
    FedX->finalize();
    Fed1->finalize();
    sub->waitForDisconnect(std::chrono::milliseconds(500));
    brk->waitForDisconnect(std::chrono::milliseconds(500));
}
