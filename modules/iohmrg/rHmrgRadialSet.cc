#include "rHmrgRadialSet.h"

#include "rOS.h"
#include "rRadialSet.h"
#include "rBinaryIO.h"

#include <cmath>
#include <limits>

using namespace rapio;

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
    return readRadialSet(*g, radarName);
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
      success = writeRadialSet(*g, radialSet);
    }
  } else {
    fLogSevere("Invalid stream buffer pointer, cannot write");
  }

  return success;
}

std::shared_ptr<DataType>
HmrgRadialSet::readRadialSet(StreamBuffer& g, const std::string& radarName)
{
  // name passed in was used to check type
  int headerScale = g.readInt(); // 5-8

  if (headerScale == 0) {
    fLogSevere("HMRG RadialSet headerScale is zero, forcing to 100. Is data corrupt?");
    headerScale = 100;
  }
  const float radarMSLmeters = g.readScaledInt(static_cast<float>(headerScale)); // 9-12
  const float radarLatDegs   = g.readFloat();                                    // 13-16
  const float radarLonDegs   = g.readFloat();                                    // 17-20

  Time dataTime = g.readTime();

  // FIXME: We can store in the newer RadialSet API now
  g.readScaledInt(static_cast<float>(headerScale)); // 45-48 (nyquist)
  const int vcp = g.readInt();                      // 49-52

  g.readInt();                                                                  // 53-56 (tiltNumber)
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

  std::string name = g.readString(20); // 85-104

  // Convert HMRG names etc to w2 expected
  std::string orgName = name;

  IOHmrg::HmrgToW2Name(name, name);
  fLogInfo("Convert: {} to {}", orgName, name);

  const std::string units = g.readString(6); // 105-110

  int dataScale = g.readInt();

  if (dataScale == 0) {
    fLogSevere("Data scale in hmrg is zero, forcing to 1.  Is data corrupt?");
    dataScale = 1;
  }
  const int dataMissingValue = g.readInt();

  // The placeholder.. 8 ints
  const std::string placeholder = g.readString(8 * sizeof(int)); // 119-150

  (void) placeholder;

  // RAPIO types
  const float radarMSLkm = radarMSLmeters / 1000.0f;
  LLH center(radarLatDegs, radarLonDegs, radarMSLkm);

  // Order is radial major, all gates for a single radial/ray first.
  const size_t count = nRadials * nGates;
  std::vector<short int> rawBuffer(count);

  g.readVector(rawBuffer.data(), count * sizeof(short int));

  auto radialSetSP = RadialSet::Create(name, units, center, dataTime, elevAngleDegs, distanceToFirstGateMeters,
      gateSpacingMeters, nRadials, nGates);
  RadialSet& radialSet = *radialSetSP;

  radialSet.setUnits(units);
  radialSet.setDataAttributeValue("radarName", radarName, "dimensionless");
  radialSet.setVCP(vcp);

  radialSet.setReadFactory("netcdf"); // Default would call us to write

  auto azimuthsA   = radialSet.getFloat1D(RadialSet::Azimuth);
  auto& azimuths   = azimuthsA->ref();
  auto beamwidthsA = radialSet.getFloat1D(RadialSet::BeamWidth);
  auto& beamwidths = beamwidthsA->ref();

  auto array = radialSet.getFloat2D(Constants::PrimaryDataName);
  auto& data = array->ref();

  size_t rawBufferIndex = 0;

  // Guard 64-bit multiplication before narrowing so corrupt dataMissingValue*dataScale cannot UB-overflow signed int
  const long long scaledMissingLL =
    static_cast<long long>(dataMissingValue) * static_cast<long long>(dataScale);
  const int dataMissing =
    ((scaledMissingLL >= std::numeric_limits<short int>::min()) &&
    (scaledMissingLL <= std::numeric_limits<short int>::max())) ?
    static_cast<int>(scaledMissingLL) :
    std::numeric_limits<int>::min();
  const int dataUnavailable = IOHmrg::resolveScaledNoCoverage(orgName, units, dataScale);
  const float bwVal         = (azimuthResDegs > 0.0f) ? azimuthResDegs : 1.0f;

  for (size_t i = 0; i < nRadials; ++i) {
    float az = std::fmod(firstAzimuthDegs + (static_cast<float>(i) * azimuthResDegs), 360.0f);
    if (az < 0.0f) { az += 360.0f; }
    azimuths[i]   = az;
    beamwidths[i] = bwVal;
    for (size_t j = 0; j < nGates; ++j) {
      data[i][j] = IOHmrg::fromHmrgValue(rawBuffer[rawBufferIndex++], dataUnavailable, dataMissing,
          static_cast<float>(dataScale));
    }
  }

  return radialSetSP;
} // IOHmrg::readRadialSet

bool
HmrgRadialSet::writeRadialSet(StreamBuffer& g, std::shared_ptr<RadialSet> radialsetp)
{
  if (radialsetp == nullptr) {
    return false;
  }
  auto& radialset = *radialsetp;

  // ------------------------------------------------------------------
  // Lookup table information to get scaling, etc.
  // and convert W2 to MRMS binary fields
  std::string units    = radialset.getUnits();
  std::string typeName = radialset.getTypeName();
  std::string name     = typeName; // name used

  // Defaults if missing in table
  int dataMissingValue         = -99;
  int dataNCValue              = -999;
  int dataScale                = 10; // radial default
  SentinelDouble w2Missing     = Constants::MissingData;
  SentinelDouble w2Unavailable = Constants::DataUnavailable;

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

  const size_t num_radials = radialset.getNumRadials();
  const size_t num_gates   = radialset.getNumGates();

  if ((num_radials == 0) || (num_gates == 0) ||
    (num_radials > static_cast<size_t>(std::numeric_limits<int>::max())) ||
    (num_gates > static_cast<size_t>(std::numeric_limits<int>::max())))
  {
    fLogSevere("HMRG writer: invalid RadialSet dimensions ({} x {})", num_radials, num_gates);
    return false;
  }

  auto& azimuth = radialset.getFloat1DRef(RadialSet::Azimuth);

  // ----------------------------------------------------------------------------
  // Check all angles between radials are the same (comparing in hundredths of a degree to match headerScale=100)
  int oldDeltaScaled     = 0;
  float firstAzimuthDegs = 0.0f;

  for (size_t i = 0; i < num_radials; ++i) {
    float curAzimuth = std::fmod(azimuth[i], 360.0f);
    if (curAzimuth < 0.0f) { curAzimuth += 360.0f; }
    if (i == 0) { firstAzimuthDegs = curAzimuth; continue; }
    float prevAzimuth = std::fmod(azimuth[i - 1], 360.0f);
    if (prevAzimuth < 0.0f) { prevAzimuth += 360.0f; }
    float diffDeg = curAzimuth - prevAzimuth;
    if (diffDeg < 0.0f) { diffDeg += 360.0f; }
    const int newDeltaScaled = static_cast<int>(std::lround(diffDeg * 100.0f));
    if (i == 1) { oldDeltaScaled = newDeltaScaled; continue; }

    // Allow +/- 0.02 deg jitter before rejecting as non-uniform
    if (std::abs(newDeltaScaled - oldDeltaScaled) > 2) {
      fLogSevere("RadialSet azimuth {} and {}", curAzimuth, prevAzimuth);
      fLogSevere("RadialSet azimuth degree gap is not uniform: {:.2f} != {:.2f}, we can't write this",
        newDeltaScaled / 100.0f, oldDeltaScaled / 100.0f);
      return false;
    }
  }
  const float azimuthResDegs = (num_radials > 1) ? (static_cast<float>(oldDeltaScaled) / 100.0f) : 1.0f;

  // ----------------------------------------------------------------------------
  // Check all gatewidths are the same
  auto& gatewidth = radialset.getFloat1DRef(RadialSet::GateWidth);
  float gateW     = 0.0f;

  for (size_t i = 0; i < num_radials; ++i) {
    if (i == 0) { gateW = gatewidth[i]; continue; }
    if (gatewidth[i] != gateW) {
      fLogSevere("RadialSet gatewidth gap is not uniform: {} != {}, we can't write this.",
        gatewidth[i], gateW);
      return false;
    }
  }
  // ----------------------------------------------------------------------------
  const float gateSpacingMeters = gateW;

  const int headerScale = 100;

  // Get radar name or set to NONE if missing
  std::string radarName = radialset.getRadarName();

  if (radarName.empty()) {
    radarName = "NONE";
  }
  g.writeString(radarName, 4);

  // name passed in was used to check type
  g.writeInt(headerScale);

  auto loc = radialset.getLocation();
  const float radarMSLmeters = loc.getHeightKM() * 1000.0f;

  fLogDebug("  write: radarMSLmeters = {}", radarMSLmeters);
  fLogDebug("  write: loc.getHeightKM() = {}", loc.getHeightKM());
  const float radarLatDegs = static_cast<float>(loc.getLatitudeDeg());
  const float radarLonDegs = static_cast<float>(loc.getLongitudeDeg());

  g.writeScaledInt(radarMSLmeters, static_cast<float>(headerScale)); // 9-12
  g.writeFloat(radarLatDegs);                                        // 13-16
  g.writeFloat(radarLonDegs);                                        // 17-20

  // Time
  g.writeTime(radialset.getTime());

  const float nyquist = radialset.getGlobalNyquistVelocity() > 0.0f ?
    radialset.getGlobalNyquistVelocity() : 10.0f;

  g.writeScaledInt(nyquist, static_cast<float>(headerScale)); // 45-48

  g.writeInt(radialset.getVCP()); // 49-52

  const int tiltNumber = 1;

  g.writeInt(tiltNumber); // 53-56

  const float elevAngleDegs = radialset.getElevationDegs();

  g.writeScaledInt(elevAngleDegs, static_cast<float>(headerScale)); // 57-60

  // Get data
  auto& data = radialset.getFloat2DRef();

  g.writeInt(static_cast<int>(num_radials));                           // 61-64
  g.writeInt(static_cast<int>(num_gates));                             // 65-68
  g.writeScaledInt(firstAzimuthDegs, static_cast<float>(headerScale)); // 69-72
  g.writeScaledInt(azimuthResDegs, static_cast<float>(headerScale));   // 73-76
  const float distanceToFirstGateMeters = static_cast<float>(radialset.getDistanceToFirstGateM());

  g.writeScaledInt(distanceToFirstGateMeters, static_cast<float>(headerScale)); // 77-80
  g.writeScaledInt(gateSpacingMeters, static_cast<float>(headerScale));         // 81-84

  g.writeString(name, 20); // 85-104

  g.writeString(units, 6); // 105-110

  g.writeInt(dataScale);

  // Header stores UNSCALED missing value (matching HmrgLatLonGrids and both HMRG readers)
  g.writeInt(dataMissingValue);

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

  // The placeholder.. 8 ints
  for (size_t i = 0; i < 8; i++) {
    g.writeInt(0);
  }

  const size_t totalItems         = num_radials * num_gates;
  constexpr size_t kMaxChunkItems = 524288;
  const size_t bufCap = std::min(totalItems, kMaxChunkItems);
  std::vector<short int> rawBuffer(bufCap);

  size_t at = 0;

  for (size_t i = 0; i < num_radials; ++i) {
    for (size_t j = 0; j < num_gates; ++j) {
      rawBuffer[at] = IOHmrg::toHmrgValue(data[i][j], dataUnavailable, dataMissing,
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

  return true;
} // HmrgRadialSet::writeRadialSet
