# RAPIO Modules

RAPIO modules are optionally compiled dynamic libraries (`librapio*.so`) loaded at runtime. Isolating third-party dependencies and format logic inside modules allows features to be toggled at build time or omitted when a library is unavailable (for example, all NetCDF calls live inside `ionetcdf`, and all HDF5 calls live inside `iohdf5`).

Most I/O modules are configured and mapped to factory aliases and filename recognition rules in [RAPIOConfig/rapiosettings.xml](../RAPIOConfig/rapiosettings.xml). Logging modules are loaded directly by `base/rLogger.cc`.

---

## Radar & Operational Meteorological I/O Modules

| Module | Shared Library | Factory Name(s) | R/W | CMake Option | Description & Dependencies |
| :--- | :--- | :--- | :---: | :--- | :--- |
| [ionexrad](ionexrad/README.md) | `librapionexrad.so` | `nexrad`, `ar2v` | R | `RAPIO_BUILD_NEXRAD_MODULE` | Reads and streams NEXRAD Level II (`.ar2v` / LDM Message 31 & Message 1) and SPG TDWR feeds; includes the `rL2Stream` CLI tool. |
| [iotdwr](iotdwr/README.md) | `librapiotdwr.so` | `tdwr` | R | `RAPIO_BUILD_TDWR_MODULE` | Reads and streams legacy FAA Terminal Doppler Weather Radar (`0x2b00` / `0x2b01`) base data; includes the `rTDWRStream` CLI tool. |
| [ionids](ionids/README.md) | `librapionids.so` | `nids` | R | `RAPIO_BUILD_NIDS_MODULE` | Reads NOAA/NWS NEXRAD Level III (NIDS) radial and storm/algorithm table products using `misc/NIDSProdInfo.xml`. |
| [iomdm](iomdm/README.md) | `librapiomdm.so` | `mdm` | R | `RAPIO_BUILD_MDM_MODULE` | Alpha reader for NEXRAD ORPG Model Data Message (MDM, Message Type 29 / `RPGP_ext_data_t`) cutouts. |
| [iohdf5](iohdf5/README.md) | `librapiohdf5.so` | `hdf5` | R | `RAPIO_BUILD_HDF5_MODULE` | Reads HDF5-based ODIM_H5 (v2.2–v2.4) radar `PVOL` and `SCAN` files using [HDF5](https://support.hdfgroup.org/HDF5/) and `misc/odimProdInfo.xml`. |
| [ionetcdf](ionetcdf/README.md) | `librapionetcdf.so` | `netcdf`, `netcdf3` | R/W | `RAPIO_BUILD_NETCDF_MODULE` | Reads/writes NSSL NetCDF DataTypes and generic non-grouped NetCDF files using [NetCDF](https://www.unidata.ucar.edu/software/netcdf/) (and [HDF5](https://support.hdfgroup.org/HDF5/) for NetCDF-4). |
| [iohmrg](iohmrg/README.md) | `librapiohmrg.so` | `hmrg` | R/W | `RAPIO_BUILD_HMRG_MODULE` | Reads/writes NSSL HMET MRMS little-endian scaled binary files (gridded and polar) with [zlib](https://zlib.net/) gzip support. |
| [iowgrib](iowgrib/README.md) | `librapiowgrib.so` | `wgrib`, `grib` | R | `RAPIO_BUILD_GRIB2_MODULE` | Reads GRIB2 files via embedded [wgrib2](https://github.com/NOAA-EMC/wgrib2) and [NCEPLIBS-g2c](https://github.com/NOAA-EMC/NCEPLIBS-g2c) (auto-fetched via CMake `ExternalProject_Add`). |

## General Data, Image, Text & Geospatial I/O Modules

| Module | Shared Library | Factory Name(s) | R/W | CMake Option | Description & Dependencies |
| :--- | :--- | :--- | :---: | :--- | :--- |
| [iotext](iotext/README.md) | `librapiotext.so` | `text` | W | `RAPIO_BUILD_TEXT_MODULE` | Writes `ncdump`-style text dumps, summaries, and GRIB2 catalogs for RAPIO DataTypes (backs `rdump`). |
| [iocsv](iocsv/README.md) | `librapiocsv.so` | `csv` | R/W | `RAPIO_BUILD_CSV_MODULE` | Reads/writes `DataTable` CSV files with optional typed headers and streaming `fastwrite` mode (bundles `rapidcsv.h`). |
| [ioyaml](ioyaml/README.md) | `librapioyaml.so` | `yaml`, `json`, `geojson` | R/W | `RAPIO_BUILD_YAML_MODULE` | Reads/writes `PTreeData` in YAML, JSON, and GeoJSON formats, with specializer support (e.g., `ProbSevere`); bundles `rapidyaml.h`. |
| [ioimage](ioimage/README.md) | `librapioimage.so` | `image` | R/W | `RAPIO_BUILD_IMAGE_MODULE` | Reads/writes raster images (PNG, JPEG, etc.) using [GraphicsMagick](http://www.graphicsmagick.org/) or [ImageMagick](https://imagemagick.org/), plus raw `mrmstile` float tiles. |
| [iogdal](iogdal/README.md) | `librapiogdal.so` | `gdal` | R/W | `RAPIO_BUILD_GDAL_MODULE` | Reads raster/vector catalogs and layers (GeoJSON, MVT) and writes georeferenced rasters (e.g., GeoTIFF) using [GDAL](https://gdal.org/). |

## Scripting & Legacy I/O Modules

| Module | Shared Library | Factory Name(s) | R/W | CMake Option | Description & Dependencies |
| :--- | :--- | :--- | :---: | :--- | :--- |
| [iopython](iopython/README.md) | `librapiopython.so` | `python` | W / Filter | Always built | Exchanges `DataGrid` metadata (JSON) and arrays with external Python scripts via Boost.Interprocess shared memory. |
| [ioraw](ioraw/README.md) | `librapioraw.so` | `raw`, `w2merger` | R/W | Always built | Reads/writes legacy NSSL MRMS `w2merger` / Fusion Stage 1 `BinaryTable` `.raw` files. |

## Logging Modules

| Module | Shared Library | Factory Name | CMake Option | Description & Dependencies |
| :--- | :--- | :--- | :--- | :--- |
| [logspd](logspd/README.md) | `librapiologspd.so` | `spd` | Always built | Default logger backend loaded by `base/rLogger.cc`; fetches [spdlog](https://github.com/gabime/spdlog) via CMake `FetchContent`. |

---

## Configuration & Building

- **Runtime registration:** [RAPIOConfig/rapiosettings.xml](../RAPIOConfig/rapiosettings.xml) defines `<io>` factory aliases, per-writer default options, and `<rules>` patterns used by `URLRecognizer` to auto-detect input formats.
- **Per-module toggles:** Each optional module is controlled from the top-level [CMakeLists.txt](../CMakeLists.txt) via its `RAPIO_BUILD_*_MODULE` option (all default to `YES`). `iopython`, `ioraw`, and `logspd` are always built.
- **MRMS environment mode:** `RAPIO_BUILD_MRMS` (default `YES`) makes core NSSL dependencies such as NetCDF `REQUIRED` instead of `QUIET`.
- **Symbol verification:** Enable `-DRAPIO_STRICT_SYMBOL_CHECK=ON` to link modules against `librapio` with `-Wl,--no-undefined` when diagnosing missing symbols.
