#include "rFusion1.h"
#include "rFusionCache.h"
#include "rRobertLinear1Resolver.h"
#include "rPluginVolumeValueResolver.h"
#include "rLatLonGrid.h"
#include "rProject.h"
#include "rRadialSet.h"
#include "rRAPIORuntime.h"
#include "rConstants.h"
#include "rTime.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace rapio;

namespace {
class TestRAPIOData : public RAPIOData {
public:
  explicit TestRAPIOData(std::shared_ptr<DataType> data)
    : RAPIOData(Record())
  {
    dt = std::move(data);
  }
};

class TestFusion1Alg : public RAPIOFusionOneAlg {
public:
  TestFusion1Alg() = default;

  void
  initForTest(const std::vector<std::pair<std::string, std::string> >& args)
  {
    initializePlugins();
    RAPIOOptions opts("rFusion1");
    initializeOptions(opts);
    for (const auto& kv : args) {
      opts.storeParsedArg(kv.first, kv.second, false, true);
    }
    opts.setIsProcessed();
    finalizeOptions(opts);
    if (auto vp = getPlugin<PluginVolumeValueResolver>("resolver")) {
      vp->execute(this);
    }
  }

  void
  setEveryTilt(bool value) { myEveryTilt = value; }

  void
  setDirty(size_t value) { myDirty = value; }

  size_t
  getDirty() const { return myDirty; }

  bool
  hasVolume() const { return myElevationVolume != nullptr; }

  size_t
  getOutputCount() const { return myOutputs.size(); }

  const std::vector<std::pair<std::string, std::shared_ptr<DataType> > >&
  getOutputs() const { return myOutputs; }

  void
  setTestMask(const Bitset& mask)
  {
    myMask     = mask;
    myHaveMask = true;
  }

  const LLCoverageArea&
  getRadarGrid() const { return myRadarGrid; }

  void
  writeOutputProduct(
    std::string_view                    key,
    std::shared_ptr<DataType>           outputData,
    std::map<std::string, std::string>& /*outputParams*/) override
  {
    writeOutputProduct(key, outputData);
  }

  void
  writeOutputProduct(
    std::string_view          key,
    std::shared_ptr<DataType> outputData,
    IOConfig                  & /*outputParams*/) override
  {
    writeOutputProduct(key, outputData);
  }

  void
  writeOutputProduct(
    std::string_view          key,
    std::shared_ptr<DataType> outputData) override
  {
    myOutputs.push_back({ std::string(key), outputData });
  }

private:
  std::vector<std::pair<std::string, std::shared_ptr<DataType> > > myOutputs;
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

std::shared_ptr<RadialSet>
makeSyntheticRadialSet(const Time& t, bool withRadarName, float elevDegs = 0.5f, float fillVal = 40.0f)
{
  const size_t numRadials = 36;
  const size_t numGates   = 40;
  auto rs = RadialSet::Create(
    "Reflectivity", "dBZ",
    LLH(35.333f, -97.278f, 0.37f),
    t,
    elevDegs,
    2125.0f,
    1000.0f,
    numRadials,
    numGates);

  if (withRadarName) {
    rs->setRadarName("KTLX");
  }

  auto& az   = rs->getFloat1DRef(RadialSet::Azimuth);
  auto& bw   = rs->getFloat1DRef(RadialSet::BeamWidth);
  auto& data = rs->getFloat2DRef();

  for (size_t r = 0; r < numRadials; ++r) {
    az[r] = static_cast<float>(r * 10);
    bw[r] = 10.0f;
    for (size_t g = 0; g < numGates; ++g) {
      data[r][g] = fillVal;
    }
  }
  return rs;
}
} // namespace

int
main(int /*argc*/, char ** /*argv*/)
{
  RAPIORuntime::initialize();
  std::cout << "--- Starting rFusion1 Null-Deref (#028) Unit Test ---" << std::endl;

  const Time t1(2026, 5, 1, 12, 0, 0, 0.0);
  const Time t2(2026, 5, 1, 12, 1, 0, 0.0);
  bool passed = true;

  auto nonRadial = LatLonGrid::Create(
    "DummyGrid", "dBZ", LLH(36.0f, -98.0f, 0.0f), t1, 0.5f, 0.5f, 4, 4);

  // Test 1: Uninitialized algorithm with -everytilt must not crash on non-RadialSet,
  // missing radarName-value, or direct processVolume()/processHeartbeat() calls.
  {
    TestFusion1Alg alg;
    alg.setEveryTilt(true);

    TestRAPIOData nonRadialData(nonRadial);
    alg.processNewData(nonRadialData);
    if (alg.getDirty() != 0) {
      std::cerr << "FAIL: non-RadialSet incremented myDirty." << std::endl;
      passed = false;
    }

    TestRAPIOData noNameData(makeSyntheticRadialSet(t1, false));
    alg.processNewData(noNameData);
    if ((alg.getDirty() != 0) || alg.hasVolume()) {
      std::cerr << "FAIL: RadialSet without radarName-value should be ignored." << std::endl;
      passed = false;
    }

    // Force dirty > 0 before initialization; defensive guard in processVolume() must return cleanly.
    alg.setDirty(1);
    alg.processVolume(t1);
    alg.processHeartbeat(t1, t1);
    if (alg.getOutputCount() != 0) {
      std::cerr << "FAIL: Uninitialized processVolume() should emit zero products." << std::endl;
      passed = false;
    }
  }

  // Test 2: Full initialized -everytilt flow: non-RadialSet, missing radarName-value, then valid tilt.
  if (!runInChild([&]() {
    bool ok = true;
    TestFusion1Alg alg;
    alg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,1.0,1.0) s(0.5,0.5)" },
      { "everytilt", "true" },
      { "O", "2D" },
      { "terrain", "" },
      { "volume", "simple" },
      { "resolver", "lak" },
      { "throttle", "1" }
    });

    TestRAPIOData nonRadialData(nonRadial);
    alg.processNewData(nonRadialData);
    if ((alg.getDirty() != 0) || (alg.getOutputCount() != 0)) {
      std::cerr << "FAIL: Initialized -everytilt should ignore non-RadialSet." << std::endl;
      ok = false;
    }

    TestRAPIOData noNameData(makeSyntheticRadialSet(t1, false));
    alg.processNewData(noNameData);
    if ((alg.getDirty() != 0) || alg.hasVolume() || (alg.getOutputCount() != 0)) {
      std::cerr << "FAIL: Initialized -everytilt should ignore RadialSet missing radarName-value." << std::endl;
      ok = false;
    }

    TestRAPIOData validData(makeSyntheticRadialSet(t2, true));
    alg.processNewData(validData);
    if (!alg.hasVolume() || (alg.getOutputCount() == 0)) {
      std::cerr << "FAIL: Valid RadialSet under -everytilt should initialize and emit output." << std::endl;
      ok = false;
    }
    return ok;
  }))
  {
    passed = false;
  }

  // Test 3 (#189): -throttle > 1 must emit every Nth layer, and masked CAPPI cells
  // must receive Constants::DataUnavailable (not hardcoded 50 dBZ).
  if (!runInChild([&]() {
    bool ok = true;
    TestFusion1Alg alg;
    alg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,1.0,1.0) s(0.5,0.5)" },
      { "everytilt", "true" },
      { "O", "2D" },
      { "terrain", "" },
      { "volume", "simple" },
      { "resolver", "lak" },
      { "throttle", "2" }
    });

    const size_t expectedCounts[4] = { 0, 1, 1, 2 };
    for (int i = 0; i < 4; ++i) {
      const Time ti(2026, 5, 1, 12, 2 + i, 0, 0.0);
      TestRAPIOData d(makeSyntheticRadialSet(ti, true, 0.5f + (0.1f * i), 40.0f));
      alg.processNewData(d);
      if (alg.getOutputCount() != expectedCounts[i]) {
        std::cerr << "FAIL (#189): After tilt " << (i + 1) << " with throttle=2, expected "
                  << expectedCounts[i] << " outputs, got " << alg.getOutputCount() << std::endl;
        ok = false;
      }
    }
    return ok;
  }))
  {
    passed = false;
  }

  if (!runInChild([&]() {
    bool ok = true;
    TestFusion1Alg maskedAlg;
    maskedAlg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,1.0,1.0) s(0.5,0.5)" },
      { "everytilt", "true" },
      { "O", "2D" },
      { "terrain", "" },
      { "volume", "simple" },
      { "resolver", "lak" },
      { "throttle", "1" }
    });

    TestRAPIOData warmup(makeSyntheticRadialSet(Time(2026, 5, 1, 12, 10, 0, 0.0), true, 0.5f, 35.0f));
    maskedAlg.processNewData(warmup);

    const auto& rg    = maskedAlg.getRadarGrid();
    const size_t numX = rg.getNumX();
    const size_t numY = rg.getNumY();
    const size_t numZ = rg.getNumZ();
    Bitset mask({ numX, numY, numZ }, 1);
    mask.clearAllBits();
    for (size_t z = 0; z < numZ; ++z) {
      for (size_t y = 0; y < numY; ++y) {
        for (size_t x = 0; x < numX; ++x) {
          if ((x % 2) == 1) {
            mask.set1(mask.getIndex3D(x, y, z));
          }
        }
      }
    }
    maskedAlg.setTestMask(mask);

    TestRAPIOData maskedTilt(makeSyntheticRadialSet(Time(2026, 5, 1, 12, 11, 0, 0.0), true, 0.6f, 35.0f));
    maskedAlg.processNewData(maskedTilt);

    if (maskedAlg.getOutputCount() < 2) {
      std::cerr << "FAIL (#189): Expected at least 2 outputs for masked CAPPI test." << std::endl;
      ok = false;
    } else {
      auto outGrid = std::dynamic_pointer_cast<LatLonGrid>(maskedAlg.getOutputs().back().second);
      if (!outGrid) {
        std::cerr << "FAIL (#189): Masked CAPPI output is not a LatLonGrid." << std::endl;
        ok = false;
      } else {
        auto& arr = outGrid->getFloat2DRef();
        for (size_t y = 0; y < numY; ++y) {
          for (size_t x = 0; x < numX; x += 2) {
            if (arr[y][x] != static_cast<float>(Constants::DataUnavailable)) {
              std::cerr << "FAIL (#189): Masked cell (" << y << "," << x << ") expected DataUnavailable ("
                        << Constants::DataUnavailable << "), got " << arr[y][x] << std::endl;
              ok = false;
              y = numY;
              break;
            }
          }
        }
      }
    }
    return ok;
  }))
  {
    passed = false;
  }

  // Test 4 (#190): RobertLinear1Resolver linear interpolation & missing-layer guards.
  {
    const Time t(2026, 5, 1, 12, 20, 0, 0.0);
    auto lowerRS = makeSyntheticRadialSet(t, true, 0.5f, 20.0f);
    auto upperRS = makeSyntheticRadialSet(t, true, 2.5f, 60.0f);
    auto lowerPC = lowerRS->getDataTypePointerCache();
    auto upperPC = upperRS->getDataTypePointerCache();

    const double stLat = 35.333;
    const double stLon = -97.278;
    const double stHt  = 0.37;
    const double qLat  = 35.603; // ~30 km due north
    const double qLon  = -97.278;

    double sinGcd = 0.0;
    double cosGcd = 0.0;
    Project::stationLatLonToTarget(qLat, qLon, stLat, stLon, sinGcd, cosGcd);

    LengthKMs hLow = 0.0, rLow = 0.0, hHigh = 0.0, rHigh = 0.0;
    Project::Cached_BeamPath_LLHtoAttenuationRange(
      stHt, sinGcd, cosGcd, lowerRS->getElevationTan(), lowerRS->getElevationCos(), hLow, rLow);
    Project::Cached_BeamPath_LLHtoAttenuationRange(
      stHt, sinGcd, cosGcd, upperRS->getElevationTan(), upperRS->getElevationCos(), hHigh, rHigh);

    AngleDegs vElev = 0.0, vAz = 0.0;
    LengthKMs vRange = 0.0;
    Project::Cached_BeamPath_LLHtoAzRangeElev(
      qLat, qLon, 0.5 * (hLow + hHigh), stLat, stLon, stHt, sinGcd, cosGcd, vElev, vAz, vRange);

    RobertLinear1Resolver resolver;
    VolumeValueWeightAverage vv;
    LLH radarLoc(stLat, stLon, stHt);
    vv.setRadarLocation(radarLoc);
    vv.setAtLocationLatLonDegs(qLat, qLon);
    vv.sinGcdIR        = sinGcd;
    vv.cosGcdIR        = cosGcd;
    vv.virtualAzDegs   = vAz;
    vv.virtualRangeKMs = vRange;
    vv.virtualElevDegs = vElev;
    vv.setPC(VolumeValue::Layer::Lower, lowerPC.get());
    vv.setPC(VolumeValue::Layer::Upper, upperPC.get());

    const auto checkInterp = [&](double htKm, double expected, const char * label) {
        vv.setAtLocationHeightKMs(static_cast<float>(htKm));
        resolver.calc(&vv);
        if (std::fabs(vv.dataValue - expected) > 1e-2) {
          std::cerr << "FAIL (#190): " << label << " expected " << expected
                    << ", got " << vv.dataValue << std::endl;
          passed = false;
        }
      };

    checkInterp(0.5 * (hLow + hHigh), 40.0, "midpoint");
    checkInterp(hLow, 20.0, "lower tilt");
    checkInterp(hHigh, 60.0, "upper tilt");

    // Reusing the same vv with a missing Lower/Upper layer must not crash or bleed stale values.
    vv.setPC(VolumeValue::Layer::Lower, nullptr);
    vv.setPC(VolumeValue::Layer::Upper, upperPC.get());
    vv.setAtLocationHeightKMs(static_cast<float>(hHigh));
    resolver.calc(&vv);
    if (std::fabs(vv.dataValue - 60.0) > 1e-2) {
      std::cerr << "FAIL (#190): missing lower tilt expected 60.0, got " << vv.dataValue << std::endl;
      passed = false;
    }

    vv.setPC(VolumeValue::Layer::Lower, lowerPC.get());
    vv.setPC(VolumeValue::Layer::Upper, nullptr);
    vv.setAtLocationHeightKMs(static_cast<float>(hLow));
    resolver.calc(&vv);
    if (std::fabs(vv.dataValue - 20.0) > 1e-2) {
      std::cerr << "FAIL (#190): missing upper tilt expected 20.0, got " << vv.dataValue << std::endl;
      passed = false;
    }
  }

  // Test 5 (#191): FusionCache::readRangeFile validation on valid, overflow, huge, and truncated files.
  {
    const std::string cachePath = "/tmp/rapio_test_fusion_cache.cache";
    LLCoverageArea area;
    std::string tc, bc, sp;
    area.parse("nw(36,-98) se(35,-97) h(1.0,2.0,1.0) s(0.5,0.5)", tc, bc, sp);
    const size_t nx = area.getNumX();
    const size_t ny = area.getNumY();
    const size_t nz = area.getNumZ();

    std::vector<std::shared_ptr<AzRanElevCache> > projCaches;
    for (size_t z = 0; z < nz; ++z) {
      auto c = std::make_shared<AzRanElevCache>(nx, ny);
      c->reset();
      for (size_t y = 0; y < ny; ++y) {
        for (size_t x = 0; x < nx; ++x) {
          c->setAt(0.0, 0.5, static_cast<LengthKMs>(10.0 * z + y + x));
          c->next();
        }
      }
      projCaches.push_back(c);
    }

    if (!FusionCache::writeRangeFile(cachePath, area, projCaches, 460.0)) {
      std::cerr << "FAIL (#191): writeRangeFile failed." << std::endl;
      passed = false;
    } else {
      size_t sx = 0, sy = 0, x = 0, y = 0;
      std::vector<FusionRangeCache> data;
      if (!FusionCache::readRangeFile(cachePath, sx, sy, x, y, data) ||
        (x != nx) || (y != ny) || (data.size() != nx * ny * nz) ||
        (std::fabs(data[1] - 1.0f) > 1e-4f))
      {
        std::cerr << "FAIL (#191): Valid cache file round-trip failed." << std::endl;
        passed = false;
      }
    }

    auto writeCorrupt = [&](size_t countVal, size_t payloadFloats) {
        std::ofstream out(cachePath, std::ios::binary);
        const size_t hdrX = 2, hdrY = 2, hdrSX = 0, hdrSY = 0;
        out.write(reinterpret_cast<const char *>(&hdrX), sizeof(hdrX));
        out.write(reinterpret_cast<const char *>(&hdrY), sizeof(hdrY));
        out.write(reinterpret_cast<const char *>(&hdrSX), sizeof(hdrSX));
        out.write(reinterpret_cast<const char *>(&hdrSY), sizeof(hdrSY));
        out.write(reinterpret_cast<const char *>(&countVal), sizeof(countVal));
        for (size_t i = 0; i < payloadFloats; ++i) {
          const float v = static_cast<float>(i);
          out.write(reinterpret_cast<const char *>(&v), sizeof(v));
        }
      };

    auto expectReject = [&](const char * label, size_t countVal, size_t payloadFloats) {
        writeCorrupt(countVal, payloadFloats);
        size_t sx = 0, sy = 0, x = 0, y = 0;
        std::vector<FusionRangeCache> data = { 1.0f, 2.0f };
        if (FusionCache::readRangeFile(cachePath, sx, sy, x, y, data) || !data.empty()) {
          std::cerr << "FAIL (#191): Expected readRangeFile to reject " << label << std::endl;
          passed = false;
        }
      };

    expectReject("SIZE_MAX count", std::numeric_limits<size_t>::max(), 0);
    expectReject("huge count", 100000000000ULL, 0);
    expectReject("truncated payload", 100, 4);

    std::remove(cachePath.c_str());
  }

  if (passed) {
    std::cout << "PASS: All rFusion1 (#028, #189, #190, #191) assertions succeeded." << std::endl;
    return 0;
  }
  return 1;
}
