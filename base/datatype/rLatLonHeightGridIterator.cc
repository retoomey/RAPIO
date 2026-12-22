#include "rLatLonHeightGridIterator.h"

using namespace rapio;

LatLonHeightGridIterator::LatLonHeightGridIterator(LatLonHeightGrid& grid, size_t startY, size_t endY)
  : myGrid(grid),
  myOutputArray(grid.getFloat3DPtr()),
  myStartY(startY),
  myEndY(endY)
{
  myLatSpacing = grid.getLatSpacing();
  myLonSpacing = grid.getLonSpacing();

  // If endY is 0, default to the full grid height
  const size_t numLats = grid.getNumLats();

  if ((myEndY == 0) || (myEndY > numLats)) {
    myEndY = numLats;
  }
  if (myStartY > myEndY) {
    myStartY = myEndY;
  }

  // Create a cache (saves on DataGrid lookup + /1000 in looping if working in KM)
  const size_t numLayers = grid.getNumLayers();

  myCachedHeightsKM.resize(numLayers);
  for (size_t z = 0; z < numLayers; ++z) {
    myCachedHeightsKM[z] = static_cast<float>(grid.getLayerValue(z)) / 1000.0f;
  }
}

void
LatLonHeightGridIterator::setOutputArray(const std::string& key)
{
  myOutputArray = myGrid.getFloat3DPtr(key);
}

void
LatLonHeightGridIterator::iterateVoxels(LatLonHeightGridCallback& callback)
{
  const size_t numLons   = myGrid.getNumLons();
  const size_t numLayers = myCachedHeightsKM.size();

  const LLH nw              = myGrid.getTopLeftLocationAt(0, 0);
  const double latStep      = static_cast<double>(myLatSpacing);
  const double lonStep      = static_cast<double>(myLonSpacing);
  const double baseStartLat = nw.getLatitudeDeg() - (latStep * 0.5);
  const double baseStartLon = nw.getLongitudeDeg() + (lonStep * 0.5);

  std::vector<double> colLonsD(numLons);

  for (size_t x = 0; x < numLons; ++x) {
    colLonsD[x] = baseStartLon + (static_cast<double>(x) * lonStep);
  }

  callback.handleBeginLoop(this, myGrid);

  // Memory-optimal loop: Z -> Y -> X
  for (size_t z = 0; z < numLayers; ++z) {
    myCurrentLayerIdx  = z;
    myCurrentHeightKMs = myCachedHeightsKM[z];

    for (size_t y = myStartY; y < myEndY; ++y) {
      myCurrentLatIdx = y;
      const double rowLatD = baseStartLat - (static_cast<double>(y) * latStep);
      myCurrentLatDegs = static_cast<float>(rowLatD);

      for (size_t x = 0; x < numLons; ++x) {
        myCurrentLonIdx = x;
        const double colLonD = colLonsD[x];
        myCurrentLonDegs = static_cast<float>(colLonD);

        // Project/calculate current terrain for this voxel
        // With the mapping might actually be slower than columns, but
        // if we end up pre mapping it will become quick.
        if (myTerrainProj) {
          const double terrM = myTerrainProj->getValueAtLL(rowLatD, colLonD);
          myCurrentTerrainHeightKMs = Constants::isGood(terrM) ? static_cast<float>(terrM / 1000.0) : 0.0f;
        } else {
          myCurrentTerrainHeightKMs = 0.0f;
        }

        callback.handleVoxel(this);
      }
    }
  }

  callback.handleEndLoop(this, myGrid);
} // LatLonHeightGridIterator::iterateVoxels

template <bool IterateUp>
void
LatLonHeightGridIterator::iterateColumnsImpl(LatLonHeightGridCallback& callback)
{
  const size_t numLons   = myGrid.getNumLons();
  const size_t numLayers = myCachedHeightsKM.size();

  const LLH nw              = myGrid.getTopLeftLocationAt(0, 0);
  const double latStep      = static_cast<double>(myLatSpacing);
  const double lonStep      = static_cast<double>(myLonSpacing);
  const double baseStartLat = nw.getLatitudeDeg() - (latStep * 0.5);
  const double baseStartLon = nw.getLongitudeDeg() + (lonStep * 0.5);

  std::vector<double> colLonsD(numLons);

  for (size_t x = 0; x < numLons; ++x) {
    colLonsD[x] = baseStartLon + (static_cast<double>(x) * lonStep);
  }

  callback.handleBeginLoop(this, myGrid);

  for (size_t y = myStartY; y < myEndY; ++y) {
    myCurrentLatIdx = y;
    const double rowLatD = baseStartLat - (static_cast<double>(y) * latStep);
    myCurrentLatDegs = static_cast<float>(rowLatD);

    for (size_t x = 0; x < numLons; ++x) {
      myCurrentLonIdx = x;
      const double colLonD = colLonsD[x];
      myCurrentLonDegs = static_cast<float>(colLonD);

      // Project/calculate current terrain for this column
      if (myTerrainProj) {
        const double terrM = myTerrainProj->getValueAtLL(rowLatD, colLonD);
        myCurrentTerrainHeightKMs = Constants::isGood(terrM) ? static_cast<float>(terrM / 1000.0) : 0.0f;
      } else {
        myCurrentTerrainHeightKMs = 0.0f;
      }

      callback.handleBeginColumn(this);

      // The compiler resolves this 'if' at compile-time and strips the dead branch!
      if (IterateUp) {
        for (size_t z = 0; z < numLayers; ++z) {
          myCurrentLayerIdx  = z;
          myCurrentHeightKMs = myCachedHeightsKM[z];
          callback.handleVoxel(this);
        }
      } else {
        for (size_t z = numLayers; z-- > 0;) {
          myCurrentLayerIdx  = z;
          myCurrentHeightKMs = myCachedHeightsKM[z];
          callback.handleVoxel(this);
        }
      }

      callback.handleEndColumn(this);
    }
  }
  callback.handleEndLoop(this, myGrid);
} // LatLonHeightGridIterator::iterateColumnsImpl

void
LatLonHeightGridIterator::iterateUpColumns(LatLonHeightGridCallback& callback)
{
  iterateColumnsImpl<true>(callback);
}

void
LatLonHeightGridIterator::iterateDownColumns(LatLonHeightGridCallback& callback)
{
  iterateColumnsImpl<false>(callback);
}
