# modules/ioraw — MRMS `w2merger` / Stage 1 RAW Binary I/O Module

## Overview

`modules/ioraw` (`librapioraw.so`, factory names `raw` and `w2merger`) is a RAPIO I/O plugin for reading and writing legacy NSSL MRMS `w2merger` / Fusion Stage 1 binary table (`.raw`) files represented as `rapio::BinaryTable` subclasses.

- **Auto-detected extension** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.raw`
- **Capabilities**: Read and write (local binary files).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIORaw.h/.cc` | `rapio::IORaw` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Peeks the leading length-prefixed magic string via `BinaryIO::read_string8()`, rewinds, and dispatches to the registered `RawSpecializer`. Writes `BinaryTable` objects via `writeBlock()`. |
| `rRawSpecializer.h` | Abstract `RawSpecializer` interface (`readRAW(FILE*, path, IOConfig&)`). |
| `CMakeLists.txt` | Always builds `librapioraw.so` with no external dependencies. |

---

## Supported Magic Signatures

| Magic String | Specializer | `BinaryTable` Subclass | Description |
| :--- | :--- | :--- | :--- |
| `W2-F` | `FusionBinaryTableRawSpecializer` | `FusionBinaryTable` | Legacy Fusion Stage 1 binary table. |
| `W2-W` | `WObsBinaryTableRawSpecializer` | `WObsBinaryTable` | Generic `w2merger` Stage 1 observations table. |
| `W2-W-R` | `RObsBinaryTableRawSpecializer` | `RObsBinaryTable` | `w2merger` Stage 1 observations table with tracking. |
| `W2-WIND` | `WindBinaryTableRawSpecializer` | `WindBinaryTable` | Stage 1 wind payload table. |

---

## Configuration

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="raw w2merger" module="librapioraw.so">
  <output />
</io>
```

---

## Building & Testing

- **CMake toggle**: Always built (no `RAPIO_BUILD_*` toggle).
- **Dependencies**: None beyond RAPIO core.
- **Related test**: `tests/rTestStage2Data.cc` (`rTestStage2Data`) exercises `FusionBinaryTable` stream reading directly.

```bash
ctest --test-dir BUILD -R rTestStage2Data --output-on-failure
```

---

## Notes & Limitations

- Reading uses `fopen()` directly on `url.toString()` rather than `IOURL::read()`, so only local file paths are supported.
- This format is maintained primarily for compatibility with legacy Stage 1 `w2merger` / Fusion pipelines.
