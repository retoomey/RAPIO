#pragma once

#include <rRAPIOAlgorithm.h>
#include <rLLCoverageArea.h>
#include <rLatLonGrid.h>
#include <rLatLonGridProjection.h>
#include <rLatLonHeightGridIterator.h>
#include <rDataTypeGroup.h>
#include <rDataProjection.h>
#include <rTimeDuration.h>

#include <memory>
#include <string>
#include <string_view>
#include <map>
#include <mutex>

namespace rapio {
class LatLonHeightGrid;

/** How the iterate call works to process cells */
enum class IterateMode {
  Voxels,
  ColumnsUp,
  ColumnsDown
};

/*
 * A VolumeAlgorithm is designed to iterate over a LatLonHeightGrid
 * It may be called standalone, or as part of a group of algorithms
 * say in fusion.
 *
 * Note: For the group of algorithms, you can assume shared coverage
 * area. For example, Fusion will send the same grid to N algorithms.
 *
 * We implement some common ability for the 3D grids.
 * 1.  Optional terrain file reading/processing
 * 2.  NSE 2D environmental grid support via managed DataTypeGroup (myNSEGroup)
 *
 * @author Robert Toomey
 * @ingroup rapio_algorithm
 * @brief API implementation of a standard grid volume algorithm
 */

class VolumeAlgorithm : public RAPIOAlgorithm {
public:
  VolumeAlgorithm(const std::string& display = "Volume Algorithm")
    : RAPIOAlgorithm(display),
    myNSEGroupName(display + "_NSE_Grids"){ }

  virtual
  ~VolumeAlgorithm() = default;

  /** Declare common options */
  virtual void
  declareOptions(RAPIOOptions& o) override;

  /** Process common options */
  virtual void
  processOptions(RAPIOOptions& o) override;

  /** Preparing we do for incoming data */
  virtual void
  setupVolumeProcessing(std::shared_ptr<LatLonHeightGrid> llhg);

  /** All volume grid algorithms process volumes and typically
   * nothing else, so default to that */
  virtual void
  processNewData(RAPIOData& d) override;

  /** FusionAlgs will call this directly, passing itself as the writer.
   * This is the worker for the LatLonHeightGrid */
  virtual void
  processVolume(std::shared_ptr<LatLonHeightGrid> inputCube, RAPIOAlgorithm * writer);

  /** Get the iteration mode wanted by the algorithm */
  virtual IterateMode
  getIterateMode() const { return IterateMode::ColumnsDown; }

  /**
   * @brief Whether this algorithm's callbacks can safely execute concurrently
   *        across disjoint Y-row chunks [startY, endY) in RAPIOFusionAlgs.
   *
   * Algorithms returning true must return a fresh callback with private mutable
   * state from each createCallback() call, write only to [y][x] cells for
   * y in [startY, endY), and support IterateMode::ColumnsDown.
   */
  virtual bool
  supportsParallelRowChunks() const { return false; }

  /** Generate the callback for this particular algorithm */
  virtual std::unique_ptr<LatLonHeightGridCallback>
  createCallback() = 0;

  /** Write final products for this particular algorithm */
  virtual void
  writeFinalProducts(RAPIOAlgorithm * writer) = 0;

  /** Set our current terrain lookup */
  void
  setTerrainData(std::shared_ptr<LatLonGrid> grid,
    std::shared_ptr<LatLonGridProjection>    proj = nullptr);

  /** Do we have valid terrain? */
  bool
  haveTerrain() const { return (myTerrainProj != nullptr); }

  /** Get the current terrain projection (may be nullptr). */
  std::shared_ptr<LatLonGridProjection>
  getTerrainProj() const { return myTerrainProj; }

  /** Add a 2D environmental (NSE) grid into this algorithm's managed NSE group. */
  void
  addNSEGrid(std::shared_ptr<LatLonGrid> grid);

  /** Set a shared NSE DataTypeGroup (e.g., injected by FusionAlgs across child algorithms). */
  void
  setNSEGroup(std::shared_ptr<DataTypeGroup> group);

  /** Get the managed NSE DataTypeGroup (may be nullptr if no NSE grids have been received). */
  std::shared_ptr<DataTypeGroup>
  getNSEGroup() const { return myNSEGroup; }

  /** Look up an NSE grid by product name and return its DataProjection, or nullptr if unavailable. */
  std::shared_ptr<DataProjection>
  getNSEProjection(std::string_view productName) const;

  /** Iterate a callback for our grid in a particular order */
  void
  iterate(std::shared_ptr<LatLonHeightGrid> input, LatLonHeightGridCallback& callback, IterateMode mode);

  /**
   * @brief Hook for subclasses to initialize or resize their output grids.
   * Automatically called by processNewData before processVolume.
   */
  virtual void checkOutputGrids(std::shared_ptr<LatLonHeightGrid>){ }

protected:

  /** Lazily initialize and register myNSEGroup with DataTypeHistory for time-purging. */
  void
  ensureNSEGroup();

  /** @brief Utility method to check for grid changes between calls */
  bool
  checkCoverageChange(std::shared_ptr<LatLonHeightGrid> input);

  /**
   * @brief Loads the DEM grid into memory, utilizing a static cache to prevent
   * duplicate allocations across multiple algorithm instances.
   */
  void
  loadTerrainGrid();

  /** Remember the last coverage area for changes */
  LLCoverageArea myCachedCoverage;

  /** Managed group holding incoming 2D environmental (NSE) grids, purged by time */
  std::shared_ptr<DataTypeGroup> myNSEGroup;

  /** Name used when creating a local ProductGroup for NSE grids */
  std::string myNSEGroupName;

  /** Time window for expiring NSE grids (default 60 minutes) */
  TimeDuration myNSEWindow = TimeDuration::Minutes(60);

private:
  /** Name of the terrain file */
  std::string myTerrainFile;

  /** The current terrain grid */
  std::shared_ptr<LatLonGrid> myTerrainGrid;

  /** The current terrain projection (for values) */
  std::shared_ptr<LatLonGridProjection> myTerrainProj;

  // Note: This is because Fusion might call N VolumeAlgorithms, and several
  // may want terrain.  We don't want to duplicate terrain storage per instance.
  // So we have a static cache to share terrain data across all VolumeAlgorithm instances
  static std::map<std::string, std::shared_ptr<LatLonGrid> > ourTerrainGridCache;
  static std::map<std::string, std::shared_ptr<LatLonGridProjection> > ourTerrainProjCache;
  static std::mutex ourTerrainMutex;
};
}
