# modules/iogdal — GDAL Raster & Vector I/O Module

## Overview

`modules/iogdal` (`librapiogdal.so`, factory name `gdal`) is a RAPIO I/O plugin wrapping the [Geospatial Data Abstraction Library (GDAL)](https://gdal.org/) for inspecting raster/vector datasets, serving vector layers (GeoJSON and Mapbox Vector Tiles), and writing georeferenced raster grids such as GeoTIFF.

- **Auto-detected extension** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.shp`
- **Capabilities**: Read (`GDALDataType` catalog, vector layers, ungeoreferenced raster bands) and write (`LatLonGrid` rasters).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOGDAL.h/.cc` | `rapio::IOGDAL` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Registers GDAL drivers, probes raster/vector datasets via `GDALOpenEx()`, returns `GDALDataTypeImp` on read, and dispatches writes to registered specializers (`LatLonGrid` fallback). |
| `rGDALSharedContext.h` | Shared handle holding the open `GDALDataset*` guarded by a `std::recursive_mutex`. |
| `rGDALDataTypeImp.h/.cc` | Implements `GDALDataType` (`DataType = "GDALData"`): `getCatalog()` enumerates vector layers and raster bands with extents/counts; `getLayer(name)` returns `GDALVectorLayerImp` for vector layers or `ImageDataType` for ungeoreferenced raster bands. |
| `rGDALVectorLayerImp.h/.cc` | Implements `VectorDataType` over an `OGRLayer`: exposes layer metadata, `getGeoJSON()`, `getTileGeoJSON()`, and `getTileMVT()`. |
| `rGDALLatLonGrids.h/.cc` | Specializer for `LatLonGrid`. Implements `readGDALGrid()` (georeferenced raster read with NoData mapping) and `write()` (32-bit float WGS84 / `EPSG:4326` raster output via GDAL `Create()`). |
| `CMakeLists.txt` | Looks for GDAL at `/usr/gdal310` first, then falls back to `find_package(GDAL)`. |

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="gdal" module="librapiogdal.so">
  <output driver="GTiff" suffix="tif" cols="1000" rows="1000" degrees="10" />
</io>
```

| `IOConfig` Key | Default | Description |
| :--- | :--- | :--- |
| `GDAL_DRIVER` | `"GTiff"` | GDAL raster driver name used by `GDALLatLonGrids::write()` (must support `GDAL_DCAP_CREATE`). |
| `FilePath` | *(internal)* | Resolved output path passed from `IOGDAL::encodeDataType()` to `GDALLatLonGrids`. |

Output filenames default to the `.tif` suffix when resolved by `IOGDAL::encodeDataType()`.

---

## Building

- **CMake toggle**: `RAPIO_BUILD_GDAL_MODULE` (default `YES`).
- **Dependencies**: [GDAL](https://gdal.org/). `CMakeLists.txt` checks `/usr/gdal310` first (e.g., PGDG `gdal310` / `gdal310-devel` packages on EL8/EL9, where system GDAL may omit drivers) and falls back to `find_package(GDAL)`.

---

## Notes & Limitations

- In `GDALDataTypeImp::getLayer()`, the branch for georeferenced raster bands (`hasGeo == true`) is currently a placeholder and does not yet construct and return a `LatLonGrid` (while `GDALLatLonGrids::readGDALGrid()` implements that logic separately).
- Writing vector formats (e.g., shapefiles) is not yet implemented.
