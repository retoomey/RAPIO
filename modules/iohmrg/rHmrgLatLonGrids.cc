#include "rHmrgLatLonGrids.h"

#include "rOS.h"
#include "rLatLonGrid.h"
#include "rLatLonHeightGrid.h"
#include "rLLHGridN2D.h"
#include "rBinaryIO.h"

#include <cmath>
#include <limits>

using namespace rapio;

void
HmrgLatLonGrids::introduceSelf(IOHmrg * owner)
{
  std::shared_ptr<IOSpecializer> io = std::make_shared<HmrgLatLonGrids>();

  // DataTypes we handle
  owner->introduce("LatLonGrid", io);
  owner->introduce("SparseLatLonGrid", io);

  // We handle 3D directly as well
  owner->introduce("LatLonHeightGrid", io);
  owner->introduce("SparseLatLonHeightGrid", io);
}

std::shared_ptr<DataType>
HmrgLatLonGrids::read(IOConfig& config)
{
  StreamBuffer * g = IOHmrg::keyToStreamBuffer(config);

  if (g != nullptr) {
    int dataYear;
    try{
      dataYear = std::stoi(config.get("DataYear"));
    } catch (const std::exception&) {
      dataYear = Time().getYear();
    }
    return readLatLonGrids(*g, dataYear);
  } else {
    fLogSevere("Invalid stream buffer pointer, cannot read");
  }
  return nullptr;
}

bool
HmrgLatLonGrids::write(
  std::shared_ptr<DataType> dt,
  IOConfig                  & keys)
{
  bool success     = false;
  StreamBuffer * g = IOHmrg::keyToStreamBuffer(keys);

  if (g != nullptr) {
    auto latlonarea = std::dynamic_pointer_cast<LatLonArea>(dt);
    if (latlonarea != nullptr) {
      success = writeLatLonGrids(*g, latlonarea);
    }
  } else {
    fLogSevere("Invalid stream buffer pointer, cannot write");
  }

  return success;
}

std::shared_ptr<DataType>
HmrgLatLonGrids::readLatLonGrids(StreamBuffer& g, const int year)
{
  // Time
  Time time = g.readTime(year);

  // Dimensions
  const int num_x = g.readInt(); // 25-28
  const int num_y = g.readInt(); // 29-32
  const int num_z = g.readInt(); // 33-36

  constexpr int kMaxLevels = 10000;

  if ((num_x <= 0) || (num_y <= 0) || (num_z <= 0) || (num_z > kMaxLevels)) {
    fLogSevere("HMRG LatLonGrid invalid dimensions: {} x {} x {}", num_x, num_y, num_z);
    return nullptr;
  }

  const size_t nx = static_cast<size_t>(num_x);
  const size_t ny = static_cast<size_t>(num_y);
  const size_t nz = static_cast<size_t>(num_z);
  constexpr size_t kMaxElements = IOHmrg::MAX_HMRG_PAYLOAD_BYTES / sizeof(short int);

  if ((nx > (kMaxElements / ny)) || ((nx * ny) > (kMaxElements / nz))) {
    fLogSevere("HMRG LatLonGrid dimensions overflow max payload bound: {} x {} x {}",
      num_x, num_y, num_z);
    return nullptr;
  }

  // Projection
  const std::string projection = g.readString(4); // 37-40

  (void) projection;

  int map_scale = g.readInt(); // 41-44

  if (map_scale == 0) {
    fLogSevere("HMRG map_scale is zero, forcing to 1000. Is data corrupt?");
    map_scale = 1000;
  }

  g.readScaledInt(static_cast<float>(map_scale));                          // 45-48 (lat1)
  g.readScaledInt(static_cast<float>(map_scale));                          // 49-52 (lat2)
  g.readScaledInt(static_cast<float>(map_scale));                          // 53-56 (lon)
  const float lonNWDegs1 = g.readScaledInt(static_cast<float>(map_scale)); // 57-60
  const float latNWDegs1 = g.readScaledInt(static_cast<float>(map_scale)); // 61-64

  // Manually scale since scale after the values
  g.readInt();                   // 65-68 (xy_scale - deprecated)
  const int temp1 = g.readInt(); // 69-72
  const int temp2 = g.readInt(); // 73-76
  int dxy_scale   = g.readInt(); // 77-80

  if (dxy_scale == 0) {
    fLogSevere("HMRG dxy_scale is zero, forcing to 100000. Is data corrupt?");
    dxy_scale = 100000;
  }
  const float lonSpacingDegs = static_cast<float>(temp1) / static_cast<float>(dxy_scale);
  const float latSpacingDegs = static_cast<float>(temp2) / static_cast<float>(dxy_scale);

  if ((lonSpacingDegs <= 0.0f) || (latSpacingDegs <= 0.0f) ||
    !std::isfinite(lonSpacingDegs) || !std::isfinite(latSpacingDegs))
  {
    fLogSevere("HMRG invalid grid spacing: ({}, {})", latSpacingDegs, lonSpacingDegs);
    return nullptr;
  }

  // HMRG uses center of cell for northwest corner, while we use the actual northwest corner
  // or actual top left of the grid cell.
  const float lonNWDegs = lonNWDegs1 - (0.5f * lonSpacingDegs);
  const float latNWDegs = latNWDegs1 + (0.5f * latSpacingDegs);

  // Read the height levels, scaled by z_scale (endian-safe on big-endian too)
  std::vector<int> levels(nz);

  g.readVector(levels.data(), nz * sizeof(int));
  for (size_t i = 0; i < nz; ++i) {
    ON_BIG_ENDIAN(OS::byteswap(levels[i]));
  }

  int z_scale = g.readInt();

  if (z_scale == 0) {
    fLogSevere("HMRG z_scale is zero, forcing to 1. Is data corrupt?");
    z_scale = 1;
  }
  std::vector<float> heightMeters(nz);

  for (size_t i = 0; i < nz; i++) {
    heightMeters[i] = static_cast<float>(levels[i]) / static_cast<float>(z_scale);
  }

  // Read the placeholder array
  std::vector<int> placeholder(10);

  g.readVector(placeholder.data(), 10 * sizeof(int));

  // Get the variable name and units
  std::string varName = g.readString(20);
  std::string varUnit = g.readString(6);

  // Convert HMRG names etc to w2 expected
  std::string orgName = varName;

  IOHmrg::HmrgToW2Name(varName, varName);
  fLogDebug("Convert: {} to {}", orgName, varName);

  // Scale for scaling data values
  int dataScale = g.readInt();

  if (dataScale == 0) {
    fLogSevere("Data scale in hmrg is zero, forcing to 1.  Is data corrupt?");
    dataScale = 1;
  }

  const int dataMissingValue = g.readInt();

  // Read number and names of contributing radars
  const int numRadars      = g.readInt();
  constexpr int kMaxRadars = 10000;

  if ((numRadars < 0) || (numRadars > kMaxRadars)) {
    fLogSevere("HMRG invalid contributing radar count: {}", numRadars);
    return nullptr;
  }
  std::vector<std::string> radars;

  radars.reserve(static_cast<size_t>(numRadars));

  for (int i = 0; i < numRadars; i++) {
    radars.push_back(g.readString(4));
  }

  LLH location(latNWDegs, lonNWDegs, heightMeters[0] / 1000.0f); // takes kilometers...

  const long long scaledMissingLL =
    static_cast<long long>(dataMissingValue) * static_cast<long long>(dataScale);
  const int dataMissing =
    ((scaledMissingLL >= std::numeric_limits<short int>::min()) &&
    (scaledMissingLL <= std::numeric_limits<short int>::max())) ?
    static_cast<int>(scaledMissingLL) :
    std::numeric_limits<int>::min();
  const int dataUnavailable = IOHmrg::resolveScaledNoCoverage(orgName, varUnit, dataScale);

  // Read in the data from file
  const size_t count = nx * ny * nz;
  std::vector<short int> rawBuffer(count);

  g.readVector(rawBuffer.data(), count * sizeof(short int));

  // Handle single layer
  size_t at = 0;

  if (nz == 1) {
    fLogInfo("HMRG reader: --Single layer LatLonGrid--");

    auto latLonGridSP = LatLonGrid::Create(
      varName,
      varUnit,
      location, // using height 0 as location
      time,
      latSpacingDegs,
      lonSpacingDegs,
      ny, // num_lats
      nx  // num_lons
    );

    LatLonGrid& grid = *latLonGridSP;
    grid.setReadFactory("netcdf"); // Default would call us to write

    auto array = grid.getFloat2D(Constants::PrimaryDataName);
    auto& data = array->ref();

    // NOTE: flipped order from RadialSet array if you try to merge the code
    for (size_t j = 0; j < ny; ++j) {
      const size_t jflip = ny - j - 1;
      for (size_t i = 0; i < nx; ++i) {
        data[jflip][i] =
          IOHmrg::fromHmrgValue(rawBuffer[at++], dataUnavailable, dataMissing,
            static_cast<float>(dataScale));
      }
    }
    return latLonGridSP;
  } else {
    fLogInfo("HMRG reader: --Multi layer LatLonGrid--");

    auto latLonHeightGridSP = LatLonHeightGrid::Create(
      varName,
      varUnit,
      location, // using height 0 as location
      time,
      latSpacingDegs,
      lonSpacingDegs,
      ny, // num_lats
      nx, // num_lons
      nz  // num layers
    );

    LatLonHeightGrid& grid = *latLonHeightGridSP;
    grid.setReadFactory("netcdf"); // Default would call us to write

    // Heights are stored in the layers
    const auto layerSize = grid.getNumLayers();
    for (size_t i = 0; i < layerSize; i++) {
      grid.setLayerValue(i, static_cast<int>(std::lround(heightMeters[i])));
    }

    auto array = grid.getFloat3D(Constants::PrimaryDataName);
    auto& data = array->ref();
    for (size_t z = 0; z < nz; ++z) {
      for (size_t j = 0; j < ny; ++j) {
        const size_t jflip = ny - j - 1;
        for (size_t i = 0; i < nx; ++i) {
          data[z][jflip][i] = IOHmrg::fromHmrgValue(rawBuffer[at++], dataUnavailable,
              dataMissing,
              static_cast<float>(dataScale));
        }
      }
    }
    fLogInfo(">>Finished reading full LatLonHeightGrid");

    return latLonHeightGridSP;
  }
} // HmrgLatLonGrids::readLatLonGrids

bool
HmrgLatLonGrids::writeLatLonGrids(StreamBuffer& g, std::shared_ptr<LatLonArea> llgp)
{
  if (llgp == nullptr) {
    return false;
  }
  bool success = false;
  auto& llg    = *llgp;

  // ------------------------------------------------------------------
  // Lookup table information to get scaling, etc.
  // and convert W2 to MRMS binary fields
  std::string units    = llg.getUnits();
  std::string typeName = llg.getTypeName();
  std::string name     = typeName; // name used

  // Defaults if missing in table
  int dataMissingValue         = -99;
  int dataNCValue              = -999;
  int dataScale                = 10;
  SentinelDouble w2Missing     = Constants::MissingData;
  SentinelDouble w2Unavailable = Constants::DataUnavailable;

  // --------------------------
  const int map_scale = 1000;
  const int z_scale   = 1;
  const float lat1    = 30.0f;
  const float lat2    = 60.0f;
  const float lon     = -60.005f;

  const int xy_scale  = 1000;
  const int dxy_scale = 100000;
  // --------------------------

  ProductInfo * pi = IOHmrg::getProductInfo(typeName, units);

  if (pi != nullptr) {
    fLogInfo("(Found) MRMS binary product info for {}/{}", typeName, units);
    name  = pi->varName;
    units = pi->varUnit;
    if ((pi->varScale != 0) && (pi->varScale != static_cast<int>(ProductInfo::UNDEFINED))) {
      dataScale = pi->varScale;
    }
    if (pi->varMissing != ProductInfo::UNDEFINED) {
      dataMissingValue = static_cast<int>(std::lround(pi->varMissing));
    }
    if (pi->varNoCoverage != ProductInfo::UNDEFINED) {
      dataNCValue = static_cast<int>(std::lround(pi->varNoCoverage));
    } else {
      dataNCValue = dataMissingValue;
    }
    if (pi->w2Missing != ProductInfo::UNDEFINED) {
      w2Missing = SentinelDouble(static_cast<int>(std::lround(pi->w2Missing)), 0.00001);
    }
    if (pi->w2NoCoverage != ProductInfo::UNDEFINED) {
      w2Unavailable = SentinelDouble(static_cast<int>(std::lround(pi->w2NoCoverage)), 0.00001);
    }
  } else {
    fLogInfo("No mrms binary product info for {}, using defaults", typeName);
  }
  // End field conversion
  // ------------------------------------------------------------------

  const size_t ny = llg.getNumLats();
  const size_t nx = llg.getNumLons();
  const size_t nz = llg.getNumLayers();

  if ((nx == 0) || (ny == 0) || (nz == 0) ||
    (nx > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (ny > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (nz > static_cast<size_t>(std::numeric_limits<int>::max())))
  {
    fLogSevere("HMRG writer: invalid grid dimensions ({} x {} x {})", nx, ny, nz);
    return false;
  }

  // Time
  g.writeTime(llg.getTime());

  // Dimensions
  g.writeInt(static_cast<int>(nx));
  g.writeInt(static_cast<int>(ny));
  g.writeInt(static_cast<int>(nz));

  // Projection
  const std::string projection = "LL  ";

  g.writeString(projection, 4);

  // Calculate scaled lat/lon spacing values
  const float lonSpacingDegs = llg.getLonSpacing();
  const float latSpacingDegs = llg.getLatSpacing();
  const auto aLoc       = llg.getTopLeftLocationAt(0, 0);
  const float lonNWDegs = static_cast<float>(aLoc.getLongitudeDeg());
  const float latNWDegs = static_cast<float>(aLoc.getLatitudeDeg());

  const int temp1 = static_cast<int>(std::lround(lonSpacingDegs * dxy_scale));
  const int temp2 = static_cast<int>(std::lround(latSpacingDegs * dxy_scale));
  // Shift NW lat/lon to match hmrg convention (center of NW cell)
  const float lonNWDegs1 = lonNWDegs + (0.5f * lonSpacingDegs);
  const float latNWDegs1 = latNWDegs - (0.5f * latSpacingDegs);

  g.writeInt(map_scale);
  g.writeScaledInt(lat1, static_cast<float>(map_scale));
  g.writeScaledInt(lat2, static_cast<float>(map_scale));
  g.writeScaledInt(lon, static_cast<float>(map_scale));
  g.writeScaledInt(lonNWDegs1, static_cast<float>(map_scale));
  g.writeScaledInt(latNWDegs1, static_cast<float>(map_scale));

  g.writeInt(xy_scale);
  g.writeInt(temp1);
  g.writeInt(temp2);
  g.writeInt(dxy_scale);

  for (size_t h = 0; h < nz; h++) {
    const float aHeightMeters = static_cast<float>(llg.getLayerValue(h));
    g.writeInt(static_cast<int>(std::lround(aHeightMeters * z_scale)));
  }
  g.writeInt(z_scale);

  // Write the placeholder array of 10
  for (size_t p = 0; p < 10; ++p) {
    g.writeInt(0);
  }

  // Write the variable name and units
  g.writeString(name, 20);
  g.writeString(units, 6);
  g.writeInt(dataScale);
  g.writeInt(dataMissingValue);

  // Write number and names of contributing radars
  g.writeInt(1);
  const std::string radar = "none";

  g.writeString(radar, 4);

  const size_t totalItems    = nx * ny * nz;
  constexpr size_t kMaxItems = 524288; // ~1 MB chunk buffer
  const size_t bufCap        = std::min(totalItems, kMaxItems);
  std::vector<short int> rawBuffer(bufCap);

  size_t at = 0;

  const long long scaledMissingLL =
    static_cast<long long>(dataMissingValue) * static_cast<long long>(dataScale);
  const long long scaledNCLL =
    static_cast<long long>(dataNCValue) * static_cast<long long>(dataScale);
  const int dataMissing = static_cast<int>(std::clamp<long long>(
      scaledMissingLL,
      std::numeric_limits<short int>::min(),
      std::numeric_limits<short int>::max()));
  const int dataUnavailable = static_cast<int>(std::clamp<long long>(
      scaledNCLL,
      std::numeric_limits<short int>::min(),
      std::numeric_limits<short int>::max()));

  if (auto llgptr = std::dynamic_pointer_cast<LatLonGrid>(llgp)) {
    fLogInfo("HMRG writer: --LatLonGrid--");
    auto& data = llg.getFloat2DRef(Constants::PrimaryDataName);

    const size_t ey = ny - 1;
    for (size_t j = ey; j != SIZE_MAX; --j) {
      for (size_t i = 0; i < nx; ++i) {
        rawBuffer[at] = IOHmrg::toHmrgValue(data[j][i], dataUnavailable, dataMissing,
            static_cast<float>(dataScale), w2Missing, w2Unavailable);
        if (++at >= bufCap) {
          g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
          at = 0;
        }
      }
    }
    if (at != 0) {
      g.writeVector(rawBuffer.data(), at * sizeof(short int));
    }
    success = true;
  } else if (auto llnptr = std::dynamic_pointer_cast<LLHGridN2D>(llgp)) {
    fLogInfo("HMRG writer: --Multi layer N 2D layers (LLHGridN2D)--");
    auto& lln = *llnptr;

    const size_t ey = ny - 1;
    for (size_t z = 0; z < nz; ++z) {
      auto layerGrid = lln.get(z);
      if (layerGrid == nullptr) {
        fLogSevere("HMRG writer: null layer {} in LLHGridN2D", z);
        return false;
      }
      auto& data = layerGrid->getFloat2DRef();

      for (size_t j = ey; j != SIZE_MAX; --j) {
        for (size_t i = 0; i < nx; ++i) {
          rawBuffer[at] = IOHmrg::toHmrgValue(data[j][i], dataUnavailable, dataMissing,
              static_cast<float>(dataScale), w2Missing, w2Unavailable);
          if (++at >= bufCap) {
            g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
            at = 0;
          }
        }
      }
    }
    if (at != 0) {
      g.writeVector(rawBuffer.data(), at * sizeof(short int));
    }
    success = true;
  } else if (auto llhgptr = std::dynamic_pointer_cast<LatLonHeightGrid>(llgp)) {
    fLogInfo("HMRG writer: --Multi layer LatLonArea--");
    auto& data = llg.getFloat3DRef(Constants::PrimaryDataName);

    const size_t ey = ny - 1;
    for (size_t z = 0; z < nz; ++z) {
      for (size_t j = ey; j != SIZE_MAX; --j) {
        for (size_t i = 0; i < nx; ++i) {
          rawBuffer[at] = IOHmrg::toHmrgValue(data[z][j][i], dataUnavailable, dataMissing,
              static_cast<float>(dataScale), w2Missing, w2Unavailable);
          if (++at >= bufCap) {
            g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
            at = 0;
          }
        }
      }
    }
    if (at != 0) {
      g.writeVector(rawBuffer.data(), at * sizeof(short int));
    }
    success = true;
  } else {
    fLogSevere("HMRG: LatLonArea unsupported type, can't write this");
  }

  return success;
} // HmrgLatLonGrids::writeLatLonGrids
