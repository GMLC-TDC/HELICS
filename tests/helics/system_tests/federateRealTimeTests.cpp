/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.

SPDX-License-Identifier: BSD-3-Clause
*/

#include "../application_api/testFixtures.hpp"
#include "helics/application_api/Publications.hpp"
#include "helics/application_api/Subscriptions.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "helics/core/BrokerFactory.hpp"
#include "helics/core/CoreFactory.hpp"
#include "helics/core/helics_definitions.hpp"

#include "gtest/gtest.h"
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>

/** @file these test cases test out the real time mode for HELICS
 */

struct federate_realtime_tests: public FederateTestFixture, public ::testing::Test {};
#define CORE_TYPE_TO_TEST helics::CoreType::TEST

TEST_F(federate_realtime_tests, federate_delay_tests_ci_skip)
{
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "cdelay";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setFlagOption(helics::defs::Flags::REALTIME);
    fedInfo.setProperty(helics::defs::Properties::RT_LEAD, 0.1);
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 0.5);
    auto fed = std::make_shared<helics::ValueFederate>("test1", fedInfo);

    helics::Publication pubid(helics::InterfaceVisibility::GLOBAL,
                              fed,
                              "pub1",
                              helics::DataType::HELICS_DOUBLE);

    fed->registerSubscription("pub1");
    fed->enterExecutingMode();
    // publish string1 at time=0.0;
    auto now = std::chrono::steady_clock::now();
    helics::Time reqTime = 0.5;
    int outofTimeBounds = 0;
    for (int ii = 0; ii < 8; ++ii) {
        pubid.publish(static_cast<double>(reqTime));
        auto gtime = fed->requestTime(reqTime);
        auto ctime = std::chrono::steady_clock::now();
        EXPECT_EQ(gtime, reqTime);
        auto timeDifference = ctime - now;
        auto tdiff = helics::Time(timeDifference) - reqTime;

        if (tdiff < -0.15) {
            ++outofTimeBounds;
            //   printf ("tdiff=%f at time %f\n", static_cast<double> (tdiff), static_cast<double>
            //   (reqTime));
        }
        reqTime += 0.5;
    }
    EXPECT_LT(outofTimeBounds, 3);
    fed->finalize();
    broker->disconnect();
}

TEST_F(federate_realtime_tests, federate_trigger_tests_adelay_ci_skip)
{
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);

    fedInfo.coreName = "adelay";
    fedInfo.coreInitString = std::string("-f 2 --broker=") + broker->getIdentifier();
    fedInfo.setFlagOption(helics::defs::Flags::REALTIME);
    fedInfo.setProperty(helics::defs::Properties::RT_LAG, 0.1);
    fedInfo.setProperty(helics::defs::Properties::RT_LEAD, 0.1);
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 0.5);
    auto fed = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    fedInfo.setFlagOption(helics::defs::Flags::REALTIME, false);
    auto fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);
    helics::Publication pubid(helics::InterfaceVisibility::GLOBAL,
                              fed2,
                              "pub1",
                              helics::DataType::HELICS_DOUBLE);
    std::atomic<int> warnCounter{0};
    fed->setLoggingCallback(
        [&warnCounter](int logLevel, std::string_view /*unused*/, std::string_view /*unused*/) {
            if (logLevel == HELICS_LOG_LEVEL_WARNING) {
                ++warnCounter;
            }
        });
    fed->registerSubscription("pub1");
    fed2->enterExecutingModeAsync();
    fed->enterExecutingMode();
    fed2->enterExecutingModeComplete();
    // publish string1 at time=0.0;
    std::this_thread::sleep_for(std::chrono::seconds(5));
    helics::Time reqTime = 0.5;
    for (int ii = 0; ii < 8; ++ii) {
        if (ii < 5) {  // this is designed to go faster than real time for a little while, then the
                       // dependency will halt and
            // should trigger the force grant
            pubid.publish(static_cast<double>(reqTime));
            fed2->requestTimeAsync(reqTime);
        }

        auto gtime = fed->requestTime(reqTime);
        EXPECT_EQ(gtime, reqTime);

        reqTime += 0.5;
        if (ii < 5) {
            fed2->requestTimeComplete();
        }
    }
    EXPECT_EQ(warnCounter, 8);
    fed2->finalize();
    fed->finalize();
    broker->disconnect();
}

TEST_F(federate_realtime_tests, federate_trigger_tests_ci_skip)
{
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "ctrig";
    fedInfo.coreInitString = std::string("-f 2 --broker=") + broker->getIdentifier();
    fedInfo.setFlagOption(helics::defs::Flags::REALTIME);
    fedInfo.setProperty(helics::defs::Properties::RT_LAG, 0.1);
    fedInfo.setProperty(helics::defs::Properties::RT_LEAD, 0.1);
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 0.5);
    fedInfo.setProperty(helics::defs::Properties::LOG_LEVEL, HELICS_LOG_LEVEL_ERROR);

    auto fed = std::make_shared<helics::ValueFederate>("test1", fedInfo);
    fedInfo.setFlagOption(helics::defs::Flags::REALTIME, false);
    auto fed2 = std::make_shared<helics::ValueFederate>("test2", fedInfo);
    helics::Publication pubid(helics::InterfaceVisibility::GLOBAL,
                              fed2,
                              "pub1",
                              helics::DataType::HELICS_DOUBLE);

    fed->registerSubscription("pub1");
    fed2->enterExecutingModeAsync();
    fed->enterExecutingMode();
    fed2->enterExecutingModeComplete();
    // publish string1 at time=0.0;
    auto now = std::chrono::steady_clock::now();
    helics::Time reqTime = 0.5;
    int outofTimeBounds = 0;
    for (int ii = 0; ii < 8; ++ii) {
        if (ii < 5) {  // this is designed to go faster than real time for a little while, then the
                       // dependency will halt and
            // should trigger the force grant
            pubid.publish(static_cast<double>(reqTime));
            fed2->requestTimeAsync(reqTime);
        }

        auto gtime = fed->requestTime(reqTime);
        auto ctime = std::chrono::steady_clock::now();
        EXPECT_EQ(gtime, reqTime);
        auto timeDifference = ctime - now;
        auto tdiff = helics::Time(timeDifference) - reqTime;
        EXPECT_TRUE(tdiff >= -0.15);
        if (tdiff < -0.15) {
            ++outofTimeBounds;
            // printf ("tdiff=%f at time %f\n", static_cast<double> (tdiff), static_cast<double>
            // (reqTime));
        }
        if (tdiff > 0.15) {
            ++outofTimeBounds;
            // printf ("tdiff=%f at time %f\n", static_cast<double> (tdiff), static_cast<double>
            // (reqTime));
        }
        reqTime += 0.5;
        if (ii < 5) {
            fed2->requestTimeComplete();
        }
    }
    EXPECT_LT(outofTimeBounds, 3);
    fed2->finalize();
    fed->finalize();
    broker->disconnect();
}

/** a realtime federate that joins a dynamic federation late should be paced from the time it
 * entered executing mode, not from time 0*/
TEST_F(federate_realtime_tests, dynamic_late_join_ci_skip)
{
    extraBrokerArgs = "--dynamic";
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "clate1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    auto gtime = fed1->requestTime(10.0);
    EXPECT_EQ(gtime, 10.0);

    helics::FederateInfo lateInfo(CORE_TYPE_TO_TEST);
    lateInfo.coreName = "clate2";
    lateInfo.coreInitString = std::string("-f 1 --dynamic --broker=") + broker->getIdentifier();
    lateInfo.setFlagOption(helics::defs::Flags::REALTIME);
    lateInfo.setProperty(helics::defs::Properties::PERIOD, 0.5);
    auto late = std::make_shared<helics::ValueFederate>("late", lateInfo);
    late->registerSubscription("pub1");
    late->enterExecutingMode();
    auto entryTime = late->getCurrentTime();
    EXPECT_GT(entryTime, 5.0);
    // let the existing federate run ahead so only the realtime pacing holds the late one back
    fed1->requestTimeAsync(20.0);

    auto start = std::chrono::steady_clock::now();
    gtime = late->requestTime(entryTime + 0.5);
    EXPECT_EQ(gtime, entryTime + 0.5);
    auto elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    // paced from time 0 the first grant would wait for the full entry time
    EXPECT_LT(elapsed, 2.0);

    gtime = late->requestTime(entryTime + 2.0);
    EXPECT_EQ(gtime, entryTime + 2.0);
    elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    // still paced in real time after entry
    EXPECT_GT(elapsed, 1.8);
    EXPECT_LT(elapsed, 3.5);

    late->finalize();
    fed1->requestTimeComplete();
    fed1->finalize();
    broker->disconnect();
}

/** a realtime federate that joins late can enter at time 0 while the federation is at time 1; its
 * clock is anchored on the federation's time, so time 8 comes about 7 s after the entry*/
TEST_F(federate_realtime_tests, dynamic_late_join_at_zero_ci_skip)
{
    extraBrokerArgs = "--dynamic";
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "czero1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    EXPECT_EQ(fed1->requestTime(1.0), 1.0);

    helics::FederateInfo lateInfo(CORE_TYPE_TO_TEST);
    lateInfo.coreName = "czero2";
    lateInfo.coreInitString = std::string("-f 1 --dynamic --broker=") + broker->getIdentifier();
    lateInfo.setFlagOption(helics::defs::Flags::REALTIME);
    lateInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto late = std::make_shared<helics::ValueFederate>("late", lateInfo);
    late->registerSubscription("pub1");
    late->enterExecutingMode();
    ASSERT_EQ(late->getCurrentTime(), 0.0);
    // let the existing federate run ahead so only the realtime pacing holds the late one back
    fed1->requestTimeAsync(20.0);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(late->requestTime(8.0), 8.0);
    auto elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    // anchored on the entry it would wait 8 s, anchored on the grant it would not wait at all
    EXPECT_GT(elapsed, 6.0);
    EXPECT_LT(elapsed, 7.7);

    EXPECT_EQ(late->requestTime(9.0), 9.0);
    elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    EXPECT_GT(elapsed, 7.5);

    late->finalize();
    fed1->requestTimeComplete();
    fed1->finalize();
    broker->disconnect();
}

/** a realtime federate that joins late and enters at time 0 with nothing to depend on has no
 * federation time to go by, so it stays paced from its entry: a large first request is not granted
 * at once*/
TEST_F(federate_realtime_tests, dynamic_late_join_at_zero_no_dependency_ci_skip)
{
    extraBrokerArgs = "--dynamic";
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "cnodep1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    EXPECT_EQ(fed1->requestTime(3.0), 3.0);

    helics::FederateInfo lateInfo(CORE_TYPE_TO_TEST);
    lateInfo.coreName = "cnodep2";
    lateInfo.coreInitString = std::string("-f 1 --dynamic --broker=") + broker->getIdentifier();
    lateInfo.setFlagOption(helics::defs::Flags::REALTIME);
    lateInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto late = std::make_shared<helics::ValueFederate>("late", lateInfo);
    late->registerGlobalPublication<double>("pub2");
    late->enterExecutingMode();
    ASSERT_EQ(late->getCurrentTime(), 0.0);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(late->requestTime(4.0), 4.0);
    auto elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    // anchored on its first grant it would get time 4 at once
    EXPECT_GT(elapsed, 3.0);

    late->finalize();
    fed1->finalize();
    broker->disconnect();
}

/** a late realtime federate that enters at time 0 with no dependency and subscribes once it is
 * executing is anchored on its first grant, capped at the time of the federate it now depends on*/
TEST_F(federate_realtime_tests, dynamic_late_join_at_zero_dependency_after_entry_ci_skip)
{
    extraBrokerArgs = "--dynamic";
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "cdepafter1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    EXPECT_EQ(fed1->requestTime(4.0), 4.0);

    helics::FederateInfo lateInfo(CORE_TYPE_TO_TEST);
    lateInfo.coreName = "cdepafter2";
    lateInfo.coreInitString = std::string("-f 1 --dynamic --broker=") + broker->getIdentifier();
    lateInfo.setFlagOption(helics::defs::Flags::REALTIME);
    lateInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto late = std::make_shared<helics::ValueFederate>("late", lateInfo);
    late->registerGlobalPublication<double>("pub2");
    late->enterExecutingMode();
    ASSERT_EQ(late->getCurrentTime(), 0.0);
    late->registerSubscription("pub1");
    late->query("root", "global_flush");
    fed1->requestTimeAsync(20.0);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(late->requestTime(6.0), 6.0);
    auto elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    // anchored on its entry it would wait 6 s; on the federation's time 4, about 2 s
    EXPECT_LT(elapsed, 4.5);

    late->finalize();
    fed1->requestTimeComplete();
    fed1->finalize();
    broker->disconnect();
}

/** a realtime observer is paced from its entry like a federate that started with the federation;
 * it only checks a lower bound on the wait, so a slow machine cannot make it fail*/
TEST_F(federate_realtime_tests, observer_paced_from_entry)
{
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "cobs1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    EXPECT_EQ(fed1->requestTime(5.0), 5.0);

    auto cobs =
        helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                    "cobs2",
                                    std::string("--observer --broker=") + broker->getIdentifier());
    ASSERT_TRUE(cobs->connect());
    helics::FederateInfo obsInfo(CORE_TYPE_TO_TEST);
    obsInfo.observer = true;
    obsInfo.coreName = "cobs2";
    obsInfo.setFlagOption(helics::defs::Flags::REALTIME);
    obsInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto obs = std::make_shared<helics::ValueFederate>("obs", obsInfo);
    obs->enterExecutingMode();
    ASSERT_EQ(obs->getCurrentTime(), 0.0);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(obs->requestTime(2.0), 2.0);
    auto elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    EXPECT_GT(elapsed, 1.5);

    obs->finalize();
    cobs->disconnect();
    fed1->finalize();
    broker->disconnect();
}

/** a late federate with an offset beyond the federation's time must not enter ahead of it*/
TEST_F(federate_realtime_tests, dynamic_late_join_offset_not_ahead)
{
    extraBrokerArgs = "--dynamic";
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "coff1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    auto& pub = fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    EXPECT_EQ(fed1->requestTime(10.0), 10.0);

    helics::FederateInfo lateInfo(CORE_TYPE_TO_TEST);
    lateInfo.coreName = "coff2";
    lateInfo.coreInitString = std::string("-f 1 --dynamic --broker=") + broker->getIdentifier();
    lateInfo.setProperty(helics::defs::Properties::PERIOD, 5.0);
    lateInfo.setProperty(helics::defs::Properties::OFFSET, 20.0);
    auto late = std::make_shared<helics::ValueFederate>("late", lateInfo);
    auto& sub = late->registerSubscription("pub1");
    late->enterExecutingMode();
    // the federation is at 10 and can still publish at 11 to 19
    EXPECT_LE(late->getCurrentTime(), 10.0);

    late->requestTimeAsync(20.0);
    EXPECT_EQ(fed1->requestTime(12.0), 12.0);
    pub.publish(3.0);
    fed1->requestTimeAsync(30.0);
    EXPECT_EQ(late->requestTimeComplete(), 20.0);
    EXPECT_TRUE(sub.isUpdated());

    late->finalize();
    fed1->requestTimeComplete();
    fed1->finalize();
    broker->disconnect();
}

/** a late realtime federate with a period longer than the step of the federation is paced from the
 * federation's time, not from it rounded up to its own period*/
TEST_F(federate_realtime_tests, dynamic_late_join_period_not_ahead_ci_skip)
{
    extraBrokerArgs = "--dynamic";
    auto broker = AddBroker("test", 1);
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreName = "cround1";
    fedInfo.coreInitString = std::string("-f 1 --broker=") + broker->getIdentifier();
    fedInfo.setProperty(helics::defs::Properties::PERIOD, 1.0);
    auto fed1 = std::make_shared<helics::ValueFederate>("fed1", fedInfo);
    fed1->registerGlobalPublication<double>("pub1");
    fed1->enterExecutingMode();
    EXPECT_EQ(fed1->requestTime(1.0), 1.0);

    helics::FederateInfo lateInfo(CORE_TYPE_TO_TEST);
    lateInfo.coreName = "cround2";
    lateInfo.coreInitString = std::string("-f 1 --dynamic --broker=") + broker->getIdentifier();
    lateInfo.setFlagOption(helics::defs::Flags::REALTIME);
    lateInfo.setProperty(helics::defs::Properties::PERIOD, 5.0);
    auto late = std::make_shared<helics::ValueFederate>("late", lateInfo);
    late->registerSubscription("pub1");
    late->enterExecutingMode();
    ASSERT_EQ(late->getCurrentTime(), 0.0);
    fed1->requestTimeAsync(20.0);

    auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(late->requestTime(5.0), 5.0);
    auto elapsed = helics::Time(std::chrono::steady_clock::now() - start);
    // the federation was at 1 at the entry, so time 5 is about 4 s later
    EXPECT_GT(elapsed, 3.0);

    late->finalize();
    fed1->requestTimeComplete();
    fed1->finalize();
    broker->disconnect();
}
