# RAPIO Synthetic Data Generators (`base/generator`)

`base/generator` is RAPIO's plugin-based synthetic data generation framework. It replaces the retired `rMakeFakeRadarData` CLI utility and MRMS `create_synthetic_input` tool, allowing any RAPIO algorithm to consume synthetic polar radar (`RadialSet`) or gridded (`LatLonGrid`) streams directly via `-i "fake=..."` (or `fake://...`) without pre-generating files on disk — or write synthetic datasets to disk using `rcopy`.

## Architecture ("What Is This?")

```text
  -i "fake=radar/KTLX?vcp=212&volumes=1"
                     │
                     ▼
        ┌─────────────────────────┐
        │       FakeIndex         │  base/index/rFakeIndex.{h,cc}
        │  (archive / realtime)   │
        └────────────┬────────────┘
                     │ 1. IOFakeDataType::createGenerator(spec)
                     │ 2. registerInstance(gen) -> "@<id>"
                     ▼
        ┌─────────────────────────┐
        │  IOFakeDataGenerator    │  base/generator/rIOFakeDataGenerator.{h,cc}
        │  (factory + base class) │  ├─ RadarGenerator ("radar")
        └────────────┬────────────┘  └─ GridGenerator  ("grid")
                     │ 3. generateRecords(step, time, "@<id>")
                     ▼
          Record(["fake", "@<id>", "step=0;elev=0.50;prod=Reflectivity"])
                     │ 4. Lazy materialization when algorithm reads Record
                     ▼
        ┌─────────────────────────┐
        │    IOFakeDataType       │  base/rIOFakeDataType.{h,cc}
        │ (read-only IODataType)  │  resolves "@<id>" -> gen->createDataType(rec)
        └─────────────────────────┘
```

* **`FakeIndex`** (`base/index/rFakeIndex.{h,cc}`): `IndexType` for `fake=` and `fake://`. Creates a stateful `IOFakeDataGenerator`, registers it under an `@<id>` token via `IOFakeDataType::registerInstance()`, and emits lightweight `Record`s in archive (`-r old`) and/or realtime (`-r new`, `-r all`) modes.
* **`IOFakeDataGenerator`** (`base/generator/rIOFakeDataGenerator.{h,cc}`): Abstract base class, `FakeSpec` parser, and shared query/timestamp/payload helpers. Stateless prototypes are registered in `Factory<IOFakeDataGenerator>`. Calling `create(const FakeSpec&)` returns a fresh stateful instance per index, so multiple concurrent `-i "fake=..."` inputs remain isolated.
* **`IOFakeDataType`** (`base/rIOFakeDataType.{h,cc}`): Read-only `IODataType` registered under `"fake"`. Resolves `@<id>` tokens back to the owning generator instance (or constructs a one-off instance for direct `IODataType::read(..., "fake")` calls) and lazily calls `createDataType(rec)` when a `Record` is materialized.
* **Built-in generators**:
  * `RadarGenerator` (`base/generator/rRadarGenerator.{h,cc}`) — registered as `radar`, emits `RadialSet`.
  * `GridGenerator` (`base/generator/rGridGenerator.{h,cc}`) — registered as `grid`, emits `LatLonGrid`.

---

## Quick Start (CLI Examples)

### Spec Syntax

`IOFakeDataGenerator::parseSpec()` accepts:

```text
fake=<generator>[/<target>][?key=val&...]
fake://<generator>[/<target>][?key=val&...]   # auto-detected without fake= prefix
fake=<generator>:<target>[?key=val&...]       # legacy colon form
```

Always quote the argument in bash/zsh because `?` and `&` are shell metacharacters. To list all registered generators and their live help strings, run:

```bash
rwatch --help i
# or
rcopy --help i
```

### Examples

* **Inspect a synthetic radar volume:**
  ```bash
  rwatch -i "fake=radar/KTLX?vcp=212&volumes=1"
  ```
* **Write synthetic radar sweeps to NetCDF or HMRG:**
  ```bash
  rcopy -i "fake=radar/KTLX?vcp=212&volumes=1" -o /tmp/fake_ktlx
  rcopy -i "fake=radar/KTLX?vcp=212&volumes=1" -o hmrg=/tmp/fake_ktlx_hmrg
  ```
* **Realtime streaming with fast wall-clock pacing:**
  ```bash
  rwatch -r new -i "fake=radar/KTLX?elevs=0.5,1.5&poll_ms=500"
  ```
* **Two radars observing the same 3D storm cell (e.g., for fusion testing):**
  ```bash
  rwatch \
    -i "fake=radar/R1?lat=35.33&lon=-97.28&alt=0.37&elevs=0.5,2.5,5.0&gates=120&gw=1000&range=120&az=2.0&pattern=cell&cell_lat=35.6&cell_lon=-97.0&cell_alt=3.0&cell_r=20&cell_h=4&peak=60" \
    -i "fake=radar/R2?lat=35.24&lon=-96.80&alt=0.37&elevs=0.5,2.5,5.0&gates=120&gw=1000&range=120&az=2.0&pattern=cell&cell_lat=35.6&cell_lon=-97.0&cell_alt=3.0&cell_r=20&cell_h=4&peak=60"
  ```
* **Terrain blockage with `BeamBlockage` and `HybridScan`:**
  ```bash
  rcopy -i "fake=radar/KTLX?elevs=0.5,2.5,6.0&val=30&terrain=2me:/path/to/dem.nc&twoway=1&products=Reflectivity,BeamBlockage,HybridScan" -o /tmp/fake_terrain
  ```
* **Moving/growing synthetic `LatLonGrid` storm:**
  ```bash
  rcopy -i "fake=grid?nw=37,-100&se=33,-95&res=0.05&pattern=storm&u=15&v=5&count=10" -o /tmp/fake_grid
  ```

---

## Common URL Options (All Generators)

Parsed by `IOFakeDataGenerator::parseCommonOptions()`:

| Option | Type / Format | Default | Description |
| :--- | :--- | :--- | :--- |
| `start` | Timestamp or `now` | `2026-02-24 21:00:00` | Start timestamp. Supported formats: `now`, `YYYYMMDD-HHMMSS.mmm`, `YYYYMMDD-HHMMSS`, `YYYY-MM-DDTHH:MM:SSZ`, `YYYY-MM-DDTHH:MM:SS`, `YYYY-MM-DD HH:MM:SS`. |
| `end` | Timestamp | *(unset)* | Optional archive end time. Archive stops when `nextTime > end` (and also stops at `count` if both `end` and `count` are specified). |
| `count` | Non-negative integer | base: `14`, `grid`: `10`, `radar`: `elevations.size()` | Number of archive steps to emit (for `radar`, defaults to 1 full volume). |
| `dt` | Double (seconds, `> 0`) | `radar`: `21`, `grid`: `300` | Simulated time step between consecutive records. |
| `poll_ms` | Double (ms, `> 0`) | same as `dt` | Wall-clock timer interval for realtime mode (`FakeIndex` clamps to `>= 10` ms). |
| `seed` | `uint32_t` | `42` | RNG seed for deterministic patterns (`testgrid`, `noise`). |
| `products` | Comma-separated list | generator default | Product names to emit per step. |

### Archive vs Realtime Modes

In `FakeIndex::initialRead(bool realtime, bool archive)`:
* **Archive (`-r old`)**: Loops from `getStartTime()` stepping by `dt` while `hasMoreArchive(stepIndex, t)` is true.
* **Realtime (`-r new`)**: Emits one initial step immediately (at `start=` if explicitly provided, otherwise `Time::ClockTime()`), then schedules a repeating `EventTimer` every `poll_ms` emitting records stamped with `Time::ClockTime()`.
* **All (`-r all`)**: Runs the archive loop first, then starts the repeating realtime timer without duplicating the initial step.

---

## Built-in Generators Reference

### `radar` (`RadarGenerator` — `rRadarGenerator.{h,cc}`)

Generates polar `RadialSet` sweeps.

#### Target & Location
* `radar/<SITE>` (or `site=` / `radar=`): Radar identifier (default `KTLX`). Looked up in `ConfigRadarInfo` unless both `lat=` and `lon=` are supplied.
* `lat=`, `lon=`: Override station latitude/longitude (degrees; both must be provided together).
* `alt=`: Override station altitude (km, default `0.0`).

#### Scan Strategy
* `vcp=`: Comma-separated list of NEXRAD VCP presets (default `212`). Supported VCPs: `11`, `12`, `21`, `31`, `32`, `35`, `212`, `215`.
* `elevs=`: Explicit comma-separated list of elevation angles in degrees (overrides `vcp=`).
* `volumes=`: Number of full volumes to emit in archive mode (default `1`).

#### Geometry
| Option | Default | Description |
| :--- | :--- | :--- |
| `bw` | `ConfigRadarInfo` or `1.0` | Beamwidth (degrees). |
| `az` | `1.0` | Azimuthal spacing (degrees). |
| `az_offset` | `0.0` | Starting azimuth offset (degrees). |
| `gw` | `250.0` | Gate width (meters). |
| `range` | `250.0` | Max range (km). |
| `gates` | computed from `range` / `gw` | Explicit gate count; overrides `range`. |
| `firstgate` | `0.0` | Distance to first gate (meters). |

#### Patterns (`pattern=`)
* `gradient` *(default when `terrain` is unset)*: Linear range ramp from `val_min` (`0.0`) to `val_max` (`60.0`).
* `constant` *(default when `terrain` is set)*: Uniform value `val` (`30.0`).
* `testgrid`: Deterministic per-gate test pattern (`g % 3 == 0 -> g + 20`, `g % 3 == 1 -> r`, `g % 3 == 2 -> uniform(0, 60)` seeded by `seed + stepIndex`).
* `missing`: All `Constants::MissingData`.
* `sparse_elev`: Legacy elevation-keyed fill values (`0.5° -> 5`, `3.1° -> 8`, `4.0° -> 10`, `5.1° -> 12`, `8.0° -> 15`, `19.5° -> 50`; all other tilts `MissingData`).
* `cell`: 3D Gaussian storm cell evaluated along beam paths.
  * `cell_lat=`, `cell_lon=`: Initial storm center (default: 50 km NE of radar).
  * `cell_alt=`: Storm core altitude in km (default `4.0`).
  * `cell_r=`: Horizontal Gaussian radius in km (default `25.0`).
  * `cell_h=`: Vertical Gaussian radius in km (default `4.0`).
  * `u=`, `v=`: Eastward / northward advection speed in m/s (default `0.0`).
  * `peak=`: Peak value at storm center (default `60.0`).
  * `bg=`: Background value outside the storm (default `Constants::MissingData`).

#### Terrain & Special Products
* `terrain=<lak|2me>:<dem_dir_or_file>` (or `<dem_dir_or_file>`, defaults to `lak`): Load a DEM `LatLonGrid` and compute per-gate terrain blockage. If a directory is given, resolves `<SITE>.nc` or `<SITE>.nc.gz`.
* `twoway=<0|1>`: Apply two-way power loss `1 - (1 - cbb)^2` (default `0`).
* `block_thresh=<0..1>`: Maximum effective blockage threshold used when selecting `HybridScan` tilts (default `0.5`).
* `products=`: Comma-separated list (default `Reflectivity`). Special products:
  * `BeamBlockage`: Emitted per tilt (requires `terrain=`).
  * `HybridScan`: Emitted once at the end of each volume (requires `terrain=`).
* `units=`: Units string for primary product (default `dBZ`).

---

### `grid` (`GridGenerator` — `rGridGenerator.{h,cc}`)

Generates 2D `LatLonGrid` products.

#### Domain & Metadata
| Option | Default | Description |
| :--- | :--- | :--- |
| `nw` | `37,-100` | Northwest corner `lat,lon` (degrees). |
| `se` | `33,-95` | Southeast corner `lat,lon` (degrees). |
| `res` | `0.05` | Grid spacing `dlat[,dlon]` (degrees). |
| `alt` | `0.0` | Altitude in km (formatted as subtype `{:05.2f}`). |
| `type` | `Reflectivity` | Primary product name (overridden by first entry in `products=`). |
| `units` | `dBZ` | Units string. |
| `colormap` | product name | ColorMap data attribute. |
| `products` | `[type]` | Comma-separated list of product names to emit per step. |

#### Patterns (`pattern=`)
* `storm` *(default)*: Advecting/growing 2D Gaussian ellipse.
  * `lat=`, `lon=`: Initial storm center (default: domain center).
  * `rx=`, `ry=`: East-west / north-south Gaussian radius in km (default `40.0`, `25.0`).
  * `u=`, `v=`: Eastward / northward advection speed in m/s (default `10.0`, `5.0`).
  * `gx=`, `gy=`: Multiplicative radius growth per step, e.g. `0.05` (default `0.0`).
  * `peak=`: Peak value at ellipse center (default `55.0`).
  * `bg=`: Background value (default `Constants::MissingData`).
* `constant`: Uniform value `val` (`30.0`).
* `gradient`: Linear `0..60` ramp across latitude and longitude.
* `checker`: Checkerboard of `checker` cell width (default `4`), alternating `val` and `0.0`.
* `noise`: Deterministic uniform `[0, 60]` seeded by `seed + stepIndex`.
* `missing`: All `Constants::MissingData`.

---

## Programmatic C++ Usage

### Direct Single-Object Read

```cpp
#include <rIODataType.h>
#include <rLatLonGrid.h>
#include <rRadialSet.h>

auto rs = rapio::IODataType::read<rapio::RadialSet>(
  "radar/KTLX?elevs=0.5&pattern=cell", "fake");

auto grid = rapio::IODataType::read<rapio::LatLonGrid>(
  "grid?pattern=checker&checker=2&val=42", "fake");
```

### Index Stream

```cpp
#include <rIOIndex.h>

auto idx = rapio::IOIndex::createIndex(
  "fake", "radar/KTLX?vcp=212&volumes=1&gates=100");
idx->setRecordCallback([](const rapio::Record& rec) {
  auto dt = rec.createObject();
  // process dt...
});
idx->initialRead(/*realtime=*/false, /*archive=*/true);
```

### Strongly Typed Config Structs

Both `RadarGenerator` and `GridGenerator` expose a `Config` struct with a static `create(const Config&)` factory method:

```cpp
#include <rGridGenerator.h>
#include <rRadarGenerator.h>

rapio::RadarGenerator::Config rcfg;
rcfg.radarName = "KTLX";
rcfg.elevations = { 0.5f, 1.5f };
auto rgen = rapio::RadarGenerator::create(rcfg);

rapio::GridGenerator::Config gcfg;
gcfg.pattern = "storm";
auto ggen = rapio::GridGenerator::create(gcfg);
```

See [rTestFakeGenerator.cc](file:///home/dyolf/RAPIO_INSTALL/RAPIO/tests/rTestFakeGenerator.cc) for complete end-to-end examples (including multi-radar isolation, 3D storm cells, terrain blockage, grid advection, and realtime timers).

---

## How to Add a New Generator

1. **Create `base/generator/rMyGenerator.h` and `base/generator/rMyGenerator.cc`** inheriting from `rapio::IOFakeDataGenerator`:

   ```cpp
   #include <rFactory.h>
   #include <rIOFakeDataGenerator.h>

   namespace rapio {

   class MyGenerator : public IOFakeDataGenerator {
   public:
     static void introduceSelf()
     {
       Factory<IOFakeDataGenerator>::introduce("mygen", std::make_shared<MyGenerator>());
     }

     std::string getHelpString() const override
     {
       return "Synthetic mygen stream. Example: fake=mygen/target?count=5";
     }

     std::shared_ptr<IOFakeDataGenerator> create(const FakeSpec& spec) const override
     {
       auto inst = std::make_shared<MyGenerator>();
       // Set generator-specific defaults BEFORE parseCommonOptions(spec)
       inst->myStepInterval = TimeDuration::Seconds(60);
       inst->myCount        = 5;
       if (!inst->parseCommonOptions(spec)) {
         return nullptr;
       }
       // Parse custom options using getQueryString / getQueryDouble /
       // getQueryInt / getQuerySizeT / getQueryBool / parseCommaList.
       // Return nullptr on invalid options.
       return inst;
     }

     std::vector<Record> generateRecords(
       size_t stepIndex, const Time& time, const std::string& instanceToken) override
     {
       const std::string payload = fmt::format("step={}", stepIndex);
       return { makeFakeRecord(instanceToken, payload, time, "MyProduct", "00.00", "MYSRC") };
     }

     std::shared_ptr<DataType> createDataType(const Record& rec) const override
     {
       // Decode rec.getParams()[2] using parsePayload(...) and construct DataType.
       // Keep const and thread-safe (guard any lazy caches with a std::mutex).
       return nullptr;
     }
   };

   } // namespace rapio
   ```

   Optional schedule overrides on `IOFakeDataGenerator`: `hasMoreArchive()`, `getStepInterval()`, and `getPollInterval()`.

2. **Register it** in `IOFakeDataType::ensureInitialized()` in `base/rIOFakeDataType.cc`:
   * `#include "rMyGenerator.h"`
   * Call `MyGenerator::introduceSelf();` inside `std::call_once(...)`.
   * *(External plugins or tests can also call `Factory<IOFakeDataGenerator>::introduce(...)` directly at runtime.)*

3. **Add `generator/rMyGenerator.cc` to `base/CMakeLists.txt`** next to `generator/rGridGenerator.cc` and `generator/rRadarGenerator.cc`. (`base/generator` is already on the target include path.)

4. **Add unit tests** in `tests/rTestFakeGenerator.cc` covering `IOFakeDataGenerator::parseSpec()`, `IOFakeDataType::introduceHelp()`, `IOIndex::createIndex("fake", ...)`, and `IODataType::read(..., "fake")`, and verify CLI help output with `rwatch --help i`.

---

## Notes & Gotchas

* **Shell quoting**: Always quote `-i "fake=..."` in bash/zsh so `?` and `&` are not interpreted by the shell.
* **Read-only builder**: `IOFakeDataType::encodeDataType()` always returns `false`; you cannot write to `-o fake=...`. Use `rcopy` to serialize synthetic streams to NetCDF, HMRG, etc.
* **Terrain-dependent products**: `BeamBlockage` and `HybridScan` are silently omitted unless `terrain=` is set and loads a valid DEM.
* **Lazy materialization lifetime**: `FakeIndex` stores generators in a weak-pointer registry keyed by `@<id>`. If a `FakeIndex` is destroyed before its emitted `Record`s are materialized, those `@<id>` tokens expire and `createDataType()` will fail.
