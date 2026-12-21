# modules/iotext — Text Dump I/O Module

## Overview

`modules/iotext` (`librapiotext.so`, factory name `text`) is a write-only RAPIO I/O plugin that renders RAPIO `DataType` objects as human-readable, `ncdump`-style text dumps, one-line summaries, or catalogs. It backs the `rdump` command-line utility.

- **Auto-detected extension** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.txt`
- **Capabilities**: Write only (`createDataType()` is not implemented). For strict specification-compliant formats such as JSON, YAML, or XML, use the dedicated modules (`ioyaml` or the built-in XML reader/writer).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOText.h/.cc` | `rapio::IOText` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Routes output to a file or `std::cout`, handles `list` summary mode, and resolves fallback specializers for `MultiDataType`, `GribDataType`, and `DataGrid`. |
| `rTextDataGrid.h/.cc` | Writes `ncdump`-style headers, attributes, and array data for `DataGrid` and derived types. |
| `rTextBinaryTable.h/.cc` | Writes Stage 1 binary tables (`BinaryTable`, `FusionBinaryTable`, `WObsBinaryTable`, `RObsBinaryTable`, `WindBinaryTable`). |
| `rTextTimeHeightGrid.h/.cc` | Writes `TimeHeightGrid` data. |
| `rTextDataTable.h/.cc` | Writes `DataTable` tabular data. |
| `rTextPTreeData.h/.cc` | Writes `PTreeData`, `ProbSevere`, and `PTREE` structures. |
| `rTextMultiDataType.h/.cc` | Iterates over `MultiDataType` collections, printing per-item headers or compact list summaries. |
| `rTextGribData.h/.cc` | Prints GRIB2 catalog listings via `GribDataType::printCatalog()`. |
| `CMakeLists.txt` | Builds `librapiotext.so` with no external library dependencies. |

---

## Registered Specializers

| Specializer | Registered `DataType` Name(s) |
| :--- | :--- |
| `TextDataGrid` | `DataGrid` (also fallback for subclasses) |
| `TextBinaryTable` | `BinaryTable`, `FusionBinaryTable`, `WObsBinaryTable`, `RObsBinaryTable`, `WindBinaryTable` |
| `TextTimeHeightGrid` | `TimeHeightGrid` |
| `TextDataTable` | `DataTable` |
| `TextPTreeData` | `PTreeData`, `ProbSevere`, `PTREE` |
| `TextMultiDataType` | `MultiDataType` (also fallback via `dynamic_pointer_cast`) |
| `TextGribData` | `GribData` (also fallback for `GribDataType`) |

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="text" module="librapiotext.so">
  <output />
</io>
```

| `IOConfig` Key | Description |
| :--- | :--- |
| `console` | When non-empty, writes directly to `std::cout` instead of opening an output file. |
| `list` | When non-empty, outputs one-line summary information (or catalogs for `MultiDataType` / `GribDataType`) instead of full dumps. |
| `header` | When non-empty, `TextDataGrid` omits the `data:` array values section and prints only dimensions, variables, and attributes. |

---

## Building

- **CMake toggle**: `RAPIO_BUILD_TEXT_MODULE` (default `YES`).
- **Dependencies**: None beyond RAPIO core.

---

## Notes & Limitations

- Reading text files via `IOText::createDataType()` is not supported and logs a severe error.
