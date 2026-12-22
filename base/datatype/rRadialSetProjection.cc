#include "rRadialSetProjection.h"
#include "rRadialSet.h"

#include <algorithm>
#include <cmath>
#include <iostream>

using namespace rapio;

RadialSetMapper::RadialSetMapper(const RadialSet& source, const RadialSet& dest, bool projectGround)
  : myAccuracy(1000),
  myAccuracy360(360 * 1000),
  myAzToRadialNum(367 * 1000 + 1, -1)
{
  // Range (Gate) Parameters
  mySrcFirstGate = source.getDistanceToFirstGateM();
  mySrcGateWidth = source.getGateWidthKMs() * 1000.0;
  myDstFirstGate = dest.getDistanceToFirstGateM();
  myDstGateWidth = dest.getGateWidthKMs() * 1000.0;

  // Azimuth (Radial) Parameters
  mySrcAzSpacing = source.getNumRadials() > 0 ? 360.0 / source.getNumRadials() : 1.0;
  myDstAzSpacing = dest.getNumRadials() > 0 ? 360.0 / dest.getNumRadials() : 1.0;

  // Anchor to the first azimuth in the arrays
  auto srcAzPtr = source.getFloat1DPtr(RadialSet::Azimuth);
  auto dstAzPtr = dest.getFloat1DPtr(RadialSet::Azimuth);

  mySrcStartAz = (srcAzPtr && srcAzPtr->size() > 0) ? (*srcAzPtr)[0] : 0.0;
  myDstStartAz = (dstAzPtr && dstAzPtr->size() > 0) ? (*dstAzPtr)[0] : 0.0;

  // Ground projection configuration
  myProjectGround = projectGround;
  myElevCos       = source.getElevationCos();

  const size_t num_radials = source.getNumRadials();

  if (num_radials > 0) {
    const auto * azimuths   = source.getFloat1DPtr(RadialSet::Azimuth);
    const auto * azimuthsSP = source.getFloat1DPtr(RadialSet::AzimuthalSpacing);
    if (!azimuthsSP) {
      azimuthsSP = source.getFloat1DPtr(RadialSet::AzimuthSpacing);
    }
    if (!azimuthsSP) {
      azimuthsSP = source.getFloat1DPtr(RadialSet::BeamWidth);
    }
    const int maxSize    = static_cast<int>(myAzToRadialNum.size());
    const int fullCircle = myAccuracy360;

    for (size_t i = 0; i < num_radials; ++i) {
      float az = (azimuths && i < azimuths->size()) ? (*azimuths)[i] : static_cast<float>(i * mySrcAzSpacing);
      const size_t nexti = (i == num_radials - 1) ? 0 : i + 1;
      float nextAzF      =
        (azimuths && nexti < azimuths->size()) ? (*azimuths)[nexti] : static_cast<float>(nexti * mySrcAzSpacing);
      float bw = (azimuthsSP && i < azimuthsSP->size()) ? (*azimuthsSP)[i] : static_cast<float>(mySrcAzSpacing);

      if (!std::isfinite(az) || !std::isfinite(bw) || !std::isfinite(nextAzF)) {
        continue;
      }

      int minaz  = static_cast<int>(myAccuracy * az);
      int maxaz  = static_cast<int>(myAccuracy * (bw + az) + 0.5f);
      int nextaz = static_cast<int>(myAccuracy * nextAzF);

      if (nextaz < minaz) {
        nextaz += fullCircle;
      }

      if ((maxaz > minaz) && (nextaz > maxaz) && ((nextaz - maxaz) < myAccuracy)) {
        maxaz = nextaz;
      }

      if ((minaz < 0) || (minaz >= maxSize) || (maxaz < 0) || (maxaz >= maxSize)) {
        continue;
      }

      if (maxaz > minaz) {
        for (int j = minaz; j < maxaz; ++j) {
          myAzToRadialNum[j] = static_cast<int>(i);
        }
      } else {
        for (int j = maxaz; j < minaz; ++j) {
          myAzToRadialNum[j] = static_cast<int>(i);
        }
      }
    }

    for (size_t i = fullCircle; i < myAzToRadialNum.size(); ++i) {
      if (myAzToRadialNum[i] >= 0) {
        myAzToRadialNum[i - fullCircle] = myAzToRadialNum[i];
      }
    }
  }
}

void
RadialSetMapper::map2D_Y(size_t destI_start, size_t count, float * outU) const
{
  for (size_t i = 0; i < count; ++i) {
    double destAz = (destI_start + i) * myDstAzSpacing;
    if (!std::isfinite(destAz)) {
      outU[i] = -1.0f;
      continue;
    }
    destAz = std::fmod(destAz, 360.0);
    if (destAz < 0.0) {
      destAz += 360.0;
    }

    int azNo = static_cast<int>(destAz * myAccuracy);
    if (azNo >= myAccuracy360) { azNo = 0; }

    int radialNo = -1;
    if ((azNo >= 0) && (azNo < static_cast<int>(myAzToRadialNum.size()))) {
      radialNo = myAzToRadialNum[azNo];
    }

    if (radialNo < 0) {
      outU[i] = -1.0f;
    } else {
      outU[i] = static_cast<float>(radialNo);
    }
  }
}

void
RadialSetProjection ::
initToRadialSet(RadialSet& rs)
{
  // Get the number of gates
  const size_t num_radials = rs.getNumRadials();

  myNumRadials = static_cast<int>(num_radials);
  myNumGates   = (num_radials > 0) ? static_cast<int>(rs.getNumGates()) : 0;

  // The assumption is that gatewidths are constant for the RadialSet.
  myGateWidthM       = rs.getGateWidthKMs() * 1000.0;
  myDistToFirstGateM = rs.getDistanceToFirstGateM();
  myDistToLastGateM  = myDistToFirstGateM + (myNumGates * myGateWidthM);

  const auto * azimuths   = rs.getFloat1DPtr(RadialSet::Azimuth);
  const auto * azimuthsSP = rs.getFloat1DPtr(RadialSet::AzimuthalSpacing);

  if (!azimuthsSP) {
    azimuthsSP = rs.getFloat1DPtr(RadialSet::AzimuthSpacing);
  }
  if (!azimuthsSP) {
    azimuthsSP = rs.getFloat1DPtr(RadialSet::BeamWidth);
  }
  const int maxSize    = static_cast<int>(myAzToRadialNum.size());
  const int fullCircle = 360 * myAccuracy;
  float defaultBw      = (num_radials > 0) ? (360.0f / num_radials) : 1.0f;

  myAccuracy360 = fullCircle;

  // For each radial in the source RadialSet...
  for (size_t i = 0; i < num_radials; ++i) {
    const float az     = (azimuths && i < azimuths->size()) ? (*azimuths)[i] : (i * defaultBw);
    const size_t nexti = (i == num_radials - 1) ? 0 : i + 1; // circular wrap next i

    const float bw      = (azimuthsSP && i < azimuthsSP->size()) ? (*azimuthsSP)[i] : defaultBw;
    const float nextAzF = (azimuths && nexti < azimuths->size()) ? (*azimuths)[nexti] : (nexti * defaultBw);

    if (!std::isfinite(az) || !std::isfinite(bw) || !std::isfinite(nextAzF)) {
      continue;
    }

    const int minaz = static_cast<int>(myAccuracy * az);               // current azimuth
    int maxaz       = static_cast<int>(myAccuracy * (bw + az) + 0.5f); // next azimuth using spacing
    int nextaz      = static_cast<int>(myAccuracy * nextAzF);

    // Next azimuth probably crosses the zero, so add 360 basically to make it bigger
    // This is assuming clockwise radar.
    if (nextaz < minaz) {
      nextaz += fullCircle;
    }

    // Gap fill radials if within reasonable distance.
    if ((maxaz > minaz) &&               // Clockwise monotonically increasing radar
      ( nextaz > maxaz) &&               // with a gap to next azimuth
      ( (nextaz - maxaz) < myAccuracy) ) // that's not so big as to be a sector scan
    {
      maxaz = nextaz; // Pin to the next azimuth, avoid gaps
    }

    // Ignoring radials out of bounds
    if ((minaz < 0) || (minaz >= maxSize) ||
      ( maxaz < 0) || ( maxaz >= maxSize) )
    {
      continue;
    }

    // Fill in the 'range' of bins mapping the radial coverage
    if (maxaz > minaz) {
      for (int j = minaz; j < maxaz; ++j) {
        myAzToRadialNum[j] = static_cast<int>(i);
      }
    } else {
      for (int j = maxaz; j < minaz; ++j) {
        myAzToRadialNum[j] = static_cast<int>(i);
      }
    }
  }
  // Now do the wraparound radial (the radial around zero degrees)
  for (size_t i = fullCircle; i < myAzToRadialNum.size(); ++i) {
    if (myAzToRadialNum[i] >= 0) {
      myAzToRadialNum[i - fullCircle] = myAzToRadialNum[i];
    }
  }
} // RadialSetProjection::initToRadialSet

RadialSetProjection::RadialSetProjection(const std::string& layer, RadialSet * owner, int acc)
  : DataProjection(layer),
  myAccuracy((acc > 0) ? acc : 1000),
  myAccuracy360(360 * ((acc > 0) ? acc : 1000)),
  myAzToRadialNum(367 * static_cast<size_t>((acc > 0) ? acc : 1000) + 1, -1)
{
  if (owner == nullptr) {
    return;
  }

  auto& r = *owner;

  // Initialize to given RadialSet, however accuracy and storage is now fixed.
  initToRadialSet(r);

  // Weak pointer to layer to use.  We only exist as long as RadialSet is valid
  my2DLayer = r.getFloat2DPtr(layer);
  if (my2DLayer != nullptr) {
    const auto * shape = my2DLayer->shape();
    myValidRadials = std::min(myNumRadials, static_cast<int>(shape[0]));
    myValidGates   = std::min(myNumGates, static_cast<int>(shape[1]));
  }

  // Cache stuff from RadialSet for speed
  const auto l = r.getLocation();

  myCenterLatDegs = l.getLatitudeDeg();
  myCenterLonDegs = l.getLongitudeDeg();
}

double
RadialSetProjection::getValueAtLL(double latDegs, double lonDegs)
{
  // Translate from Lat Lon to az/range
  AngleDegs azDegs;
  float rangeMeters;
  double value;
  int radial, gate;

  Project::LatLonToAzRange(myCenterLatDegs, myCenterLonDegs, latDegs, lonDegs, azDegs, rangeMeters);
  if (!getValueAtAzRange(azDegs, rangeMeters / 1000.0, value, radial, gate)) {
    value = Constants::DataUnavailable; // outside RadialSet case
  }
  return value;
}

bool
RadialSetProjection::LLCoverageCenterDegree(const float degreeOut, const size_t numRows, const size_t numCols,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  if ((numRows == 0) || (numCols == 0)) {
    return false;
  }
  Project::createLatLonGrid(myCenterLatDegs, myCenterLonDegs, degreeOut, numRows, numCols, topDegs, leftDegs,
    deltaLatDegs, deltaLonDegs);
  return true;
}

bool
RadialSetProjection::LLCoverageFull(size_t& numRows, size_t& numCols,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  // There isn't really a 'full' for radialset...so use some defaults
  numRows = 1000;
  numCols = 1000;
  double degreeOut = 10;

  // Our center location is the standard location
  Project::createLatLonGrid(myCenterLatDegs, myCenterLonDegs, degreeOut, numRows, numCols, topDegs, leftDegs,
    deltaLatDegs, deltaLonDegs);
  return true;
}
