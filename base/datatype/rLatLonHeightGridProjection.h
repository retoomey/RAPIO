#pragma once
#include <rDataProjection.h>
#include <rArray.h>
#include <string>

namespace rapio
{
class LatLonHeightGrid;

class LatLonHeightGridProjection : public DataProjection
{
public:
  LatLonHeightGridProjection(const std::string& layer, LatLonHeightGrid * owner);

  virtual double
  getValueAtLL(double latDegs, double lonDegs) override;

  virtual bool
  LLCoverageCenterDegree(const float degreeOut, const size_t numRows, const size_t numCols,
    float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs) override;

  virtual bool
  LLCoverageFull(size_t& numRows, size_t& numCols,
    float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs) override;

  virtual bool
  LLCoverageTile(const size_t zoomLevel, const size_t& numRows, const size_t& numCols,
    const float centerLatDegs, const float centerLonDegs,
    float& topDegs, float& leftDegs, float& deltaLatDegs, float& deltaLonDegs) override;

protected:
  ArrayFloat3DPtr my3DLayer = nullptr;
  double myLatNWDegs        = 0.0;
  double myLonNWDegs        = 0.0;
  float myLatSpacing        = 0.0f;
  double myInvLatSpacing    = 0.0;
  float myLonSpacing        = 0.0f;
  double myInvLonSpacing    = 0.0;
  double myLonWidth         = 0.0;
  size_t myNumLats = 0;
  size_t myNumLons = 0;
};
}
