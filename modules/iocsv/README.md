# modules/iocsv — CSV Tabular I/O Module

## Overview

`modules/iocsv` (`librapiocsv.so`, factory name `csv`) is a RAPIO I/O plugin for reading and writing `rapio::DataTable` objects as CSV files. It bundles the header-only `rapidcsv.h` library for parsing and default writing, and provides a low-memory streaming `fastwrite` path for large tables.

- **Auto-detected extension** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.csv`
- **Capabilities**: Read and write (`rapio::DataTable`).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOCSV.h/.cc` | `rapio::IOCSV` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Implements C-locale numeric parsing/formatting, RAPIO typed header serialization/parsing, column type inference, phantom trailing-column cleanup, and `fastwrite` streaming output. |
| `rapidcsv.h` | Bundled single-header CSV parser/writer library. |
| `CMakeLists.txt` | Builds `librapiocsv.so` with no external dependencies. |

---

## Typed Headers & Column Inference

- **Typed header format** (enabled by default on write via `typed_headers="true"`):
  - First column: `ColumnName (type, epoch.mmm)` (preserves both column type and `DataTable` timestamp).
  - Remaining columns: `ColumnName (type)`.
  - Supported types via `DataColumn`: `Integer`, `Float`, `String`.
- **Untyped CSV reading**: When a column header lacks valid type metadata, `IOCSV` scans up to the first 100 rows to infer `Integer`, `Float`, or `String`.
- **Locale safety**: Both reading (`mNumericLocale = false`) and writing (`std::locale::classic()`) force the C locale so floating-point values always use `.` as the decimal separator.
- **Edge cases**: Skips empty lines, trims trailing empty phantom header columns caused by CRLF quirks, and populates unparseable numeric cells with `Constants::MissingData`.

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="csv" module="librapiocsv.so">
  <output />
</io>
```

| `IOConfig` Key | Default | Description |
| :--- | :--- | :--- |
| `header` | `"true"` | Read/write the CSV header row. When `"false"` on read, columns are named `Column_0`, `Column_1`, ... |
| `typed_headers` | `"true"` | On write, embed column types (and table epoch on column 0) in header names for lossless round-trips. |
| `fastwrite` | *(unset)* | When `"true"`, streams rows directly via `std::ofstream` with RFC-4180 field escaping instead of building a `rapidcsv::Document` in memory. |

---

## Building & Testing

- **CMake toggle**: `RAPIO_BUILD_CSV_MODULE` (default `YES`).
- **Dependencies**: None beyond the bundled `rapidcsv.h` header and RAPIO core.
- **Tests**: `tests/rTestIODataType.cc` (`rTestIODataType`) covers CSV behavior in:
  - `_IODataType_CSV_Typed_Headers_RoundTrip`
  - `_IODataType_CSV_Phantom_Column_Regression`
  - `_IODataType_CSV_Empty_Table`

```bash
ctest --test-dir BUILD -R rTestIODataType --output-on-failure
```
