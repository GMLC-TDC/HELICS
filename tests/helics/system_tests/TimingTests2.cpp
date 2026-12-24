/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include "gtest/gtest.h"
#include <complex>

/** these test cases test out the value converters
 */
#include "../application_api/testFixtures.hpp"
#include "helics/helics.hpp"

#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

struct timing2: public FederateTestFixture, public ::testing::Test {};
/** just a check that in the simple case we do actually get the time back we requested*/

TEST_F(timing2, small_time)
{
    SetupTest<helics::ValueFederate>("test", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    // auto& pub1_a = helics::make_publication<double>(helics::InterfaceVisibility::GLOBAL, vFed1,
    // "pub1_a"); auto& pub1_b =
    // helics::make_publication<double>(helics::InterfaceVisibility::GLOBAL, vFed1, "pub1_b"); auto&
    // pub2_a = helics::make_publication<double>(helics::InterfaceVisibility::GLOBAL, vFed2,
    // "pub2_a"); auto& pub2_b =
    // helics::make_publication<double>(helics::InterfaceVisibility::GLOBAL, vFed2, "pub2_b");

    auto& pub1_a = vFed1->registerGlobalPublication<double>("pub1_a");
    auto& pub1_b = vFed1->registerGlobalPublication<double>("pub1_b");
    auto& pub2_a = vFed2->registerGlobalPublication<double>("pub2_a");
    auto& pub2_b = vFed2->registerGlobalPublication<double>("pub2_b");

    auto sub1_a = vFed2->registerSubscription("pub1_a");
    auto sub1_b = vFed2->registerSubscription("pub1_b");
    auto sub2_a = vFed2->registerSubscription("pub2_a");
    auto sub2_b = vFed2->registerSubscription("pub2_b");
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    auto echoRun = [&]() {
        helics::Time grantedTime = helics::timeZero;
        helics::Time stopTime(100, time_units::ns);
        while (grantedTime < stopTime) {
            grantedTime = vFed2->requestTime(stopTime);
            if (sub1_a.isUpdated()) {
                auto val = sub1_a.getValue<double>();
                pub2_a.publish(val);
            }
            if (sub1_b.isUpdated()) {
                auto val = sub1_b.getValue<double>();
                pub2_b.publish(val);
            }
        }
    };

    auto fut = std::async(echoRun);
    helics::Time grantedTime = helics::timeZero;
    helics::Time requestedTime(10, time_units::ns);
    helics::Time stopTime(100, time_units::ns);
    while (grantedTime < stopTime) {
        grantedTime = vFed1->requestTime(requestedTime);
        if (grantedTime == requestedTime) {
            pub1_a.publish(10.3);
            pub1_b.publish(11.2);
            requestedTime += helics::Time(10, time_units::ns);
        } else {
            EXPECT_TRUE(grantedTime == requestedTime - helics::Time(9, time_units::ns));
            // printf("grantedTime=%e\n", static_cast<double>(grantedTime));
            if (sub2_a.isUpdated()) {
                EXPECT_EQ(sub2_a.getValue<double>(), 10.3);
            }
            if (sub2_b.isUpdated()) {
                EXPECT_EQ(sub2_b.getValue<double>(), 11.2);
            }
        }
    }
    vFed1->finalize();
    fut.get();
    vFed2->finalize();
}

TEST_F(timing2, numbers)
{
    EXPECT_EQ(helics::cBigTime, helics::Time{cHelicsBigNumber});
    EXPECT_EQ(helics::cMaxTime, helics::Time{cHelicsMaxTimeValue});
    EXPECT_LT(helics::cBigTime, helics::Time::maxVal());
    EXPECT_GT(helics::cBigTime, cHelicsTerminateTime);
    EXPECT_GT(helics::cBigTime, helics::Time{9000000000.0});
    EXPECT_GT(helics::cTerminationTime, helics::Time{static_cast<double>(0xFFFFFFFFLL)});
}

/** based on bug found by Manoj Kumar Cebol Sundarrajan
where a very small period could cause the time to be negative
*/
TEST_F(timing2, small_period)
{
    SetupTest<helics::MessageFederate>("test", 3);
    auto receiver = GetFederateAs<helics::MessageFederate>(0);
    receiver->setProperty(helics::defs::Properties::TIME_DELTA, 1.0);
    receiver->setProperty(helics::defs::Properties::PERIOD, 0.000001);
    receiver->setProperty(helics::defs::Properties::OFFSET, 0.0);
    auto send1 = GetFederateAs<helics::MessageFederate>(1);
    auto send2 = GetFederateAs<helics::MessageFederate>(2);

    auto& receiverEndpoint = receiver->registerEndpoint("data");
    auto& sendEndpoint1 = send1->registerEndpoint("data");
    auto& sendEndpoint2 = send2->registerEndpoint("data");

    int cnt = 0;
    int cmess = 0;
    auto rxrun = [receiver, &receiverEndpoint, &cnt, &cmess]() {
        receiver->enterExecutingMode();
        helics::Time maxtime = 1e9;
        helics::Time ctime = -1;
        while (ctime < maxtime) {
            ctime = receiver->requestTime(maxtime);
            // std::cout << "receiver: granted time " << static_cast<double> (ctime) << std::endl;
            ++cnt;
            while (receiverEndpoint.hasMessage()) {
                auto message = receiverEndpoint.getMessage();
                // std::cout << "receiver: message from " << message->source << " with data " <<
                // message->data.to_string ()
                //           << std::endl;
                ++cmess;
            }
            if (cnt > 300) {
                break;
            }
        }
        receiver->finalize();
    };
    auto send1run = [send1, &sendEndpoint1]() {
        send1->enterExecutingMode();
        helics::Time ctime = helics::timeZero;
        while (ctime <= 10.0) {
            ctime += 1.0;
            ctime = send1->requestTime(ctime);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            //   std::cout << "sender1: sending message at time " << static_cast<double> (ctime) <<
            //   std::endl;
            sendEndpoint1.sendTo("3.14", "fed0/data");
        }
        send1->finalize();
    };

    auto send2run = [send2, &sendEndpoint2]() {
        send2->enterExecutingMode();
        helics::Time ctime = helics::timeZero;
        while (ctime <= 10.0) {
            ctime += 1.0;
            ctime = send2->requestTime(ctime);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            // std::cout << "sender2: sending message at time " << static_cast<double> (ctime) <<
            // std::endl;
            sendEndpoint2.sendTo("3.14", "fed0/data");
        }
        send2->finalize();
    };

    auto futrx = std::async(std::launch::async, rxrun);
    auto futs1 = std::async(std::launch::async, send1run);
    auto futs2 = std::async(std::launch::async, send2run);

    futs1.get();
    futs2.get();
    futrx.get();
    EXPECT_EQ(cnt, 12);
    EXPECT_EQ(cmess, 22);
}

// Tests out the restrictive time policy
TEST_F(timing2, ring3)
{
    SetupTest<helics::ValueFederate>("test_2", 3);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    auto vFed3 = GetFederateAs<helics::ValueFederate>(2);
    vFed1->setFlagOption(helics::defs::RESTRICTIVE_TIME_POLICY);
    vFed2->setFlagOption(helics::defs::RESTRICTIVE_TIME_POLICY);
    vFed3->setFlagOption(helics::defs::RESTRICTIVE_TIME_POLICY);

    auto& pub1 = vFed1->registerGlobalPublication<double>("pub1");
    auto& pub2 = vFed2->registerGlobalPublication<double>("pub2");
    auto& pub3 = vFed3->registerGlobalPublication<double>("pub3");
    auto& sub1 = vFed1->registerSubscription("pub3");
    auto& sub2 = vFed2->registerSubscription("pub1");
    auto& sub3 = vFed3->registerSubscription("pub2");
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingModeAsync();
    vFed3->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed2->enterExecutingModeComplete();
    pub1.publish(45.7);
    vFed1->requestTimeAsync(50.0);
    vFed2->requestTimeAsync(50.0);
    vFed3->requestTimeAsync(50.0);

    auto newTime = vFed2->requestTimeComplete();
    EXPECT_EQ(newTime, 1e-9);
    EXPECT_TRUE(sub2.isUpdated());
    double val = sub2.getValue<double>();
    pub2.publish(val);
    vFed2->requestTimeAsync(50.0);
    newTime = vFed3->requestTimeComplete();
    EXPECT_EQ(newTime, 1e-9);
    EXPECT_TRUE(sub3.isUpdated());
    val = sub3.getValue<double>();
    pub3.publish(val);
    vFed3->requestTimeAsync(50.0);
    newTime = vFed1->requestTimeComplete();
    EXPECT_EQ(newTime, 1e-9);
    EXPECT_TRUE(sub1.isUpdated());
    val = sub1.getValue<double>();
    pub1.publish(val);
    vFed1->requestTimeAsync(50.0);
    // round 2 for time
    newTime = vFed2->requestTimeComplete();
    EXPECT_EQ(newTime, 2e-9);
    EXPECT_TRUE(sub2.isUpdated());
    val = sub2.getValue<double>();
    pub2.publish(val);
    vFed2->requestTimeAsync(50.0);
    newTime = vFed3->requestTimeComplete();
    EXPECT_EQ(newTime, 2e-9);
    EXPECT_TRUE(sub3.isUpdated());
    val = sub3.getValue<double>();
    pub3.publish(val);
    vFed3->requestTimeAsync(50.0);
    newTime = vFed1->requestTimeComplete();
    EXPECT_EQ(newTime, 2e-9);
    EXPECT_TRUE(sub1.isUpdated());
    val = sub1.getValue<double>();
    pub1.publish(val);
    vFed1->requestTimeAsync(50.0);
    // round 3
    newTime = vFed2->requestTimeComplete();
    EXPECT_EQ(newTime, 3e-9);
    EXPECT_TRUE(sub2.isUpdated());
    val = sub2.getValue<double>();
    EXPECT_DOUBLE_EQ(val, 45.7);
    vFed2->finalize();
    newTime = vFed3->requestTimeComplete();
    EXPECT_EQ(newTime, 50.0);
    EXPECT_TRUE(!sub3.isUpdated());
    val = sub3.getValue<double>();
    EXPECT_DOUBLE_EQ(val, 45.7);
    vFed3->finalize();
    newTime = vFed1->requestTimeComplete();
    EXPECT_EQ(newTime, 50.0);
    EXPECT_TRUE(!sub1.isUpdated());
    vFed1->finalize();
}

TEST_F(timing2, wait_for_current_time_exec_extry)
{
    extraBrokerArgs = "--debugging";
    auto broker = AddBroker("test", 2);
    extraCoreArgs = "--debugging";
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);

    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    vFed2->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);

    auto& pub1_1 = vFed1->registerGlobalPublication<double>("pub1_1");
    vFed1->registerSubscription("pub2_1");

    vFed2->registerGlobalPublication<double>("pub2_1");

    auto& sub2_1 = vFed2->registerSubscription("pub1_1");
    sub2_1.setDefault(9.9);

    vFed2->enterExecutingModeAsync();
    vFed1->enterExecutingMode();

    pub1_1.publish(3.5);

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());

    vFed1->requestTimeAsync(1.0);

    vFed2->enterExecutingModeComplete();
    // verify the correct value is available at time=0;
    EXPECT_EQ(sub2_1.getValue<double>(), 3.5);

    vFed2->requestTimeAsync(5.0);

    auto retTime = vFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    vFed1->finalize();

    retTime = vFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 5.0);

    vFed2->finalize();
}

TEST_F(timing2, wait_for_current_time_flag)
{
    SetupTest<helics::ValueFederate>("test_2", 3);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    auto vFed3 = GetFederateAs<helics::ValueFederate>(2);

    vFed3->setFlagOption(helics::defs::Flags::WAIT_FOR_CURRENT_TIME_UPDATE);

    auto pub1 = vFed1->registerGlobalPublication<double>("pub1");

    auto& sub2 = vFed2->registerSubscription("pub1");
    auto& sub3 = vFed3->registerSubscription("pub1");
    sub2.setDefault(2.6);
    sub3.setDefault(1.9);
    vFed3->enterExecutingModeAsync();
    vFed2->enterExecutingModeAsync();
    vFed1->enterExecutingMode();

    vFed2->enterExecutingModeComplete();
    // this works since there are no reverse dependencies
    vFed1->requestTime(1.0);
    pub1.publish(3.5);
    vFed3->enterExecutingModeComplete();

    auto tm1 = vFed1->requestTime(3.0);
    EXPECT_EQ(tm1, 3.0);
    auto tm2 = vFed2->requestTime(1.0);
    EXPECT_EQ(tm2, 1.0);
    double val2 = sub2.getValue<double>();
    EXPECT_DOUBLE_EQ(val2, 2.6);  // shouldn't have gotten the update

    auto tm3 = vFed3->requestTime(1.0);
    EXPECT_EQ(tm3, 1.0);
    double val3 = sub3.getValue<double>();
    EXPECT_DOUBLE_EQ(val3,
                     3.5);  // should have gotten the update from the wait_for_current_time_flag

    tm2 = vFed2->requestTime(2.0);
    EXPECT_EQ(tm2, helics::Time(1.0) + helics::Time(1, time_units::ns));

    tm3 = vFed3->requestTime(2.0);
    EXPECT_EQ(tm3, 2.0);

    val2 = sub2.getValue<double>();
    val3 = sub3.getValue<double>();
    EXPECT_DOUBLE_EQ(val2, 3.5);
    EXPECT_DOUBLE_EQ(val3, 3.5);

    pub1.publish(9.3);
    vFed1->finalize();

    // Now check that iteration works
    tm3 = vFed2->requestTime(3.0);
    EXPECT_EQ(tm3, 3.0);
    val2 = sub2.getValue<double>();
    EXPECT_DOUBLE_EQ(val2, 3.5);

    auto itTime = vFed2->requestTimeIterative(4.0, helics::IterationRequest::ITERATE_IF_NEEDED);
    EXPECT_EQ(itTime.state, helics::IterationResult::ITERATING);
    EXPECT_EQ(itTime.grantedTime, 3.0);
    val2 = sub2.getValue<double>();
    EXPECT_DOUBLE_EQ(val2, 9.3);

    itTime = vFed2->requestTimeIterative(4.0, helics::IterationRequest::ITERATE_IF_NEEDED);
    EXPECT_EQ(itTime.state, helics::IterationResult::NEXT_STEP);
    EXPECT_EQ(itTime.grantedTime, 4.0);
    val2 = sub2.getValue<double>();
    EXPECT_DOUBLE_EQ(val2, 9.3);

    vFed2->finalize();

    // Now test the wait_for_current_time with iteration enabled
    auto itTime3 = vFed3->requestTimeIterative(3.0, helics::IterationRequest::ITERATE_IF_NEEDED);
    EXPECT_EQ(itTime3.state, helics::IterationResult::NEXT_STEP);
    EXPECT_EQ(itTime3.grantedTime, 3.0);
    val3 = sub3.getValue<double>();
    EXPECT_DOUBLE_EQ(val3, 9.3);

    vFed3->finalize();
}

TEST_F(timing2, wait_for_current_time_flag2)
{
    extraBrokerArgs = "--debugging";
    auto broker = AddBroker("test", 2);
    extraCoreArgs = "--debugging";
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);

    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    vFed2->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);

    auto& pub1_1 = vFed1->registerGlobalPublication<double>("pub1_1");
    auto& pub1_2 = vFed1->registerGlobalPublication<double>("pub1_2");
    vFed1->registerSubscription("pub2_1");

    vFed2->registerGlobalPublication<double>("pub2_1");

    auto& sub2_1 = vFed2->registerSubscription("pub1_1");
    auto& sub2_2 = vFed2->registerSubscription("pub1_2");
    sub2_1.setDefault(9.9);
    sub2_2.setDefault(10.5);

    vFed2->enterExecutingModeAsync();
    vFed1->enterExecutingMode();

    pub1_1.publish(3.5);

    vFed1->requestTimeAsync(1.0);

    vFed2->enterExecutingModeComplete();
    EXPECT_EQ(sub2_1.getValue<double>(), 3.5);

    vFed2->requestTimeAsync(5.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());

    auto retTime = vFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    pub1_2.publish(8.8);

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());

    vFed1->requestTimeAsync(3.0);
    retTime = vFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    EXPECT_EQ(sub2_2.getValue<double>(), 8.8);

    vFed2->requestTimeAsync(7.0);
    retTime = vFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 3.0);
    pub1_1.publish(5.4);

    broker.reset();
    vFed1->finalize();

    retTime = vFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 3.0);

    retTime = vFed2->requestTime(7.0);
    EXPECT_EQ(retTime, 7.0);
    vFed2->finalize();
}

TEST_F(timing2, wait_for_current_time_flag2_error)
{
    extraBrokerArgs = "--debugging --consoleloglevel=no_print";
    auto broker = AddBroker("test", 2);
    extraCoreArgs = "--debugging --consoleloglevel=no_print";
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);

    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    vFed2->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);
    vFed1->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);
    vFed1->registerGlobalPublication<double>("pub1_1");
    vFed1->registerGlobalPublication<double>("pub1_2");
    vFed1->registerSubscription("pub2_1");

    vFed2->registerGlobalPublication<double>("pub2_1");

    auto& sub2_1 = vFed2->registerSubscription("pub1_1");
    auto& sub2_2 = vFed2->registerSubscription("pub1_2");
    sub2_1.setDefault(9.9);
    sub2_2.setDefault(10.5);

    vFed2->enterExecutingModeAsync();
    auto res = vFed1->enterExecutingMode();
    EXPECT_EQ(res, helics::IterationResult::ERROR_RESULT);

    res = vFed2->enterExecutingModeComplete();
    EXPECT_EQ(res, helics::IterationResult::ERROR_RESULT);

    broker.reset();
    vFed1->finalize();
    vFed2->finalize();
}

TEST_F(timing2, wait_for_current_time_flag_self)
{
    extraBrokerArgs = "--debugging";
    auto broker = AddBroker("test", 2);
    extraCoreArgs = "--debugging";
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0);

    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    vFed2->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);

    auto& pub1_1 = vFed1->registerGlobalPublication<double>("pub1_1");
    auto& pub1_2 = vFed1->registerGlobalPublication<double>("pub1_2");
    vFed1->registerSubscription("pub2_1");

    vFed2->registerGlobalPublication<double>("pub2_1");
    vFed2->registerGlobalPublication<double>("pub2_2");

    auto& sub2_1 = vFed2->registerSubscription("pub1_1");
    auto& sub2_2 = vFed2->registerSubscription("pub1_2");
    auto& sub2_self = vFed2->registerSubscription("pub2_2");
    sub2_1.setDefault(9.9);
    sub2_2.setDefault(10.5);
    sub2_self.setDefault(3.3);

    vFed2->enterExecutingModeAsync();
    vFed1->enterExecutingMode();

    pub1_1.publish(3.5);

    vFed1->requestTimeAsync(1.0);

    vFed2->enterExecutingModeComplete();
    EXPECT_EQ(sub2_1.getValue<double>(), 3.5);

    vFed2->requestTimeAsync(5.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());

    auto retTime = vFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    pub1_2.publish(8.8);

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());

    vFed1->requestTimeAsync(3.0);
    retTime = vFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    EXPECT_EQ(sub2_2.getValue<double>(), 8.8);

    vFed2->requestTimeAsync(7.0);
    retTime = vFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 3.0);
    pub1_1.publish(5.4);

    broker.reset();
    vFed1->finalize();

    retTime = vFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 3.0);

    retTime = vFed2->requestTime(7.0);
    EXPECT_EQ(retTime, 7.0);
    vFed2->finalize();
}

TEST_F(timing2, wait_for_current_time_flag_endpoint_error)
{
    extraBrokerArgs = "--debugging --loglevel=no_print";
    auto broker = AddBroker("test", 2);
    extraCoreArgs = "--debugging --loglevel=no_print";
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0);
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0);

    auto mFed1 = GetFederateAs<helics::MessageFederate>(0);
    auto mFed2 = GetFederateAs<helics::MessageFederate>(1);
    mFed2->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);
    // this should cause an error later
    mFed1->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);
    mFed1->registerGlobalEndpoint("ept1");

    mFed2->registerGlobalEndpoint("ept2");

    mFed2->enterExecutingModeAsync();

    auto res = mFed1->enterExecutingMode();
    EXPECT_EQ(res, helics::IterationResult::ERROR_RESULT);

    res = mFed2->enterExecutingModeComplete();
    EXPECT_EQ(res, helics::IterationResult::ERROR_RESULT);

    mFed1->disconnect();

    mFed2->disconnect();
    broker->disconnect();
    broker.reset();
}

TEST_F(timing2, wait_for_current_time_flag_endpoint_nocov)
{
    extraBrokerArgs = "--debugging";
    auto broker = AddBroker("test", 2);
    extraCoreArgs = "--debugging";
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0);
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0);

    auto mFed1 = GetFederateAs<helics::MessageFederate>(0);
    auto mFed2 = GetFederateAs<helics::MessageFederate>(1);
    mFed2->setFlagOption(helics::defs::WAIT_FOR_CURRENT_TIME_UPDATE);

    mFed1->setProperty(helics::defs::GRANT_TIMEOUT, 1.0);
    mFed2->setProperty(helics::defs::GRANT_TIMEOUT, 1.0);

    auto& ept1 = mFed1->registerGlobalEndpoint("ept1");

    auto& ept2 = mFed2->registerGlobalEndpoint("ept2");

    mFed2->enterExecutingModeAsync();
    mFed1->enterExecutingMode();

    ept1.sendTo("message1", "ept2");

    mFed1->requestTimeAsync(1.0);

    mFed2->enterExecutingModeComplete();
    EXPECT_TRUE(ept2.hasMessage());

    mFed2->requestTimeAsync(5.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(mFed2->isAsyncOperationCompleted());

    auto retTime = mFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    ept1.sendTo("message2", "ept2");

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(mFed2->isAsyncOperationCompleted());

    mFed1->requestTimeAsync(3.0);
    retTime = mFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 1.0);

    EXPECT_EQ(ept2.pendingMessageCount(), 2U);

    mFed2->requestTimeAsync(7.0);
    retTime = mFed1->requestTimeComplete();
    EXPECT_EQ(retTime, 3.0);
    ept1.sendTo("message3", "ept2");

    broker.reset();
    mFed1->disconnect();

    retTime = mFed2->requestTimeComplete();
    EXPECT_EQ(retTime, 3.0);

    retTime = mFed2->requestTime(7.0);
    EXPECT_EQ(retTime, 7.0);
    EXPECT_EQ(ept2.pendingMessageCount(), 3U);
    mFed2->disconnect();
}

TEST_F(timing2, offset_timing)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    vFed1->setFlagOption(helics::defs::Flags::IGNORE_TIME_MISMATCH_WARNINGS);
    vFed2->setFlagOption(helics::defs::Flags::IGNORE_TIME_MISMATCH_WARNINGS);
    vFed1->setProperty(helics::defs::Properties::PERIOD, 60.0);
    vFed2->setProperty(helics::defs::Properties::PERIOD, 60.0);
    vFed1->setProperty(helics::defs::Properties::OFFSET, 10.0);

    auto& pub1 = vFed1->registerGlobalPublication<double>("pub1");

    auto& sub2 = vFed2->registerSubscription("pub1");
    sub2.setDefault(2.6);

    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();

    // this works since there are no reverse dependencies
    auto tm1 = vFed1->requestTime(70.0);
    EXPECT_EQ(tm1, 70.0);
    pub1.publish(3.5);
    tm1 = vFed1->requestTime(120.0);
    EXPECT_EQ(tm1, 130.0);

    auto tm2 = vFed2->requestTime(60.0);
    EXPECT_EQ(tm2, 60.0);
    tm2 = vFed2->requestTime(70.0);
    EXPECT_EQ(tm2, 120.0);
    double val2 = sub2.getValue<double>();
    EXPECT_DOUBLE_EQ(val2, 3.5);  // shouldn't have gotten the update

    vFed1->disconnect();
    vFed2->disconnect();
}

// Tests out the time barrier
TEST_F(timing2, time_barrier1)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    brokers[0]->setTimeBarrier(2.0);
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed1->requestTimeAsync(3.0);
    auto rtime = vFed2->requestTime(1.89);
    EXPECT_EQ(rtime, 1.89);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    brokers[0]->clearTimeBarrier();
    rtime = vFed1->requestTimeComplete();
    EXPECT_EQ(rtime, 3.0);
    vFed1->finalize();
    vFed2->finalize();
}

// Tests that the time barrier is working even when set before federate registration
TEST_F(timing2, time_barrier_pre_reg)
{
    auto broker = AddBroker("test", 2);

    AddFederates<helics::ValueFederate>("test", 1, broker, helics::Time::epsilon(), "fed");
    broker->setTimeBarrier(2.0);
    broker->query("root", "flush");
    AddFederates<helics::ValueFederate>("test", 1, broker, helics::Time::epsilon(), "fed");

    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);

    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed1->requestTimeAsync(3.0);
    auto rtime = vFed2->requestTime(1.89);
    EXPECT_EQ(rtime, 1.89);

    vFed2->requestTimeAsync(2.5);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());

    brokers[0]->clearTimeBarrier();
    rtime = vFed2->requestTimeComplete();
    EXPECT_EQ(rtime, 2.5);
    rtime = vFed1->requestTimeComplete();
    EXPECT_EQ(rtime, 3.0);
    vFed1->finalize();
    vFed2->finalize();
}

TEST_F(timing2, time_barrier_update)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    brokers[0]->setTimeBarrier(2.0);
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed1->requestTimeAsync(3.0);
    auto rtime = vFed2->requestTime(1.89);
    EXPECT_EQ(rtime, 1.89);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    /** test the barriers query*/
    auto qres = brokers[0]->query("root", "barriers");
    EXPECT_NE(qres.find("\"time\""), std::string::npos);
    EXPECT_NE(qres.find("2.0"), std::string::npos);
    EXPECT_NE(qres.find("barriers"), std::string::npos);

    brokers[0]->setTimeBarrier(4.0);
    rtime = vFed1->requestTimeComplete();
    EXPECT_EQ(rtime, 3.0);

    vFed1->finalize();
    vFed2->finalize();
}

TEST_F(timing2, time_barrier_clear)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);

    brokers[0]->setTimeBarrier(0.0);
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingModeAsync();

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    brokers[0]->setTimeBarrier(2.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    vFed1->enterExecutingModeComplete();
    vFed2->enterExecutingModeComplete();
    vFed1->requestTimeAsync(1.0);
    vFed2->requestTimeAsync(1.0);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());

    brokers[0]->setTimeBarrier(3.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    auto grantedTime = vFed1->requestTimeComplete();
    EXPECT_EQ(grantedTime, 1.0);
    grantedTime = vFed2->requestTimeComplete();
    EXPECT_EQ(grantedTime, 1.0);

    vFed1->requestTimeAsync(3.0);
    auto rtime = vFed2->requestTime(1.89);
    EXPECT_EQ(rtime, 1.89);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    brokers[0]->clearTimeBarrier();
    rtime = vFed1->requestTimeComplete();
    EXPECT_EQ(rtime, 3.0);

    vFed1->finalize();
    vFed2->finalize();
}

TEST_F(timing2, time_barrier_clear2)
{
    SetupTest<helics::ValueFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::ValueFederate>(0);
    auto vFed2 = GetFederateAs<helics::ValueFederate>(1);
    /** establish dependencies between the federates*/
    vFed1->registerGlobalPublication<double>("pub1");
    vFed2->registerGlobalPublication<double>("pub2");
    vFed1->registerSubscription("pub2");
    vFed2->registerSubscription("pub1");

    brokers[0]->setTimeBarrier(0.0);
    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingModeAsync();

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    brokers[0]->setTimeBarrier(2.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    vFed1->enterExecutingModeComplete();
    vFed2->enterExecutingModeComplete();
    vFed1->requestTimeAsync(1.0);
    vFed2->requestTimeAsync(1.0);

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());

    brokers[0]->setTimeBarrier(3.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    auto grantedTime = vFed1->requestTimeComplete();
    EXPECT_EQ(grantedTime, 1.0);
    grantedTime = vFed2->requestTimeComplete();
    EXPECT_EQ(grantedTime, 1.0);

    vFed1->requestTimeAsync(3.0);
    auto rtime = vFed2->requestTime(1.89);
    EXPECT_EQ(rtime, 1.89);
    vFed2->requestTimeAsync(3.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    brokers[0]->clearTimeBarrier();
    rtime = vFed1->requestTimeComplete();
    EXPECT_EQ(rtime, 3.0);
    rtime = vFed2->requestTimeComplete();
    EXPECT_EQ(rtime, 3.0);

    vFed1->finalize();
    vFed2->finalize();
}

TEST_F(timing2, value_to_endpoint_timing)
{
    SetupTest<helics::CombinationFederate>("test_2", 2);
    auto vFed1 = GetFederateAs<helics::CombinationFederate>(0);
    auto vFed2 = GetFederateAs<helics::CombinationFederate>(1);
    /** establish dependencies between the federates*/
    auto& pub1 = vFed1->registerGlobalPublication<double>("pub1");

    auto& ept2 = vFed2->registerEndpoint("ept1");

    ept2.subscribe("pub1");

    vFed1->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed2->requestTimeAsync(3.0);
    pub1.publish(3.7);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    auto grantedTime = vFed1->requestTime(2.0);
    EXPECT_EQ(grantedTime, 2.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    auto tm2 = vFed2->requestTimeComplete();
    EXPECT_LT(tm2, 2.0);
    EXPECT_TRUE(ept2.hasMessage());
    vFed1->finalize();
    vFed2->finalize();
}

TEST_F(timing2, global_disconnect1)
{
    extraBrokerArgs = "--global_disconnect";

    SetupTest<helics::CombinationFederate>("test_2", 3);
    auto vFed1 = GetFederateAs<helics::CombinationFederate>(0);
    auto vFed2 = GetFederateAs<helics::CombinationFederate>(1);
    auto vFed3 = GetFederateAs<helics::CombinationFederate>(2);
    /** no connections between federates*/

    vFed1->enterExecutingModeAsync();
    vFed3->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed3->enterExecutingModeComplete();
    auto retTime = vFed2->requestTime(3.0);
    EXPECT_EQ(retTime, 3.0);
    retTime = vFed3->requestTime(34.67);
    EXPECT_EQ(retTime, 34.67);

    vFed1->finalizeAsync();
    vFed2->finalizeAsync();

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    retTime = vFed3->requestTime(216526.62);
    EXPECT_EQ(retTime, 216526.62);
    vFed3->finalize();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    if (!vFed1->isAsyncOperationCompleted()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    if (!vFed2->isAsyncOperationCompleted()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    vFed1->finalizeComplete();
    vFed2->finalizeComplete();
}

TEST_F(timing2, global_disconnect_with_connections)
{
    extraBrokerArgs = "--global_disconnect";

    SetupTest<helics::CombinationFederate>("test_2", 3);
    auto vFed1 = GetFederateAs<helics::CombinationFederate>(0);
    auto vFed2 = GetFederateAs<helics::CombinationFederate>(1);
    auto vFed3 = GetFederateAs<helics::CombinationFederate>(2);

    vFed1->registerGlobalPublication<double>("pub1");
    vFed1->registerSubscription("pub2");
    vFed1->registerSubscription("pub3");

    vFed2->registerGlobalPublication<double>("pub2");
    vFed2->registerSubscription("pub1");
    vFed2->registerSubscription("pub3");

    vFed3->registerGlobalPublication<double>("pub3");
    vFed3->registerSubscription("pub1");
    vFed3->registerSubscription("pub2");

    /** no connections between federates*/

    vFed1->enterExecutingModeAsync();
    vFed3->enterExecutingModeAsync();
    vFed2->enterExecutingMode();
    vFed1->enterExecutingModeComplete();
    vFed3->enterExecutingModeComplete();
    vFed2->requestTimeAsync(3.0);
    vFed1->requestTimeAsync(3.0);

    auto retTime = vFed3->requestTime(2.5);
    EXPECT_EQ(retTime, 2.5);
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    retTime = vFed3->requestTime(3.0);
    EXPECT_EQ(retTime, 3.0);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    if (!vFed1->isAsyncOperationCompleted()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    if (!vFed2->isAsyncOperationCompleted()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());

    vFed1->finalizeAsync();
    vFed2->finalizeAsync();

    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(vFed1->isAsyncOperationCompleted());
    EXPECT_FALSE(vFed2->isAsyncOperationCompleted());
    retTime = vFed3->requestTime(216526.62);
    EXPECT_EQ(retTime, 216526.62);
    vFed3->finalize();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    if (!vFed1->isAsyncOperationCompleted()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(vFed1->isAsyncOperationCompleted());
    if (!vFed2->isAsyncOperationCompleted()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    EXPECT_TRUE(vFed2->isAsyncOperationCompleted());
    vFed1->finalizeComplete();
    vFed2->finalizeComplete();
}

enum class ReceiverLayout : std::uint8_t { ONE_CORE, OWN_CORES, OWN_SUBBROKERS };

// A sender and a monitor on the root broker and two receivers behind one subbroker. The sender
// steps 1, 4, 7, ... and at each step sends every receiver a message for the next time and then one
// for now. The receivers ask for a time past the last message, so each message must interrupt them
// at its own time, and they send each one on to the monitor, which steps through every time.
static void subbrokerMessageTiming(const std::string& tag, ReceiverLayout layout)
{
    constexpr int rounds{40};
    auto broker = helics::BrokerFactory::create(helics::CoreType::TEST, "-f 4 --name=" + tag);
    std::vector<std::shared_ptr<helics::Broker>> subbrokers;
    auto addSubbroker = [&subbrokers, &tag](const std::string& receiver,
                                            const std::string& parent) {
        const auto name = tag + "_sub_" + receiver;
        subbrokers.push_back(
            helics::BrokerFactory::create(helics::CoreType::TEST,
                                          "--name=" + name + " --broker=" + parent));
        return name;
    };
    const auto subbroker = addSubbroker("all", tag);
    std::vector<std::unique_ptr<helics::MessageFederate>> feds;
    auto addFederate =
        [&feds, &tag](const std::string& name, const std::string& core, const std::string& parent) {
            helics::FederateInfo fedInfo(helics::CoreType::TEST);
            fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
            fedInfo.coreName = tag + "_" + core;
            fedInfo.coreInitString = "--broker=" + parent;
            feds.push_back(std::make_unique<helics::MessageFederate>(name, fedInfo));
        };
    addFederate("sender", "sender", tag);
    addFederate("monitor", "monitor", tag);
    for (const std::string rec : {"rec1", "rec2"}) {
        addFederate(rec,
                    (layout == ReceiverLayout::ONE_CORE) ? "rec" : rec,
                    (layout == ReceiverLayout::OWN_SUBBROKERS) ? addSubbroker(rec, subbroker) :
                                                                 subbroker);
    }
    // register at the same moment, the subbrokers must link up in any order
    std::vector<std::future<void>> runs;
    runs.reserve(feds.size());
    for (auto& fed : feds) {
        runs.push_back(std::async(std::launch::async, [&fed]() {
            fed->registerEndpoint("ept");
            fed->enterExecutingMode();
        }));
    }
    for (auto& run : runs) {
        run.get();
    }
    runs.clear();

    const helics::Time last{(3.0 * rounds) + 5.0};
    runs.push_back(std::async(std::launch::async, [&sender = *feds[0]]() {
        // the receivers are waiting by then and must not be granted before the sender moves
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        auto& ept = sender.getEndpoint("ept");
        for (int round = 0; round < rounds; ++round) {
            const helics::Time step{1.0 + (3.0 * round)};
            EXPECT_EQ(sender.requestTime(step), step);
            for (const auto* dest : {"rec1/ept", "rec2/ept"}) {
                ept.sendToAt("next", dest, step + 1.0);
                ept.sendTo("now", dest);
            }
        }
        sender.finalize();
    }));
    runs.push_back(std::async(std::launch::async, [&monitor = *feds[1], last]() {
        int received{0};
        while (monitor.getCurrentTime() < last) {
            const auto previous = monitor.getCurrentTime();
            monitor.requestTime(previous + 1.0);
            while (monitor.hasMessage()) {
                EXPECT_GE(monitor.getMessage()->time, previous) << "monitor granted too early";
                ++received;
            }
        }
        EXPECT_EQ(received, 4 * rounds);
        monitor.finalize();
    }));
    for (auto* rec : {feds[2].get(), feds[3].get()}) {
        runs.push_back(std::async(std::launch::async, [rec, last]() {
            int received{0};
            while (rec->requestTime(last) < last) {
                while (rec->hasMessage()) {
                    EXPECT_EQ(rec->getMessage()->time, rec->getCurrentTime()) << rec->getName();
                    rec->getEndpoint("ept").sendTo("on", "monitor/ept");
                    ++received;
                }
            }
            EXPECT_EQ(received, 2 * rounds) << rec->getName();
            rec->finalize();
        }));
    }
    // release the federates with an error if they stop getting time grants
    if (runs.front().wait_for(std::chrono::seconds(10)) != std::future_status::ready) {
        ADD_FAILURE() << "no time grant, sender at " << feds[0]->getCurrentTime();
        feds[0]->getCorePointer()->globalError(feds[0]->getID(), -1, "no time grant");
    }
    for (auto& run : runs) {
        EXPECT_NO_THROW(run.get());
    }
    broker->waitForDisconnect(std::chrono::milliseconds(500));
}

TEST(subbroker_timing, messages_to_shared_core)
{
    subbrokerMessageTiming("subbroker_shared", ReceiverLayout::ONE_CORE);
}

TEST(subbroker_timing, messages_to_separate_cores)
{
    subbrokerMessageTiming("subbroker_separate", ReceiverLayout::OWN_CORES);
}

TEST(subbroker_timing, messages_to_separate_subbrokers)
{
    subbrokerMessageTiming("subbroker_levels", ReceiverLayout::OWN_SUBBROKERS);
}

// A targeted endpoint does not depend on every other endpoint, so its federate is not in the time
// chain of its subbroker, and the root broker must not wait for a subbroker with nothing in it.
TEST(subbroker_timing, targeted_endpoint)
{
    auto broker =
        helics::BrokerFactory::create(helics::CoreType::TEST, "-f 3 --name=subbroker_targeted");
    auto subbroker =
        helics::BrokerFactory::create(helics::CoreType::TEST,
                                      "--name=subbroker_targeted_sub --broker=subbroker_targeted");
    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=subbroker_targeted";
    fedInfo.coreName = "subbroker_targeted_core0";
    helics::MessageFederate sender("sender", fedInfo);
    sender.registerEndpoint("ept");
    auto& src = sender.registerTargetedEndpoint("src");
    fedInfo.coreName = "subbroker_targeted_core1";
    helics::MessageFederate other("other", fedInfo);
    other.registerEndpoint("ept");
    fedInfo.coreInitString = "--broker=subbroker_targeted_sub";
    fedInfo.coreName = "subbroker_targeted_core2";
    helics::MessageFederate rec("rec", fedInfo);
    rec.registerTargetedEndpoint("ept").addSourceTarget("sender/src");

    sender.enterExecutingModeAsync();
    other.enterExecutingModeAsync();
    rec.enterExecutingModeAsync();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!sender.isAsyncOperationCompleted() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    // release the federates with an error if they do not enter executing mode
    if (!sender.isAsyncOperationCompleted()) {
        sender.getCorePointer()->globalError(sender.getID(), -1, "no grant for executing mode");
    }
    ASSERT_NO_THROW(sender.enterExecutingModeComplete());
    other.enterExecutingModeComplete();
    rec.enterExecutingModeComplete();

    rec.requestTimeAsync(4.0);
    other.requestTimeAsync(4.0);
    EXPECT_EQ(sender.requestTime(1.0), 1.0);
    src.send("message");
    sender.requestTimeAsync(4.0);
    EXPECT_EQ(rec.requestTimeComplete(), 1.0);
    EXPECT_TRUE(rec.hasMessage());
    EXPECT_EQ(rec.requestTime(4.0), 4.0);
    EXPECT_EQ(other.requestTimeComplete(), 4.0);
    EXPECT_EQ(sender.requestTimeComplete(), 4.0);

    sender.finalize();
    other.finalize();
    rec.finalize();
    subbroker->waitForDisconnect(std::chrono::milliseconds(500));
    broker->waitForDisconnect(std::chrono::milliseconds(500));
}
