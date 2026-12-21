# modules/logspd — spdlog Logging Module

## Overview

`modules/logspd` (`librapiologspd.so`, logger factory name `spd`) is RAPIO's dynamically loaded logging backend built on [spdlog](https://github.com/gabime/spdlog). Unlike I/O format modules, it is not registered in `<datatype>` inside `rapiosettings.xml`; instead, `base/rLogger.cc` loads `librapiologspd.so` lazily via `createRAPIOLOG`.

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rLogSPD.h/.cc` | `rapio::LogSPD` (`Logger` subclass) exporting `createRAPIOLOG`. Wraps `spdlog::stdout_color_mt` / `stderr_color_mt` under logger name `"RAPIO"` with custom UTC time formatters (`fmtTime`). |
| `CMakeLists.txt` | Always builds `librapiologspd.so`, fetching `gabime/spdlog` via CMake `FetchContent` at `${SPDLOG_GIT_TAG}` (pinned to `v1.16.0` in [cmake/dependencies.cmake](../../cmake/dependencies.cmake)). Forces `POSITION_INDEPENDENT_CODE ON` on `spdlog`. |

---

## Capabilities

- **UTC time tokens**: Registers custom `spdlog::custom_flag_formatter` flags for `%TIME%`, `%TIMEMS%`, and `%TIMEC%` backed by `rapio::Time`.
- **Token pattern translation**: `setTokenPattern()` converts RAPIO's `LogToken` list (timestamp, level, message, file, line, function, thread ID, and ANSI color tokens) into an `spdlog` pattern string.
- **Level mapping**: Maps `LogLevel` (`Trace`, `Debug`, `Info`, `Warn`, `Error`, `Critical`, `Off`) to `spdlog::level::level_enum`.
- **Runtime controls**: Supports periodic background flushing (`setFlushMilliseconds()`) and switching output between `stdout` and `stderr` (`setUseStdErr()`) while preserving the active log level and pattern.

---

## Configuration

Logging options are configured in the `<logging>` section of [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml) (including `flush`, `color`, `helpcolor`, and `pattern`).

---

## Building

- **CMake toggle**: Always built (no `RAPIO_BUILD_*` toggle).
- **Dependencies**: [spdlog](https://github.com/gabime/spdlog) (automatically fetched via CMake `FetchContent` at the tag defined in [cmake/dependencies.cmake](../../cmake/dependencies.cmake)).
