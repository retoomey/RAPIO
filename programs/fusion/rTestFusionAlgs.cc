#include "rFusionAlgs.h"
#include "r3DVil.h"
#include "r3DHDA.h"
#include "r3DColumnStats.h"
#include "r3DLayerAverage.h"
#include "r3DSCIT.h"
#include "rLatLonHeightGrid.h"
#include "rLatLonGrid.h"
#include "rDataTable.h"
#include "rConstants.h"
#include "rTime.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace rapio;

namespace {
class TestFusionAlgs : public RAPIOFusionAlgs {
public:
  TestFusionAlgs() = default;

  void
  writeOutputProduct(
    std::string_view          key,
    std::shared_ptr<DataType> outputData,
    std::map<std::string, std::string>& /*outputParams*/) override
  {
    writeOutputProduct(key, outputData);
  }

  void
  writeOutputProduct(
    std::string_view          key,
    std::shared_ptr<DataType> outputData) override
  {
    const std::string name(key);

    if (auto grid = std::dynamic_pointer_cast<LatLonGrid>(outputData)) {
      myGrids[name] = grid;
    } else if (auto table = std::dynamic_pointer_cast<DataTable>(outputData)) {
      myTables[name] = table;
    }
  }

  const std::map<std::string, std::shared_ptr<LatLonGrid> >&
  getGrids() const { return myGrids; }

  const std::map<std::string, std::shared_ptr<DataTable> >&
  getTables() const { return myTables; }

private:
  std::map<std::string, std::shared_ptr<LatLonGrid> > myGrids;
  std::map<std::string, std::shared_ptr<DataTable> > myTables;
};

std::shared_ptr<LatLonHeightGrid>
createSyntheticCube(size_t ny, size_t nx, size_t nz, const Time& now)
{
  auto cube = LatLonHeightGrid::Create(
    "Reflectivity", "dBZ",
    LLH(37.0f, -99.0f, 0.0f),
    now,
    0.05f, 0.05f, ny, nx, nz);

  for (size_t z = 0; z < nz; ++z) {
    cube->setLayerValue(z, static_cast<int>(z * 1000));
  }

  auto& data3D = cube->getFloat3DRef();
  for (size_t z = 0; z < nz; ++z) {
    for (size_t y = 0; y < ny; ++y) {
      for (size_t x = 0; x < nx; ++x) {
        data3D[z][y][x] = Constants::MissingData;
      }
    }
  }

  // Place storm cores across row boundaries (chunks for 4 threads: 0-9, 10-19, 20-29, 30-39)
  auto addStorm = [&](size_t y0, size_t y1, size_t x0, size_t x1, float peakDbz) {
      for (size_t y = y0; y <= y1 && y < ny; ++y) {
        for (size_t x = x0; x <= x1 && x < nx; ++x) {
          for (size_t z = 1; z < nz - 1; ++z) {
            const float distY = static_cast<float>(y - y0) / static_cast<float>(y1 - y0 + 1);
            const float distX = static_cast<float>(x - x0) / static_cast<float>(x1 - x0 + 1);
            const float dbz   = peakDbz - (10.0f * distY) - (8.0f * distX) - static_cast<float>(z) * 1.5f;
            if (dbz > 5.0f) {
              data3D[z][y][x] = dbz;
            }
          }
        }
      }
    };

  addStorm(2, 6, 3, 7, 58.0f);
  addStorm(8, 13, 10, 15, 64.0f);   // Crosses row 10 boundary (4-thread and 8-thread)
  addStorm(18, 23, 5, 11, 61.0f);   // Crosses row 20 boundary (4-thread and 8-thread)
  addStorm(29, 34, 14, 19, 55.0f);  // Crosses row 30 boundary (4-thread and 8-thread)
  addStorm(35, 38, 2, 5, 48.0f);

  // Add a few DataUnavailable voxels to exercise fallback paths
  if ((ny > 15) && (nx > 1)) {
    for (size_t z = 0; z < nz; ++z) {
      data3D[z][15][1] = Constants::DataUnavailable;
    }
  }

  return cube;
}

std::shared_ptr<LatLonGrid>
createNSEGrid(
  const std::string&   name,
  const LLCoverageArea& coverage,
  const Time&          now,
  float                baseMeters,
  float                latSlopeMetersPerRow,
  float                lonSlopeMetersPerCol)
{
  auto grid = LatLonGrid::Create(name, "m", now, coverage);
  auto& arr = grid->getFloat2DRef();
  const size_t ny = grid->getNumLats();
  const size_t nx = grid->getNumLons();

  for (size_t y = 0; y < ny; ++y) {
    for (size_t x = 0; x < nx; ++x) {
      arr[y][x] = baseMeters + (latSlopeMetersPerRow * static_cast<float>(y)) +
        (lonSlopeMetersPerCol * static_cast<float>(x));
    }
  }
  return grid;
}

std::shared_ptr<TestFusionAlgs>
runWithThreads(
  size_t                            numThreads,
  std::shared_ptr<LatLonHeightGrid> cube,
  std::shared_ptr<LatLonGrid>       terrain)
{
  const auto coverage = cube->getLLCoverageArea();
  const Time now      = cube->getTime();

  auto fusion = std::make_shared<TestFusionAlgs>();
  fusion->setNumThreads(numThreads);

  // Spatially varying NSE grids so any latitude-offset regression (#093) causes mismatches
  fusion->addNSEGrid(createNSEGrid("Heightof0C", coverage, now, 2500.0f, 80.0f, 15.0f));
  fusion->addNSEGrid(createNSEGrid("Heightof-10C", coverage, now, 4000.0f, 70.0f, 12.0f));
  fusion->addNSEGrid(createNSEGrid("Heightof-20C", coverage, now, 5500.0f, 65.0f, 10.0f));
  fusion->addNSEGrid(createNSEGrid("Heightof-40C", coverage, now, 7500.0f, 55.0f, 8.0f));
  fusion->addNSEGrid(createNSEGrid("TerrainElevation", coverage, now, 200.0f, 40.0f, 5.0f));

  // 1. 3DVIL
  auto vilAlg = std::make_shared<VIL>();
  fusion->addAlgorithm(vilAlg);

  // 2. 3DHDA
  auto hdaAlg = std::make_shared<HDAAlg>();
  fusion->addAlgorithm(hdaAlg);

  // 3a. 3DColumnStats (all full-column reductions)
  auto statsAll = std::make_shared<ColumnStatsAlg>();
  statsAll->parseOpsString("all");
  statsAll->setThreshold(40.0f);
  fusion->addAlgorithm(statsAll);

  // 3b. 3DColumnStats (terrain-relative AGL window)
  auto statsAgl = std::make_shared<ColumnStatsAlg>();
  statsAgl->parseOpsString("max");
  statsAgl->setBottomAglKMs(0.0f);
  statsAgl->setTopAglKMs(4.0f);
  statsAgl->setTerrainData(terrain);
  fusion->addAlgorithm(statsAgl);

  // 4. 3DLayerAverage (exercises all 8 op types)
  const std::string layerXml =
    R"XML(
<w2merger>
  <layeraverage nameof3dgrid="Reflectivity" unit="dBZ" colormap="Reflectivity">
    <product name="ReflAt0C" outputheight="HeightAt0C" operation="at">
      <height product="Heightof0C" default="4000"/>
    </product>
    <product name="EchoTop_30" operation="echotop" threshold="30"/>
    <product name="CloudTop" operation="cloudtop"/>
    <product name="Depth_30" operation="depth" threshold="30"/>
    <product name="LayerAvg_0C_20C" outputheight="HeightAvg_0C_20C" operation="avg">
      <height product="Heightof0C" default="4000"/>
      <height product="Heightof-20C" default="6500"/>
    </product>
    <product name="LowestAlt_0C_20C" outputheight="HeightLowest_0C_20C" operation="lowestalt">
      <height product="Heightof0C" default="4000"/>
      <height product="Heightof-20C" default="6500"/>
    </product>
    <product name="MaxRefl_0C_20C" outputheight="HeightMax_0C_20C" operation="max">
      <height product="Heightof0C" default="4000"/>
      <height product="Heightof-20C" default="6500"/>
    </product>
    <product name="MinRefl_0C_20C" outputheight="HeightMin_0C_20C" operation="min">
      <height product="Heightof0C" default="4000"/>
      <height product="Heightof-20C" default="6500"/>
    </product>
  </layeraverage>
</w2merger>
)XML";
  auto layerAlg = std::make_shared<LayerAverageAlg>();
  if (!layerAlg->loadConfigFromXMLString(layerXml)) {
    std::cerr << "FAIL: Could not load LayerAverage XML config." << std::endl;
    return nullptr;
  }
  fusion->addAlgorithm(layerAlg);

  // 5. 3DSCIT (serial-only; lowers minarea so synthetic storms produce rows)
  auto scitAlg = std::make_shared<SCITAlg>();
  {
    RAPIOOptions scitOpts("3DSCIT");
    scitAlg->declareOptions(scitOpts);
    scitOpts.storeParsedArg("minarea", "1.0", false, true);
    scitOpts.setIsProcessed();
    scitAlg->processOptions(scitOpts);
  }
  fusion->addAlgorithm(scitAlg);

  fusion->processVolumeGrid(cube);
  return fusion;
}

bool
compareGrids(
  const std::string&               label,
  const std::shared_ptr<LatLonGrid>& ref,
  const std::shared_ptr<LatLonGrid>& got)
{
  if (!ref || !got) {
    std::cerr << "FAIL: Missing grid for " << label << std::endl;
    return false;
  }
  if ((ref->getNumLats() != got->getNumLats()) || (ref->getNumLons() != got->getNumLons())) {
    std::cerr << "FAIL: Shape mismatch for " << label << std::endl;
    return false;
  }

  const auto& refArr = ref->getFloat2DRef();
  const auto& gotArr = got->getFloat2DRef();
  const size_t ny    = ref->getNumLats();
  const size_t nx    = ref->getNumLons();

  for (size_t y = 0; y < ny; ++y) {
    for (size_t x = 0; x < nx; ++x) {
      const float r = refArr[y][x];
      const float g = gotArr[y][x];
      if (r != g) {
        if (std::isnan(r) && std::isnan(g)) {
          continue;
        }
        std::cerr << "FAIL: " << label << "[" << y << "][" << x << "] expected "
                  << r << ", got " << g << std::endl;
        return false;
      }
    }
  }
  return true;
}

bool
compareTables(
  const std::string&                label,
  const std::shared_ptr<DataTable>& ref,
  const std::shared_ptr<DataTable>& got)
{
  if (!ref || !got) {
    std::cerr << "FAIL: Missing table for " << label << std::endl;
    return false;
  }
  if (ref->getRowCount() != got->getRowCount()) {
    std::cerr << "FAIL: Row count mismatch for " << label << ": expected "
              << ref->getRowCount() << ", got " << got->getRowCount() << std::endl;
    return false;
  }
  const auto& colNames = ref->getColumnNames();
  if (colNames != got->getColumnNames()) {
    std::cerr << "FAIL: Schema mismatch for " << label << std::endl;
    return false;
  }
  for (const auto& colName : colNames) {
    const auto& rc = ref->getColumn(colName);
    const auto& gc = got->getColumn(colName);
    for (size_t r = 0; r < ref->getRowCount(); ++r) {
      if (rc.getCellAsString(r) != gc.getCellAsString(r)) {
        std::cerr << "FAIL: " << label << "." << colName << "[" << r << "] expected '"
                  << rc.getCellAsString(r) << "', got '" << gc.getCellAsString(r) << "'" << std::endl;
        return false;
      }
    }
  }
  return true;
}
} // namespace

int
main(int /*argc*/, char ** /*argv*/)
{
  std::cout << "--- Starting rFusionAlgs Multi-Thread Test ---" << std::endl;

  const Time now = Time::CurrentTime();
  constexpr size_t ny = 40;
  constexpr size_t nx = 24;
  constexpr size_t nz = 12;

  auto cube = createSyntheticCube(ny, nx, nz, now);
  auto terrain = createNSEGrid("Terrain", cube->getLLCoverageArea(), now, 100.0f, 60.0f, 20.0f);

  bool passed = true;

  // Test 1: Run all 5 volume algorithms with 1, 4, and 8 threads and compare bit-for-bit
  auto refRun = runWithThreads(1, cube, terrain);
  if (!refRun) {
    return 1;
  }

  const std::vector<std::string> expectedGrids = {
    "VIL", "VIL_Density", "VII", "MaxGustEstimate",
    "SHI", "POSH", "MESH",
    "ReflectivityComposite", "ReflectivityCompositeMin", "ReflectivityCompositeAbsMax",
    "ReflectivityAverage", "ReflectivityDepth", "LowHtRefl", "MaxAGL",
    "ReflAt0C", "HeightAt0C", "EchoTop_30", "CloudTop", "Depth_30",
    "LayerAvg_0C_20C", "HeightAvg_0C_20C",
    "LowestAlt_0C_20C", "HeightLowest_0C_20C",
    "MaxRefl_0C_20C", "HeightMax_0C_20C",
    "MinRefl_0C_20C", "HeightMin_0C_20C"
  };

  for (const auto& name : expectedGrids) {
    if (refRun->getGrids().find(name) == refRun->getGrids().end()) {
      std::cerr << "FAIL: Reference 1-thread run missing expected grid '" << name << "'" << std::endl;
      passed = false;
    }
  }

  auto refScitIt = refRun->getTables().find("Scit2D");
  if ((refScitIt == refRun->getTables().end()) || !refScitIt->second || (refScitIt->second->getRowCount() == 0)) {
    std::cerr << "FAIL: Expected non-empty Scit2D table from reference run." << std::endl;
    passed = false;
  }

  for (size_t threads : { size_t(4), size_t(8) }) {
    auto mtRun = runWithThreads(threads, cube, terrain);
    if (!mtRun) {
      return 1;
    }

    if (mtRun->getGrids().size() != refRun->getGrids().size()) {
      std::cerr << "FAIL: Grid count mismatch for threads=" << threads << std::endl;
      passed = false;
    } else {
      for (const auto& kv : refRun->getGrids()) {
        auto it = mtRun->getGrids().find(kv.first);
        if (it == mtRun->getGrids().end()) {
          std::cerr << "FAIL: Missing grid '" << kv.first << "' for threads=" << threads << std::endl;
          passed = false;
        } else if (!compareGrids(kv.first + " (t=" + std::to_string(threads) + ")", kv.second, it->second)) {
          passed = false;
        }
      }
    }

    if (mtRun->getTables().size() != refRun->getTables().size()) {
      std::cerr << "FAIL: Table count mismatch for threads=" << threads << std::endl;
      passed = false;
    } else {
      for (const auto& kv : refRun->getTables()) {
        auto it = mtRun->getTables().find(kv.first);
        if (it == mtRun->getTables().end()) {
          std::cerr << "FAIL: Missing table '" << kv.first << "' for threads=" << threads << std::endl;
          passed = false;
        } else if (!compareTables(kv.first + " (t=" + std::to_string(threads) + ")", kv.second, it->second)) {
          passed = false;
        }
      }
    }
  }

  // Test 2: Empty 0-row LatLonHeightGrid must not divide by zero / SIGFPE (#149)
  {
    auto emptyCube = LatLonHeightGrid::Create(
      "Reflectivity", "dBZ",
      LLH(35.0f, -98.0f, 0.0f),
      now,
      0.05f, 0.05f, 0, 10, 5);
    if (emptyCube) {
      auto fusion = std::make_shared<TestFusionAlgs>();
      fusion->setNumThreads(4);
      fusion->addAlgorithm(std::make_shared<VIL>());
      fusion->processVolumeGrid(emptyCube);
      if (!fusion->getGrids().empty()) {
        std::cerr << "FAIL: Empty 0-row grid should not emit output grids." << std::endl;
        passed = false;
      }
    }
  }

  // Test 3: -threads option parsing (#149)
  {
    const std::string cfgPath = "/tmp/rapio_test_fusionalgs_threads.xml";
    {
      std::ofstream out(cfgPath);
      out << "<w2algxml>\n  <option letter=\"threads\" value=\"3\" />\n</w2algxml>\n";
    }

    TestFusionAlgs optAlg;
    RAPIOOptions opts("rFusionAlgs");
    optAlg.declareOptions(opts);
    opts.storeParsedArg("iconfig", cfgPath, false, true);
    opts.storeParsedArg("threads", "3", false, true);
    opts.setIsProcessed();
    optAlg.processOptions(opts);

    if (optAlg.getNumThreads() != 3) {
      std::cerr << "FAIL: Expected getNumThreads() == 3, got " << optAlg.getNumThreads() << std::endl;
      passed = false;
    }

    TestFusionAlgs zeroOptAlg;
    RAPIOOptions zeroOpts("rFusionAlgs");
    zeroOptAlg.declareOptions(zeroOpts);
    zeroOpts.storeParsedArg("iconfig", cfgPath, false, true);
    zeroOpts.storeParsedArg("threads", "0", false, true);
    zeroOpts.setIsProcessed();
    zeroOptAlg.processOptions(zeroOpts);

    if (zeroOptAlg.getNumThreads() == 0) {
      std::cerr << "FAIL: Expected threads=0 to fall back to a positive thread count." << std::endl;
      passed = false;
    }

    std::remove(cfgPath.c_str());
  }

  // Test 4: 3DVIL sentinel/negative-dBZ handling and MaxGustEstimate et18 unit fix (#111)
  {
    auto vilCube = LatLonHeightGrid::Create(
      "Reflectivity", "dBZ",
      LLH(35.0f, -97.0f, 0.0f),
      now,
      0.05f, 0.05f, 1, 6, 13);
    for (size_t z = 0; z < 13; ++z) {
      vilCube->setLayerValue(z, static_cast<int>(z * 1000));
    }
    auto& arr = vilCube->getFloat3DRef();
    for (size_t z = 0; z < 13; ++z) {
      arr[z][0][0] = -20.0f;                                  // Negative dBZ
      arr[z][0][1] = Constants::RangeFolded;                  // RangeFolded sentinel
      arr[z][0][2] = std::numeric_limits<float>::quiet_NaN(); // NaN
      arr[z][0][3] = (z <= 10) ? 45.0f : Constants::MissingData;
      arr[z][0][4] = (z <= 12) ? 25.0f : Constants::MissingData;
      arr[z][0][5] = Constants::MissingData;
    }

    auto fusion = std::make_shared<TestFusionAlgs>();
    fusion->setNumThreads(1);
    fusion->addAlgorithm(std::make_shared<VIL>());
    fusion->processVolumeGrid(vilCube);

    const auto& vil  = fusion->getGrids().at("VIL")->getFloat2DRef();
    const auto& vild = fusion->getGrids().at("VIL_Density")->getFloat2DRef();
    const auto& vii  = fusion->getGrids().at("VII")->getFloat2DRef();
    const auto& gust = fusion->getGrids().at("MaxGustEstimate")->getFloat2DRef();

    for (size_t x : { size_t(0), size_t(1), size_t(2), size_t(5) }) {
      if ((vil[0][x] != Constants::MissingData) ||
        (vild[0][x] != Constants::MissingData) ||
        (vii[0][x] != Constants::MissingData) ||
        (gust[0][x] != Constants::MissingData))
      {
        std::cerr << "FAIL: 3DVIL col " << x << " expected MissingData, got vil="
                  << vil[0][x] << " vild=" << vild[0][x] << " vii=" << vii[0][x]
                  << " gust=" << gust[0][x] << std::endl;
        passed = false;
      }
    }

    const float expectedWt45 = std::pow(std::pow(10.0f, 45.0f / 10.0f), 4.0f / 7.0f);
    // 11 layers (z=0..10), each hdiff=1000m (z=0 uses z=1..0=1000m)
    const float expectedVil  = 0.00000344f * (11.0f * expectedWt45 * 1000.0f);
    const float expectedVild = expectedVil / 10.0f; // et18 = 10000m = 10km
    const float expectedGust = std::sqrt(std::max(0.0f,
        (15.780608f * expectedVil) - (0.0000023810964f * 10000.0f * 10000.0f)));

    if ((std::fabs(vil[0][3] - expectedVil) > 1e-3f) ||
      (std::fabs(vild[0][3] - expectedVild) > 1e-3f) ||
      (std::fabs(gust[0][3] - expectedGust) > 1e-3f))
    {
      std::cerr << "FAIL: 3DVIL col 3 mismatch: vil=" << vil[0][3] << " (exp " << expectedVil
                << ") vild=" << vild[0][3] << " (exp " << expectedVild
                << ") gust=" << gust[0][3] << " (exp " << expectedGust << ")" << std::endl;
      passed = false;
    }

    // Tall weak column (25 dBZ up to 12 km): 2.3810964e-6 * 12000^2 = 342.88 > 15.78 * vil => gust = 0
    if (gust[0][4] != 0.0f) {
      std::cerr << "FAIL: 3DVIL tall weak col 4 expected MaxGustEstimate=0, got "
                << gust[0][4] << std::endl;
      passed = false;
    }
  }

  // Test 5: 3DHDA storm-tilt shift scaling and rounding (#112)
  {
    auto runHdaTilt = [&](float slopeNS, float slopeWE) {
        // Near equator (lat=0.0..0.35), spacing=0.05 deg => ~5.55 km/pixel
        auto hdaCube = LatLonHeightGrid::Create(
          "Reflectivity", "dBZ",
          LLH(0.25f, -0.25f, 0.0f),
          now,
          0.05f, 0.05f, 9, 9, 2);
        hdaCube->setLayerValue(0, 0);
        hdaCube->setLayerValue(1, 5550); // deltaHtKm = 5.55 km => exactly 1 pixel for slope=+/-1.0

        auto& a = hdaCube->getFloat3DRef();
        for (size_t z = 0; z < 2; ++z) {
          for (size_t y = 0; y < 9; ++y) {
            for (size_t x = 0; x < 9; ++x) {
              a[z][y][x] = Constants::MissingData;
            }
          }
        }
        // Place single 55 dBZ voxel at z=1 (above 0C=4000m) shifted from center (4,4)
        const int sy = static_cast<int>(std::lround(slopeNS));
        const int sx = static_cast<int>(std::lround(slopeWE));
        a[1][4 + sy][4 + sx] = 55.0f;

        auto cov    = hdaCube->getLLCoverageArea();
        auto fusion = std::make_shared<TestFusionAlgs>();
        fusion->setNumThreads(1);
        fusion->addNSEGrid(createNSEGrid("SlopeNS", cov, now, slopeNS, 0.0f, 0.0f));
        fusion->addNSEGrid(createNSEGrid("SlopeWE", cov, now, slopeWE, 0.0f, 0.0f));

        auto hdaAlg = std::make_shared<HDAAlg>();
        RAPIOOptions hdaOpts("3DHDA");
        hdaAlg->declareOptions(hdaOpts);
        hdaOpts.storeParsedArg("tilt", "true", false, true);
        hdaOpts.setIsProcessed();
        hdaAlg->processOptions(hdaOpts);
        fusion->addAlgorithm(hdaAlg);

        fusion->processVolumeGrid(hdaCube);
        return fusion;
      };

    // Case A: zero slope => tilted products match untilted exactly
    auto zeroSlope = runHdaTilt(0.0f, 0.0f);
    if (!compareGrids("HDA zero-slope SHI", zeroSlope->getGrids().at("SHI"), zeroSlope->getGrids().at("SHI_tilted")) ||
      !compareGrids("HDA zero-slope POSH", zeroSlope->getGrids().at("POSH"), zeroSlope->getGrids().at("POSH_tilted")) ||
      !compareGrids("HDA zero-slope MESH", zeroSlope->getGrids().at("MESH"), zeroSlope->getGrids().at("MESH_tilted")))
    {
      passed = false;
    }

    // Case B: +1/+1 and -1/-1 slopes shift exactly 1 pixel and match un-tilted core SHI at base (4,4)
    for (float s : { 1.0f, -1.0f }) {
      auto tiltRun = runHdaTilt(s, s);
      const auto& shi     = tiltRun->getGrids().at("SHI")->getFloat2DRef();
      const auto& shiTilt = tiltRun->getGrids().at("SHI_tilted")->getFloat2DRef();
      const int coreIdx   = 4 + static_cast<int>(std::lround(s));
      if ((shi[coreIdx][coreIdx] <= 0.0f) || (shiTilt[4][4] != shi[coreIdx][coreIdx])) {
        std::cerr << "FAIL: 3DHDA tilt (slope=" << s << ") expected SHI_tilted[4][4]="
                  << shi[coreIdx][coreIdx] << ", got " << shiTilt[4][4] << std::endl;
        passed = false;
      }
    }
  }

  // Test 6: 3DSCIT midpoint cos(lat) pixel area & cluster merge survival (#113)
  {
    auto runScit = [](std::shared_ptr<LatLonHeightGrid> scitCube, const std::string& minArea) {
        auto fusion = std::make_shared<TestFusionAlgs>();
        fusion->setNumThreads(1);
        auto scitAlg = std::make_shared<SCITAlg>();
        RAPIOOptions opts("3DSCIT");
        scitAlg->declareOptions(opts);
        opts.storeParsedArg("minarea", minArea, false, true);
        opts.setIsProcessed();
        scitAlg->processOptions(opts);
        fusion->addAlgorithm(scitAlg);
        fusion->processVolumeGrid(scitCube);
        return fusion->getTables().at("Scit2D");
      };

    // Case A: Wide latitude span (nLat=60, sLat=-40 => span=100 deg, midLat=10 deg)
    {
      auto wideCube = LatLonHeightGrid::Create(
        "Reflectivity", "dBZ",
        LLH(60.0f, -100.0f, 0.0f),
        now,
        20.0f, 1.0f, 5, 5, 1);
      wideCube->setLayerValue(0, 3000);
      auto& a = wideCube->getFloat3DRef();
      for (size_t y = 0; y < 5; ++y) {
        for (size_t x = 0; x < 5; ++x) {
          a[0][y][x] = Constants::MissingData;
        }
      }
      a[0][2][2] = 40.0f;

      auto tbl = runScit(wideCube, "10.0");
      if (!tbl || (tbl->getRowCount() == 0)) {
        std::cerr << "FAIL: 3DSCIT wide-span grid dropped valid storm cell (cos(span) bug)." << std::endl;
        passed = false;
      }
    }

    // Case B: High latitude (60N, small span=2 deg) must use cos(60)=0.5, not cos(2)~1.0
    {
      auto highLatCube = LatLonHeightGrid::Create(
        "Reflectivity", "dBZ",
        LLH(61.0f, -100.0f, 0.0f),
        now,
        0.5f, 0.5f, 4, 4, 1);
      highLatCube->setLayerValue(0, 3000);
      auto& a = highLatCube->getFloat3DRef();
      for (size_t y = 0; y < 4; ++y) {
        for (size_t x = 0; x < 4; ++x) {
          a[0][y][x] = Constants::MissingData;
        }
      }
      a[0][1][1] = 40.0f;
      // baseArea = (0.5*111)^2 = 3080.25 km^2; at midLat=60N, pixelArea ~= 1540.125 km^2 (vs 3078 at 2 deg)
      auto tblFiltered = runScit(highLatCube, "2000.0");
      if (!tblFiltered || (tblFiltered->getRowCount() != 0)) {
        std::cerr << "FAIL: 3DSCIT 60N small cell should be filtered out by cos(60) area." << std::endl;
        passed = false;
      }
      auto tblKept = runScit(highLatCube, "1000.0");
      if (!tblKept || (tblKept->getRowCount() != 1)) {
        std::cerr << "FAIL: 3DSCIT 60N cell should survive minarea=1000." << std::endl;
        passed = false;
      }
    }

    // Case C: Merged U-shaped 35 dBZ sub-cluster inside larger 30 dBZ parent
    {
      // Near equator: 0.01 deg => ~1.2321 km^2 per pixel
      auto mergeCube = LatLonHeightGrid::Create(
        "Reflectivity", "dBZ",
        LLH(0.05f, -100.0f, 0.0f),
        now,
        0.01f, 0.01f, 6, 6, 1);
      mergeCube->setLayerValue(0, 3000);
      auto& a = mergeCube->getFloat3DRef();
      for (size_t y = 0; y < 6; ++y) {
        for (size_t x = 0; x < 6; ++x) {
          a[0][y][x] = Constants::MissingData;
        }
      }
      // 30 dBZ parent: 5x5 = 25 pixels (~30.8 km^2)
      for (size_t y = 0; y < 5; ++y) {
        for (size_t x = 0; x < 5; ++x) {
          a[0][y][x] = 30.0f;
        }
      }
      // U-shaped 35 dBZ sub-cluster: starts as two arms on row 1, merges at row 2 col 2 => 5 pixels (~6.16 km^2)
      a[0][1][1] = 35.0f;
      a[0][1][3] = 35.0f;
      a[0][2][1] = 35.0f;
      a[0][2][3] = 35.0f;
      a[0][2][2] = 35.0f;

      // minarea=10.0: merged 35 dBZ (~6.16) fails -> parent 30 dBZ (~30.8) MUST survive
      auto tblParent = runScit(mergeCube, "10.0");
      if (!tblParent || (tblParent->getRowCount() != 1) ||
        (std::fabs(std::stof(tblParent->getColumn("ReflectivityThreshold").getCellAsString(0)) - 30.0f) > 1e-3f))
      {
        const size_t rc = tblParent ? tblParent->getRowCount() : 0;
        const std::string th = (rc > 0) ? tblParent->getColumn("ReflectivityThreshold").getCellAsString(0) : "none";
        std::cerr << "FAIL: 3DSCIT merge parent survival expected 1 row @ 30 dBZ, got "
                  << rc << " rows @ " << th << std::endl;
        passed = false;
      }

      // minarea=5.0: merged 35 dBZ (~6.16) survives -> parent 30 dBZ MUST be compressed
      auto tblChild = runScit(mergeCube, "5.0");
      if (!tblChild || (tblChild->getRowCount() != 1) ||
        (std::fabs(std::stof(tblChild->getColumn("ReflectivityThreshold").getCellAsString(0)) - 35.0f) > 1e-3f))
      {
        const size_t rc = tblChild ? tblChild->getRowCount() : 0;
        const std::string th = (rc > 0) ? tblChild->getColumn("ReflectivityThreshold").getCellAsString(0) : "none";
        std::cerr << "FAIL: 3DSCIT merge child survival expected 1 row @ 35 dBZ, got "
                  << rc << " rows @ " << th << std::endl;
        passed = false;
      }
    }
  }

  if (passed) {
    std::cout << "PASS: All rFusionAlgs multi-thread tests succeeded." << std::endl;
    return 0;
  }
  return 1;
}
