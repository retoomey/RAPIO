#include "rLatLonGridProjection.h"
#include "rLatLonGrid.h"

#include <algorithm>
#include <cmath>

using namespace rapio;
using namespace std;

LatLonGridMapper::LatLonGridMapper(const LatLonGrid& source, const LatLonGrid& dest)
{
  myInNWLat      = source.getLocation().getLatitudeDeg() - (source.getLatSpacing() / 2.0);
  myInNWLon      = source.getLocation().getLongitudeDeg() + (source.getLonSpacing() / 2.0);
  myInLatSpacing = source.getLatSpacing();
  myInLonSpacing = source.getLonSpacing();

  myOutStartLat   = dest.getLocation().getLatitudeDeg() - (dest.getLatSpacing() / 2.0);
  myOutStartLon   = dest.getLocation().getLongitudeDeg() + (dest.getLonSpacing() / 2.0);
  myOutLatSpacing = dest.getLatSpacing();
  myOutLonSpacing = dest.getLonSpacing();
}

LatLonGridProjection::LatLonGridProjection(const std::string& layer, LatLonGrid * owner) : DataProjection(layer)
{
  if (owner == nullptr) {
    return;
  }

  // Grab everything we need from the LatLonGrid.
  // Note: changing LatLonGrid dimensions/spacing after this invalidates the projection.
  auto& l = *owner;

  my2DLayer       = l.getFloat2DPtr(layer);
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
LatLonGridProjection::getValueAtLL(double latDegs, double lonDegs)
{
  if (!my2DLayer || (myInvLatSpacing <= 0.0) || (myInvLonSpacing <= 0.0)) {
    return Constants::DataUnavailable;
  }

  const auto * shape   = my2DLayer->shape();
  const size_t numLats = std::min(myNumLats, shape[0]);
  const size_t numLons = std::min(myNumLons, shape[1]);

  if ((numLats == 0) || (numLons == 0)) {
    return Constants::DataUnavailable;
  }

  // myLatNWDegs / myLonNWDegs is the outer top-left (NW) corner of the grid box.
  // Cell (i, j) spans [i, i + 1) x [j, j + 1) with its center at (i + 0.5, j + 0.5),
  // so floor truncation maps every point inside cell (i, j)'s box to (i, j).
  // Checking !(xd >= 0.0) rejects negatives, NaN, and -Inf before casting to size_t.
  const double xd = (myLatNWDegs - latDegs) * myInvLatSpacing;

  if (!(xd >= 0.0) || (xd >= static_cast<double>(numLats))) {
    return Constants::DataUnavailable;
  }
  const size_t x = static_cast<size_t>(xd);

  // Wrap longitudes into [0, 360) relative to myLonNWDegs so normalized [-180, 180]
  // queries hit grids crossing +/-180 (e.g. nwLon = -200 queried at +179 -> deltaLon = +19).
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

  return (*my2DLayer)[x][y];
} // LatLonGridProjection::getValueAtLL

void
LatLonGridProjection::getValuesAtLL(const double * lats, const double * lons, float * out, size_t count)
{
  if ((out == nullptr) || (count == 0)) {
    return;
  }

  if (!my2DLayer || (lats == nullptr) || (lons == nullptr) ||
    (myInvLatSpacing <= 0.0) || (myInvLonSpacing <= 0.0))
  {
    std::fill_n(out, count, Constants::DataUnavailable);
    return;
  }

  const auto * shape   = my2DLayer->shape();
  const size_t numLats = std::min(myNumLats, shape[0]);
  const size_t numLons = std::min(myNumLons, shape[1]);
  const size_t stride  = shape[1];

  if ((numLats == 0) || (numLons == 0)) {
    std::fill_n(out, count, Constants::DataUnavailable);
    return;
  }

  // Grab the raw, contiguous memory pointer from boost::multi_array
  const float * rawData = my2DLayer->data();

  // Cache these locally to help the compiler vectorize
  const double nwLat   = myLatNWDegs;
  const double nwLon   = myLonNWDegs;
  const double invLat  = myInvLatSpacing;
  const double invLon  = myInvLonSpacing;
  const double lonW    = myLonWidth;
  const double maxLatD = static_cast<double>(numLats);
  const double maxLonD = static_cast<double>(numLons);

  for (size_t i = 0; i < count; ++i) {
    const double xd = (nwLat - lats[i]) * invLat;

    if (!(xd >= 0.0) || (xd >= maxLatD)) {
      out[i] = Constants::DataUnavailable;
      continue;
    }
    const size_t x = static_cast<size_t>(xd);

    double deltaLon = lons[i] - nwLon;
    if (deltaLon < 0.0) {
      deltaLon += 360.0;
    } else if ((deltaLon >= 360.0) || (deltaLon > lonW)) {
      deltaLon -= 360.0;
    }

    const double yd = deltaLon * invLon;

    if (!(yd >= 0.0) || (yd >= maxLonD)) {
      out[i] = Constants::DataUnavailable;
    } else {
      out[i] = rawData[x * stride + static_cast<size_t>(yd)];
    }
  }
} // LatLonGridProjection::getValuesAtLL

bool
LatLonGridProjection::LLCoverageCenterDegree(const float degreeOut, const size_t numRows, const size_t numCols,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  if ((numRows == 0) || (numCols == 0)) {
    return false;
  }

  // location is the top left, find the absolute center (for x, y > 0)
  const float lonc = static_cast<float>(myLonNWDegs + (static_cast<double>(myLonSpacing) * myNumLons * 0.5));
  const float latc = static_cast<float>(myLatNWDegs - (static_cast<double>(myLatSpacing) * myNumLats * 0.5));

  Project::createLatLonGrid(latc, lonc, degreeOut, numRows, numCols, topDegs, leftDegs, deltaLatDegs, deltaLonDegs);
  return true;
}

bool
LatLonGridProjection::LLCoverageFull(size_t& numRows, size_t& numCols,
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
LatLonGridProjection::LLCoverageTile(
  const size_t zoomLevel, const size_t& numRows, const size_t& numCols,
  const float centerLatDegs, const float centerLonDegs,
  float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs)
{
  if ((numRows == 0) || (numCols == 0)) {
    return false;
  }

  // Zoom level is based on the earth size
  // https://wiki.openstreetmap.org/wiki/Zoom_levels
  const double degWidth  = 360.0 / std::pow(2.0, static_cast<double>(zoomLevel));
  const double degreeOut = degWidth * 0.5;

  const double lon = centerLonDegs;

  leftDegs = static_cast<float>(lon - degreeOut);
  const double rightDegs = lon + degreeOut;
  const double width     = rightDegs - leftDegs;

  deltaLonDegs = static_cast<float>(width / static_cast<double>(numCols));
  deltaLatDegs = -deltaLonDegs; // keep the same square per pixel

  topDegs = static_cast<float>(centerLatDegs - (static_cast<double>(deltaLatDegs) * numRows * 0.5));
  return true;
} // LatLonGridProjection::LLCoverageTile
