# modules/ioyaml — YAML, JSON & GeoJSON I/O Module

## Overview

`modules/ioyaml` (`librapioyaml.so`, factory names `yaml`, `json`, and `geojson`) is a RAPIO I/O plugin for reading and writing `rapio::PTreeData` structures using the bundled single-header [RapidYAML](https://github.com/biojppm/rapidyaml) library (`rapidyaml.h`). It supports both file/URL I/O and in-memory buffer I/O, and maps sequences to Boost `property_tree` `"item"` nodes for XML interoperability.

- **Auto-detected extensions** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.yaml`, `*.yml`, `*.json`
- **Capabilities**: Read and write (files, URLs via `IOURL::read()`, and buffers via `createDataTypeFromBuffer()` / `encodeDataTypeBuffer()`).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOYAML.h/.cc` | `rapio::IOYAML` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Installs RapidYAML error callbacks that throw C++ exceptions instead of calling `std::abort()`, converts between `ryml::NodeRef` and `boost::property_tree::ptree`, dispatches to `PTreeDataSpecializer`s, and emits YAML or minified/pretty JSON. |
| `rYAMLProbSevere.h/.cc` | `PTreeDataSpecializer` matching payloads whose `"product"` field contains `"ProbSevere"` and downcasting them to `rapio::ProbSevere`. |
| `rapidyaml.h` | Bundled single-header RapidYAML library. |
| `CMakeLists.txt` | Builds `librapioyaml.so` with no external dependencies. |

---

## Reading & Specializer Dispatch

When `IOYAML::createDataType()` parses input into a `PTreeData` object:

1. Queries all registered `PTreeDataSpecializer` instances via `canHandle()` (currently `YAMLProbSevere`) and returns the result of `downcastPTreeDataType()` on a match.
2. Otherwise checks for an explicit `"DataType"` string field and looks up a matching specializer by name.
3. Falls back to returning the generic `PTreeData` object.

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="yaml json geojson" module="librapioyaml.so">
  <output indent="true"/>
</io>
```

| `IOConfig` Key | Default | Description |
| :--- | :--- | :--- |
| `suffix` | `"yaml"` | Selects output format and extension: `"json"` or `"geojson"` emits JSON; anything else emits YAML. |
| `indent` | *(unset; `"true"` in `rapiosettings.xml`)* | When `"true"`, pretty-prints JSON/GeoJSON output with 4-space indentation. |

---

## Building & Testing

- **CMake toggle**: `RAPIO_BUILD_YAML_MODULE` (default `YES`).
- **Dependencies**: None beyond the bundled `rapidyaml.h` header and RAPIO core.
- **Tests**: `tests/rTestIODataType.cc` (`rTestIODataType`) covers:
  - `_IODataType_JSON_RoundTrip`
  - `_IODataType_YAML_RoundTrip`
  - `_IODataType_CrossFormat_Translation`
  - `_IODataType_XML_to_YAML_Translation`

```bash
ctest --test-dir BUILD -R rTestIODataType --output-on-failure
```
