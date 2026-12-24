/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/
#include "helics/core/ActionMessage.hpp"
#include "helics/core/ForwardingTimeCoordinator.hpp"

#include "gtest/gtest.h"

using namespace helics;

TEST(ftc_tests, dependency_tests)
{
    ForwardingTimeCoordinator ftc;
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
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

TEST(ftc_tests, dependency_test_message)
{
    ForwardingTimeCoordinator ftc;
    ActionMessage addDep(CMD_ADD_DEPENDENCY);
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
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

TEST(ftc_tests, dependent_tests)
{
    ForwardingTimeCoordinator ftc;
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
    ftc.addDependent(fed2);
    ftc.addDependent(fed3);
    auto deps = ftc.getDependents();
    EXPECT_EQ(deps.size(), 2U);
    EXPECT_TRUE(deps[0] == fed2);
    EXPECT_TRUE(deps[1] == fed3);
    // test repeated inputs are dealt with correctly
    ftc.addDependent(fed3);
    deps = ftc.getDependents();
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

TEST(ftc_tests, dependent_test_message)
{
    ForwardingTimeCoordinator ftc;
    ActionMessage addDep(CMD_ADD_DEPENDENT);
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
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

TEST(ftc_tests, execMode_entry)
{
    ForwardingTimeCoordinator ftc;
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
    ftc.addDependency(fed2);
    ftc.addDependency(fed3);
    ftc.enteringExecMode();
    // MessageProcessingResult
    auto ret = ftc.checkExecEntry();
    EXPECT_TRUE(ret == MessageProcessingResult::CONTINUE_PROCESSING);

    ActionMessage execReady(CMD_EXEC_REQUEST);
    execReady.source_id = fed2;
    auto result = ftc.processTimeMessage(execReady);
    EXPECT_GE(result, helics::TimeProcessingResult::PROCESSED);
    ret = ftc.checkExecEntry();
    EXPECT_TRUE(ret == MessageProcessingResult::CONTINUE_PROCESSING);
    execReady.source_id = fed3;
    result = ftc.processTimeMessage(execReady);
    EXPECT_GE(result, helics::TimeProcessingResult::PROCESSED);
    ret = ftc.checkExecEntry();
    EXPECT_TRUE(ret == MessageProcessingResult::NEXT_STEP);
}

TEST(ftc_tests, execMode_mixed_iterative_and_non_iterative_dependencies)
{
    // Model a forwarding core with two child federates. Both children are interdependent with the
    // core, so their execution requests are aggregated before the core sends an execution grant.
    ForwardingTimeCoordinator ftc;
    const GlobalFederateId coordinator(1);
    const GlobalFederateId iterativeFed(2);
    const GlobalFederateId nonIterativeFed(3);

    ftc.setSourceId(coordinator);
    ftc.addDependency(iterativeFed);
    ftc.addDependent(iterativeFed);
    ftc.setAsChild(iterativeFed);
    ftc.addDependency(nonIterativeFed);
    ftc.addDependent(nonIterativeFed);
    ftc.setAsChild(nonIterativeFed);
    ftc.enteringExecMode();

    // The iterative child reports that the coordinator is the minimum federate in its dependency
    // cycle. Its response sequence acknowledges aggregate sequence 1, so this request has
    // completed the iterative cycle handshake and does not require another initialization round.
    ActionMessage iterativeRequest(CMD_EXEC_REQUEST, iterativeFed, coordinator);
    setIterationFlags(iterativeRequest, IterationRequest::ITERATE_IF_NEEDED);
    iterativeRequest.counter = 1;
    iterativeRequest.setExtraData(coordinator.baseValue());
    iterativeRequest.setExtraDestData(1);
    EXPECT_GE(ftc.processTimeMessage(iterativeRequest), TimeProcessingResult::PROCESSED);

    // The other child requests ordinary execution and is already ready to proceed. Ordinary
    // requests do not carry minFed or response-sequence fields because they are not participating
    // in the iterative cycle handshake.
    ActionMessage nonIterativeRequest(CMD_EXEC_REQUEST, nonIterativeFed, coordinator);
    EXPECT_GE(ftc.processTimeMessage(nonIterativeRequest), TimeProcessingResult::PROCESSED);

    // Normal readiness is blocked by the iterative request, so checkExecEntry uses its cycle
    // fallback. That fallback should validate only the iterative dependency; requiring the ready
    // ordinary dependency to contain iterative fields makes this otherwise-resolved state stall.
    ftc.updateTimeFactors();
    EXPECT_EQ(ftc.checkExecEntry(), MessageProcessingResult::NEXT_STEP);
}

void getFTCtoExecMode(ForwardingTimeCoordinator& ftc)
{
    ActionMessage execReady(CMD_EXEC_REQUEST);
    auto depList = ftc.getDependencies();
    for (auto dep : depList) {
        execReady.source_id = dep;
        ftc.processTimeMessage(execReady);
    }
    auto ret = ftc.checkExecEntry();
    EXPECT_TRUE(ret == MessageProcessingResult::NEXT_STEP);

    ActionMessage execGrant(CMD_EXEC_GRANT);
    for (auto dep : depList) {
        execReady.source_id = dep;
        ftc.processTimeMessage(execReady);
    }
    ftc.updateTimeFactors();
}

TEST(ftc_tests, timing_test1)
{
    ForwardingTimeCoordinator ftc;
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
    ftc.addDependency(fed2);
    ftc.addDependency(fed3);
    getFTCtoExecMode(ftc);

    ftc.addDependent(GlobalFederateId(5));
    ActionMessage lastMessage(CMD_INVALID);
    ftc.setSourceId(GlobalFederateId(1));
    ftc.setMessageSender([&lastMessage](const helics::ActionMessage& mess) { lastMessage = mess; });

    ActionMessage timeUpdate(CMD_TIME_REQUEST, fed2, GlobalFederateId(1));
    timeUpdate.actionTime = 1.0;
    timeUpdate.Te = 1.0;
    timeUpdate.Tdemin = 1.0;

    auto result = ftc.processTimeMessage(timeUpdate);
    EXPECT_GE(result, helics::TimeProcessingResult::PROCESSED);
    ftc.updateTimeFactors();
    // there should still be the invalid as all federates are not updated past exec
    EXPECT_TRUE(lastMessage.action() == CMD_INVALID);

    timeUpdate.source_id = fed3;
    timeUpdate.actionTime = 0.5;
    timeUpdate.Te = 1.0;
    timeUpdate.Tdemin = 0.5;
    ftc.enteringExecMode();
    result = ftc.processTimeMessage(timeUpdate);
    EXPECT_GE(result, helics::TimeProcessingResult::PROCESSED);
    ftc.updateTimeFactors();
    EXPECT_EQ(lastMessage.actionTime, 0.5);
    EXPECT_EQ(lastMessage.Te, 1.0);
    EXPECT_EQ(lastMessage.Tdemin, 0.5);
    EXPECT_TRUE(lastMessage.action() == CMD_TIME_REQUEST);
}

TEST(ftc_tests, timing_test2)
{
    ForwardingTimeCoordinator ftc;
    GlobalFederateId fed2(2);
    GlobalFederateId fed3(3);
    ftc.addDependency(fed2);
    ftc.addDependency(fed3);
    getFTCtoExecMode(ftc);
}

// A subbroker below the root: if the root waits for the subbroker, the children are told which of
// them is behind and not that it is the root. A federate that iterates needs to know if it is the
// one.
TEST(ftc_tests, minimum_federate_below_subbroker)
{
    ForwardingTimeCoordinator ftc;
    const GlobalFederateId subbroker(gGlobalBrokerIdShift);
    const GlobalFederateId fed1(gGlobalFederateIdShift);
    const GlobalFederateId fed2(gGlobalFederateIdShift + 1);
    ftc.setSourceId(subbroker);
    for (const auto& dep : {GlobalFederateId(gRootBrokerID), fed1, fed2}) {
        ftc.addDependency(dep);
        ftc.addDependent(dep);
    }
    ftc.setAsParent(gRootBrokerID);
    ftc.setAsChild(fed1);
    ftc.setAsChild(fed2);
    getFTCtoExecMode(ftc);

    GlobalFederateId minFed;
    ftc.setMessageSender([&minFed, fed1](const ActionMessage& mess) {
        if (mess.action() == CMD_TIME_REQUEST && mess.dest_id == fed1) {
            minFed = GlobalFederateId(mess.getExtraData());
        }
    });
    auto request = [&ftc, subbroker](GlobalFederateId source, Time event, GlobalFederateId behind) {
        ActionMessage req(CMD_TIME_REQUEST, source, subbroker);
        req.actionTime = 1.0;
        req.Te = event;
        req.Tdemin = event;
        req.setExtraData(behind.baseValue());
        ftc.processTimeMessage(req);
        ftc.updateTimeFactors();
    };
    request(fed1, 1.0, fed1);
    request(fed2, 2.0, fed2);
    request(gRootBrokerID, 1.0, subbroker);
    EXPECT_EQ(minFed, fed1);
    // the root waits for something else
    request(gRootBrokerID, 1.5, GlobalFederateId(gGlobalFederateIdShift + 2));
    EXPECT_EQ(minFed, GlobalFederateId(gRootBrokerID));
}
