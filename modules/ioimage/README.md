# modules/ioimage — Image & Tile I/O Module

## Overview

`modules/ioimage` (`librapioimage.so`, factory name `image`) is a RAPIO I/O plugin for reading and writing raster images using [GraphicsMagick](http://www.graphicsmagick.org/) or [ImageMagick](https://imagemagick.org/), as well as writing raw 32-bit float binary MRMS tiles (`mrmstile`). It is used for single-shot image exports and REST tile generation (`rTileServer`).

- **Auto-detected extensions** ([RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml)): `*.png`, `*.jpg`, `*.mrmstile`
- **Capabilities**: Read (Magick-supported formats into `ImageDataType`) and write (file and in-memory buffer via `encodeDataTypeBuffer()`).

---

## Architecture & Source Files

| File(s) | Description |
| :--- | :--- |
| `rIOImage.h/.cc` | `rapio::IOImage` (`IODataType` plugin subclass) exporting `createRAPIOIO`. Performs one-time thread-safe `InitializeMagick()` via `std::call_once`, reads images via `IOURL::read()` + `Magick::Blob`, paints `ImageDataType` or `ColorMap`-backed `DataGrid` objects via `buildMagickImage()`, and writes raw float `mrmstile` outputs. |
| `rImageDataTypeImp.h/.cc` | `ImageDataType` implementation stub (currently not listed in `CMakeLists.txt`). |
| `CMakeLists.txt` | Builds `librapioimage.so` when `find_package(Magick)` succeeds, defining `HAVE_MAGICK`, `MAGICKCORE_HDRI_ENABLE=0`, and `MAGICKCORE_QUANTUM_DEPTH=16`. |

---

## Capabilities & Behavior

- **Reading (`readImageDataType`)**: Reads raw bytes via `IOURL::read()`, decodes with `Magick::Image(Magick::Blob)`, and normalizes pixels from 16-bit quantum depth to an 8-bit 4-channel RGBA `ImageDataType`.
- **Writing (Magick formats)**:
  - **Branch A (`ImageDataType`)**: Uses the 3D byte RGBA array (`Constants::PrimaryDataName`).
  - **Branch B (Scientific `DataGrid`)**: Uses the 2D float array (`Constants::PrimaryDataName`) painted through `grid->getColorMap()`.
  - Supports both file output (`encodeDataType`) and in-memory encoding (`encodeDataTypeBuffer`).
- **Writing (`mrmstile`)**: When `suffix="mrmstile"`, writes the primary 2D float array row-major as raw 32-bit `float` values.

---

## Configuration & Options

In [RAPIOConfig/rapiosettings.xml](../../RAPIOConfig/rapiosettings.xml):

```xml
<io names="image" module="librapioimage.so">
  <output mode="full" suffix="png" />
</io>
```

| `IOConfig` Key | Default | Description |
| :--- | :--- | :--- |
| `suffix` | `"png"` | Output format passed to Magick (e.g., `png`, `jpg`), or `mrmstile` for raw float tiles. |
| `quality` | `95` | Image quality/compression parameter. Note: in `encodeDataType()`, when `suffix="png"` and `quality` is present, it is currently overridden to `"10"` for fast tile compression. |
| `indexed` | *(unset)* | When `"true"`, quantizes output to 256 colors without dithering (8-bit indexed). |

---

## Building

- **CMake toggle**: `RAPIO_BUILD_IMAGE_MODULE` (default `YES`).
- **Dependencies**: [GraphicsMagick](http://www.graphicsmagick.org/) or [ImageMagick](https://imagemagick.org/) C++ (`Magick++`) library, located via `find_package(Magick)`. If not found, the module is skipped with a CMake note.
