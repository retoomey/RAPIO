#include "rPointCloud.h"
#include "rDataGrid.h"
#include "rProject.h"
#include "rRadialSet.h"
#include "rRAPIORuntime.h"
#include "rConstants.h"
#include "rTime.h"

#include <cmath>
#include <functional>
#include <iostream>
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

class TestPointCloudAlg : public RAPIOPointCloudAlg {
public:
  TestPointCloudAlg() = default;

  void
  initForTest(const std::vector<std::pair<std::string, std::string> >& args)
  {
    initializePlugins();
    RAPIOOptions opts("rPointCloud1");
    initializeOptions(opts);
    for (const auto& kv : args) {
      opts.storeParsedArg(kv.first, kv.second, false, true);
    }
    opts.setIsProcessed();
    finalizeOptions(opts);
  }

  LengthKMs
  getRangeKMs() const { return myRangeKMs; }

  size_t
  getDirty() const { return myDirty; }

  const std::vector<std::shared_ptr<DataGrid> >&
  getOutputs() const { return myOutputs; }

  void
  writeOutputProduct(
    std::string_view                    /*key*/,
    std::shared_ptr<DataType>           outputData,
    std::map<std::string, std::string>& /*outputParams*/) override
  {
    if (auto g = std::dynamic_pointer_cast<DataGrid>(outputData)) {
      myOutputs.push_back(g);
    }
  }

  void
  writeOutputProduct(
    std::string_view          /*key*/,
    std::shared_ptr<DataType> outputData,
    IOConfig                  & /*outputParams*/) override
  {
    if (auto g = std::dynamic_pointer_cast<DataGrid>(outputData)) {
      myOutputs.push_back(g);
    }
  }

  void
  writeOutputProduct(
    std::string_view          /*key*/,
    std::shared_ptr<DataType> outputData) override
  {
    if (auto g = std::dynamic_pointer_cast<DataGrid>(outputData)) {
      myOutputs.push_back(g);
    }
  }

private:
  std::vector<std::shared_ptr<DataGrid> > myOutputs;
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
makePointCloudRadialSet(const Time& t, bool withRadarName, bool allMissing)
{
  const float azAngles[5] = { 0.0f, 45.0f, 90.0f, 180.0f, 270.0f };
  const size_t numRadials = 5;
  const size_t numGates   = 10;

  auto rs = RadialSet::Create(
    "Reflectivity", "dBZ",
    LLH(45.0f, -97.0f, 0.37f),
    t,
    1.0f,
    1000.0f, // firstGate = 1.0 km
    1000.0f, // gateWidth = 1.0 km
    numRadials,
    numGates);

  if (withRadarName) {
    rs->setRadarName("KTLX");
  }

  auto& az   = rs->getFloat1DRef(RadialSet::Azimuth);
  auto& bw   = rs->getFloat1DRef(RadialSet::BeamWidth);
  auto& data = rs->getFloat2DRef();

  for (size_t r = 0; r < numRadials; ++r) {
    az[r] = azAngles[r];
    bw[r] = 1.0f;
    for (size_t g = 0; g < numGates; ++g) {
      data[r][g] = Constants::MissingData;
    }
    if (!allMissing) {
      data[r][5] = 35.0f;
      data[r][6] = Constants::DataUnavailable;
      data[r][7] = Constants::DataUnavailable;
      data[r][8] = Constants::DataUnavailable;
      data[r][9] = 45.0f;
    }
  }
  return rs;
}
} // namespace

int
main(int /*argc*/, char ** /*argv*/)
{
  RAPIORuntime::initialize();
  std::cout << "--- Starting rPointCloud (#114) Unit Test ---" << std::endl;

  const Time t1(2026, 5, 1, 12, 0, 0, 0.0);
  const Time t2(2026, 5, 1, 12, 1, 0, 0.0);
  bool passed = true;

  // Test 1: Default myRangeKMs is initialized.
  {
    TestPointCloudAlg alg;
    if (std::fabs(alg.getRangeKMs() - 460.0) > 1e-6) {
      std::cerr << "FAIL (#114): Expected default myRangeKMs == 460.0, got "
                << alg.getRangeKMs() << std::endl;
      passed = false;
    }
  }

  // Test 2: Skipped-gate range progression, MSL heights, signed ENU unit vectors, and cos(lat).
  if (!runInChild([&]() {
    bool ok = true;
    TestPointCloudAlg alg;
    alg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,1.0,1.0) s(1.0,1.0)" },
      { "everytilt", "true" },
      { "volume", "simple" },
      { "terrain", "" }
    });

    TestRAPIOData d(makePointCloudRadialSet(t1, true, false));
    alg.processNewData(d);

    if (alg.getOutputs().size() != 1) {
      std::cerr << "FAIL (#114): Expected 1 output DataGrid, got " << alg.getOutputs().size() << std::endl;
      return false;
    }

    auto grid  = alg.getOutputs()[0];
    auto& vals = grid->getFloat1DRef(Constants::PrimaryDataName);
    auto& lats = grid->getFloat1DRef("Latitude");
    auto& lons = grid->getFloat1DRef("Longitude");
    auto& hts  = grid->getFloat1DRef("Heights");
    auto& uxs  = grid->getFloat1DRef("UX");
    auto& uys  = grid->getFloat1DRef("UY");
    auto& uzs  = grid->getFloat1DRef("UZ");

    if (vals.size() != 10) {
      std::cerr << "FAIL (#114): Expected 10 rows (5 radials x 2 valid gates), got " << vals.size() << std::endl;
      return false;
    }

    const float azAngles[5] = { 0.0f, 45.0f, 90.0f, 180.0f, 270.0f };
    const double stLat = 45.0, stLon = -97.0, stHt = 0.37;

    for (size_t r = 0; r < 5; ++r) {
      for (size_t k = 0; k < 2; ++k) {
        const size_t idx   = (r * 2) + k;
        const double rngKm = (k == 0) ? 6.0 : 10.0;

        LengthKMs expRelHt = 0.0;
        AngleDegs expLat = 0.0, expLon = 0.0;
        Project::BeamPath_AzRangeToLatLon(stLat, stLon, azAngles[r], rngKm, 1.0, expRelHt, expLat, expLon);
        const double expMslHt = stHt + expRelHt;

        if ((std::fabs(lats[idx] - expLat) > 1e-4) ||
          (std::fabs(lons[idx] - expLon) > 1e-4) ||
          (std::fabs(hts[idx] - expMslHt) > 1e-4))
        {
          std::cerr << "FAIL (#114): Projection mismatch at row " << idx
                    << " (az=" << azAngles[r] << ", rng=" << rngKm << ")" << std::endl;
          ok = false;
        }

        const double normSq = (uxs[idx] * uxs[idx]) + (uys[idx] * uys[idx]) + (uzs[idx] * uzs[idx]);
        if ((std::fabs(normSq - 1.0) > 1e-4) || !(uzs[idx] > 0.0f)) {
          std::cerr << "FAIL (#114): Invalid unit vector at row " << idx
                    << ": (" << uxs[idx] << "," << uys[idx] << "," << uzs[idx] << ")" << std::endl;
          ok = false;
        }

        if (r == 0) { // North (0 deg)
          if (!(uys[idx] > 0.99f) || (std::fabs(uxs[idx]) > 0.01f)) {
            std::cerr << "FAIL (#114): 0 deg sign mismatch." << std::endl;
            ok = false;
          }
        } else if (r == 1) { // NE (45 deg at 45N checks cos(lat))
          if (!(uxs[idx] > 0.0f) || !(uys[idx] > 0.0f) || (std::fabs(uxs[idx] - uys[idx]) > 0.02f)) {
            std::cerr << "FAIL (#114): 45 deg cos(lat) check failed: ux="
                      << uxs[idx] << " uy=" << uys[idx] << std::endl;
            ok = false;
          }
        } else if (r == 2) { // East (90 deg)
          if (!(uxs[idx] > 0.99f) || (std::fabs(uys[idx]) > 0.01f)) {
            std::cerr << "FAIL (#114): 90 deg sign mismatch." << std::endl;
            ok = false;
          }
        } else if (r == 3) { // South (180 deg)
          if (!(uys[idx] < -0.99f) || (std::fabs(uxs[idx]) > 0.01f)) {
            std::cerr << "FAIL (#114): 180 deg sign mismatch." << std::endl;
            ok = false;
          }
        } else if (r == 4) { // West (270 deg)
          if (!(uxs[idx] < -0.99f) || (std::fabs(uys[idx]) > 0.01f)) {
            std::cerr << "FAIL (#114): 270 deg sign mismatch." << std::endl;
            ok = false;
          }
        }
      }
    }
    return ok;
  }))
  {
    passed = false;
  }

  // Test 3: Early failure on missing radar name and 0-row return on all-missing sweep.
  if (!runInChild([&]() {
    bool ok = true;
    TestPointCloudAlg alg;
    alg.initForTest({
      { "grid", "nw(36,-98) se(34,-96) h(1.0,1.0,1.0) s(1.0,1.0)" },
      { "everytilt", "true" },
      { "volume", "simple" },
      { "terrain", "" }
    });

    TestRAPIOData noName(makePointCloudRadialSet(t1, false, false));
    alg.processNewData(noName);
    if ((alg.getDirty() != 0) || !alg.getOutputs().empty()) {
      std::cerr << "FAIL (#114): Missing radarName should not increment myDirty or emit output." << std::endl;
      ok = false;
    }

    TestRAPIOData allMissing(makePointCloudRadialSet(t2, true, true));
    alg.processNewData(allMissing);
    if (!alg.getOutputs().empty()) {
      std::cerr << "FAIL (#114): All-missing sweep should emit zero outputs." << std::endl;
      ok = false;
    }
    return ok;
  }))
  {
    passed = false;
  }

  if (passed) {
    std::cout << "PASS: All rPointCloud (#114) assertions succeeded." << std::endl;
    return 0;
  }
  return 1;
}
