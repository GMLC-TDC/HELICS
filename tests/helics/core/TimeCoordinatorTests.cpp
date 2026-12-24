/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/
#include "helics/core/ActionMessage.hpp"
#include "helics/core/TimeCoordinator.hpp"
#include "helics/core/flagOperations.hpp"
#include "helics/helics_enums.h"

#include "gtest/gtest.h"
#include <vector>

using namespace helics;

static constexpr GlobalFederateId fed2(2);
static constexpr GlobalFederateId fed3(3);
TEST(timeCoord_tests, dependency_tests)
{
    TimeCoordinator ftc;
    ftc.addDependency(fed2);
    ftc.addDependency(fed3);

    auto deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);
    // test repeated inputs are dealt with correctly
    ftc.addDependency(fed3);
    deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);

    ftc.removeDependency(fed2);
    deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);
    // remove same one
    ftc.removeDependency(fed2);
    deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);
}

TEST(timeCoord_tests, dependency_test_message)
{
    TimeCoordinator ftc;
    ActionMessage addDep(CMD_ADD_DEPENDENCY);
    addDep.source_id = fed2;

    ftc.processDependencyUpdateMessage(addDep);
    addDep.source_id = fed3;
    ftc.processDependencyUpdateMessage(addDep);
    auto deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);
    // test redundancy checking
    ftc.processDependencyUpdateMessage(addDep);
    deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);

    ActionMessage remDep(CMD_REMOVE_DEPENDENCY);
    remDep.source_id = fed2;
    ftc.processDependencyUpdateMessage(remDep);
    deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);

    // remove unrecognized one
    remDep.source_id = GlobalFederateId(10);
    ftc.processDependencyUpdateMessage(remDep);
    deps = ftc.getDependencies();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);
}

TEST(timeCoord_tests, dependent_tests)
{
    TimeCoordinator ftc;
    ftc.addDependent(fed2);
    ftc.addDependent(fed3);
    auto deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);
    // test repeated inputs are dealt with correctly
    ftc.addDependent(fed3);
    // deps is a reference so it should change automatically
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);

    ftc.removeDependent(fed2);
    deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);
    // remove same one
    ftc.removeDependent(fed2);
    deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);
}

TEST(timeCoord_tests, dependent_test_message)
{
    TimeCoordinator ftc;

    ActionMessage addDep(CMD_ADD_DEPENDENT);
    addDep.source_id = fed2;

    ftc.processDependencyUpdateMessage(addDep);
    addDep.source_id = fed3;
    ftc.processDependencyUpdateMessage(addDep);
    auto deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);
    // test redundancy checking
    ftc.processDependencyUpdateMessage(addDep);
    deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);

    ActionMessage remDep(CMD_REMOVE_DEPENDENT);
    remDep.source_id = fed2;
    ftc.processDependencyUpdateMessage(remDep);
    deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);

    // remove unrecognized one
    remDep.source_id = GlobalFederateId(10);
    ftc.processDependencyUpdateMessage(remDep);
    deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 1U);
    EXPECT_TRUE(deps[0] == fed3);
}

TEST(timeCoord_tests, max_time_request_after_peer_grant)
{
    constexpr GlobalFederateId source(1);
    std::vector<ActionMessage> requests;
    TimeCoordinator coordinator([&requests](const ActionMessage& message) {
        if (message.action() == CMD_TIME_REQUEST) {
            requests.push_back(message);
        }
    });
    coordinator.setSourceId(source);
    coordinator.setProperty(HELICS_PROPERTY_TIME_PERIOD, Time{60});
    coordinator.setProperty(HELICS_PROPERTY_TIME_OUTPUT_DELAY, Time{5});
    coordinator.addDependency(fed2);
    coordinator.addDependent(fed2);
    coordinator.addDependent(fed3);

    coordinator.enteringExecMode(IterationRequest::NO_ITERATIONS);
    coordinator.processTimeMessage(ActionMessage(CMD_EXEC_REQUEST, fed2, source));
    ASSERT_EQ(coordinator.checkExecEntry(), MessageProcessingResult::NEXT_STEP);
    coordinator.processTimeMessage(ActionMessage(CMD_EXEC_GRANT, fed2, source));

    coordinator.timeRequest(60, IterationRequest::NO_ITERATIONS, Time::maxVal(), Time::maxVal());
    ActionMessage peerGrant(CMD_TIME_GRANT, fed2, source);
    peerGrant.actionTime = 60;
    coordinator.processTimeMessage(peerGrant);
    ASSERT_EQ(coordinator.checkTimeGrant(), MessageProcessingResult::NEXT_STEP);
    ASSERT_EQ(coordinator.getGrantedTime(), Time{60});

    requests.clear();
    // The peer still advertises 60. The pending value can be granted at 120, so both
    // recipients should see 125 as the earliest time this federate can produce output.
    coordinator.timeRequest(Time::maxVal(), IterationRequest::NO_ITERATIONS, 120, Time::maxVal());
    ASSERT_EQ(requests.size(), 2U);
    EXPECT_NE(requests[0].dest_id, requests[1].dest_id);
    for (const auto& request : requests) {
        EXPECT_EQ(request.actionTime, Time{125});
        EXPECT_EQ(request.Te, Time{125});
        EXPECT_EQ(request.Tdemin, Time{125});
    }

    ActionMessage peerRequest(CMD_TIME_REQUEST, fed2, source);
    peerRequest.actionTime = 180;
    peerRequest.Te = 180;
    peerRequest.Tdemin = 180;
    coordinator.processTimeMessage(peerRequest);
    EXPECT_EQ(coordinator.checkTimeGrant(), MessageProcessingResult::NEXT_STEP);
    EXPECT_EQ(coordinator.getGrantedTime(), Time{120});
}

static void checkAdvertisesChangedSelfBound(bool waitForCurrentTime)
{
    constexpr GlobalFederateId source(131073);
    constexpr GlobalFederateId broker(1);
    std::vector<ActionMessage> requests;
    TimeCoordinator coordinator([&requests](const ActionMessage& message) {
        if (message.action() == CMD_TIME_REQUEST) {
            requests.push_back(message);
        }
    });
    coordinator.setSourceId(source);
    coordinator.setProperty(HELICS_PROPERTY_TIME_DELTA, Time{1});
    coordinator.addDependency(broker);
    coordinator.addDependent(broker);
    coordinator.setAsParent(broker);
    coordinator.setVersion(broker, TimeCoordinator::TIME_COORDINATOR_VERSION);
    coordinator.addDependency(source);
    coordinator.addDependent(source);

    coordinator.enteringExecMode(IterationRequest::NO_ITERATIONS);
    coordinator.processTimeMessage(ActionMessage(CMD_EXEC_REQUEST, broker, source));
    ASSERT_EQ(coordinator.checkExecEntry(), MessageProcessingResult::NEXT_STEP);
    coordinator.setOptionFlag(HELICS_FLAG_WAIT_FOR_CURRENT_TIME_UPDATE, waitForCurrentTime);

    ActionMessage previousGrant(CMD_FORCE_TIME_GRANT);
    previousGrant.actionTime = 1;
    coordinator.processTimeMessage(previousGrant);
    previousGrant.setAction(CMD_TIME_GRANT);
    previousGrant.dest_id = source;
    previousGrant.source_id = broker;
    coordinator.processTimeMessage(previousGrant);
    previousGrant.source_id = source;
    coordinator.processTimeMessage(previousGrant);
    ASSERT_EQ(coordinator.getGrantedTime(), Time{1});

    coordinator.timeRequest(7, IterationRequest::NO_ITERATIONS, Time::maxVal(), Time::maxVal());
    ASSERT_EQ(requests.size(), 2U);
    const auto brokerRequest = requests.front();
    const auto selfRequest = requests.back();
    ASSERT_EQ(brokerRequest.dest_id, broker);
    ASSERT_EQ(brokerRequest.Tdemin, Time{2});
    ASSERT_EQ(selfRequest.dest_id, source);
    ASSERT_EQ(selfRequest.Tdemin, Time{7});

    // Deliver the broker's last update before the request sent back to this federate.
    ActionMessage brokerUpdate(CMD_TIME_REQUEST, broker, source);
    brokerUpdate.actionTime = 2;
    brokerUpdate.Te = 3;
    brokerUpdate.Tdemin = 2;
    brokerUpdate.counter = 10;
    brokerUpdate.setExtraDestData(brokerRequest.counter);
    coordinator.processTimeMessage(brokerUpdate);
    EXPECT_EQ(coordinator.checkTimeGrant(broker), MessageProcessingResult::CONTINUE_PROCESSING);

    requests.clear();
    coordinator.processTimeMessage(selfRequest);
    EXPECT_EQ(coordinator.checkTimeGrant(source), MessageProcessingResult::CONTINUE_PROCESSING);
    ASSERT_EQ(requests.size(), 2U);
    EXPECT_EQ(requests.front().dest_id, broker);
    EXPECT_EQ(requests.front().Tdemin, Time{7});
    EXPECT_EQ(requests.front().getExtraDestData(), brokerUpdate.counter);
    EXPECT_EQ(coordinator.getGrantedTime(), Time{1});

    const auto refreshedSelfRequest = requests.back();
    requests.clear();
    coordinator.processTimeMessage(refreshedSelfRequest);
    EXPECT_EQ(coordinator.checkTimeGrant(source), MessageProcessingResult::CONTINUE_PROCESSING);
    EXPECT_TRUE(requests.empty());
}

TEST(timeCoord_tests, advertises_changed_self_bound)
{
    checkAdvertisesChangedSelfBound(false);
}

TEST(timeCoord_tests, wait_for_current_time_advertises_changed_self_bound)
{
    checkAdvertisesChangedSelfBound(true);
}

// Two federates iterate at the same time and the other one is granted first. Its grant tells if it
// had seen the current request. If it had, its next request can depend on this grant.
static MessageProcessingResult iterationAfterPeerGrant(std::int32_t seenCounter)
{
    constexpr GlobalFederateId source(131072);
    constexpr GlobalFederateId peer(131073);
    constexpr GlobalFederateId broker(1);
    TimeCoordinator coordinator([](const ActionMessage&) {});
    coordinator.setSourceId(source);
    coordinator.setProperty(HELICS_PROPERTY_TIME_DELTA, Time{1});
    for (const auto& fed : {broker, peer}) {
        coordinator.addDependency(fed);
        coordinator.addDependent(fed);
    }
    coordinator.enteringExecMode(IterationRequest::NO_ITERATIONS);
    for (const auto& fed : {broker, peer}) {
        coordinator.processTimeMessage(ActionMessage(CMD_EXEC_REQUEST, fed, source));
    }
    EXPECT_EQ(coordinator.checkExecEntry(), MessageProcessingResult::NEXT_STEP);
    for (const auto& fed : {broker, peer}) {
        coordinator.processTimeMessage(ActionMessage(CMD_EXEC_GRANT, fed, source));
    }

    // the counter of this first request is 1
    coordinator.timeRequest(1, IterationRequest::ITERATE_IF_NEEDED, Time::maxVal(), Time::maxVal());
    coordinator.updateValueTime(timeZero, true);

    ActionMessage request(CMD_TIME_REQUEST, peer, source);
    setIterationFlags(request, IterationRequest::ITERATE_IF_NEEDED);
    request.actionTime = timeZero;
    request.Te = timeZero;
    request.Tdemin = timeZero;
    coordinator.processTimeMessage(request);
    EXPECT_EQ(coordinator.checkTimeGrant(peer), MessageProcessingResult::CONTINUE_PROCESSING);

    ActionMessage grant(CMD_TIME_GRANT, peer, source);
    grant.actionTime = timeZero;
    setActionFlag(grant, iteration_requested_flag);
    grant.setExtraDestData(seenCounter);
    coordinator.processTimeMessage(grant);
    EXPECT_EQ(coordinator.checkTimeGrant(peer), MessageProcessingResult::CONTINUE_PROCESSING);

    request.source_id = broker;
    coordinator.processTimeMessage(request);
    return coordinator.checkTimeGrant(broker);
}

TEST(timeCoord_tests, iteration_after_peer_grant)
{
    EXPECT_EQ(iterationAfterPeerGrant(1), MessageProcessingResult::ITERATING);
    EXPECT_EQ(iterationAfterPeerGrant(0), MessageProcessingResult::CONTINUE_PROCESSING);
}

class TimeCoordinatorTester1: public ::testing::Test, helics::TimeCoordinator {
  public:
    void setup1()
    {
        info.timeDelta = 1.0;
        info.wait_for_current_time_updates = true;
        executionMode = true;
        time_granted = timeZero;
        ActionMessage addDep(CMD_ADD_DEPENDENT);
        addDep.source_id = fed2;

        processDependencyUpdateMessage(addDep);
    }

    helics::TimeCoordinator* getCoordinator()
    {
        return static_cast<helics::TimeCoordinator*>(this);
    }
};

TEST_F(TimeCoordinatorTester1, wait_for_current_time)
{
    setup1();
}
