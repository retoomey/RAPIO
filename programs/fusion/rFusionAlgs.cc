#include "rFusionAlgs.h"
#include "rColorTerm.h"
#include "rAlgConfigFile.h"
#include "rDataTypeHistory.h"
#include "rOS.h"

using namespace rapio;

void
RAPIOFusionAlgs::declareOptions(RAPIOOptions& o)
{
  o.setDescription("RAPIO Fusion Stage Three Algorithm. Fuses 3D algorithms into parallel spatial chunks.");
  o.setAuthors("Robert Toomey");

  // Optional: Let user define thread count, default to hardware concurrency
  o.optional("threads", std::to_string(std::thread::hardware_concurrency()), "Number of spatial threads to use");
}

void
RAPIOFusionAlgs::processOptions(RAPIOOptions& o)
{
  // 1. The controller's own options (like 'threads') are already parsed and ready!
  const int threads = o.getInteger("threads");

  if (threads > 0) {
    myNumThreads = static_cast<size_t>(threads);
  } else {
    size_t fallback = std::thread::hardware_concurrency();
    if (fallback == 0) { fallback = 4; }
    fLogSevere("FusionAlgs: invalid -threads value {}; defaulting to {}", threads, fallback);
    myNumThreads = fallback;
  }

  fLogInfo("FusionAlgs configuring with {} threads", myNumThreads);

  // 2. Check if an XML config was provided to the orchestrator
  // Note that this file gets read twice.  Once for main fusionAlg parameters,
  // and then again for the children algs here.
  std::string configFile = o.getString("iconfig");

  if (configFile.empty()) {
    throw StartupException("FusionAlgs requires an -iconfig XML file to load its child algorithms.");
  }

  // FIXME: Maybe we do this in firstTimeData, not sure.
  URL configUrl(configFile);
  auto configParser = AlgConfigFile::getConfigFileForURL(configUrl);

  if (!configParser) {
    throw StartupException(
      fmt::format("No configuration parser found for {}", configFile)
    );
  }

  // 3. Extract the sub-algorithms from the same file
  std::vector<AlgConfigNode> algNodes;

  if (!configParser->readMultiConfigURL(configUrl, algNodes)) {
    throw StartupException(
      fmt::format("Failed to read multi-algorithm configuration from {}", configFile)
    );
  }

  // 4. Initialize shared NSE group for all child VolumeAlgorithms
  myNSEGroup = std::make_shared<ProductGroup>("FusionAlgs_NSE_Grids", TimeDuration::Minutes(60));
  DataTypeHistory::registerForPurging(myNSEGroup);

  // 5. Spin up the children
  for (const auto& node : algNodes) {
    fLogInfo("Loading dynamic child '{}' from '{}'", node.name, node.library);

    auto basePtr   = OS::loadDynamic<RAPIOAlgorithm>(node.library, "createRAPIOAlg");
    auto volumeAlg = std::dynamic_pointer_cast<VolumeAlgorithm>(basePtr);

    if (volumeAlg) {
      RAPIOOptions scopedOptions(node.name);
      volumeAlg->declareOptions(scopedOptions);

      for (size_t i = 0; i < node.options.size(); ++i) {
        scopedOptions.storeParsedArg(node.options[i], node.values[i], false, true);
      }

      if (node.configNode) {
        scopedOptions.setConfigNode(node.configNode);
      }

      scopedOptions.setIsProcessed();

      volumeAlg->processOptions(scopedOptions);
      volumeAlg->setNSEGroup(myNSEGroup);
      myLoadedAlgorithms.push_back(volumeAlg);
    } else {
      fLogSevere("Failed to load or cast child algorithm '{}'", node.name);
    }
  }
} // RAPIOFusionAlgs::processOptions

void
RAPIOFusionAlgs::firstDataSetup()
{ }

void
RAPIOFusionAlgs::addNSEGrid(std::shared_ptr<LatLonGrid> grid)
{
  if (!grid) {
    return;
  }
  if (!myNSEGroup) {
    myNSEGroup = std::make_shared<ProductGroup>("FusionAlgs_NSE_Grids", TimeDuration::Minutes(60));
    DataTypeHistory::registerForPurging(myNSEGroup);
  }
  myNSEGroup->addDataType(std::move(grid));
  for (auto& alg : myLoadedAlgorithms) {
    if (alg && !alg->getNSEGroup()) {
      alg->setNSEGroup(myNSEGroup);
    }
  }
}

void
RAPIOFusionAlgs::addAlgorithm(std::shared_ptr<VolumeAlgorithm> alg)
{
  if (!alg) {
    return;
  }
  if (!myNSEGroup) {
    myNSEGroup = std::make_shared<ProductGroup>("FusionAlgs_NSE_Grids", TimeDuration::Minutes(60));
    DataTypeHistory::registerForPurging(myNSEGroup);
  }
  alg->setNSEGroup(myNSEGroup);
  myLoadedAlgorithms.push_back(std::move(alg));
}

void
RAPIOFusionAlgs::processVolumeGrid(std::shared_ptr<LatLonHeightGrid> llg)
{
  if (!llg) {
    return;
  }

  fLogInfo("{}{}---Stage3 (Fused Execution)---{}", ColorTerm::green(), ColorTerm::bold(), ColorTerm::reset());
  if (myLoadedAlgorithms.empty()) {
    fLogSevere("No algorithms loaded! Did you provide a valid pipeline XML via -iconfig?");
    return;
  }

  const size_t totalRows = llg->getNumLats();

  if ((totalRows == 0) || (llg->getNumLons() == 0) || (llg->getNumLayers() == 0)) {
    fLogSevere("FusionAlgs: skipping empty LatLonHeightGrid ({}x{}x{}).",
      llg->getNumLayers(), totalRows, llg->getNumLons());
    return;
  }

  // Setup all child algorithms and partition into parallel-safe vs serial-only on the main thread
  std::vector<std::shared_ptr<VolumeAlgorithm> > parallelAlgs;
  std::vector<std::shared_ptr<VolumeAlgorithm> > serialAlgs;
  std::shared_ptr<LatLonGridProjection> sharedTerrainProj;

  for (auto& alg : myLoadedAlgorithms) {
    alg->setupVolumeProcessing(llg);
    if (alg->supportsParallelRowChunks()) {
      parallelAlgs.push_back(alg);
      if (!sharedTerrainProj && alg->haveTerrain()) {
        sharedTerrainProj = alg->getTerrainProj();
      }
    } else {
      serialAlgs.push_back(alg);
    }
  }

  // Execute parallel-safe algorithms with ONE private MultiHeightGridCallback per worker thread
  if (!parallelAlgs.empty()) {
    size_t numThreads = myNumThreads;
    if (numThreads == 0) {
      numThreads = std::thread::hardware_concurrency();
    }
    if (numThreads == 0) {
      numThreads = 4;
    }

    // Clamp so we never spawn more threads than rows
    if (numThreads > totalRows) {
      numThreads = totalRows;
    }

    if (numThreads == 1) {
      auto workerCb = std::make_shared<MultiHeightGridCallback>();
      for (auto& alg : parallelAlgs) {
        workerCb->addCallback(alg->createCallback());
      }
      if (!workerCb->empty()) {
        GridChunkTask task(llg, std::move(workerCb), 0, totalRows, sharedTerrainProj);
        task.execute();
      }
    } else {
      ThreadGroup threadPool(numThreads, numThreads * 2);
      std::vector<std::shared_ptr<GridChunkTask> > tasks;
      tasks.reserve(numThreads);

      const size_t baseRows  = totalRows / numThreads;
      const size_t extraRows = totalRows % numThreads;
      size_t curY            = 0;

      for (size_t i = 0; i < numThreads; ++i) {
        const size_t chunkRows = baseRows + ((i < extraRows) ? 1 : 0);
        const size_t startY    = curY;
        const size_t endY      = startY + chunkRows;
        curY = endY;

        auto workerCb = std::make_shared<MultiHeightGridCallback>();
        for (auto& alg : parallelAlgs) {
          workerCb->addCallback(alg->createCallback());
        }
        if (!workerCb->empty()) {
          auto task = std::make_shared<GridChunkTask>(
            llg, std::move(workerCb), startY, endY, sharedTerrainProj);
          tasks.push_back(task);
          threadPool.enqueueThreadTask(task);
        }
      }

      for (auto& task : tasks) {
        task->waitUntilDone();
      }
    }
  }

  // Execute serial-only algorithms sequentially on the full grid with their preferred iterate mode
  for (auto& alg : serialAlgs) {
    auto cb = alg->createCallback();
    if (cb) {
      alg->iterate(llg, *cb, alg->getIterateMode());
    }
  }

  // Write out the products dynamically
  for (auto& alg : myLoadedAlgorithms) {
    alg->writeFinalProducts(this);
  }
} // RAPIOFusionAlgs::processVolumeGrid

void
RAPIOFusionAlgs::processNewData(rapio::RAPIOData& d)
{
  // firstDataSetup();

  // Route incoming 2D Environmental (NSE) grids into the shared NSE group
  auto llg2d = d.datatype<rapio::LatLonGrid>();
  if (llg2d != nullptr) {
    addNSEGrid(llg2d);
    return;
  }

  auto llg = d.datatype<rapio::LatLonHeightGrid>();
  if (llg != nullptr) {
    processVolumeGrid(llg);
  }
} // RAPIOFusionAlgs::processNewData

void
RAPIOFusionAlgs::processHeartbeat(const Time& /*n*/, const Time& /*p*/)
{
  if (isDaemon()) {
    fLogInfo("{}{}---Heartbeat---{}", ColorTerm::green(), ColorTerm::bold(), ColorTerm::reset());
  }
}

#ifndef RAPIO_NO_MAIN
int
main(int argc, char * argv[])
{
  RAPIOFusionAlgs alg = RAPIOFusionAlgs();

  alg.executeFromArgs(argc, argv);
}
#endif
