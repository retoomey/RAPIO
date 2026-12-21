# modules/iopython — Python Bridge I/O Module

## Overview

`modules/iopython` (`librapiopython.so`, factory name `python`) is a RAPIO module that passes `DataGrid` metadata and arrays to an external Python script (and copies potentially modified arrays back to C++) using Boost.Interprocess shared memory and Boost.Process.

- **Capabilities**: Write / filter only (`createDataType()` is not implemented).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOPython.h/.cc` | `rapio::IOPython` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Serializes metadata to JSON, copies `FLOAT`/`INT` arrays to POSIX shared memory, invokes Python via `OS::runProcess()`, copies results back, parses stdout tags, and cleans up shared memory objects. |
| `CMakeLists.txt` | Always builds `librapiopython.so` (no `Python.h` link dependency). |

---

## How It Works

1. **Metadata serialization**: Calls `datagrid->createMetadata()`, attaches `RAPIOOutput.filebase = filename`, writes the JSON buffer into shared memory named `<pid>-JSON`.
2. **Array transfer**: Copies each array in `datagrid->getArrays()` (`FLOAT` or `INT`) into shared memory segments named `<pid>-array1`, `<pid>-array2`, ..., `<pid>-arrayN`.
3. **Script execution**: Runs `<python> <scriptname>` via `OS::runProcess()` and captures stdout.
4. **Return path**: Copies array buffers back from shared memory into the `DataGrid`, parses stdout for:
   - `RAPIO_FILE_OUT:<path>` (sets `filename` in `IOConfig`)
   - `RAPIO_FACTORY_OUT:<factory>` (sets `factory` in `IOConfig`)
5. **Cleanup**: Removes all created `<pid>-JSON` and `<pid>-array*` shared memory objects.

Both `RAPIO_FILE_OUT:` and `RAPIO_FACTORY_OUT:` must be printed by the script for `encodeDataType()` to return `true`.

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="python" module="librapiopython.so">
  <output print="true"/>
</io>
```

- **Command parameter format** (`handleCommandParam`): `scriptpath,outputfolder` (e.g., `PYTHON=/path/to/script.py,/tmp/out`).

| `IOConfig` Key | Default | Description |
| :--- | :--- | :--- |
| `bin` | *(auto-detect)* | Override Python executable path. Otherwise searches `PATH` for `python`, `python2`, `python3`. |
| `print` | *(unset)* | When `"true"`, logs non-tag stdout lines from the Python script via `fLogInfo`. |
| `scriptname` | *(from param)* | Path to the Python script to execute. |
| `outputfolder` | `"./"` | Output directory parsed from the command parameter. |

---

## Building

- **CMake toggle**: Always built (no `RAPIO_BUILD_*` toggle).
- **Dependencies**: Boost (`boost/interprocess`, `boost/process`) via RAPIO core; no direct `Python.h` dependency.

---

## Notes & Limitations

- Reading/creating `DataType` objects via `IOPython::createDataType()` is not supported.
- Currently supports `DataGrid` subclasses only, and handles `FLOAT` and `INT` array storage types.
