#pragma once
#include <rLatLonHeightGrid.h>
#include <rLatLonGridProjection.h>
#include <rConstants.h>

namespace rapio {
class LatLonHeightGridIterator;

/**
 * @brief Callback for a LatLonHeightGrid iterator using a visitor pattern.
 *
 * Implement this class to handle processing of each voxel within a
 * LatLonHeightGrid by subclassing and defining the `handleVoxel` method.
 * The iterator can do a subset of Y which is optimized memory access for
 * threading calls (say from FusionAlgs)
 * @ingroup rapio_utility
 * @brief Callback for a LatLonHeightGridIterator
 */
class LatLonHeightGridCallback {
public:
  virtual
  ~LatLonHeightGridCallback() = default;
  virtual void
  handleVoxel(LatLonHeightGridIterator * it) = 0;
  virtual void handleBeginColumn(LatLonHeightGridIterator *){ };
  virtual void handleEndColumn(LatLonHeightGridIterator *){ };
  virtual void handleBeginLoop(LatLonHeightGridIterator *, const LatLonHeightGrid&){ };
  virtual void handleEndLoop(LatLonHeightGridIterator *, const LatLonHeightGrid&){ };
};

/**
 * @brief Iterator for LatLonHeightGrid data with optimized performance.
 *
 * This iterator uses a visitor pattern for efficient processing of
 * large data sets, minimizing the overhead of standard iterators.
 *
 * @ingroup rapio_utility
 * @brief An iterator class for processing a LatLonHeightGrid
 */
class LatLonHeightGridIterator {
public:
  LatLonHeightGridIterator(LatLonHeightGrid& grid, size_t startY = 0, size_t endY = 0);

  /** Set the array for output of the iterator */
  void
  setOutputArray(const std::string& key = Constants::PrimaryDataName);

  // Iteration methods

  /** Iterate over voxels most efficiently. Possibly any order,
   * depending upon the underlying storage. */
  void
  iterateVoxels(LatLonHeightGridCallback& callback);

  /** Iterate over voxels, going up the vertical column.  For column algorithms.
   * This also calls the handleBeginColumn and handleEndColumn
   * methods. */
  void
  iterateUpColumns(LatLonHeightGridCallback& callback);

  /** Iterate over voxels, going down the vertical column.  For column algorithms.
   * This also calls the handleBeginColumn and handleEndColumn
   * methods. */
  void
  iterateDownColumns(LatLonHeightGridCallback& callback);

  /** Set the primary data value */
  inline void
  setValue(float v)
  {
    // Note: DataGrid 3D arrays are mapped [Z][Y][X] in memory
    if (myOutputArray) {
      (*myOutputArray)[myCurrentLayerIdx][myCurrentLatIdx][myCurrentLonIdx] = v;
    }
  }

  /** Set a terrain projection to use.  This is cpu cost over ram will project each time.
   * We 'might' provide a pre-remapped way where terrain is provided by [Y][X] which would
   * be ram cost over cpu */
  void setTerrainProj(std::shared_ptr<LatLonGridProjection> terrProj){ myTerrainProj = std::move(terrProj); }

  /** Do we have terrain information? */
  bool
  haveTerrain() const { return (myTerrainProj != nullptr); }

  /** Return terrain height in KM */
  inline float
  getTerrainHeightKMs() const { return myCurrentTerrainHeightKMs; }

  // --- Index Access ---
  inline size_t
  getCurrentLatIdx() const { return myCurrentLatIdx; }

  inline size_t
  getCurrentLonIdx() const { return myCurrentLonIdx; }

  inline size_t
  getCurrentLayerIdx() const { return myCurrentLayerIdx; }

  // --- Geolocation Access ---
  inline float
  getCurrentLatDegs() const { return myCurrentLatDegs; }

  inline float
  getCurrentLonDegs() const { return myCurrentLonDegs; }

  /** The entire height array */
  const std::vector<float>&
  getHeightsKM() const { return myCachedHeightsKM; }

  inline float
  getCurrentHeightKMs() const { return myCurrentHeightKMs; }

  inline float
  getCurrentHeightMs() const { return myCurrentHeightKMs * 1000.0f; }

  // --- Grid Metadata ---
  inline float
  getLatSpacing() const { return myLatSpacing; }

  inline float
  getLonSpacing() const { return myLonSpacing; }

  /** Get the data value */
  inline float
  getValue() const
  {
    // Note: DataGrid 3D arrays are mapped [Z][Y][X] in memory
    if (!myOutputArray) {
      return rapio::Constants::DataUnavailable;
    }
    return (*myOutputArray)[myCurrentLayerIdx][myCurrentLatIdx][myCurrentLonIdx];
  }

  // Relative access: 0,0,0 is current voxel.
  // +1 is North/East/Up, -1 is South/West/Down.
  // No wrapping.  I'm assuming we'll never cover entire earth
  // at least for now.

  /**
   * float center = it->getRelativeValue(0, 0, 0);
   * float above  = it->getRelativeValue(0, 0, 1);
   * float north  = it->getRelativeValue(0, 1, 0);
   */
  inline float
  getRelativeValue(int dx, int dy, int dz) const
  {
    if (!myOutputArray) {
      return rapio::Constants::DataUnavailable;
    }

    int nx = static_cast<int>(myCurrentLonIdx) + dx;
    int ny = static_cast<int>(myCurrentLatIdx) + dy;
    int nz = static_cast<int>(myCurrentLayerIdx) + dz;

    // The iterator hides all calculations and bounds checking
    if ((nx < 0) || (nx >= static_cast<int>(myGrid.getNumLons())) ||
      (ny < 0) || (ny >= static_cast<int>(myGrid.getNumLats())) ||
      (nz < 0) || (nz >= static_cast<int>(myGrid.getNumLayers())))
    {
      return rapio::Constants::DataUnavailable;
    }

    return (*myOutputArray)[nz][ny][nx];
  }

private:
  /** Combine up/down code to not repeat */
  template <bool IterateUp>
  void
  iterateColumnsImpl(LatLonHeightGridCallback& callback);

  LatLonHeightGrid& myGrid;
  ArrayFloat3DPtr myOutputArray = nullptr;

  size_t myCurrentLatIdx   = 0;
  size_t myCurrentLonIdx   = 0;
  size_t myCurrentLayerIdx = 0;

  float myCurrentLatDegs = 0.0f;
  float myCurrentLonDegs = 0.0f;
  std::vector<float> myCachedHeightsKM;
  float myCurrentHeightKMs = 0.0f;

  float myLatSpacing = 0.0f;
  float myLonSpacing = 0.0f;

  std::shared_ptr<LatLonGridProjection> myTerrainProj = nullptr;
  float myCurrentTerrainHeightKMs = 0.0f;

  size_t myStartY = 0; ///< For sub grids for threads
  size_t myEndY   = 0; ///< For sub grids for threads
};
} // namespace rapio
