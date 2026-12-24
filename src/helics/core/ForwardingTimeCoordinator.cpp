/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include "ForwardingTimeCoordinator.hpp"

#include "flagOperations.hpp"
#include "helics_definitions.hpp"

#include <algorithm>
#include <fmt/format.h>
#include <iostream>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace helics {

static DependencyInfo generateDependencyInfoExcluding(const TimeDependencies& dependencies,
                                                      bool restrictiveTimePolicy,
                                                      GlobalFederateId sourceId,
                                                      GlobalFederateId excludedFed)
{
    auto minTime =
        generateMinTimeUpstream(dependencies, restrictiveTimePolicy, sourceId, excludedFed, 0);
    const bool noPendingUpstream =
        std::none_of(dependencies.begin(),
                     dependencies.end(),
                     [sourceId, excludedFed](const auto& dep) {
                         return dep.dependency && dep.fedID != excludedFed &&
                             dep.connection != ConnectionType::PARENT &&
                             (!sourceId.isValid() || dep.minFedActual != sourceId) &&
                             (dep.mTimeState == TimeState::error || dep.next < cTerminationTime);
                     });
    if (minTime.mTimeState == TimeState::error && noPendingUpstream) {
        return DependencyInfo(Time::maxVal(), TimeState::time_granted);
    }
    DependencyInfo dependency;
    dependency.update(minTime);
    return dependency;
}

bool ForwardingTimeCoordinator::updateTimeFactors()
{
    auto mTimeUpstream = generateMinTimeUpstream(dependencies,
                                                 restrictive_time_policy,
                                                 mSourceId,
                                                 NoIgnoredFederates,
                                                 childSequenceCounter,
                                                 downstream.next);
    auto mTimeDownstream = (noParent) ? mTimeUpstream :
                                        generateMinTimeDownstream(dependencies,
                                                                  restrictive_time_policy,
                                                                  mSourceId,
                                                                  NoIgnoredFederates,
                                                                  sequenceCounter);

    bool updateUpStream{false};
    bool updateDownStream{false};
    if (mTimeUpstream.mTimeState > TimeState::exec_requested || !executionMode) {
        updateUpStream = upstream.update(mTimeUpstream);
    }
    if (mTimeDownstream.mTimeState > TimeState::exec_requested || !executionMode) {
        updateDownStream = downstream.update(mTimeDownstream);
    }

    if (upstream.mTimeState == TimeState::time_requested) {
        if (upstream.minDe < downstream.minDe) {
            downstream.minDe = upstream.minDe;
        }
        if (upstream.Te < downstream.Te) {
            downstream.Te = upstream.Te;
        }
    }
    if (!restrictive_time_policy && upstream.minDe < cTerminationTime) {
        if (downstream.minDe > downstream.next) {
            //     downstream.next = downstream.minminDe;
        }
    }

    if (!executionMode) {
        sequenceCounter = upstream.sequenceCounter;
        normalizeSequenceCounter(sequenceCounter);
        childSequenceCounter = sequenceCounter;
    }
    if (updateUpStream || updateDownStream) {
        auto upd =
            generateTimeRequest(upstream, GlobalFederateId{}, upstream.responseSequenceCounter);
        if (upd.action() != CMD_IGNORE) {
            transmitTimingMessagesUpstream(upd);
        }
    }
    DependencyInfo* interruptedRecipient = nullptr;
    if (mSourceId == gRootBrokerID && executionMode && !dependencies.hasDelayedDependency() &&
        downstream.mTimeState == TimeState::time_requested && !downstream.interrupted &&
        downstream.minFed.isFederate()) {
        auto* dep = dependencies.getDependencyInfo(downstream.minFed);
        // Preserve the interruption for its source only when every other dependency is past it.
        if (dep != nullptr && dep->connection == ConnectionType::CHILD && dep->dependent &&
            dep->mTimeState == TimeState::time_requested && dep->interrupted && !dep->nonGranting &&
            dep->next == downstream.next && dep->Te == dep->next &&
            std::none_of(dependencies.begin(), dependencies.end(), [dep](const auto& other) {
                return other.dependency && other.fedID != dep->fedID && other.next <= dep->next;
            })) {
            interruptedRecipient = dep;
        }
    }
    const auto replyFed =
        (interruptedRecipient != nullptr) ? interruptedRecipient->fedID : GlobalFederateId{};
    // Other dependencies can change this reply while the aggregate stays at the same time.
    if (updateDownStream || replyFed != interruptedReplyFed) {
        if (dependencies.hasDelayedDependency() && downstream.minFed.isValid()) {
            auto upd = generateChildRequest(downstream, GlobalFederateId{}, 0);
            if (upd.action() != CMD_IGNORE) {
                transmitTimingMessagesDownstream(upd, downstream.minFed);
            }
            sendDelayedRequest(downstream.minFed);
        } else {
            auto upd = generateChildRequest(downstream, GlobalFederateId{}, 0);
            if (upd.action() != CMD_IGNORE) {
                transmitTimingMessagesDownstream(upd, replyFed);
                if (interruptedRecipient != nullptr && sendMessageFunction) {
                    upd.dest_id = replyFed;
                    upd.setExtraDestData(interruptedRecipient->sequenceCounter);
                    setActionFlag(upd, interrupted_flag);
                    interruptedRecipient->sentSequenceCounter = upd.counter;
                    sendMessageFunction(upd);
                }
            }
        }
    } else if (dependencies.hasDelayedDependency() && mTimeDownstream.minFed.isValid() &&
               executionMode) {
        sendDelayedRequest(mTimeDownstream.minFed);
    }
    interruptedReplyFed = replyFed;
    if (executionMode && downstream.mTimeState > TimeState::time_granted &&
        downstream.mTimeState < TimeState::error) {
        sendMissingRequests();
    }
    return (updateUpStream || updateDownStream);
}

bool ForwardingTimeCoordinator::needsCounter(const DependencyInfo& dep, Time childMinDe) const
{
    // A dependency that echoes an older counter does not count at its minDe but at an earlier time.
    // It needs the current counter where that lowers a result, unless it still has one to answer.
    const bool parent = dep.connection == ConnectionType::PARENT;
    if (dep.responseSequenceCounter == (parent ? sequenceCounter : childSequenceCounter) ||
        (dep.sentSequenceCounter != 0 && dep.sentSequenceCounter != dep.responseSequenceCounter)) {
        return false;
    }
    if (parent) {
        return dep.interrupted || dep.next < dep.minDe;
    }
    // A child lowers our result if its next time is before every child's minDe. A core or broker
    // that is ahead does too, because it counts at the time we sent last. The children judge our
    // echo the same way, so our next time before our minDe lowers theirs.
    return dep.interrupted || dep.next < childMinDe ||
        (dep.fedID.isBroker() && dep.next > downstream.next) || downstream.interrupted ||
        downstream.next < std::min(downstream.minDe, downstream.Te);
}

void ForwardingTimeCoordinator::sendMissingRequests()
{
    Time childMinDe = Time::maxVal();
    for (const auto& dep : dependencies) {
        if (dep.dependency && dep.connection != ConnectionType::PARENT) {
            childMinDe = std::min(childMinDe, dep.minDe);
        }
    }
    for (auto& dep : dependencies) {
        if (!dep.dependency || !dep.dependent || dep.connection == ConnectionType::SELF ||
            dep.mTimeState <= TimeState::time_granted || dep.mTimeState == TimeState::error) {
            continue;
        }
        // a child that skipped a request because it was ahead can go back
        const bool needsRequest = dep.requestSkipped && dep.next <= downstream.next;
        if (!needsRequest && !needsCounter(dep, childMinDe)) {
            continue;
        }
        const bool parent = dep.connection == ConnectionType::PARENT;
        if (!parent && dependencies.hasDelayedDependency() && dep.fedID == downstream.minFed) {
            sendDelayedRequest(dep.fedID);
            continue;
        }
        auto msg = parent ?
            generateTimeRequest(upstream, dep.fedID, upstream.responseSequenceCounter) :
            generateChildRequest(downstream, dep.fedID, 0);
        if (msg.action() != CMD_TIME_REQUEST) {
            continue;
        }
        if (dep.fedID == interruptedReplyFed) {
            setActionFlag(msg, interrupted_flag);
        }
        msg.setExtraDestData(dep.sequenceCounter);
        dep.sentSequenceCounter = msg.counter;
        dep.requestSkipped = false;
        sendMessageFunction(msg);
    }
}

ActionMessage ForwardingTimeCoordinator::generateChildRequest(const TimeData& dep,
                                                              GlobalFederateId fed,
                                                              std::int32_t responseCode) const
{
    auto msg = generateTimeRequest(dep, fed, responseCode);
    if (msg.action() == CMD_TIME_REQUEST) {
        msg.counter = childSequenceCounter;
        // if the parent waits for this broker, the children wait for the one of them that is behind
        const auto* minDep = dependencies.getDependencyInfo(dep.minFed);
        if (minDep != nullptr && minDep->connection == ConnectionType::PARENT &&
            minDep->minFed == mSourceId) {
            msg.setExtraData(upstream.minFed.baseValue());
        }
    }
    return msg;
}

void ForwardingTimeCoordinator::sendDelayedRequest(GlobalFederateId minFed)
{
    auto dependency =
        generateDependencyInfoExcluding(dependencies, restrictive_time_policy, mSourceId, minFed);
    auto upd = generateChildRequest(dependency, minFed, dependency.responseSequenceCounter);
    auto* dep = dependencies.getDependencyInfo(minFed);
    if (dep != nullptr) {
        dep->sentSequenceCounter = upd.counter;
        dep->requestSkipped = false;
    }
    sendMessageFunction(upd);
}

void ForwardingTimeCoordinator::generateDebuggingTimeInfo(nlohmann::json& base) const
{
    base["type"] = "forwarding";
    nlohmann::json upBlock;
    generateJsonOutputTimeData(upBlock, upstream);

    base["upstream"] = upBlock;
    nlohmann::json downBlock;
    generateJsonOutputTimeData(downBlock, downstream);
    base["downstream"] = downBlock;
    BaseTimeCoordinator::generateDebuggingTimeInfo(base);
}

std::string ForwardingTimeCoordinator::printTimeStatus() const
{
    return fmt::format(R"raw({{"time_next":{}, "Te":{}, "minDe":{}}})raw",
                       static_cast<double>(downstream.next),
                       static_cast<double>(downstream.Te),
                       static_cast<double>(downstream.minDe));
}

TimeProcessingResult ForwardingTimeCoordinator::processTimeMessage(const ActionMessage& cmd)
{
    const auto* dep = dependencies.getDependencyInfo(cmd.source_id);
    const bool parent = dep != nullptr && dep->connection == ConnectionType::PARENT;
    const auto previousCounter = (dep != nullptr) ? dep->sequenceCounter : 0;
    auto res = BaseTimeCoordinator::processTimeMessage(cmd);
    if (executionMode && dep != nullptr &&
        (res == TimeProcessingResult::PROCESSED_NEW_REQUEST || isDisconnectCommand(cmd) ||
         (cmd.action() == CMD_TIME_REQUEST && !std::cmp_equal(cmd.counter, previousCounter)))) {
        // The source or a federate below it was granted and may have sent messages. An answer to an
        // older counter does not account for them. The counter for the parent does not change with
        // the parent's own, or the two would keep changing each other.
        incrementSequenceCounter(childSequenceCounter);
        if (!parent) {
            incrementSequenceCounter(sequenceCounter);
        }
    }
    if (executionMode && res != TimeProcessingResult::NOT_PROCESSED &&
        (cmd.action() == CMD_REQUEST_CURRENT_TIME || cmd.action() == CMD_EXEC_REQUEST)) {
        // a federate joining the running federation waits for the time of its dependencies
        sendCurrentTime(cmd.source_id, cmd.counter);
    }
    return res;
}

void ForwardingTimeCoordinator::sendCurrentTime(GlobalFederateId fedID, std::int32_t responseCode)
{
    auto* dep = dependencies.getDependencyInfo(fedID);
    if (dep == nullptr || !dep->dependent) {
        return;
    }
    const auto& current = (dep->connection == ConnectionType::PARENT) ? upstream : downstream;
    if (current.mTimeState < TimeState::time_granted) {
        return;
    }
    auto resp = (dep->connection == ConnectionType::PARENT) ?
        generateTimeRequest(current, fedID, responseCode) :
        generateChildRequest(current, fedID, responseCode);
    if (resp.action() != CMD_IGNORE) {
        dep->sentSequenceCounter = resp.counter;
        sendMessageFunction(resp);
    }
}

MessageProcessingResult ForwardingTimeCoordinator::checkExecEntry(GlobalFederateId /*triggerFed*/)
{
    auto ret = MessageProcessingResult::CONTINUE_PROCESSING;

    if (!dependencies.checkIfReadyForExecEntry(false, false)) {
        bool allowed{false};
        if (downstream.mTimeState == TimeState::exec_requested_iterative) {
            allowed = true;
            for (auto& dep : dependencies) {
                if (dep.dependency && dep.mTimeState < TimeState::exec_requested) {
                    if (dep.minFed != mSourceId) {
                        allowed = false;
                        break;
                    }
                    if (dep.responseSequenceCounter != downstream.sequenceCounter) {
                        allowed = false;
                        break;
                    }
                }
            }
        }
        if (!allowed) {
            return ret;
        }
    }
    executionMode = true;
    ret = MessageProcessingResult::NEXT_STEP;

    downstream.next = timeZero;
    downstream.mTimeState = TimeState::time_granted;
    downstream.minDe = timeZero;

    ActionMessage execgrant(CMD_EXEC_GRANT);
    execgrant.source_id = mSourceId;
    transmitTimingMessagesDownstream(execgrant);
    transmitTimingMessagesUpstream(execgrant);
    return ret;
}

void ForwardingTimeCoordinator::transmitTimingMessagesUpstream(ActionMessage& msg)
{
    if (!sendMessageFunction) {
        return;
    }

    for (auto& dep : dependencies) {
        if (dep.connection == ConnectionType::CHILD) {
            continue;
        }
        if (!dep.dependent) {
            continue;
        }
        msg.dest_id = dep.fedID;
        if (msg.action() == CMD_EXEC_REQUEST || msg.action() == CMD_TIME_REQUEST) {
            msg.setExtraDestData(dep.sequenceCounter);
        }
        dep.sentSequenceCounter = msg.counter;
        sendMessageFunction(msg);
    }
}

void ForwardingTimeCoordinator::transmitTimingMessagesDownstream(ActionMessage& msg,
                                                                 GlobalFederateId skipFed)
{
    if (!sendMessageFunction) {
        return;
    }
    if ((msg.action() == CMD_TIME_REQUEST || msg.action() == CMD_TIME_GRANT)) {
        for (auto& dep : dependencies) {
            if (dep.connection != ConnectionType::CHILD) {
                continue;
            }
            if (!dep.dependent) {
                continue;
            }
            if (dep.fedID == skipFed) {
                continue;
            }
            // A federate that is ahead can skip a request. A core or broker cannot: its children
            // may wait for it.
            if (dep.dependency && dep.next > msg.actionTime && dep.next < cTerminationTime &&
                (msg.action() == CMD_TIME_GRANT || dep.fedID.isFederate())) {
                dep.requestSkipped = dep.requestSkipped || msg.action() == CMD_TIME_REQUEST;
                continue;
            }
            if (msg.action() == CMD_TIME_REQUEST) {
                msg.setExtraDestData(dep.sequenceCounter);
            }
            dep.requestSkipped = false;
            dep.sentSequenceCounter = msg.counter;
            msg.dest_id = dep.fedID;
            sendMessageFunction(msg);
        }
    } else {
        for (const auto& dep : dependencies) {
            if (dep.dependent) {
                if (dep.fedID == skipFed) {
                    continue;
                }
                if (msg.action() == CMD_EXEC_REQUEST) {
                    msg.setExtraDestData(dep.sequenceCounter);
                }
                msg.dest_id = dep.fedID;
                sendMessageFunction(msg);
            }
        }
    }
}

}  // namespace helics
