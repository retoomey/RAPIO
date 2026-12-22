#include "rBOOSTTest.h"

#include "rConfigParamGroup.h"
#include "rEventLoop.h"
#include "rFakeIndex.h"
#include "rGridGenerator.h"
#include "rIODataType.h"
#include "rIOFakeDataGenerator.h"
#include "rIOFakeDataType.h"
#include "rIOIndex.h"
#include "rLatLonGrid.h"
#include "rRadialSet.h"
#include "rRadarGenerator.h"
#include "rRAPIORuntime.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <vector>

using namespace rapio;

namespace {

struct RuntimeFixture {
  RuntimeFixture()
  {
    RAPIORuntime::initialize();
    IOFakeDataType::ensureInitialized();
  }
};

struct TempFileGuard {
  std::string path;
  ~TempFileGuard()
  {
    if (!path.empty()) {
      std::error_code ec;
      std::filesystem::remove(path, ec);
      std::filesystem::remove(path + ".gz", ec);
    }
  }
};

std::string
makeSyntheticDemFile(double centerLat, double centerLon)
{
  const std::string outPath = "/tmp/rapio_fake_gen_test_dem.nc";
  const double halfDeg = 1.5;
  const double resDeg  = 0.02;
  const size_t nLat    = static_cast<size_t>(std::lround((2.0 * halfDeg) / resDeg));
  const size_t nLon    = static_cast<size_t>(std::lround((2.0 * halfDeg) / resDeg));

  const LLH nw(centerLat + halfDeg, centerLon - halfDeg, 0.0);
  auto dem = LatLonGrid::Create(
    "Terrain",
    "Meters",
    nw,
    Time(2026, 2, 24, 0, 0, 0, 0.0),
    static_cast<float>(resDeg),
    static_cast<float>(resDeg),
    nLat,
    nLon);

  auto& data = dem->getFloat2DRef();
  for (size_t i = 0; i < nLat; ++i) {
    const double lat = nw.getLatitudeDeg() - (static_cast<double>(i) + 0.5) * resDeg;
    for (size_t j = 0; j < nLon; ++j) {
      const double lon = nw.getLongitudeDeg() + (static_cast<double>(j) + 0.5) * resDeg;
      // Place a tall ridge due north (az ~ 0 deg) around ~25-40 km from radar, flat elsewhere
      const double dLat = lat - centerLat;
      const double dLon = lon - centerLon;
      if (dLat > 0.22 && dLat < 0.35 && std::abs(dLon) < 0.15) {
        data[i][j] = 2500.0f; // 2.5 km ridge (blocks 0.5 deg beam, cleared by 6.0 deg beam)
      } else {
        data[i][j] = 0.0f;
      }
    }
  }

  std::vector<Record> dummyRecs;
  IOConfig writeCfg;
  writeCfg.set("filepathmode", "direct");
  writeCfg.set("compression", "");
  const bool ok = IODataType::write(dem, outPath, dummyRecs, "netcdf", writeCfg);
  BOOST_REQUIRE_MESSAGE(ok, "Failed to write synthetic DEM NetCDF to " << outPath);
  return outPath;
}

} // namespace

BOOST_GLOBAL_FIXTURE(RuntimeFixture);

BOOST_AUTO_TEST_SUITE(FAKE_GENERATOR_TESTS)

BOOST_AUTO_TEST_CASE(TEST_PARSE_SPEC)
{
  FakeSpec spec;

  BOOST_REQUIRE(IOFakeDataGenerator::parseSpec("radar/KTLX?vcp=212&bw=1.0", spec));
  BOOST_CHECK_EQUAL(spec.generatorName, "radar");
  BOOST_CHECK_EQUAL(spec.target, "KTLX");
  BOOST_CHECK_EQUAL(spec.url.getQuery("vcp"), "212");
  BOOST_CHECK_EQUAL(spec.url.getQuery("bw"), "1.0");

  // Legacy colon syntax
  BOOST_REQUIRE(IOFakeDataGenerator::parseSpec("radar:KCRI", spec));
  BOOST_CHECK_EQUAL(spec.generatorName, "radar");
  BOOST_CHECK_EQUAL(spec.target, "KCRI");

  // Legacy colon syntax with query params
  BOOST_REQUIRE(IOFakeDataGenerator::parseSpec("radar:KCRI?elevs=0.5,1.5", spec));
  BOOST_CHECK_EQUAL(spec.generatorName, "radar");
  BOOST_CHECK_EQUAL(spec.target, "KCRI");
  BOOST_CHECK_EQUAL(spec.url.getQuery("elevs"), "0.5,1.5");

  // fake:// URL prefix
  BOOST_REQUIRE(IOFakeDataGenerator::parseSpec("fake://radar/KTLX?volumes=2", spec));
  BOOST_CHECK_EQUAL(spec.generatorName, "radar");
  BOOST_CHECK_EQUAL(spec.target, "KTLX");
  BOOST_CHECK_EQUAL(spec.url.getQuery("volumes"), "2");

  // Grid with no path target and commas/equals in query
  BOOST_REQUIRE(IOFakeDataGenerator::parseSpec("grid?nw=37,-100&se=33,-95&terrain=lak:/tmp/dir", spec));
  BOOST_CHECK_EQUAL(spec.generatorName, "grid");
  BOOST_CHECK(spec.target.empty());
  BOOST_CHECK_EQUAL(spec.url.getQuery("nw"), "37,-100");
  BOOST_CHECK_EQUAL(spec.url.getQuery("terrain"), "lak:/tmp/dir");

  // Invalid specs
  BOOST_CHECK(!IOFakeDataGenerator::parseSpec("", spec));
  BOOST_CHECK(!IOFakeDataGenerator::parseSpec("   ", spec));
  BOOST_CHECK(!IOFakeDataGenerator::parseSpec("fake://", spec));
  BOOST_CHECK(IOFakeDataType::createGenerator("does_not_exist/foo") == nullptr);
}

BOOST_AUTO_TEST_CASE(TEST_CONFIG_PARAM_GROUP_I_QUERY_EQUALS)
{
  ConfigParamGroupi parami;
  parami.getIndexInputInfo(); // ensure linked
  // Clear prior state if any by inspecting newly pushed entries
  const size_t before = ConfigParamGroupi::getIndexInputInfo().size();
  parami.readString("fake=radar/KTLX?vcp=212&dt=15 iweb=http://example.com/data?source=KCRI");
  const auto& infos = ConfigParamGroupi::getIndexInputInfo();
  BOOST_REQUIRE_EQUAL(infos.size(), before + 2);
  BOOST_CHECK_EQUAL(infos[before].protocol, "fake");
  BOOST_CHECK_EQUAL(infos[before].indexparams, "radar/KTLX?vcp=212&dt=15");
  BOOST_CHECK_EQUAL(infos[before + 1].protocol, "iweb");
  BOOST_CHECK_EQUAL(infos[before + 1].indexparams, "http://example.com/data?source=KCRI");
}

BOOST_AUTO_TEST_CASE(TEST_HELP_LISTS_GENERATORS)
{
  const std::string help = IOFakeDataType::introduceHelp();
  BOOST_CHECK(help.find("radar") != std::string::npos);
  BOOST_CHECK(help.find("grid") != std::string::npos);

  FakeIndex idx;
  const std::string idxHelp = idx.getHelpString("fake");
  BOOST_CHECK(idxHelp.find("radar") != std::string::npos);
  BOOST_CHECK(idxHelp.find("grid") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(TEST_MULTI_RADAR_ISOLATION_AND_TILT_INTEGRITY)
{
  auto idx1 = IOIndex::createIndex("fake", "radar/KTLX?vcp=212&volumes=1&gates=20&lat=35.33&lon=-97.28");
  auto idx2 = IOIndex::createIndex("fake", "radar/KCRI?elevs=0.5,1.5,2.5&volumes=2&gates=20&lat=35.24&lon=-97.46");
  BOOST_REQUIRE(idx1 != nullptr);
  BOOST_REQUIRE(idx2 != nullptr);

  std::vector<Record> recs1, recs2;
  idx1->setRecordCallback([&](const Record& r) { recs1.push_back(r); });
  idx2->setRecordCallback([&](const Record& r) { recs2.push_back(r); });

  BOOST_REQUIRE(idx1->initialRead(false, true));
  BOOST_REQUIRE(idx2->initialRead(false, true));

  // Verify no double-call skipping bug!
  BOOST_REQUIRE_EQUAL(recs1.size(), 14u);
  BOOST_REQUIRE_EQUAL(recs2.size(), 6u);

  const std::vector<std::string> expectedVcp212 = {
    "00.50", "00.90", "01.30", "01.80", "02.40", "03.10", "04.00",
    "05.10", "06.40", "08.00", "10.00", "12.50", "15.60", "19.50"
  };
  for (size_t i = 0; i < expectedVcp212.size(); ++i) {
    BOOST_CHECK_EQUAL(recs1[i].getSubType(), expectedVcp212[i]);
    BOOST_CHECK_EQUAL(recs1[i].getSourceName(), "KTLX");
  }

  const std::vector<std::string> expectedCustom = {
    "00.50", "01.50", "02.50", "00.50", "01.50", "02.50"
  };
  for (size_t i = 0; i < expectedCustom.size(); ++i) {
    BOOST_CHECK_EQUAL(recs2[i].getSubType(), expectedCustom[i]);
    BOOST_CHECK_EQUAL(recs2[i].getSourceName(), "KCRI");
  }
}

BOOST_AUTO_TEST_CASE(TEST_RADAR_GEOMETRY_AND_PATTERNS)
{
  auto idx = IOIndex::createIndex("fake",
    "radar/TEST1?lat=35.0&lon=-97.0&alt=0.35&elevs=0.5&firstgate=2125&gw=250&gates=100"
    "&az=2.0&az_offset=0.5&bw=0.95&pattern=testgrid&seed=123");
  BOOST_REQUIRE(idx != nullptr);

  std::vector<Record> recs;
  idx->setRecordCallback([&](const Record& r) { recs.push_back(r); });
  BOOST_REQUIRE(idx->initialRead(false, true));
  BOOST_REQUIRE_EQUAL(recs.size(), 1u);

  auto dt = std::dynamic_pointer_cast<RadialSet>(recs[0].createObject());
  BOOST_REQUIRE(dt != nullptr);
  BOOST_CHECK_EQUAL(dt->getRadarName(), "TEST1");
  BOOST_CHECK_EQUAL(dt->getNumRadials(), 180u);
  BOOST_CHECK_EQUAL(dt->getNumGates(), 100u);
  BOOST_CHECK_CLOSE(dt->getDistanceToFirstGateM(), 2125.0, 1e-3);
  BOOST_CHECK_CLOSE(dt->getGateWidthKMs(), 0.25, 1e-3);
  BOOST_CHECK_CLOSE(dt->getAzimuthRef()[0], 0.5f, 1e-3f);
  BOOST_CHECK_CLOSE(dt->getAzimuthRef()[1], 2.5f, 1e-3f);
  BOOST_CHECK_CLOSE(dt->getBeamWidthRef()[0], 0.95f, 1e-3f);

  const auto& d = dt->getFloat2DRef();
  BOOST_CHECK_CLOSE(d[0][0], 20.0f, 1e-3f); // g%3 == 0 -> g + 20
  BOOST_CHECK_CLOSE(d[7][1], 7.0f, 1e-3f);  // g%3 == 1 -> r

  // Determinism check with same seed
  auto idxB = IOIndex::createIndex("fake",
    "radar/TEST1?lat=35.0&lon=-97.0&alt=0.35&elevs=0.5&firstgate=2125&gw=250&gates=100"
    "&az=2.0&az_offset=0.5&bw=0.95&pattern=testgrid&seed=123");
  std::vector<Record> recsB;
  idxB->setRecordCallback([&](const Record& r) { recsB.push_back(r); });
  BOOST_REQUIRE(idxB->initialRead(false, true));
  auto dtB = std::dynamic_pointer_cast<RadialSet>(recsB[0].createObject());
  BOOST_REQUIRE(dtB != nullptr);
  BOOST_CHECK_EQUAL(dt->getFloat2DRef()[5][2], dtB->getFloat2DRef()[5][2]);

  // Missing pattern
  auto missingDT = IODataType::read<RadialSet>(
    "radar/TESTM?lat=35.0&lon=-97.0&elevs=0.5&gates=10&pattern=missing", "fake");
  BOOST_REQUIRE(missingDT != nullptr);
  BOOST_CHECK(!Constants::isGood(missingDT->getFloat2DRef()[0][0]));
}

BOOST_AUTO_TEST_CASE(TEST_RADAR_3D_CELL_TWO_RADARS)
{
  const std::string common =
    "elevs=0.5,2.5,5.0&gates=120&gw=1000&range=120&az=2.0"
    "&pattern=cell&cell_lat=35.6&cell_lon=-97.0&cell_alt=3.0&cell_r=20&cell_h=4&peak=60";

  auto r1 = IODataType::read<RadialSet>(
    "radar/R1?lat=35.33&lon=-97.28&alt=0.37&" + common, "fake");
  auto r2 = IODataType::read<RadialSet>(
    "radar/R2?lat=35.24&lon=-96.80&alt=0.37&" + common, "fake");
  BOOST_REQUIRE(r1 != nullptr);
  BOOST_REQUIRE(r2 != nullptr);

  auto findMax = [](const RadialSet& rs) {
    float best = -9999.0f;
    const auto& data = rs.getFloat2DRef();
    for (size_t r = 0; r < rs.getNumRadials(); ++r) {
      for (size_t g = 0; g < rs.getNumGates(); ++g) {
        if (Constants::isGood(data[r][g]) && data[r][g] > best) {
          best = data[r][g];
        }
      }
    }
    return best;
  };

  // Both radars should observe a strong core of the same 3D storm
  BOOST_CHECK_GT(findMax(*r1), 35.0f);
  BOOST_CHECK_GT(findMax(*r2), 35.0f);
}

BOOST_AUTO_TEST_CASE(TEST_RADAR_TERRAIN_TWOWAY_AND_HYBRIDSCAN)
{
  const double radarLat = 35.0;
  const double radarLon = -97.0;
  TempFileGuard guard{ makeSyntheticDemFile(radarLat, radarLon) };

  const std::string spec =
    "radar/TERR?lat=35.0&lon=-97.0&alt=0.3&elevs=0.5,6.0&gates=80&gw=1000&range=80&az=2.0"
    "&val=30.0&twoway=1&terrain=2me:" + guard.path +
    "&products=Reflectivity,BeamBlockage,HybridScan";

  auto idx = IOIndex::createIndex("fake", spec);
  BOOST_REQUIRE(idx != nullptr);

  std::vector<Record> recs;
  idx->setRecordCallback([&](const Record& r) { recs.push_back(r); });
  BOOST_REQUIRE(idx->initialRead(false, true));

  // 2 tilts * (Reflectivity + BeamBlockage) + 1 HybridScan at volume end = 5 records
  BOOST_REQUIRE_EQUAL(recs.size(), 5u);

  std::shared_ptr<RadialSet> ref05, bb05, hybrid;
  for (const auto& rec : recs) {
    auto dt = std::dynamic_pointer_cast<RadialSet>(rec.createObject());
    BOOST_REQUIRE(dt != nullptr);
    if (rec.getDataType() == "Reflectivity" && rec.getSubType() == "00.50") {
      ref05 = dt;
    } else if (rec.getDataType() == "BeamBlockage" && rec.getSubType() == "00.50") {
      bb05 = dt;
    } else if (rec.getDataType() == "HybridScan") {
      hybrid = dt;
    }
  }

  BOOST_REQUIRE(ref05 != nullptr);
  BOOST_REQUIRE(bb05 != nullptr);
  BOOST_REQUIRE(hybrid != nullptr);

  // Radial 0 points due North (~0 deg) straight into the ridge around gate 30 (30 km)
  // Radial 90 points due South (180 deg) over flat 0m terrain
  const float bbNorth  = bb05->getFloat2DRef()[0][30];
  const float bbSouth  = bb05->getFloat2DRef()[90][30];
  const float refNorth = ref05->getFloat2DRef()[0][30];
  const float refSouth = ref05->getFloat2DRef()[90][30];

  BOOST_CHECK_GT(bbNorth, 0.5f);
  BOOST_CHECK_CLOSE(bbSouth, 0.0f, 1e-4f);
  BOOST_CHECK_LT(refNorth, 15.0f);
  BOOST_CHECK_CLOSE(refSouth, 30.0f, 1e-3f);

  // HybridScan should lift to 6.0 deg on the blocked north ridge, stay 0.5 deg south
  BOOST_CHECK_CLOSE(hybrid->getFloat2DRef()[0][30], 6.0f, 1e-3f);
  BOOST_CHECK_CLOSE(hybrid->getFloat2DRef()[90][30], 0.5f, 1e-3f);
}

BOOST_AUTO_TEST_CASE(TEST_GRID_GENERATOR_STORM_ADVECTION_AND_PATTERNS)
{
  auto idx = IOIndex::createIndex("fake",
    "grid?nw=37,-100&se=35,-98&res=0.1&pattern=storm&peak=50&rx=25&ry=25"
    "&lat=36.0&lon=-99.0&u=20&v=0&dt=1800&count=3");
  BOOST_REQUIRE(idx != nullptr);

  std::vector<Record> recs;
  idx->setRecordCallback([&](const Record& r) { recs.push_back(r); });
  BOOST_REQUIRE(idx->initialRead(false, true));
  BOOST_REQUIRE_EQUAL(recs.size(), 3u);

  auto findPeakLon = [](const LatLonGrid& g) {
    size_t bestJ = 0;
    float best = -9999.0f;
    const auto& d = g.getFloat2DRef();
    for (size_t i = 0; i < g.getNumLats(); ++i) {
      for (size_t j = 0; j < g.getNumLons(); ++j) {
        if (Constants::isGood(d[i][j]) && d[i][j] > best) {
          best = d[i][j];
          bestJ = j;
        }
      }
    }
    return bestJ;
  };

  auto g0 = std::dynamic_pointer_cast<LatLonGrid>(recs[0].createObject());
  auto g2 = std::dynamic_pointer_cast<LatLonGrid>(recs[2].createObject());
  BOOST_REQUIRE(g0 != nullptr);
  BOOST_REQUIRE(g2 != nullptr);
  BOOST_CHECK_EQUAL(g0->getNumLats(), 20u);
  BOOST_CHECK_EQUAL(g0->getNumLons(), 20u);

  // Positive u=20 m/s over 3600s = +72 km East -> peak column index must shift east
  BOOST_CHECK_GT(findPeakLon(*g2), findPeakLon(*g0));

  // Checker pattern check
  auto checker = IODataType::read<LatLonGrid>(
    "grid?nw=37,-100&se=36,-99&res=0.1&pattern=checker&checker=2&val=42", "fake");
  BOOST_REQUIRE(checker != nullptr);
  BOOST_CHECK_CLOSE(checker->getFloat2DRef()[0][0], 42.0f, 1e-3f);
  BOOST_CHECK_CLOSE(checker->getFloat2DRef()[0][2], 0.0f, 1e-3f);
  BOOST_CHECK_CLOSE(checker->getFloat2DRef()[2][2], 42.0f, 1e-3f);
}

BOOST_AUTO_TEST_CASE(TEST_REALTIME_TIMER_AND_DISCONNECT)
{
  auto idx = IOIndex::createIndex("fake", "radar/KTLX?lat=35.33&lon=-97.28&elevs=0.5&gates=10&poll_ms=50");
  BOOST_REQUIRE(idx != nullptr);

  std::atomic<size_t> count{0};
  idx->setRecordCallback([&](const Record&) { count.fetch_add(1); });

  BOOST_REQUIRE(idx->initialRead(true, false));
  // Initial realtime record emitted immediately
  BOOST_CHECK_EQUAL(count.load(), 1u);

  // Start timer via EventLoop::poll() and drive io_context briefly
  EventLoop::poll();
  auto& ctx = EventLoop::io_context();
  ctx.restart();
  ctx.run_for(std::chrono::milliseconds(190));

  const size_t afterRun = count.load();
  BOOST_CHECK_GE(afterRun, 3u);

  // Disconnect must stop further emissions
  idx->disconnect();
  ctx.restart();
  ctx.run_for(std::chrono::milliseconds(150));
  BOOST_CHECK_EQUAL(count.load(), afterRun);
}

BOOST_AUTO_TEST_SUITE_END()
