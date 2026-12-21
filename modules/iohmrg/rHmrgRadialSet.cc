#include "rHmrgRadialSet.h"

#include "rOS.h"
#include "rRadialSet.h"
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
materializeSparse2D(DataGrid& grid, size_t nRows, size_t nCols, std::vector<float>& out)
{
  if ((nRows == 0) || (nCols == 0) || (nRows > (std::numeric_limits<size_t>::max() / nCols))) {
    return false;
  }
  const size_t total = nRows * nCols;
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
    if ((r < 0) || (static_cast<size_t>(r) >= nRows) || (c < 0) || (static_cast<size_t>(c) >= nCols)) {
      continue;
    }
    const size_t flat = static_cast<size_t>(r) * nCols + static_cast<size_t>(c);
    size_t cnt        = (cD && (cD[i] > 0)) ? static_cast<size_t>(cD[i]) : 1;
    if (cnt > (total - flat)) {
      cnt = total - flat;
    }
    std::fill_n(out.data() + flat, cnt, vD[i]);
  }
  return true;
} // materializeSparse2D
} // namespace

void
HmrgRadialSet::introduceSelf(IOHmrg * owner)
{
  std::shared_ptr<IOSpecializer> io = std::make_shared<HmrgRadialSet>();

  // DataTypes we handle
  owner->introduce("RadialSet", io);
  owner->introduce("PolarGrid", io);
  owner->introduce("SparseRadialSet", io);
  owner->introduce("SparsePolarGrid", io);
}

std::shared_ptr<DataType>
HmrgRadialSet::read(IOConfig& config)
{
  StreamBuffer * g = IOHmrg::keyToStreamBuffer(config);

  if (g != nullptr) {
    std::string radarName = config.get("RadarName");
    return readRadialSet(*g, radarName, &config);
  } else {
    fLogSevere("Invalid stream buffer pointer, cannot read");
  }
  return nullptr;
}

bool
HmrgRadialSet::write(
  std::shared_ptr<DataType> dt,
  IOConfig                  & keys)
{
  bool success     = false;
  StreamBuffer * g = IOHmrg::keyToStreamBuffer(keys);

  if (g != nullptr) {
    auto radialSet = std::dynamic_pointer_cast<RadialSet>(dt);
    if (radialSet != nullptr) {
      success = writeRadialSet(*g, radialSet, &keys);
    }
  } else {
    fLogSevere("Invalid stream buffer pointer, cannot write");
  }

  return success;
}

std::shared_ptr<DataType>
HmrgRadialSet::readRadialSet(StreamBuffer& g, const std::string& radarName, const IOConfig * config)
{
  // name passed in was used to check type
  const int headerScale = g.readInt(); // 5-8

  if (headerScale <= 0) {
    fLogSevere("HMRG RadialSet headerScale is invalid ({}), rejecting corrupt polar file", headerScale);
    return nullptr;
  }
  const float radarMSLmeters = g.readScaledInt(static_cast<float>(headerScale)); // 9-12
  const float radarLatDegs   = g.readFloat();                                    // 13-16
  const float radarLonDegs   = g.readFloat();                                    // 17-20

  Time dataTime = g.readTime();

  const int rawField45       = g.readInt(); // 45-48 (nyquist scaled by headerScale, or unscaled volnum in legacy v2a)
  const bool field45IsVolnum = (config != nullptr) && (config->get("hmrg_polar_field45_mode") == "volnum");
  const float nyquist        = static_cast<float>(rawField45) / static_cast<float>(headerScale);
  const int vcp             = g.readInt();                                      // 49-52
  const int tiltNumber      = g.readInt();                                      // 53-56 (tiltNumber)
  const float elevAngleDegs = g.readScaledInt(static_cast<float>(headerScale)); // 57-60

  const int num_radials = g.readInt(); // 61-64
  const int num_gates   = g.readInt(); // 65-68

  if ((num_radials <= 0) || (num_gates <= 0)) {
    fLogSevere("HMRG RadialSet invalid dimensions: {} radials x {} gates", num_radials, num_gates);
    return nullptr;
  }

  const size_t nRadials         = static_cast<size_t>(num_radials);
  const size_t nGates           = static_cast<size_t>(num_gates);
  constexpr size_t kMaxElements = IOHmrg::MAX_HMRG_PAYLOAD_BYTES / sizeof(short int);

  if (nRadials > (kMaxElements / nGates)) {
    fLogSevere("HMRG RadialSet dimensions overflow max payload bound: {} radials x {} gates",
      num_radials, num_gates);
    return nullptr;
  }

  const float firstAzimuthDegs = g.readScaledInt(static_cast<float>(headerScale));          // 69-72
  const float azimuthResDegs   = g.readScaledInt(static_cast<float>(headerScale));          // 73-76
  const float distanceToFirstGateMeters = g.readScaledInt(static_cast<float>(headerScale)); // 77-80
  const float gateSpacingMeters         = g.readScaledInt(static_cast<float>(headerScale)); // 81-84

  if (!std::isfinite(radarLatDegs) || (radarLatDegs < -90.0f) || (radarLatDegs > 90.0f) ||
    !std::isfinite(radarLonDegs) || (radarLonDegs < -360.0f) || (radarLonDegs > 360.0f) ||
    !std::isfinite(elevAngleDegs) ||
    !std::isfinite(distanceToFirstGateMeters) || (distanceToFirstGateMeters < 0.0f) ||
    !std::isfinite(gateSpacingMeters) || (gateSpacingMeters <= 0.0f) ||
    !std::isfinite(firstAzimuthDegs) || !std::isfinite(azimuthResDegs) || (azimuthResDegs <= 0.0f))
  {
    fLogSevere(
      "HMRG RadialSet invalid header geometry (lat={}, lon={}, elev={}, firstGate={}, gateSpacing={}, firstAz={}, azRes={})",
      radarLatDegs, radarLonDegs, elevAngleDegs, distanceToFirstGateMeters,
      gateSpacingMeters, firstAzimuthDegs, azimuthResDegs);
    return nullptr;
  }

  std::string name = g.readString(20); // 85-104

  trimRight(name);
  const std::string orgName = name;
  std::string units         = g.readString(6); // 105-110

  trimRight(units);
  const bool keepRawName = (config != nullptr) && (config->get("hmrg_keep_raw_name") == "true");

  if (!keepRawName) {
    IOHmrg::HmrgToW2Name(name, name, units, true);
    fLogInfo("Convert: {} to {}", orgName, name);
  }

  const int dataScale = g.readInt();

  if (dataScale <= 0) {
    fLogSevere("Data scale in hmrg is invalid ({}), rejecting corrupt polar file", dataScale);
    return nullptr;
  }
  const int dataMissingValue = g.readInt();

  // The placeholder.. 8 ints
  const std::string placeholder = g.readString(8 * sizeof(int)); // 119-150

  (void) placeholder;

  // RAPIO types
  const float radarMSLkm = radarMSLmeters / 1000.0f;
  LLH center(radarLatDegs, radarLonDegs, radarMSLkm);

  auto radialSetSP = RadialSet::Create(name, units, center, dataTime, elevAngleDegs, distanceToFirstGateMeters,
      gateSpacingMeters, nRadials, nGates);
  RadialSet& radialSet = *radialSetSP;

  radialSet.setUnits(units);
  radialSet.setDataAttributeValue("radarName", radarName, "dimensionless");
  radialSet.setVCP(vcp);
  if (!field45IsVolnum && (nyquist >= 1.0f)) {
    radialSet.setGlobalNyquistVelocity(nyquist);
  } else if (!field45IsVolnum && (rawField45 > 0) && (nyquist < 1.0f)) {
    fLogInfo(
      "HMRG RadialSet raw field45={} (nyquist={} m/s < 1.0); leaving globalNyquistVelocity unset (possible legacy v2a volnum)",
      rawField45, nyquist);
  }
  radialSet.setDataAttributeValue("hmrgPolarField45", std::to_string(rawField45), "dimensionless");
  if (field45IsVolnum) {
    radialSet.setDataAttributeValue("hmrgPolarField45Mode", "volnum", "dimensionless");
  }
  radialSet.setDataAttributeValue("tiltNumber", std::to_string(tiltNumber), "dimensionless");
  radialSet.setDataAttributeValue("hmrgHeaderScale", std::to_string(headerScale), "dimensionless");
  radialSet.setDataAttributeValue("hmrgReadTypeName", name, "dimensionless");
  radialSet.setDataAttributeValue("hmrgVarName", orgName, "dimensionless");
  radialSet.setDataAttributeValue("hmrgVarUnit", units, "dimensionless");
  radialSet.setDataAttributeValue("hmrgDataScale", std::to_string(dataScale), "dimensionless");
  radialSet.setDataAttributeValue("hmrgDataMissing", std::to_string(dataMissingValue), "dimensionless");
  std::optional<ProductInfo> readPi = IOHmrg::getProductInfoByHmrgName(orgName, units, true);

  if (readPi.has_value() && (readPi->varNoCoverage != ProductInfo::UNDEFINED)) {
    radialSet.setDataAttributeValue("hmrgDataNoCoverage",
      std::to_string(static_cast<int>(std::lround(readPi->varNoCoverage))), "dimensionless");
  }

  radialSet.setReadFactory("netcdf"); // Default would call us to write

  auto azimuthsA   = radialSet.getFloat1D(RadialSet::Azimuth);
  auto& azimuths   = azimuthsA->ref();
  auto beamwidthsA = radialSet.getFloat1D(RadialSet::BeamWidth);
  auto& beamwidths = beamwidthsA->ref();

  auto array = radialSet.getFloat2D(Constants::PrimaryDataName);
  auto& data = array->ref();

  // Guard 64-bit multiplication before narrowing so corrupt dataMissingValue*dataScale cannot UB-overflow signed int
  const long long scaledMissingLL =
    static_cast<long long>(dataMissingValue) * static_cast<long long>(dataScale);
  const int dataMissing =
    ((scaledMissingLL >= std::numeric_limits<short int>::min()) &&
    (scaledMissingLL <= std::numeric_limits<short int>::max())) ?
    static_cast<int>(scaledMissingLL) :
    std::numeric_limits<int>::min();
  const int dataUnavailable = IOHmrg::resolveScaledNoCoverage(orgName, units, dataScale, true);
  const float bwVal         = (azimuthResDegs > 0.0f) ? azimuthResDegs : 1.0f;

  // Order is radial major, all gates for a single radial/ray first. Stream in ~1 MiB chunks.
  constexpr size_t kMaxChunkItems = 524288;
  const size_t chunkRadials       = std::max<size_t>(1, std::min<size_t>(nRadials, kMaxChunkItems / nGates));
  std::vector<short int> chunkBuf(chunkRadials * nGates);

  for (size_t rBase = 0; rBase < nRadials; rBase += chunkRadials) {
    const size_t rays = std::min(chunkRadials, nRadials - rBase);
    g.readVector(chunkBuf.data(), rays * nGates * sizeof(short int));
    size_t rawBufferIndex = 0;
    for (size_t r = 0; r < rays; ++r) {
      const size_t i = rBase + r;
      float az       = std::fmod(firstAzimuthDegs + (static_cast<float>(i) * azimuthResDegs), 360.0f);
      if (az < 0.0f) { az += 360.0f; }
      azimuths[i]   = az;
      beamwidths[i] = bwVal;
      for (size_t j = 0; j < nGates; ++j) {
        data[i][j] = IOHmrg::fromHmrgValue(chunkBuf[rawBufferIndex++], dataUnavailable, dataMissing,
            static_cast<float>(dataScale));
      }
    }
  }

  return radialSetSP;
} // IOHmrg::readRadialSet

bool
HmrgRadialSet::writeRadialSet(StreamBuffer& g, std::shared_ptr<RadialSet> radialsetp, const IOConfig * config)
{
  if (radialsetp == nullptr) {
    return false;
  }
  auto& radialset = *radialsetp;

  // ------------------------------------------------------------------
  // Resolution precedence for product/scaling metadata:
  //   1. Defaults
  //   2. ProductInfo table lookup (W2_TO_MRMS_PRODUCTS.dat)
  //   3. Preserved DataType attributes (hmrg*-value)
  //   4. Explicit IOConfig overrides (hmrg_*)
  const std::string origUnits = radialset.getUnits();
  std::string units    = origUnits;
  std::string typeName = radialset.getTypeName();
  std::string name     = typeName; // name used

  int dataMissingValue         = -99;
  int dataNCValue              = -999;
  bool hasExplicitNC           = false;
  int dataScale                = 10; // radial default
  int headerScale              = 100;
  SentinelDouble w2Missing     = Constants::MissingData;
  SentinelDouble w2Unavailable = Constants::DataUnavailable;

  // 2. ProductInfo table lookup (polar table)
  std::optional<ProductInfo> pi = IOHmrg::getProductInfo(typeName, origUnits, true);
  const bool matchedByW2        = pi.has_value();

  if (!pi.has_value()) {
    pi = IOHmrg::getProductInfoByHmrgName(typeName, origUnits, true);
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
  //    Only apply preserved *product* attributes when the RadialSet still represents the product
  //    that was originally read (so Clone() + setTypeName()/setUnits() cannot inherit stale metadata).
  std::string attrVal;
  std::string attrReadTypeName;
  std::string attrVarName;
  std::string attrVarUnit;
  const bool hasAttrReadTypeName =
    radialset.getString("hmrgReadTypeName-value", attrReadTypeName) && !attrReadTypeName.empty();
  const bool hasAttrVarName = radialset.getString("hmrgVarName-value", attrVarName) && !attrVarName.empty();
  const bool hasAttrVarUnit = radialset.getString("hmrgVarUnit-value", attrVarUnit) && !attrVarUnit.empty();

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
    if (radialset.getString("hmrgDataScale-value", attrVal)) {
      tryParseInt(attrVal, dataScale);
    }
    if (radialset.getString("hmrgDataMissing-value", attrVal)) {
      tryParseInt(attrVal, dataMissingValue);
    }
    if (radialset.getString("hmrgDataNoCoverage-value", attrVal)) {
      if (tryParseInt(attrVal, dataNCValue)) {
        hasExplicitNC = true;
        attrHadNC     = true;
      }
    }
  }
  if (radialset.getString("hmrgHeaderScale-value", attrVal)) {
    tryParseInt(attrVal, headerScale);
  }

  // 4. Explicit IOConfig overrides always win
  bool cfgHadNC = false;
  bool cfgRenamedProduct = false;
  bool cfgSetUnit        = false;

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
    if (!cfgVal.empty()) {
      units      = cfgVal;
      cfgSetUnit = true;
    }
    tryParseInt(config->get("hmrg_data_scale"), dataScale);
    tryParseInt(config->get("hmrg_missing"), dataMissingValue);
    if (tryParseInt(config->get("hmrg_no_coverage"), dataNCValue)) {
      hasExplicitNC = true;
      cfgHadNC      = true;
    }
    tryParseInt(config->get("hmrg_header_scale"), headerScale);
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
  if (headerScale <= 0) {
    headerScale = 100;
  }

  const bool convertInchToMm = matchedByW2 && pi.has_value() && pi->convertInchToMm &&
    (origUnits == pi->w2Unit) && !(usePreservedProductAttrs && hasAttrVarUnit) &&
    !cfgRenamedProduct && !cfgSetUnit;
  // End field conversion
  // ------------------------------------------------------------------

  const size_t num_radials = radialset.getNumRadials();
  const size_t num_gates   = radialset.getNumGates();

  if ((num_radials == 0) || (num_gates == 0) ||
    (num_radials > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (num_gates > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (num_radials > (std::numeric_limits<size_t>::max() / num_gates)))
  {
    fLogSevere("HMRG writer: invalid RadialSet dimensions ({} x {})", num_radials, num_gates);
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

  auto * azArr = radialset.getFloat1DPtr(RadialSet::Azimuth);

  if ((azArr == nullptr) || (azArr->size() < num_radials)) {
    fLogSevere("HMRG writer: missing or short Azimuth array in RadialSet");
    return false;
  }
  auto& azimuth = *azArr;

  // ----------------------------------------------------------------------------
  // Check all angles between radials are finite; either validate uniformity or align
  std::vector<double> normAz(num_radials);

  for (size_t i = 0; i < num_radials; ++i) {
    if (!std::isfinite(azimuth[i])) {
      fLogSevere("HMRG writer: non-finite azimuth at radial {}", i);
      return false;
    }
    double a = std::fmod(static_cast<double>(azimuth[i]), 360.0);
    if (a < 0.0) { a += 360.0; }
    normAz[i] = a;
  }

  const std::string alignCfg = (config != nullptr) ? config->get("hmrg_align_azimuth") : "";
  double firstAzimuthDeg     = normAz[0];
  double azimuthResDeg       = 1.0;
  size_t outNumRadials       = num_radials;
  bool useAlignment = false;
  std::vector<int> binToSrc;

  if (alignCfg.empty()) {
    if (num_radials > 1) {
      std::vector<double> steps;
      steps.reserve(num_radials - 1);
      double sumSteps = 0.0;

      for (size_t i = 1; i < num_radials; ++i) {
        double diffDeg = normAz[i] - normAz[i - 1];
        if (diffDeg < 0.0) { diffDeg += 360.0; }
        if ((diffDeg <= 0.0) || ((num_radials > 2) && (diffDeg >= 180.0))) {
          fLogSevere("RadialSet azimuth step must be positive and clockwise (got {:.3f} deg between radial {} and {})",
            diffDeg, i - 1, i);
          return false;
        }
        steps.push_back(diffDeg);
        sumSteps += diffDeg;
      }

      const double meanStepDeg = sumSteps / static_cast<double>(steps.size());
      double stepTolDeg        = std::max(0.02, 2.0 / static_cast<double>(headerScale));

      if (config != nullptr) {
        double cfgTol = 0.0;
        if (tryParseDouble(config->get("hmrg_az_tolerance"), cfgTol) && (cfgTol > 0.0)) {
          stepTolDeg = cfgTol;
        }
      }

      for (size_t i = 0; i < steps.size(); ++i) {
        if (std::abs(steps[i] - meanStepDeg) > stepTolDeg) {
          fLogSevere("RadialSet azimuth {} and {}", normAz[i + 1], normAz[i]);
          fLogSevere("RadialSet azimuth degree gap is not uniform: {:.3f} != {:.3f} (tol {:.3f}), we can't write this",
            steps[i], meanStepDeg, stepTolDeg);
          return false;
        }
      }
      azimuthResDeg = meanStepDeg;
    }
  } else {
    double targetRes = 0.0;

    if ((alignCfg == "true") || (alignCfg == "auto")) {
      std::vector<double> posSteps;
      posSteps.reserve(num_radials > 1 ? num_radials - 1 : 0);
      for (size_t i = 1; i < num_radials; ++i) {
        double diffDeg = normAz[i] - normAz[i - 1];
        if (diffDeg < 0.0) { diffDeg += 360.0; }
        if ((diffDeg > 0.0) && (diffDeg < 180.0)) {
          posSteps.push_back(diffDeg);
        }
      }
      if (posSteps.empty()) {
        targetRes = 1.0;
      } else {
        std::sort(posSteps.begin(), posSteps.end());
        const double medianStep = posSteps[posSteps.size() / 2];
        targetRes = (medianStep < 0.75) ? 0.5 : 1.0;
      }
    } else if (!tryParseDouble(alignCfg, targetRes) || (targetRes <= 0.0)) {
      fLogSevere("HMRG writer: invalid hmrg_align_azimuth value '{}'", alignCfg);
      return false;
    }

    const double exactCount = 360.0 / targetRes;

    if (!std::isfinite(exactCount) || (exactCount < 1.0) ||
      (exactCount > static_cast<double>(std::numeric_limits<int>::max())))
    {
      fLogSevere("HMRG writer: invalid aligned radial count for resolution {}", targetRes);
      return false;
    }
    const double roundedCount = std::round(exactCount);

    if (std::abs(exactCount - roundedCount) > 1e-4) {
      fLogSevere("HMRG writer: alignment resolution {} does not evenly divide 360 degrees", targetRes);
      return false;
    }
    const size_t alignedNRadials  = static_cast<size_t>(roundedCount);
    constexpr size_t kMaxElements = IOHmrg::MAX_HMRG_PAYLOAD_BYTES / sizeof(short int);

    if (alignedNRadials > (kMaxElements / num_gates)) {
      fLogSevere("HMRG writer: aligned RadialSet dimensions overflow max payload bound ({} x {})",
        alignedNRadials, num_gates);
      return false;
    }

    useAlignment    = true;
    firstAzimuthDeg = 0.0;
    azimuthResDeg   = 360.0 / static_cast<double>(alignedNRadials);
    outNumRadials   = alignedNRadials;

    binToSrc.assign(alignedNRadials, -1);
    std::vector<double> binBestDist(alignedNRadials, std::numeric_limits<double>::infinity());

    const double maxDistDeg = 0.75 * azimuthResDeg;

    auto tryAssignBin = [&](size_t k, double az, int srcIdx) {
        double dist = std::abs(az - (static_cast<double>(k) * azimuthResDeg));

        if (dist > 180.0) { dist = 360.0 - dist; }
        if ((dist <= maxDistDeg) && (dist < binBestDist[k])) {
          binBestDist[k] = dist;
          binToSrc[k]    = srcIdx;
        }
      };

    for (size_t r = 0; r < num_radials; ++r) {
      const double az = normAz[r];
      const size_t k0 = static_cast<size_t>(std::floor(az / azimuthResDeg)) % alignedNRadials;
      const size_t k1 = (k0 + 1) % alignedNRadials;
      tryAssignBin(k0, az, static_cast<int>(r));
      tryAssignBin(k1, az, static_cast<int>(r));
    }
  }

  // ----------------------------------------------------------------------------
  // Check all gatewidths are the same and positive
  auto * gwArr = radialset.getFloat1DPtr(RadialSet::GateWidth);

  if ((gwArr == nullptr) || (gwArr->size() < num_radials)) {
    fLogSevere("HMRG writer: missing or short GateWidth array in RadialSet");
    return false;
  }
  auto& gatewidth = *gwArr;
  float gateW     = 0.0f;

  for (size_t i = 0; i < num_radials; ++i) {
    if (i == 0) { gateW = gatewidth[i]; continue; }
    if (gatewidth[i] != gateW) {
      fLogSevere("RadialSet gatewidth gap is not uniform: {} != {}, we can't write this.",
        gatewidth[i], gateW);
      return false;
    }
  }
  if (!std::isfinite(gateW) || (gateW <= 0.0f)) {
    fLogSevere("RadialSet gatewidth must be positive and finite (got {}), we can't write this.", gateW);
    return false;
  }
  // ----------------------------------------------------------------------------
  const float gateSpacingMeters = gateW;

  // Validate / materialize primary data (including SparseRadialSet/SparsePolarGrid) BEFORE writing header
  auto densePrimary = radialset.getFloat2D(Constants::PrimaryDataName);
  std::vector<float> sparseFlat;
  bool useSparseFlat = false;

  if (densePrimary == nullptr) {
    if (!materializeSparse2D(radialset, num_radials, num_gates, sparseFlat)) {
      fLogSevere("HMRG writer: missing or corrupt primary 2D data in RadialSet");
      return false;
    }
    useSparseFlat = true;
  } else if ((densePrimary->ref().shape()[0] < num_radials) ||
    (densePrimary->ref().shape()[1] < num_gates))
  {
    fLogSevere("HMRG writer: primary 2D array shape mismatch in RadialSet");
    return false;
  }

  // Resolve and pre-validate all scaled header ints BEFORE writing any bytes
  auto loc = radialset.getLocation();
  const double radarMSLmeters = loc.getHeightKM() * 1000.0;
  const float radarLatDegs    = static_cast<float>(loc.getLatitudeDeg());
  const float radarLonDegs    = static_cast<float>(loc.getLongitudeDeg());
  const double elevAngleDegs  = static_cast<double>(radialset.getElevationDegs());
  const double distanceToFirstGateMeters = static_cast<double>(radialset.getDistanceToFirstGateM());

  if (!std::isfinite(radarLatDegs) || (radarLatDegs < -90.0f) || (radarLatDegs > 90.0f) ||
    !std::isfinite(radarLonDegs) || (radarLonDegs < -360.0f) || (radarLonDegs > 360.0f) ||
    !std::isfinite(distanceToFirstGateMeters) || (distanceToFirstGateMeters < 0.0))
  {
    fLogSevere("HMRG writer: invalid polar radar geometry (lat={}, lon={}, firstGate={})",
      radarLatDegs, radarLonDegs, distanceToFirstGateMeters);
    return false;
  }

  std::string field45Mode;

  radialset.getString("hmrgPolarField45Mode-value", field45Mode);
  if (config != nullptr) {
    const std::string cfgMode = config->get("hmrg_polar_field45_mode");
    if (!cfgMode.empty()) {
      field45Mode = cfgMode;
    }
  }

  int field45Int = 0;

  if (field45Mode == "volnum") {
    if ((config == nullptr) || !tryParseInt(config->get("hmrg_volnum"), field45Int)) {
      if (radialset.getString("hmrgPolarField45-value", attrVal)) {
        tryParseInt(attrVal, field45Int);
      }
    }
  } else {
    const float globalNyq = radialset.getGlobalNyquistVelocity();
    if (globalNyq > 0.0f) {
      if (!tryScaleToInt(static_cast<double>(globalNyq), static_cast<double>(headerScale), field45Int)) {
        fLogSevere("HMRG writer: nyquist velocity {} overflows headerScale ({})", globalNyq, headerScale);
        return false;
      }
    } else {
      int preserved = 0;
      if (radialset.getString("hmrgPolarField45-value", attrVal) &&
        tryParseInt(attrVal, preserved) && (preserved <= 0))
      {
        field45Int = preserved;
      } else if (!tryScaleToInt(-999.0, static_cast<double>(headerScale), field45Int)) {
        fLogSevere("HMRG writer: missing nyquist sentinel -999.0 overflows headerScale ({})", headerScale);
        return false;
      }
    }
  }

  int mslI = 0, elevI = 0, firstAzI = 0, azResI = 0, firstGateI = 0, gateSpacingI = 0;

  if (!tryScaleToInt(radarMSLmeters, static_cast<double>(headerScale), mslI) ||
    !tryScaleToInt(elevAngleDegs, static_cast<double>(headerScale), elevI) ||
    !tryScaleToInt(firstAzimuthDeg, static_cast<double>(headerScale), firstAzI) ||
    !tryScaleToInt(azimuthResDeg, static_cast<double>(headerScale), azResI) ||
    !tryScaleToInt(distanceToFirstGateMeters, static_cast<double>(headerScale), firstGateI) ||
    !tryScaleToInt(static_cast<double>(gateSpacingMeters), static_cast<double>(headerScale), gateSpacingI))
  {
    fLogSevere("HMRG writer: polar header geometry overflows headerScale ({})", headerScale);
    return false;
  }

  const Time rsTime     = radialset.getTime();

  if (!IOHmrg::isMRMSValidYear(rsTime.getYear())) {
    fLogSevere("HMRG writer: invalid polar timestamp year ({})", rsTime.getYear());
    return false;
  }

  // Get radar name or set to NONE if missing
  std::string radarName = radialset.getRadarName();

  if (radarName.empty()) {
    radarName = "NONE";
  }
  g.writeString(radarName, 4);

  // name passed in was used to check type
  g.writeInt(headerScale);

  fLogDebug("  write: radarMSLmeters = {}", radarMSLmeters);
  fLogDebug("  write: loc.getHeightKM() = {}", loc.getHeightKM());

  g.writeInt(mslI);           // 9-12
  g.writeFloat(radarLatDegs); // 13-16
  g.writeFloat(radarLonDegs); // 17-20

  // Time
  g.writeTime(rsTime);

  g.writeInt(field45Int);         // 45-48 (v2b scaled nyquist or v2a unscaled volnum)
  g.writeInt(radialset.getVCP()); // 49-52

  int tiltNumber        = 1;

  if ((config == nullptr) || !tryParseInt(config->get("hmrg_tilt_number"), tiltNumber)) {
    if (radialset.getString("tiltNumber-value", attrVal)) {
      tryParseInt(attrVal, tiltNumber);
    }
  }

  g.writeInt(tiltNumber);                      // 53-56
  g.writeInt(elevI);                           // 57-60
  g.writeInt(static_cast<int>(outNumRadials)); // 61-64
  g.writeInt(static_cast<int>(num_gates));     // 65-68
  g.writeInt(firstAzI);                        // 69-72
  g.writeInt(azResI);                          // 73-76
  g.writeInt(firstGateI);                      // 77-80
  g.writeInt(gateSpacingI);                    // 81-84

  g.writeString(name, 20); // 85-104

  g.writeString(units, 6); // 105-110

  g.writeInt(dataScale);

  // Header stores UNSCALED missing value (matching HmrgLatLonGrids and both HMRG readers)
  g.writeInt(dataMissingValue);

  // The placeholder.. 8 ints
  for (size_t i = 0; i < 8; i++) {
    g.writeInt(0);
  }

  const size_t totalItems         = outNumRadials * num_gates;
  constexpr size_t kMaxChunkItems = 524288;
  const size_t bufCap = std::min(totalItems, kMaxChunkItems);
  std::vector<short int> rawBuffer(bufCap);

  size_t at = 0;
  const short int encodedMissing = IOHmrg::toHmrgValue(static_cast<float>(Constants::MissingData),
      dataUnavailable, dataMissing, static_cast<float>(dataScale), w2Missing, w2Unavailable);

  auto encodeVal = [&](float v) -> short int {
      if (convertInchToMm && std::isfinite(v) &&
        !((v == w2Unavailable) || (v == Constants::DataUnavailable) ||
        (v == w2Missing) || (v == Constants::MissingData) ||
        (v == Constants::RangeFolded)))
      {
        v *= 25.4f;
      }
      return IOHmrg::toHmrgValue(v, dataUnavailable, dataMissing,
               static_cast<float>(dataScale), w2Missing, w2Unavailable);
    };

  if (!useSparseFlat) {
    auto& data = densePrimary->ref();
    for (size_t outI = 0; outI < outNumRadials; ++outI) {
      const int srcIdx = useAlignment ? binToSrc[outI] : static_cast<int>(outI);
      if (srcIdx < 0) {
        for (size_t j = 0; j < num_gates; ++j) {
          rawBuffer[at] = encodedMissing;
          if (++at >= bufCap) {
            g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
            at = 0;
          }
        }
      } else {
        const size_t i = static_cast<size_t>(srcIdx);
        for (size_t j = 0; j < num_gates; ++j) {
          rawBuffer[at] = encodeVal(data[i][j]);
          if (++at >= bufCap) {
            g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
            at = 0;
          }
        }
      }
    }
  } else {
    for (size_t outI = 0; outI < outNumRadials; ++outI) {
      const int srcIdx = useAlignment ? binToSrc[outI] : static_cast<int>(outI);
      if (srcIdx < 0) {
        for (size_t j = 0; j < num_gates; ++j) {
          rawBuffer[at] = encodedMissing;
          if (++at >= bufCap) {
            g.writeVector(rawBuffer.data(), bufCap * sizeof(short int));
            at = 0;
          }
        }
      } else {
        const size_t rowBase = static_cast<size_t>(srcIdx) * num_gates;
        for (size_t j = 0; j < num_gates; ++j) {
          rawBuffer[at] = encodeVal(sparseFlat[rowBase + j]);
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

  return true;
} // HmrgRadialSet::writeRadialSet
