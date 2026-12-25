#include "rFusionRoster.h"
#include "rFusionCache.h"
#include "rRAPIORuntime.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace rapio;
namespace fs = std::filesystem;

namespace {
class TestFusionRosterAlg : public RAPIOFusionRosterAlg {
public:
  TestFusionRosterAlg() = default;

  void
  initForTest(const std::vector<std::pair<std::string, std::string> >& args)
  {
    initializePlugins();
    RAPIOOptions opts("rFusionRoster");
    initializeOptions(opts);
    for (const auto& kv : args) {
      opts.storeParsedArg(kv.first, kv.second, false, true);
    }
    opts.setIsProcessed();
    finalizeOptions(opts);
  }

  size_t
  getNearestCount() const { return myNearestCount; }

  const LLCoverageArea&
  getFullGrid() const { return myFullGrid; }

  bool
  isStatic() const { return myStatic; }
};

bool
runInChild(const std::function<bool()>& fn)
{
  std::cout.flush();
  std::cerr.flush();
  const pid_t pid = fork();
  if (pid < 0) {
    std::cerr << "FAIL: fork() failed." << std::endl;
    return false;
  }
  if (pid == 0) {
    const bool ok = fn();
    std::cout.flush();
    std::cerr.flush();
    _exit(ok ? 0 : 1);
  }
  int status = 0;
  if (waitpid(pid, &status, 0) < 0) {
    return false;
  }
  return WIFEXITED(status) && (WEXITSTATUS(status) == 0);
}

void
writeSyntheticCache(const std::string& path, LLCoverageArea& area, float westRange, float eastRange)
{
  const size_t nx = area.getNumX();
  const size_t ny = area.getNumY();
  const size_t nz = area.getNumZ();

  std::vector<std::shared_ptr<AzRanElevCache> > projCaches;
  for (size_t z = 0; z < nz; ++z) {
    auto c = std::make_shared<AzRanElevCache>(nx, ny);
    c->reset();
    for (size_t y = 0; y < ny; ++y) {
      for (size_t x = 0; x < nx; ++x) {
        const float r = (x < (nx / 2)) ? westRange : eastRange;
        c->setAt(0.0, 0.5, r);
        c->next();
      }
    }
    projCaches.push_back(c);
  }
  FusionCache::writeRangeFile(path, area, projCaches, 460.0);
}
} // namespace

int
main(int /*argc*/, char ** /*argv*/)
{
  RAPIORuntime::initialize();
  std::cout << "--- Starting rFusionRoster (#150) Unit Test ---" << std::endl;

  bool passed = true;

  // Test 1 (#150): 64-bit NFULL and overflow detection.
  {
    size_t nfull = 0;
    size_t total = 0;
    if (!RAPIOFusionRosterAlg::computeNearestArraySizes(14000, 7000, 33, 3, nfull, total) ||
      (nfull != 3234000000ULL) || (total != 9702000000ULL))
    {
      std::cerr << "FAIL (#150): CONUS size calculation failed: nfull=" << nfull
                << " total=" << total << std::endl;
      passed = false;
    }

    if (RAPIOFusionRosterAlg::computeNearestArraySizes(
      (size_t(1) << 24), (size_t(1) << 24), (size_t(1) << 24), 3, nfull, total))
    {
      std::cerr << "FAIL (#150): Expected xyz overflow to return false." << std::endl;
      passed = false;
    }

    const size_t largeNfull = (std::numeric_limits<size_t>::max() / 2) + 1;
    if (RAPIOFusionRosterAlg::computeNearestArraySizes(largeNfull, 1, 1, 3, nfull, total)) {
      std::cerr << "FAIL (#150): Expected nfull*nearestCount overflow to return false." << std::endl;
      passed = false;
    }
  }

  // Test 2: Negative -nearest clamps to 1.
  const std::string tempDir = "/tmp/rapio_test_roster_dir";
  std::error_code ec;
  fs::remove_all(tempDir, ec);
  fs::create_directories(tempDir, ec);

  if (!runInChild([&]() {
    TestFusionRosterAlg alg;
    alg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,2.0,1.0) s(0.5,0.5)" },
      { "roster", tempDir },
      { "nearest", "-5" },
      { "static", "true" }
    });

    if (alg.getNearestCount() != 1) {
      std::cerr << "FAIL: Expected negative -nearest to clamp to 1, got "
                << alg.getNearestCount() << std::endl;
      return false;
    }
    return true;
  }))
  {
    passed = false;
  }

  // Test 3: Full performRoster() + stale mask cleanup + out-of-bounds ingest rejection.
  if (!runInChild([&]() {
    bool ok = true;
    TestFusionRosterAlg alg;
    alg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,2.0,1.0) s(0.5,0.5)" },
      { "roster", tempDir },
      { "nearest", "1" },
      { "static", "true" }
    });

    LLCoverageArea grid = alg.getFullGrid();
    const size_t nx     = grid.getNumX();
    const size_t ny     = grid.getNumY();
    const size_t nz     = grid.getNumZ();

    const std::string rangeDir = FusionCache::getRangeDirectory(grid);
    const std::string maskDir  = FusionCache::getMaskDirectory(grid);
    fs::create_directories(rangeDir, ec);
    fs::create_directories(maskDir, ec);

    std::string dummyDir;
    writeSyntheticCache(rangeDir + FusionCache::getRangeFilename("RAD1", grid, dummyDir), grid, 10.0f, 100.0f);
    writeSyntheticCache(rangeDir + FusionCache::getRangeFilename("RAD2", grid, dummyDir), grid, 100.0f, 10.0f);

    // Write a stale mask that performRoster() should remove.
    Bitset staleMask({ nx, ny, nz }, 1);
    staleMask.clearAllBits();
    const std::string staleMaskPath = maskDir + FusionCache::getMaskFilename("OLD_RAD", grid, dummyDir);
    FusionCache::writeMaskFile("OLD_RAD", staleMaskPath, staleMask);

    alg.performRoster();

    Bitset mask1, mask2;
    const std::string mask1Path = maskDir + FusionCache::getMaskFilename("RAD1", grid, dummyDir);
    const std::string mask2Path = maskDir + FusionCache::getMaskFilename("RAD2", grid, dummyDir);

    if (!FusionCache::readMaskFile(mask1Path, mask1) || !FusionCache::readMaskFile(mask2Path, mask2)) {
      std::cerr << "FAIL: Could not read generated mask files." << std::endl;
      ok = false;
    } else {
      for (size_t z = 0; z < nz; ++z) {
        for (size_t y = 0; y < ny; ++y) {
          for (size_t x = 0; x < nx; ++x) {
            const bool expect1 = (x < (nx / 2));
            const bool got1    = mask1.get1(mask1.getIndex3D(x, y, z)) != 0;
            const bool got2    = mask2.get1(mask2.getIndex3D(x, y, z)) != 0;
            if ((got1 != expect1) || (got2 != !expect1)) {
              std::cerr << "FAIL: Mask mismatch at (" << x << "," << y << "," << z << "): "
                        << "RAD1=" << got1 << " RAD2=" << got2 << std::endl;
              ok = false;
              z = nz;
              y = ny;
              break;
            }
          }
        }
      }
    }

    if (fs::exists(staleMaskPath, ec)) {
      std::cerr << "FAIL: Stale mask OLD_RAD.mask was not deleted." << std::endl;
      ok = false;
    }

    // Out-of-bounds cache file (startX=3, numX=4 on a 4-wide grid) must be rejected cleanly.
    LLCoverageArea oobArea(36.0, -98.0, 34.0, -96.0, 0.5, 0.5, 4, 4);
    std::string tc, bc, sp;
    oobArea.parse("nw(36,-98) se(34,-96) h(1.0,2.0,1.0) s(0.5,0.5)", tc, bc, sp);
    const std::string oobPath = tempDir + "/OOB.cache";
    {
      std::ofstream out(oobPath, std::ios::binary);
      const size_t bx = 4, by = 4, bsx = 3, bsy = 0;
      const size_t bcount = bx * by * nz;
      out.write(reinterpret_cast<const char *>(&bx), sizeof(bx));
      out.write(reinterpret_cast<const char *>(&by), sizeof(by));
      out.write(reinterpret_cast<const char *>(&bsx), sizeof(bsx));
      out.write(reinterpret_cast<const char *>(&bsy), sizeof(bsy));
      out.write(reinterpret_cast<const char *>(&bcount), sizeof(bcount));
      std::vector<FusionRangeCache> vals(bcount, 5.0f);
      out.write(reinterpret_cast<const char *>(vals.data()), bcount * sizeof(FusionRangeCache));
    }
    alg.ingest("OOB_RAD", oobPath);
    return ok;
  }))
  {
    passed = false;
  }

  fs::remove_all(tempDir, ec);

  if (passed) {
    std::cout << "PASS: All rFusionRoster (#150) assertions succeeded." << std::endl;
    return 0;
  }
  return 1;
}
