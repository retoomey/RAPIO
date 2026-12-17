# modules/iowgrib — GRIB2 Reader Module (wgrib2)

## Overview

`modules/iowgrib` (`librapiowgrib.so`, factory names `wgrib` and `grib`) is RAPIO's active GRIB2 reader plugin, replacing the retired `iogrib` module. It embeds NOAA-EMC `wgrib2` (and `NCEPLIBS-g2c`) via a custom C callback hook to implement `rapio::GribDataType` ([base/datatype/rGribDataType.h](../../base/datatype/rGribDataType.h)) with lazy catalog scanning and on-demand 2D/3D field decoding and projection.

---

## Architecture & Source Layout

- `rIOWgrib.h/.cc` — `rapio::IOWgrib` (`IODataType` plugin subclass and `createRAPIOIO` factory export). Invokes `wgrib2` in-process via `OS::runFunction()` with optional stdout capture.
- `rWgribDataTypeImp.h/.cc` — `rapio::WgribDataTypeImp` (`GribDataType` implementation) and `GribCatalogCache` for lazy catalog parsing and field matching. When constructed for an existing regular file, probes message `1` with `CatalogCallback` so `getTime()` reflects the GRIB2 reference time immediately (used by tools such as `rMakeIndex` deep-scan when filenames omit timestamps).
- `rWgribMessageImp.h/.cc` & `rWgribFieldImp.h/.cc` — `WgribMessageImp` (`GribMessage`) and `WgribFieldImp` (`GribField`) wrappers exposing GRIB2 Section 0/1 metadata and field-level accessors.
- `rWgribCallback.h/.cc` — `WgribCallback` C++ visitor base class and `RAPIOCallbackCPP` vtable bridge connecting `wgrib2` C callbacks back into C++.
- `rCatalogCallback.h/.cc` — `CatalogCallback` for fast inventory/metadata scans (`decode=0`, `latlon=0`) without unpacking data arrays.
- `rArrayCallback.h/.cc` — `ArrayCallback`, `Array2DCallback`, and `Array3DCallback` for extracting unprojected 2D and 3D `Array<float, N>` data.
- `rGridCallback.h/.cc` — `GridCallback` for extracting projected `LatLonGrid` objects using `wgrib2`'s built-in `gctpc` projection support.
- `patch/` — Custom `wgrib2` hook and build files patched into the `wgrib2` external project:
  - `f_rapio_callback.c/.h` — `wgrib2` custom action function calling into `RAPIOCallbackCPP`.
  - `fnlist.c/.h` — Updated `wgrib2` function table registering `f_rapio_callback`.
  - `wgrib2_CMakeLists.txt` — Patched `wgrib2` `CMakeLists.txt`.
  - `patch_wgrib2.sh` — Copies patched files into the `wgrib2` source tree only when contents differ (avoids unnecessary external rebuilds).

---

## Configuration & File Recognition

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

- **Factory aliases**:
  ```xml
  <io names="wgrib grib" module="librapiowgrib.so">
    <output />
  </io>
  ```
- **`URLRecognizer` rules**:
  - `rap_*_*` (`RAP` pattern with filename timestamp regex `_%Y%m%d_%H%M_`) → `io="wgrib"`
  - `*.grib2`, `*.gb2`, `*.grb2` → `io="wgrib"`

---

## Build & External Dependencies

- `modules/iowgrib/CMakeLists.txt` automatically downloads, builds, and installs two CMake `ExternalProject_Add` dependencies into `CMAKE_INSTALL_PREFIX` using pinned tags from [cmake/dependencies.cmake](../../cmake/dependencies.cmake):
  - `g2c` (`NOAA-EMC/NCEPLIBS-g2c`, currently `v2.3.0`)
  - `wgrib2` (`NOAA-EMC/wgrib2`, currently `v3.8.0`)
- Supports PNG (required) and optional JPEG2000 decompression controlled by `RAPIO_USE_OPENJPEG` and `RAPIO_USE_JASPER`.
- `modules/iowgrib/patch` is excluded from Doxygen parsing in [codeutil/rapio.dox](../../codeutil/rapio.dox) (`EXCLUDE = modules/iowgrib/patch`).

---

## API & Tool Usage

- **`GribDataType` methods**:
  - `printCatalog()` — Logs the GRIB2 field inventory via `fLogInfo`.
  - `printCatalog(std::ostream& os)` — Writes the GRIB2 inventory directly to a stream.
  - `getMessage(key, levelstr, subtypestr)` — Returns metadata for a unique field match.
  - `getFloat2D(key, levelstr, subtypestr)` — Decodes a 2D `Array<float, 2>`.
  - `getFloat3D(key, zLevelsVec)` — Stacks matching levels into a 3D `Array<float, 3>`.
  - `getLatLonGrid(key, levelstr, subtypestr)` — Returns a projected `LatLonGrid`.
- **CLI & program usage**:
  - `rdump <file.grib2>` — Prints the `GribData` catalog via `modules/iotext`'s `TextGribData` specializer.
  - `rMakeIndex --root <dir>` — Falls back to reading the file via `iowgrib` to extract GRIB2 reference timestamps when filenames do not include timestamps.
  - Model readers: `rGrib2Reader` and `rNSE` ingest `GribDataType` objects to extract and reproject fields.

---

## Notes & Limitations

- **Reader-only**: Writing GRIB2 is not supported (`IOWgrib::encodeDataType()` returns `false`).
- **Local files**: `wgrib2` operates on local file paths; remote URLs are not currently staged to a temporary local file before reading.
- **Callback logging**: Inside `WgribCallback` hooks invoked from `wgrib2` C code while stdout is captured, avoid RAPIO logging (`fLog*`) to prevent interference with captured `wgrib2` output or recursive logging.
