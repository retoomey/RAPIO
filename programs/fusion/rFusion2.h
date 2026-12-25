#pragma once

#include "rRAPIOAlgorithm.h"
#include "rLLCoverageArea.h"
#include "rLLHGridN2D.h"
#include "rFusionDatabase.h"
#include "rMergerStrategy.h"

namespace rapio {
/**
 * Second stage merger/fusion algorithm.  Gathers input from single stage radar
 * processes for the intention of merging data into a final output.
 * For each tilt, a subset of R radars from a larger set of N radars is used,
 * where as the number of tiles increase, R drops due to geographic coverage.
 * Thus we have R subset of or equal to T.
 * We should horizontally scale by breaking into subtiles that cover the larger
 * merger tile.
 * Some goals:
 * 1.  Automatically tile based on given tiling sizes, vs merger using hard coded
 *     lat/lon values.
 * 2.  Attempt to time synchronize to avoid discontinuities along tile edges.
 *     This will be important to allow more than the 4 hardcoded tiles we use
 *     in the current w2merger.
 * 3.  Possibly send data using web/REST vs the raw/fml notification.
 *
 * @author Robert Toomey
 * @author Valliappa Lakshman
 *
 **/
class RAPIOFusionTwoAlg : public rapio::RAPIOAlgorithm {
public:

  /** Create tile algorithm */
  RAPIOFusionTwoAlg() : myPrecision(-1.0f), myDirty(0), myIsSetup(false){ };

  /** Declare all algorithm command line plugins */
  virtual void
  declarePlugins() override;

  /** Declare all algorithm options */
  virtual void
  declareOptions(rapio::RAPIOOptions& o) override;

  /** Process all algorithm options */
  virtual void
  processOptions(rapio::RAPIOOptions& o) override;

  /** Process a new record/datatype */
  virtual void
  processNewData(rapio::RAPIOData& d) override;

  /** Process heartbeat in subclasses.
   * @param n The actual now time triggering the event.
   * @param p The pinned sync time we're firing for. */
  virtual void
  processHeartbeat(const Time& n, const Time& p) override;

protected:

  /** Write current 3D layer */
  void
  write3DLayer(const std::string      & productKey,
    const std::string                 & aTypeName,
    IOConfig                          & extraParams,
    Time                              & outputTime);

  /** Write current 2D layers */
  void
  write2DLayers(const std::string     & productKey,
    const std::string                 & label,
    const std::string                 & aTypeName,
    IOConfig                          & extraParams,
    Time                              & outputTime);

  /** Called to merge what we have and output it */
  void
  mergeAndWriteOutput(const Time& n, const Time& p);

  /** Initialization done on first incoming data */
  void
  firstDataSetup(std::shared_ptr<BinaryTable> d);

  /** Create the cache of interpolated layers */
  void
  createLLGCache(
    const std::string   & outputName,
    const std::string   & outputUnits,
    const LLCoverageArea& g);

  /** Coordinates for the total merger grid */
  LLCoverageArea myFullGrid;

  /** The typename we use for writing cappis */
  std::string myWriteCAPPIName;

  /** The units we use for all output products */
  std::string myWriteOutputUnits;

  /** Cached set of LatLonGrids */
  std::shared_ptr<LLHGridN2D> myLLGCache;

  /** Typename (moment) linked to */
  std::string myTypeName;

  /** My database of 3D point observations */
  std::shared_ptr<FusionDatabase> myDatabase;

  /** List of active strategies */
  std::vector<std::shared_ptr<MergerStrategy>> myStrategies;

  // New strategies
  std::unique_ptr<WeightedAverageStrategy> myAverageStrategy;
  std::unique_ptr<MaximumValueStrategy>    myMaxStrategy;
  std::unique_ptr<WindSynthesisStrategy>   myWindStrategy;

  /** Precision flag for output preprocessing */
  float myPrecision;

  /** How many data files have come in since a process volume? */
  size_t myDirty;

  /** Whether firstDataSetup() has completed for this instance */
  bool myIsSetup;

  /** Partition info for our output */
  PartitionInfo myPartitionInfo;
};
}
