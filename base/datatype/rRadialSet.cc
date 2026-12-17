#include "rRadialSet.h"
#include "rRadialSetProjection.h"
#include "rRadialSetIterator.h"
#include "rArrayPipeline.h"
#include "rSparseEncoder.h"

#include "rError.h"
#include "rUnit.h"
#include "rLLH.h"

#include "rProcessTimer.h"

#include <cmath>

using namespace rapio;
using namespace std;

std::string
RadialSet::getGeneratedSubtype() const
{
  return (formatString(getElevationDegs(), 5, 2)); // RadialSet
}

RadialSet::RadialSet() : myElevAngleDegs(0), myElevCos(1), myElevTan(0), myFirstGateDistanceM(0),
  myHaveTerrain(false)
{
  setDataType("RadialSet");
}

std::shared_ptr<RadialSet>
RadialSet::Create(
  std::string_view TypeName,
  std::string_view Units,
  const LLH        & center,
  const Time       & datatime,
  const float      elevationDegrees,
  const float      firstGateDistanceMeters,
  const float      gateWidthMeters,
  const size_t     num_radials,
  const size_t     num_gates)
{
  auto newonesp = std::make_shared<RadialSet>();

  newonesp->init(TypeName, Units, center, datatime, elevationDegrees, firstGateDistanceMeters, gateWidthMeters,
    num_radials, num_gates);
  return newonesp;
}

std::shared_ptr<RadialSet>
RadialSet::Clone() const
{
  auto nsp = std::make_shared<RadialSet>();

  RadialSet::deep_copy(nsp);
  return nsp;
}

namespace {
/* Compute slant range from ground range and elevation angle
 * This is what Lak did originally.  It assumes a flat earth
 * which starts to fail with long ranges and high elevation.
 */
inline double
computeSlantRangeSimpleKMs(double groundRangeKMs, double elevationRadians)
{
  return (groundRangeKMs / std::cos(elevationRadians));
}
}

std::shared_ptr<RadialSet>
RadialSet::Remap(const float gateWidthMeters,
  const size_t               numRadials,
  const size_t               numGates,
  bool                       projectToGround)
{
  // -------------------------------------------
  // FIXME: Maybe pass a flag to deep copy that turns off array copying
  // Only the numRadials/numGates matter which will
  // generate the arrays.  We'll deep copy over all
  // the other attributes.
  auto R = Create(getTypeName(),
      getUnits(),
      getRadarLocation(),
      getTime(),
      getElevationDegs(),
      getDistanceToFirstGateM(),
      gateWidthMeters,
      numRadials,
      numGates);

  DataType::deep_copy(R); // Needed?

  auto fullgrid = R->getFloat2D();

  fullgrid->fill(Constants::DataUnavailable);

  // Set up the new mapper with the ground projection flag
  RadialSetMapper geoMapper(*this, *R, projectToGround);

  // Create a default nearest-neighbor pipeline
  auto pipeline = ArrayPipeline::create("nearest");

  if (pipeline) {
    pipeline->remap(this->getFloat2D(), fullgrid, geoMapper);
  } else {
    fLogSevere("RadialSet::Remap failed to initialize ArrayPipeline.");
  }

  if (haveNyquistArray()) {
    R->addNyquistArray(0.0f);
    auto srcNyq = getFloat1DPtr(NyquistVelocity);
    auto dstNyq = R->getFloat1DPtr(NyquistVelocity);
    if (srcNyq && dstNyq) {
      for (size_t i = 0; i < numRadials; ++i) {
        float u = 0.0f;
        geoMapper.map2D_Y(i, 1, &u);
        if (u >= 0.0f) {
          size_t srcIdx = static_cast<size_t>(std::round(u));
          if (srcIdx >= srcNyq->size()) {
            srcIdx = srcNyq->size() - 1;
          }
          (*dstNyq)[i] = (*srcNyq)[srcIdx];
        } else {
          (*dstNyq)[i] = 0.0f;
        }
      }
    }
  }

  if (haveArrayName(RadialTime)) {
    R->addRadialTimeArray(0);
    auto srcTime = getInt1DPtr(RadialTime);
    auto dstTime = R->getInt1DPtr(RadialTime);
    if (srcTime && dstTime) {
      for (size_t i = 0; i < numRadials; ++i) {
        float u = 0.0f;
        geoMapper.map2D_Y(i, 1, &u);
        if (u >= 0.0f) {
          size_t srcIdx = static_cast<size_t>(std::round(u));
          if (srcIdx >= srcTime->size()) {
            srcIdx = srcTime->size() - 1;
          }
          (*dstTime)[i] = (*srcTime)[srcIdx];
        } else {
          (*dstTime)[i] = 0;
        }
      }
    }
  }

  if (haveArrayName(AzimuthalSpacing) || haveArrayName(AzimuthSpacing)) {
    R->addFloat1D(AzimuthalSpacing, "Degrees", { 0 }, (numRadials > 0) ? (360.0f / numRadials) : 1.0f);
  }

  return R;
} // RadialSet::Remap

std::shared_ptr<RadialSet>
RadialSet::Normalize(std::shared_ptr<RadialSet> rsIn)
{
  if (!rsIn) { return nullptr; }

  size_t actualRadials = rsIn->getNumRadials();

  // Find the nearest multiple of 360 (e.g., 360, 720, 1080, 1440...)
  // 360 Legacy or sectors
  // 720 Superres
  // For future I'd expect to see integer multiples or additions of 360,
  // or PAR with unique values.  We'd have to handle those when the time
  // comes to ensure wraparound.
  // The std::max clamp ensures we never drop to a 0 multiplier if actualRadials < 180
  size_t multiplier    = std::max<size_t>(1, std::round(actualRadials / 360.0));
  size_t targetRadials = multiplier * 360;

  if (actualRadials == targetRadials) {
    // Data is already perfectly aligned, return the exact same shared_ptr
    return rsIn;
  }

  fLogInfo("Normalizing RadialSet from {} to {} radials", actualRadials, targetRadials);

  // Return a newly allocated remapped shared_ptr
  return rsIn->Remap(rsIn->getGateWidthKMs() * 1000.0f, targetRadials, rsIn->getNumGates(), false);
}

void
RadialSet::deep_copy(const std::shared_ptr<RadialSet>& nsp) const
{
  DataGrid::deep_copy(nsp);

  // Copy our stuff
  auto & n = *nsp;

  n.myElevAngleDegs      = myElevAngleDegs; // in attributes also
  n.myElevCos            = myElevCos;
  n.myElevTan            = myElevTan;
  n.myFirstGateDistanceM = myFirstGateDistanceM; // in attributes also
  n.myHaveTerrain        = myHaveTerrain;
}

void
RadialSet::validateArrays(bool warn, float gateWidthMeters)
{
  // -----------------------------------------------------
  // Ensure primary exists.
  auto p = getFloat2D();

  if (p == nullptr) {
    if (warn) {
      fLogSevere("Radial set missing primary array.");
    }
    addFloat2D(Constants::PrimaryDataName, getUnits(), { 0, 1 });
  }

  // -----------------------------------------------------
  // Ensure Azimuth/Beamwidth vectors exist
  // AzimuthSpacing is an optional array
  float bwDegs = 1.0;
  auto az      = getAzimuthVector();

  if (az == nullptr) {
    if (warn) {
      fLogSevere("Radial set missing Azimuths, guessing from number of radials");
    }

    /** Azimuth per radial */
    auto a = addFloat1D(Azimuth, "Degrees", { 0 });
    auto num_radials = getNumRadials();

    // Last-resort fallback for corrupted Message 31 data: divide a circle by the number of radials
    // and calculate beamwidth based on that for each radial.
    auto& azimuths = a->ref();
    bwDegs = num_radials > 0 ? (360.0 / num_radials) : 1.0;
    float at = 0.0;

    for (size_t z = 0; z < num_radials; ++z) {
      azimuths[z] = at;
      at += bwDegs;
    }
  }

  // -----------------------------------------------------
  // Ensure BeamWidth vector existence
  auto bw = getBeamWidthVector();

  if (bw == nullptr) {
    if (warn) {
      fLogSevere("Radial set missing BeamWidth, guessing {} degrees.", bwDegs);
    }
    /** Beamwidth per radial */
    addFloat1D(BeamWidth, "Degrees", { 0 }, bwDegs);
  }

  // -----------------------------------------------------
  // Ensure Gate width vector existence
  /** Gate width per radial. */
  auto gw = getGateWidthVector();

  if (gw == nullptr) {
    if (warn) { }
    addFloat1D(GateWidth, "Meters", { 0 }, gateWidthMeters);
  }

  // -----------------------------------------------------
  // Inspect and normalize 1D NyquistVelocity array on read
  if (haveNyquistArray()) {
    auto nyqPtr     = getFloat1DPtr(NyquistVelocity);
    bool anyValid   = false;
    bool allValid   = (nyqPtr != nullptr) && !nyqPtr->empty();
    bool allUniform = allValid;
    float firstVal  = 0.0f;

    if (nyqPtr != nullptr) {
      for (size_t i = 0; i < nyqPtr->size(); ++i) {
        const float v    = (*nyqPtr)[i];
        const bool valid = std::isfinite(v) && Constants::isGood(v) && (v > 0.0f);
        if (valid) {
          if (!anyValid) {
            firstVal = v;
            anyValid = true;
          } else if (std::abs(v - firstVal) > 1e-3f) {
            allUniform = false;
          }
        } else {
          allValid   = false;
          allUniform = false;
        }
      }
    }

    if (!anyValid) {
      // All-missing/invalid dummy array (e.g., legacy WDSSII -99900): drop it
      // so it does not mask getGlobalNyquistVelocity().
      deleteArrayName(NyquistVelocity);
    } else if (allValid && allUniform) {
      // Uniform valid 1D array: collapse into global Nyquist_Vel attribute
      // (deletes 1D array, scrubs legacy Nyquist* globals, sets Nyquist_Vel).
      setGlobalNyquistVelocity(firstVal);
    } else if (myAttributes) {
      // Varying valid 1D array: keep array as sole source of truth and scrub globals.
      myAttributes->remove("NyquistVelocity");
      myAttributes->remove("NyquistVelocity-value");
      myAttributes->remove("NyquistVelocity-unit");
      myAttributes->remove("Nyquist_Vel");
      myAttributes->remove("Nyquist_Vel-value");
      myAttributes->remove("Nyquist_Vel-unit");
      myAttributes->remove("Nyquist_vel");
      myAttributes->remove("Nyquist_vel-value");
      myAttributes->remove("Nyquist_vel-unit");
    }
  }
} // RadialSet::validateArrays

bool
RadialSet::init(
  std::string_view TypeName,
  std::string_view Units,
  const LLH        & center,
  const Time       & datatime,
  const float      elevationDegrees,
  const float      firstGateDistanceMeters,
  const float      gateWidthMeters,
  const size_t     num_radials,
  const size_t     num_gates)
{
  DataGrid::init(TypeName, Units, center, datatime, { num_radials, num_gates }, { "Azimuth", "Gate" });

  setElevationDegs(elevationDegrees);
  myFirstGateDistanceM = firstGateDistanceMeters;

  setDataType("RadialSet");

  /** This will initialize the default arrays */
  validateArrays(false, gateWidthMeters);

  return true;
}// RadialSet::init

bool
RadialSet::initFromGlobalAttributes()
{
  bool success = true;

  DataType::initFromGlobalAttributes();

  // TypeName check, such as Reflectivity or Velocity
  if (myTypeName == "not set") {
    fLogSevere("Missing TypeName attribute such as Reflectivity.");
    success = false;
  }

  // -------------------------------------------------------
  // Elevation
  if (!getDouble("Elevation", myElevAngleDegs)) {
    fLogSevere("Missing Elevation in degrees attribute");
    success = false;
  }
  myElevCos = std::cos(myElevAngleDegs * DEG_TO_RAD);
  myElevTan = std::tan(myElevAngleDegs * DEG_TO_RAD);

  // -------------------------------------------------------
  // Range to first gate
  if (!getDouble("RangeToFirstGate", myFirstGateDistanceM)) {
    fLogInfo("Missing RangeToFirstGate attribute, will be zero.");
    myFirstGateDistanceM = 0;
  }

  return success;
} // RadialSet::initFromGlobalAttributes

void
RadialSet::updateGlobalAttributes(std::string_view encoded_type)
{
  // Note: Datatype updates the attributes -unit -value specials,
  // so don't add any after this
  DataType::updateGlobalAttributes(encoded_type);

  // Radial set only global attributes
  const double elevDegrees = getElevationDegs();

  setDouble("Elevation", elevDegrees);
  setString("ElevationUnits", "Degrees");

  const double firstGateM = getDistanceToFirstGateM();

  setDouble("RangeToFirstGate", firstGateM);
  setString("RangeToFirstGateUnits", "Meters");
}

std::shared_ptr<DataProjection>
RadialSet::getProjection(const std::string& layer)
{
  if (myDataProjection == nullptr) {
    myDataProjection = std::make_shared<RadialSetProjection>(layer, this);
  }
  return myDataProjection;
}

void
RadialSet::initTerrain()
{
  if (!myHaveTerrain) {
    if (!getFloat2D(Constants::TerrainCBBPercent)) { // Maybe disk loaded
      addFloat2D(Constants::TerrainCBBPercent, "Dimensionless", { 0, 1 });
    }
    if (!getFloat2D(Constants::TerrainPBBPercent)) {
      addFloat2D(Constants::TerrainPBBPercent, "Dimensionless", { 0, 1 });
    }
    if (!getByte2D(Constants::TerrainBeamBottomHit)) {
      addByte2D(Constants::TerrainBeamBottomHit, "Dimensionless", { 0, 1 });
    }
  }
  myHaveTerrain = true;
}

void
RadialSet::postRead(IOConfig& keys)
{
  // Uncompress the arrays if needed
  SparseEncoder::unsparse2D(*this, myDims[0].size(), myDims[1].size(), keys);

  // Post read/uncompress make sure no missing arrays.
  validateArrays(true, 250);
} // RadialSet::postRead

void
RadialSet::preWrite(IOConfig& keys)
{
  SparseEncoder::sparse2D(*this, keys); // Standard sparse of primary data (add dimension)
}

void
RadialSet::postWrite(IOConfig&)
{
  SparseEncoder::unsparseRestore(*this);
}

float
RadialSet::getGlobalNyquistVelocity() const
{
  std::string valStr;

  // Check the modern standard, then the two legacy variations
  if (getString("NyquistVelocity-value", valStr) ||
    getString("Nyquist_Vel-value", valStr) ||
    getString("Nyquist_vel-value", valStr) ||
    getString("Nyquist_Vel", valStr) ||
    getString("NyquistVelocity", valStr))
  {
    try {
      return std::stof(valStr);
    } catch (...) {
      return 0;
    }
  }

  // Fallback just in case it was stored directly as a float
  // rather than a string
  float val;

  if (getFloat("NyquistVelocity", val) || getFloat("Nyquist_Vel", val)) {
    return val;
  }

  if (haveNyquistArray()) {
    auto ptr = getFloat1DPtr(NyquistVelocity);
    if (ptr && (ptr->size() > 0)) {
      return (*ptr)[0];
    }
  }

  return 0;
} // RadialSet::getGlobalNyquistVelocity

void
RadialSet::setGlobalNyquistVelocity(float nyquist)
{
  // Wipe the array if it exists
  deleteArrayName(NyquistVelocity);

  // Wipe legacy and modern attributes to prevent collisions/confusion
  if (myAttributes) {
    myAttributes->remove("NyquistVelocity");
    myAttributes->remove("NyquistVelocity-value");
    myAttributes->remove("NyquistVelocity-unit");
    myAttributes->remove("Nyquist_Vel");
    myAttributes->remove("Nyquist_Vel-value");
    myAttributes->remove("Nyquist_Vel-unit");
    myAttributes->remove("Nyquist_vel");
    myAttributes->remove("Nyquist_vel-value");
    myAttributes->remove("Nyquist_vel-unit");
  }

  // Set the global attribute
  std::string nyqStr = std::to_string(nyquist);

  setDataAttributeValue("Nyquist_Vel", nyqStr, "MetersPerSecond");
}

bool
RadialSet::haveNyquistArray() const
{
  return haveArrayName(NyquistVelocity);
}

void
RadialSet::addNyquistArray(float initialValue)
{
  // Wipe global attributes to ensure the array is the single source of truth
  if (myAttributes) {
    myAttributes->remove("NyquistVelocity");
    myAttributes->remove("NyquistVelocity-value");
    myAttributes->remove("NyquistVelocity-unit");
    myAttributes->remove("Nyquist_Vel");
    myAttributes->remove("Nyquist_Vel-value");
    myAttributes->remove("Nyquist_Vel-unit");
    myAttributes->remove("Nyquist_vel");
    myAttributes->remove("Nyquist_vel-value");
    myAttributes->remove("Nyquist_vel-unit");
  }

  // Create the array if it doesn't exist
  auto arr = getFloat1D(NyquistVelocity);

  if (!arr) {
    arr = addFloat1D(NyquistVelocity, "MetersPerSecond", { 0 }, initialValue);
  }
}

bool
RadialSet::haveRadialTimeArray()
{
  return haveArrayName(RadialTime);
}

void
RadialSet::stormMotionAdjust(float speedMs, float directionDeg)
{
  auto * grid  = getFloat2DPtr();
  auto * azPtr = getFloat1DPtr(Azimuth);

  if (!grid || !azPtr) {
    return;
  }
  auto spVec   = getAzimuthSpacingVector();
  auto * spPtr = spVec ? spVec->ptr() : nullptr;

  const size_t nRad  = getNumRadials();
  const size_t nGate = getNumGates();

  for (size_t i = 0; i < nRad; ++i) {
    const float spacing = (spPtr && (i < spPtr->size())) ? (*spPtr)[i] : 1.0f;
    const float agl     = (*azPtr)[i] + 0.5f * spacing;
    const float adjRad  = (agl - directionDeg) * static_cast<float>(DEG_TO_RAD);
    float vr = std::cos(adjRad) * speedMs;
    vr = std::round(vr * 2.0f) * 0.5f;
    for (size_t g = 0; g < nGate; ++g) {
      float& val = (*grid)[i][g];
      if (Constants::isGood(val)) {
        val += vr;
      }
    }
  }
}

void
RadialSet::addRadialTimeArray(int initialValue)
{
  auto arr = getInt1D(RadialTime);

  if (!arr) {
    // Adds the 1D integer array mapped to dimension 0 (Azimuth)
    arr = addInt1D(RadialTime, "Milliseconds", { 0 }, initialValue);
  }
}
