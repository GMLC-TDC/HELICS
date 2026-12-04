/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include <chrono>
#include <complex>
#include <future>
#include <gtest/gtest.h>
#include <string>
#include <thread>
/** these test cases test out the value converters
 */
#include "ctestFixtures.hpp"

struct timing_tests: public FederateTestFixture, public ::testing::Test {};

namespace {
struct TimedPublisherResult {
    HelicsTime finalTime{HELICS_TIME_ZERO};
    int iterations{0};
    int errorCode{HELICS_OK};
    std::string errorMessage;
};

TimedPublisherResult runTimedPublisher(HelicsFederate fed,
                                       HelicsPublication pub,
                                       HelicsTime step,
                                       double value,
                                       HelicsTime stopTime)
{
    TimedPublisherResult result;
    HelicsError localErr = helicsErrorInitialize();

    auto recordError = [&]() {
        result.errorCode = localErr.error_code;
        result.errorMessage = (localErr.message != nullptr) ? localErr.message : "";
    };

    helicsFederateEnterExecutingMode(fed, &localErr);
    if (localErr.error_code != HELICS_OK) {
        recordError();
        return result;
    }

    while (result.finalTime < stopTime) {
        helicsPublicationPublishDouble(pub, value, &localErr);
        if (localErr.error_code != HELICS_OK) {
            recordError();
            return result;
        }

        result.finalTime = helicsFederateRequestTime(fed, result.finalTime + step, &localErr);
        if (localErr.error_code != HELICS_OK) {
            recordError();
            return result;
        }
        ++result.iterations;
    }

    helicsFederateRequestTime(fed, HELICS_TIME_MAXTIME, &localErr);
    if (localErr.error_code != HELICS_OK) {
        recordError();
        return result;
    }

    helicsFederateFinalize(fed, &localErr);
    if (localErr.error_code != HELICS_OK) {
        recordError();
    }

    return result;
}
}  // namespace

/** just a check that in the simple case we do actually get the time back we requested*/
TEST_F(timing_tests, simple_timing_test)
{
    SetupTest(helicsCreateValueFederate, "test", 2);
    auto vFed1 = GetFederateAt(0);
    auto vFed2 = GetFederateAt(1);

    CE(helicsFederateSetTimeProperty(vFed1, HELICS_PROPERTY_TIME_PERIOD, 0.5, &err));
    CE(helicsFederateSetTimeProperty(vFed2, HELICS_PROPERTY_TIME_PERIOD, 0.5, &err));

    CE(helicsFederateSetFlagOption(
        vFed1, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));
    CE(helicsFederateSetFlagOption(
        vFed2, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));

    auto pub = helicsFederateRegisterGlobalTypePublication(vFed1, "pub1", "double", "", &err);
    CE(helicsFederateRegisterSubscription(vFed2, "pub1", "", &err));
    CE(helicsFederateEnterExecutingModeAsync(vFed1, &err));
    CE(helicsFederateEnterExecutingMode(vFed2, &err));
    CE(helicsFederateEnterExecutingModeComplete(vFed1, &err));
    CE(helicsPublicationPublishDouble(pub, 0.27, &err));
    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed1, 2.0, &err));
    EXPECT_EQ(gtime, 2.0);

    CE(gtime = helicsFederateRequestTime(vFed2, 2.0, &err));
    EXPECT_EQ(gtime, 0.5);

    CE(gtime = helicsFederateRequestTime(vFed2, 2.0, &err));
    EXPECT_EQ(gtime, 2.0);

    CE(helicsFederateFinalize(vFed1, &err));
    CE(helicsFederateFinalize(vFed2, &err));
}

TEST_F(timing_tests, simple_timing_test2)
{
    SetupTest(helicsCreateValueFederate, "test", 2);
    auto vFed1 = GetFederateAt(0);
    auto vFed2 = GetFederateAt(1);

    CE(helicsFederateSetFlagOption(
        vFed1, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));
    CE(helicsFederateSetFlagOption(
        vFed2, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));

    CE(helicsFederateSetTimeProperty(vFed1, HELICS_PROPERTY_TIME_PERIOD, 0.5, &err));
    CE(helicsFederateSetTimeProperty(vFed2, HELICS_PROPERTY_TIME_PERIOD, 0.5, &err));

    auto pub = helicsFederateRegisterGlobalPublication(
        vFed1, "pub1", HELICS_DATA_TYPE_DOUBLE, "", nullptr);
    helicsFederateRegisterSubscription(vFed2, "pub1", "", nullptr);

    CE(helicsFederateEnterExecutingModeAsync(vFed1, &err));
    CE(helicsFederateEnterExecutingMode(vFed2, &err));
    CE(helicsFederateEnterExecutingModeComplete(vFed1, &err));

    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed1, 0.32, &err));

    // check that the request is only granted at the appropriate period
    EXPECT_EQ(gtime, 0.5);
    CE(helicsPublicationPublishDouble(pub, 0.27, &err));
    CE(gtime = helicsFederateRequestTime(vFed1, 1.85, &err));
    EXPECT_EQ(gtime, 2.0);
    CE(gtime = helicsFederateRequestTime(vFed2, 1.79, &err));
    EXPECT_EQ(gtime, 0.5);  // the result should show up at the next available time point
    CE(gtime = helicsFederateRequestTime(vFed2, 2.0, &err));
    EXPECT_EQ(gtime, 2.0);
    CE(helicsFederateFinalize(vFed1, &err));
    // just test the next step function with no others
    CE(gtime = helicsFederateRequestNextStep(vFed2, &err));
    EXPECT_EQ(gtime, 2.5);

    CE(helicsFederateFinalize(vFed2, &err));
}

TEST_F(timing_tests, simple_timing_test_message)
{
    SetupTest(helicsCreateMessageFederate, "test", 2);
    auto vFed1 = GetFederateAt(0);
    auto vFed2 = GetFederateAt(1);

    CE(helicsFederateSetTimeProperty(vFed1, HELICS_PROPERTY_TIME_PERIOD, 0.6, &err));
    CE(helicsFederateSetTimeProperty(vFed2, HELICS_PROPERTY_TIME_PERIOD, 0.45, &err));

    CE(helicsFederateSetFlagOption(
        vFed1, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));
    CE(helicsFederateSetFlagOption(
        vFed2, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));

    auto ept1 = helicsFederateRegisterGlobalEndpoint(vFed1, "e1", "", &err);
    helicsFederateRegisterGlobalEndpoint(vFed2, "e2", "", &err);
    ASSERT_EQ(err.error_code, 0);
    CE(helicsFederateEnterExecutingModeAsync(vFed1, &err));
    CE(helicsFederateEnterExecutingMode(vFed2, &err));
    CE(helicsFederateEnterExecutingModeComplete(vFed1, &err));
    CE(helicsFederateRequestTimeAsync(vFed2, 3.5, &err));

    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed1, 0.32, &err));

    // check that the request is only granted at the appropriate period
    EXPECT_NEAR(gtime, 0.6, 0.000000001);
    CE(helicsEndpointSendBytesTo(ept1, "test1", 5, "e2", &err));

    CE(helicsFederateRequestTimeAsync(vFed1, 1.85, &err));

    CE(gtime = helicsFederateRequestTimeComplete(vFed2, &err));

    EXPECT_EQ(gtime, 0.9);  // the message should show up at the next available time point
    CE(helicsFederateRequestTimeAsync(vFed2, 2.0, &err));
    CE(gtime = helicsFederateRequestTimeComplete(vFed2, &err));
    EXPECT_EQ(gtime, 2.25);  // the message should show up at the next available time point
    CE(helicsFederateRequestTimeAsync(vFed2, 3.0, &err));
    CE(gtime = helicsFederateRequestTimeComplete(vFed1, &err));
    EXPECT_EQ(gtime, 2.4);
    CE(helicsFederateFinalize(vFed1, &err));
    CE(helicsFederateFinalize(vFed2, &err));
}

TEST_F(timing_tests, timing_with_input_delay)
{
    SetupTest(helicsCreateMessageFederate, "test", 2);
    auto vFed1 = GetFederateAt(0);
    auto vFed2 = GetFederateAt(1);

    CE(helicsFederateSetTimeProperty(vFed1, HELICS_PROPERTY_TIME_PERIOD, 0.1, &err));
    CE(helicsFederateSetTimeProperty(vFed2, HELICS_PROPERTY_TIME_PERIOD, 0.1, &err));

    CE(helicsFederateSetTimeProperty(vFed2, HELICS_PROPERTY_TIME_INPUT_DELAY, 0.1, &err));

    CE(helicsFederateSetFlagOption(
        vFed1, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));
    CE(helicsFederateSetFlagOption(
        vFed2, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));

    auto ept1 = helicsFederateRegisterGlobalEndpoint(vFed1, "e1", "", nullptr);
    helicsFederateRegisterGlobalEndpoint(vFed2, "e2", "", nullptr);

    CE(helicsFederateEnterExecutingModeAsync(vFed1, &err));
    CE(helicsFederateEnterExecutingMode(vFed2, &err));
    CE(helicsFederateEnterExecutingModeComplete(vFed1, &err));
    CE(helicsFederateRequestTimeAsync(vFed2, 2.0, &err));
    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed1, 1.0, &err));
    // check that the request is only granted at the appropriate period
    EXPECT_EQ(gtime, 1.0);
    CE(helicsEndpointSendBytesTo(ept1, "test1", 5, "e2", &err));
    CE(helicsFederateRequestTimeAsync(vFed1, 1.9, &err));
    CE(gtime = helicsFederateRequestTimeComplete(vFed2, &err));
    EXPECT_DOUBLE_EQ(gtime,
                     1.1);  // the message should show up at the next available time point after the
                            // impact window
    CE(helicsFederateRequestTimeAsync(vFed2, 2.0, &err));
    CE(gtime = helicsFederateRequestTimeComplete(vFed1, &err));
    EXPECT_DOUBLE_EQ(gtime, 1.9);

    CE(auto tres = helicsFederateGetTimeProperty(vFed1, HELICS_PROPERTY_TIME_PERIOD, &err));
    EXPECT_DOUBLE_EQ(tres, 0.1);

    CE(gtime = helicsFederateRequestTimeComplete(vFed2, &err));
    EXPECT_DOUBLE_EQ(gtime, 2.0);
    CE(helicsFederateFinalize(vFed1, &err));
    CE(helicsFederateFinalize(vFed2, &err));
}

TEST_F(timing_tests, timing_with_minDelta_change)
{
    SetupTest(helicsCreateValueFederate, "test", 1, 1.0);
    auto vFed = GetFederateAt(0);

    CE(helicsFederateEnterExecutingMode(vFed, &err));

    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed, 1.0, &err));
    // check that the request is only granted at the appropriate period

    EXPECT_EQ(gtime, 1.0);

    // purposely requesting 1.0 to test min delta
    CE(gtime = helicsFederateRequestTime(vFed, 1.0, &err));
    EXPECT_EQ(gtime, 2.0);

    CE(helicsFederateSetTimeProperty(vFed, HELICS_PROPERTY_TIME_DELTA, 0.1, &err));
    CE(gtime = helicsFederateRequestTime(vFed, gtime, &err));
    EXPECT_EQ(gtime, 2.1);
    CE(helicsFederateFinalize(vFed, &err));
}

TEST_F(timing_tests, timing_with_period_change)
{
    SetupTest(helicsCreateValueFederate, "test", 1);
    auto vFed = GetFederateAt(0);

    CE(helicsFederateSetFlagOption(
        vFed, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, HELICS_TRUE, &err));
    CE(helicsFederateSetTimeProperty(vFed, HELICS_PROPERTY_TIME_PERIOD, 1.0, &err));
    CE(helicsFederateEnterExecutingMode(vFed, &err));

    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed, 1.0, &err));
    // check that the request is only granted at the appropriate period

    EXPECT_EQ(gtime, 1.0);
    CE(auto val =
           helicsFederateGetFlagOption(vFed, HELICS_FLAG_IGNORE_TIME_MISMATCH_WARNINGS, &err));

    EXPECT_EQ(val, HELICS_TRUE);

    // purposely requesting 1.0 to test min delta
    CE(gtime = helicsFederateRequestTime(vFed, 1.0, &err));
    EXPECT_EQ(gtime, 2.0);

    CE(helicsFederateSetTimeProperty(vFed, HELICS_PROPERTY_TIME_PERIOD, 0.1, &err));
    CE(gtime = helicsFederateRequestTime(vFed, gtime, &err));
    EXPECT_EQ(gtime, 2.1);
    CE(helicsFederateFinalize(vFed, &err));
}

TEST_F(timing_tests, max_time_consistency)
{
    SetupTest(helicsCreateValueFederate, "test", 1);
    auto vFed = GetFederateAt(0);
    CE(helicsFederateEnterExecutingMode(vFed, &err));
    HelicsTime gtime;
    CE(gtime = helicsFederateRequestTime(vFed, HELICS_TIME_MAXTIME, &err));
    EXPECT_DOUBLE_EQ(gtime, HELICS_TIME_MAXTIME);
    CE(helicsFederateFinalize(vFed, &err));
    CE(gtime = helicsFederateGetCurrentTime(vFed, &err));
    EXPECT_DOUBLE_EQ(gtime, HELICS_TIME_MAXTIME);
}

TEST_F(timing_tests, ordering)
{
    EXPECT_LT(HELICS_TIME_BIGTIME, HELICS_TIME_MAXTIME);
    EXPECT_GT(HELICS_TIME_BIGTIME, HELICS_TIME_TERMINATION);
    EXPECT_GT(HELICS_TIME_BIGTIME, 9000000000.0);
    EXPECT_GT(HELICS_TIME_TERMINATION, static_cast<double>(0xFFFFFFFFLL));
}

#ifdef HELICS_ENABLE_ZMQ_CORE
class issue2524_timing_tests: public timing_tests {
  protected:
    void setUpExchange(int federateCount)
    {
        SetupTest(helicsCreateCombinationFederate, "zmq_2", federateCount, 0.01, "issue2524_");
        sender = GetFederateAt(0);
        receiver = GetFederateAt(1);

        CE(publication = helicsFederateRegisterGlobalPublication(
               sender, "issue2524/value", HELICS_DATA_TYPE_DOUBLE, "", &err));
        CE(subscription =
               helicsFederateRegisterSubscription(receiver, "issue2524/value", "", &err));
        CE(source = helicsFederateRegisterGlobalEndpoint(sender, "issue2524/source", "", &err));
        CE(destination =
               helicsFederateRegisterGlobalEndpoint(receiver, "issue2524/destination", "", &err));
        CE(auto filter =
               helicsFederateRegisterFilter(sender, HELICS_FILTER_TYPE_DELAY, "delay", &err));
        CE(helicsFilterAddSourceTarget(filter, "issue2524/source", &err));
        CE(helicsFilterSet(filter, "delay", 2.0, &err));
    }

    void enterExecution()
    {
        for (auto fed : federates) {
            CE(helicsFederateEnterExecutingModeAsync(fed, &err));
        }
        for (auto fed : federates) {
            ASSERT_TRUE(waitForOperation(fed)) << helicsFederateGetName(fed);
            CE(helicsFederateEnterExecutingModeComplete(fed, &err));
        }
    }

    void publishAndSend(int time)
    {
        CE(helicsPublicationPublishDouble(publication, time, &err));
        const auto message = std::to_string(time);
        CE(helicsEndpointSendBytesToAt(source,
                                       message.data(),
                                       static_cast<int>(message.size()),
                                       "issue2524/destination",
                                       time,
                                       &err));
    }

    void expectDelayedMessage(int sendTime)
    {
        auto message = helicsEndpointGetMessage(destination);
        ASSERT_NE(message, nullptr);
        EXPECT_DOUBLE_EQ(helicsMessageGetTime(message), sendTime + 2.0);
        EXPECT_EQ(helicsMessageGetString(message), std::to_string(sendTime));
        helicsMessageFree(message);
        EXPECT_FALSE(helicsEndpointHasMessage(destination));
    }

    static bool waitForOperation(HelicsFederate fed,
                                 std::chrono::milliseconds timeout = std::chrono::seconds(5))
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        do {
            if (helicsFederateIsAsyncOperationCompleted(fed, nullptr) == HELICS_TRUE) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }

    void TearDown() override
    {
        if (HasFatalFailure() && !brokers.empty()) {
            // Release pending asynchronous operations before the fixture finalizes the federates.
            helicsBrokerDisconnect(brokers.front(), nullptr);
        }
    }

    HelicsFederate sender{};
    HelicsFederate receiver{};
    HelicsPublication publication{};
    HelicsInput subscription{};
    HelicsEndpoint source{};
    HelicsEndpoint destination{};
};

TEST_F(issue2524_timing_tests, delayed_value_and_message_exchange)
{
    setUpExchange(2);
    ASSERT_NO_FATAL_FAILURE(enterExecution());

    CE(helicsFederateRequestTimeAsync(receiver, 100.0, &err));
    CE(helicsFederateRequestTimeAsync(sender, 5.0, &err));
    for (int time = 5; time <= 9; ++time) {
        ASSERT_TRUE(waitForOperation(sender)) << "Sender stalled requesting time " << time;
        CE(auto senderGrant = helicsFederateRequestTimeComplete(sender, &err));
        ASSERT_DOUBLE_EQ(senderGrant, time);
        publishAndSend(time);
        if (time < 9) {
            CE(helicsFederateRequestTimeAsync(sender, time + 1.0, &err));
        } else {
            CE(helicsFederateFinalize(sender, &err));
        }

        ASSERT_TRUE(waitForOperation(receiver)) << "Receiver stalled waiting for value at " << time;
        CE(auto receiverGrant = helicsFederateRequestTimeComplete(receiver, &err));
        ASSERT_DOUBLE_EQ(receiverGrant, time);
        CE(auto value = helicsInputGetDouble(subscription, &err));
        EXPECT_DOUBLE_EQ(value, time);
        if (time >= 7) {
            expectDelayedMessage(time - 2);
        } else {
            EXPECT_FALSE(helicsEndpointHasMessage(destination));
        }
        CE(helicsFederateRequestTimeAsync(receiver, 100.0, &err));
    }

    for (int time = 10; time <= 11; ++time) {
        ASSERT_TRUE(waitForOperation(receiver))
            << "Receiver stalled waiting for message at " << time;
        CE(auto grant = helicsFederateRequestTimeComplete(receiver, &err));
        ASSERT_DOUBLE_EQ(grant, time);
        expectDelayedMessage(time - 2);
        CE(helicsFederateRequestTimeAsync(receiver, 100.0, &err));
    }

    ASSERT_TRUE(waitForOperation(receiver)) << "Receiver stalled requesting time 100";
    CE(auto finalGrant = helicsFederateRequestTimeComplete(receiver, &err));
    EXPECT_DOUBLE_EQ(finalGrant, 100.0);
    CE(helicsFederateFinalize(receiver, &err));
}

TEST_F(issue2524_timing_tests, delayed_exchange_respects_same_time_peer)
{
    setUpExchange(3);
    auto peer = GetFederateAt(2);
    // This untargeted endpoint constrains the receiver through the forwarding broker.
    CE(auto peerEndpoint =
           helicsFederateRegisterGlobalEndpoint(peer, "issue2524/peer_endpoint", "", &err));
    ASSERT_NO_FATAL_FAILURE(enterExecution());

    CE(helicsFederateRequestTimeAsync(receiver, 100.0, &err));
    CE(helicsFederateRequestTimeAsync(sender, 5.0, &err));
    CE(helicsFederateRequestTimeAsync(peer, 5.0, &err));
    ASSERT_TRUE(waitForOperation(sender));
    CE(auto senderGrant = helicsFederateRequestTimeComplete(sender, &err));
    ASSERT_DOUBLE_EQ(senderGrant, 5.0);
    ASSERT_TRUE(waitForOperation(peer));
    CE(auto peerGrant = helicsFederateRequestTimeComplete(peer, &err));
    ASSERT_DOUBLE_EQ(peerGrant, 5.0);

    publishAndSend(5);
    CE(helicsFederateRequestTimeAsync(sender, 6.0, &err));
    ASSERT_FALSE(waitForOperation(receiver, std::chrono::milliseconds(250)))
        << "Receiver advanced while the peer could still send a message at time 5";

    CE(helicsEndpointSendBytesToAt(peerEndpoint, "peer", 4, "issue2524/destination", 5.0, &err));
    CE(helicsFederateRequestTimeAsync(peer, 6.0, &err));
    ASSERT_TRUE(waitForOperation(receiver)) << "Receiver stalled after the peer released time 5";
    CE(auto receiverGrant = helicsFederateRequestTimeComplete(receiver, &err));
    ASSERT_DOUBLE_EQ(receiverGrant, 5.0);
    CE(auto senderValue = helicsInputGetDouble(subscription, &err));
    EXPECT_DOUBLE_EQ(senderValue, 5.0);
    auto peerMessage = helicsEndpointGetMessage(destination);
    ASSERT_NE(peerMessage, nullptr);
    EXPECT_DOUBLE_EQ(helicsMessageGetTime(peerMessage), 5.0);
    EXPECT_STREQ(helicsMessageGetString(peerMessage), "peer");
    helicsMessageFree(peerMessage);
    EXPECT_FALSE(helicsEndpointHasMessage(destination));

    CE(helicsFederateFinalize(receiver, &err));
    ASSERT_TRUE(waitForOperation(sender));
    CE(helicsFederateRequestTimeComplete(sender, &err));
    ASSERT_TRUE(waitForOperation(peer));
    CE(helicsFederateRequestTimeComplete(peer, &err));
    CE(helicsFederateFinalize(sender, &err));
    CE(helicsFederateFinalize(peer, &err));
}

TEST_F(timing_tests, global_time_publish_only_different_periods_issue2795_ci_skip)  // ci_skip
{
    constexpr HelicsTime stopTime = 365.0 * 24.0 * 60.0 * 60.0;
    constexpr HelicsTime shortStep = 900.0;
    constexpr HelicsTime longStep = 43200.0;
    constexpr int expectedShortIterations = static_cast<int>(stopTime / shortStep);
    constexpr int expectedLongIterations = static_cast<int>(stopTime / longStep);

    ctype = "zmq";
    auto broker = helicsCreateBroker("zmq",
                                     "issue2795_broker",
                                     "--federates=2 --globaltime --timeout=60s --loglevel=warning",
                                     &err);
    ASSERT_EQ(err.error_code, HELICS_OK) << err.message;
    ASSERT_EQ(helicsBrokerIsConnected(broker), HELICS_TRUE);
    brokers.push_back(broker);

    auto createFed = [&](const char* name, HelicsTime timeDelta) {
        auto fedInfo = helicsCreateFederateInfo();
        helicsFederateInfoSetCoreTypeFromString(fedInfo, "zmq", &err);
        EXPECT_EQ(err.error_code, HELICS_OK) << err.message;
        std::string initString{"--federates=1 --broker="};
        initString.append(helicsBrokerGetIdentifier(broker));
        initString.append(" --broker_address=");
        initString.append(helicsBrokerGetAddress(broker));
        initString.append(" --error_timeout=0");
        helicsFederateInfoSetCoreInitString(fedInfo, initString.c_str(), &err);
        EXPECT_EQ(err.error_code, HELICS_OK) << err.message;
        helicsFederateInfoSetTimeProperty(fedInfo, HELICS_PROPERTY_TIME_DELTA, timeDelta, &err);
        EXPECT_EQ(err.error_code, HELICS_OK) << err.message;

        auto fed = helicsCreateCombinationFederate(name, fedInfo, &err);
        EXPECT_EQ(err.error_code, HELICS_OK) << err.message;
        helicsFederateInfoFree(fedInfo);
        federates.push_back(fed);
        return fed;
    };

    auto fed900 = createFed("Federate_900s", shortStep);
    auto fed43200 = createFed("Federate_43200s", longStep);
    ASSERT_NE(fed900, nullptr);
    ASSERT_NE(fed43200, nullptr);

    auto pub900 = helicsFederateRegisterGlobalPublication(
        fed900, "static_value_900s", HELICS_DATA_TYPE_DOUBLE, "", &err);
    ASSERT_EQ(err.error_code, HELICS_OK) << err.message;
    auto pub43200 = helicsFederateRegisterGlobalPublication(
        fed43200, "static_value_43200s", HELICS_DATA_TYPE_DOUBLE, "", &err);
    ASSERT_EQ(err.error_code, HELICS_OK) << err.message;

    auto fed900Result = std::async(
        std::launch::async, runTimedPublisher, fed900, pub900, shortStep, 42.0, stopTime);
    auto fed43200Result = std::async(
        std::launch::async, runTimedPublisher, fed43200, pub43200, longStep, 99.0, stopTime);

    constexpr auto timeout = std::chrono::seconds(30);
    auto fed900Ready = fed900Result.wait_for(timeout) == std::future_status::ready;
    auto fed43200Ready = fed43200Result.wait_for(timeout) == std::future_status::ready;

    if (!fed900Ready || !fed43200Ready) {
        helicsBrokerDisconnect(broker, nullptr);
        fed900Ready = fed900Result.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
        fed43200Ready =
            fed43200Result.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
    }

    ASSERT_TRUE(fed900Ready);
    ASSERT_TRUE(fed43200Ready);

    const auto result900 = fed900Result.get();
    const auto result43200 = fed43200Result.get();

    EXPECT_EQ(result900.errorCode, HELICS_OK) << result900.errorMessage;
    EXPECT_EQ(result43200.errorCode, HELICS_OK) << result43200.errorMessage;
    EXPECT_EQ(result900.iterations, expectedShortIterations);
    EXPECT_EQ(result43200.iterations, expectedLongIterations);
    EXPECT_DOUBLE_EQ(result900.finalTime, stopTime);
    EXPECT_DOUBLE_EQ(result43200.finalTime, stopTime);
}
#endif
