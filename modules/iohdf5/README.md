# modules/iohdf5 — HDF5 / ODIM_H5 Radar Volume & Scan Reader

## Overview

`modules/iohdf5` (`librapiohdf5.so`, factory name `hdf5`) is a RAPIO I/O plugin for reading weather radar volumes and scans stored in the HDF5-based **EUMETNET OPERA Data Information Model (ODIM_H5)** format (versions 2.2, 2.3, and 2.4) into RAPIO `RadialSet` objects packaged in a `MultiDataType`.

- **Auto-detected extensions** (configured in `RAPIOConfig/rapiosettings.xml`): `*.h5`, `*.hd5`, `*.hdf5`
- **Provenance**: Originally ported from `MRMS-WDSSII/w2algs/ftptonc/odimtonc` and modernized into a RAPIO `IODataType` plugin with an extensible `HDF5Specializer` interface.

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOHDF5.h/.cc` | `rapio::IOHDF5` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Reads input bytes via `IOURL::read()` (transparently handling compression such as `.h5.gz` and remote URLs), opens the buffer in memory via HDF5's core VFD (`H5FD_CORE` / `H5Pset_file_image`), serializes HDF5 library access with a static `std::recursive_mutex`, dispatches to registered `HDF5Specializer` handlers (currently `ODIM`), and provides `IOHDF5::isHdf5File` and `IOHDF5::isObjectExists`. |
| `rHDF5Specializer.h` | Abstract `rapio::HDF5Specializer` base class for format-specific HDF5 handlers (`readHDF5` / `writeHDF5`). |
| `rODIMDataHandler.h/.cc` | `rapio::ODIMDataHandler` implementing ODIM_H5 `PVOL` and `SCAN` decoding into `MultiDataType` / `RadialSet` objects. |
| `rConfigODIMProductInfo.h/.cc` | `rapio::ConfigODIMProductInfo` (`ConfigType`) thread-safe lazy loader (`std::call_once`) for `misc/odimProdInfo.xml`. |
| `rHDF5Group.h/.cc` | Move-only RAII `hdflib::HDF5Group` wrapper over `H5G*` with `hasGroup`, `hasSubGroup`, `getSubGroup`, `getSubGroupNames`, and `bool`-returning `getAttribute` overloads (safe `long` initialization and negative-value rejection for `size_t`). |
| `rHDF5Attribute.h/.cc` | Move-only RAII `hdflib::HDF5Attribute` wrapper over `H5A*` with type-safe scalar/1D-array reads via `getNativeH5Type<T>()`, fixed-length string reads (`std::vector<char>`), and variable-length string reads (scalar check, `nullptr` guard, `H5Treclaim`/`H5Dvlen_reclaim`). |
| `rHDF5DataSet.h/.cc` | Move-only RAII `hdflib::HDF5DataSet` wrapper over `H5D*` supporting `std::vector<int>` and `std::vector<double>` reads with `H5P_DEFAULT` DXPL and empty-vector guards. |
| `rHDF5DataSpace.h/.cc` | Move-only RAII `hdflib::HDF5DataSpaceBase`, `HDF5AttributeSpace`, and `HDF5DatasetSpace` wrappers over `H5S*` (rank-0 safe `getDimensions`). |
| `rHDF5DataType.h/.cc` | Move-only RAII `hdflib::HDF5DataTypeBase` and `HDF5AttrType` wrappers over `H5T*`, plus the `hdflib::getNativeH5Type<T>()` mapping helper. |
| `CMakeLists.txt` | Builds `librapiohdf5.so` when `find_package(HDF5)` succeeds (`HAVE_HDF5`). |

---

## ODIM_H5 Format Support & Decoding Behavior

### Supported Conventions & Objects
- **Conventions (`/Conventions`)**: `ODIM_H5/V2_2`, `ODIM_H5/V2_3`, and `ODIM_H5/V2_4`. Missing or unrecognized conventions log a severe warning and attempt to continue reading.
- **Object types (`/what/object`)**: `PVOL` and `SCAN` (case-insensitive).
- **Dataset product filter (`/dataset<N>/what/product`)**: If present and non-empty, only `SCAN` datasets are ingested; other products (e.g., `COMP`) are logged and skipped.

### HDF5 Hierarchy Handled
- `/` — `Conventions`
- `/what` — `object`, `source`, fallback `date` / `time`
- `/where` — `lat`, `lon`, `height` (meters converted to km for `rapio::LLH`)
- `/how` *(optional)* — `beamwH` (v2.3+) with fallback to `beamwidth` (v2.2)
- `/dataset<N>/what` — `product`, `startdate`, `starttime` (falls back to root `date` / `time`)
- `/dataset<N>/where` — `a1gate`, `elangle`, `nbins`, `nrays`, `rscale`, `rstart`
- `/dataset<N>/how` *(optional)* — sweep-level `beamwH` / `beamwidth`, `startazA`, `startT` (v2.4+) with fallback to `startazT` (v2.2/v2.3), `scan_index`, `scan_count`, `astart`, `NI`, `radar_msg`, `malfunc`
- `/dataset<N>/data<M>/what` — `quantity`, `gain` (default `1.0`), `offset` (default `0.0`), `nodata`, `undetect`
- `/dataset<N>/data<M>/data` — 2D polar data array

Group discovery enumerates immediate child groups matching `<prefix><positive integer>` sorted numerically, so arbitrary numbering gaps (e.g., `dataset1`, `dataset3`) and indices `>= 10` are handled cleanly.

### Key Decoding Details
- **Radar name parsing (`/what/source`)**: Splits comma-delimited `KEY:VALUE` entries, trims whitespace safely, and checks keys in priority order `NOD` → `RAD` → `WMO` → `PLC` (uppercased). Preserves `"Unknown"` when `/what/source` is absent or unparseable.
- **Location & beamwidth resolution**:
  - When the resolved radar name exists in `ConfigRadarInfo` (`misc/radarinfo.xml`), its canonical site location takes priority (consistent with `ionexrad`, `iotdwr`, and `odimtonc`).
  - Beamwidth precedence: sweep `beamwH`/`beamwidth` → root `beamwH`/`beamwidth` → `ConfigRadarInfo::getBeamwidth()` → `1.0°` default.
- **Temporal sweep sorting & first ray radiated**:
  - Sweeps are sorted by start time via `std::stable_sort` (preserving numeric dataset order on ties). Datasets with unparseable date/time (after root fallback) are skipped rather than stamped with `Time::CurrentTime()`.
  - `firstRayRadiated` is derived from `indexMinTime(startT|startazT)` when per-ray timestamps are available (avoiding EC Canada v2.2/v2.3 `a1gate` offset quirks), falling back to `/where/a1gate` and clamping to `0` if `>= dataRayCount`.
- **Azimuths, spacing & radial timestamps**:
  - `AzimuthalSpacing` uses wrap-around-safe normalization (`if (spacing < 0.0) spacing += 360.0; if (spacing >= 360.0) spacing -= 360.0;`) capped at `2.0 * adjBeamWidth`.
  - If optional `/dataset<N>/how` or `startazA` is missing or mismatched, uniform azimuths are synthesized from `astart` and `360.0 / dataRayCount`.
  - When `startT`/`startazT` matches `dataRayCount`, `RadialSet::RadialTime` is populated with millisecond deltas relative to the sweep start time.
- **Dataset unpacking & sentinel handling**:
  - 2D datasets are read as `double` to preserve `float32`/`float64` and unsigned integer precision without truncation.
  - Dataset dimensions (`dimSizes[0]`, `dimSizes[1]`) are validated against `/where/nrays` and `/where/nbins`; on mismatch a warning is logged and the actual dataset dimensions are used to prevent out-of-bounds reads.
  - `nodata` and `undetect` presence are tracked independently (so omitted `nodata` cannot shadow `undetect=0`), and `NaN` sentinel values are supported:
    - `nodata` → `Constants::DataUnavailable`
    - `undetect` → `Constants::MissingData`
    - otherwise → `static_cast<float>(gain * value + offset)`
- **Fault isolation**: Per-sweep and per-moment `try`/`catch` blocks log `e.what()` and skip malformed entries without discarding valid moments in the file.
- **Output `RadialSet` attributes**: `radarName`, `ColorMap`, `Nyquist_Vel` (`MetersPerSecond`), `ODIM_H5_malfunc` (`"true"`/`"false"`), and `ODIM_H5_radar_msg` (only set when non-empty).

---

## Configuration

### `RAPIOConfig/rapiosettings.xml`
Maps `.h5`, `.hd5`, and `.hdf5` inputs to `librapiohdf5.so`:
```xml
<rule pattern="*.h5" io="hdf5"/>
<rule pattern="*.hd5" io="hdf5"/>
<rule pattern="*.hdf5" io="hdf5"/>

<io names="hdf5" module="librapiohdf5.so">
  <output/>
</io>
```

### `RAPIOConfig/misc/odimProdInfo.xml`
Maps ODIM_H5 `quantity` names to RAPIO/MRMS product types, units, and colormaps:

| ODIM Quantity | RAPIO Type | Unit | ColorMap |
| :--- | :--- | :--- | :--- |
| `DBZH` | `CorrectedRef` | `dBZ` | `Reflectivity` |
| `RHOHV` | `RhoHV` | `Dimensionless` | `RhoHV` |
| `UPHIDP` | `UnCorrectedPhiDP` | `Degrees` | `PhiDP` |
| `WRADH` | `SpectrumWidth` | `MetersPerSecond` | `SpectrumWidth` |
| `PHIDP` | `CorrectedPhiDP` | `Degrees` | `PhiDP` |
| `ZDR` | `Zdr` | `dBZ` | `Zdr` |
| `KDP` | `Kdp` | `DegreePerKilometer` | `Kdp` |
| `SQIH` | `SQIH` | `Dimensionless` | `RhoHV` |
| `VRADH` | `RadialVelocity` | `MetersPerSecond` | `Reflectivity` |
| `TH` | `UnCorrectedRef` | `dBZ` | `Reflectivity` |

Unlisted quantities fall back to `type = quantity`, `unit = "dimensionless"`, `colorMap = "Unknown"`.

### `RAPIOConfig/misc/radarinfo.xml`
Provides canonical radar location coordinates and fallback beamwidths when a parsed radar name matches an entry in `ConfigRadarInfo`.

---

## Building, Usage & Testing

### Building
The module builds automatically when HDF5 development libraries are found and `-DRAPIO_BUILD_HDF5_MODULE=YES` (default). The `hdflib` wrappers support HDF5 1.10+, 1.12+, and 1.14+ (guarded via `H5_VERSION_GE(1, 12, 0)` for `H5Oget_info_by_name3` and `H5Treclaim`).

### Programmatic C++ Usage
```cpp
#include <rIODataType.h>
#include <rMultiDataType.h>
#include <rRadialSet.h>

// Auto-detected via *.h5 / *.hd5 / *.hdf5 rules in rapiosettings.xml
auto dt = rapio::IODataType::read<rapio::DataType>("file:///path/to/volume.h5");

// Optional IOConfig read overrides:
rapio::IOConfig cfg;
cfg.setParams("file:///path/to/volume.h5");
cfg.set("radar", "CASBE");       // Override /what/source name (uppercased; used for radarinfo.xml lookup)
cfg.set("beamwidth", "0.89");    // Override root/sweep/radarinfo beamwidth in degrees (0, 360]
cfg.set("sortSweeps", "false");  // Disable temporal sweep sorting (default: true)
auto dtOvr = rapio::IODataType::read<rapio::DataType>("hdf5", cfg);

// Single-moment files simplify directly to RadialSet; multi-moment files return MultiDataType
if (auto rs = std::dynamic_pointer_cast<rapio::RadialSet>(dt)) {
  // Process single sweep/moment
} else if (auto multi = std::dynamic_pointer_cast<rapio::MultiDataType>(dt)) {
  for (size_t i = 0; i < multi->size(); ++i) {
    auto sweep = std::dynamic_pointer_cast<rapio::RadialSet>(multi->getDataType(i));
    // Process each moment
  }
}
```

### CLI Example
Using RAPIO's `rCopy` utility to convert an ODIM_H5 volume into NetCDF outputs:
```bash
rcopy -i /path/to/volume.h5 -o /path/to/outdir -O netcdf
```

### Running Unit Tests
```bash
cmake -B BUILD -S . -DRAPIO_BUILD_TESTS=ON
cmake --build BUILD --target rapiohdf5 rTestHDF5 rTestURLRecognizer -j$(nproc)
ctest --test-dir BUILD -R "rTestHDF5|rTestURLRecognizer" --output-on-failure
```

`tests/rTestHDF5.cc` verifies:
- `hdflib` type-safe conversions (`int32` → `size_t`/`long`, `float32` scalar/array → `double`), fixed- and variable-length strings (including `NULL` vlen), move semantics, re-`open()`, and `IOHDF5::isObjectExists`.
- ODIM_H5 v2.4 `PVOL` reading: dataset numbering gaps, temporal sweep sorting, `beamwH`, `startT` → `indexMinTime` starting ray derivation, `RadialTime` ms deltas, azimuth wrap-around spacing (`359.5° → 0.5°`), `float32` `RHOHV` with `NaN` `nodata`, omitted `nodata` with `undetect=0`, non-`SCAN`/malformed-moment skipping, `*.h5` recognition from `RAPIOConfig/rapiosettings.xml`, and `file:///abs/path` URLs.
- ODIM_H5 v2.2 `SCAN` reading with omitted `/how` and `/dataset1/how` groups, `RAD:` source fallback, root date/time fallback, and uniform azimuth synthesis.

---

## Known Limitations & Future Work

- **Read-only**: `IOHDF5::encodeDataType()` and `ODIMDataHandler::writeHDF5()` are not yet implemented.
- **Unimplemented ODIM object types**: Only `PVOL` and `SCAN` are implemented (`CVOL`, `COMP`, `IMAGE`, `XSEC`, `VP`, `RAY`, `AZIM`, `ELEV`, `PIC` are not yet supported).
- **No VCP matching / elevation normalization yet**: VCP matching and tilt normalization are not implemented in `iohdf5` (VCP table support belongs in a shared radar/volume layer). `IOConfig` overrides are supported for `radar`, `beamwidth`, and `sortSweeps`.
