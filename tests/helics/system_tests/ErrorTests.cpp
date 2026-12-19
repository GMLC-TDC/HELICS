/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance for Energy
Innovation LLC.  See the top-level NOTICE for additional details. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause
*/

#include "../application_api/testFixtures.hpp"
#include "helics/application_api.hpp"
#include "helics/common/JsonProcessingFunctions.hpp"
#include "helics/core/core-exceptions.hpp"

#include "gtest/gtest.h"
#include <chrono>
#include <complex>
#include <future>
#include <memory>
#include <string>
#include <thread>

#define CORE_TYPE_TO_TEST helics::CoreType::TEST

struct error_tests: public FederateTestFixture, public ::testing::Test {};

TEST_F(error_tests, duplicate_federate_names)
{
    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.coreInitString = "-f 1 --autobroker";

    auto Fed = std::make_shared<helics::Federate>("test1", fedInfo);

    EXPECT_THROW(auto fed2 = std::make_shared<helics::Federate>("test1", fedInfo),
                 helics::RegistrationFailure);
    Fed->finalize();
}

TEST_F(error_tests, duplicate_federate_names2)
{
    auto broker = AddBroker("test", 2);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    helics::FederateInfo fedInfo;
    // get the core pointer from fed2 and using the name of fed1 should be an error
    EXPECT_THROW(helics::ValueFederate fed3(fed1->getName(), fed2->getCorePointer(), fedInfo),
                 helics::RegistrationFailure);
    broker->disconnect();
}

// the state a broker reports for one of the cores it knows, or "missing"
static std::string reportedCoreState(helics::Broker& brk, const std::string& coreName)
{
    auto reply = brk.query(brk.getIdentifier(), "current_state");
    if (reply.starts_with('#')) {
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

// wait until the broker reports the core in the given state, for at most ten seconds
static bool
    waitForCoreState(helics::Broker& brk, const std::string& coreName, const std::string& expected)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (reportedCoreState(brk, coreName) != expected) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return true;
}

// a program takes a federate name that is still in use in a running dynamic federation: the
// federate is refused, and the core set up for it leaves the broker instead of staying registered
static void refuseOnlyFederate(const std::string& tag, bool underSubbroker)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic");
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
    fedInfo.coreInitString = "--broker=" + near.getIdentifier();
    fedInfo.coreName = "crefowner" + tag;
    auto fed1 = std::make_shared<helics::ValueFederate>("reffed1", fedInfo);
    fedInfo.coreName = "crefother" + tag;
    auto fed2 = std::make_shared<helics::ValueFederate>("reffed2", fedInfo);
    fed1->enterExecutingModeAsync();
    fed2->enterExecutingMode();
    fed1->enterExecutingModeComplete();

    fedInfo.coreName = "crefnew" + tag;
    EXPECT_THROW(helics::ValueFederate("reffed1", fedInfo), helics::RegistrationFailure);
    EXPECT_TRUE(waitForCoreState(near, "crefnew" + tag, "disconnected"));

    fed2->requestTimeAsync(1.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(fed1->requestTime(1.0)), 1.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(fed2->requestTimeComplete()), 1.0);
    fed1->finalize();
    fed2->finalize();
    if (underSubbroker) {
        sub->disconnect();
    }
    brk->disconnect();
}

TEST(refused_federate_tests, core_of_refused_federate_leaves)
{
    refuseOnlyFederate("root", false);
}

TEST(refused_federate_tests, core_of_refused_federate_leaves_subbroker)
{
    refuseOnlyFederate("sub", true);
}

// a core the program created itself stays connected when its federate is refused, and another
// federate can register on it under a free name
TEST(refused_federate_tests, user_core_stays_for_another_name)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cretryowner";
    auto fed1 = std::make_shared<helics::ValueFederate>("retryfed1", fedInfo);
    fed1->enterExecutingMode();

    auto core = helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                            "cretrynew",
                                            "--dynamic --broker=" + brk->getIdentifier());
    ASSERT_TRUE(core->connect());
    helics::FederateInfo coreFedInfo;
    coreFedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    EXPECT_THROW(helics::ValueFederate("retryfed1", core, coreFedInfo),
                 helics::RegistrationFailure);
    EXPECT_TRUE(core->isConnected());
    EXPECT_EQ(reportedCoreState(*brk, "cretrynew"), "connected");

    auto fed2 = std::make_shared<helics::ValueFederate>("retryfed2", core, coreFedInfo);
    // the refused federate must not hold up the new one; a failure ends the test with an error
    // instead of leaving it waiting
    auto waitFor = [](helics::Federate& fed) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!fed.isAsyncOperationCompleted() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return fed.isAsyncOperationCompleted();
    };
    fed2->enterExecutingModeAsync();
    if (waitFor(*fed2)) {
        fed2->enterExecutingModeComplete();
        fed2->requestTimeAsync(1.0);
        EXPECT_DOUBLE_EQ(static_cast<double>(fed1->requestTime(1.0)), 1.0);
        if (waitFor(*fed2)) {
            EXPECT_DOUBLE_EQ(static_cast<double>(fed2->requestTimeComplete()), 1.0);
        } else {
            ADD_FAILURE() << "the federate registered under another name was not granted time 1";
        }
    } else {
        ADD_FAILURE() << "the federate registered under another name did not enter executing mode";
    }
    if (!fed2->isAsyncOperationCompleted()) {
        core->localError(fed2->getID(), -1, "no grant");
    }
    try {
        fed2->finalize();
    }
    catch (const helics::HelicsException&) {
        ADD_FAILURE() << "the federate registered under another name ended with an error";
    }
    fed1->finalize();
    core->disconnect();
    brk->disconnect();
}

// a refused federate does not count toward the minimum federate count of its core
TEST(refused_federate_tests, refused_federate_not_counted)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cminowner";
    auto fed1 = std::make_shared<helics::ValueFederate>("minfed1", fedInfo);
    fed1->enterExecutingMode();

    auto core =
        helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                    "cminnew",
                                    "--dynamic --federates=2 --broker=" + brk->getIdentifier());
    ASSERT_TRUE(core->connect());
    helics::FederateInfo coreFedInfo;
    coreFedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    EXPECT_THROW(helics::ValueFederate("minfed1", core, coreFedInfo), helics::RegistrationFailure);

    auto fed2 = std::make_shared<helics::ValueFederate>("minfed2", core, coreFedInfo);
    fed2->enterExecutingModeAsync();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (core->query("minfed2", "isinit", HELICS_SEQUENCING_MODE_ORDERED) != "true" &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    // minfed2 has asked to initialize, but the core still needs a second federate
    EXPECT_EQ(core->query("core", "isinit", HELICS_SEQUENCING_MODE_ORDERED), "false");

    auto fed3 = std::make_shared<helics::ValueFederate>("minfed3", core, coreFedInfo);
    fed3->enterExecutingMode();
    fed2->enterExecutingModeComplete();
    fed1->finalize();
    fed2->finalize();
    fed3->finalize();
    core->disconnect();
    brk->disconnect();
}

// a federate that is refused on a named core it found, rather than made, leaves that core connected
TEST(refused_federate_tests, found_core_stays)
{
    auto brk = helics::BrokerFactory::create(CORE_TYPE_TO_TEST, "--dynamic");
    brk->connect();

    helics::FederateInfo fedInfo(CORE_TYPE_TO_TEST);
    fedInfo.setProperty(HELICS_PROPERTY_TIME_PERIOD, 1.0);
    fedInfo.coreInitString = "--broker=" + brk->getIdentifier();
    fedInfo.coreName = "cfoundowner";
    auto fed1 = std::make_shared<helics::ValueFederate>("foundfed1", fedInfo);
    fed1->enterExecutingMode();

    auto core = helics::CoreFactory::create(CORE_TYPE_TO_TEST,
                                            "cfoundnew",
                                            "--dynamic --broker=" + brk->getIdentifier());
    ASSERT_TRUE(core->connect());
    fedInfo.coreName = "cfoundnew";
    EXPECT_THROW(helics::ValueFederate("foundfed1", fedInfo), helics::RegistrationFailure);
    EXPECT_TRUE(core->isConnected());
    EXPECT_EQ(reportedCoreState(*brk, "cfoundnew"), "connected");

    EXPECT_DOUBLE_EQ(static_cast<double>(fed1->requestTime(1.0)), 1.0);
    fed1->finalize();
    core->disconnect();
    brk->disconnect();
}

TEST_F(error_tests, already_init_broker)
{
    auto broker = AddBroker("test", 1);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    auto fed1 = GetFederateAs<helics::ValueFederate>(0);

    fed1->enterInitializingMode();
    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.coreInitString = std::string("--timeout=1s --broker=") + broker->getIdentifier();
    EXPECT_THROW(helics::ValueFederate fed3("fed222", fedInfo), helics::RegistrationFailure);
    broker->disconnect();
}

#if defined(HELICS_ENABLE_ZMQ_CORE) || defined(HELICS_ENABLE_TCP_CORE)
/** the test core never sends the disconnect, so this needs a network core; the tests end in _nosan
as a refusal needs the 1 s connection timeout of the refused core, which a run under Valgrind or a
sanitizer may exceed without being refused*/
static constexpr const char* refusedCoreTypes[] = {ZMQTEST2 ZMQTEST4 TCPTEST2};

class refused_core_tests:
    public ::testing::TestWithParam<const char*>,
    public FederateTestFixture {};

/** over the network a stray disconnect can reach the root a little after the refusal, so watch the
two cores for a while: this fixed window shows that nothing disconnects them*/
static void expectStayConnected(helics::Federate& fed1, helics::Federate& fed2)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (std::chrono::steady_clock::now() < end) {
        if (!fed1.getCorePointer()->isConnected() || !fed2.getCorePointer()->isConnected()) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    EXPECT_TRUE(fed1.getCorePointer()->isConnected());
    EXPECT_TRUE(fed2.getCorePointer()->isConnected());
}

/** both federates ask for time 1; one that is not granted within 10 s is released with an error, so
a failure ends the test instead of leaving it waiting*/
static void expectBothGranted(helics::Federate& fed1, helics::Federate& fed2)
{
    fed1.requestTimeAsync(1.0);
    fed2.requestTimeAsync(1.0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ((!fed1.isAsyncOperationCompleted() || !fed2.isAsyncOperationCompleted()) &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    for (auto* fed : {&fed1, &fed2}) {
        if (!fed->isAsyncOperationCompleted()) {
            ADD_FAILURE() << fed->getName() << " was not granted time 1";
            fed->getCorePointer()->localError(fed->getID(), -1, "no time grant");
        }
        try {
            EXPECT_EQ(fed->requestTimeComplete(), 1.0);
        }
        catch (const helics::HelicsException&) {
            ADD_FAILURE() << fed->getName() << " ended with an error";
        }
    }
}

/** a core refused by an operating broker never gets an id; its disconnect must not be taken
as coming from the first core or broker that registered with the root*/
TEST_P(refused_core_tests, others_stay_connected_nosan)
{
    std::string_view coreTypeName(GetParam());
    coreTypeName.remove_suffix(2);
    auto broker = AddBroker(coreTypeName, 2);
    AddFederates<helics::ValueFederate>(GetParam(), 2, broker, 1.0, "fed");
    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    fed1->enterExecutingModeAsync();
    fed2->enterExecutingMode();
    fed1->enterExecutingModeComplete();

    auto coreType = helics::core::coreTypeFromString(coreTypeName);
    auto refused = helics::CoreFactory::create(coreType,
                                               std::string("--timeout=1s --broker=") +
                                                   broker->getIdentifier() +
                                                   " --broker_address=" + broker->getAddress());
    helics::FederateInfo fedInfo(coreType);
    EXPECT_THROW(helics::ValueFederate fed3("fed222", refused, fedInfo),
                 helics::RegistrationFailure);
    // the refused core is done once it has disconnected, an ordered query then makes sure the
    // broker has handled everything that core sent
    EXPECT_TRUE(refused->waitForDisconnect(std::chrono::seconds(10)));
    broker->query("root", "current_state", HELICS_SEQUENCING_MODE_ORDERED);

    expectStayConnected(*fed1, *fed2);
    expectBothGranted(*fed1, *fed2);
    EXPECT_TRUE(fed1->getCorePointer()->isConnected());
    EXPECT_TRUE(fed2->getCorePointer()->isConnected());
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

/** a broker refused by an operating root never gets an id either; its disconnect must not be
taken as coming from the first core or broker that registered with the root*/
TEST_P(refused_core_tests, others_stay_connected_after_refused_broker_nosan)
{
    std::string_view coreTypeName(GetParam());
    coreTypeName.remove_suffix(2);
    auto broker = AddBroker(coreTypeName, 2);
    AddFederates<helics::ValueFederate>(GetParam(), 2, broker, 1.0, "fed");
    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    fed1->enterExecutingModeAsync();
    fed2->enterExecutingMode();
    fed1->enterExecutingModeComplete();

    auto coreType = helics::core::coreTypeFromString(coreTypeName);
    std::shared_ptr<helics::Broker> refused;
    try {
        refused = helics::BrokerFactory::create(coreType,
                                                std::string("--timeout=1s --broker=") +
                                                    broker->getIdentifier() +
                                                    " --broker_address=" + broker->getAddress());
    }
    catch (const helics::HelicsException&) {
        // the refusal may also be reported by an exception
        ;
    }
    if (refused) {
        refused->disconnect();
        EXPECT_TRUE(refused->waitForDisconnect(std::chrono::seconds(10)));
    }
    broker->query("root", "current_state", HELICS_SEQUENCING_MODE_ORDERED);

    expectStayConnected(*fed1, *fed2);
    expectBothGranted(*fed1, *fed2);
    EXPECT_TRUE(fed1->getCorePointer()->isConnected());
    EXPECT_TRUE(fed2->getCorePointer()->isConnected());
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

INSTANTIATE_TEST_SUITE_P(error_tests, refused_core_tests, ::testing::ValuesIn(refusedCoreTypes));
#endif

TEST_F(error_tests, mismatch_broker_key)
{
    auto broker = AddBroker("test", 1);

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.coreInitString =
        std::string("--timeout=1s --broker_key=tkey --broker=") + broker->getIdentifier();
    EXPECT_THROW(helics::ValueFederate fed3("fed222", fedInfo), helics::RegistrationFailure);
    broker->disconnect();
    auto core = helics::CoreFactory::findJoinableCoreOfType(helics::CoreType::TEST);
    if (core) {
        core->disconnect();
    }
    helics::cleanupHelicsLibrary();
}

TEST_F(error_tests, mismatch_broker_key2)
{
    auto broker = AddBroker("test", "-f 1 --broker_key=tkey2");

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.coreInitString =
        std::string("--timeout=1s --broker_key=tkey --broker=") + broker->getIdentifier();
    EXPECT_THROW(helics::ValueFederate fed3("fed222", fedInfo), helics::RegistrationFailure);
    broker->disconnect();
    auto core = helics::CoreFactory::findJoinableCoreOfType(helics::CoreType::TEST);
    if (core) {
        core->disconnect();
    }
    helics::cleanupHelicsLibrary();
}

TEST_F(error_tests, mismatch_broker_key_success)
{
    auto broker = AddBroker("test", "--broker_key=tkey");

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.coreInitString =
        std::string("--timeout=1s --broker_key=tkey --broker=") + broker->getIdentifier();
    helics::ValueFederate fed3("fed2b", fedInfo);
    fed3.enterExecutingMode();
    fed3.finalize();
    broker->waitForDisconnect();
    helics::cleanupHelicsLibrary();
}

TEST_F(error_tests, mismatch_broker_key_success_universal_key)
{
    auto broker = AddBroker("test", "--broker_key=**");

    helics::FederateInfo fedInfo(helics::CoreType::TEST);
    fedInfo.coreInitString =
        std::string("--timeout=1s --broker_key=tkey --broker=") + broker->getIdentifier();
    helics::ValueFederate fed3("fed2b", fedInfo);
    fed3.enterExecutingMode();
    fed3.finalize();
    broker->waitForDisconnect();
    helics::cleanupHelicsLibrary();
}

TEST_F(error_tests, already_init_core)
{
    auto broker = AddBroker("test", 1);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    fed1->enterExecutingMode();
    // get the core pointer from fed2 and using the name of fed1 should be an error
    EXPECT_THROW(helics::ValueFederate fed2("fed2", fed1->getCorePointer(), helics::FederateInfo()),
                 helics::RegistrationFailure);
    broker->disconnect();
}

TEST_F(error_tests, single_thread_fed)
{
    extraFederateArgs = "--flags=single_thread_federate";
    auto broker = AddBroker("test", 1);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    EXPECT_THROW(fed1->enterInitializingModeAsync(), helics::InvalidFunctionCall);
    fed1->enterInitializingMode();
    EXPECT_THROW(fed1->enterExecutingModeAsync(), helics::InvalidFunctionCall);
    fed1->enterExecutingMode();

    EXPECT_THROW(fed1->requestTimeAsync(3.2), helics::InvalidFunctionCall);
    EXPECT_THROW(fed1->requestTimeComplete(), helics::InvalidFunctionCall);
    auto time = fed1->requestTime(2.0);
    EXPECT_EQ(time, 2.0);

    EXPECT_THROW(fed1->requestTimeIterativeAsync(3.2, helics::IterationRequest::FORCE_ITERATION),
                 helics::InvalidFunctionCall);
    EXPECT_THROW(fed1->requestTimeIterativeComplete(), helics::InvalidFunctionCall);

    EXPECT_THROW(fed1->finalizeAsync(), helics::InvalidFunctionCall);

    fed1->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_publication_names)
{
    auto broker = AddBroker("test", 1);
    AddFederates<helics::ValueFederate>("test", 2, broker, 1.0, "fed");
    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->registerGlobalPublication("testkey", "");
    EXPECT_THROW(fed2->registerGlobalPublication("testkey", ""), helics::RegistrationFailure);
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_publication_names2)
{
    auto broker = AddBroker("test", 2);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->registerGlobalPublication("testkey", "");
    fed1->enterInitializingModeAsync();

    fed2->registerGlobalPublication("testkey", "");

    bool gotException = false;
    try {
        fed2->enterInitializingMode();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
        // this should do nothing
        EXPECT_THROW(fed2->enterExecutingMode(), helics::InvalidFunctionCall);
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }

    try {
        fed1->enterInitializingModeComplete();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
        // this should do nothing
        EXPECT_THROW(fed1->enterExecutingMode(), helics::InvalidFunctionCall);
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }
    EXPECT_TRUE(gotException);

    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

// an error for one federate under a subbroker should not reach the other federates there
TEST_F(error_tests, duplicate_publication_names_subbroker)
{
    auto broker = AddBroker("test", 3);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test_3", 2, broker, 1.0, "subfed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    auto fed3 = GetFederateAs<helics::ValueFederate>(2);

    fed1->registerGlobalPublication("testkey", "");
    // make sure the root broker has the first publication
    fed1->query("root", "global_flush");
    fed1->enterInitializingModeAsync();
    fed3->enterInitializingModeAsync();

    // the duplicate is only detected in the root broker
    fed2->registerGlobalPublication("testkey", "");
    EXPECT_THROW(fed2->enterInitializingMode(), helics::RegistrationFailure);
    EXPECT_EQ(fed2->getCurrentMode(), helics::Federate::Modes::ERROR_STATE);
    fed2->finalize();

    EXPECT_NO_THROW(fed1->enterInitializingModeComplete());
    EXPECT_NO_THROW(fed3->enterInitializingModeComplete());
    EXPECT_EQ(fed3->getCurrentMode(), helics::Federate::Modes::INITIALIZING);
    fed1->finalize();
    fed3->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_publication_names_same_subbroker)
{
    auto broker = AddBroker("test", 3);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test_3", 2, broker, 1.0, "subfed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    auto fed3 = GetFederateAs<helics::ValueFederate>(2);

    fed2->registerGlobalPublication("testkey", "");
    // make sure the subbroker has the first publication
    fed2->query("root", "global_flush");
    fed1->enterInitializingModeAsync();
    fed2->enterInitializingModeAsync();

    // the duplicate is detected in the subbroker
    fed3->registerGlobalPublication("testkey", "");
    EXPECT_THROW(fed3->enterInitializingMode(), helics::RegistrationFailure);
    EXPECT_EQ(fed3->getCurrentMode(), helics::Federate::Modes::ERROR_STATE);
    fed3->finalize();

    EXPECT_NO_THROW(fed1->enterInitializingModeComplete());
    EXPECT_NO_THROW(fed2->enterInitializingModeComplete());
    EXPECT_EQ(fed2->getCurrentMode(), helics::Federate::Modes::INITIALIZING);
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_publication_names2_init_iteration)
{
    auto broker = AddBroker("test", 2);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->registerGlobalPublication("testkey", "");
    fed1->enterInitializingModeAsync();

    fed2->enterInitializingModeIterative();

    fed2->registerGlobalPublication("testkey", "");

    bool gotException = false;
    try {
        fed2->enterInitializingMode();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
        // this should do nothing
        EXPECT_THROW(fed2->enterExecutingMode(), helics::InvalidFunctionCall);
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }

    try {
        fed1->enterInitializingModeComplete();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
        // this should do nothing
        EXPECT_THROW(fed1->enterExecutingMode(), helics::InvalidFunctionCall);
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }
    EXPECT_TRUE(gotException);

    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_publication_names_auto_terminate)
{
    auto broker = AddBroker("test", "-f 2");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->setFlagOption(HELICS_FLAG_TERMINATE_ON_ERROR);
    fed2->setFlagOption(HELICS_FLAG_TERMINATE_ON_ERROR);
    fed1->registerGlobalPublication("testkey", "");
    fed1->enterInitializingModeAsync();

    fed2->registerGlobalPublication("testkey", "");

    bool gotException = false;
    try {
        fed2->enterInitializingMode();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }

    try {
        fed1->enterInitializingModeComplete();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }
    EXPECT_TRUE(gotException);

    broker->waitForDisconnect();
}

TEST_F(error_tests, duplicate_publication_names_auto_terminate_core)
{
    auto broker = AddBroker("test", "-f 2");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->getCorePointer()->setFlagOption(helics::gLocalCoreId,
                                          HELICS_FLAG_TERMINATE_ON_ERROR,
                                          true);
    fed2->getCorePointer()->setFlagOption(helics::gLocalCoreId,
                                          HELICS_FLAG_TERMINATE_ON_ERROR,
                                          true);

    fed1->registerGlobalPublication("testkey", "");
    fed1->enterInitializingModeAsync();

    fed2->registerGlobalPublication("testkey", "");

    bool gotException = false;
    try {
        fed2->enterInitializingMode();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }

    try {
        fed1->enterInitializingModeComplete();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }
    EXPECT_TRUE(gotException);

    broker->waitForDisconnect();
}

TEST_F(error_tests, duplicate_publication_names_auto_terminate_broker)
{
    auto broker = AddBroker("test", "-f 2 --terminate_on_error");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->registerGlobalPublication("testkey", "");
    fed1->enterInitializingModeAsync();

    fed2->registerGlobalPublication("testkey", "");

    bool gotException = false;
    try {
        fed2->enterInitializingMode();
    }
    catch (const helics::HelicsException&) {
        gotException = true;
        EXPECT_TRUE(fed2->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }

    try {
        fed1->enterInitializingModeComplete();
    }
    catch (const helics::HelicsException&) {
        gotException = true;
        EXPECT_TRUE(fed1->getCurrentMode() == helics::Federate::Modes::ERROR_STATE);
    }
    EXPECT_TRUE(gotException);

    broker->waitForDisconnect();
}

TEST_F(error_tests, duplicate_publication_names3)
{
    auto broker = AddBroker("test", 1);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);

    fed1->registerPublication("testkey", "");

    EXPECT_THROW(fed1->registerPublication("testkey", ""), helics::RegistrationFailure);
    fed1->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_publication_names4)
{
    auto broker = AddBroker("test", 1);
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);

    // all 3 of these should publish to the same thing
    auto& pubid = fed1->registerPublication("testkey", "");

    helics::Publication pub(fed1, "testkey", helics::DataType::HELICS_DOUBLE);
    // copy constructor
    helics::Publication pub2(pubid);

    auto& sub = fed1->registerSubscription(pubid.getName());
    fed1->enterExecutingMode();
    pubid.publish(45.7);
    fed1->requestTime(1.0);
    auto res = sub.getValue<double>();
    EXPECT_EQ(res, 45.7);
    pub.publish(99.2);

    fed1->requestTime(2.0);
    res = sub.getValue<double>();
    EXPECT_EQ(res, 99.2);
    pub2.publish(103.8);

    fed1->requestTime(3.0);
    res = sub.getValue<double>();
    EXPECT_EQ(res, 103.8);
    fed1->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_endpoint_names)
{
    auto broker = AddBroker("test", 1);
    AddFederates<helics::MessageFederate>("test", 2, broker, 1.0, "fed");
    auto fed1 = GetFederateAs<helics::MessageFederate>(0);
    auto fed2 = GetFederateAs<helics::MessageFederate>(1);

    fed1->registerGlobalEndpoint("testEpt");
    EXPECT_THROW(fed2->registerGlobalEndpoint("testEpt"), helics::RegistrationFailure);
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, duplicate_endpoint_names2)
{
    auto broker = AddBroker("test", 2);
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::MessageFederate>(0);
    auto fed2 = GetFederateAs<helics::MessageFederate>(1);

    fed1->registerGlobalEndpoint("testEpt");
    fed2->registerGlobalEndpoint("testEpt");

    fed1->enterInitializingModeAsync();

    bool gotException = false;
    try {
        fed2->enterInitializingMode();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
    }

    try {
        fed1->enterInitializingModeComplete();
    }
    catch (const helics::RegistrationFailure&) {
        gotException = true;
    }
    EXPECT_TRUE(gotException);
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, missing_required_pub)
{
    auto broker = AddBroker("test", 2);

    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->registerGlobalPublication("t1", "");
    auto& sub1 = fed2->registerSubscription("abcd", "");
    sub1.setOption(helics::defs::Options::CONNECTION_REQUIRED);

    fed1->enterInitializingModeAsync();
    EXPECT_THROW(fed2->enterInitializingMode(), helics::ConnectionFailure);
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, missing_required_pub_with_default)
{
    auto broker = AddBroker("test", 2);

    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::ValueFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);

    fed1->registerGlobalPublication("t1", "");
    fed2->setFlagOption(helics::defs::Flags::CONNECTIONS_REQUIRED, true);
    fed2->registerSubscription("abcd", "");

    fed1->enterInitializingModeAsync();
    EXPECT_THROW(fed2->enterInitializingMode(), helics::ConnectionFailure);
    // this is definitely not how you would normally do this,
    // we are calling finalize while an async call is active, this should result in finalize
    // throwing since it was a global connection failure,  depending on how things go this will be a
    // registration failure or a connection failure
    EXPECT_THROW(fed1->finalize(), helics::HelicsException);
    fed2->finalize();
    broker->disconnect();
}

TEST_F(error_tests, mismatched_units)
{
    auto broker = AddBroker("test", 3);

    AddFederates<helics::ValueFederate>("test", 3, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    auto fed3 = GetFederateAs<helics::ValueFederate>(2);

    fed1->registerGlobalPublication("t1", "double", "V");
    fed2->registerSubscription("t1", "m");
    auto& sub = fed3->registerSubscription("t1", "m");
    sub.setOption(helics::defs::Options::IGNORE_UNIT_MISMATCH);
    fed1->enterExecutingModeAsync();
    fed2->enterExecutingModeAsync();
    EXPECT_NO_THROW(fed3->enterExecutingMode());
    fed1->enterExecutingModeComplete();
    EXPECT_THROW(fed2->enterExecutingModeComplete(), helics::ConnectionFailure);

    fed1->finalize();
    fed2->finalize();
    fed3->finalize();
    broker->disconnect();
}

TEST_F(error_tests, mismatched_units_terminate_on_error)
{
    auto broker = AddBroker("test", "-f 3 ");
    extraCoreArgs = "--error_timeout=0";
    AddFederates<helics::ValueFederate>("test", 3, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::ValueFederate>(0);
    auto fed2 = GetFederateAs<helics::ValueFederate>(1);
    auto fed3 = GetFederateAs<helics::ValueFederate>(2);

    fed1->registerGlobalPublication("t1", "double", "V");
    fed2->setFlagOption(HELICS_FLAG_TERMINATE_ON_ERROR);
    fed2->registerSubscription("t1", "m");
    auto& sub = fed3->registerSubscription("t1", "m");
    sub.setOption(helics::defs::Options::IGNORE_UNIT_MISMATCH);
    fed1->enterExecutingModeAsync();
    fed2->enterExecutingModeAsync();
    try {
        fed3->enterExecutingMode();
        fed1->enterExecutingModeComplete();
    }
    catch (const helics::HelicsException&) {
        ;
    }
    EXPECT_THROW(fed2->enterExecutingModeComplete(), helics::ConnectionFailure);

    EXPECT_TRUE(broker->waitForDisconnect(std::chrono::milliseconds(500)));
}

TEST_F(error_tests, missing_required_ept)
{
    auto broker = AddBroker("test", 2);

    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0, "fed");
    AddFederates<helics::MessageFederate>("test", 1, broker, 1.0, "fed");

    auto fed1 = GetFederateAs<helics::MessageFederate>(0);
    auto fed2 = GetFederateAs<helics::MessageFederate>(1);

    fed1->registerGlobalTargetedEndpoint("t1", "");
    auto& ept1 = fed2->registerGlobalTargetedEndpoint("abcd", "");
    ept1.setOption(helics::defs::Options::CONNECTION_REQUIRED);

    fed1->enterInitializingModeAsync();
    EXPECT_THROW(fed2->enterInitializingMode(), helics::ConnectionFailure);
    fed1->finalize();
    fed2->finalize();
    broker->disconnect();
}

class error_tests_type: public ::testing::TestWithParam<const char*>, public FederateTestFixture {};

/** test simple creation and destruction*/
TEST_P(error_tests_type, duplicate_broker_name)
{
    std::string bname = std::string("brk_dup_") + GetParam();
    auto broker = AddBroker(GetParam(), std::string("--name=") + bname);
    EXPECT_TRUE(broker->isConnected());
    EXPECT_THROW(AddBroker(GetParam(), std::string("--name=") + bname + " --timeout=500"),
                 helics::RegistrationFailure);
    broker->disconnect();
    helics::cleanupHelicsLibrary();
}

INSTANTIATE_TEST_SUITE_P(error_tests, error_tests_type, ::testing::ValuesIn(CoreTypes_simple));

#if defined(HELICS_ENABLE_ZMQ_CORE) || defined(HELICS_ENABLE_UDP_CORE)

constexpr const char* networkCores[] = {ZMQTEST UDPTEST};

// TCP core is odd for this test and doesn't work on all platforms due to the way TCP handles ports
// duplication
class network_error_tests:
    public ::testing::TestWithParam<const char*>,
    public FederateTestFixture {};

/** test simple creation and destruction*/
TEST_P(network_error_tests, test_duplicate_default_brokers)
{
    auto broker = AddBroker(GetParam(), "");
    auto broker2 = AddBroker(GetParam(), "--timeout=500");
    EXPECT_TRUE(!broker2->isConnected());
    broker->disconnect();
    helics::cleanupHelicsLibrary();
}

/** test broker recovery*/
TEST_P(network_error_tests, test_broker_recovery)
{
    auto broker = AddBroker(GetParam(), "");
    ASSERT_TRUE(broker->isConnected());
    [[maybe_unused]] auto disconnectFuture = std::async(std::launch::async, [&broker]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(1400));
        broker->disconnect();
    });
    auto broker2 = AddBroker(GetParam(), " --timeout=2500");
    EXPECT_TRUE(!broker->isConnected());
    EXPECT_TRUE(broker2->isConnected());
    broker2->disconnect();
    helics::cleanupHelicsLibrary();
}

INSTANTIATE_TEST_SUITE_P(error_tests, network_error_tests, ::testing::ValuesIn(networkCores));

#endif
