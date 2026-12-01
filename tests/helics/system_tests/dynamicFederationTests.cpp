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
#include "helics/helics-config.h"
#include "helics/helics.hpp"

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
