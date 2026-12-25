// Add this at top for any BOOST test
#include "rBOOSTTest.h"

#include "rLatLonHeightGrid.h"
#include "rLatLonHeightGridIterator.h"
#include "rLLHGridN2D.h"
#include "rLatLonGrid.h"
#include "rLatLonGridProjection.h"
#include "rRadialSet.h"
#include "rRadialSetProjection.h"
#include "rPartitionInfo.h"

#include <algorithm>
#include <limits>

using namespace rapio;

BOOST_AUTO_TEST_SUITE(GRID)

BOOST_AUTO_TEST_CASE(GRID_PARTITION)
{
  // Testing making grid
  LLCoverageArea aGrid;
  std::string topcorner = "";
  std::string botcorner = "";
  std::string spacing   = "";
  std::string gridstr   = "nw(37, -100) se(30.5, -93) h(0.5,20,NMQWD) s(0.01, 0.01)";
  bool successParseGrid = aGrid.parse(gridstr, topcorner, botcorner, spacing);

  BOOST_REQUIRE(successParseGrid == true);

  // Now test a few partitions of this grid
  PartitionInfo info;

  // size_t partX = 700; // Should be 1 to 1
  // size_t partX = 350; // Should be 001122 X
  size_t partX = 700; // Should be 001122 X
  size_t partY = 2;

  // Test partitioning a 2x2
  info.setPartitionType("tile"); // Humm could emum right?
  info.set2DDimensions(partX, partY);

  bool successPartitioning = info.partition(aGrid);

  BOOST_REQUIRE(successPartitioning == true);

  info.printTable();

  size_t aSize = info.size();

  BOOST_REQUIRE_EQUAL(aSize, partX * partY);
  // if (!successPartitioning){ return; } // Other tests will fail for sure.

  // March over a grid, checking partition back for correct range..
  size_t maxX = aGrid.getNumX();
  size_t maxY = aGrid.getNumY();

  // Partitioning vectors...tracking which partition we are in
  // Get our starting base partition indexes in X,Y
  const size_t sX = aGrid.getStartX(); // 0 in this case (if subgrid, the first cellX)
  const size_t sY = aGrid.getStartY(); // 0 in this case (if subgrid, the first cellY)
  const size_t startPartXDim = info.getXDimFor(sX);
  const size_t startPartYDim = info.getYDimFor(sY);

  // std::cout << "STARTS " << sX << ", " << sY << ", " << startPartXDim << ", " << startPartYDim << "\n";

  // Starting partition dimensions.  Say 2x10 then 0-1 and 0-9
  bool DimCheckSuccess = true;

  if ((startPartXDim > maxX) || (startPartYDim > maxY)) {
    DimCheckSuccess = false;
  }
  BOOST_REQUIRE(DimCheckSuccess == true);

  bool inPartitionCheck = true;

  size_t yPartDim = startPartYDim;

  for (size_t y = 0; y < maxY; y++) {
    info.nextY(sY + y, yPartDim); // increment dimension Y if needed
    // std::cout << yPartDim << ":";
    size_t xPartDim = startPartXDim;
    for (size_t x = 0; x < maxX; x++) {
      info.nextX(sX + x, xPartDim); // increment dimension X if needed
      // if (y == 0){
      //  std::cout << xPartDim<<":";
      // }
      size_t partIndex = info.index(xPartDim, yPartDim);
      if (partIndex > partX * partY) {
        inPartitionCheck = false;
        goto doneLoop;
      }
    }
    // if (y == 0){
    //	      std::cout << "\n";
    //      }
  }
  // std::cout << "\n";
doneLoop:
  BOOST_CHECK(inPartitionCheck == true);
}

BOOST_AUTO_TEST_CASE(LATLONHEIGHTGRID_PROJECTION_INDEXING)
{
  // Create(TypeName, Units, northwest, time, lat_spacing, lon_spacing, num_lats, num_lons, num_levels)
  // Backing boost::multi_array shape is [Ht=3][Lat=20][Lon=30].
  auto grid = LatLonHeightGrid::Create("Test3D", "dBZ", LLH(40.0f, -100.0f, 0.5f), Time(), 0.1f, 0.1f, 20, 30, 3);
  BOOST_REQUIRE(grid != nullptr);

  auto& arr = grid->getFloat3DRef();
  std::fill_n(arr.data(), arr.num_elements(), -1.0f);

  // Valid in-bounds check: swapped [Lat][Lon][0] reads [1][2][0] instead of [0][1][2].
  arr[0][1][2] = 12.25f;
  arr[1][2][0] = 99.0f;

  // Out-of-bounds check in unpatched code: latIdx=15 >= num_layers(3), lonIdx=25 >= num_lats(20).
  arr[0][15][25] = 42.5f;

  auto proj = grid->getProjection(std::string(Constants::PrimaryDataName));
  BOOST_REQUIRE(proj != nullptr);

  // Query cell centers to align with LatLonArea cell-box [i, i+1) x [j, j+1) convention.
  const LLH c1 = grid->getCenterLocationAt(1, 2);
  const LLH c2 = grid->getCenterLocationAt(15, 25);
  BOOST_CHECK_CLOSE(proj->getValueAtLL(c1.getLatitudeDeg(), c1.getLongitudeDeg()), 12.25, 1e-4);
  BOOST_CHECK_CLOSE(proj->getValueAtLL(c2.getLatitudeDeg(), c2.getLongitudeDeg()), 42.5, 1e-4);

  // Slightly outside NW/SE borders and NaN coordinates should return DataUnavailable.
  BOOST_CHECK_EQUAL(proj->getValueAtLL(40.01, -99.95), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj->getValueAtLL(39.95, -100.01), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj->getValueAtLL(37.99, -99.95), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj->getValueAtLL(39.95, -96.99), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj->getValueAtLL(std::numeric_limits<double>::quiet_NaN(), -100.0), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj->getValueAtLL(40.0, std::numeric_limits<double>::quiet_NaN()), Constants::DataUnavailable);
}

BOOST_AUTO_TEST_CASE(LATLONHEIGHTGRID_PROJECTION_NULL_LAYER)
{
  auto grid = LatLonHeightGrid::Create("Test3D", "dBZ", LLH(40.0f, -100.0f, 0.5f), Time(), 0.1f, 0.1f, 4, 4, 2);
  BOOST_REQUIRE(grid != nullptr);

  LatLonHeightGridProjection missingProj("NonExistentLayer", grid.get());
  BOOST_CHECK_EQUAL(missingProj.getValueAtLL(40.0, -100.0), Constants::DataUnavailable);

  LatLonHeightGridProjection nullOwnerProj(std::string(Constants::PrimaryDataName), nullptr);
  BOOST_CHECK_EQUAL(nullOwnerProj.getValueAtLL(40.0, -100.0), Constants::DataUnavailable);
}

BOOST_AUTO_TEST_CASE(RADIALSET_PROJECTION_LAST_GATE_AND_NULL)
{
  // 4 radials x 4 gates: first gate at 1000m, gate width 250m (covers 1000m..2000m).
  auto rs = RadialSet::Create("Reflectivity", "dBZ", LLH(35.0f, -97.0f, 0.3f), Time(), 0.5f, 1000.0f, 250.0f, 4, 4);
  BOOST_REQUIRE(rs != nullptr);

  auto& az = rs->getFloat1DRef(RadialSet::Azimuth);
  auto& bw = rs->getFloat1DRef(RadialSet::BeamWidth);
  for (size_t r = 0; r < 4; ++r) {
    az[r] = static_cast<float>(r * 90);
    bw[r] = 90.0f;
  }

  auto& data = rs->getFloat2DRef();
  for (size_t r = 0; r < 4; ++r) {
    for (size_t g = 0; g < 4; ++g) {
      data[r][g] = 50.0f;
    }
  }
  data[0][0] = 10.0f;
  data[0][1] = 20.0f;
  data[0][2] = 30.0f;
  data[0][3] = 40.0f;
  // Adjacent in row-major memory to data[0][3] — unpatched getValueAtAzRangeL reads this as U!
  data[1][0] = 1000.0f;

  RadialSetProjection proj(std::string(Constants::PrimaryDataName), rs.get());

  // Query outer half of last gate on radial 0: r = (1937.5 - 1000) / 250 = 3.75 (gateNo=3, p=0.75).
  double out = 0.0;
  int rNo = -1, gNo = -1;
  BOOST_REQUIRE(proj.getValueAtAzRangeL(45.0, 1.9375, out, rNo, gNo));
  BOOST_CHECK_EQUAL(rNo, 0);
  BOOST_CHECK_EQUAL(gNo, 3);
  BOOST_CHECK_CLOSE(out, 40.0, 1e-4);

  // Negative azimuth wraps into [0, 360) -> -45 deg maps to 315 deg (radial 3).
  BOOST_REQUIRE(proj.getValueAtAzRangeL(-45.0, 1.125, out, rNo, gNo));
  BOOST_CHECK_EQUAL(rNo, 3);
  BOOST_CHECK_EQUAL(gNo, 0);

  // Missing/null layer must return false without crashing.
  RadialSetProjection missingProj("NonExistentLayer", rs.get());
  BOOST_CHECK(!missingProj.getValueAtAzRangeL(45.0, 1.5, out, rNo, gNo));
}

BOOST_AUTO_TEST_CASE(LATLONHEIGHTGRID_ITERATOR_SUBRANGE_LATITUDE)
{
  constexpr size_t numLats   = 12;
  constexpr size_t numLons   = 8;
  constexpr size_t numLayers = 4;
  constexpr float latStep    = 0.1f;
  constexpr float lonStep    = 0.1f;
  const LLH nw(40.0f, -100.0f, 0.0f);
  const Time now = Time::CurrentTime();

  auto grid = LatLonHeightGrid::Create("Test3D", "dBZ", nw, now, latStep, lonStep, numLats, numLons, numLayers);
  BOOST_REQUIRE(grid != nullptr);
  for (size_t z = 0; z < numLayers; ++z) {
    grid->setLayerValue(z, static_cast<int>(z * 1000));
  }

  // Spatially varying terrain grid so any startY latitude shift produces a wrong terrain height.
  auto terrain = LatLonGrid::Create("Terrain", "m", now, grid->getLLCoverageArea());
  BOOST_REQUIRE(terrain != nullptr);
  auto& terrArr = terrain->getFloat2DRef();
  for (size_t y = 0; y < numLats; ++y) {
    for (size_t x = 0; x < numLons; ++x) {
      terrArr[y][x] = static_cast<float>(100 * y + 10 * x);
    }
  }
  auto terrProj = std::make_shared<LatLonGridProjection>(std::string(Constants::PrimaryDataName), terrain.get());

  struct Sample {
    float lat  = 0.0f;
    float lon  = 0.0f;
    float terr = 0.0f;
    float htKm = 0.0f;
    bool seen  = false;
  };

  struct Recorder : public LatLonHeightGridCallback {
    std::vector<Sample> samples;
    size_t nLats = 0;
    size_t nLons = 0;

    Recorder(size_t lats, size_t lons, size_t layers)
      : samples(layers * lats * lons), nLats(lats), nLons(lons) { }

    void
    handleVoxel(LatLonHeightGridIterator * it) override
    {
      const size_t z   = it->getCurrentLayerIdx();
      const size_t y   = it->getCurrentLatIdx();
      const size_t x   = it->getCurrentLonIdx();
      const size_t idx = (z * nLats + y) * nLons + x;
      samples[idx].lat  = it->getCurrentLatDegs();
      samples[idx].lon  = it->getCurrentLonDegs();
      samples[idx].terr = it->getTerrainHeightKMs();
      samples[idx].htKm = it->getCurrentHeightKMs();
      BOOST_CHECK_EQUAL(it->getCurrentHeightMs(), it->getCurrentHeightKMs() * 1000.0f);
      samples[idx].seen = true;
    }
  };

  constexpr size_t subStartY = 5;
  constexpr size_t subEndY   = 10;

  for (int mode = 0; mode < 3; ++mode) {
    Recorder fullRec(numLats, numLons, numLayers);
    Recorder subRec(numLats, numLons, numLayers);

    LatLonHeightGridIterator fullIter(*grid, 0, numLats);
    LatLonHeightGridIterator subIter(*grid, subStartY, subEndY);
    fullIter.setTerrainProj(terrProj);
    subIter.setTerrainProj(terrProj);

    if (mode == 0) {
      fullIter.iterateVoxels(fullRec);
      subIter.iterateVoxels(subRec);
    } else if (mode == 1) {
      fullIter.iterateUpColumns(fullRec);
      subIter.iterateUpColumns(subRec);
    } else {
      fullIter.iterateDownColumns(fullRec);
      subIter.iterateDownColumns(subRec);
    }

    for (size_t z = 0; z < numLayers; ++z) {
      for (size_t y = 0; y < numLats; ++y) {
        for (size_t x = 0; x < numLons; ++x) {
          const size_t idx = (z * numLats + y) * numLons + x;
          BOOST_REQUIRE(fullRec.samples[idx].seen);
          const bool inSub = (y >= subStartY) && (y < subEndY);
          BOOST_CHECK_EQUAL(subRec.samples[idx].seen, inSub);
          if (inSub) {
            BOOST_CHECK_EQUAL(subRec.samples[idx].lat, fullRec.samples[idx].lat);
            BOOST_CHECK_EQUAL(subRec.samples[idx].lon, fullRec.samples[idx].lon);
            BOOST_CHECK_EQUAL(subRec.samples[idx].terr, fullRec.samples[idx].terr);
            BOOST_CHECK_EQUAL(subRec.samples[idx].htKm, fullRec.samples[idx].htKm);
          }
        }
      }
    }
  }
}

BOOST_AUTO_TEST_CASE(LATLONGRID_PROJECTION_CORNER_BOUNDS_AND_NULL)
{
  constexpr size_t numLats = 6;
  constexpr size_t numLons = 8;
  const LLH nw(35.0f, -98.0f, 0.0f);
  const Time now = Time::CurrentTime();

  auto grid = LatLonGrid::Create("Terrain", "m", nw, now, 0.1f, 0.1f, numLats, numLons);
  BOOST_REQUIRE(grid != nullptr);
  auto& arr = grid->getFloat2DRef();
  for (size_t y = 0; y < numLats; ++y) {
    for (size_t x = 0; x < numLons; ++x) {
      arr[y][x] = static_cast<float>(y * 100 + x);
    }
  }

  LatLonGridProjection proj(std::string(Constants::PrimaryDataName), grid.get());

  // Cell centers must map exactly to [y][x] for both scalar and batch lookups.
  std::vector<double> lats;
  std::vector<double> lons;
  std::vector<float> expected;
  for (size_t y = 0; y < numLats; ++y) {
    for (size_t x = 0; x < numLons; ++x) {
      const LLH center = grid->getCenterLocationAt(y, x);
      const double lat = center.getLatitudeDeg();
      const double lon = center.getLongitudeDeg();
      BOOST_CHECK_EQUAL(proj.getValueAtLL(lat, lon), arr[y][x]);
      lats.push_back(lat);
      lons.push_back(lon);
      expected.push_back(arr[y][x]);
    }
  }

  std::vector<float> batchOut(expected.size(), -1.0f);
  proj.getValuesAtLL(lats.data(), lons.data(), batchOut.data(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    BOOST_CHECK_EQUAL(batchOut[i], expected[i]);
  }

  // Slightly outside NW/SE borders and NaN must return DataUnavailable (not row/col 0).
  const double nan = std::numeric_limits<double>::quiet_NaN();
  BOOST_CHECK_EQUAL(proj.getValueAtLL(35.01, -97.95), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj.getValueAtLL(34.95, -98.01), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj.getValueAtLL(34.39, -97.95), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj.getValueAtLL(34.95, -97.19), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj.getValueAtLL(nan, -97.95), Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(proj.getValueAtLL(34.95, nan), Constants::DataUnavailable);

  // Batch lookup with out-of-bounds and NaN coordinates.
  const double oobLats[4] = { 35.01, 34.95, nan, 34.39 };
  const double oobLons[4] = { -97.95, -98.01, -97.95, -97.95 };
  float oobOut[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
  proj.getValuesAtLL(oobLats, oobLons, oobOut, 4);
  for (int i = 0; i < 4; ++i) {
    BOOST_CHECK_EQUAL(oobOut[i], Constants::DataUnavailable);
  }

  // Missing layer and nullptr owner must return DataUnavailable safely.
  LatLonGridProjection missingProj("NonExistentLayer", grid.get());
  BOOST_CHECK_EQUAL(missingProj.getValueAtLL(34.95, -97.95), Constants::DataUnavailable);
  missingProj.getValuesAtLL(oobLats, oobLons, oobOut, 4);
  BOOST_CHECK_EQUAL(oobOut[0], Constants::DataUnavailable);

  LatLonGridProjection nullOwnerProj(std::string(Constants::PrimaryDataName), nullptr);
  BOOST_CHECK_EQUAL(nullOwnerProj.getValueAtLL(34.95, -97.95), Constants::DataUnavailable);
}

BOOST_AUTO_TEST_CASE(LLCOVERAGEAREA_DEFAULT_INIT_AND_ZERO_SPACING)
{
  LLCoverageArea a;
  LLCoverageArea b;
  BOOST_CHECK_EQUAL(a.getNWLat(), 0.0);
  BOOST_CHECK_EQUAL(a.getNWLon(), 0.0);
  BOOST_CHECK_EQUAL(a.getSELat(), 0.0);
  BOOST_CHECK_EQUAL(a.getSELon(), 0.0);
  BOOST_CHECK_EQUAL(a.getLatSpacing(), 0.0);
  BOOST_CHECK_EQUAL(a.getLonSpacing(), 0.0);
  BOOST_CHECK_EQUAL(a.getStartX(), size_t(0));
  BOOST_CHECK_EQUAL(a.getStartY(), size_t(0));
  BOOST_CHECK_EQUAL(a.getNumX(), size_t(0));
  BOOST_CHECK_EQUAL(a.getNumY(), size_t(0));
  BOOST_CHECK_EQUAL(a.getLatKMPerPixel(), 0.0);
  BOOST_CHECK_EQUAL(a.getLonKMPerPixel(), 0.0);
  BOOST_CHECK(a == b);

  LLCoverageArea parsed;
  BOOST_CHECK(!parsed.parse("nw(37, -100) se(30, -93) s(0.0, 0.01)"));
  BOOST_CHECK(!parsed.parse("nw(37, -100) se(30, -93) s(0.01, 0.0)"));
  BOOST_CHECK(!parsed.parse("nw(37, -100) se(30, -93) s(-0.01, 0.01)"));
  BOOST_CHECK(!parsed.parse("nw(37, -100) se(30, -93) s(0.01, -0.01)"));
}

BOOST_AUTO_TEST_CASE(LLHGRIDN2D_LAZY_CLONE_AND_SETUNITS)
{
  const Time now = Time::CurrentTime();
  auto grid = LLHGridN2D::Create("TestN2D", "dBZ", now, LLH(35.0, -97.0, 0.0), 0.1f, 0.1f, 4, 4, 3);
  BOOST_REQUIRE(grid != nullptr);

  // Materialize only layer 1; leave layers 0 and 2 as lazy nullptr slots.
  auto layer1 = grid->get(1);
  BOOST_REQUIRE(layer1 != nullptr);
  layer1->getFloat2DRef()[2][3] = 27.5f;

  // setUnits and Clone must not crash on nullptr slots.
  grid->setUnits("m/s");
  BOOST_CHECK_EQUAL(layer1->getUnits(), "m/s");

  auto cloned = grid->Clone();
  BOOST_REQUIRE(cloned != nullptr);
  BOOST_CHECK_EQUAL(cloned->getUnits(), "m/s");

  auto clonedLayer1 = cloned->get(1);
  BOOST_REQUIRE(clonedLayer1 != nullptr);
  BOOST_CHECK_EQUAL(clonedLayer1->getUnits(), "m/s");
  BOOST_CHECK_EQUAL(clonedLayer1->getFloat2DRef()[2][3], 27.5f);

  // Lazy layers materialized after clone must inherit updated units.
  auto clonedLayer0 = cloned->get(0);
  auto clonedLayer2 = cloned->get(2);
  BOOST_REQUIRE(clonedLayer0 != nullptr);
  BOOST_REQUIRE(clonedLayer2 != nullptr);
  BOOST_CHECK_EQUAL(clonedLayer0->getUnits(), "m/s");
  BOOST_CHECK_EQUAL(clonedLayer2->getUnits(), "m/s");
}

BOOST_AUTO_TEST_SUITE_END();
