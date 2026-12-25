#include "rTileJoin.h"
#include "rLatLonGrid.h"
#include "rPartitionInfo.h"
#include "rRAPIORuntime.h"
#include "rConstants.h"
#include "rTime.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace rapio;

namespace {
PartitionInfo
make2x2(LLCoverageArea& fullArea)
{
  fullArea = LLCoverageArea(40.0, -95.0, 39.0, -94.0, 0.1, 0.1, 10, 10);
  PartitionInfo pi;
  pi.setPartitionType("tile");
  pi.set2DDimensions(2, 2);
  pi.partition(fullArea);
  return pi;
}

std::shared_ptr<LatLonGrid>
makeTile(const LLCoverageArea& area, const std::string& typeName, const std::string& subType,
  const Time& t, float val)
{
  auto g = LatLonGrid::Create(typeName, "dBZ", t, area);
  g->setSubType(subType);
  g->getFloat2D()->fill(val);
  return g;
}

class TestTileJoinAlg : public TileJoinAlg {
public:
  void
  initForTest(const std::vector<std::pair<std::string, std::string> >& args)
  {
    initializePlugins();
    RAPIOOptions opts("rTileJoin");
    initializeOptions(opts);
    for (const auto& kv : args) {
      opts.storeParsedArg(kv.first, kv.second, false, true);
    }
    opts.setIsProcessed();
    finalizeOptions(opts);
  }

  std::shared_ptr<TileJoinDatabase> db() const { return myTileJoinDatabase; }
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

// 1. Strict partition validation: reject wrong spacing, dimensions, or shifted NW corner.
bool
testPartitionValidation()
{
  LLCoverageArea full;
  PartitionInfo pi = make2x2(full);
  TileJoinDatabase db(pi);
  const Time t(1700000000, 0.0);

  // All 4 valid tiles must match indices 0..3.
  for (size_t i = 0; i < 4; ++i) {
    auto tile = makeTile(pi.getPartition(i), "Ref", "00.50", t, 10.0f * (i + 1));
    int p = db.getPartitionNumber(tile);
    if (p != static_cast<int>(i)) {
      std::cerr << "FAIL [Test1]: valid tile " << i << " returned partition " << p << "\n";
      return false;
    }
  }

  const auto& p0 = pi.getPartition(0);

  // Wrong dimensions (center still inside p0).
  LLCoverageArea badDims(p0.getNWLat() - 0.1, p0.getNWLon() + 0.1,
    p0.getSELat() + 0.1, p0.getSELon() - 0.1, 0.1, 0.1, 3, 3);
  auto tDims = makeTile(badDims, "Ref", "00.50", t, 1.0f);
  if (db.getPartitionNumber(tDims) != -1) {
    std::cerr << "FAIL [Test1]: wrong-dimension tile was accepted\n";
    return false;
  }

  // Wrong spacing (center still inside p0, same 5x5 dims).
  LLCoverageArea badSpace(p0.getNWLat(), p0.getNWLon(),
    p0.getNWLat() - 0.25, p0.getNWLon() + 0.25, 0.05, 0.05, 5, 5);
  auto tSpace = makeTile(badSpace, "Ref", "00.50", t, 1.0f);
  if (db.getPartitionNumber(tSpace) != -1) {
    std::cerr << "FAIL [Test1]: wrong-spacing tile was accepted\n";
    return false;
  }

  // Shifted NW corner (same 5x5 dims and spacing, shifted by 1 cell).
  LLCoverageArea badOrigin(p0.getNWLat() - 0.1, p0.getNWLon() + 0.1,
    p0.getSELat() - 0.1, p0.getSELon() + 0.1, 0.1, 0.1, 5, 5);
  auto tOrigin = makeTile(badOrigin, "Ref", "00.50", t, 1.0f);
  if (db.getPartitionNumber(tOrigin) != -1) {
    std::cerr << "FAIL [Test1]: shifted-origin tile was accepted\n";
    return false;
  }

  return true;
}

// 2. Delimited getKey() prevents ("AB","C",t) vs ("A","BC",t) collisions.
bool
testKeyDelimiter()
{
  LLCoverageArea full;
  PartitionInfo pi = make2x2(full);
  TileJoinDatabase db(pi);
  const Time t(1700000000, 0.0);

  auto a = makeTile(pi.getPartition(0), "AB", "C", t, 1.0f);
  auto b = makeTile(pi.getPartition(0), "A", "BC", t, 2.0f);
  if (db.getKey(a) == db.getKey(b)) {
    std::cerr << "FAIL [Test2]: key collision '" << db.getKey(a) << "'\n";
    return false;
  }
  return true;
}

// 3. Out-of-order flush ordering and finalizeEntry() output verification.
bool
testOutOfOrderFlush()
{
  LLCoverageArea full;
  PartitionInfo pi = make2x2(full);
  TileJoinDatabase db(pi);

  const Time t1(1700000100, 0.0);
  const Time t2(1700000200, 0.0);
  const Time t3(1700000300, 0.0);
  std::string key;

  // Partial old entries for Ref/00.50 (t2 inserted before t1 to verify sorting).
  db.add(makeTile(pi.getPartition(0), "Ref", "00.50", t2, 20.0f), key);
  db.add(makeTile(pi.getPartition(0), "Ref", "00.50", t1, 10.0f), key);
  // Partial entry for a different product — must NOT be flushed with Ref/00.50.
  db.add(makeTile(pi.getPartition(0), "Vel", "00.50", t1, 99.0f), key);

  // Complete entry at t3.
  bool fullNow = false;
  for (size_t i = 0; i < 4; ++i) {
    fullNow = db.add(makeTile(pi.getPartition(i), "Ref", "00.50", t3, 30.0f + i), key);
  }
  if (!fullNow) {
    std::cerr << "FAIL [Test3]: t3 should be full after 4 tiles\n";
    return false;
  }

  auto older = db.getOlderKeys("Ref", "00.50", t3);
  if (older.size() != 2) {
    std::cerr << "FAIL [Test3]: expected 2 older Ref/00.50 keys, got " << older.size() << "\n";
    return false;
  }
  if ((older[0].find(t1.getString()) == std::string::npos) ||
    (older[1].find(t2.getString()) == std::string::npos))
  {
    std::cerr << "FAIL [Test3]: older keys not sorted ascending: "
              << older[0] << ", " << older[1] << "\n";
    return false;
  }

  auto out = LatLonGrid::Create("Out", "dBZ", Time(), full);
  db.finalizeEntry(older[0], out);
  if (out->getTime() != t1) {
    std::cerr << "FAIL [Test3]: expected finalized time t1\n";
    return false;
  }
  db.finalizeEntry(older[1], out);
  if (out->getTime() != t2) {
    std::cerr << "FAIL [Test3]: expected finalized time t2\n";
    return false;
  }
  db.finalizeEntry(key, out);
  if (out->getTime() != t3) {
    std::cerr << "FAIL [Test3]: expected finalized time t3\n";
    return false;
  }
  auto& d = out->getFloat2DRef();
  if ((std::fabs(d[0][0] - 30.0f) > 1e-4f) || (std::fabs(d[0][5] - 31.0f) > 1e-4f) ||
    (std::fabs(d[5][0] - 32.0f) > 1e-4f) || (std::fabs(d[5][5] - 33.0f) > 1e-4f))
  {
    std::cerr << "FAIL [Test3]: assembled t3 quadrant values incorrect\n";
    return false;
  }

  // Vel/00.50 partial entry must still be present and returned by getExpiredKeys().
  auto expired = db.getExpiredKeys(Time(1700000250, 0.0));
  if ((expired.size() != 1) || (expired[0].find("Vel|00.50|") != 0)) {
    std::cerr << "FAIL [Test3]: expected Vel|00.50 to remain until expiry\n";
    return false;
  }
  return true;
}

// 4. TileJoinDatabaseEntry bounds check + TileJoinAlg multi-instance firstSetup().
bool
testEntryBoundsAndAlgSetup()
{
  TileJoinDatabaseEntry entry(4, Time(1700000000, 0.0), "Ref", "00.50");
  LLCoverageArea full;
  PartitionInfo pi = make2x2(full);
  auto tile = makeTile(pi.getPartition(0), "Ref", "00.50", Time(1700000000, 0.0), 5.0f);
  if (entry.add(tile, 4)) {
    std::cerr << "FAIL [Test4]: OOB add should return false\n";
    return false;
  }

  TileJoinDatabaseEntry emptyEntry(0, Time(1700000000, 0.0));
  if (emptyEntry.full()) {
    std::cerr << "FAIL [Test4]: empty entry must not report full\n";
    return false;
  }

  TestTileJoinAlg alg1;
  alg1.initForTest({
    { "t", "40 -95" },
    { "b", "39 -94" },
    { "s", "0.1 0.1 1" },
    { "partition", "tile:2x2" }
  });
  alg1.firstSetup();
  if (!alg1.db()) {
    std::cerr << "FAIL [Test4]: TileJoinAlg::firstSetup() did not create database\n";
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
  ok = testPartitionValidation() && ok;
  ok = testKeyDelimiter() && ok;
  ok = testOutOfOrderFlush() && ok;
  ok = runInChild(testEntryBoundsAndAlgSetup) && ok;
  ok = runInChild(testEntryBoundsAndAlgSetup) && ok;

  if (!ok) {
    std::cerr << "rTestFusionTileJoin FAILED\n";
    return 1;
  }
  std::cout << "rTestFusionTileJoin PASSED\n";
  return 0;
}
