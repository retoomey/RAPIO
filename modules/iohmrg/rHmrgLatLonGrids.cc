#include "rHmrgLatLonGrids.h"

#include "rOS.h"
#include "rLatLonGrid.h"
#include "rLatLonHeightGrid.h"
#include "rLLHGridN2D.h"
#include "rBinaryIO.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace rapio;

namespace {
void
trimRight(std::string& s)
{
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
    s.pop_back();
  }
}

bool
tryParseInt(const std::string& s, int& out)
{
  if (s.empty()) {
    return false;
  }
  try {
    size_t idx  = 0;
    const int v = std::stoi(s, &idx);
    if (idx == s.size()) {
      out = v;
      return true;
    }
  } catch (const std::exception&) { }
  return false;
}

bool
tryParseDouble(const std::string& s, double& out)
{
  if (s.empty()) {
    return false;
  }
  try {
    size_t idx     = 0;
    const double v = std::stod(s, &idx);
    if ((idx == s.size()) && std::isfinite(v)) {
      out = v;
      return true;
    }
  } catch (const std::exception&) { }
  return false;
}

bool
tryScaleToInt(double value, double scale, int& out)
{
  if (!std::isfinite(value) || !std::isfinite(scale)) {
    return false;
  }
  const double prod = value * scale;

  if (!std::isfinite(prod) ||
    (prod < static_cast<double>(std::numeric_limits<int>::min())) ||
    (prod > static_cast<double>(std::numeric_limits<int>::max())))
  {
    return false;
  }
  const long rounded = std::lround(prod);

  if ((rounded < static_cast<long>(std::numeric_limits<int>::min())) ||
    (rounded > static_cast<long>(std::numeric_limits<int>::max())))
  {
    return false;
  }
  out = static_cast<int>(rounded);
  return true;
}

bool
materializeSparse2D(DataGrid& grid, size_t ny, size_t nx, std::vector<float>& out)
{
  if ((ny == 0) || (nx == 0) || (ny > (std::numeric_limits<size_t>::max() / nx))) {
    return false;
  }
  const size_t total = ny * nx;
  float bg         = Constants::MissingData;
  auto primaryNode = grid.getNode(Constants::PrimaryDataName);

  if (primaryNode) {
    primaryNode->getFloat("BackgroundValue", bg);
  }
  out.assign(total, bg);

  auto px = grid.getShort1D("pixel_x");

  if (!px) {
    if (grid.haveArrayName("pixel_x")) {
      return false;
    }
    auto valPtr = grid.getFloat1D(Constants::PrimaryDataName);
    if ((grid.getDataType().rfind("Sparse", 0) == 0) &&
      (valPtr ? valPtr->ref().empty() : !grid.haveArrayName(Constants::PrimaryDataName)))
    {
      return true;
    }
    return false;
  }

  auto py       = grid.getShort1D("pixel_y");
  auto valPtr   = grid.getFloat1D(Constants::PrimaryDataName);
  auto countPtr = grid.getInt1D("pixel_count");

  if (!py || !valPtr) {
    return false;
  }
  const size_t n = px->ref().size();

  if ((n > total) || (py->ref().size() != n) || (valPtr->ref().size() != n) ||
    (countPtr && (countPtr->ref().size() != n)))
  {
    return false;
  }

  const short * pxD = px->ref().data();
  const short * pyD = py->ref().data();
  const float * vD  = valPtr->ref().data();
  const int * cD    = countPtr ? countPtr->ref().data() : nullptr;

  for (size_t i = 0; i < n; ++i) {
    const short r = pxD[i];
    const short c = pyD[i];
    if ((r < 0) || (static_cast<size_t>(r) >= ny) || (c < 0) || (static_cast<size_t>(c) >= nx)) {
      continue;
    }
    const size_t flat = static_cast<size_t>(r) * nx + static_cast<size_t>(c);
    size_t cnt        = (cD && (cD[i] > 0)) ? static_cast<size_t>(cD[i]) : 1;
    if (cnt > (total - flat)) {
      cnt = total - flat;
    }
    std::fill_n(out.data() + flat, cnt, vD[i]);
  }
  return true;
} // materializeSparse2D

bool
materializeSparse3D(DataGrid& grid, size_t nz, size_t ny, size_t nx, std::vector<float>& out)
{
  if ((nz == 0) || (ny == 0) || (nx == 0) ||
    (ny > (std::numeric_limits<size_t>::max() / nx)) ||
    (nz > (std::numeric_limits<size_t>::max() / (ny * nx))))
  {
    return false;
  }
  const size_t total = nz * ny * nx;
  float bg         = Constants::MissingData;
  auto primaryNode = grid.getNode(Constants::PrimaryDataName);

  if (primaryNode) {
    primaryNode->getFloat("BackgroundValue", bg);
  }
  out.assign(total, bg);

  auto pz = grid.getShort1D("pixel_z");

  if (!pz) {
    if (grid.haveArrayName("pixel_z")) {
      return false;
    }
    auto valPtr = grid.getFloat1D(Constants::PrimaryDataName);
    if ((grid.getDataType().rfind("Sparse", 0) == 0) &&
      (valPtr ? valPtr->ref().empty() : !grid.haveArrayName(Constants::PrimaryDataName)))
    {
      return true;
    }
    return false;
  }

  auto px       = grid.getShort1D("pixel_x");
  auto py       = grid.getShort1D("pixel_y");
  auto valPtr   = grid.getFloat1D(Constants::PrimaryDataName);
  auto countPtr = grid.getInt1D("pixel_count");

  if (!px || !py || !valPtr) {
    return false;
  }
  const size_t n = pz->ref().size();

  if ((n > total) || (px->ref().size() != n) || (py->ref().size() != n) ||
    (valPtr->ref().size() != n) || (countPtr && (countPtr->ref().size() != n)))
  {
    return false;
  }

  const short * pzD = pz->ref().data();
  const short * pxD = px->ref().data();
  const short * pyD = py->ref().data();
  const float * vD  = valPtr->ref().data();
  const int * cD    = countPtr ? countPtr->ref().data() : nullptr;

  for (size_t i = 0; i < n; ++i) {
    const short z = pzD[i];
    const short r = pxD[i];
    const short c = pyD[i];
    if ((z < 0) || (static_cast<size_t>(z) >= nz) ||
      (r < 0) || (static_cast<size_t>(r) >= ny) ||
      (c < 0) || (static_cast<size_t>(c) >= nx))
    {
      continue;
    }
    const size_t flat = (static_cast<size_t>(z) * ny + static_cast<size_t>(r)) * nx + static_cast<size_t>(c);
    size_t cnt        = (cD && (cD[i] > 0)) ? static_cast<size_t>(cD[i]) : 1;
    if (cnt > (total - flat)) {
      cnt = total - flat;
    }
    std::fill_n(out.data() + flat, cnt, vD[i]);
  }
  return true;
} // materializeSparse3D

std::vector<std::string>
splitRadars(const std::string& csv)
{
  std::vector<std::string> out;
  size_t start = 0;

  while (start <= csv.size()) {
    const size_t comma = csv.find(',', start);
    const size_t end   = (comma == std::string::npos) ? csv.size() : comma;
    size_t a = start;
    size_t b = end;

    while ((a < b) && std::isspace(static_cast<unsigned char>(csv[a]))) {
      ++a;
    }
    while ((b > a) && std::isspace(static_cast<unsigned char>(csv[b - 1]))) {
      --b;
    }
    if (b > a) {
      out.push_back(csv.substr(a, b - a));
    }
    if (comma == std::string::npos) {
      break;
    }
    start = comma + 1;
  }
  return out;
}

std::string
joinRadars(const std::vector<std::string>& radars)
{
  std::string out;

  for (size_t i = 0; i < radars.size(); ++i) {
    if (i > 0) {
      out += ',';
    }
    out += radars[i];
  }
  return out;
}
} // namespace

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
  owner->introduce("LLHGridN2D", io);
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
    return readLatLonGrids(*g, dataYear, &config);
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
      success = writeLatLonGrids(*g, latlonarea, &keys);
    }
  } else {
    fLogSevere("Invalid stream buffer pointer, cannot write");
  }

  return success;
}

std::shared_ptr<DataType>
HmrgLatLonGrids::readLatLonGrids(StreamBuffer& g, const int year, const IOConfig * config)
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

  if ((projection != "LL  ") && (projection != "    ")) {
    fLogSevere("HMRG warning: non-LatLon projection '{}' in header", projection);
  }

  const int map_scale = g.readInt(); // 41-44

  if (map_scale <= 0) {
    fLogSevere("HMRG map_scale is invalid ({}), rejecting corrupt grid", map_scale);
    return nullptr;
  }

  const double lat1       = g.readScaledIntDouble(static_cast<double>(map_scale)); // 45-48 (lat1)
  const double lat2       = g.readScaledIntDouble(static_cast<double>(map_scale)); // 49-52 (lat2)
  const double lon        = g.readScaledIntDouble(static_cast<double>(map_scale)); // 53-56 (lon)
  const double lonNWDegs1 = g.readScaledIntDouble(static_cast<double>(map_scale)); // 57-60
  const double latNWDegs1 = g.readScaledIntDouble(static_cast<double>(map_scale)); // 61-64

  if (!std::isfinite(lonNWDegs1) || !std::isfinite(latNWDegs1) ||
    (latNWDegs1 < -90.0) || (latNWDegs1 > 90.0) ||
    (lonNWDegs1 < -360.0) || (lonNWDegs1 > 360.0))
  {
    fLogSevere("HMRG invalid NW corner coordinates: ({}, {})", latNWDegs1, lonNWDegs1);
    return nullptr;
  }

  // Manually scale since scale after the values
  g.readInt();                       // 65-68 (xy_scale - deprecated)
  const int temp1     = g.readInt(); // 69-72
  const int temp2     = g.readInt(); // 73-76
  const int dxy_scale = g.readInt(); // 77-80

  if (dxy_scale <= 0) {
    fLogSevere("HMRG dxy_scale is invalid ({}), rejecting corrupt grid", dxy_scale);
    return nullptr;
  }
  const double lonSpacingDegsD = static_cast<double>(temp1) / static_cast<double>(dxy_scale);
  const double latSpacingDegsD = static_cast<double>(temp2) / static_cast<double>(dxy_scale);
  const float lonSpacingDegs   = static_cast<float>(lonSpacingDegsD);
  const float latSpacingDegs   = static_cast<float>(latSpacingDegsD);

  if ((lonSpacingDegsD <= 0.0) || (latSpacingDegsD <= 0.0) ||
    !std::isfinite(lonSpacingDegsD) || !std::isfinite(latSpacingDegsD))
  {
    fLogSevere("HMRG invalid grid spacing: ({}, {})", latSpacingDegsD, lonSpacingDegsD);
    return nullptr;
  }

  // HMRG uses center of cell for northwest corner, while we use the actual northwest corner
  // or actual top left of the grid cell.
  const double lonNWDegs = lonNWDegs1 - (0.5 * lonSpacingDegsD);
  const double latNWDegs = latNWDegs1 + (0.5 * latSpacingDegsD);

  // Read the height levels, scaled by z_scale (endian-safe on big-endian too)
  std::vector<int> levels(nz);

  g.readVector(levels.data(), nz * sizeof(int));
  for (size_t i = 0; i < nz; ++i) {
    ON_BIG_ENDIAN(OS::byteswap(levels[i]));
  }

  int z_scale = g.readInt();

  if ((z_scale < 0) || ((z_scale == 0) && (nz > 1))) {
    fLogSevere("HMRG z_scale is invalid ({}) for nz={}, rejecting corrupt grid", z_scale, nz);
    return nullptr;
  }
  if (z_scale == 0) {
    fLogSevere("HMRG z_scale is 0 for 2D grid, treating as 1 for legacy compatibility");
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

  trimRight(varName);
  trimRight(varUnit);

  // Convert HMRG names etc to w2 expected unless caller explicitly keeps raw name
  const std::string orgName = varName;
  const bool keepRawName    = (config != nullptr) && (config->get("hmrg_keep_raw_name") == "true");

  if (!keepRawName) {
    IOHmrg::HmrgToW2Name(varName, varName, varUnit);
    fLogDebug("Convert: {} to {}", orgName, varName);
  }

  // Scale for scaling data values
  const int dataScale = g.readInt();

  if (dataScale <= 0) {
    fLogSevere("Data scale in hmrg is invalid ({}), rejecting corrupt grid", dataScale);
    return nullptr;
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

  LLH location(latNWDegs, lonNWDegs, static_cast<double>(heightMeters[0]) / 1000.0); // takes kilometers...

  const long long scaledMissingLL =
    static_cast<long long>(dataMissingValue) * static_cast<long long>(dataScale);
  const int dataMissing =
    ((scaledMissingLL >= std::numeric_limits<short int>::min()) &&
    (scaledMissingLL <= std::numeric_limits<short int>::max())) ?
    static_cast<int>(scaledMissingLL) :
    std::numeric_limits<int>::min();
  std::optional<ProductInfo> readPi = IOHmrg::getProductInfoByHmrgName(orgName, varUnit);
  const int dataUnavailable         = IOHmrg::resolveScaledNoCoverage(orgName, varUnit, dataScale);

  auto storeHmrgAttrs = [&](DataType& grid) {
      grid.setDataAttributeValue("hmrgReadTypeName", varName, "dimensionless");
      grid.setDataAttributeValue("hmrgVarName", orgName, "dimensionless");
      grid.setDataAttributeValue("hmrgVarUnit", varUnit, "dimensionless");
      grid.setDataAttributeValue("hmrgDataScale", std::to_string(dataScale), "dimensionless");
      grid.setDataAttributeValue("hmrgDataMissing", std::to_string(dataMissingValue), "dimensionless");
      if (readPi.has_value() && (readPi->varNoCoverage != ProductInfo::UNDEFINED)) {
        grid.setDataAttributeValue("hmrgDataNoCoverage",
          std::to_string(static_cast<int>(std::lround(readPi->varNoCoverage))), "dimensionless");
      }
      grid.setDataAttributeValue("hmrgMapScale", std::to_string(map_scale), "dimensionless");
      grid.setDataAttributeValue("hmrgDxyScale", std::to_string(dxy_scale), "dimensionless");
      grid.setDataAttributeValue("hmrgZScale", std::to_string(z_scale), "dimensionless");
      grid.setDataAttributeValue("hmrgProjection", projection, "dimensionless");
      grid.setDataAttributeValue("hmrgTruLat1", std::to_string(lat1), "dimensionless");
      grid.setDataAttributeValue("hmrgTruLat2", std::to_string(lat2), "dimensionless");
      grid.setDataAttributeValue("hmrgTruLon", std::to_string(lon), "dimensionless");
      if (!radars.empty()) {
        grid.setDataAttributeValue("hmrgRadars", joinRadars(radars), "dimensionless");
      }
    };

  // Stream payload in ~1 MiB row-aligned chunks to avoid doubling peak RAM on large 3D grids
  constexpr size_t kMaxChunkItems = 524288;
  const size_t chunkRows = std::max<size_t>(1, std::min<size_t>(ny, kMaxChunkItems / nx));
  std::vector<short int> chunkBuf(chunkRows * nx);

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
    storeHmrgAttrs(grid);

    auto array = grid.getFloat2D(Constants::PrimaryDataName);
    auto& data = array->ref();

    // NOTE: flipped order from RadialSet array if you try to merge the code
    for (size_t jBase = 0; jBase < ny; jBase += chunkRows) {
      const size_t rows = std::min(chunkRows, ny - jBase);
      g.readVector(chunkBuf.data(), rows * nx * sizeof(short int));
      size_t at = 0;
      for (size_t r = 0; r < rows; ++r) {
        const size_t jflip = ny - (jBase + r) - 1;
        for (size_t i = 0; i < nx; ++i) {
          data[jflip][i] =
            IOHmrg::fromHmrgValue(chunkBuf[at++], dataUnavailable, dataMissing,
              static_cast<float>(dataScale));
        }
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
    storeHmrgAttrs(grid);

    // Heights are stored in the layers (write Float1D directly to preserve fractional heights)
    const auto layerSize = grid.getNumLayers();
    auto heightArr       = grid.getFloat1D("Height");
    for (size_t i = 0; i < layerSize; i++) {
      if (heightArr && (i < heightArr->getX())) {
        heightArr->ref()[i] = heightMeters[i];
      } else {
        grid.setLayerValue(i, static_cast<int>(std::lround(heightMeters[i])));
      }
    }

    auto array = grid.getFloat3D(Constants::PrimaryDataName);
    auto& data = array->ref();
    for (size_t z = 0; z < nz; ++z) {
      for (size_t jBase = 0; jBase < ny; jBase += chunkRows) {
        const size_t rows = std::min(chunkRows, ny - jBase);
        g.readVector(chunkBuf.data(), rows * nx * sizeof(short int));
        size_t at = 0;
        for (size_t r = 0; r < rows; ++r) {
          const size_t jflip = ny - (jBase + r) - 1;
          for (size_t i = 0; i < nx; ++i) {
            data[z][jflip][i] = IOHmrg::fromHmrgValue(chunkBuf[at++], dataUnavailable,
                dataMissing,
                static_cast<float>(dataScale));
          }
        }
      }
    }
    fLogInfo(">>Finished reading full LatLonHeightGrid");

    return latLonHeightGridSP;
  }
} // HmrgLatLonGrids::readLatLonGrids

bool
HmrgLatLonGrids::writeLatLonGrids(StreamBuffer& g, std::shared_ptr<LatLonArea> llgp, const IOConfig * config)
{
  if (llgp == nullptr) {
    return false;
  }
  bool success = false;
  auto& llg    = *llgp;

  // ------------------------------------------------------------------
  // Resolution precedence for product/scaling metadata:
  //   1. Defaults
  //   2. ProductInfo table lookup (W2_TO_MRMS_PRODUCTS.dat)
  //   3. Preserved DataType attributes (hmrg*-value)
  //   4. Explicit IOConfig overrides (hmrg_*)
  const std::string origUnits = llg.getUnits();
  std::string units    = origUnits;
  std::string typeName = llg.getTypeName();
  std::string name     = typeName; // name used

  int dataMissingValue         = -99;
  int dataNCValue              = -999;
  bool hasExplicitNC           = false;
  int dataScale                = 10;
  SentinelDouble w2Missing     = Constants::MissingData;
  SentinelDouble w2Unavailable = Constants::DataUnavailable;

  // --------------------------
  int map_scale = 1000;
  bool mapScaleOverridden = false;
  int z_scale = 1;
  double lat1 = 30.0;
  double lat2 = 60.0;
  double lon  = -60.005;
  std::string projection = "LL  ";

  int xy_scale  = 1000;
  int dxy_scale = 100000;

  // 2. ProductInfo table lookup
  std::optional<ProductInfo> pi = IOHmrg::getProductInfo(typeName, origUnits);

  if (!pi.has_value()) {
    pi = IOHmrg::getProductInfoByHmrgName(typeName, origUnits);
  }

  if (pi.has_value()) {
    fLogInfo("(Found) MRMS binary product info for {}/{}", typeName, origUnits);
    name  = pi->varName;
    units = pi->varUnit;
    if ((pi->varScale != 0) && (pi->varScale != static_cast<int>(ProductInfo::UNDEFINED))) {
      dataScale = pi->varScale;
    }
    if (pi->varMissing != ProductInfo::UNDEFINED) {
      dataMissingValue = static_cast<int>(std::lround(pi->varMissing));
    }
    if (pi->varNoCoverage != ProductInfo::UNDEFINED) {
      dataNCValue   = static_cast<int>(std::lround(pi->varNoCoverage));
      hasExplicitNC = true;
    } else {
      hasExplicitNC = false;
    }
    if (pi->w2Missing != ProductInfo::UNDEFINED) {
      w2Missing = SentinelDouble(static_cast<int>(std::lround(pi->w2Missing)), 0.00001);
    }
    if (pi->w2NoCoverage != ProductInfo::UNDEFINED) {
      w2Unavailable = SentinelDouble(static_cast<int>(std::lround(pi->w2NoCoverage)), 0.00001);
    }
  } else {
    fLogInfo("No mrms binary product info for {}, using defaults/attributes", typeName);
  }

  // 3. Preserved DataType attributes override ProductInfo defaults for HMRG round-trips.
  //    Only apply preserved *product* attributes when the grid still represents the product that
  //    was originally read (so Clone() + setTypeName()/setUnits() cannot silently inherit stale metadata).
  std::string attrVal;
  std::string attrReadTypeName;
  std::string attrVarName;
  std::string attrVarUnit;
  const bool hasAttrReadTypeName =
    llg.getString("hmrgReadTypeName-value", attrReadTypeName) && !attrReadTypeName.empty();
  const bool hasAttrVarName = llg.getString("hmrgVarName-value", attrVarName) && !attrVarName.empty();
  const bool hasAttrVarUnit = llg.getString("hmrgVarUnit-value", attrVarUnit) && !attrVarUnit.empty();

  bool usePreservedProductAttrs = true;

  if (hasAttrReadTypeName) {
    usePreservedProductAttrs = (typeName == attrReadTypeName) || (hasAttrVarName && (typeName == attrVarName));
  } else if (hasAttrVarName) {
    usePreservedProductAttrs = (typeName == attrVarName) || (pi.has_value() && (pi->varName == attrVarName)) ||
      !pi.has_value();
  }
  if (usePreservedProductAttrs && hasAttrVarUnit && !origUnits.empty() &&
    (origUnits != attrVarUnit) && (!pi.has_value() || (origUnits != pi->w2Unit)))
  {
    usePreservedProductAttrs = false;
  }

  bool attrHadNC = false;

  if (usePreservedProductAttrs) {
    if (hasAttrVarName) {
      name = attrVarName;
    }
    if (hasAttrVarUnit) {
      units = attrVarUnit;
    }
    if (llg.getString("hmrgDataScale-value", attrVal)) {
      tryParseInt(attrVal, dataScale);
    }
    if (llg.getString("hmrgDataMissing-value", attrVal)) {
      tryParseInt(attrVal, dataMissingValue);
    }
    if (llg.getString("hmrgDataNoCoverage-value", attrVal)) {
      if (tryParseInt(attrVal, dataNCValue)) {
        hasExplicitNC = true;
        attrHadNC     = true;
      }
    }
  }

  if (llg.getString("hmrgMapScale-value", attrVal)) {
    if (tryParseInt(attrVal, map_scale)) {
      mapScaleOverridden = true;
    }
  }
  if (llg.getString("hmrgDxyScale-value", attrVal)) {
    tryParseInt(attrVal, dxy_scale);
  }
  if (llg.getString("hmrgZScale-value", attrVal)) {
    tryParseInt(attrVal, z_scale);
  }
  if (llg.getString("hmrgProjection-value", attrVal) && !attrVal.empty()) {
    projection = attrVal;
  }
  if (llg.getString("hmrgTruLat1-value", attrVal)) {
    tryParseDouble(attrVal, lat1);
  }
  if (llg.getString("hmrgTruLat2-value", attrVal)) {
    tryParseDouble(attrVal, lat2);
  }
  if (llg.getString("hmrgTruLon-value", attrVal)) {
    tryParseDouble(attrVal, lon);
  }

  // 4. Explicit IOConfig overrides always win
  bool cfgHadNC = false;
  bool cfgRenamedProduct = false;

  if (config != nullptr) {
    std::string cfgVal;
    cfgVal = config->get("hmrg_var_name");
    if (!cfgVal.empty()) {
      if (cfgVal != name) {
        cfgRenamedProduct = true;
      }
      name = cfgVal;
    }
    cfgVal = config->get("hmrg_var_unit");
    if (!cfgVal.empty()) { units = cfgVal; }
    if (tryParseInt(config->get("hmrg_data_scale"), dataScale)) { }
    if (tryParseInt(config->get("hmrg_missing"), dataMissingValue)) { }
    if (tryParseInt(config->get("hmrg_no_coverage"), dataNCValue)) {
      hasExplicitNC = true;
      cfgHadNC      = true;
    }
    if (tryParseInt(config->get("hmrg_map_scale"), map_scale)) {
      mapScaleOverridden = true;
    }
    tryParseInt(config->get("hmrg_dxy_scale"), dxy_scale);
    tryParseInt(config->get("hmrg_z_scale"), z_scale);
    cfgVal = config->get("hmrg_projection");
    if (!cfgVal.empty()) { projection = cfgVal; }
    tryParseDouble(config->get("hmrg_trulat1"), lat1);
    tryParseDouble(config->get("hmrg_trulat2"), lat2);
    tryParseDouble(config->get("hmrg_trulon"), lon);
  }

  if (!cfgHadNC && (cfgRenamedProduct || (pi.has_value() && !attrHadNC && (name != pi->varName)))) {
    hasExplicitNC = false;
  }

  if (!hasExplicitNC) {
    dataNCValue = dataMissingValue;
  }
  if (dataScale <= 0) {
    dataScale = 10;
  }
  if (map_scale <= 0) {
    map_scale = 1000;
  }
  if (dxy_scale <= 0) {
    dxy_scale = 100000;
  }
  if (z_scale <= 0) {
    z_scale = 1;
  }
  if (mapScaleOverridden) {
    xy_scale = map_scale;
  }
  if (projection.size() < 4) {
    projection.append(4 - projection.size(), ' ');
  }
  // End field conversion
  // ------------------------------------------------------------------

  const size_t ny = llg.getNumLats();
  const size_t nx = llg.getNumLons();
  const size_t nz = llg.getNumLayers();

  if ((nx == 0) || (ny == 0) || (nz == 0) ||
    (nx > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (ny > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (nz > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (nx > (std::numeric_limits<size_t>::max() / ny)) ||
    ((nx * ny) > (std::numeric_limits<size_t>::max() / nz)))
  {
    fLogSevere("HMRG writer: invalid grid dimensions ({} x {} x {})", nx, ny, nz);
    return false;
  }

  // Validate sentinel scaling BEFORE writing any header bytes
  const long long scaledMissingLL =
    static_cast<long long>(dataMissingValue) * static_cast<long long>(dataScale);

  if ((scaledMissingLL < std::numeric_limits<short int>::min()) ||
    (scaledMissingLL > std::numeric_limits<short int>::max()))
  {
    fLogSevere("HMRG writer: dataMissingValue ({}) * dataScale ({}) overflows int16_t",
      dataMissingValue, dataScale);
    return false;
  }
  const int dataMissing = static_cast<int>(scaledMissingLL);

  const long long scaledNCLL =
    static_cast<long long>(dataNCValue) * static_cast<long long>(dataScale);
  int dataUnavailable = dataMissing;

  if ((scaledNCLL >= std::numeric_limits<short int>::min()) &&
    (scaledNCLL <= std::numeric_limits<short int>::max()))
  {
    dataUnavailable = static_cast<int>(scaledNCLL);
  } else if (hasExplicitNC) {
    fLogInfo("HMRG writer: dataNCValue ({}) * dataScale ({}) overflows int16_t; falling back to dataMissing ({})",
      dataNCValue, dataScale, dataMissingValue);
  }

  // Validate and/or materialize primary data (including Sparse*) BEFORE writing any header bytes
  enum class GridKind { Unsupported, Grid2D, GridN2D, Grid3D };
  GridKind kind = GridKind::Unsupported;

  std::shared_ptr<Array<float, 2> > dense2D;
  std::shared_ptr<Array<float, 3> > dense3D;
  std::vector<float> sparseFlat;
  bool useSparseFlat = false;

  std::vector<std::shared_ptr<Array<float, 2> > > n2dDense;
  std::vector<std::vector<float> > n2dSparse;
  std::vector<uint8_t> n2dIsSparse;

  if (auto llgptr = std::dynamic_pointer_cast<LatLonGrid>(llgp)) {
    kind    = GridKind::Grid2D;
    dense2D = llg.getFloat2D(Constants::PrimaryDataName);
    if (dense2D == nullptr) {
      if (!materializeSparse2D(llg, ny, nx, sparseFlat)) {
        fLogSevere("HMRG writer: missing or corrupt primary 2D data in LatLonGrid");
        return false;
      }
      useSparseFlat = true;
    } else if ((dense2D->ref().shape()[0] < ny) || (dense2D->ref().shape()[1] < nx)) {
      fLogSevere("HMRG writer: primary 2D array shape mismatch");
      return false;
    }
  } else if (auto llnptr = std::dynamic_pointer_cast<LLHGridN2D>(llgp)) {
    kind = GridKind::GridN2D;
    n2dDense.resize(nz);
    n2dSparse.resize(nz);
    n2dIsSparse.assign(nz, 0);
    for (size_t z = 0; z < nz; ++z) {
      auto layerGrid = llnptr->get(z);
      if (layerGrid == nullptr) {
        fLogSevere("HMRG writer: null layer {} in LLHGridN2D", z);
        return false;
      }
      auto arr2 = layerGrid->getFloat2D(Constants::PrimaryDataName);
      if (arr2 == nullptr) {
        if (!materializeSparse2D(*layerGrid, ny, nx, n2dSparse[z])) {
          fLogSevere("HMRG writer: missing or corrupt layer {} data in LLHGridN2D", z);
          return false;
        }
        n2dIsSparse[z] = 1;
      } else {
        if ((arr2->ref().shape()[0] < ny) || (arr2->ref().shape()[1] < nx)) {
          fLogSevere("HMRG writer: layer {} array shape mismatch in LLHGridN2D", z);
          return false;
        }
        n2dDense[z] = arr2;
      }
    }
  } else if (auto llhgptr = std::dynamic_pointer_cast<LatLonHeightGrid>(llgp)) {
    kind    = GridKind::Grid3D;
    dense3D = llg.getFloat3D(Constants::PrimaryDataName);
    if (dense3D == nullptr) {
      if (!materializeSparse3D(llg, nz, ny, nx, sparseFlat)) {
        fLogSevere("HMRG writer: missing or corrupt primary 3D data in LatLonHeightGrid");
        return false;
      }
      useSparseFlat = true;
    } else if ((dense3D->ref().shape()[0] < nz) ||
      (dense3D->ref().shape()[1] < ny) ||
      (dense3D->ref().shape()[2] < nx))
    {
      fLogSevere("HMRG writer: primary 3D array shape mismatch");
      return false;
    }
  } else {
    fLogSevere("HMRG: LatLonArea unsupported type, can't write this");
    return false;
  }

  // Pre-validate spacing, coordinates, and heights BEFORE writing any header bytes
  const double lonSpacingDegs = static_cast<double>(llg.getLonSpacing());
  const double latSpacingDegs = static_cast<double>(llg.getLatSpacing());
  const auto aLoc        = llg.getTopLeftLocationAt(0, 0);
  const double lonNWDegs = aLoc.getLongitudeDeg();
  const double latNWDegs = aLoc.getLatitudeDeg();

  if (!std::isfinite(lonSpacingDegs) || (lonSpacingDegs <= 0.0) ||
    !std::isfinite(latSpacingDegs) || (latSpacingDegs <= 0.0))
  {
    fLogSevere("HMRG writer: invalid grid spacing ({}, {})", latSpacingDegs, lonSpacingDegs);
    return false;
  }
  if (!std::isfinite(lonNWDegs) || !std::isfinite(latNWDegs)) {
    fLogSevere("HMRG writer: non-finite NW corner coordinates ({}, {})", latNWDegs, lonNWDegs);
    return false;
  }

  const Time gridTime = llg.getTime();

  if (!IOHmrg::isMRMSValidYear(gridTime.getYear())) {
    fLogSevere("HMRG writer: invalid timestamp year ({})", gridTime.getYear());
    return false;
  }

  // Shift NW lat/lon to match hmrg convention (center of NW cell)
  const double lonNWDegs1 = lonNWDegs + (0.5 * lonSpacingDegs);
  const double latNWDegs1 = latNWDegs - (0.5 * latSpacingDegs);

  if ((latNWDegs1 < -90.0) || (latNWDegs1 > 90.0) ||
    (lonNWDegs1 < -360.0) || (lonNWDegs1 > 360.0))
  {
    fLogSevere("HMRG writer: invalid NW cell-center coordinates ({}, {})", latNWDegs1, lonNWDegs1);
    return false;
  }

  std::string radarsCsv;

  if (config != nullptr) {
    radarsCsv = config->get("hmrg_radars");
  }
  if (radarsCsv.empty()) {
    llg.getString("hmrgRadars-value", radarsCsv);
  }
  const std::vector<std::string> radars = splitRadars(radarsCsv);
  constexpr size_t kMaxRadars = 10000;

  if (radars.size() > kMaxRadars) {
    fLogSevere("HMRG writer: contributing radar count {} exceeds max allowed ({})", radars.size(), kMaxRadars);
    return false;
  }

  int temp1 = 0, temp2 = 0;
  int lat1I = 0, lat2I = 0, lonI = 0, lonNWDegs1I = 0, latNWDegs1I = 0;

  if (!tryScaleToInt(lonSpacingDegs, static_cast<double>(dxy_scale), temp1) ||
    !tryScaleToInt(latSpacingDegs, static_cast<double>(dxy_scale), temp2) ||
    (temp1 <= 0) || (temp2 <= 0))
  {
    fLogSevere("HMRG writer: grid spacing ({}, {}) invalid or overflows dxy_scale ({})",
      latSpacingDegs, lonSpacingDegs, dxy_scale);
    return false;
  }
  if (!tryScaleToInt(lat1, static_cast<double>(map_scale), lat1I) ||
    !tryScaleToInt(lat2, static_cast<double>(map_scale), lat2I) ||
    !tryScaleToInt(lon, static_cast<double>(map_scale), lonI) ||
    !tryScaleToInt(lonNWDegs1, static_cast<double>(map_scale), lonNWDegs1I) ||
    !tryScaleToInt(latNWDegs1, static_cast<double>(map_scale), latNWDegs1I))
  {
    fLogSevere("HMRG writer: map coordinates overflow map_scale ({})", map_scale);
    return false;
  }

  auto heightArr = llg.getFloat1D("Height");
  std::vector<int> scaledHeights(nz);

  for (size_t h = 0; h < nz; h++) {
    double aHeightMeters = 0.0;
    if (heightArr && (h < heightArr->getX())) {
      aHeightMeters = static_cast<double>(heightArr->ref()[h]);
    } else if (kind == GridKind::Grid2D) {
      aHeightMeters = static_cast<double>(llg.getLocation().getHeightKM()) * 1000.0;
    } else {
      aHeightMeters = static_cast<double>(llg.getLayerValue(h));
    }
    if (!tryScaleToInt(aHeightMeters, static_cast<double>(z_scale), scaledHeights[h])) {
      fLogSevere("HMRG writer: layer height {} ({}) overflows z_scale ({})",
        h, aHeightMeters, z_scale);
      return false;
    }
  }

  // Time
  g.writeTime(gridTime);

  // Dimensions
  g.writeInt(static_cast<int>(nx));
  g.writeInt(static_cast<int>(ny));
  g.writeInt(static_cast<int>(nz));

  // Projection
  g.writeString(projection, 4);

  g.writeInt(map_scale);
  g.writeInt(lat1I);
  g.writeInt(lat2I);
  g.writeInt(lonI);
  g.writeInt(lonNWDegs1I);
  g.writeInt(latNWDegs1I);

  g.writeInt(xy_scale);
  g.writeInt(temp1);
  g.writeInt(temp2);
  g.writeInt(dxy_scale);

  for (size_t h = 0; h < nz; h++) {
    g.writeInt(scaledHeights[h]);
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
  if (!radars.empty()) {
    g.writeInt(static_cast<int>(radars.size()));
    for (const auto& r : radars) {
      g.writeString(r, 4);
    }
  } else {
    g.writeInt(1);
    const std::string radar = "none";

    g.writeString(radar, 4);
  }

  const size_t totalItems    = nx * ny * nz;
  constexpr size_t kMaxItems = 524288; // ~1 MB chunk buffer
  const size_t bufCap        = std::min(totalItems, kMaxItems);
  std::vector<short int> rawBuffer(bufCap);

  size_t at = 0;

  if (kind == GridKind::Grid2D) {
    fLogInfo("HMRG writer: --LatLonGrid--");
    const size_t ey = ny - 1;
    if (!useSparseFlat) {
      auto& data = dense2D->ref();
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
    } else {
      for (size_t j = ey; j != SIZE_MAX; --j) {
        const size_t rowBase = j * nx;
        for (size_t i = 0; i < nx; ++i) {
          rawBuffer[at] = IOHmrg::toHmrgValue(sparseFlat[rowBase + i], dataUnavailable, dataMissing,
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
  } else if (kind == GridKind::GridN2D) {
    fLogInfo("HMRG writer: --Multi layer N 2D layers (LLHGridN2D)--");
    const size_t ey = ny - 1;
    for (size_t z = 0; z < nz; ++z) {
      if (!n2dIsSparse[z]) {
        auto& data = n2dDense[z]->ref();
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
      } else {
        const auto& flat = n2dSparse[z];
        for (size_t j = ey; j != SIZE_MAX; --j) {
          const size_t rowBase = j * nx;
          for (size_t i = 0; i < nx; ++i) {
            rawBuffer[at] = IOHmrg::toHmrgValue(flat[rowBase + i], dataUnavailable, dataMissing,
                static_cast<float>(dataScale), w2Missing, w2Unavailable);
            if (++at >= bufCap) {
              g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
              at = 0;
            }
          }
        }
      }
    }
    if (at != 0) {
      g.writeVector(rawBuffer.data(), at * sizeof(short int));
    }
    success = true;
  } else if (kind == GridKind::Grid3D) {
    fLogInfo("HMRG writer: --Multi layer LatLonArea--");
    const size_t ey = ny - 1;
    if (!useSparseFlat) {
      auto& data = dense3D->ref();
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
    } else {
      for (size_t z = 0; z < nz; ++z) {
        const size_t zBase = z * ny * nx;
        for (size_t j = ey; j != SIZE_MAX; --j) {
          const size_t rowBase = zBase + j * nx;
          for (size_t i = 0; i < nx; ++i) {
            rawBuffer[at] = IOHmrg::toHmrgValue(sparseFlat[rowBase + i], dataUnavailable, dataMissing,
                static_cast<float>(dataScale), w2Missing, w2Unavailable);
            if (++at >= bufCap) {
              g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
              at = 0;
            }
          }
        }
      }
    }
    if (at != 0) {
      g.writeVector(rawBuffer.data(), at * sizeof(short int));
    }
    success = true;
  }

  return success;
} // HmrgLatLonGrids::writeLatLonGrids
