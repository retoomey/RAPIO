#include "rPolarVIL.h"
#include "rVolume.h"
#include "rRAPIORuntime.h"

#include <iostream>
#include <map>
#include <memory>
#include <string>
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

class NullTiltVolume : public Volume {
public:
  explicit NullTiltVolume(std::vector<std::shared_ptr<DataType> > tilts)
    : Volume("NullTiltTest")
  {
    myItems = std::move(tilts);
  }

  std::string
  getHelpString(std::string_view /*fkey*/) override { return "test"; }

  std::shared_ptr<Volume>
  create(std::string_view /*historyKey*/, std::string_view /*params*/) override
  {
    return nullptr;
  }

  void
  addDataType(std::shared_ptr<DataType> /*dt*/) override { }

  void
  getTempPointerVector(VolumePointerCache& /*c*/) override { }
};

class TestPolarVIL : public PolarVIL {
public:
  TestPolarVIL() = default;

  void
  initForTest(const std::vector<std::pair<std::string, std::string> >& args)
  {
    initializePlugins();
    RAPIOOptions opts("rPolarVIL");
    initializeOptions(opts);
    for (const auto& kv : args) {
      opts.storeParsedArg(kv.first, kv.second, false, true);
    }
    opts.setIsProcessed();
    finalizeOptions(opts);
  }

  void
  setElevationVolume(std::shared_ptr<Volume> vol) { myElevationVolume = std::move(vol); }

  void
  clearOutputs()
  {
    myPolarOutputs.clear();
    myGridOutputs.clear();
  }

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
    std::string_view          /*key*/,
    std::shared_ptr<DataType> outputData) override
  {
    if (auto rs = std::dynamic_pointer_cast<RadialSet>(outputData)) {
      myPolarOutputs.push_back(rs);
    } else if (auto grid = std::dynamic_pointer_cast<LatLonGrid>(outputData)) {
      myGridOutputs.push_back(grid);
    }
  }

  const std::vector<std::shared_ptr<RadialSet> >&
  getPolarOutputs() const { return myPolarOutputs; }

  const std::vector<std::shared_ptr<LatLonGrid> >&
  getGridOutputs() const { return myGridOutputs; }

private:
  std::vector<std::shared_ptr<RadialSet> > myPolarOutputs;
  std::vector<std::shared_ptr<LatLonGrid> > myGridOutputs;
};

std::shared_ptr<RadialSet>
makeReflectivityTilt(float elevDegs, const Time& t, float valDbz)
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
  rs->setRadarName("KTLX");

  auto& az   = rs->getFloat1DRef(RadialSet::Azimuth);
  auto& bw   = rs->getFloat1DRef(RadialSet::BeamWidth);
  auto& data = rs->getFloat2DRef();

  for (size_t r = 0; r < numRadials; ++r) {
    az[r] = static_cast<float>(r * 10);
    bw[r] = 10.0f;
    for (size_t g = 0; g < numGates; ++g) {
      data[r][g] = valDbz;
    }
  }
  return rs;
}
} // namespace

int
main(int /*argc*/, char ** /*argv*/)
{
  RAPIORuntime::initialize();
  std::cout << "--- Starting rPolarVIL Null-Deref (#029) Unit Test ---" << std::endl;

  const Time t1(2026, 5, 1, 12, 0, 0, 0.0);
  const Time t2(2026, 5, 1, 12, 2, 0, 0.0);
  bool passed = true;

  // Test 1: Heartbeat and processVolume before any RadialSet arrives (myElevationVolume == nullptr).
  {
    TestPolarVIL alg;
    alg.processHeartbeat(t1, t1);
    alg.processVolume(t1, 0.0f, "AzRan");
    if (!alg.getPolarOutputs().empty() || !alg.getGridOutputs().empty()) {
      std::cerr << "FAIL: Uninitialized PolarVIL should emit zero products." << std::endl;
      passed = false;
    }
  }

  // Test 2: Volume containing only nullptr tilt entries (and empty volume).
  {
    TestPolarVIL alg;
    alg.setElevationVolume(std::make_shared<NullTiltVolume>(
      std::vector<std::shared_ptr<DataType> >{ nullptr, nullptr }));
    alg.processHeartbeat(t1, t1);
    alg.processVolume(t1, 0.0f, "AzRan");
    if (!alg.getPolarOutputs().empty() || !alg.getGridOutputs().empty()) {
      std::cerr << "FAIL: Null-tilt volume should emit zero products." << std::endl;
      passed = false;
    }

    alg.setElevationVolume(std::make_shared<NullTiltVolume>(
      std::vector<std::shared_ptr<DataType> >{ }));
    alg.processHeartbeat(t1, t1);
    if (!alg.getPolarOutputs().empty()) {
      std::cerr << "FAIL: Empty volume should emit zero products." << std::endl;
      passed = false;
    }
  }

  // Test 3: Normal heartbeat after two valid Reflectivity tilts produces polar + LatLon VIL stamped at t2.
  {
    TestPolarVIL alg;
    alg.initForTest({
      { "terrain", "" },
      { "volume", "simple" },
      { "p", "false" }
    });

    TestRAPIOData tilt1(makeReflectivityTilt(0.5f, t1, 45.0f));
    TestRAPIOData tilt2(makeReflectivityTilt(2.4f, t2, 45.0f));
    alg.processNewData(tilt1);
    alg.processNewData(tilt2);

    alg.processHeartbeat(t2, t1);

    if (alg.getPolarOutputs().size() != 1) {
      std::cerr << "FAIL: Expected 1 polar VIL output, got " << alg.getPolarOutputs().size() << std::endl;
      passed = false;
    } else {
      const auto& vil = alg.getPolarOutputs()[0];
      if (vil->getTime() != t2) {
        std::cerr << "FAIL: Polar VIL timestamp should match newest tilt time." << std::endl;
        passed = false;
      }
      const float sampleVil = vil->getFloat2DRef()[0][20];
      if (!(sampleVil > 0.0f)) {
        std::cerr << "FAIL: Expected positive polar VIL at [0][20], got " << sampleVil << std::endl;
        passed = false;
      }
    }

    if (alg.getGridOutputs().size() != 1) {
      std::cerr << "FAIL: Expected 1 LatLon VIL output, got " << alg.getGridOutputs().size() << std::endl;
      passed = false;
    }
  }

  if (passed) {
    std::cout << "PASS: All rPolarVIL (#029) assertions succeeded." << std::endl;
    return 0;
  }
  return 1;
}
