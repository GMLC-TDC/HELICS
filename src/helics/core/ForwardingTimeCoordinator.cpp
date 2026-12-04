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
    auto mTimeUpstream = generateMinTimeUpstream(
        dependencies, restrictive_time_policy, mSourceId, NoIgnoredFederates, sequenceCounter);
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

    sequenceCounter = upstream.sequenceCounter + sequenceModifier;
    normalizeSequenceCounter(sequenceCounter);
    if (updateUpStream || updateDownStream) {
        auto upd =
            generateTimeRequest(upstream, GlobalFederateId{}, upstream.responseSequenceCounter);
        if (upd.action() != CMD_IGNORE) {
            transmitTimingMessagesUpstream(upd);
        }
    }
    const DependencyInfo* interruptedRecipient = nullptr;
    if (mSourceId == gRootBrokerID && executionMode && !dependencies.hasDelayedDependency() &&
        downstream.mTimeState == TimeState::time_requested && !downstream.interrupted &&
        downstream.minFed.isFederate()) {
        const auto* dep = dependencies.getDependencyInfo(downstream.minFed);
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
            auto upd = generateTimeRequest(downstream, GlobalFederateId{}, 0);
            if (upd.action() != CMD_IGNORE) {
                transmitTimingMessagesDownstream(upd, downstream.minFed);
            }
            auto dependency = generateDependencyInfoExcluding(dependencies,
                                                              restrictive_time_policy,
                                                              mSourceId,
                                                              downstream.minFed);
            auto upd_delayed = generateTimeRequest(dependency,
                                                   downstream.minFed,
                                                   dependency.responseSequenceCounter);
            if (sendMessageFunction) {
                sendMessageFunction(upd_delayed);
            }
        } else {
            auto upd = generateTimeRequest(downstream, GlobalFederateId{}, 0);
            if (upd.action() != CMD_IGNORE) {
                transmitTimingMessagesDownstream(upd, replyFed);
                if (interruptedRecipient != nullptr && sendMessageFunction) {
                    upd.dest_id = replyFed;
                    upd.setExtraDestData(interruptedRecipient->sequenceCounter);
                    setActionFlag(upd, interrupted_flag);
                    sendMessageFunction(upd);
                }
            }
        }
    } else if (dependencies.hasDelayedDependency() && mTimeDownstream.minFed.isValid() &&
               executionMode) {
        auto dependency = generateDependencyInfoExcluding(dependencies,
                                                          restrictive_time_policy,
                                                          mSourceId,
                                                          mTimeDownstream.minFed);
        auto upd_delayed = generateTimeRequest(dependency,
                                               mTimeDownstream.minFed,
                                               dependency.responseSequenceCounter);
        if (sendMessageFunction) {
            sendMessageFunction(upd_delayed);
        }
    }
    interruptedReplyFed = replyFed;
    return (updateUpStream || updateDownStream);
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
    auto res = BaseTimeCoordinator::processTimeMessage(cmd);
    if (res == TimeProcessingResult::PROCESSED_NEW_REQUEST) {
        sequenceModifier += mSequenceIncrement;
        if (sequenceModifier > 16000) {
            sequenceModifier = mSequenceIncrement;
        }
        sequenceCounter = upstream.sequenceCounter + sequenceModifier;
        normalizeSequenceCounter(sequenceCounter);
    }
    if (executionMode && res != TimeProcessingResult::NOT_PROCESSED &&
        (cmd.action() == CMD_REQUEST_CURRENT_TIME || cmd.action() == CMD_EXEC_REQUEST)) {
        // a federate joining the running federation waits for the time of its dependencies
        sendCurrentTime(cmd.source_id, cmd.counter);
    }
    return res;
}

void ForwardingTimeCoordinator::sendCurrentTime(GlobalFederateId fedID,
                                                std::int32_t responseCode) const
{
    const auto* dep = dependencies.getDependencyInfo(fedID);
    if (dep == nullptr || !dep->dependent) {
        return;
    }
    const auto& current = (dep->connection == ConnectionType::PARENT) ? upstream : downstream;
    if (current.mTimeState < TimeState::time_granted) {
        return;
    }
    auto resp = generateTimeRequest(current, fedID, responseCode);
    if (resp.action() != CMD_IGNORE) {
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

void ForwardingTimeCoordinator::transmitTimingMessagesUpstream(ActionMessage& msg) const
{
    if (!sendMessageFunction) {
        return;
    }

    for (const auto& dep : dependencies) {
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
        sendMessageFunction(msg);
    }
}

void ForwardingTimeCoordinator::transmitTimingMessagesDownstream(ActionMessage& msg,
                                                                 GlobalFederateId skipFed) const
{
    if (!sendMessageFunction) {
        return;
    }
    if ((msg.action() == CMD_TIME_REQUEST || msg.action() == CMD_TIME_GRANT)) {
        for (const auto& dep : dependencies) {
            if (dep.connection != ConnectionType::CHILD) {
                continue;
            }
            if (!dep.dependent) {
                continue;
            }
            if (dep.fedID == skipFed) {
                continue;
            }
            if (dep.dependency) {
                if (dep.next > msg.actionTime && dep.next < cTerminationTime) {
                    continue;
                }
            }
            if (msg.action() == CMD_TIME_REQUEST) {
                msg.setExtraDestData(dep.sequenceCounter);
            }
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
