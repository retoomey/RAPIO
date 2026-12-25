#include "rFusion2.h"
#include "rFusionDatabase.h"
#include "rMergerStrategy.h"
#include "rStage2Data.h"
#include "rWindResolver.h"
#include "rFusionBinaryTable.h"
#include "rWindBinaryTable.h"
#include "rLLCoverageArea.h"
#include "rLLHGridN2D.h"
#include "rRAPIORuntime.h"
#include "rConstants.h"
#include "rTime.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace rapio;

namespace {
std::shared_ptr<LLHGridN2D>
makeCache(const LLCoverageArea& part, size_t layers)
{
  auto cache = LLHGridN2D::Create("TestCache", "dBZ", Time(1700000000, 0.0),
    LLH(part.getNWLat(), part.getNWLon(), 1.0f),
    part.getLatSpacing(), part.getLonSpacing(),
    part.getNumY(), part.getNumX(), layers);
  cache->fillPrimary(Constants::DataUnavailable);
  for (size_t z = 0; z < layers; ++z) {
    auto g = cache->get(z);
    auto w = g->addFloat2D("weights", "Dimensionless", { 0, 1 });
    w->fill(0.0f);
    g->setVisible("weights", false);
  }
  return cache;
}

class LargeStage2Storage : public Stage2Storage {
public:
  using Stage2Storage::Stage2Storage;
  std::shared_ptr<FusionBinaryTable> table() const { return myTable; }
  void fillRowMissing(size_t count) {
    for (size_t x = 0; x < count; ++x) {
      myMissingSet.set13D(x, 0, 0);
    }
  }
};

class LargeWindStage2Storage : public WindStage2Storage {
public:
  using WindStage2Storage::WindStage2Storage;
  std::shared_ptr<WindBinaryTable> table() const { return myTable; }
  void fillRowMissing(size_t count) {
    for (size_t x = 0; x < count; ++x) {
      myMissingSet.set13D(x, 0, 0);
    }
  }
};

class TestFusion2Alg : public RAPIOFusionTwoAlg {
public:
  void
  initForTest(const std::vector<std::pair<std::string, std::string> >& args)
  {
    initializePlugins();
    RAPIOOptions opts("rFusion2");
    initializeOptions(opts);
    for (const auto& kv : args) {
      opts.storeParsedArg(kv.first, kv.second, false, true);
    }
    opts.setIsProcessed();
    finalizeOptions(opts);
  }

  void callFirstDataSetup(std::shared_ptr<BinaryTable> data) { firstDataSetup(std::move(data)); }
  void callMergeAndWrite(const Time& n, const Time& p) { mergeAndWriteOutput(n, p); }
  std::shared_ptr<FusionDatabase> db() const { return myDatabase; }
  std::shared_ptr<LLHGridN2D> cache() const { return myLLGCache; }
  const PartitionInfo& partInfo() const { return myPartitionInfo; }
};

bool
runInChild(const std::function<bool()>& fn)
{
  std::cout.flush();
  std::cerr.flush();
  pid_t pid = fork();
  if (pid == 0) {
    _exit(fn() ? 0 : 1);
  }
  if (pid < 0) {
    return false;
  }
  int status = 0;
  if (waitpid(pid, &status, 0) != pid) {
    return false;
  }
  return WIFEXITED(status) && (WEXITSTATUS(status) == 0);
}

// 1. Partition-clipped FusionDatabase, OOB continue (not break), and WeightedAverageStrategy.
bool
testPartitionClipAndWeightedAverage()
{
  // Full 10x10x2, clipped DB covers [5..9] x [4..8] x [0..1] (5x5x2 = 50 voxels).
  const size_t dbX = 5, dbY = 5, dbZ = 2;
  const size_t offX = 5, offY = 4;
  FusionDatabase db(dbX, dbY, dbZ, offX, offY);
  if (db.getMissings().size() != dbX * dbY * dbZ) {
    std::cerr << "FAIL [Test1]: expected clipped missings size " << (dbX * dbY * dbZ)
              << ", got " << db.getMissings().size() << "\n";
    return false;
  }

  auto t1 = std::make_shared<FusionBinaryTable>();
  t1->setString("Radarname", "R1");
  t1->setString("Typename", "Reflectivity");
  t1->setUnits("dBZ");
  t1->setTime(Time(1700000100, 0.0));
  t1->setLong("xBase", 0);
  t1->setLong("yBase", 0);

  // Put OOB voxels BEFORE valid in-partition voxels to verify continue (not break).
  t1->add(999.0f, 1.0f, 1, 1, 0);                  // x < offX, y < offY
  t1->add(999.0f, 1.0f, 12, 5, 0);                 // x >= offX + dbX
  t1->add(20.0f, 2.0f, 6, 5, 0);                   // valid local (1,1,0) -> value 10.0
  t1->add(Constants::MissingData, 1.0f, 7, 5, 0);  // valid missing local (2,1,0)
  t1->add(40.0f, 2.0f, 8, 6, 1);                   // valid local (3,2,1) -> value 20.0

  size_t missingCnt = 0, pts = 0, total = 0;
  db.ingestNewData(t1, 1700000000, missingCnt, pts, total);
  if ((total != 5) || (pts != 2) || (missingCnt != 1)) {
    std::cerr << "FAIL [Test1]: R1 counts total=" << total << " pts=" << pts
              << " missing=" << missingCnt << "\n";
    return false;
  }

  auto t2 = std::make_shared<FusionBinaryTable>();
  t2->setString("Radarname", "R2");
  t2->setString("Typename", "Reflectivity");
  t2->setUnits("dBZ");
  t2->setTime(Time(1700000100, 0.0));
  t2->setLong("xBase", 5);
  t2->setLong("yBase", 4);
  t2->add(60.0f, 2.0f, 1, 1, 0); // global (6,5,0) -> local (1,1,0), combined = (20+60)/(2+2) = 20.0
  db.ingestNewData(t2, 1700000000, missingCnt, pts, total);

  LLCoverageArea part(40.0, -95.0, 39.5, -94.5, 0.1, 0.1, dbX, dbY);
  auto cache = makeCache(part, dbZ);

  WeightedAverageStrategy avg;
  avg.reduce(&db, cache, 1700000050, offX, offY, -1.0f);

  auto& z0 = cache->get(0)->getFloat2DRef();
  auto& z1 = cache->get(1)->getFloat2DRef();
  if (std::fabs(z0[1][1] - 20.0f) > 1e-4f) {
    std::cerr << "FAIL [Test1]: expected avg 20.0 at (1,1,0), got " << z0[1][1] << "\n";
    return false;
  }
  if (z0[1][2] != Constants::MissingData) {
    std::cerr << "FAIL [Test1]: expected MissingData at (2,1,0), got " << z0[1][2] << "\n";
    return false;
  }
  if (z0[0][0] != Constants::DataUnavailable) {
    std::cerr << "FAIL [Test1]: expected DataUnavailable at (0,0,0), got " << z0[0][0] << "\n";
    return false;
  }
  if (std::fabs(z1[2][3] - 20.0f) > 1e-4f) {
    std::cerr << "FAIL [Test1]: expected avg 20.0 at (3,2,1), got " << z1[2][3] << "\n";
    return false;
  }
  return true;
}

// 2. MaximumValueStrategy skips zero-weight observations and rounds once after max selection.
bool
testMaximumStrategyZeroWeightAndRounding()
{
  FusionDatabase db(4, 4, 1);
  size_t m = 0, p = 0, tot = 0;

  auto r1 = std::make_shared<FusionBinaryTable>();
  r1->setString("Radarname", "R1");
  r1->setTime(Time(1700000100, 0.0));
  r1->add(10.0f, 0.0f, 1, 1, 0);   // zero weight — must be skipped, not Inf/NaN
  r1->add(20.6f, 2.0f, 1, 1, 0);   // 10.3
  r1->add(5.0f, -1.0f, 2, 2, 0);   // negative weight — must be skipped
  db.ingestNewData(r1, 1700000000, m, p, tot);

  auto r2 = std::make_shared<FusionBinaryTable>();
  r2->setString("Radarname", "R2");
  r2->setTime(Time(1700000100, 0.0));
  r2->add(20.4f, 2.0f, 1, 1, 0);   // 10.2
  db.ingestNewData(r2, 1700000000, m, p, tot);

  LLCoverageArea part(40.0, -95.0, 39.6, -94.6, 0.1, 0.1, 4, 4);
  auto cache = makeCache(part, 1);

  MaximumValueStrategy maxStrat;
  // Rounding to 0.5 after max: max(10.3, 10.2) = 10.3 -> 10.5.
  maxStrat.reduce(&db, cache, 1700000050, 0, 0, 0.5f);

  auto& z0 = cache->get(0)->getFloat2DRef();
  if (!std::isfinite(z0[1][1]) || (std::fabs(z0[1][1] - 10.5f) > 1e-4f)) {
    std::cerr << "FAIL [Test2]: expected 10.5 at (1,1), got " << z0[1][1] << "\n";
    return false;
  }
  if (z0[2][2] != Constants::DataUnavailable) {
    std::cerr << "FAIL [Test2]: negative-weight cell should be DataUnavailable, got " << z0[2][2] << "\n";
    return false;
  }
  return true;
}

// 3. WindSynthesisStrategy: 2-radar orthogonal solve, 1-radar fallback, OOB continue, repeated reduce.
bool
testWindSynthesisStrategy()
{
  FusionDatabase db(4, 4, 1, 2, 3);
  size_t m = 0, p = 0, tot = 0;

  // True wind: U = 10 m/s, V = -20 m/s.
  // Radar 1 looking purely East (cx=1, cy=0) -> vr = 10
  auto r1 = std::make_shared<WindBinaryTable>();
  r1->setString("Radarname", "R1");
  r1->setTime(Time(1700000100, 0.0));
  r1->setLong("xBase", 0);
  r1->setLong("yBase", 0);
  r1->add(1.0f, 0.0f, 0.0f, 99.0f, 0.0f, 0, 0, 0); // OOB voxel before valid
  r1->add(1.0f, 0.0f, 0.0f, 10.0f, 0.0f, 3, 4, 0); // local (1,1,0): dual-radar
  r1->add(1.0f, 0.0f, 0.0f, 7.0f, 0.0f, 4, 4, 0);  // local (2,1,0): single-radar fallback
  r1->addMissing(1, 3, 0, 5);                      // global x=[1..5], y=3 -> clips to local x=[0..3], y=0
  db.ingestNewData(r1, 1700000000, m, p, tot);

  if ((p != 2) || (m != 4)) {
    std::cerr << "FAIL [Test3]: expected 2 valid wind pts and 4 clipped missing, got pts="
              << p << " missing=" << m << "\n";
    return false;
  }

  // Radar 2 looking purely North (cx=0, cy=1) -> vr = -20
  auto r2 = std::make_shared<WindBinaryTable>();
  r2->setString("Radarname", "R2");
  r2->setTime(Time(1700000100, 0.0));
  r2->setLong("xBase", 2);
  r2->setLong("yBase", 3);
  r2->add(0.0f, 1.0f, 0.0f, 0.0f, -20.0f, 1, 1, 0); // local (1,1,0)
  db.ingestNewData(r2, 1700000000, m, p, tot);

  LLCoverageArea part(40.0, -95.0, 39.6, -94.6, 0.1, 0.1, 4, 4);
  auto cache = makeCache(part, 1);

  WindSynthesisStrategy wind;
  // Run twice to ensure secondary arrays are reused without error.
  wind.reduce(&db, cache, 1700000050, 2, 3, -1.0f);
  wind.reduce(&db, cache, 1700000050, 2, 3, -1.0f);

  auto out = cache->get(0);
  auto& mag = out->getFloat2DRef();
  auto& u   = out->getFloat2DRef("U");
  auto& v   = out->getFloat2DRef("V");

  if ((std::fabs(u[1][1] - 10.0f) > 1e-4f) || (std::fabs(v[1][1] + 20.0f) > 1e-4f) ||
    (std::fabs(mag[1][1] - std::sqrt(500.0f)) > 1e-3f))
  {
    std::cerr << "FAIL [Test3]: dual-Doppler mismatch U=" << u[1][1]
              << " V=" << v[1][1] << " Mag=" << mag[1][1] << "\n";
    return false;
  }
  if ((std::fabs(u[1][2] - 7.0f) > 1e-4f) || (std::fabs(v[1][2]) > 1e-4f)) {
    std::cerr << "FAIL [Test3]: single-radar fallback mismatch U=" << u[1][2] << " V=" << v[1][2] << "\n";
    return false;
  }
  if (mag[0][0] != Constants::MissingData) {
    std::cerr << "FAIL [Test3]: clipped wind missing cell expected MissingData, got " << mag[0][0] << "\n";
    return false;
  }
  return true;
}

// 4. ObservationManager refuses the 513th source instead of wrapping 9-bit myID.
bool
testObservationManagerSourceCap()
{
  ObservationManager<short> mgr;
  mgr.lockPayloadSize(2);
  for (size_t i = 0; i < ObservationManager<short>::kMaxSources; ++i) {
    auto s = mgr.getSourceList("SRC_" + std::to_string(i), 1);
    if (!s || (s->myID != i)) {
      std::cerr << "FAIL [Test4]: failed registering source " << i << "\n";
      return false;
    }
  }
  auto overflow = mgr.getSourceList("OVERFLOW", 1);
  if (overflow != nullptr) {
    std::cerr << "FAIL [Test4]: expected nullptr on 513th source\n";
    return false;
  }
  if (mgr.getSourceCount() != ObservationManager<short>::kMaxSources) {
    std::cerr << "FAIL [Test4]: source count corrupted\n";
    return false;
  }
  auto first = mgr.getSourceList("SRC_0", 1);
  if (!first || (first->myName != "SRC_0")) {
    std::cerr << "FAIL [Test4]: SRC_0 was overwritten\n";
    return false;
  }
  return true;
}

// 5. Stage2Storage and WindStage2Storage split RLE runs exceeding short::max (32767).
bool
testRLEShortOverflowSplitReal()
{
  const size_t runLen = 35000;
  const short expectedMax = std::numeric_limits<short>::max(); // 32767
  LLCoverageArea grid;
  grid.parse("", "40 -95 1", "39.99 255 1", "0.01 0.01 1");
  // Set exact dimensions directly for the 35,000-cell horizontal row test.
  grid.set(40.0, -95.0, 39.99, -95.0 + runLen * 0.01, 0.01, 0.01, runLen, 1);

  LargeStage2Storage s2("KTLX", "Ref", "dBZ", LLH(35.0, -97.0, 0.3f), grid, false);
  s2.fillRowMissing(runLen);
  s2.RLE();
  auto ft = s2.table();
  if ((ft->myLMissings.size() != 2) || (ft->myLMissings[0] != expectedMax) ||
    (ft->myLMissings[1] != static_cast<short>(runLen - expectedMax)))
  {
    std::cerr << "FAIL [Test5]: Stage2Storage RLE split mismatch (size=" << ft->myLMissings.size() << ")\n";
    return false;
  }

  LargeWindStage2Storage ws("KTLX", "Wind", "m/s", LLH(35.0, -97.0, 0.3f), grid, false);
  ws.fillRowMissing(runLen);
  ws.RLE();
  auto wt = ws.table();
  if ((wt->myLMissings.size() != 2) || (wt->myLMissings[0] != expectedMax) ||
    (wt->myLMissings[1] != static_cast<short>(runLen - expectedMax)))
  {
    std::cerr << "FAIL [Test5]: WindStage2Storage RLE split mismatch (size=" << wt->myLMissings.size() << ")\n";
    return false;
  }
  return true;
}

// 6. RAPIOFusionTwoAlg multi-instance firstDataSetup() & timePurge(p) consistency.
bool
testFusion2AlgClippedSetupAndPurge()
{
  TestFusion2Alg alg;
  alg.initForTest({
    { "t", "40 -95" },
    { "b", "39 -94" },
    { "s", "0.1 0.1 1" },
    { "partition", "tile:2x2:4" }
  });

  auto tbl = std::make_shared<FusionBinaryTable>();
  tbl->setString("Radarname", "KTLX");
  tbl->setString("Typename", "Reflectivity");
  tbl->setUnits("dBZ");
  alg.callFirstDataSetup(tbl);

  auto db = alg.db();
  if (!db) {
    std::cerr << "FAIL [Test6]: database null after firstDataSetup\n";
    return false;
  }
  const auto& sel = alg.partInfo().getSelectedPartition();
  if ((db->getNumX() != sel.getNumX()) || (db->getNumY() != sel.getNumY()) ||
    (db->getNumZ() != sel.getNumZ()) || (db->getOffsetX() != sel.getStartX()) ||
    (db->getOffsetY() != sel.getStartY()))
  {
    std::cerr << "FAIL [Test6]: database not clipped to partition 4\n";
    return false;
  }

  // Ingest a historical observation anchored at `p = 1000000` (well before wall-clock now).
  const Time pTime(1000000, 0.0);
  tbl->setTime(pTime);
  tbl->setLong("xBase", sel.getStartX());
  tbl->setLong("yBase", sel.getStartY());
  tbl->add(30.0f, 1.0f, 0, 0, 0);
  size_t m = 0, pts = 0, tot = 0;
  db->ingestNewData(tbl, pTime.getSecondsSinceEpoch() - 600, m, pts, tot);

  // Calling mergeAndWriteOutput with pinned time `pTime` must keep the observation alive
  // instead of purging it against wall-clock Time::CurrentTime().
  alg.callMergeAndWrite(pTime, pTime);
  auto src = std::static_pointer_cast<PayloadSourceList<2>>(db->getSourceList("KTLX"));
  if (!src || (src->myObs[0].size() != 1)) {
    std::cerr << "FAIL [Test6]: observation prematurely purged against wrong clock\n";
    return false;
  }
  return true;
}
} // namespace

int
main()
{
  RAPIORuntime::initialize();
  bool ok = true;
  std::cout << "  [1] testPartitionClipAndWeightedAverage" << std::endl;
  ok = testPartitionClipAndWeightedAverage() && ok;
  std::cout << "  [2] testMaximumStrategyZeroWeightAndRounding" << std::endl;
  ok = testMaximumStrategyZeroWeightAndRounding() && ok;
  std::cout << "  [3] testWindSynthesisStrategy" << std::endl;
  ok = testWindSynthesisStrategy() && ok;
  std::cout << "  [4] testObservationManagerSourceCap" << std::endl;
  ok = testObservationManagerSourceCap() && ok;
  std::cout << "  [5] testRLEShortOverflowSplitReal" << std::endl;
  ok = testRLEShortOverflowSplitReal() && ok;
  std::cout << "  [6a] testFusion2AlgClippedSetupAndPurge" << std::endl;
  ok = runInChild(testFusion2AlgClippedSetupAndPurge) && ok;
  std::cout << "  [6b] testFusion2AlgClippedSetupAndPurge" << std::endl;
  // Second child verifies no static-state bleed across instances.
  ok = runInChild(testFusion2AlgClippedSetupAndPurge) && ok;

  if (!ok) {
    std::cerr << "rTestFusion2 FAILED\n";
    return 1;
  }
  std::cout << "rTestFusion2 PASSED\n";
  return 0;
}
