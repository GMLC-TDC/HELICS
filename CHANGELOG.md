# Changelog

All notable changes to this project after the 3.0.0 release will be documented in this file
The changelog for HELICS 1.X and 2.X can be found [here](./docs/HELICS2_CHANGELOG.md)

The format is based on [Keep a Changelog](http://keepachangelog.com/en/1.0.0/).
This project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

A note on future revisions.
Everything within a major version number should be code compatible (with the exception of experimental interfaces). The most notable example of an experimental interface is the support for multiple source inputs. The APIs to deal with this will change in future minor releases. Everything within a single minor release should be network compatible with other federates on the same minor release number. Compatibility across minor release numbers may be possible in some situations but we are not going to guarantee this as those components are subject to performance improvements and may need to be modified at some point. Patch releases will be limited to bug fixes and other improvements not impacting the public API or network compatibility. Check the [Public API](./docs/Public_API.md) for details on what is included and excluded from the public API and version stability.

## Unreleased

### Added

- Added the broker option `--disconnect_on_lost_connection`. A broker with it handles any lost connection to a core or broker as a disconnect of the federates behind it, reentrant or not, and sends their time disconnects so the rest of the federation keeps running. A root with the option asks a subbroker to do the same.
- `CoreFactory::FindOrCreate` takes an optional `bool*` that is set to whether the call created the core or found an existing one.
- Added the `unknown_publications` broker query: the names of publications that inputs or links wait for and that no federate has registered. `unknown_publications/<prefix>` lists only the names starting with `<prefix>`, so a federate can ask for its own, for example `unknown_publications/fed1/`, and register them in an iterative initializing step before the root's initialization grant. The query is answered from a sorted list, so its cost depends on the names it returns, not on every unknown name in the federation.

### Changed

- Replaced the bundled toml11 parser with toml++ for TOML configuration files and strings.
- The C shared library now always includes the full HELICS apps API, including `helicsAppFree` and `helicsAppDestroy` in shared-library-only packages used by matHELICS. Set `HELICS_BUILD_APP_EXECUTABLES=OFF` to omit the standalone tools.
- A broker that loses a core or broker to a communication timeout now handles the loss as a disconnect, not an error that ends the federation, when every active federate behind it is reentrant or when it is a core with no live federate. For reentrant federates it sends their time disconnects, so the federates that depend on them do not wait for the rejoin. Under a subbroker the root passes the loss down to the broker the connection is registered with, which decides; a subbroker from an earlier release passes it back up and the root errors the federation as before. The new `CMD_CONNECTION_ERROR` exchange between brokers makes this a network-protocol change.
- The interface generation workflow now regenerates the C API reference and Doxygen function index from the public C headers.

### Fixed

- Fixed an intermittent TCPSS core registration timeout caused by route creation overtaking the incoming socket's connection information.
- Fixed a build-order error when compiling against the C++ shared library with Ninja.
- Migrated MSYS2 CI and installation instructions to UCRT64 after the legacy MINGW64 packages began to disappear. CI checks both MinGW Makefiles with bundled ZeroMQ and MSYS Makefiles with packaged ZeroMQ.
- Fixed bundled ZeroMQ builds with modern MinGW toolchains by defaulting to the Windows epoll implementation required for IPC support.
- Fixed a strict-aliasing warning in the Windows system-version lookup.
- Fixed a timing deadlock when a federate receives both values and delayed messages across cores (#2524).
- Fixed an intermittent time-grant deadlock when a federate uses `wait_for_current_time_update` and its broker receives a stale event-time bound.
- Corrected query names, response types, and usage examples in the query guide. A system test now checks the guide against a running federation.
- Federate TOML configuration files now support `[core]` and `[broker]` sections, matching JSON configuration files.
- Callback federates now honor the `stop_time` configured at creation.
- Fixed an intermittent broker crash when an endpoint registered after a filter targeting it had closed. Closing an interface now clears its pending and reconnectable target requests.
- Fixed data races when a federate is queried from a thread other than the one running it. The `subscriptions` query released the federate's processing lock while the federate could still be using it, and federate interface queries such as `inputs` and `publications` read the core's internal handle table from outside the core thread.
- Fixed realtime pacing for a federate that joins a dynamic federation late, including a reentrant federate that rejoins. The wall clock was anchored to time 0, so the first grant after entering executing mode at time T waited about T seconds and the federate then ran T seconds behind the rest of the federation. The clock is now anchored to the time granted on entering executing mode. A federate entering at time 0 is unaffected. Setting `rt_lead` to the entry time is no longer needed as a workaround.
- Fixed a federate that joins a running dynamic federation through a broker waiting forever to enter executing mode, or entering at a time before zero, and a lone federate running ahead of a late joiner's first message. A `--dynamic` root broker now stays in the time chain when the federation has a single member, so grants in such a federation take one more hop through the root.
- Fixed per-subscription flags and options in JSON and TOML interface configurations, such as `"reconnectable": true`, not reaching the broker. The subscription key was added as a target before its options were applied, so a reconnectable subscription was never reconnected to a reentrant publisher that rejoined.
- Fixed a message for a ZMQ route that could not be connected, for example after the broker ran out of file descriptors, passing back and forth between a broker and its parent. A route that fails to connect is now remembered until it is removed, and messages for it are dropped with a warning; a core behind such a route stops getting messages, so the warning is the place to look.
- Fixed a ZMQ broker or core that sends to a peer that stopped reading, such as a host that was powered off without closing the connection, blocking all of its sending once the queue for that peer was full. Its messages to every other connection then stopped as well, so the federates below a subbroker that lost its parent this way never got the error. The outgoing ZMQ sockets now have no send limit.
- Fixed messages for a federate that had left from under a subbroker together with its core circling between the subbroker and the root until the federate came back, with both brokers busy passing them. A broker now drops a message for a federate it has marked disconnected, or, if it is a subbroker that has told its parent the federate left, passes it up so the root can drop it or route it to where the federate has registered again.
- Fixed federates that depend on a federate whose core was lost after another member of the federation had left cleanly waiting for it for ever. The broker took the loss as a disconnect but sent no time disconnect for the federates of that core; it now disconnects those that are not reentrant, as `--disconnect_on_lost_connection` does.
- Fixed a broker waiting for ever before init for a core that registered and then stopped answering, for example one whose process died or that never got the broker's answer and was replaced by a new core. Brokers now check their connections before init as well; a lost core that holds no federate is dropped and the init goes ahead without it, and one that holds a federate errors the federation as after init.
- Fixed a broker with steady traffic, for example realtime federates granting every period, never running its ping and timeout checks, so a core that was killed was never detected, and a root broker that had lost one connection no longer checking the others. Brokers now start a connection check once per timeout period while busy; cores are unchanged.
- Fixed a core with steady traffic of its own, for example a realtime federate that publishes every period, never noticing that its broker was gone, so the federate kept running alone after the root broker was killed or its host went away. Cores now check their broker on schedule while busy, as brokers do.
- Fixed a reentrant federate whose process died and that starts again on a new core before the broker noticed the old core is gone: the rejoin failed with "Duplicate Publication names", and the later loss of the old core errored the federation. The broker now holds such a registration and pings the old core; it registers the federate once the old core is found lost (within one timeout period) or its old instance has disconnected, and refuses it as a duplicate name if the old core answers.
- Fixed a late disconnect of a reentrant federate's earlier registration marking its new registration disconnected at the root. The root numbers each registration of a federate, sends the number in the federate acknowledgement (`CMD_FED_ACK`), and ignores a `CMD_DISCONNECT_FED` that carries the number of an earlier one; older peers send 0, which is handled as before.
- Fixed a core made by a federate staying registered with its broker, with nothing to run, after the broker refused that federate (for example because its name was taken). The core now disconnects before the registration failure is thrown. A core the program or another federate created stays connected, and a federate refused on it no longer holds up the initialization of another federate registered on that core or counts toward the core's minimum federate count.
- Fixed a refused core or broker disconnecting the first core or broker registered with an operating root broker, and every federate below it. A core or broker that was refused never gets an id, and its final disconnect carried id 0, which the root read as the index of its first broker.
- Fixed a realtime federate that fell behind the clock, for example after its process was paused, never working off its queue again. While it was behind, each step was force granted at once, and the force grant reached the federate ahead of its own time request, which goes through the core. The late request then answered the next call, so requests and queries piled up and every `global_time` query took several seconds for the rest of the run. The force grant now goes through the core after the request, and a force grant left over from a request that was granted without it is dropped.
- Fixed a core crashing when it got the answers to a `global_time` or other map query sent to it by name while one of its federates was in a time request. It answered `#wait` right away and then built the answer with no one to send it to. It now sends the full answer once its federates reply.
- Fixed messages for a core that had left a subbroker, such as a reply still on its way to it, circling between the subbroker and the root.
- Fixed a federate under a subbroker not failing when the subbroker found a registration error in it, such as a duplicate publication between two federates under that subbroker. The federate entered initializing mode with no error and its interface was missing from the federation. A federate now takes a registration error sent to it by any broker as its own; other errors from brokers other than the root or its parent are handled as before.
- Fixed a federate that joins a running dynamic federation through a subbroker started after the federation entered executing mode never returning from `enterExecutingMode`. The subbroker now takes the dynamic join grant addressed to it as its own.
- Fixed an error that the root broker addressed to one federate under a subbroker, such as a duplicate publication found at the root, putting the subbroker and every other federate under it in an error state. The subbroker now routes such an error on to the federate, as a core connected directly to the root does. A subbroker with `--terminate_on_error` still escalates it.
- Fixed reentrant federates under a subbroker not being able to come back under the same name: after a clean leave, a lost core, or a rejoin through the root or the same subbroker. Subbrokers now tell the root about every reentrant federate they mark disconnected, the root tells a subbroker when it drops a core below it (`CMD_DISCONNECT_CORE`/`CMD_DISCONNECT_BROKER` sent down), routes are updated for a rejoined federate, a re-registration through another connection is only accepted once the old instance is known to be gone (otherwise it is refused as a duplicate name), and a dynamic subbroker stays up after it loses its only core.
- Fixed a dynamic subbroker leaving after it had dropped a core whose process was only stopped: when the core ran again and sent its own disconnect, the subbroker took it as the last connection leaving and disconnected, so a reentrant federate could no longer rejoin through it. A dynamic subbroker now ignores a disconnect from a core or broker it has already dropped.
- Fixed a subbroker that lost its connection to its parent never finishing: it stopped in an error state without completing its disconnect, so `waitForDisconnect` never returned and `helics_broker` (with or without `--autorestart`) never exited or started again. A broker in that state now completes its disconnect.
- Fixed two brokers passing messages for a dropped federate between them for good, both at full CPU: when the stopped core of a dropped federate ran again, the federate's late error set it back from disconnected to an error state, so messages for it were no longer dropped. Brokers now ignore a local error from a federate or core they have already dropped.
- Fixed a subbroker started again under its name, as `helics_broker --autorestart` does after the subbroker lost its parent, never getting back into the federation: the root still held the dropped subbroker under that name and refused the new one as a duplicate, so the federates under it could not rejoin. The root now lets a broker registering directly with it take the place, and the id, of a broker of the same name it has dropped.
- Fixed a subbroker restarted after a lost connection, taking the place of the one the root dropped in a running dynamic federation, holding its federates back until it reached the minimum counts it was started with (`-f`, `--minbrokers` and the like), when fewer federates come back than at the start. The root now marks its registration answer to such a replacement, and the replacement drops its start counts. A new broker that joins a running dynamic federation keeps its counts.
- Fixed `helics_broker --autorestart` starting the second and later brokers without the `--name` and `--coretype` it was given, so they came back under a generated name and the default core type.
- Fixed a reentrant federate that registers its publications on demand not finding the ones it should register when it rejoins. A reconnectable input keeps waiting for a publication whose federate has left, but the root did not list it as unknown. The root's `unconnected_interfaces` and `unknown_publications` queries now list such a publication while the input's federate is connected.
- Fixed `helics_broker --autorestart` with `--logfile` writing nothing to the file after the first restart ("logger with name ... already exists"): the broker that ended still held its logger. The program now destroys the ended broker before it starts the next one.
- Fixed a federate that finalizes while the federation ends in an error waiting in `finalize` forever. It had started to disconnect, so it ignored the error, and its core could stop without acknowledging the disconnect. A core now acknowledges the disconnect of every federate that has not finished before it stops.
- Fixed time grants that stopped for good or came too early in federations with several endpoint federates. A core or broker trusts the event time of a dependency only if the dependency has answered its current sequence counter. The counter could change without being sent, so no answer matched it. A core or broker also answered its parent before the federates below it had answered, and with many requests the counter could repeat or stay the same, so an old answer was taken for a current one. A core or broker now keeps one counter for its parent and one for its children, and sends a changed counter again where an old answer holds a time back.
- Fixed two or more endpoint federates behind one subbroker being granted past the messages of endpoint federates elsewhere in the federation, because the subbroker never joined the time chain of its parent (#2922). A subbroker with only targeted endpoints below it no longer joins that chain, which kept the federation from entering executing mode.
- Fixed the same stale event-time bound for federates without `wait_for_current_time_update`: a federate whose own time request came back after the last update from its broker could leave the broker with a minDe that was too low, and the federation waited for good.
- Fixed federates that request `HELICS_TIME_MAXTIME` through a core or broker they share waiting for good at the end of the co-simulation. A request for the maximum time from every remaining dependency was taken for an error and not passed on.
- Fixed federates that iterate at the same time waiting for each other for good. If one was granted its iteration before the other had the last update of its broker, the other waited for the next request of the first, which could depend on it. A subbroker also told the federates below it that the root was behind when it was one of them.

## [3.7.1][] - 2026-11-22

This patch adds backpressure for queued value updates, fixes broker initialization and timeout handling, and updates release builds.

### Added

- Added backpressure to limit memory growth from queued future value updates. Receivers report their granted time in advisory or urgent notices to publishers without a declared return publication or endpoint connection. A publisher holds its next time grant when it is at least eight time steps ahead of the reported time for an advisory notice or four for an urgent notice. HELICS uses the configured period or time delta to measure the gap and falls back to recent grants or the pending request when needed. The hold is released when the receiver reports that capacity is restored.

### Changed

- Lowered the default `value_buffer_warning` threshold from 100 MiB to 50 MiB. With the default setting, urgent backpressure begins at 100 MiB and clears below 25 MiB. Set `value_buffer_warning` to `0` to disable both warnings and backpressure.
- Aligned CMake policy support through 4.5 across the main build, standalone builds, and package tests. The minimum CMake version is 3.22.
- Updated bundled Asio to 1.39.0 and fmt to 12.2.1. Windows and Linux release builds use Boost 1.92.0.
- Windows installers and shared libraries now use Visual Studio 2026. The MSVC archives are available as `msvc2022` and `msvc2026`, with `msvc2026` replacing `msvc2019`.

### Fixed

- Fixed a timing stall when federates requested `HELICS_TIME_MAXTIME` while a dependency still reported their last granted time.
- Fixed an initialization stall when a federate joined a core that had already reported itself ready while empty.
- Fixed the broker connection monitor to honor the configured timeout when converting it to milliseconds.
- Fixed Boost discovery on Windows with recent CMake versions, including Boost 1.92 binary packages and header-only installations.
- Fixed standalone test and benchmark configurations so they generate their intended targets.
- Restored Windows and macOS release builds by updating the runner images. The workflow now fails when a build or upload fails or an expected package is missing.
- Fixed a Windows C++ shared app library build failure caused by an incomplete cloning filter type.
- Restricted exports from bundled ZeroMQ and the HELICS C shared library on Linux to their public APIs to prevent statically linked C++ runtime symbols from colliding with other libraries in the same process.
- Hid statically linked C++ runtime symbols in optional Linux C++ shared libraries while preserving their public C++ API exports.

### Removed

- Removed the embedded web server from the macOS installer ahead of its planned removal from HELICS.

## [3.7.0][] - 2026-08-25

Major release with improved broker startup controls, C shared library support for querying broker and core status, and updates to build requirements and third party libraries.

### Fixed

- Fixed several timing and iteration coordination issues, including sequence counter resets, mixed value and message federate iterations, and disconnect handling with the `wait_for_current_time` flag.
- Fixed an incorrect timer index that could lead to sporadic test failures.
- Fixed the C shared library declarations for global input registration functions to return `HelicsInput`.
- Fixed `helicsGetDataType` to recognize the `raw`, `map`, and `custom` type aliases.
- Fixed Cygwin build configuration issues.

### Changed

- C++20 is now the minimum required C++ standard.
- Updated the minimum Boost build requirement to 1.83.
- Updated the handling of `HELICS_TIME_MAXTIME`, `HELICS_TIME_BIGTIME`, and simulation termination times.
- Updated third party libraries, including Asio, CLI11, fmt, spdlog, toml, units, ZeroMQ, and GoogleTest.
- Updated build and CI support, including builds with CMake 4.2, Boost 1.92, and C++26.

### Added

- Added `--local_federates`, `--local_subbrokers`, and `--required_federates` broker options to control when a federation may enter initialization mode.
- Added C shared library functions to check whether a broker is a root broker or whether a broker or core can accept new federates.
- Added `HELICS_PROPERTY_INT_VALUE_BUFFER_WARNING` and the `--value_buffer_warning` federate option to report when queued value buffers exceed a configurable threshold.
- Added distinct maximum-time and termination-time constants to the C shared library API.
- Added `[[nodiscard]]` annotations to C++98 interface methods where their return values should be used.

## [3.6.1][] - 2025-02-21

Minor release with updates for connector to allow targets and updates to the command line operations for the helics apps

### Fixed

- Fixed issue with apps with positional arguments on the command line, which interacted poorly in some cases with the config file used in Federate definition
- Automatic linking with lib atomic for required systems

### Changed

- clone app now uses initialization iteration to resolve some timing issues
- Updated third party libraries (toml, fmt, spdlog, benchmark, googletest)
- Updated copyright dates to 2025
- Updated code to work with Boost 1.87

### Added

- Added ability for the connector operations to handle targets specified in potential interfaces
- Added check for exported symbols list on macos to improve portability

## [3.6.0][] - 2024-12-09

Major release including app support in the C library, bug fixes, and an update to the minimum build requirement for HELICS moving to a default of C++20. The 3.7 release will make C++20 the minimum compile standard. This release also changes out the json interpreter to use nlohmann::json instead of json_cpp.

### Fixed

- Fixed issue with maximum message size for the ZMQ and ZMQ_SS core types. Now block sizes up to 4 GB are supported on these core types (subject to memory limitations). This change is not backwards compatible in that previous versions will still not work with these sizes but it will still be recognized and perform equivalent or better then previously on older versions of HELICS. To support these sizes all federates must be updated to HELICS 3.6 and higher.
- Fixed release builder to use new minimum build standards
- Fixed issue where in certain cases the potential interfaces were not getting established and used by the connector
- Fixes for sanitizer builds and other clang-tidy and compiler warnings

### Changed

- Test with Boost 1.86 and CMake 3.31
- Changed default C++ standard to C++20. Eventual 3.7 release will make this a minimum.
- Minimum build requirements changed to:
  - GCC 11
  - Clang 15
  - CMake 3.22
  - MSVC 16.10
  - XCode 14
  - Boost 1.73
- Updated third party libraries (toml, asio, fmt, spdlog, units)
- Replaced usage of json_cpp with nlohmann::json

### Added

- Added C shared library interface to the helics app library
- Added ability to send files directly to brokers and cores for configuration
- Added a global sync disconnect so all federates stay active until the federation is completed

### Removed

- Removed Octave interface build from the HELICS repo; Octave is now supported via matHELICS
- Removed dependency on Boost.ScopeExit in the MPI core

## [3.5.3][] - 2024-07-08

Patch release with fixes for potential interface definitions and some compiler warnings

### Fixed

- Fixed some compiler warnings on the connector

### Added

- Added support for "potential_interface_templates" object in json configuration
- Added support for arrays of tags
- Added support for "fields" object in potential interface template definitions

## [3.5.2][] - 2024-04-08

Patch release with fixes for certain compiler builds, a fix to the test core leading to some sporadic test failures, and fixing a discrepancy in the handing of config files with the helics_apps.

### Fixed

- Fixed an issue with the test core leading to sporadic failures in the test suite with the connector
- Fixed compile issues on some versions of clang
- Fixed some warnings on certain builds using sanitizers
- Fixed a discrepancy in the handing of config files with the helics_apps library
- Fixed several clang tidy issues and code cleanup

### Added

- Added an `--error_on_unmatched` flag to the broker for it to error if there are any unmatched requested connectors
- Support for a broker section in config files and subcommand in the command line parsing

## [3.5.1][] - 2024-03-19

Patch release including beta version of reentrant federates and support for "potential_interfaces" section in config files and automatic handling of potential interface generation in the federate class for operation with the connector app.

### Fixed

- Fixed an issue related to disconnection of federates with endpoints while still executing, that could potentially have resulted in an infinite loop
- Fixed an issue with aliases potentially causing a seg fault or memory condition, now aliases have reciprocity so order in the given alias call doesn't matter

### Changed

- Updated 3rd party libraries including cli11, fmt, spdlog, and asio

### Added

- Automatic handling of potential interface sequence from Federate class
- Support for potential_interface templates
- Support for reentrant federates: federates with the same name that can come and go, and support for reconnecting interfaces to the reentrant federate
- Support for a "helics" section in the configuration json files

## [3.5.0][] - 2024-02-05

Major release including connector app capability, a refresh of the of the dataBuffer interface, and other bug fixes

### Fixed

- Fixed some issues regarding config files in the apps, where the config file was not being handled consistently
- Fixed a few more sporadically failing testing cases and a rare bug in the use of `wait_for_current_time` flag when entering executing mode
- Fixed a memory growth issue related to find operations in the C interface
- Resolved some issues with the threadSanitizer and other sporadic failures in the test cases

### Changed

- Test with Boost 1.84 and CMake 3.28
- Large refactor of the dataBufferAPI, this is now considered stable, all dataBuffer related methods now start with helicsDataBuffer for consistency with other API methods and the XXXToBytes methods are changed to FillFromXXXX to be more consistent with other API's
- Update 3rd party libraries
- Update copyright to 2024
- Autobuild ZMQ now set to 4.3.5

### Added

- Added Connector app to enable automated connections of the federates via a set of matching rules, and allow optional interface generation via a query/command
- Added helics::systemInfo() to the C++ shared library
- Added ability to generate translators from config files
- Added API's to get and send dataBuffers from publications/inputs/endpoints

### Deprecated

- Nearly all methods that use `Subscription` in the name have been deprecated in favor of an equivalent version for `Input` to reduce confusion of use of subscription objects (which are just Input objects); these are all 1:1 mappings
  - `getSubscription(string target)` -> `getInputByTarget(string target)`
  - `getSubscription(int index)` -> `getInput(int index)`
  - `helicsSubscriptionGetTarget(inp)` -> `helicsInputGetTarget(inp)`
  - `helicsFederateGetSubscription(fed, string target)`->`helicsFederateGetInputByTarget(fed,string target)`

## [3.4.0][] - 2023-01-19

Major release including full dynamic federation capability and wildcard based matching for interface connections.

### Fixed

- Updated some out of date docker images to build automatically and fix some issues preventing the use of `-flto` option
- Fixed a few more sporadically failing testing cases and a rare bug in the use of `wait_for_current_time` flag when entering executing mode

### Changed

- Test with Boost 1.81 and CMake 3.25
- Update the units library
- Update Spdlog library
- Update to release 2.3 of CLI11
- Split the application API tests in a set of 4 smaller tests to reduce test runtime and ease maintenance.
- Update copyright to 2023

### Added

- Added the capability to link interfaces through a regex expression. `"REGEX: <regex>"` this format of string can be used in any place interface names can be used. This will not work on targets linked after initialization mode at present though this is expected to be relaxed in the future. Also if both sides are specified as strings at least one of them must be an actual name.
- Added fully dynamic federation capability. Federates may be added dynamically if `--dynamic` flag is set on the root broker. Dynamic publications and endpoints are enabled by default but can be disabled.
- Added automated workflow for generating release task checklist on version release
- Added dependabot configuration for updating github-actions workflow dependencies
- Added documentation on using encrypted communication in HELICS
- Added support for using environment variables for enabling encryption instead of command line arguments for federates

### Deprecated

- Nearly all methods that use `Subscription` in the name have been deprecated in favor of an equivalent version for `Input` to reduce confusion of use of subscription objects (which are just Input objects); these are all 1:1 mappings
  - `getSubscription(string target)` -> `getInputByTarget(string target)`
  - `getSubscription(int index)` -> `getInput(int index)`
  - `helicsSubscriptionGetTarget(inp)` -> `helicsInputGetTarget(inp)`
  - `helicsFederateGetSubscription(fed, string target)`->`helicsFederateGetInputByTarget(fed,string target)`

## [3.3.2][] - 2022-12-02

Patch release to fix some testing issues and add some network probing capabilities and remote terminal connections.

### Fixed

- Fixed a few sporadically failing CI tests

### Changed

- Update containers library
- Update the units library
- Split the application API tests in a set of 4 smaller tests to reduce test runtime and ease maintenance.

### Added

- Added a remote terminal capability to link with a remote Broker server running a rest API.
- Added ARM based Circle CI test.
- Added a probe app for testing some networking situations and connections.
- Added tests for the tcp federate under various conditions.

## [3.3.1][] - 2022-10-21

Patch release to fix some issues with using HELICS as a subproject, and fix a few bugs related to time barriers, and a few other timing issues.

### Fixed

- Fixed an issue where broker based time barriers were not propagating to new federates.
- Fix the code coverage build system.
- Fixed a potential race condition with callback federates if the callback operations are modified during cosimulation.
- Fixed timing synchronization issue with global time coordinator.

### Changed

- Cleaned up usage of HELICS in external subprojects and adding some cleanup features, also cleanup the CMake usage to divide some operations into included files to simplify the main CMakeLists.txt
- Changed the default behavior for profiler output files to create a new file instead of appending. Use `--profiler_append=<file>` to maintain the old behavior.

### Added

- Added single thread federate support which includes a federate optimized for use in a single thread.(Corresponding single thread core will come in next release).
- Added support for initialization iteration to allow federates to specify ready and then return to the created mode to do additional initialization potentially with information from other federates.
- Added flag to disable remote termination commands.
- Added C API function calls for alias operations.
- Added read only property HELICS_PROPERTY_INT_ITERATION_COUNT to get the current iteration count for a federate.

### Removed

- Removed an unused and unexposed method in the Core API to retrieve the current iteration count, use HELICS_PROPERTY_INT_ITERATION_COUNT with getProperty to retrieve the same data.

## [3.3.0][] - 2022-09-15

Minimum build requirements updated to CMake 3.11, Visual Studio 2019, XCode 11.0, GCC 8.1, Clang 7.0.
The major new features include a callback federate, and aliases to allow interfaces to have multiple string names.
The release also includes several bug fixes related to timing and iteration.

### Fixed

- Fixed an issue with using very large iteration counts
- Fixed some potential memory leaks in the test set
- Fixed an issue created by the long name tests with the release generation
- Fixed an issue with mismatching key names for publishers
- Removed additional use of std::async in the tests which was causing sporadic failures in the test execution
- Fixed an issue that could occur when switching between NO_ITERATIONS and ITERATE_IF_NEEDED resulting in deadlock
- Fixed an issue that resulted in a timeout disconnect potentially not working properly
- Fixed the command interface API in the C++98 interface
- Fixed issue with potential out of order messages when using interruptions, MAX_TIME, and endpoint communications

### Changed

- Additional use of `std::string_view` in internal callbacks and network operations
- cleaned up use of internal flags and separated them by category
- Updated the docker images used in CI tests for no_zmq and octave tests
- Updated Utilities, Units, ASIO, fmtlib, gtest to latest versions
- Refactored endpoint management code for consistency with other interfaces
- The HELICS_DATA_TYPE_CHAR is now a member of the enumeration vs a standalone definition there is no change in operation but the numerical value is now different
- The change detection on inputs/publication now can work individually for each interface
- The default webserver ports, now uses 43542(Http) and 43543(Websocket). This is to not conflict by default if both are used and to accommodate other servics that might be running on the same system.
- The REST API now returns a structure on successful broker creation
- The helics_broker executable now has the same command line arguments for the webserver as the broker_server

### Added

- Custom Translator functionality in the C API
- Added an asynchronous time coordinator which could be used for testing, or if all federates are driven by real time mode, or if internal synchronization is not required.
- Added alias operations to allow interfaces to have multiple names
- Added CORS access control options to the web server
- Added a HELICS_STATE_UNKNOWN as a potential return value used when the federate does not exist
- A time gate to the publications and input to restrict publications to a certain period
- Added encryption related options to vcpkg
- Tested support for Boost 1.80 and CMake 3.24
- Added a [command](https://docs.helics.org/en/latest/user-guide/advanced_topics/commandInterface.html) interface to set/clear time barriers
- Added a [Query](https://docs.helics.org/en/latest/user-guide/advanced_topics/queries.html) to retrieve current time barriers
- Added an index group property to manipulate the internal id which could have an impact on some unusual cases of ordering and remove a potential source of randomness in the final results of a co-simulation
- Added a [callback Federate](https://docs.helics.org/en/latest/user-guide/advanced_topics/CallbackFederate.html) capability which allows a large number of callback based federates to execute on a single core without direct user calls
- Added some additional [callbacks](https://docs.helics.org/en/latest/user-guide/advanced_topics/callbacks.html) for federates
- Added flags on the webserver to allow much easier configuration to external network interfaces

### Removed

- ghc::filesystem, since all minimum compilers have support for std::filesystem available.
- Removed Travis CI related configuration and documentation

## [3.2.1][] - 2022-06-16

The Matlab interface to HELICS has been moved to [matHELICS](https://www.github.com/GMLC-TDC/matHELICS), the C++ interface now uses `std::string_view` in nearly all places, and the translator C API, and the dataBuffer API to the C interface were fleshed out a bit more and will be finalized in the 3.3 release. Subsequent releases will change the minimum compiler requirements to build HELICS to Visual Studio 2019, GCC 8.0, Clang 7, Xcode 11.0, and CMake 3.11.

### Fixed

- A bug related to iterations and the `wait_for_current_time` flag in which a deadlock may occur if the flag were set and another federate was requesting iterations at time zero.
- A bug which could cause a deadlock if a very large number of iterations occurred
- A naming bug in the creation of globalInput objects through the C API.
- Fixed some potential race conditions in the Webserver
- Fixed some race conditions and potential segmentation faults when running the C shared library tests
- Fix some tests that were failing when executed without ZMQ support.
- Fix the symbol visibility on Linux systems to reduce the number of visible symbols in the C shared library
- Fix an issue with very long file names when used for configuration
- Fix a race condition and deadlock potential in the log buffer tests.
- Fix a Typo in `HELICS_DEPRECATED` use.

### Changed

- Docker images were updated to be based on Ubuntu 22.04.
- All string interfaces in the C++ interface were altered to use `std::string_view` instead of `const std::string &` this corresponds with updates in some third party libraries to better take advantage of the capabilities of std::string_view. The exception to this is strings which reference file names or file contents. These have been left as std::string to match up with iostreams and other file interfaces.
- Updated the Google test version in use.
- Change the symbol visibility for mac systems to be explicitly limited to the HELICS related operations.
- Changed the signal abort code to match standard SIGINT codes
- Some enumerations used inside the CoreLibrary were updated to better match the Style Guide
- Updated the Circle-CI build tests to use more recent compilers and tweak the tests to be more appropriate to test being executed.
- Update the Units, frozen, asio, filesystem, and spdlog libraries to recent releases.
- Updated support CMake 3.23, Boost 1.79, and Visual Studio 2022.

### Added

- Numerous functions in the C data API to support all HELICS supported types
- `helicsFederateProtect` method to all federates to be recovered by name if all references to the C HelicsFederate object was freed.
- Added a callback method for translators in the C API.
- Added a "--force" option for ZMQ brokers to allow a broker to override an existing broker for the network connection and terminate the existing broker to be replaced by a new one.
- Added additional documentation and examples for using iterations

### Removed

- The `HELICS_BUILD_MATLAB_INTERFACE` has been removed and all HELICS support for Matlab in the future will be through the [matHELICS](https://www.github.com/GMLC-TDC/matHELICS) repository.

## [3.2.0][] - 2022-05-03

Major new features include beta release for Translators, global time coordinator and Data API and the addition of Support for encrypted communication through the TCP and TCP SS core types.
Numerous bug fixes were included related to timing in unusual edge cases.

### Fixed

- Fix some undefined behavior warnings with duplicate named federates.
- Fix a discrepancy in the way subscriptions were processed for config files to better match how they are handled for inputs.
- Fix some accidentally disabled test cases testing different network configurations.
- Fix missing dependency generation when subscribing to publications from Endpoints.
- Fixed a few sporadic failures in the test cases.
- Fixed some issues with iterations particularly in initialization mode.
- Fixed a series of edge cases in timing in unusual communication patterns and configurations mostly related to filters, and more complex iteration schemes.
- Fixed an issue related to missing source code on the release source archive.

### Changed

- Docker images were updated to be based on Ubuntu 21.10.
- Update asio, json_cpp, and units to recent releases.
- Errors in the networking layer are now propagated through the logging system in HELICS for better diagnostics of networking issues.
- Benchmark tests are now built with Visual studio 2022.
- Code coverage tests are now run nightly instead of on develop PR's.
- Refactored how Apps were handling arguments to the federate to resolve some oddities in argument processing.
- Update CLI11 to use release 2.2.
- The callback for a filter to can return a message Object.

### Added

- Added support for openSSL based encryption on the tcp tcpss cores and some tests using that capability.
- Added a callback option which triggers when a federate changes mode.
- Added [Translators](<>) as a beta API, this is not version locked and likely has a few bugs. The API is subject to minor revisions based on user feedback.
- Added Data API to the C interface as a beta. API is subject to further revisions based on user feedback in upcoming releases until 3.3.
- Added support for command operations through the REST API on the webserver.
- Added swagger documentation for the REST API and queries.
- Added a global time coordinator(in Beta) for handling some unusual cases.
- Added additional callbacks in the application API for entry and exit from a timeRequest call.
- Added support for using external FMT and SPDLOG libraries when linking HELICS.
- Added additional documentation for complex networking environments

### Deprecated

- CI tests for visual studio 2017 were deprecated. HELICS still compiles fine on Visual studio 2017. But this is the last release that is specified for. Future releases will not be tested on Visual Studio 2017. HELICS 3.3 will actively change the minimum required to Visual Studio 2019 along with other related minimum compiler updates and requirements

## [3.1.2][] - 2022-01-25

This patch release is primarily to address some build issues on MSYS2, MINGW, and CYGWIN platforms. It also includes some preliminary features for the 3.2 release that were already merged including time monitors, remote logging, and a log buffer.

### Fixed

- Fixed issue building on CYGWIN with the latest FMT library.
- Build issues related to MSYS2 and Mingw in the networking submodule (submodule updated).
- Fixed argument processing issue in the comboFed Example.

### Changed

- Updates to FMT and SPDLOG
- Several documentation updates and cleanup
- Copyright date changed to 2022
- Targeted endpoints now allow all method calls, with the restriction being that the destination must be in the target list otherwise an error is generated. An empty destination in methods that allow destinations will operate identically to calls which do not specify a destination.
- Code cleanup for defining the default port numbers for network core types.

### Added

- A process comms method for federates to instruct HELICS to process messages for a specific amount of wall clock time without granting time or changing state.
- Added a threaded signal handler to deal with some particular issues with killing processes in python and potentially other language interfaces.
- Added a log buffer to brokers/cores/federates to store the latest N messages and retrieve it via a query. See [log buffer](./docs/user-guide/fundamental_topics/logging.md#log-buffer) for more details.
- Added a time monitor object to brokers to use a particular federate as the query time standard for brokers, this does not affect the cosimulation only the logging and queries. See [time monitor](./docs/user-guide/fundamental_topics/logging.md#time-monitor) for more details.
- Added a callback to be executed when the time is updated and before the value or message interface callbacks are executed.
- Added remote logging command to mirror logs from one HELICS object to another. See [remote logging](./docs/user-guide/fundamental_topics/logging.md#remote-logging) for more details.

## [3.1.1][] - 2021-12-14

Primarily a bug fix release to fix a build issue resulting in internal logging messages being disabled for some of the release packages. Also includes a `maxcosimduration` argument for brokers to kill the co-sim after a certain amount of wall clock time.

### Fixed

- CMake issue resulting in internal logging messages being disabled for some builds including some package releases.
- Fixed a few deadlock pathways if the core was killed internally.
- Fixed some timeout issues in the CI builds.
- Fixed a potential race condition when setting the log file after execution has started on helics cores.

### Changed

- CMake version 3.22 tested and used if available.
- The TCP networking components that were not core to HELICS have been moved to a separate repo and linked as a submodule. See [networking](www.github.com/GMLC-TDC/networking).
- Several documentation fixes and updates.
- Moved to using the upstream toml11 repo instead of a custom modified version. Customized modifications have now been merged upstream.

### Added

- '--maxcosimduration' flag added in the broker to specify a max co-sim duration after which the cosimulation will be terminated.
- `helicsGetSystemInfo()` function was added to the API to retrieve HELICS version and system info for debugging and diagnostic purposes.
- Added a threaded signal handler to execute close out operations in a new thread and return control back to the main thread to wait for error signals.
- Added `helicsFederateInfoLoadFromString` to better match C++ API available functions. This loads the federateInfo structure from command line arguments contained in a string.

## [3.1.0][] - 2021-11-25

This release includes some bug fixes and enhancements to HELICS 3 which is now the default. The [migrating 2 to 3](./docs/developer-guide/porting-2-to-3.md) page includes some specific details on migrating from HELICS 2 to 3.

### Fixed

- Fixed an issue with null strings lacking a null termination when retrieved from the C API. This primarily affected the Python and other language API's.
- CMake fix for some older linkers.
- A fix for ASIO aligned_alloc when used with MinGW.
- Fix to IPC core to support Boost 1.77.
- A few issues around the JsonSerialization options for backwards compatibility with HELICS 2, and add some interoperability tests that can be used to check future versions.
- Fix an issue with the timeCoordinator where a large time value was requested and with certain other configuration parameters the time could overflow and cause a deadlock.

### Changed

- precommit-ci now used in the CI chain, pre-commit checks were updated, and a check for python formatting inside the docs was added.
- Update ThirdParty library versions including ASIO, CLI11, toml11, FMT, spdlog, jsoncpp, filesystem.
- Mac binaries are now universal binaries to support ARM based CPU types.
- Update some of the TCP helper classes to better support future encrypted communication efforts.

### Added

- Add the ability to add observer federates which can join a federation after it has started and subscribe to values, or make queries of the federation while in progress.
- Add a configurable grant timeout which will trigger diagnostic action if a federate has been waiting sufficiently long for a time grant.
- A document on the [Type conversion](./docs\developer-guide/typeConversion.md) that HELICS can perform and a series of tests to verify the correct operation of the type conversions.
- Additional missing functions related to linking targeted endpoints from a core, so it can work similar to dataLink methods. These methods were added to Core and Broker applications.
- New benchmark based on the Barabasi-Albert network.

### Deprecated

## [3.0.1][] - 2021-08-26

This release includes some bug fixes and refinements to the build process for HELICS3, as well as general bug fixes and the addition of a compatibility layer making it possible for HELICS 2 federates to interact with a HELICS 3 broker if absolutely required.

### Fixed

- Timing issues using UNINTERUPTIBLE_FLAG and iterations together resulted in incorrect timing
- Some issues with the automated generation of interface files for inclusion in the repository (Java, and Matlab)
- Fixed several broken links in the documentation pages

### Added

- JSON serialization method for HELICS supported data types
- JSON serialization method for HELICS actionMessage to allow some level of backwards compatibility support. The intention is that using the --json flag on a federate will allow full forward compatibility in the future. It is slower but as it is a text stream and it includes a version code, future versions can adapt.
- Profiling capability, see [Profiling](./docs/user-guide/advanced_topics/profiling.md)

## [3.0.0][] - 2021-07-15

HELICS 3.0 is a major update to HELICS. The major features that have been added are the command interface and targeted Endpoints. Internally major changes include updating the minimum compiler to C++17, and updates to internal libraries. The binary serialization protocol was shifted from Cereal to a custom format that embeds the data type so is more suitable to HELICS data types. The initial release is an alpha release for some initial testing.

### Changed

- Data serialization moved to a custom protocol specific to HELICS.
- Minimum build requirements to C++17.
- Minimum boost library for use is 1.67.
- Many of the API functions now use `string_view` instead of `const std::string &`
- The C shared library now comes with only a single header `helics.h` this should be included for all uses of the C shared library
- The name of the C based shared library changed to `libhelics.dll/so`
- The name of the C++ shared library changed to `libhelicscpp.dll/so`
- The name of the apps library changed to `libhelicscpp-apps.dll/so`
- The style of enumerations and structures was changed to match an updated [style guide](./docs/developer-guide/style.md)
- All HELICS specific CMake variables start with `HELICS_`
- The format for log messages now includes a simulation time stamp `[t=xxxx]`
- Log level numerical values have been expanded (multiplied by 3) to allow more gradations in log levels than was previously allowed
- The allowed set of string names has been reduced to avoid confusion and remove duplicate entries
- All queries (except `global_value`) return a valid json string. Errors from queries return a structure with an HTTP error code and message

### Fixed

- All bug fixes included in HELICS 2.X are included in HELICS 3

### Added

- Command interface
- Targeted Endpoints
- Interface Tags
- Federate and Core Tags

### Removed

- Message structure from C API
- Deprecated functions from HELICS 2
- The separate headers for the C shared library are no longer installed. Instead only a single header (`helics.h`) is needed and includes all functions and operations.
- The cereal library is no longer installed or used with HELICS
- The C++ API no longer has generic type support through Cereal.

[3.0.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.0.0
[3.0.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.0.1
[3.1.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.1.0
[3.1.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.1.1
[3.1.2]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.1.2
[3.2.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.2.0
[3.2.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.2.1
[3.3.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.3.0
[3.3.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.3.1
[3.3.2]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.3.2
[3.4.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.4.0
[3.5.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.5.0
[3.5.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.5.1
[3.6.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.6.0
[3.6.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.6.1
[3.7.0]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.7.0
[3.7.1]: https://github.com/GMLC-TDC/HELICS/releases/tag/v3.7.1
