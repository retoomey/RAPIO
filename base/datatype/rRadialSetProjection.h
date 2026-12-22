#pragma once

#include <rDataProjection.h>
#include <rArray.h>
#include <rArraySampler.h>

#include <algorithm>
#include <cmath>
#include <vector>
#include <memory>

namespace rapio
{
class RadialSet;

/**
 * @brief Fast-path coordinate mapper for RadialSet to RadialSet resampling.
 *
 * Architecturally, there is an overlap here between the ImagePipeline (array math)
 * and DataProjection (radar physics). Rather than doing full geodetic math
 * (Dest_XY -> Lat/Lon/Elev -> Source_UV) for every gate, this mapper uses highly
 * optimized O(1) linear scaling based on azimuth and range.
 *
 * @note The `projectGround` flag is a pragmatic architectural shortcut. Ideally,
 * the ImagePipeline should be ignorant of radar physics. However, dividing by the
 * elevation cosine here injects just enough physics to handle slant-to-ground
 * range conversions without requiring a full, computationally expensive reprojection.
 */
struct RadialSetMapper : public ArrayMapper {
  double           mySrcFirstGate  = 0.0;
  double           mySrcGateWidth  = 1.0;
  double           myDstFirstGate  = 0.0;
  double           myDstGateWidth  = 1.0;
  double           mySrcAzSpacing  = 1.0;
  double           myDstAzSpacing  = 1.0;
  double           mySrcStartAz    = 0.0;
  double           myDstStartAz    = 0.0;
  bool             myProjectGround = false;
  double           myElevCos       = 1.0;
  int              myAccuracy      = 1000;
  int              myAccuracy360   = 360000;
  std::vector<int> myAzToRadialNum;

  RadialSetMapper(const RadialSet& source, const RadialSet& dest, bool projectGround);

  void
  map2D_Y(size_t destI_start, size_t count, float * outU) const override;

  void
  map2D_X(size_t destJ_start, size_t count, float * outV) const override
  {
    if (mySrcGateWidth <= 0.0) {
      for (size_t j = 0; j < count; ++j) { outV[j] = -1.0f; }
      return;
    }
    for (size_t j = 0; j < count; ++j) {
      double destRange = myDstFirstGate + ((destJ_start + j) * myDstGateWidth);
      if (myProjectGround && (myElevCos != 0.0)) {
        destRange = destRange / myElevCos;
      }
      outV[j] = static_cast<float>((destRange - mySrcFirstGate) / mySrcGateWidth);
    }
  }
};

/** Bin lookup for O(1) lookup of azimuth/range to range/gate of a RadialSet.
 * Tried a few ways of doing this, this trades a bit of memory/setup for speed.
 * Lak's smart technique avoids doing OlogN sorting/searching of azimuths.
 *
 * @author Valliappa Lakshman
 * @author Robert Toomey */
class RadialSetProjection : public DataProjection
{
public:

  /**
   * Create a radial set projection
   * Will pre-compute the radial number within this radial set
   *  that corresponds to every azimuth and provide access to
   *  this information.
   *  @param owner RadialSet we are generating a look up for.
   *  @param acc How accurate do you want the conversion to be?
   *  Larger numbers denote greater accuracy. Use at least 5. This
   *  is the accuracy of the radial lookup.
   */
  RadialSetProjection(const std::string& layer, RadialSet * owner, int acc = 1000);

  /** Attempt to quickly project from azimuth/range to radial/gate */
  inline bool
  AzRangeToRadialGate(const double& azDegs, const double& rangeKMs, int& radialNo, int& gateNo)
  {
    if ((myGateWidthM <= 0.0) || (myNumGates <= 0) || (myNumRadials <= 0) || (myAccuracy360 <= 0)) {
      return false;
    }

    const double rnMeters = rangeKMs * 1000.0;

    // ---------------------------------------
    // Range check (rejects NaN and out-of-range in two comparisons)
    if (!(rnMeters >= myDistToFirstGateM) || !(rnMeters < myDistToLastGateM)) {
      return false;
    }

    // ---------------------------------------
    // Azimuth check
    int azNo = 0;

    if (!azimuthToBin(azDegs, azNo)) {
      return false;
    }

    radialNo = myAzToRadialNum[azNo];
    if ((radialNo < 0) || (radialNo >= myNumRadials)) {
      return false;
    }

    const double r = (rnMeters - myDistToFirstGateM) / myGateWidthM;

    if (!(r >= 0.0) || !(r < static_cast<double>(myNumGates))) {
      return false;
    }

    gateNo = static_cast<int>(r);
    return true;
  } // AzRangeToRadialGate

  /** Fills in the radial number and gatenumber that correspond
   *  to the azimuth and range passed in.
   *
   *  @return true if the returned values are valid. The returned
   *  values will be invalid if the input az-ran is outside the
   *  range of the radial set.
   *
   * */
  inline bool
  getValueAtAzRange(const double& azDegs, const double& rangeKMs, double& out, int& radialNo, int& gateNo)
  {
    gateNo   = -1;
    radialNo = -1;

    if (!my2DLayer || (myGateWidthM <= 0.0) || (myValidGates <= 0) || (myValidRadials <= 0) || (myAccuracy360 <= 0)) {
      return false;
    }

    const double rnMeters = rangeKMs * 1000.0;

    // If out of range (or NaN) break early
    if (!(rnMeters >= myDistToFirstGateM) || !(rnMeters < myDistToLastGateM)) {
      return false;
    }

    int azNo = 0;

    if (!azimuthToBin(azDegs, azNo)) {
      return false;
    }

    radialNo = myAzToRadialNum[azNo];
    const bool validRadial = (radialNo >= 0) && (radialNo < myValidRadials);

    const double r = (rnMeters - myDistToFirstGateM) / myGateWidthM;

    if (!(r >= 0.0) || !(r < static_cast<double>(myValidGates))) {
      if (!validRadial) { radialNo = -1; }
      return false;
    }
    gateNo = static_cast<int>(r);

    if (!validRadial) {
      out = Constants::DataUnavailable;
      return false;
    }

    out = (*my2DLayer)[radialNo][gateNo];
    return true;
  } // getValueAtAzRange

  /** Experimental linear gate value fetcher (This dampens even with just 3 gates) */
  inline bool
  getValueAtAzRangeL(const double& azDegs, const double& rangeKMs, double& out, int& radialNo, int& gateNo)
  {
    gateNo   = -1;
    radialNo = -1;

    if (!my2DLayer || (myGateWidthM <= 0.0) || (myValidGates <= 0) || (myValidRadials <= 0) || (myAccuracy360 <= 0)) {
      return false;
    }

    const double rnMeters = rangeKMs * 1000.0;

    // ---------------------------------------
    // Range check (rejects NaN and out-of-range)
    if (!(rnMeters >= myDistToFirstGateM) || !(rnMeters < myDistToLastGateM)) {
      return false;
    }

    // ---------------------------------------
    // Azimuth check
    int azNo = 0;

    if (!azimuthToBin(azDegs, azNo)) {
      return false;
    }

    radialNo = myAzToRadialNum[azNo];
    if ((radialNo < 0) || (radialNo >= myValidRadials)) {
      radialNo = -1;
      return false;
    }

    // ---------------------------------------
    // Percentage of gate coverage and gate number
    const double r = (rnMeters - myDistToFirstGateM) / myGateWidthM;

    if (!(r >= 0.0) || !(r < static_cast<double>(myValidGates))) {
      radialNo = -1;
      return false;
    }

    gateNo = static_cast<int>(r); // Rounded floor example 15.4 --> 15

    // ---------------------------------------
    // Three gate linear interpolation idea.  May be too slow
    out = (*my2DLayer)[radialNo][gateNo];
    if (!Constants::isGood(out)) { // Can't linear with others if not a 'true' value
      return true;
    }

    const double p = r - gateNo; // Left over example 15.4-15 = .4

    // Lower/upper values if any...
    const double L = (gateNo > 0) ? (*my2DLayer)[radialNo][gateNo - 1] : Constants::DataUnavailable;
    const double U = (gateNo + 1 < myValidGates) ? (*my2DLayer)[radialNo][gateNo + 1] : Constants::DataUnavailable;

    // Original out is center in formula, for linear gate interpolation
    // ---------------------
    // |  L  |  out  |  U  |
    // ---------------------
    // p =   0  .5   1
    // ==> L +(p+.5)(out-L)   ; // out-L is distance
    // ==> out + (p-.5)(U-out); // U-out is distance
    (p <= .50) ? (Constants::isGood(L) ? out = L + (p + .5) * (out - L) : out) :
    (Constants::isGood(U) ? out = out + (p - .5) * (U - out) : out);

    return true;
  } // getValueAtAzRangeL

  /** Get a value at a lat lon for a given layer name (SpaceTime datatype) */
  virtual double
  getValueAtLL(double latDegs, double lonDegs) override;

  /** Calculate Lat Lon coverage marching grid from spatial center */
  virtual bool
  LLCoverageCenterDegree(const float degreeOut, const size_t numRows, const size_t numCols,
    float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs) override;

  /** Calculate a 'full' coverage based on the data type */
  virtual bool
  LLCoverageFull(size_t& numRows, size_t& numCols,
    float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs) override;

  /** Can be quicker to get gates from the projection */
  inline int
  getNumGates() const { return myNumGates; }

  /** Can be quicker to get radial from the projection */
  inline int
  getNumRadials() const { return myNumRadials; }

protected:

  /** Fast azimuth-to-bin helper: zero-fmod fast path for standard [0, 360) azimuths,
   *  with clean wraparound for negative or multi-turn angles and NaN/Inf rejection. */
  inline bool
  azimuthToBin(double azDegs, int& azNo) const
  {
    if ((azDegs >= 0.0) && (azDegs < 360.0)) {
      azNo = static_cast<int>(azDegs * myAccuracy);
      if (azNo >= myAccuracy360) { azNo = 0; }
      return (azNo >= 0) && (azNo < static_cast<int>(myAzToRadialNum.size()));
    }
    if (!std::isfinite(azDegs)) {
      return false;
    }
    double wrapped = std::fmod(azDegs, 360.0);

    if (wrapped < 0.0) {
      wrapped += 360.0;
    }
    azNo = static_cast<int>(wrapped * myAccuracy);
    if (azNo >= myAccuracy360) { azNo = 0; }
    return (azNo >= 0) && (azNo < static_cast<int>(myAzToRadialNum.size()));
  }

  /*** Initialize to a RadialSet */
  void
  initToRadialSet(RadialSet&);

  /** Cache current set 2D layer */
  ArrayFloat2DPtr my2DLayer = nullptr;

  // -----------------------------------------------------
  // Lookup overlay variables

  /** The precision or number of bins per radial we use for lookup */
  int myAccuracy = 1000;

  /** Cached myAccuracy times 360 for lookup speed (360*myAccuracy) */
  int myAccuracy360 = 360000;

  /** Lookup from azimuth to index of radial for this azimuth */
  std::vector<int> myAzToRadialNum;

  // -----------------------------------------------------
  // Range calculation variables

  /** The distance of a gate used for calculating range */
  double myGateWidthM = 0.0;

  /** The distance to first gate of the RadialSet we're linked to */
  double myDistToFirstGateM = 0.0;

  /** The distance at end of last gate myDistToFirstGateM+(myNumGates*myGateWidthM)*/
  double myDistToLastGateM = 0.0;

  /** The number of gates assumed for calculating range */
  int myNumGates = 0;

  /** The number of radials */
  int myNumRadials = 0;

  /** Cached validated layer bounds (min of RadialSet dims and backing multi_array shape) */
  int myValidRadials = 0;
  int myValidGates   = 0;

  // -----------------------------------------------------
  // Caching of radial set values for speed

  /** Cache center degrees */
  float myCenterLatDegs = 0.0f;

  /** Cache center degrees */
  float myCenterLonDegs = 0.0f;
};
}
