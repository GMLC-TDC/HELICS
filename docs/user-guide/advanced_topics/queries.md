# Queries

A query requests information from a federate, core, or broker. Use queries to inspect federation state, configuration, and interfaces. Federates can also register callbacks to answer custom queries.

The following examples query the root broker for its federate map. In both examples, `fed` is an existing federate.

**C++**

```cpp
auto result = fed.query("root", "federate_map");
```

**Python**

```python
import helics as h

query = h.helicsCreateQuery("root", "federate_map")
try:
    result = h.helicsQueryExecute(query, fed)
finally:
    h.helicsQueryFree(query)
```

## Targets

Use a component name or a target keyword. Avoid naming a component after a target keyword because the keyword can take precedence when routing a query.

| Target                   | Description                                                                                 |
| ------------------------ | ------------------------------------------------------------------------------------------- |
| `broker`                 | A federate or core's parent broker, or the calling broker itself.                           |
| `root`, `federation`     | The root broker.                                                                            |
| `rootbroker`             | An alias for `root` when querying through the broker API.                                   |
| `parent`                 | The parent broker of a core or a non-root broker. A federate's query goes through its core. |
| `core`                   | The calling federate's core, or the calling core itself.                                    |
| `federate`               | The calling federate, or the first local federate when querying through a core.             |
| `global`, `global_value` | A global value stored at the root broker. See [Global values](#global-values).              |
| Component name           | A named federate, core, or broker.                                                          |

## Query String

<!-- The query.documented_queries system test checks the names and response types in these tables. -->

The query string selects the data to retrieve. The tables show the JSON types of successful built-in replies. A slash separates alternative types. Custom callbacks can return arbitrary text. The `global_value` target and the legacy remote `subscriptions` reply also have formats described below.

`HELICS_SEQUENCING_MODE_FAST` sends queries on the priority path. `HELICS_SEQUENCING_MODE_ORDERED` uses the normal message ordering path. For example, use ordered mode when a query needs to observe the effect of earlier messages on that path. `global_flush` uses ordered queries from the target to its descendants. Specify ordered mode on the original call if it must also be ordered on its way to the target.

Use `queries` or its alias `available_queries` to discover the standard queries advertised by a component. The advertised list can omit supported queries, aliases, and custom callbacks.

### Federate Queries

| Query                    | Returns     | Description                                                                         |
| ------------------------ | ----------- | ----------------------------------------------------------------------------------- |
| `name`                   | string      | Federate name.                                                                      |
| `exists`                 | boolean     | Whether the federate exists.                                                        |
| `isinit`                 | boolean     | Whether the federate has signaled readiness to initialize.                          |
| `state`                  | string      | Current federate state.                                                             |
| `current_state`          | object      | State, interface counts, and granted time.                                          |
| `global_state`           | object      | Federate state and identifying attributes.                                          |
| `publications`           | array       | Publication names.                                                                  |
| `publication_details`    | object      | Publication metadata.                                                               |
| `inputs`                 | array       | Named inputs.                                                                       |
| `input_details`          | object      | Input metadata.                                                                     |
| `endpoints`              | array       | Endpoint names.                                                                     |
| `endpoint_details`       | object      | Endpoint metadata.                                                                  |
| `interface_details`      | object/null | Combined interface metadata, or `null` when the federate has no interfaces.         |
| `interfaces`             | object      | Interface configuration.                                                            |
| `filtered_endpoints`     | object      | Endpoint filters as known by the federate's core.                                   |
| `dependencies`           | array       | IDs of dependencies.                                                                |
| `dependents`             | array       | IDs of dependents.                                                                  |
| `current_time`           | object      | Time coordinator status for the federate.                                           |
| `global_time`            | object      | Granted time, allowed send time, and identifying attributes.                        |
| `global_status`          | object      | The same federate time information as `global_time`.                                |
| `global_time_debugging`  | object      | Detailed time coordinator and federate state.                                       |
| `global_flush`           | object      | Flush acknowledgement.                                                              |
| `dependency_graph`       | object      | Dependencies and dependents of the federate.                                        |
| `data_flow_graph`        | object      | Data connections for the federate.                                                  |
| `config`                 | object      | Federate configuration, interfaces, and tags.                                       |
| `timeconfig`             | object      | Time and federate configuration.                                                    |
| `unconnected_interfaces` | object      | Unconnected interfaces and any potential interfaces provided by the query callback. |
| `queries`                | array       | Advertised query names.                                                             |
| `version`                | string      | HELICS library version.                                                             |
| `tags`                   | object      | Tag names and values.                                                               |
| `barriers`               | object      | Current time barriers.                                                              |
| `logs`                   | object      | Buffered log messages.                                                              |

On a local value or combination federate, `subscriptions` returns a JSON array of subscription target names. When queried through the core from another component, the same query returns a legacy list of source federate and interface IDs. The C++ helper `helics::queryFederateSubscriptions()` resolves those IDs to publication names.

### Local Federate Queries

Use these queries on the calling federate. The input queries apply to value and combination federates.

| Query                   | Returns | Description                                                           |
| ----------------------- | ------- | --------------------------------------------------------------------- |
| `corename`              | string  | Name of the federate's core.                                          |
| `time`                  | number  | Current granted simulation time.                                      |
| `subscriptions`         | array   | Subscription target names on the local value or combination federate. |
| `updated_input_indices` | array   | Zero-based indices of updated inputs.                                 |
| `updated_input_names`   | array   | Display names of updated inputs.                                      |
| `updates`               | object  | Values of updated inputs.                                             |
| `values`                | object  | Current values of all inputs.                                         |

### Core queries

| Query                    | Returns | Description                                                                              |
| ------------------------ | ------- | ---------------------------------------------------------------------------------------- |
| `name`                   | string  | Core name.                                                                               |
| `identifier`             | string  | Alias for `name`.                                                                        |
| `address`                | string  | Core address.                                                                            |
| `exists`                 | boolean | Whether the core exists.                                                                 |
| `isinit`                 | boolean | Whether the core's federates are ready to initialize.                                    |
| `isconnected`            | boolean | Whether the core is connected.                                                           |
| `publications`           | array   | Publication names known to the core.                                                     |
| `inputs`                 | array   | Named inputs known to the core.                                                          |
| `endpoints`              | array   | Endpoint names known to the core.                                                        |
| `filters`                | array   | Filter names known to the core.                                                          |
| `translators`            | array   | Translator names known to the core.                                                      |
| `publication_details`    | object  | Publication metadata.                                                                    |
| `input_details`          | object  | Input metadata.                                                                          |
| `endpoint_details`       | object  | Endpoint metadata.                                                                       |
| `filter_details`         | object  | Filter metadata.                                                                         |
| `translator_details`     | object  | Translator metadata.                                                                     |
| `interface_details`      | object  | Combined interface metadata.                                                             |
| `interfaces`             | object  | Interface configuration by federate.                                                     |
| `federates`              | array   | Names of the core's federates.                                                           |
| `dependson`              | array   | IDs of dependencies.                                                                     |
| `dependents`             | array   | IDs of dependents.                                                                       |
| `dependencies`           | object  | Dependencies and dependents with identifying attributes.                                 |
| `federate_map`           | object  | Hierarchical map of the core and its federates.                                          |
| `current_time`           | object  | Local time coordinator status, or an empty object when there are no time dependencies.   |
| `global_time`            | object  | Time information from the core and its federates.                                        |
| `global_status`          | object  | Time information used to assemble federation status.                                     |
| `current_state`          | object  | States of the core and its federates as known to the core.                               |
| `global_state`           | object  | States reported by the core and its federates.                                           |
| `dependency_graph`       | object  | Dependencies in the core and its federates.                                              |
| `data_flow_graph`        | object  | Data connections in the core and its federates.                                          |
| `filtered_endpoints`     | object  | Core name and ID with an empty endpoint list. Query a federate for its endpoint filters. |
| `unconnected_interfaces` | object  | Unconnected interfaces reported by federates under the core.                             |
| `barriers`               | object  | Time barriers reported by federates under the core.                                      |
| `queries`                | array   | Advertised query names.                                                                  |
| `version_all`            | object  | Core version and federate identification.                                                |
| `version`                | string  | HELICS library version.                                                                  |
| `counter`                | number  | Change counter used to identify updates to the core's maps.                              |
| `global_time_debugging`  | object  | Detailed timing information from the core and its federates.                             |
| `global_flush`           | object  | Acknowledgement after the core and its descendants process the flush.                    |
| `tags`                   | object  | Tag names and values.                                                                    |
| `logs`                   | object  | Buffered log messages.                                                                   |

### Broker queries

| Query                    | Returns | Description                                                                            |
| ------------------------ | ------- | -------------------------------------------------------------------------------------- |
| `name`                   | string  | Broker name.                                                                           |
| `identifier`             | string  | Alias for `name`.                                                                      |
| `address`                | string  | Broker address.                                                                        |
| `exists`                 | boolean | Whether the broker exists.                                                             |
| `isinit`                 | boolean | Whether the broker has reached its operating state or later.                           |
| `isconnected`            | boolean | Whether the broker is connected.                                                       |
| `publications`           | array   | Publication names known to the broker.                                                 |
| `inputs`                 | array   | Named inputs known to the broker.                                                      |
| `endpoints`              | array   | Endpoint names known to the broker.                                                    |
| `filters`                | array   | Filter names known to the broker.                                                      |
| `translators`            | array   | Translator names known to the broker.                                                  |
| `publication_details`    | object  | Publication metadata.                                                                  |
| `input_details`          | object  | Input metadata.                                                                        |
| `endpoint_details`       | object  | Endpoint metadata.                                                                     |
| `filter_details`         | object  | Filter metadata.                                                                       |
| `translator_details`     | object  | Translator metadata.                                                                   |
| `interface_details`      | object  | Combined interface metadata.                                                           |
| `federates`              | array   | Names of federates known to the broker.                                                |
| `brokers`                | array   | Names of cores and brokers known to the broker.                                        |
| `cores`                  | array   | Names of cores known to the broker.                                                    |
| `subbrokers`             | array   | Names of brokers known to the broker.                                                  |
| `dependson`              | array   | IDs of dependencies.                                                                   |
| `dependents`             | array   | IDs of dependents.                                                                     |
| `dependencies`           | object  | Dependencies and dependents with identifying attributes.                               |
| `barriers`               | object  | Time barriers reported by descendants.                                                 |
| `counts`                 | object  | Counts of brokers, federates, countable federates, and interfaces.                     |
| `summary`                | object  | Summary counts and state for the federation under the broker.                          |
| `config`                 | object  | Broker configuration.                                                                  |
| `current_state`          | object  | Component states as known to the broker.                                               |
| `global_state`           | object  | States reported by the broker and its descendants.                                     |
| `status`                 | object  | Connection status and broker state.                                                    |
| `current_time`           | object  | Local time coordinator status, or an empty object when there are no time dependencies. |
| `global_time`            | object  | Time information from descendants.                                                     |
| `federate_map`           | object  | Hierarchical map of the broker, cores, and federates.                                  |
| `dependency_graph`       | object  | Dependencies among components under the broker.                                        |
| `data_flow_graph`        | object  | Data connections among components under the broker.                                    |
| `unconnected_interfaces` | object  | Unconnected interfaces reported by descendants.                                        |
| `unknown_publications`   | array   | Publication names that inputs or links wait for and no federate has registered.        |
| `queries`                | array   | Advertised query names.                                                                |
| `version_all`            | object  | Version information from the broker and its descendants.                               |
| `version`                | string  | HELICS library version.                                                                |
| `counter`                | number  | Change counter used to identify updates to the broker's maps.                          |
| `logs`                   | object  | Buffered log messages.                                                                 |
| `global_time_debugging`  | object  | Detailed timing information from descendants.                                          |
| `global_flush`           | object  | Acknowledgement after the broker and its descendants process the flush.                |
| `global_status`          | object  | Aggregated time and federation state information.                                      |
| `monitor`                | string  | Name of the federate used as a time monitor, or an empty string if none is configured. |

The `time_monitor` query reports the current time observed from the monitor federate and returns `{}` when no monitor is configured. With an active monitor, the reply can contain an unquoted `federate` name and fail JSON parsing.

On a broker, `unknown_publications/<prefix>` lists only the unknown publication names that start with `<prefix>`. A federate that registers its publications on demand can ask the root for `unknown_publications/<federate name>/` in an iterative initializing step and register what it gets before the root grants initializing mode. A reconnectable publication whose federate has left is listed as unknown while an input waits for it, so a reentrant federate gets it when it rejoins.

### Global values

Use the global's name as the query string. The `global` target returns an object with `name` and `value` fields. The `global_value` target returns the stored value as raw text. For either target, `list` lists global names and `all` returns an object mapping names to values when there is no global with that name.

## Usage Notes

Synchronous query calls block until they receive a reply. Query calls do not themselves request or grant simulation time. Use the asynchronous API if the caller needs to continue working while the reply is pending.

`current_state` uses state already held by the target. `global_state` asks the target's descendants for their current state. Aggregating queries can take longer when run on the root broker because they cover the entire federation.

On a federate or a core, `tag/<name>` returns the tag value as a JSON string, or an empty JSON string if the tag is missing. A bare federate tag name is only used when no built-in query or callback handles that name.

The `logs` query returns log entries when the component's log buffer is enabled. A local core or broker can also read its own buffered logs after it disconnects.

### Application API

The [C++ federate API](https://docs.helics.org/en/latest/doxygen/classhelics_1_1Federate.html) provides a query overload that omits the target and queries the local federate. The `queryAsync()` overloads return a `QueryId`. Use `isQueryCompleted()` to poll and `queryComplete()` to retrieve the reply.

The [query utility functions](https://docs.helics.org/en/latest/doxygen/queryFunctions_8hpp.html) split list responses and wait for a federate to join or initialize.

### C API and language bindings

In the [C API](../../references/api-reference/C_API.md#query), create a query with `helicsCreateQuery(target, query)`. Update it with `helicsQuerySetTarget()` and `helicsQuerySetQueryString()`. Use `helicsQuerySetOrdering()` to select a sequencing mode.

Run the query with `helicsQueryExecute()`, `helicsQueryCoreExecute()`, or `helicsQueryBrokerExecute()`. To run a query asynchronously through a federate, use `helicsQueryExecuteAsync()` and retrieve the reply with `helicsQueryExecuteComplete()`. An empty target uses the local component. Free the query with `helicsQueryFree()` after use.

## Error Handling

An unrecognized or unanswerable built-in query normally returns an error object. For example, a missing target can return the following reply.

```json
{
  "error": {
    "code": 404,
    "message": "target not found"
  }
}
```

The codes follow HTTP status conventions where applicable. For an `exists` query, a missing component returns `false`.

## Timeouts

The default query timeout is 15 seconds. Set `--querytimeout` on a core or broker to change it, for example `--querytimeout=2s`. The timeout uses milliseconds when no unit is specified. A timed-out query returns a JSON error object with code `504`.

## Example

See the [dynamic configuration example](../examples/advanced_examples/advanced_query.md) and its [source code](https://github.com/GMLC-TDC/HELICS-Examples/tree/main/user_guide_examples/advanced/advanced_message_comm/query).
