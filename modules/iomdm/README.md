# modules/iomdm — NEXRAD ORPG MDM (Model Data Message) Reader (Alpha)

## Overview

`modules/iomdm` (`librapiomdm.so`, factory name `mdm`) is an alpha RAPIO I/O plugin for reading NEXRAD ORPG Model Data Message (MDM, RPG Message Type 29 / `RPGP_ext_data_t`) files. These files contain localized RAP/RUC model cutouts centered on a NEXRAD radar site on a Lambert Conformal grid.

Architecture mirrors `modules/ionexrad`:
- `rIOMDM.h/.cc` — `rapio::IOMDM` (`IODataType` plugin subclass) + `createRAPIOIO` factory export.
- `rMDMFileReader.h/.cc` — `rapio::MDMFileReader` reading via `IOURL::read()` or an in-memory `std::vector<char>` buffer and packaging fields into RAPIO `DataGrid` objects inside a `MultiDataType`.
- `rMDMDecoder.h/.cc` — `rapio::MDMDecoder` handling LDM deframing, BZIP2/ZLIB decompression, ORPG Message 29 unwrapping, and RFC 4506 XDR `RPGP_ext_data_t` decoding.

---

## Discovered Binary Layout (`webexample/KAKQ20200815_165737_V06_MDM`)

Total file size on disk: **617,133 bytes**.

1. **Optional 24-byte AR2V Volume Header**:
   - **Absent** in `KAKQ20200815_165737_V06_MDM` (file starts directly at offset 0 with LDM framing).
   - If present (`AR2V` or `ARCHIVE2` magic at byte 0), `MDMDecoder` extracts the 4-character ICAO site ID at bytes `20..23` and skips the 24-byte header.
   - Note: Site ID (`KAKQ`) is not embedded inside the MDM XDR payload; it is obtained from an optional 24-byte AR2V header, `IOConfig` (`radar`/`site`/`s`), or the filename prefix.

2. **Outer LDM Framing + BZIP2 Stream**:
   - Bytes `0..3`: Big-endian signed 32-bit record length (`0x00096AA9` = `617,129`, so `4 + 617,129 = 617,133`). Negative lengths in LDM end-of-volume records are handled via `abs(int32)`.
   - Bytes `4..617132`: Outer BZIP2 stream (`BZh91AY&SY...`) decompressing to **614,938 bytes**.

3. **NEXRAD ORPG Message 29 Envelope (614,938 bytes, big-endian)**:
   - Bytes `0..11` (12 bytes): CTM header (zeros).
   - Bytes `12..27` (16 bytes): NEXRAD Message Header:
     - `12..13`: `msg_size` (`uint16`) = `0xFFFF` (unsegmented large message).
     - `14`: `channel_id` (`uint8`) = `9`.
     - `15`: `message_type` (`uint8`) = `29` (`0x1D`, Model Data Message).
     - `16..17`: `id_seq_num` (`uint16`) = `0`.
     - `18..19`: `julian_date` (`uint16`) = `0`.
     - `20..23`: `msecs_of_day` (`uint32`) = `0`.
     - `24..27`: `total_msg_size` (`uint32`) = `614,926` (`= 614,938 - 12`).
   - Bytes `28..39` (12 bytes): ORPG Message 29 Compression Wrapper:
     - `28..29`: divider (`uint16`) = `0xFFFF`.
     - `30..31`: sub-header code (`uint16`) = `0x0004`.
     - `32..35`: `compression_method` (`uint32`) = `1` (`0` = uncompressed, `1` = BZIP2, `2` = ZLIB).
     - `36..39`: `uncompressed_size` (`uint32`) = `2,418,700` (`0x0024E80C`).
   - Bytes `40..614937` (614,898 bytes): Inner BZIP2 stream (`BZh91AY&SY...`) decompressing to **2,418,700 bytes**.

4. **Generic External Data Product (`RPGP_ext_data_t`, 2,418,700 bytes)**:
   - Bytes `0..7` (8 bytes): Packet prefix:
     - `packet_code` (`uint16`) = `29` (`0x001D`).
     - `reserved` (`uint16`) = `0`.
     - `xdr_length` (`uint32`) = `2,418,692` (`= 2,418,700 - 8`).
   - Bytes `8..2418699`: Standard RFC 4506 **XDR** (big-endian; strings encoded as `uint32 len` + ASCII bytes + `(4 - len % 4) % 4` zero-pad bytes):
     - `name` = `"Env Grid Data"`, `description` = `"Environmental Gridded Data"`.
     - `product_id` = `99`, `product_type` = `7` (`RPGP_EXTERNAL`), `gen_time` = `1597510800` (`2020-08-15 17:00:00 UTC`).
     - 7 × `uint32` zero words (28 bytes: `spare[5]`, `compress_type`, `size_decompressed`).
     - `numof_prod_params` (`uint32` = `16`) + XDR array length (`16`), followed by 16 `(id, attrs)` pairs:
       - `numYpts = 60`, `numXpts = 60`
       - `proj = "Lambert Conformal"`, `coord_system = "Cartesian"`
       - `mod_name = "RUC 13km"`, `forecast_hr = 2`
       - `mod_run_date = "20200815"`, `mod_run_time = "15:00:00"`
       - `val_date = "20200815"`, `val_time = "17:00:00"`
       - `lat_tang_pt = 25.0`, `lon_tang_pt = -95.0`
       - `lat_lower_left = 33.866476`, `lon_lower_left = -81.794145`
       - `lat_upper_right = 39.893772`, `lon_upper_right = -71.911043`
     - `numof_components` (`uint32` = `166`) + XDR array length (`166`), each component (`RPGP_grid_t`):
       - `ptr_flag` (`uint32` = `1`), `comp_type` (`uint32` = `2` = `RPGP_GRID_COMP`), `n_dimensions` (`2`), `dims` = `[60, 60]`, `grid_type` (`2`).
       - `comp_params[0]`: `id = "Level"`, `attrs = "name=Pressure Level;units=mb;type=float;value=<mb>;"` (or `"name=Surface Level;units=;type=float;value=0.000000;"`).
       - `data.attrs`: variable metadata string (e.g., `"name=Temperature;units=K;type=float;"`).
       - `data_len` (`uint32` = `3600`) followed by `3600` big-endian IEEE-754 `float` values in row-major `[y][x]` order (South-to-North for `y = 0..59`, West-to-East for `x = 0..59`).

5. **Decoded Fields in Sample File (166 components = 5 × 33 + 1)**:
   - 3D variables on 33 pressure levels (`1000` down to `100` mb):
     - `GeopotentialHeight` (`m`, raw `"Geopotential Height"`)
     - `RelativeHumidity` (`%`, raw `"Relative Humidity"`)
     - `Temperature` (`K`, raw `"Temperature"`)
     - `Uwind` (`m/s`, raw `"U Wind Component"`)
     - `Vwind` (`m/s`, raw `"V Wind Component"`)
   - 2D surface variable (`Surface Level`, `0.0`):
     - `SfcPressure` (`Pa`, raw `"Pressure"`)
   - Note: `SfcTemperature` is not present in `KAKQ20200815_165737_V06_MDM`, though the generic parser decodes it (and any other 2D/3D variables) automatically when present.

---

## Alpha Packaging & Phase 2 Roadmap

- **Alpha Packaging**:
  - 3D variables are packaged as `DataGrid` (`["Pressure", "Y", "X"]`, dimensions `33 × 60 × 60`) with a 1D `"Pressure"` coordinate array (`mb`).
  - 2D surface variables are packaged as `DataGrid` (`["Y", "X"]`, dimensions `60 × 60`).
  - All grids are placed in a `MultiDataType` and returned via `MultiDataType::Simplify(multi)`.
- **Phase 2 TODOs**:
  - Implement Lambert Conformal → Lat/Lon coordinate computation (`Latitude`/`Longitude` 2D arrays) and resampling/reprojection.
  - Integrate generalized pressure/height vertical coordinates into RAPIO without altering `LatLonHeightGrid` in alpha.
