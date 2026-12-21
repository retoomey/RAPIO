# modules/iohmrg — NSSL HMET MRMS Binary I/O Module

## Overview

`modules/iohmrg` (`librapiohmrg.so`, factory name `hmrg`) is a RAPIO I/O plugin for reading and writing NSSL HMET MRMS binary files. These little-endian binary files use scaled 16-bit signed integers (`short int`) for compact storage and fast I/O, and are gzip-compressed by default.

- **Auto-detection rules** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)):
  - `HMRG` regex: `^([A-Za-z0-9_+\-.]+)\.(\d{8})\.(\d{6})$` → `io="hmrg"`
  - Extension: `*.hmrg` → `io="hmrg"`
- **Capabilities**: Read and write (files and in-memory buffers via `createDataTypeFromBuffer()` / `encodeDataTypeBuffer()`).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOHmrg.h/.cc` | `rapio::IOHmrg` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Handles gzip/raw file and buffer I/O, 2 GiB payload guard (`MAX_HMRG_PAYLOAD_BYTES`), scaled `int16_t` conversion (`fromHmrgValue` / `toHmrgValue`), sentinel resolution, and format detection from the first 4 bytes. |
| `rHmrgLatLonGrids.h/.cc` | Specializer for gridded MRMS binary files (`LatLonGrid`, `SparseLatLonGrid`, `LatLonHeightGrid`, `SparseLatLonHeightGrid`, `LLHGridN2D`). |
| `rHmrgRadialSet.h/.cc` | Specializer for polar MRMS binary files (`RadialSet`, `PolarGrid`, `SparseRadialSet`, `SparsePolarGrid`). |
| `rHmrgProductInfo.h/.cc` | Thread-safe `ProductInfoSet` loader (guarded by `std::shared_mutex`) for mapping product names, units, scaling factors, and missing/no-coverage sentinels. |
| `CMakeLists.txt` | Builds `librapiohmrg.so` and links `${ZLIB_LIBRARIES}`. |

---

## Format Detection & Supported DataTypes

When reading from a stream or buffer, `IOHmrg::createDataTypeFromStream()` inspects the first 4 bytes (little-endian):

1. **Gridded binary**: If the bytes decode to a valid year (`1900 <= year <= 2261`), dispatches to `HmrgLatLonGrids` with `DataYear` set in `IOConfig`.
2. **Polar binary**: Otherwise, if the bytes form a valid 4-character ASCII radar name, dispatches to `HmrgRadialSet` with `RadarName` set in `IOConfig`.

| Specializer | Registered `DataType` Name(s) |
| :--- | :--- |
| `HmrgLatLonGrids` | `LatLonGrid`, `SparseLatLonGrid`, `LatLonHeightGrid`, `SparseLatLonHeightGrid`, `LLHGridN2D` |
| `HmrgRadialSet` | `RadialSet`, `PolarGrid`, `SparseRadialSet`, `SparsePolarGrid` |

### Sentinel & Scaling Helpers
- `fromHmrgValue()` / `toHmrgValue()` handle endianness swapping on big-endian hosts, clamping to `int16_t` bounds with `std::lround`, and mapping `Constants::MissingData`, `Constants::RangeFolded`, `Constants::DataUnavailable`, and non-finite values safely.
- `resolveScaledNoCoverage()` returns an out-of-range sentinel (`std::numeric_limits<int>::min()`) when a product is unlisted, specifies `none`, or overflows `int16_t`, avoiding collisions with valid scaled values.

---

## Configuration & Options

### `RAPIOConfig/rapiosettings.xml`
```xml
<io names="hmrg" module="librapiohmrg.so">
  <output />
</io>
```

### Product Mapping Tables
`IOHmrg::initialize()` loads two `.dat` lookup tables via `Config::getConfigFile()`:
- `W2_TO_MRMS_PRODUCTS.dat` — Gridded MRMS ↔ W2 product names, units, scale factors, and sentinels.
- `W2POLAR_TO_MRMS_PRODUCTS.dat` — Polar MRMS ↔ W2 product names, units, scale factors, and sentinels.

### `IOConfig` Options
| Key | Default | Description |
| :--- | :--- | :--- |
| `hmrg_uncompressed` | `"false"` | When `"true"`, writes raw `.hmrg` files/buffers instead of gzip-compressed `.hmrg.gz`. When gzipped natively, any post-write `compression` option is temporarily suppressed to avoid double compression. |
| `DataYear` | *(internal)* | Set automatically by `IOHmrg` when dispatching a gridded binary stream. |
| `RadarName` | *(internal)* | Set automatically by `IOHmrg` when dispatching a polar binary stream. |
| `BUFFER_ID` | *(internal)* | Carries the active `StreamBuffer*` address to specializers. |

---

## Building & Testing

- **CMake toggle**: `RAPIO_BUILD_HMRG_MODULE` (default `YES`).
- **Dependencies**: [zlib](https://zlib.net/) (for `gzopen`/`gzread` and in-memory gzip/gunzip).
- **Tests**: `tests/rTestHmrg.cc` (`rTestHmrg`, 20 Boost.Test cases covering scaled rounding, missing/no-coverage precedence, 2D/3D/polar/`LLHGridN2D` round-trips, gzip/raw buffer I/O, sparse grids, sentinel overflow, dot filenames, cloned stale attributes, and hardening edge cases).

```bash
ctest --test-dir BUILD -R rTestHmrg --output-on-failure
```
