#pragma once

#include <rThreadGroup.h>
#include <rVolumeAlgorithm.h>
#include <vector>
#include <memory>

namespace rapio {
// 1. The Composite Callback (Loop Fusion)
// Each worker thread owns its own MultiHeightGridCallback instance and the
// unique_ptrs to all child callbacks inside it.
class MultiHeightGridCallback : public LatLonHeightGridCallback {
public:
  void
  addCallback(std::unique_ptr<LatLonHeightGridCallback> cb)
  {
    if (cb) { myCallbacks.push_back(std::move(cb)); }
  }

  bool
  empty() const { return myCallbacks.empty(); }

  virtual void
  handleBeginLoop(LatLonHeightGridIterator * it, const LatLonHeightGrid& grid) override
  {
    for (auto& cb : myCallbacks) { cb->handleBeginLoop(it, grid); }
  }

  virtual void
  handleBeginColumn(LatLonHeightGridIterator * it) override
  {
    for (auto& cb : myCallbacks) { cb->handleBeginColumn(it); }
  }

  virtual void
  handleVoxel(LatLonHeightGridIterator * it) override
  {
    // The Hot Loop: One memory fetch, N algorithms process it
    for (auto& cb : myCallbacks) { cb->handleVoxel(it); }
  }

  virtual void
  handleEndColumn(LatLonHeightGridIterator * it) override
  {
    for (auto& cb : myCallbacks) { cb->handleEndColumn(it); }
  }

  virtual void
  handleEndLoop(LatLonHeightGridIterator * it, const LatLonHeightGrid& grid) override
  {
    for (auto& cb : myCallbacks) { cb->handleEndLoop(it, grid); }
  }

private:
  std::vector<std::unique_ptr<LatLonHeightGridCallback> > myCallbacks;
};

// 2. The Spatial Thread Task (Thread the Grid)
class GridChunkTask : public ThreadTask {
public:
  GridChunkTask(std::shared_ptr<LatLonHeightGrid> grid,
    std::shared_ptr<MultiHeightGridCallback>      multiCb,
    size_t startY, size_t endY,
    std::shared_ptr<LatLonGridProjection>         terrainProj = nullptr)
    : myGrid(std::move(grid)),
    myMultiCb(std::move(multiCb)),
    myStartY(startY),
    myEndY(endY),
    myTerrainProj(std::move(terrainProj)){ }

  virtual void
  execute() override
  {
    try {
      LatLonHeightGridIterator iter(*myGrid, myStartY, myEndY);
      if (myTerrainProj) {
        iter.setTerrainProj(myTerrainProj);
      }

      // We force ColumnsDown so parallel volume algorithms share the loop
      iter.iterateDownColumns(*myMultiCb);
    } catch (const std::exception& e) {
      fLogSevere("GridChunkTask exception: {}", e.what());
    } catch (...) {
      fLogSevere("GridChunkTask unknown exception");
    }

    markDone();
  }

private:
  std::shared_ptr<LatLonHeightGrid> myGrid;
  std::shared_ptr<MultiHeightGridCallback> myMultiCb;
  size_t myStartY;
  size_t myEndY;
  std::shared_ptr<LatLonGridProjection> myTerrainProj;
};

// 3. The Orchestrator
class RAPIOFusionAlgs : public rapio::RAPIOAlgorithm {
public:
  RAPIOFusionAlgs(){ };
  virtual void
  declareOptions(rapio::RAPIOOptions& o) override;
  virtual void
  processOptions(rapio::RAPIOOptions& o) override;
  virtual void
  processNewData(rapio::RAPIOData& d) override;
  virtual void
  processHeartbeat(const Time& n, const Time& p) override;

  void
  firstDataSetup();

  void
  setNumThreads(size_t numThreads) { myNumThreads = numThreads; }

  size_t
  getNumThreads() const { return myNumThreads; }

  void
  addAlgorithm(std::shared_ptr<VolumeAlgorithm> alg);

  void
  addNSEGrid(std::shared_ptr<LatLonGrid> grid);

  void
  processVolumeGrid(std::shared_ptr<LatLonHeightGrid> llg);

protected:

  /** Configured spatial thread count (0 means auto-detect hardware concurrency) */
  size_t myNumThreads = 0;

  /** Algorithm module/programs loaded dynamically */
  std::vector<std::shared_ptr<VolumeAlgorithm> > myLoadedAlgorithms;

  /** Shared NSE grid group injected into all loaded child VolumeAlgorithms */
  std::shared_ptr<DataTypeGroup> myNSEGroup;
};
} // namespace rapio
