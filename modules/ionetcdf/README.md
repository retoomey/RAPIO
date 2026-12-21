# modules/ionetcdf — NetCDF I/O Module

## Overview

`modules/ionetcdf` (`librapionetcdf.so`, factory names `netcdf` and `netcdf3`) is a RAPIO I/O plugin for reading and writing NSSL-convention NetCDF files (carrying a `DataType` global attribute) as well as generic non-grouped NetCDF files.

- **Auto-detected extensions** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.nc`, `*.netcdf`
- **Capabilities**: Read and write (supports remote URLs and `.gz` via `IOURL::read()` + `nc_open_mem()`).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIONetcdf.h/.cc` | `rapio::IONetcdf` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Provides NetCDF C API wrappers, `NetcdfException`, attribute/dimension helpers, and memory-buffer opening via `nc_open_mem()`. |
| `rNetcdfSpecializer.h` | Base class for DataType-specific NetCDF readers and writers (`readNETCDF` / `writeNETCDF`). |
| `rNetcdfDataGrid.h/.cc` | Generic `DataGrid` fallback reader/writer for non-grouped NetCDF files without an NSSL `DataType` attribute or dedicated specializer. |
| `rNetcdfRadialSet.h/.cc` | Handles `RadialSet`, `PolarGrid`, `SparseRadialSet`, and `SparsePolarGrid`. |
| `rNetcdfLatLonGrid.h/.cc` | Handles `LatLonGrid` and `SparseLatLonGrid`. |
| `rNetcdfLatLonHeightGrid.h/.cc` | Handles `LatLonHeightGrid` and `SparseLatLonHeightGrid`. |
| `rNetcdfTimeHeightGrid.h/.cc` | Handles `TimeHeightGrid`. |
| `rNetcdfBinaryTable.h/.cc` | Handles `BinaryTable`. |
| `rNetcdfDataTypeImp.h/.cc` | NetCDF `DataType` implementation stub. |
| `rTestNetcdf.h/.cc` | Integration test driver (`rTestNetcdf`) exercised with `FakeIndex`. |
| `CMakeLists.txt` | Builds `librapionetcdf.so` when `find_package(Netcdf)` succeeds; registers `rTestNetcdf_Integration` when `RAPIO_BUILD_TESTS=ON`. |

---

## Supported DataTypes & Behavior

- **Reading**: Reads the full file into memory via `IOURL::read()`, opens it with `nc_open_mem()`, inspects the global `DataType` attribute (`Constants::sDataType`), and dispatches to the matching specializer. Files without a recognized `DataType` attribute fall back to `NetcdfDataGrid` (`DataGrid`).
- **Writing**: Looks up a specializer by `dt->getDataType()`; if none is registered and the object derives from `DataGrid`, falls back to `NetcdfDataGrid`.

| Specializer | Registered `DataType` Name(s) |
| :--- | :--- |
| `NetcdfRadialSet` | `RadialSet`, `PolarGrid`, `SparseRadialSet`, `SparsePolarGrid` |
| `NetcdfLatLonGrid` | `LatLonGrid`, `SparseLatLonGrid` |
| `NetcdfLatLonHeightGrid` | `LatLonHeightGrid`, `SparseLatLonHeightGrid` |
| `NetcdfTimeHeightGrid` | `TimeHeightGrid` |
| `NetcdfBinaryTable` | `BinaryTable` |
| `NetcdfDataGrid` | `DataGrid` (generic fallback) |

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="netcdf netcdf3" module="librapionetcdf.so">
  <output ncflags="256" deflate_level="0" compression="gz"/>
</io>
```

| `IOConfig` Key | Default (Code) | Description |
| :--- | :--- | :--- |
| `ncflags` | `NC_NETCDF4` (`4096`) | Combined `cmode` flags passed to `nc_create()` (e.g., `256` = `NC_CLASSIC_MODEL`, `4096` = `NC_NETCDF4`). |
| `deflate_level` | `6` | NetCDF deflate compression level (`0` = none, `9` = max). |
| `compression` | *(unset)* | Optional post-write compression (e.g., `gz`). |

---

## Building & Testing

- **CMake toggle**: `RAPIO_BUILD_NETCDF_MODULE` (default `YES`).
- **Dependencies**: [NetCDF-C](https://www.unidata.ucar.edu/software/netcdf/) (and [HDF5](https://support.hdfgroup.org/HDF5/) for NetCDF-4). `find_package(Netcdf)` is `REQUIRED` when `RAPIO_BUILD_MRMS=YES`, and `QUIET` otherwise.
- **Tests**:
  - `rTestNetcdf_Integration` (`modules/ionetcdf/rTestNetcdf.cc`) — generates synthetic radar data with `FakeIndex` and writes NetCDF output to `/tmp/NETCDFTEST`.
  - `rTestBinaryTable` (`tests/rTestBinaryTable.cc`) — NetCDF round-trip test for `BinaryTable`.

```bash
ctest --test-dir BUILD -R "rTestNetcdf|rTestBinaryTable" --output-on-failure
```

---

## Notes & Limitations

- NetCDF-4 groups are not currently supported.
