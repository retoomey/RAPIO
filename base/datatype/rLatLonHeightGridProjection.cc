#include "rLatLonHeightGrid.h"
#include "rLatLonHeightGridProjection.h"

#include <algorithm>
#include <cmath>

using namespace rapio;
using namespace std;

LatLonHeightGridProjection::LatLonHeightGridProjection(const std::string& layer,
  LatLonHeightGrid *                                                    owner) : DataProjection(layer)
{
  if (owner == nullptr) {
    return;
  }

  auto& l = *owner;

  my3DLayer       = l.getFloat3DPtr(layer);
  myLatNWDegs     = l.myLocation.getLatitudeDeg();
  myLonNWDegs     = l.myLocation.getLongitudeDeg();
  myLatSpacing    = l.myLatSpacing;
  myLonSpacing    = l.myLonSpacing;
  myNumLats       = l.getNumLats();
  myNumLons       = l.getNumLons();
  myInvLatSpacing = (myLatSpacing > 0.0f) ? (1.0 / static_cast<double>(myLatSpacing)) : 0.0;
  myInvLonSpacing = (myLonSpacing > 0.0f) ? (1.0 / static_cast<double>(myLonSpacing)) : 0.0;
  myLonWidth      = static_cast<double>(myLonSpacing) * static_cast<double>(myNumLons);
}

double
LatLonHeightGridProjection::getValueAtLL(double latDegs, double lonDegs)
{
  if (!my3DLayer || (myInvLatSpacing <= 0.0) || (myInvLonSpacing <= 0.0)) {
    return Constants::DataUnavailable;
  }

  // LatLonHeightGrid allocates its 3D array as { num_layers, num_lats, num_lons } -> [Ht][Lat][Lon].
  const auto * shape   = my3DLayer->shape();
  const size_t numLats = std::min(myNumLats, shape[1]);
  const size_t numLons = std::min(myNumLons, shape[2]);

  if ((shape[0] == 0) || (numLats == 0) || (numLons == 0)) {
    return Constants::DataUnavailable;
  }

  const double xd = (myLatNWDegs - latDegs) * myInvLatSpacing;

  if (!(xd >= 0.0) || (xd >= static_cast<double>(numLats))) {
    return Constants::DataUnavailable;
  }
  const size_t x = static_cast<size_t>(xd);

  double deltaLon = lonDegs - myLonNWDegs;

  if (deltaLon < 0.0) {
    deltaLon += 360.0;
  } else if ((deltaLon >= 360.0) || (deltaLon > myLonWidth)) {
    deltaLon -= 360.0;
  }

  const double yd = deltaLon * myInvLonSpacing;

  if (!(yd >= 0.0) || (yd >= static_cast<double>(numLons))) {
    return Constants::DataUnavailable;
  }
  const size_t y = static_cast<size_t>(yd);

  return (*my3DLayer)[0][x][y];
} // LatLonHeightGridProjection::getValueAtLL

bool
LatLonHeightGridProjection::LLCoverageCenterDegree(const float degreeOut, const size_t numRows, const size_t numCols,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  if ((numRows == 0) || (numCols == 0)) {
    return false;
  }

  const float lonc = static_cast<float>(myLonNWDegs + (static_cast<double>(myLonSpacing) * myNumLons * 0.5));
  const float latc = static_cast<float>(myLatNWDegs - (static_cast<double>(myLatSpacing) * myNumLats * 0.5));

  Project::createLatLonGrid(latc, lonc, degreeOut, numRows, numCols, topDegs, leftDegs, deltaLatDegs, deltaLonDegs);
  return true;
}

bool
LatLonHeightGridProjection::LLCoverageFull(size_t& numRows, size_t& numCols,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  numRows      = myNumLats;
  numCols      = myNumLons;
  topDegs      = static_cast<float>(myLatNWDegs);
  leftDegs     = static_cast<float>(myLonNWDegs);
  deltaLatDegs = -myLatSpacing;
  deltaLonDegs = myLonSpacing;
  return true;
}

bool
LatLonHeightGridProjection::LLCoverageTile(
  const size_t zoomLevel, const size_t& numRows, const size_t& numCols,
  const float centerLatDegs, const float centerLonDegs,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  if ((numRows == 0) || (numCols == 0)) {
    return false;
  }

  const double degWidth  = 360.0 / std::pow(2.0, static_cast<double>(zoomLevel));
  const double degreeOut = degWidth * 0.5;

  const double lon = centerLonDegs;

  leftDegs = static_cast<float>(lon - degreeOut);
  const double rightDegs = lon + degreeOut;
  const double width     = rightDegs - leftDegs;

  deltaLonDegs = static_cast<float>(width / static_cast<double>(numCols));
  deltaLatDegs = -deltaLonDegs;

  topDegs = static_cast<float>(centerLatDegs - (static_cast<double>(deltaLatDegs) * numRows * 0.5));
  return true;
}
