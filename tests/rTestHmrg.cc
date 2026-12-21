// Add this at top for any BOOST test
#include "rBOOSTTest.h"

#include "rBinaryIO.h"
#include "rHmrgLatLonGrids.h"
#include "rHmrgRadialSet.h"
#include "rIOHmrg.h"
#include "rLatLonGrid.h"
#include "rLatLonHeightGrid.h"
#include "rLLHGridN2D.h"
#include "rRadialSet.h"
#include "rURLRecognizer.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace rapio;

namespace {
struct TempFileGuard {
  std::string path;
  ~TempFileGuard()
  {
    if (!path.empty()) {
      std::remove(path.c_str());
    }
  }
};

std::string
getAttr(const DataType& dt, const std::string& key)
{
  std::string val;

  dt.getString(key, val);
  return val;
}
} // namespace

BOOST_AUTO_TEST_SUITE(HMRG_TESTS)

BOOST_AUTO_TEST_CASE(WRITE_SCALED_INT_ROUNDING)
{
  MemoryStreamBuffer buf;

  buf.setDataLittleEndian();

  buf.writeScaledInt(-130.005f, 1000.0f);
  buf.writeScaledInt(-60.005f, 1000.0f);
  buf.writeScaledInt(-0.5f, 100.0f);
  buf.writeScaledInt(-0.506f, 100.0f);
  buf.writeScaledInt(35.125f, 1000.0f);

  buf.seek(0);
  BOOST_CHECK_EQUAL(buf.readInt(), -130005);
  BOOST_CHECK_EQUAL(buf.readInt(), -60005);
  BOOST_CHECK_EQUAL(buf.readInt(), -50);
  BOOST_CHECK_EQUAL(buf.readInt(), -51);
  BOOST_CHECK_EQUAL(buf.readInt(), 35125);
}

BOOST_AUTO_TEST_CASE(MISSING_AND_NO_COVERAGE_PRECEDENCE)
{
  IOHmrg io;

  io.initialize();
  // Calling initialize() twice must not duplicate product info entries
  io.initialize();

  // 1. Unregistered high-scale product (e.g., GII: scale=32000, missing=-1)
  const int giiNC      = IOHmrg::resolveScaledNoCoverage("UNKNOWN_GII_TEST", "none", 32000);
  const int giiMissing = -1 * 32000;

  BOOST_CHECK_EQUAL(giiNC, std::numeric_limits<int>::min());
  const float giiValid = IOHmrg::fromHmrgValue(static_cast<short int>(-9990), giiNC, giiMissing, 32000.0f);
  BOOST_CHECK_CLOSE(giiValid, -9990.0f / 32000.0f, 0.001f);
  BOOST_CHECK_NE(giiValid, static_cast<float>(Constants::DataUnavailable));
  const float giiMissVal = IOHmrg::fromHmrgValue(static_cast<short int>(giiMissing), giiNC, giiMissing, 32000.0f);
  BOOST_CHECK_EQUAL(giiMissVal, static_cast<float>(Constants::MissingData));

  // 2. Unregistered QPE product (scale=10, missing=-999): -9990 must decode as MissingData
  const int qpeNC      = IOHmrg::resolveScaledNoCoverage("UNKNOWN_QPE_TEST", "mm", 10);
  const int qpeMissing = -999 * 10;

  BOOST_CHECK_EQUAL(qpeNC, std::numeric_limits<int>::min());
  const float qpeMissVal = IOHmrg::fromHmrgValue(static_cast<short int>(qpeMissing), qpeNC, qpeMissing, 10.0f);
  BOOST_CHECK_EQUAL(qpeMissVal, static_cast<float>(Constants::MissingData));

  // 3. Collision precedence: even if caller passes dataUnavailable == dataMissing, MissingData wins
  const float collided = IOHmrg::fromHmrgValue(-9990, -9990, -9990, 10.0f);
  BOOST_CHECK_EQUAL(collided, static_cast<float>(Constants::MissingData));

  // 4. Registered table product (CREF: scale=10, missing=-99, noCoverage=-999)
  auto crefPi = IOHmrg::getProductInfoByHmrgName("CREF", "dBZ");
  BOOST_REQUIRE_MESSAGE(crefPi.has_value(), "Expected W2_TO_MRMS_PRODUCTS.dat to contain CREF");
  const int crefNC = IOHmrg::resolveScaledNoCoverage("CREF", "dBZ", 10);
  BOOST_CHECK_EQUAL(crefNC, -9990);
  BOOST_CHECK_EQUAL(IOHmrg::fromHmrgValue(-990, crefNC, -990, 10.0f), static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(IOHmrg::fromHmrgValue(-9990, crefNC, -990, 10.0f), static_cast<float>(Constants::DataUnavailable));

  // 5. High-scale overflow guard: even for a registered product, scale overflow must NOT fall back to -9990
  const int overflowNC = IOHmrg::resolveScaledNoCoverage("CREF", "dBZ", 100);
  BOOST_CHECK_EQUAL(overflowNC, std::numeric_limits<int>::min());
  const float validHighScale = IOHmrg::fromHmrgValue(-9990, overflowNC, -9900, 100.0f);
  BOOST_CHECK_CLOSE(validHighScale, -99.9f, 0.001f);
}

BOOST_AUTO_TEST_CASE(LATLON_2D_ROUNDTRIP_MEMORY_AND_GZIP)
{
  IOHmrg io;

  io.initialize();

  // --- High-scale GII (unregistered) via MemoryStreamBuffer ---
  const size_t ny = 3;
  const size_t nx = 4;
  const LLH nwCorner(40.005, -130.005, 0.0);
  const Time t(2025, 6, 15, 12, 34, 56, 0.0);

  auto gii = LatLonGrid::Create("TestGII", "none", nwCorner, t, 0.01f, 0.01f, ny, nx);
  auto& d  = gii->getFloat2D(Constants::PrimaryDataName)->ref();

  // Fill distinctive values including -9990/32000 (must NOT turn into DataUnavailable) and MissingData
  d[0][0] = 0.0f;
  d[0][1] = 0.25f;
  d[0][2] = -9990.0f / 32000.0f;
  d[0][3] = 0.5f;
  d[1][0] = static_cast<float>(Constants::MissingData);
  d[1][1] = 0.75f;
  d[1][2] = 0.125f;
  d[1][3] = 0.9f;
  d[2][0] = 0.01f;
  d[2][1] = 0.02f;
  d[2][2] = 0.03f;
  d[2][3] = 0.999f;

  IOConfig wCfg;
  wCfg.set("hmrg_var_name", "GaugeInflIndex");
  wCfg.set("hmrg_var_unit", "none");
  wCfg.set("hmrg_data_scale", "32000");
  wCfg.set("hmrg_missing", "-1");
  wCfg.set("hmrg_map_scale", "100000");
  wCfg.set("hmrg_dxy_scale", "10000");
  wCfg.set("hmrg_radars", "KTLX, KFDR , KVNX");

  MemoryStreamBuffer buf;
  buf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf, gii, &wCfg));

  buf.seek(0);
  const int year = buf.readInt();
  BOOST_CHECK_EQUAL(year, 2025);

  auto readDT = HmrgLatLonGrids::readLatLonGrids(buf, year);
  BOOST_REQUIRE(readDT != nullptr);
  auto giiIn = std::dynamic_pointer_cast<LatLonGrid>(readDT);
  BOOST_REQUIRE(giiIn != nullptr);

  BOOST_CHECK_EQUAL(giiIn->getNumLats(), ny);
  BOOST_CHECK_EQUAL(giiIn->getNumLons(), nx);
  BOOST_CHECK_CLOSE(giiIn->getLocation().getLatitudeDeg(), 40.005, 0.0001);
  BOOST_CHECK_CLOSE(giiIn->getLocation().getLongitudeDeg(), -130.005, 0.0001);
  BOOST_CHECK(giiIn->getTime() == t);

  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgVarName-value"), "GaugeInflIndex");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgVarUnit-value"), "none");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgDataScale-value"), "32000");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgDataMissing-value"), "-1");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgMapScale-value"), "100000");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgDxyScale-value"), "10000");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgProjection-value"), "LL  ");
  BOOST_CHECK_EQUAL(getAttr(*giiIn, "hmrgRadars-value"), "KTLX,KFDR,KVNX");

  auto& dIn = giiIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_SMALL(dIn[0][0] - 0.0f, 1e-4f);
  BOOST_CHECK_CLOSE(dIn[0][1], 0.25f, 0.05f);
  BOOST_CHECK_CLOSE(dIn[0][2], -9990.0f / 32000.0f, 0.05f);
  BOOST_CHECK_CLOSE(dIn[0][3], 0.5f, 0.05f);
  BOOST_CHECK_EQUAL(dIn[1][0], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(dIn[2][3], 0.999f, 0.05f);

  // --- QPE via gzip file encodeDataType / createDataType ---
  TempFileGuard tmp{ "/tmp/rtest_hmrg_qpe_2d.gz" };
  auto qpe  = LatLonGrid::Create("TestQPE", "mm", LLH(36.0, -98.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  auto& qd  = qpe->getFloat2D(Constants::PrimaryDataName)->ref();
  qd[0][0]  = 12.5f;
  qd[0][1]  = static_cast<float>(Constants::MissingData);
  qd[1][0]  = 0.0f;
  qd[1][1]  = 45.2f;

  IOConfig gzCfg;
  gzCfg.set("filename", tmp.path);
  gzCfg.set("directfile", "true");
  gzCfg.set("hmrg_var_name", "QPE_TEST");
  gzCfg.set("hmrg_data_scale", "10");
  gzCfg.set("hmrg_missing", "-999");

  BOOST_REQUIRE(io.encodeDataType(qpe, gzCfg));

  IOConfig rCfg;
  rCfg.setParams(tmp.path);
  auto qpeInDT = io.createDataType(rCfg);
  BOOST_REQUIRE(qpeInDT != nullptr);
  auto qpeIn = std::dynamic_pointer_cast<LatLonGrid>(qpeInDT);
  BOOST_REQUIRE(qpeIn != nullptr);

  auto& qdIn = qpeIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(qdIn[0][0], 12.5f, 0.1f);
  BOOST_CHECK_EQUAL(qdIn[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_SMALL(qdIn[1][0], 1e-4f);
  BOOST_CHECK_CLOSE(qdIn[1][1], 45.2f, 0.1f);
  BOOST_CHECK_EQUAL(getAttr(*qpeIn, "hmrgDataMissing-value"), "-999");
  BOOST_CHECK_EQUAL(getAttr(*qpeIn, "hmrgDataScale-value"), "10");
}

BOOST_AUTO_TEST_CASE(LATLON_3D_ROUNDTRIP)
{
  IOHmrg io;

  io.initialize();

  const size_t ny = 2;
  const size_t nx = 3;
  const size_t nz = 3;
  const Time t(2025, 7, 4, 18, 0, 5, 0.0);

  auto g3 = LatLonHeightGrid::Create("Test3DVar", "dBZ", LLH(35.5, -97.5, 0.5), t, 0.01f, 0.01f, ny, nx, nz);
  g3->setLayerValue(0, 500);
  g3->setLayerValue(1, 1000);
  g3->setLayerValue(2, 2000);

  auto& d = g3->getFloat3D(Constants::PrimaryDataName)->ref();
  for (size_t z = 0; z < nz; ++z) {
    for (size_t j = 0; j < ny; ++j) {
      for (size_t i = 0; i < nx; ++i) {
        d[z][j][i] = static_cast<float>(z * 10 + j * 3 + i) + 0.5f;
      }
    }
  }
  d[1][0][2] = static_cast<float>(Constants::MissingData);

  IOConfig wCfg;
  wCfg.set("hmrg_var_name", "TEST3D");
  wCfg.set("hmrg_var_unit", "dBZ");
  wCfg.set("hmrg_data_scale", "10");
  wCfg.set("hmrg_missing", "-99");
  wCfg.set("hmrg_z_scale", "1");

  MemoryStreamBuffer buf;
  buf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf, g3, &wCfg));

  buf.seek(0);
  const int year = buf.readInt();
  auto inDT      = HmrgLatLonGrids::readLatLonGrids(buf, year);
  BOOST_REQUIRE(inDT != nullptr);
  auto g3In = std::dynamic_pointer_cast<LatLonHeightGrid>(inDT);
  BOOST_REQUIRE(g3In != nullptr);

  BOOST_CHECK_EQUAL(g3In->getNumLayers(), nz);
  BOOST_CHECK_EQUAL(g3In->getLayerValue(0), 500);
  BOOST_CHECK_EQUAL(g3In->getLayerValue(1), 1000);
  BOOST_CHECK_EQUAL(g3In->getLayerValue(2), 2000);
  BOOST_CHECK_EQUAL(getAttr(*g3In, "hmrgZScale-value"), "1");

  auto& dIn = g3In->getFloat3D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_EQUAL(dIn[1][0][2], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(dIn[0][0][0], 0.5f, 0.1f);
  BOOST_CHECK_CLOSE(dIn[2][1][2], 25.5f, 0.1f);
}

BOOST_AUTO_TEST_CASE(RADIALSET_POLAR_ROUNDTRIP_NYQUIST_AND_VOLNUM)
{
  IOHmrg io;

  io.initialize();

  const size_t nRadials = 4;
  const size_t nGates   = 5;
  const Time t(2025, 5, 20, 21, 15, 30, 0.0);
  const LLH radarLoc(35.3331, -97.2778, 0.370);

  auto rs = RadialSet::Create("TestPolar", "dBZ", radarLoc, t, 0.5f, 250.0f, 250.0f, nRadials, nGates);
  rs->setRadarName("KTLX");
  rs->setVCP(212);
  rs->setGlobalNyquistVelocity(28.5f);

  auto& az = rs->getFloat1D(RadialSet::Azimuth)->ref();
  for (size_t i = 0; i < nRadials; ++i) {
    az[i] = 1.0f + static_cast<float>(i) * 1.0f;
  }
  auto& d = rs->getFloat2D(Constants::PrimaryDataName)->ref();
  for (size_t i = 0; i < nRadials; ++i) {
    for (size_t j = 0; j < nGates; ++j) {
      d[i][j] = static_cast<float>(i * 10 + j) + 0.5f;
    }
  }
  d[2][3] = static_cast<float>(Constants::MissingData);

  // --- v2b mode (default: scaled Nyquist at bytes 45-48) ---
  IOConfig wCfg;
  wCfg.set("hmrg_var_name", "POLAR_Z");
  wCfg.set("hmrg_data_scale", "10");
  wCfg.set("hmrg_missing", "-99");
  wCfg.set("hmrg_tilt_number", "3");

  MemoryStreamBuffer buf;
  buf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(buf, rs, &wCfg));

  buf.seek(0);
  const std::string rname = buf.readString(4);
  BOOST_CHECK_EQUAL(rname, "KTLX");

  auto rsInDT = HmrgRadialSet::readRadialSet(buf, rname);
  BOOST_REQUIRE(rsInDT != nullptr);
  auto rsIn = std::dynamic_pointer_cast<RadialSet>(rsInDT);
  BOOST_REQUIRE(rsIn != nullptr);

  BOOST_CHECK_EQUAL(rsIn->getRadarName(), "KTLX");
  BOOST_CHECK_EQUAL(rsIn->getVCP(), 212);
  BOOST_CHECK_CLOSE(rsIn->getGlobalNyquistVelocity(), 28.5f, 0.05f);
  BOOST_CHECK_EQUAL(getAttr(*rsIn, "tiltNumber-value"), "3");
  BOOST_CHECK_EQUAL(getAttr(*rsIn, "hmrgPolarField45-value"), "2850");
  BOOST_CHECK_EQUAL(getAttr(*rsIn, "hmrgHeaderScale-value"), "100");
  BOOST_CHECK_CLOSE(rsIn->getElevationDegs(), 0.5f, 0.05f);
  BOOST_CHECK_CLOSE(rsIn->getDistanceToFirstGateM(), 250.0f, 0.05f);
  BOOST_CHECK_CLOSE(rsIn->getGateWidthKMs(), 0.25f, 0.05f);
  BOOST_CHECK(rsIn->getTime() == t);

  auto& azIn = rsIn->getFloat1D(RadialSet::Azimuth)->ref();
  BOOST_CHECK_CLOSE(azIn[0], 1.0f, 0.05f);
  BOOST_CHECK_CLOSE(azIn[3], 4.0f, 0.05f);

  auto& dIn = rsIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(dIn[0][0], 0.5f, 0.1f);
  BOOST_CHECK_CLOSE(dIn[3][4], 34.5f, 0.1f);
  BOOST_CHECK_EQUAL(dIn[2][3], static_cast<float>(Constants::MissingData));

  // --- v2a mode (unscaled volnum at bytes 45-48) ---
  IOConfig vCfg;
  vCfg.set("hmrg_var_name", "POLAR_Z");
  vCfg.set("hmrg_data_scale", "10");
  vCfg.set("hmrg_missing", "-99");
  vCfg.set("hmrg_polar_field45_mode", "volnum");
  vCfg.set("hmrg_volnum", "7");
  vCfg.set("hmrg_tilt_number", "2");

  MemoryStreamBuffer bufVol;
  bufVol.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(bufVol, rs, &vCfg));

  bufVol.seek(0);
  const std::string rnameVol = bufVol.readString(4);
  auto rsVolDT               = HmrgRadialSet::readRadialSet(bufVol, rnameVol);
  BOOST_REQUIRE(rsVolDT != nullptr);
  auto rsVol = std::dynamic_pointer_cast<RadialSet>(rsVolDT);
  BOOST_REQUIRE(rsVol != nullptr);

  BOOST_CHECK_EQUAL(getAttr(*rsVol, "hmrgPolarField45-value"), "7");
  BOOST_CHECK_EQUAL(getAttr(*rsVol, "tiltNumber-value"), "2");
}

BOOST_AUTO_TEST_CASE(LLHGRIDN2D_ROUNDTRIP)
{
  IOHmrg io;

  io.initialize();

  const size_t ny = 2;
  const size_t nx = 3;
  const size_t nz = 2;
  const Time t(2025, 8, 10, 6, 30, 0, 0.0);

  auto n2d = LLHGridN2D::Create("TestN2D", "dBZ", t, LLH(35.0, -97.0, 0.5), 0.01f, 0.01f, ny, nx, nz);
  n2d->setLayerValue(0, 500);
  n2d->setLayerValue(1, 1500);

  auto l0 = n2d->get(0);
  auto l1 = n2d->get(1);
  BOOST_REQUIRE(l0 != nullptr);
  BOOST_REQUIRE(l1 != nullptr);
  auto& d0 = l0->getFloat2D(Constants::PrimaryDataName)->ref();
  auto& d1 = l1->getFloat2D(Constants::PrimaryDataName)->ref();

  d0[0][0] = 10.5f;
  d0[0][1] = static_cast<float>(Constants::MissingData);
  d0[0][2] = 12.0f;
  d0[1][0] = 20.0f;
  d0[1][1] = 21.5f;
  d0[1][2] = 22.0f;

  d1[0][0] = 30.0f;
  d1[0][1] = 31.0f;
  d1[0][2] = 32.5f;
  d1[1][0] = 40.0f;
  d1[1][1] = static_cast<float>(Constants::MissingData);
  d1[1][2] = 42.0f;

  TempFileGuard tmp{ "/tmp/rtest_hmrg_n2d.hmrg.gz" };
  IOConfig wCfg;
  wCfg.set("filename", tmp.path);
  wCfg.set("directfile", "true");
  wCfg.set("hmrg_var_name", "TEST_N2D");
  wCfg.set("hmrg_data_scale", "10");
  wCfg.set("hmrg_missing", "-99");

  BOOST_REQUIRE(io.encodeDataType(n2d, wCfg));

  IOConfig rCfg;
  rCfg.setParams(tmp.path);
  auto inDT = io.createDataType(rCfg);
  BOOST_REQUIRE(inDT != nullptr);
  auto in3D = std::dynamic_pointer_cast<LatLonHeightGrid>(inDT);
  BOOST_REQUIRE(in3D != nullptr);

  BOOST_CHECK_EQUAL(in3D->getNumLayers(), nz);
  BOOST_CHECK_EQUAL(in3D->getLayerValue(0), 500);
  BOOST_CHECK_EQUAL(in3D->getLayerValue(1), 1500);

  auto& dIn = in3D->getFloat3D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(dIn[0][0][0], 10.5f, 0.1f);
  BOOST_CHECK_EQUAL(dIn[0][0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(dIn[0][1][2], 22.0f, 0.1f);
  BOOST_CHECK_CLOSE(dIn[1][0][2], 32.5f, 0.1f);
  BOOST_CHECK_EQUAL(dIn[1][1][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(dIn[1][1][2], 42.0f, 0.1f);
}

BOOST_AUTO_TEST_CASE(BUFFER_IO_GZIP_AND_RAW)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 9, 1, 14, 0, 15, 0.0);
  auto g = LatLonGrid::Create("BufTest2D", "mm", LLH(37.0, -99.0, 0.0), t, 0.01f, 0.01f, 2, 3);
  auto& d = g->getFloat2D(Constants::PrimaryDataName)->ref();
  d[0][0] = 1.5f;
  d[0][1] = 2.5f;
  d[0][2] = static_cast<float>(Constants::MissingData);
  d[1][0] = 3.5f;
  d[1][1] = 4.5f;
  d[1][2] = 5.5f;

  // 1. Gzipped Cart 2D buffer round-trip
  IOConfig gzCfg;
  gzCfg.set("hmrg_var_name", "BUF_QPE");
  gzCfg.set("hmrg_data_scale", "10");
  gzCfg.set("hmrg_missing", "-999");

  std::vector<char> gzBuf;
  BOOST_REQUIRE_GT(io.encodeDataTypeBuffer(g, gzBuf, gzCfg), 0u);
  BOOST_REQUIRE_GE(gzBuf.size(), 2u);
  BOOST_CHECK_EQUAL(static_cast<unsigned char>(gzBuf[0]), 0x1fu);
  BOOST_CHECK_EQUAL(static_cast<unsigned char>(gzBuf[1]), 0x8bu);

  auto gGzIn = std::dynamic_pointer_cast<LatLonGrid>(io.createDataTypeFromBuffer(gzBuf));
  BOOST_REQUIRE(gGzIn != nullptr);
  auto& dg = gGzIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(dg[0][0], 1.5f, 0.1f);
  BOOST_CHECK_EQUAL(dg[0][2], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(dg[1][2], 5.5f, 0.1f);

  // 2. Uncompressed Cart 2D buffer round-trip (non-destructive to caller's buffer)
  IOConfig rawCfg = gzCfg;
  rawCfg.set("hmrg_uncompressed", "true");

  std::vector<char> rawBuf;
  BOOST_REQUIRE_GT(io.encodeDataTypeBuffer(g, rawBuf, rawCfg), 0u);
  const size_t rawSize = rawBuf.size();
  BOOST_CHECK(static_cast<unsigned char>(rawBuf[0]) != 0x1f || static_cast<unsigned char>(rawBuf[1]) != 0x8b);

  auto gRawIn = std::dynamic_pointer_cast<LatLonGrid>(io.createDataTypeFromBuffer(rawBuf));
  BOOST_REQUIRE(gRawIn != nullptr);
  BOOST_CHECK_EQUAL(rawBuf.size(), rawSize);
  auto& dr = gRawIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(dr[0][1], 2.5f, 0.1f);
  BOOST_CHECK_CLOSE(dr[1][0], 3.5f, 0.1f);

  // 3. Gzipped Polar RadialSet buffer round-trip
  auto rs = RadialSet::Create("BufPolar", "dBZ", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 3, 4);
  rs->setRadarName("KTLX");
  rs->setVCP(212);
  rs->setGlobalNyquistVelocity(25.0f);
  auto& az = rs->getFloat1D(RadialSet::Azimuth)->ref();
  az[0] = 0.0f;
  az[1] = 1.0f;
  az[2] = 2.0f;
  auto& rd = rs->getFloat2D(Constants::PrimaryDataName)->ref();
  for (size_t i = 0; i < 3; ++i) {
    for (size_t j = 0; j < 4; ++j) {
      rd[i][j] = static_cast<float>(i * 4 + j) * 0.5f;
    }
  }

  IOConfig pCfg;
  pCfg.set("hmrg_var_name", "BUF_POLAR");
  pCfg.set("hmrg_data_scale", "10");
  pCfg.set("hmrg_missing", "-99");

  std::vector<char> pBuf;
  BOOST_REQUIRE_GT(io.encodeDataTypeBuffer(rs, pBuf, pCfg), 0u);
  BOOST_REQUIRE_GE(pBuf.size(), 2u);
  BOOST_CHECK_EQUAL(static_cast<unsigned char>(pBuf[0]), 0x1fu);
  BOOST_CHECK_EQUAL(static_cast<unsigned char>(pBuf[1]), 0x8bu);

  auto rsIn = std::dynamic_pointer_cast<RadialSet>(io.createDataTypeFromBuffer(pBuf));
  BOOST_REQUIRE(rsIn != nullptr);
  BOOST_CHECK_EQUAL(rsIn->getRadarName(), "KTLX");
  BOOST_CHECK_CLOSE(rsIn->getFloat2D(Constants::PrimaryDataName)->ref()[2][3], 5.5f, 0.1f);
}

BOOST_AUTO_TEST_CASE(HARDENING_EDGE_CASES_AND_VALIDATION)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 10, 1, 0, 0, 0, 0.0);

  // 1. hmrg_keep_raw_name=true preserves "CREF" instead of renaming to MergedReflectivityQCComposite
  auto cref = LatLonGrid::Create("CREF", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  cref->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 30.0f;
  cref->getFloat2D(Constants::PrimaryDataName)->ref()[0][1] = 31.0f;
  cref->getFloat2D(Constants::PrimaryDataName)->ref()[1][0] = 32.0f;
  cref->getFloat2D(Constants::PrimaryDataName)->ref()[1][1] = 33.0f;

  IOConfig wCfg;
  wCfg.set("hmrg_var_name", "CREF");
  wCfg.set("hmrg_var_unit", "dBZ");
  wCfg.set("hmrg_data_scale", "10");
  wCfg.set("hmrg_missing", "-99");

  MemoryStreamBuffer crefBuf;
  crefBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(crefBuf, cref, &wCfg));

  crefBuf.seek(0);
  IOConfig rawNameCfg;
  rawNameCfg.set("hmrg_keep_raw_name", "true");
  auto crefRaw = io.createDataTypeFromStream(crefBuf, rawNameCfg, "<cref raw>");
  BOOST_REQUIRE(crefRaw != nullptr);
  BOOST_CHECK_EQUAL(crefRaw->getTypeName(), "CREF");

  crefBuf.seek(0);
  IOConfig w2NameCfg;
  auto crefW2 = io.createDataTypeFromStream(crefBuf, w2NameCfg, "<cref w2>");
  BOOST_REQUIRE(crefW2 != nullptr);
  BOOST_CHECK_EQUAL(crefW2->getTypeName(), "MergedReflectivityQCComposite");

  // 2. 3-char space-padded polar radar name "KTL " trims to "KTL"
  auto rs3 = RadialSet::Create("Test3", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f, 2, 2);
  rs3->setRadarName("KTL ");
  rs3->setVCP(212);
  rs3->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  rs3->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  rs3->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 10.0f;
  rs3->getFloat2D(Constants::PrimaryDataName)->ref()[0][1] = 11.0f;
  rs3->getFloat2D(Constants::PrimaryDataName)->ref()[1][0] = 12.0f;
  rs3->getFloat2D(Constants::PrimaryDataName)->ref()[1][1] = 13.0f;

  IOConfig pCfg;
  pCfg.set("hmrg_var_name", "POLAR3");
  pCfg.set("hmrg_data_scale", "10");
  pCfg.set("hmrg_missing", "-99");

  std::vector<char> p3Buf;
  BOOST_REQUIRE_GT(io.encodeDataTypeBuffer(rs3, p3Buf, pCfg), 0u);
  auto rs3In = std::dynamic_pointer_cast<RadialSet>(io.createDataTypeFromBuffer(p3Buf));
  BOOST_REQUIRE(rs3In != nullptr);
  BOOST_CHECK_EQUAL(rs3In->getRadarName(), "KTL");

  // 3. Reject invalid polar headers on read (lat=120, gateSpacing=0, azRes=0)
  auto makeBadPolar = [&](float lat, float gateSpacing, float azRes) {
      MemoryStreamBuffer b;
      b.setDataLittleEndian();
      b.writeString("KTLX", 4);
      b.writeInt(100);                 // headerScale
      b.writeScaledInt(300.0f, 100.0f);
      b.writeFloat(lat);
      b.writeFloat(-97.0f);
      b.writeTime(t);
      b.writeScaledInt(25.0f, 100.0f);
      b.writeInt(212);
      b.writeInt(1);
      b.writeScaledInt(0.5f, 100.0f);
      b.writeInt(2);                   // nRadials
      b.writeInt(2);                   // nGates
      b.writeScaledInt(0.0f, 100.0f);
      b.writeScaledInt(azRes, 100.0f);
      b.writeScaledInt(250.0f, 100.0f);
      b.writeScaledInt(gateSpacing, 100.0f);
      b.writeString("BAD", 20);
      b.writeString("dBZ", 6);
      b.writeInt(10);
      b.writeInt(-99);
      for (int i = 0; i < 8; ++i) { b.writeInt(0); }
      for (int i = 0; i < 4; ++i) { b.writeShort(0); }
      b.seek(0);
      return b;
    };

  auto badLat = makeBadPolar(120.0f, 250.0f, 1.0f);
  badLat.readString(4);
  BOOST_CHECK(HmrgRadialSet::readRadialSet(badLat, "KTLX") == nullptr);

  auto badGate = makeBadPolar(35.0f, 0.0f, 1.0f);
  badGate.readString(4);
  BOOST_CHECK(HmrgRadialSet::readRadialSet(badGate, "KTLX") == nullptr);

  auto badAz = makeBadPolar(35.0f, 250.0f, 0.0f);
  badAz.readString(4);
  BOOST_CHECK(HmrgRadialSet::readRadialSet(badAz, "KTLX") == nullptr);

  // 4. Reject invalid polar inputs on write (duplicate azimuths, zero gatewidth)
  auto dupAz = RadialSet::Create("DupAz", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f, 2, 2);
  dupAz->getFloat1D(RadialSet::Azimuth)->ref()[0] = 10.0f;
  dupAz->getFloat1D(RadialSet::Azimuth)->ref()[1] = 10.0f;
  MemoryStreamBuffer dummy;
  dummy.setDataLittleEndian();
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(dummy, dupAz, &pCfg));

  auto zeroGate = RadialSet::Create("ZeroGate", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 0.0f, 2, 2);
  zeroGate->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  zeroGate->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(dummy, zeroGate, &pCfg));

  // 5. Reject truncated gzip buffer cleanly
  std::vector<char> truncatedGz = p3Buf;
  truncatedGz.resize(truncatedGz.size() / 2);
  BOOST_CHECK(io.createDataTypeFromBuffer(truncatedGz) == nullptr);

  // 6. URLRecognizer matches HMRG product names with '-' / '+' and *.hmrg(.gz)
  BOOST_CHECK_EQUAL(URLRecognizer::recognize("/mrms/ETP-35.20220202.222000.gz").builder, "hmrg");
  BOOST_CHECK_EQUAL(URLRecognizer::recognize("/mrms/LCR_40+KFT.20220202.222000.gz").builder, "hmrg");
  BOOST_CHECK_EQUAL(URLRecognizer::recognize("/tmp/output.hmrg.gz").builder, "hmrg");
}

BOOST_AUTO_TEST_CASE(SENTINEL_OVERFLOW_AND_RANGE_FOLDED)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 1, 12, 0, 0, 0.0);

  // 1. EchoTop_18 (ETP18: scale=1000, missing=-1, noCoverage=-999 -> -999000 overflows int16_t)
  //    DataUnavailable must fall back to MissingData (-1000), NOT clamp to -32768 (-32.768 km).
  auto etp = LatLonGrid::Create("EchoTop_18", "km", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  auto& ed = etp->getFloat2D(Constants::PrimaryDataName)->ref();
  ed[0][0] = 12.345f;
  ed[0][1] = static_cast<float>(Constants::DataUnavailable);
  ed[1][0] = static_cast<float>(Constants::MissingData);
  ed[1][1] = 0.0f;

  MemoryStreamBuffer etpBuf;
  etpBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(etpBuf, etp));

  etpBuf.seek(0);
  const int etpYear = etpBuf.readInt();
  auto etpIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(etpBuf, etpYear));
  BOOST_REQUIRE(etpIn != nullptr);
  auto& edIn = etpIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(edIn[0][0], 12.345f, 0.02f);
  BOOST_CHECK_EQUAL(edIn[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_NE(edIn[0][1], -32.768f);
  BOOST_CHECK_EQUAL(edIn[1][0], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_SMALL(edIn[1][1], 1e-4f);

  // 2. dataMissingValue * dataScale overflowing int16_t must fail cleanly with 0 bytes written
  IOConfig badMissingCfg;
  badMissingCfg.set("hmrg_var_name", "BAD_MISS");
  badMissingCfg.set("hmrg_missing", "-999");
  badMissingCfg.set("hmrg_data_scale", "100");
  MemoryStreamBuffer emptyBuf;
  emptyBuf.setDataLittleEndian();
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(emptyBuf, etp, &badMissingCfg));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  // 3. RadialSet with Constants::RangeFolded must map to MissingData (NOT -3276.8)
  auto rs = RadialSet::Create("VelTest", "MetersPerSecond", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 2, 3);
  rs->setRadarName("KTLX");
  rs->setVCP(212);
  auto& az = rs->getFloat1D(RadialSet::Azimuth)->ref();
  az[0] = 0.0f;
  az[1] = 1.0f;
  auto& rd = rs->getFloat2D(Constants::PrimaryDataName)->ref();
  rd[0][0] = 15.5f;
  rd[0][1] = static_cast<float>(Constants::RangeFolded);
  rd[0][2] = -12.0f;
  rd[1][0] = static_cast<float>(Constants::MissingData);
  rd[1][1] = 0.0f;
  rd[1][2] = static_cast<float>(Constants::RangeFolded);

  IOConfig pCfg;
  pCfg.set("hmrg_var_name", "VEL_TEST");
  pCfg.set("hmrg_data_scale", "10");
  pCfg.set("hmrg_missing", "-99");

  MemoryStreamBuffer pBuf;
  pBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(pBuf, rs, &pCfg));

  pBuf.seek(0);
  const std::string rname = pBuf.readString(4);
  auto rsIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(pBuf, rname));
  BOOST_REQUIRE(rsIn != nullptr);
  auto& rdIn = rsIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(rdIn[0][0], 15.5f, 0.1f);
  BOOST_CHECK_EQUAL(rdIn[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(rdIn[0][2], -12.0f, 0.1f);
  BOOST_CHECK_EQUAL(rdIn[1][0], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_SMALL(rdIn[1][1], 1e-4f);
  BOOST_CHECK_EQUAL(rdIn[1][2], static_cast<float>(Constants::MissingData));

  // Polar missing overflow also fails cleanly with 0 bytes written
  MemoryStreamBuffer pEmpty;
  pEmpty.setDataLittleEndian();
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(pEmpty, rs, &badMissingCfg));
  BOOST_CHECK_EQUAL(pEmpty.getData()->size(), 0u);
}

BOOST_AUTO_TEST_CASE(SPARSE_GRIDS_AND_MISSING_PRIMARY)
{
  struct UnsparseGuard {
    bool prev;
    explicit UnsparseGuard(bool next) : prev(IOConfig::getGlobalDoUnsparse())
    {
      IOConfig::setGlobalDoUnsparse(next);
    }
    ~UnsparseGuard()
    {
      IOConfig::setGlobalDoUnsparse(prev);
    }
  };

  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 2, 12, 0, 0, 0.0);
  IOConfig forceSparseCfg;
  forceSparseCfg.setSparseMode(IOConfig::SparseMode::Force);

  UnsparseGuard guard(false);

  // 1. Sparse 2D LatLonGrid
  auto g2 = LatLonGrid::Create("Sparse2DTest", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 3, 4);
  auto& d2 = g2->getFloat2D(Constants::PrimaryDataName)->ref();
  for (size_t j = 0; j < 3; ++j) {
    for (size_t i = 0; i < 4; ++i) {
      d2[j][i] = static_cast<float>(Constants::MissingData);
    }
  }
  d2[0][1] = 25.5f;
  d2[2][3] = 40.0f;
  g2->preWrite(forceSparseCfg);
  BOOST_REQUIRE_EQUAL(g2->getDataType(), "SparseLatLonGrid");

  IOConfig w2Cfg;
  w2Cfg.set("hmrg_var_name", "SP2D");
  w2Cfg.set("hmrg_data_scale", "10");
  w2Cfg.set("hmrg_missing", "-99");

  MemoryStreamBuffer buf2;
  buf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf2, g2, &w2Cfg));
  buf2.seek(0);
  auto g2In = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(buf2, buf2.readInt()));
  BOOST_REQUIRE(g2In != nullptr);
  auto& d2In = g2In->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_EQUAL(d2In[0][0], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(d2In[0][1], 25.5f, 0.1f);
  BOOST_CHECK_CLOSE(d2In[2][3], 40.0f, 0.1f);
  BOOST_CHECK_EQUAL(d2In[1][2], static_cast<float>(Constants::MissingData));

  // 2. Sparse 3D LatLonHeightGrid
  auto g3 = LatLonHeightGrid::Create("Sparse3DTest", "dBZ", LLH(35.0, -97.0, 0.5), t, 0.01f, 0.01f, 2, 3, 2);
  g3->setLayerValue(0, 500);
  g3->setLayerValue(1, 1000);
  auto& d3 = g3->getFloat3D(Constants::PrimaryDataName)->ref();
  for (size_t z = 0; z < 2; ++z) {
    for (size_t j = 0; j < 2; ++j) {
      for (size_t i = 0; i < 3; ++i) {
        d3[z][j][i] = static_cast<float>(Constants::MissingData);
      }
    }
  }
  d3[0][1][0] = 12.5f;
  d3[1][0][2] = 55.0f;
  g3->preWrite(forceSparseCfg);
  BOOST_REQUIRE_EQUAL(g3->getDataType(), "SparseLatLonHeightGrid");

  MemoryStreamBuffer buf3;
  buf3.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf3, g3, &w2Cfg));
  buf3.seek(0);
  auto g3In = std::dynamic_pointer_cast<LatLonHeightGrid>(HmrgLatLonGrids::readLatLonGrids(buf3, buf3.readInt()));
  BOOST_REQUIRE(g3In != nullptr);
  auto& d3In = g3In->getFloat3D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(d3In[0][1][0], 12.5f, 0.1f);
  BOOST_CHECK_CLOSE(d3In[1][0][2], 55.0f, 0.1f);
  BOOST_CHECK_EQUAL(d3In[0][0][0], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(d3In[1][1][1], static_cast<float>(Constants::MissingData));

  // 3. Sparse RadialSet
  auto rs = RadialSet::Create("SparsePolar", "dBZ", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 3, 4);
  rs->setRadarName("KTLX");
  rs->setVCP(212);
  rs->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  rs->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  rs->getFloat1D(RadialSet::Azimuth)->ref()[2] = 2.0f;
  auto& rd = rs->getFloat2D(Constants::PrimaryDataName)->ref();
  for (size_t i = 0; i < 3; ++i) {
    for (size_t j = 0; j < 4; ++j) {
      rd[i][j] = static_cast<float>(Constants::MissingData);
    }
  }
  rd[1][2] = 33.5f;
  rs->preWrite(forceSparseCfg);
  BOOST_REQUIRE_EQUAL(rs->getDataType(), "SparseRadialSet");

  MemoryStreamBuffer bufP;
  bufP.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(bufP, rs, &w2Cfg));
  bufP.seek(0);
  const std::string rn = bufP.readString(4);
  auto rsIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(bufP, rn));
  BOOST_REQUIRE(rsIn != nullptr);
  auto& rdIn = rsIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(rdIn[1][2], 33.5f, 0.1f);
  BOOST_CHECK_EQUAL(rdIn[0][0], static_cast<float>(Constants::MissingData));

  // 4. Grid with missing primary array must fail cleanly with 0 bytes written
  auto broken = LatLonGrid::Create("Broken2D", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  broken->deleteArrayName(Constants::PrimaryDataName);
  MemoryStreamBuffer emptyBuf;
  emptyBuf.setDataLittleEndian();
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(emptyBuf, broken, &w2Cfg));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);
}

BOOST_AUTO_TEST_CASE(METADATA_PRECEDENCE_ROUNDTRIP)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 3, 12, 0, 0, 0.0);
  auto cref = LatLonGrid::Create("CREF", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  auto& d   = cref->getFloat2D(Constants::PrimaryDataName)->ref();
  d[0][0]   = 25.25f;
  d[0][1]   = 30.75f;
  d[1][0]   = static_cast<float>(Constants::MissingData);
  d[1][1]   = 40.12f;

  // Write CREF with NON-default scale=100 (table default is 10)
  IOConfig wCfg;
  wCfg.set("hmrg_var_name", "CREF");
  wCfg.set("hmrg_var_unit", "dBZ");
  wCfg.set("hmrg_data_scale", "100");
  wCfg.set("hmrg_missing", "-99");

  MemoryStreamBuffer buf1;
  buf1.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf1, cref, &wCfg));

  // Read back (renamed to MergedReflectivityQCComposite, preserving hmrgDataScale=100)
  buf1.seek(0);
  auto g1 = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(buf1, buf1.readInt()));
  BOOST_REQUIRE(g1 != nullptr);
  BOOST_CHECK_EQUAL(g1->getTypeName(), "MergedReflectivityQCComposite");
  BOOST_CHECK_EQUAL(getAttr(*g1, "hmrgDataScale-value"), "100");

  // Re-write WITHOUT IOConfig overrides: preserved hmrgDataScale=100 must NOT be clobbered to 10
  MemoryStreamBuffer buf2;
  buf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf2, g1));

  buf2.seek(0);
  auto g2 = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(buf2, buf2.readInt()));
  BOOST_REQUIRE(g2 != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*g2, "hmrgDataScale-value"), "100");
  BOOST_CHECK_EQUAL(getAttr(*g2, "hmrgVarName-value"), "CREF");
  BOOST_CHECK_CLOSE(g2->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 25.25f, 0.05f);
  BOOST_CHECK_EQUAL(g2->getFloat2D(Constants::PrimaryDataName)->ref()[1][0], static_cast<float>(Constants::MissingData));
}

BOOST_AUTO_TEST_CASE(PRECISION_PADDING_FRACTIONAL_HEIGHTS_AND_VALIDATION)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 4, 12, 0, 0, 0.0);

  // 1. map_scale=100000 at nw_lon=-179.995 round-trips without float 1-ULP drift
  const LLH nwExact(55.005, -179.995, 0.0);
  auto hiRes = LatLonGrid::Create("HiResLon", "dBZ", nwExact, t, 0.01f, 0.01f, 2, 2);
  auto& hd   = hiRes->getFloat2D(Constants::PrimaryDataName)->ref();
  hd[0][0]   = 1.0f;
  hd[0][1]   = 2.0f;
  hd[1][0]   = 3.0f;
  hd[1][1]   = 4.0f;

  IOConfig hiCfg;
  hiCfg.set("hmrg_var_name", "HIRES");
  hiCfg.set("hmrg_map_scale", "100000");
  hiCfg.set("hmrg_dxy_scale", "100000");
  hiCfg.set("hmrg_data_scale", "10");
  hiCfg.set("hmrg_missing", "-99");

  MemoryStreamBuffer hiBuf;
  hiBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(hiBuf, hiRes, &hiCfg));

  hiBuf.seek(0);
  // Verify exact wire integers for cell-center NW corner at map_scale=100000
  // (NW edge -179.995 + 0.005 = -179.990 -> -17999000; 55.005 - 0.005 = 55.000 -> 5500000)
  hiBuf.seek(14 * sizeof(int)); // skip 6 time ints + nx,ny,nz + proj(4B) + map_scale + trulat1/2/lon
  BOOST_CHECK_EQUAL(hiBuf.readInt(), -17999000);
  BOOST_CHECK_EQUAL(hiBuf.readInt(), 5500000);

  hiBuf.seek(0);
  auto hiIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(hiBuf, hiBuf.readInt()));
  BOOST_REQUIRE(hiIn != nullptr);
  // LLH stores AngleDegs as float, so compare against float-stored nwExact
  BOOST_CHECK_SMALL(hiIn->getLocation().getLongitudeDeg() - nwExact.getLongitudeDeg(), 1e-6);
  BOOST_CHECK_SMALL(hiIn->getLocation().getLatitudeDeg() - nwExact.getLatitudeDeg(), 1e-6);

  // 2. Space-padded varname/varunit ("CREF                " / "dBZ   ") matches ProductInfo
  MemoryStreamBuffer padBuf;
  padBuf.setDataLittleEndian();
  padBuf.writeTime(t);
  padBuf.writeInt(2); // nx
  padBuf.writeInt(1); // ny
  padBuf.writeInt(1); // nz
  padBuf.writeString("LL  ", 4);
  padBuf.writeInt(1000);
  padBuf.writeScaledInt(30.0, 1000.0);
  padBuf.writeScaledInt(60.0, 1000.0);
  padBuf.writeScaledInt(-97.0, 1000.0);
  padBuf.writeScaledInt(-97.0, 1000.0);
  padBuf.writeScaledInt(35.0, 1000.0);
  padBuf.writeInt(1000);
  padBuf.writeInt(1000); // dx*dxy_scale
  padBuf.writeInt(1000); // dy*dxy_scale
  padBuf.writeInt(100000);
  padBuf.writeInt(0); // zhgt[0]
  padBuf.writeInt(1); // z_scale
  for (int i = 0; i < 10; ++i) { padBuf.writeInt(0); }
  padBuf.writeString("CREF                ", 20);
  padBuf.writeString("dBZ   ", 6);
  padBuf.writeInt(10);    // dataScale
  padBuf.writeInt(-99);   // dataMissing
  padBuf.writeInt(0);     // numRadars
  padBuf.writeShort(-9990);
  padBuf.writeShort(250);

  padBuf.seek(0);
  auto padIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(padBuf, padBuf.readInt()));
  BOOST_REQUIRE(padIn != nullptr);
  BOOST_CHECK_EQUAL(padIn->getTypeName(), "MergedReflectivityQCComposite");
  BOOST_CHECK_EQUAL(getAttr(*padIn, "hmrgVarName-value"), "CREF");
  BOOST_CHECK_EQUAL(getAttr(*padIn, "hmrgVarUnit-value"), "dBZ");
  BOOST_CHECK_EQUAL(padIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][0],
    static_cast<float>(Constants::DataUnavailable));
  BOOST_CHECK_CLOSE(padIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][1], 25.0f, 0.1f);

  // 3. Fractional 3D heights via Float1D("Height") at z_scale=100
  auto f3 = LatLonHeightGrid::Create("TiltTest", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 2, 2, 3);
  auto hArr = f3->getFloat1D("Height");
  BOOST_REQUIRE(hArr != nullptr);
  hArr->ref()[0] = 0.5f;
  hArr->ref()[1] = 1.25f;
  hArr->ref()[2] = 2.75f;
  auto& f3d = f3->getFloat3D(Constants::PrimaryDataName)->ref();
  for (size_t z = 0; z < 3; ++z) {
    for (size_t j = 0; j < 2; ++j) {
      for (size_t i = 0; i < 2; ++i) {
        f3d[z][j][i] = static_cast<float>(z) + 0.5f;
      }
    }
  }

  IOConfig f3Cfg;
  f3Cfg.set("hmrg_var_name", "TILTS");
  f3Cfg.set("hmrg_data_scale", "10");
  f3Cfg.set("hmrg_missing", "-99");
  f3Cfg.set("hmrg_z_scale", "100");

  MemoryStreamBuffer f3Buf;
  f3Buf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(f3Buf, f3, &f3Cfg));

  f3Buf.seek(0);
  auto f3In = std::dynamic_pointer_cast<LatLonHeightGrid>(HmrgLatLonGrids::readLatLonGrids(f3Buf, f3Buf.readInt()));
  BOOST_REQUIRE(f3In != nullptr);
  auto hIn = f3In->getFloat1D("Height");
  BOOST_REQUIRE(hIn != nullptr);
  BOOST_CHECK_CLOSE(hIn->ref()[0], 0.5f, 0.01f);
  BOOST_CHECK_CLOSE(hIn->ref()[1], 1.25f, 0.01f);
  BOOST_CHECK_CLOSE(hIn->ref()[2], 2.75f, 0.01f);

  // 4. Invalid timestamps rejected on both Cart and Polar reads
  MemoryStreamBuffer badCartTime;
  badCartTime.setDataLittleEndian();
  badCartTime.writeInt(2025);
  badCartTime.writeInt(13); // invalid month
  badCartTime.writeInt(1);
  badCartTime.writeInt(0);
  badCartTime.writeInt(0);
  badCartTime.writeInt(0);
  badCartTime.seek(0);
  IOConfig cfg;
  BOOST_CHECK(io.createDataTypeFromStream(badCartTime, cfg, "<bad cart time>") == nullptr);

  MemoryStreamBuffer badPolarTime;
  badPolarTime.setDataLittleEndian();
  badPolarTime.writeString("KTLX", 4);
  badPolarTime.writeInt(100);
  badPolarTime.writeScaledInt(300.0, 100.0);
  badPolarTime.writeFloat(35.0f);
  badPolarTime.writeFloat(-97.0f);
  badPolarTime.writeInt(9999); // invalid year
  badPolarTime.writeInt(1);
  badPolarTime.writeInt(1);
  badPolarTime.writeInt(0);
  badPolarTime.writeInt(0);
  badPolarTime.writeInt(0);
  badPolarTime.seek(0);
  BOOST_CHECK(io.createDataTypeFromStream(badPolarTime, cfg, "<bad polar time>") == nullptr);

  // 5. NaN azimuth rejected before writing any bytes
  auto nanAz = RadialSet::Create("NanAz", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f, 2, 2);
  nanAz->getFloat1D(RadialSet::Azimuth)->ref()[0] = std::numeric_limits<float>::quiet_NaN();
  nanAz->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  MemoryStreamBuffer nanBuf;
  nanBuf.setDataLittleEndian();
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(nanBuf, nanAz));
  BOOST_CHECK_EQUAL(nanBuf.getData()->size(), 0u);

  // 6. writeScaledInt throws std::out_of_range on NaN and int overflow
  MemoryStreamBuffer scaledBuf;
  scaledBuf.setDataLittleEndian();
  BOOST_CHECK_THROW(scaledBuf.writeScaledInt(std::numeric_limits<double>::quiet_NaN(), 100.0), std::out_of_range);
  BOOST_CHECK_THROW(scaledBuf.writeScaledInt(1e12, 1000.0), std::out_of_range);
}

BOOST_AUTO_TEST_CASE(DATA_UNAVAILABLE_ROUNDTRIP_AND_OVERRIDE_GUARD)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 5, 12, 0, 0, 0.0);

  // 1. 3D mosaicked_refl (varUnit="dbz" != w2Unit="dBZ") preserves DataUnavailable across read -> write -> read
  auto m3 = LatLonHeightGrid::Create("MergedReflectivityQC", "dBZ", LLH(35.0, -97.0, 0.5), t, 0.01f, 0.01f, 2, 2, 2);
  m3->setLayerValue(0, 500);
  m3->setLayerValue(1, 1000);
  auto& md = m3->getFloat3D(Constants::PrimaryDataName)->ref();
  md[0][0][0] = 20.5f;
  md[0][0][1] = static_cast<float>(Constants::MissingData);
  md[0][1][0] = static_cast<float>(Constants::DataUnavailable);
  md[0][1][1] = 35.0f;
  md[1][0][0] = static_cast<float>(Constants::DataUnavailable);
  md[1][0][1] = 10.0f;
  md[1][1][0] = 0.0f;
  md[1][1][1] = static_cast<float>(Constants::MissingData);

  MemoryStreamBuffer mBuf1;
  mBuf1.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(mBuf1, m3));

  mBuf1.seek(0);
  auto mIn1 = std::dynamic_pointer_cast<LatLonHeightGrid>(HmrgLatLonGrids::readLatLonGrids(mBuf1, mBuf1.readInt()));
  BOOST_REQUIRE(mIn1 != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*mIn1, "hmrgVarName-value"), "mosaicked_refl");
  BOOST_CHECK_EQUAL(getAttr(*mIn1, "hmrgVarUnit-value"), "dbz");
  BOOST_CHECK_EQUAL(getAttr(*mIn1, "hmrgDataNoCoverage-value"), "-999");

  MemoryStreamBuffer mBuf2;
  mBuf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(mBuf2, mIn1));

  mBuf2.seek(0);
  auto mIn2 = std::dynamic_pointer_cast<LatLonHeightGrid>(HmrgLatLonGrids::readLatLonGrids(mBuf2, mBuf2.readInt()));
  BOOST_REQUIRE(mIn2 != nullptr);
  auto& md2 = mIn2->getFloat3D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(md2[0][0][0], 20.5f, 0.1f);
  BOOST_CHECK_EQUAL(md2[0][0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(md2[0][1][0], static_cast<float>(Constants::DataUnavailable));
  BOOST_CHECK_EQUAL(md2[1][0][0], static_cast<float>(Constants::DataUnavailable));
  BOOST_CHECK_EQUAL(md2[1][1][1], static_cast<float>(Constants::MissingData));

  // 2. CREF read with hmrg_keep_raw_name=true preserves DataUnavailable on round-trip
  auto cref = LatLonGrid::Create("CREF", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 1, 3);
  auto& cd  = cref->getFloat2D(Constants::PrimaryDataName)->ref();
  cd[0][0]  = 40.0f;
  cd[0][1]  = static_cast<float>(Constants::MissingData);
  cd[0][2]  = static_cast<float>(Constants::DataUnavailable);

  MemoryStreamBuffer cBuf1;
  cBuf1.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(cBuf1, cref));

  cBuf1.seek(0);
  IOConfig rawCfg;
  rawCfg.set("hmrg_keep_raw_name", "true");
  auto cIn1 = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(cBuf1, cBuf1.readInt(), &rawCfg));
  BOOST_REQUIRE(cIn1 != nullptr);
  BOOST_CHECK_EQUAL(cIn1->getTypeName(), "CREF");
  BOOST_CHECK_EQUAL(getAttr(*cIn1, "hmrgDataNoCoverage-value"), "-999");

  MemoryStreamBuffer cBuf2;
  cBuf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(cBuf2, cIn1));

  cBuf2.seek(0);
  auto cIn2 = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(cBuf2, cBuf2.readInt()));
  BOOST_REQUIRE(cIn2 != nullptr);
  auto& cd2 = cIn2->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(cd2[0][0], 40.0f, 0.1f);
  BOOST_CHECK_EQUAL(cd2[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(cd2[0][2], static_cast<float>(Constants::DataUnavailable));

  // 3. Polar REFL (dBZ) preserves DataUnavailable on round-trip
  auto rs = RadialSet::Create("REFL", "dBZ", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 2, 3);
  rs->setRadarName("KTLX");
  rs->setVCP(212);
  rs->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  rs->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  auto& rd = rs->getFloat2D(Constants::PrimaryDataName)->ref();
  rd[0][0] = 25.0f;
  rd[0][1] = static_cast<float>(Constants::MissingData);
  rd[0][2] = static_cast<float>(Constants::DataUnavailable);
  rd[1][0] = static_cast<float>(Constants::DataUnavailable);
  rd[1][1] = 15.0f;
  rd[1][2] = static_cast<float>(Constants::MissingData);

  IOConfig pCfg;
  pCfg.set("hmrg_var_name", "REFL");
  pCfg.set("hmrg_var_unit", "dBZ");
  pCfg.set("hmrg_data_scale", "10");
  pCfg.set("hmrg_missing", "-99");
  pCfg.set("hmrg_no_coverage", "-999");

  MemoryStreamBuffer pBuf1;
  pBuf1.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(pBuf1, rs, &pCfg));

  pBuf1.seek(0);
  const std::string rn1 = pBuf1.readString(4);
  auto rsIn1 = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(pBuf1, rn1));
  BOOST_REQUIRE(rsIn1 != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*rsIn1, "hmrgDataNoCoverage-value"), "-999");

  MemoryStreamBuffer pBuf2;
  pBuf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(pBuf2, rsIn1));

  pBuf2.seek(0);
  const std::string rn2 = pBuf2.readString(4);
  auto rsIn2 = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(pBuf2, rn2));
  BOOST_REQUIRE(rsIn2 != nullptr);
  auto& rd2 = rsIn2->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(rd2[0][0], 25.0f, 0.1f);
  BOOST_CHECK_EQUAL(rd2[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(rd2[0][2], static_cast<float>(Constants::DataUnavailable));
  BOOST_CHECK_EQUAL(rd2[1][0], static_cast<float>(Constants::DataUnavailable));
  BOOST_CHECK_EQUAL(rd2[1][2], static_cast<float>(Constants::MissingData));

  // 4. Step 4 override: renaming MergedReflectivityQCComposite to MY_CUSTOM without hmrg_no_coverage
  //    must NOT leak CREF's -9990 no-coverage sentinel; DataUnavailable maps to -10 (missing).
  auto crefW2 = LatLonGrid::Create("MergedReflectivityQCComposite", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 1, 2);
  auto& cw2d  = crefW2->getFloat2D(Constants::PrimaryDataName)->ref();
  cw2d[0][0]  = 12.0f;
  cw2d[0][1]  = static_cast<float>(Constants::DataUnavailable);

  IOConfig ovCfg;
  ovCfg.set("hmrg_var_name", "MY_CUSTOM");
  ovCfg.set("hmrg_missing", "-1");
  ovCfg.set("hmrg_data_scale", "10");

  MemoryStreamBuffer ovBuf;
  ovBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(ovBuf, crefW2, &ovCfg));

  // Read raw int16 payload directly to verify wire value is -10, not -9990
  ovBuf.seek(0);
  ovBuf.readTime();
  ovBuf.readInt(); // nx
  ovBuf.readInt(); // ny
  ovBuf.readInt(); // nz
  ovBuf.readString(4);
  for (int i = 0; i < 10; ++i) { ovBuf.readInt(); }
  ovBuf.readInt(); // zhgt[0]
  ovBuf.readInt(); // z_scale
  for (int i = 0; i < 10; ++i) { ovBuf.readInt(); }
  ovBuf.readString(20);
  ovBuf.readString(6);
  ovBuf.readInt(); // varScale
  ovBuf.readInt(); // varMissing
  const int nRad = ovBuf.readInt();
  for (int i = 0; i < nRad; ++i) { ovBuf.readString(4); }
  BOOST_CHECK_EQUAL(ovBuf.readShort(), 120);
  BOOST_CHECK_EQUAL(ovBuf.readShort(), -10);
}

BOOST_AUTO_TEST_CASE(LEGACY_W2_NO_COVERAGE_SENTINEL_SAFETY)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 6, 12, 0, 0, 0.0);

  // NLDN_CG_001min / flashes uses legacy w2NoCoverage = -99901 in W2_TO_MRMS_PRODUCTS.dat.
  // RAPIO Constants::DataUnavailable (-99903) must map to varNoCoverage (-3), NOT clamp to -32768.
  auto ltg = LatLonGrid::Create("NLDN_CG_001min", "flashes", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 1, 3);
  auto& ld = ltg->getFloat2D(Constants::PrimaryDataName)->ref();
  ld[0][0] = 5.0f;
  ld[0][1] = static_cast<float>(Constants::MissingData);
  ld[0][2] = static_cast<float>(Constants::DataUnavailable);

  MemoryStreamBuffer buf;
  buf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(buf, ltg));

  buf.seek(0);
  auto ltgIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(buf, buf.readInt()));
  BOOST_REQUIRE(ltgIn != nullptr);
  auto& ldIn = ltgIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(ldIn[0][0], 5.0f, 0.1f);
  BOOST_CHECK_EQUAL(ldIn[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(ldIn[0][2], static_cast<float>(Constants::DataUnavailable));
}

BOOST_AUTO_TEST_CASE(POLAR_FIELD45_VOLNUM_AND_MISSING_NYQUIST)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 7, 12, 0, 0, 0.0);
  auto makePolar = [&](int rawField45) {
      MemoryStreamBuffer b;
      b.setDataLittleEndian();
      b.writeString("KTLX", 4);
      b.writeInt(100);
      b.writeScaledInt(300.0, 100.0);
      b.writeFloat(35.0f);
      b.writeFloat(-97.0f);
      b.writeTime(t);
      b.writeInt(rawField45);
      b.writeInt(212);
      b.writeInt(1);
      b.writeScaledInt(0.5, 100.0);
      b.writeInt(2);
      b.writeInt(2);
      b.writeScaledInt(0.0, 100.0);
      b.writeScaledInt(1.0, 100.0);
      b.writeScaledInt(250.0, 100.0);
      b.writeScaledInt(250.0, 100.0);
      b.writeString("POLAR_TEST", 20);
      b.writeString("dBZ", 6);
      b.writeInt(10);
      b.writeInt(-99);
      for (int i = 0; i < 8; ++i) { b.writeInt(0); }
      for (int i = 0; i < 4; ++i) { b.writeShort(100); }
      b.seek(0);
      return b;
    };

  // 1. Read v2a stream with volnum=7 and hmrg_polar_field45_mode=volnum
  auto volBuf = makePolar(7);
  volBuf.readString(4);
  IOConfig volCfg;
  volCfg.set("hmrg_polar_field45_mode", "volnum");
  auto rsVol = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(volBuf, "KTLX", &volCfg));
  BOOST_REQUIRE(rsVol != nullptr);
  BOOST_CHECK_EQUAL(rsVol->getGlobalNyquistVelocity(), 0.0f);
  BOOST_CHECK_EQUAL(getAttr(*rsVol, "hmrgPolarField45-value"), "7");
  BOOST_CHECK_EQUAL(getAttr(*rsVol, "hmrgPolarField45Mode-value"), "volnum");

  // Re-write without config: preserved mode=volnum keeps rawField45=7 on wire
  MemoryStreamBuffer volOut;
  volOut.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(volOut, rsVol));
  volOut.seek(0);
  volOut.readString(4);
  auto rsVol2 = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(volOut, "KTLX", &volCfg));
  BOOST_REQUIRE(rsVol2 != nullptr);
  BOOST_CHECK_EQUAL(rsVol2->getGlobalNyquistVelocity(), 0.0f);
  BOOST_CHECK_EQUAL(getAttr(*rsVol2, "hmrgPolarField45-value"), "7");

  // 2. Write v2b polar RadialSet with no Nyquist set -> wire field45 must be -99900 (NOT 1000 / 10.0 m/s)
  auto noNyq = RadialSet::Create("NoNyq", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f, 2, 2);
  noNyq->setRadarName("KTLX");
  noNyq->setVCP(212);
  noNyq->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  noNyq->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  auto& nd = noNyq->getFloat2D(Constants::PrimaryDataName)->ref();
  nd[0][0] = 10.0f; nd[0][1] = 11.0f; nd[1][0] = 12.0f; nd[1][1] = 13.0f;

  MemoryStreamBuffer noNyqBuf;
  noNyqBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(noNyqBuf, noNyq));

  noNyqBuf.seek(44);
  BOOST_CHECK_EQUAL(noNyqBuf.readInt(), -99900);

  noNyqBuf.seek(0);
  noNyqBuf.readString(4);
  auto noNyqIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(noNyqBuf, "KTLX"));
  BOOST_REQUIRE(noNyqIn != nullptr);
  BOOST_CHECK_EQUAL(noNyqIn->getGlobalNyquistVelocity(), 0.0f);
}

BOOST_AUTO_TEST_CASE(POLAR_AZIMUTH_UNIFORMITY_AND_ALIGNMENT)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 8, 12, 0, 0, 0.0);

  // 1. Jittery 360-radial scan (+/- 0.1 deg) rejected in strict mode, succeeds with hmrg_align_azimuth=auto
  auto jitter = RadialSet::Create("Jitter", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f, 360, 2);
  jitter->setRadarName("KTLX");
  jitter->setVCP(212);
  auto& jaz = jitter->getFloat1D(RadialSet::Azimuth)->ref();
  auto& jd  = jitter->getFloat2D(Constants::PrimaryDataName)->ref();

  for (size_t i = 0; i < 360; ++i) {
    const float offset = (i % 2 == 0) ? 0.08f : -0.08f;
    float a = static_cast<float>(i) + offset;
    if (a < 0.0f) { a += 360.0f; }
    jaz[i]    = a;
    jd[i][0]  = static_cast<float>(i) * 0.1f;
    jd[i][1]  = static_cast<float>(i) * 0.1f + 0.5f;
  }

  IOConfig wCfg;
  wCfg.set("hmrg_var_name", "JITTER_TEST");
  wCfg.set("hmrg_data_scale", "10");
  wCfg.set("hmrg_missing", "-99");

  MemoryStreamBuffer strictBuf;
  strictBuf.setDataLittleEndian();
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(strictBuf, jitter, &wCfg));
  BOOST_CHECK_EQUAL(strictBuf.getData()->size(), 0u);

  IOConfig alignCfg = wCfg;
  alignCfg.set("hmrg_align_azimuth", "auto");
  MemoryStreamBuffer alignBuf;
  alignBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(alignBuf, jitter, &alignCfg));

  alignBuf.seek(0);
  alignBuf.readString(4);
  auto alignedIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(alignBuf, "KTLX"));
  BOOST_REQUIRE(alignedIn != nullptr);
  BOOST_CHECK_EQUAL(alignedIn->getNumRadials(), 360u);
  auto& aaz = alignedIn->getFloat1D(RadialSet::Azimuth)->ref();
  auto& ad  = alignedIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_SMALL(aaz[0], 1e-3f);
  BOOST_CHECK_CLOSE(aaz[1], 1.0f, 0.1f);
  BOOST_CHECK_CLOSE(aaz[180], 180.0f, 0.1f);
  BOOST_CHECK_CLOSE(ad[0][0], 0.0f, 0.1f);
  BOOST_CHECK_CLOSE(ad[10][0], 1.0f, 0.1f);
  BOOST_CHECK_CLOSE(ad[10][1], 1.5f, 0.1f);
  BOOST_CHECK_CLOSE(ad[359][0], 35.9f, 0.1f);

  // 2. Counter-clockwise scan {0, 359, 358} rejected in strict mode with 0 bytes written
  auto ccw = RadialSet::Create("CCW", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f, 3, 2);
  ccw->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  ccw->getFloat1D(RadialSet::Azimuth)->ref()[1] = 359.0f;
  ccw->getFloat1D(RadialSet::Azimuth)->ref()[2] = 358.0f;
  MemoryStreamBuffer ccwBuf;
  ccwBuf.setDataLittleEndian();
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(ccwBuf, ccw, &wCfg));
  BOOST_CHECK_EQUAL(ccwBuf.getData()->size(), 0u);
}

BOOST_AUTO_TEST_CASE(CORRUPT_SCALES_COORDS_AND_DOT_FILENAMES)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 9, 12, 0, 0, 0.0);

  // 1. Corrupt Cart headers return nullptr
  auto makeCart = [&](int mapScale, int nwLatScaled, int dxyScale, int zScale, int dataScale) {
      MemoryStreamBuffer b;
      b.setDataLittleEndian();
      b.writeTime(t);
      b.writeInt(2);
      b.writeInt(2);
      b.writeInt(2);
      b.writeString("LL  ", 4);
      b.writeInt(mapScale);
      b.writeInt(30000);
      b.writeInt(60000);
      b.writeInt(-97000);
      b.writeInt(-97000);
      b.writeInt(nwLatScaled);
      b.writeInt(1000);
      b.writeInt(1000);
      b.writeInt(1000);
      b.writeInt(dxyScale);
      b.writeInt(500);
      b.writeInt(1000);
      b.writeInt(zScale);
      for (int i = 0; i < 10; ++i) { b.writeInt(0); }
      b.writeString("BAD", 20);
      b.writeString("dBZ", 6);
      b.writeInt(dataScale);
      b.writeInt(-99);
      b.writeInt(0);
      for (int i = 0; i < 8; ++i) { b.writeShort(0); }
      b.seek(0);
      return b;
    };

  auto badMapScale = makeCart(0, 35000, 100000, 1, 10);
  BOOST_CHECK(HmrgLatLonGrids::readLatLonGrids(badMapScale, badMapScale.readInt()) == nullptr);

  auto badDxyScale = makeCart(1000, 35000, 0, 1, 10);
  BOOST_CHECK(HmrgLatLonGrids::readLatLonGrids(badDxyScale, badDxyScale.readInt()) == nullptr);

  auto badDataScale = makeCart(1000, 35000, 100000, 1, 0);
  BOOST_CHECK(HmrgLatLonGrids::readLatLonGrids(badDataScale, badDataScale.readInt()) == nullptr);

  auto badZScale = makeCart(1000, 35000, 100000, -1, 10);
  BOOST_CHECK(HmrgLatLonGrids::readLatLonGrids(badZScale, badZScale.readInt()) == nullptr);

  auto badLat = makeCart(1000, 120000, 100000, 1, 10);
  BOOST_CHECK(HmrgLatLonGrids::readLatLonGrids(badLat, badLat.readInt()) == nullptr);

  // 2. Corrupt Polar scales return nullptr
  auto makePolar = [&](int headerScale, int dataScale) {
      MemoryStreamBuffer b;
      b.setDataLittleEndian();
      b.writeString("KTLX", 4);
      b.writeInt(headerScale);
      b.writeInt(30000);
      b.writeFloat(35.0f);
      b.writeFloat(-97.0f);
      b.writeTime(t);
      b.writeInt(2500);
      b.writeInt(212);
      b.writeInt(1);
      b.writeInt(50);
      b.writeInt(2);
      b.writeInt(2);
      b.writeInt(0);
      b.writeInt(100);
      b.writeInt(25000);
      b.writeInt(25000);
      b.writeString("BAD", 20);
      b.writeString("dBZ", 6);
      b.writeInt(dataScale);
      b.writeInt(-99);
      for (int i = 0; i < 8; ++i) { b.writeInt(0); }
      for (int i = 0; i < 4; ++i) { b.writeShort(0); }
      b.seek(0);
      return b;
    };

  auto badHdr = makePolar(0, 10);
  badHdr.readString(4);
  BOOST_CHECK(HmrgRadialSet::readRadialSet(badHdr, "KTLX") == nullptr);

  auto badPData = makePolar(100, 0);
  badPData.readString(4);
  BOOST_CHECK(HmrgRadialSet::readRadialSet(badPData, "KTLX") == nullptr);

  // 3. Cart write overflow pre-validation fails cleanly with 0 bytes written
  auto g = LatLonGrid::Create("OverflowTest", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  IOConfig badMapCfg;
  badMapCfg.set("hmrg_map_scale", "1000000000"); // -97 * 1e9 overflows int32_t
  MemoryStreamBuffer empty1;
  empty1.setDataLittleEndian();
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(empty1, g, &badMapCfg));
  BOOST_CHECK_EQUAL(empty1.getData()->size(), 0u);

  auto gBigSpace = LatLonGrid::Create("OverflowDxy", "dBZ", LLH(35.0, -97.0, 0.0), t, 10.0f, 10.0f, 2, 2);
  IOConfig badDxyCfg;
  badDxyCfg.set("hmrg_dxy_scale", "1000000000"); // 10 * 1e9 overflows int32_t
  MemoryStreamBuffer empty2;
  empty2.setDataLittleEndian();
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(empty2, gBigSpace, &badDxyCfg));
  BOOST_CHECK_EQUAL(empty2.getData()->size(), 0u);

  // 4. URLRecognizer recognizes dot-containing operational MRMS filenames with timestamps
  const URLInfo u1 = URLRecognizer::recognize("/mrms/FIELDMAX.CREF.20201109.030000.gz");
  BOOST_CHECK_EQUAL(u1.builder, "hmrg");
  BOOST_CHECK_EQUAL(u1.matchedRule, "HMRG");
  BOOST_REQUIRE(u1.hasTime);
  BOOST_CHECK(u1.time == Time(2020, 11, 9, 3, 0, 0));

  const URLInfo u2 = URLRecognizer::recognize("/mrms/PRECIPRATE.DHR.20220202.222000.gz");
  BOOST_CHECK_EQUAL(u2.builder, "hmrg");
  BOOST_CHECK_EQUAL(u2.matchedRule, "HMRG");
  BOOST_REQUIRE(u2.hasTime);
  BOOST_CHECK(u2.time == Time(2022, 2, 2, 22, 20, 0));

  const URLInfo u3 = URLRecognizer::recognize("/mrms/1H.OHA.20220202.222000.gz");
  BOOST_CHECK_EQUAL(u3.builder, "hmrg");
  BOOST_CHECK_EQUAL(u3.matchedRule, "HMRG");
  BOOST_REQUIRE(u3.hasTime);
  BOOST_CHECK(u3.time == Time(2022, 2, 2, 22, 20, 0));

  const URLInfo u4 = URLRecognizer::recognize("/mrms/MREF3D33L_18.00.20151211.064000.gz");
  BOOST_CHECK_EQUAL(u4.builder, "hmrg");
  BOOST_CHECK_EQUAL(u4.matchedRule, "HMRG");
  BOOST_REQUIRE(u4.hasTime);
  BOOST_CHECK(u4.time == Time(2015, 12, 11, 6, 40, 0));
}

BOOST_AUTO_TEST_CASE(CLONED_STALE_ATTRS_POLAR_TABLE_AND_2D_HEIGHT)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 10, 12, 0, 0, 0.0);

  // 1. Cloned CREF LatLonGrid renamed to MergedAzShear_0-2kmAGL / 1/second must write as AZ_SHEAR_2KM
  //    (scale=1000, missing=-1, 0.002f preserved), NOT clobber back to CREF (scale=10, missing=-99).
  auto cref = LatLonGrid::Create("CREF", "dBZ", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 1, 3);
  auto& cd  = cref->getFloat2D(Constants::PrimaryDataName)->ref();
  cd[0][0]  = 25.0f;
  cd[0][1]  = static_cast<float>(Constants::MissingData);
  cd[0][2]  = static_cast<float>(Constants::DataUnavailable);

  MemoryStreamBuffer crefBuf;
  crefBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(crefBuf, cref));
  crefBuf.seek(0);
  auto crefRead = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(crefBuf, crefBuf.readInt()));
  BOOST_REQUIRE(crefRead != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*crefRead, "hmrgVarName-value"), "CREF");
  BOOST_CHECK_EQUAL(getAttr(*crefRead, "hmrgReadTypeName-value"), "MergedReflectivityQCComposite");

  auto azShear = crefRead->Clone();
  azShear->setTypeName("MergedAzShear_0-2kmAGL");
  azShear->setUnits("1/second");
  auto& ad = azShear->getFloat2D(Constants::PrimaryDataName)->ref();
  ad[0][0] = 0.002f;
  ad[0][1] = static_cast<float>(Constants::MissingData);
  ad[0][2] = static_cast<float>(Constants::DataUnavailable);

  MemoryStreamBuffer azBuf;
  azBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(azBuf, azShear));
  azBuf.seek(0);
  auto azIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(azBuf, azBuf.readInt()));
  BOOST_REQUIRE(azIn != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*azIn, "hmrgVarName-value"), "AZ_SHEAR_2KM");
  BOOST_CHECK_EQUAL(getAttr(*azIn, "hmrgDataScale-value"), "1000");
  BOOST_CHECK_EQUAL(getAttr(*azIn, "hmrgDataMissing-value"), "-1");
  BOOST_CHECK_EQUAL(azIn->getTypeName(), "MergedAzShear_0-2kmAGL");
  auto& adIn = azIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(adIn[0][0], 0.002f, 0.1f);
  BOOST_CHECK_EQUAL(adIn[0][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(adIn[0][2], static_cast<float>(Constants::DataUnavailable));

  // 2. Cloned CREF LatLonGrid written with IOConfig renaming to PCP_FLAG (no hmrg_no_coverage)
  //    must map DataUnavailable to wire -1 (NOT -999) and read back as MissingData.
  auto pcpGrid = crefRead->Clone();
  pcpGrid->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 1.0f;
  pcpGrid->getFloat2D(Constants::PrimaryDataName)->ref()[0][1] = static_cast<float>(Constants::MissingData);
  pcpGrid->getFloat2D(Constants::PrimaryDataName)->ref()[0][2] = static_cast<float>(Constants::DataUnavailable);

  IOConfig pcpCfg;
  pcpCfg.set("hmrg_var_name", "PCP_FLAG");
  pcpCfg.set("hmrg_var_unit", "flag");
  pcpCfg.set("hmrg_data_scale", "1");
  pcpCfg.set("hmrg_missing", "-1");

  MemoryStreamBuffer pcpBuf;
  pcpBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(pcpBuf, pcpGrid, &pcpCfg));

  pcpBuf.seek(0);
  pcpBuf.readTime();
  pcpBuf.readInt(); // nx
  pcpBuf.readInt(); // ny
  pcpBuf.readInt(); // nz
  pcpBuf.readString(4);
  for (int i = 0; i < 10; ++i) { pcpBuf.readInt(); }
  pcpBuf.readInt(); // zhgt[0]
  pcpBuf.readInt(); // z_scale
  for (int i = 0; i < 10; ++i) { pcpBuf.readInt(); }
  BOOST_CHECK_EQUAL(pcpBuf.readString(20), "PCP_FLAG");
  pcpBuf.readString(6);
  BOOST_CHECK_EQUAL(pcpBuf.readInt(), 1);
  BOOST_CHECK_EQUAL(pcpBuf.readInt(), -1);
  const int pcpRad = pcpBuf.readInt();
  for (int i = 0; i < pcpRad; ++i) { pcpBuf.readString(4); }
  BOOST_CHECK_EQUAL(pcpBuf.readShort(), 1);
  BOOST_CHECK_EQUAL(pcpBuf.readShort(), -1);
  BOOST_CHECK_EQUAL(pcpBuf.readShort(), -1);

  pcpBuf.seek(0);
  auto pcpIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(pcpBuf, pcpBuf.readInt()));
  BOOST_REQUIRE(pcpIn != nullptr);
  BOOST_CHECK_EQUAL(pcpIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][2],
    static_cast<float>(Constants::MissingData));

  // 3. Polar product table: reading polar REFL (dBZ) produces "Reflectivity" (NOT "MergedReflectivityQC"),
  //    and cloning + renaming to Velocity / MetersPerSecond writes as "VEL".
  auto rsRefl = RadialSet::Create("Reflectivity", "dBZ", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 2, 3);
  rsRefl->setRadarName("KTLX");
  rsRefl->setVCP(212);
  rsRefl->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  rsRefl->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  auto& rrd = rsRefl->getFloat2D(Constants::PrimaryDataName)->ref();
  rrd[0][0] = 20.0f; rrd[0][1] = 25.0f; rrd[0][2] = static_cast<float>(Constants::DataUnavailable);
  rrd[1][0] = 30.0f; rrd[1][1] = static_cast<float>(Constants::MissingData); rrd[1][2] = 35.0f;

  MemoryStreamBuffer reflBuf;
  reflBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(reflBuf, rsRefl));
  reflBuf.seek(0);
  const std::string reflRadar = reflBuf.readString(4);
  auto reflIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(reflBuf, reflRadar));
  BOOST_REQUIRE(reflIn != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*reflIn, "hmrgVarName-value"), "REFL");
  BOOST_CHECK_EQUAL(reflIn->getTypeName(), "Reflectivity");
  BOOST_CHECK_NE(reflIn->getTypeName(), "MergedReflectivityQC");

  auto rsVel = reflIn->Clone();
  rsVel->setTypeName("Velocity");
  rsVel->setUnits("MetersPerSecond");
  MemoryStreamBuffer velBuf;
  velBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(velBuf, rsVel));
  velBuf.seek(0);
  const std::string velRadar = velBuf.readString(4);
  auto velIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(velBuf, velRadar));
  BOOST_REQUIRE(velIn != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*velIn, "hmrgVarName-value"), "VEL");
  BOOST_CHECK_EQUAL(velIn->getTypeName(), "Velocity");

  // 4. Verify webexample polar REFL.20220202.222000.gz maps to "Reflectivity" if present
  const std::string samplePath = "/home/dyolf/RAPIO_INSTALL/RAPIO/webexample/REFL.20220202.222000.gz";
  if (FILE * f = std::fopen(samplePath.c_str(), "rb")) {
    std::fclose(f);
    IOConfig sCfg;
    sCfg.setParams(samplePath);
    auto sampleDT = std::dynamic_pointer_cast<RadialSet>(io.createDataType(sCfg));
    BOOST_REQUIRE(sampleDT != nullptr);
    BOOST_CHECK_EQUAL(sampleDT->getRadarName(), "KABX");
    BOOST_CHECK_EQUAL(sampleDT->getTypeName(), "Reflectivity");
    BOOST_CHECK_NE(sampleDT->getTypeName(), "MergedReflectivityQC");
  }

  // 5. Polar v2a small volnum (rawField45=7, headerScale=100) read WITHOUT volnum mode
  //    leaves globalNyquistVelocity == 0.0f while preserving hmrgPolarField45-value == "7".
  MemoryStreamBuffer smallField45;
  smallField45.setDataLittleEndian();
  smallField45.writeString("KTLX", 4);
  smallField45.writeInt(100);
  smallField45.writeScaledInt(300.0, 100.0);
  smallField45.writeFloat(35.0f);
  smallField45.writeFloat(-97.0f);
  smallField45.writeTime(t);
  smallField45.writeInt(7); // legacy v2a volnum
  smallField45.writeInt(212);
  smallField45.writeInt(1);
  smallField45.writeScaledInt(0.5, 100.0);
  smallField45.writeInt(2);
  smallField45.writeInt(2);
  smallField45.writeScaledInt(0.0, 100.0);
  smallField45.writeScaledInt(1.0, 100.0);
  smallField45.writeScaledInt(250.0, 100.0);
  smallField45.writeScaledInt(250.0, 100.0);
  smallField45.writeString("REFL", 20);
  smallField45.writeString("dBZ", 6);
  smallField45.writeInt(10);
  smallField45.writeInt(-99);
  for (int i = 0; i < 8; ++i) { smallField45.writeInt(0); }
  for (int i = 0; i < 4; ++i) { smallField45.writeShort(100); }
  smallField45.seek(0);
  smallField45.readString(4);
  auto rsSmall = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(smallField45, "KTLX"));
  BOOST_REQUIRE(rsSmall != nullptr);
  BOOST_CHECK_EQUAL(rsSmall->getGlobalNyquistVelocity(), 0.0f);
  BOOST_CHECK_EQUAL(getAttr(*rsSmall, "hmrgPolarField45-value"), "7");

  // 6. Polar hmrg_align_azimuth=1.0 on jittery scan crossing half-degree boundaries (0.45, 1.55, ...)
  //    plus a wide sector gap (180..190): jittery intermediate bins (1, 3, ...) populated, gap stays MissingData.
  std::vector<float> testAz;
  for (int deg = 0; deg < 360; ++deg) {
    if ((deg > 180) && (deg < 190)) {
      continue;
    }
    const float jitter = (deg % 2 == 0) ? 0.45f : 0.55f;
    float a = static_cast<float>(deg) + jitter;
    if (a >= 360.0f) { a -= 360.0f; }
    testAz.push_back(a);
  }
  auto rsJit = RadialSet::Create("Reflectivity", "dBZ", LLH(35.0, -97.0, 0.3), t, 0.5f, 250.0f, 250.0f,
      testAz.size(), 2);
  rsJit->setRadarName("KTLX");
  rsJit->setVCP(212);
  auto& jAz = rsJit->getFloat1D(RadialSet::Azimuth)->ref();
  auto& jD  = rsJit->getFloat2D(Constants::PrimaryDataName)->ref();
  for (size_t i = 0; i < testAz.size(); ++i) {
    jAz[i]   = testAz[i];
    jD[i][0] = 20.0f;
    jD[i][1] = 25.0f;
  }

  IOConfig alignCfg;
  alignCfg.set("hmrg_align_azimuth", "1.0");
  alignCfg.set("hmrg_var_name", "REFL");
  alignCfg.set("hmrg_data_scale", "10");
  alignCfg.set("hmrg_missing", "-99");
  MemoryStreamBuffer jitBuf;
  jitBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(jitBuf, rsJit, &alignCfg));
  jitBuf.seek(0);
  jitBuf.readString(4);
  auto jitIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(jitBuf, "KTLX"));
  BOOST_REQUIRE(jitIn != nullptr);
  BOOST_CHECK_EQUAL(jitIn->getNumRadials(), 360u);
  auto& jitData = jitIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(jitData[1][0], 20.0f, 0.1f);
  BOOST_CHECK_CLOSE(jitData[3][0], 20.0f, 0.1f);
  for (int b = 182; b <= 188; ++b) {
    BOOST_CHECK_EQUAL(jitData[b][0], static_cast<float>(Constants::MissingData));
  }

  // 7. 2D LatLonGrid height precision: 0.29 km at z_scale=1 -> wire 290 (not 289),
  //    and 0.0005 km (0.5 m) at z_scale=100 -> wire 50 and round-trips 0.0005 km.
  auto h290 = LatLonGrid::Create("H290", "dBZ", LLH(35.0, -97.0, 0.29f), t, 0.01f, 0.01f, 1, 1);
  h290->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 10.0f;
  IOConfig hCfg1;
  hCfg1.set("hmrg_var_name", "H290");
  hCfg1.set("hmrg_data_scale", "10");
  hCfg1.set("hmrg_missing", "-99");
  hCfg1.set("hmrg_z_scale", "1");

  MemoryStreamBuffer hBuf1;
  hBuf1.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(hBuf1, h290, &hCfg1));
  hBuf1.seek(20 * sizeof(int)); // 6 time + nx,ny,nz + proj(4B) + map_scale + trulat1/2/lon + nwlon/nwlat + xy_scale + dx/dy/dxy_scale
  BOOST_CHECK_EQUAL(hBuf1.readInt(), 290);

  auto hHalf = LatLonGrid::Create("HHalf", "dBZ", LLH(35.0, -97.0, 0.0005f), t, 0.01f, 0.01f, 1, 1);
  hHalf->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 10.0f;
  IOConfig hCfg100 = hCfg1;
  hCfg100.set("hmrg_var_name", "HHALF");
  hCfg100.set("hmrg_z_scale", "100");

  MemoryStreamBuffer hBuf2;
  hBuf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(hBuf2, hHalf, &hCfg100));
  hBuf2.seek(20 * sizeof(int));
  BOOST_CHECK_EQUAL(hBuf2.readInt(), 50);

  hBuf2.seek(0);
  auto hHalfIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(hBuf2, hBuf2.readInt()));
  BOOST_REQUIRE(hHalfIn != nullptr);
  BOOST_CHECK_CLOSE(hHalfIn->getLocation().getHeightKM(), 0.0005f, 0.1f);
}

BOOST_AUTO_TEST_CASE(CRITICAL_BUGS_AND_HARDENING)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 11, 15, 12, 0, 0, 0.0);

  // 1. Polar ConvertTo_MMflag=1: OHA-1.1x1-124-16 (inch -> mm) multiplies valid values by 25.4
  //    without altering sentinels, and never double-multiplies on round-trip or fresh "mm" write.
  auto oha = RadialSet::Create("OHA-1.1x1-124-16", "inch", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 2, 2);
  oha->setRadarName("KTLX");
  oha->setVCP(212);
  oha->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  oha->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  auto& od = oha->getFloat2D(Constants::PrimaryDataName)->ref();
  od[0][0] = 1.0f;
  od[0][1] = static_cast<float>(Constants::MissingData);
  od[1][0] = static_cast<float>(Constants::DataUnavailable);
  od[1][1] = 2.0f;

  MemoryStreamBuffer ohaBuf;
  ohaBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(ohaBuf, oha));

  // Verify wire metadata and raw scaled int16 values
  ohaBuf.seek(0);
  ohaBuf.readString(4);      // radar
  ohaBuf.readInt();          // headerScale
  ohaBuf.readInt();          // msl
  ohaBuf.readFloat();        // lat
  ohaBuf.readFloat();        // lon
  ohaBuf.readTime();         // time
  for (int i = 0; i < 10; ++i) { ohaBuf.readInt(); } // field45..gateSpacing
  BOOST_CHECK_EQUAL(ohaBuf.readString(20), "1H.OHA");
  BOOST_CHECK_EQUAL(ohaBuf.readString(6), "mm");
  BOOST_CHECK_EQUAL(ohaBuf.readInt(), 10);   // dataScale
  BOOST_CHECK_EQUAL(ohaBuf.readInt(), 0);    // dataMissing
  for (int i = 0; i < 8; ++i) { ohaBuf.readInt(); }
  BOOST_CHECK_EQUAL(ohaBuf.readShort(), 254);   // 1.0 in * 25.4 * 10
  BOOST_CHECK_EQUAL(ohaBuf.readShort(), 0);     // MissingData
  BOOST_CHECK_EQUAL(ohaBuf.readShort(), -9990); // DataUnavailable
  BOOST_CHECK_EQUAL(ohaBuf.readShort(), 508);   // 2.0 in * 25.4 * 10

  // Read back and re-write with preserved attrs -> no double multiplication
  ohaBuf.seek(0);
  const std::string ohaRadar = ohaBuf.readString(4);
  auto ohaIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(ohaBuf, ohaRadar));
  BOOST_REQUIRE(ohaIn != nullptr);
  BOOST_CHECK_CLOSE(ohaIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 25.4f, 0.1f);
  BOOST_CHECK_EQUAL(ohaIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][1],
    static_cast<float>(Constants::MissingData));
  BOOST_CHECK_EQUAL(ohaIn->getFloat2D(Constants::PrimaryDataName)->ref()[1][0],
    static_cast<float>(Constants::DataUnavailable));

  MemoryStreamBuffer ohaBuf2;
  ohaBuf2.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(ohaBuf2, ohaIn));
  ohaBuf2.seek(0);
  const std::string ohaRadar2 = ohaBuf2.readString(4);
  auto ohaIn2 = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(ohaBuf2, ohaRadar2));
  BOOST_REQUIRE(ohaIn2 != nullptr);
  BOOST_CHECK_CLOSE(ohaIn2->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 25.4f, 0.1f);
  BOOST_CHECK_CLOSE(ohaIn2->getFloat2D(Constants::PrimaryDataName)->ref()[1][1], 50.8f, 0.1f);

  // Fresh RadialSet("OHA-1.1x1-124-16", "mm") with no hmrg* attrs -> no double multiplication
  auto ohaMm = RadialSet::Create("OHA-1.1x1-124-16", "mm", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 2, 2);
  ohaMm->setRadarName("KTLX");
  ohaMm->setVCP(212);
  ohaMm->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  ohaMm->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  auto& om = ohaMm->getFloat2D(Constants::PrimaryDataName)->ref();
  om[0][0] = 25.4f;
  om[0][1] = 0.0f;
  om[1][0] = 5.0f;
  om[1][1] = 50.8f;

  MemoryStreamBuffer ohaMmBuf;
  ohaMmBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(ohaMmBuf, ohaMm));
  ohaMmBuf.seek(0);
  const std::string ohaMmRadar = ohaMmBuf.readString(4);
  auto ohaMmIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(ohaMmBuf, ohaMmRadar));
  BOOST_REQUIRE(ohaMmIn != nullptr);
  BOOST_CHECK_CLOSE(ohaMmIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 25.4f, 0.1f);
  BOOST_CHECK_CLOSE(ohaMmIn->getFloat2D(Constants::PrimaryDataName)->ref()[1][1], 50.8f, 0.1f);

  // 2. Unit-mismatch lookup without hmrg* attrs preserves full table precision/scale
  // 2a. MergedAzShear_0-2kmAGL / "1/sec" (varUnit) -> scale 1000
  auto shear = LatLonGrid::Create("MergedAzShear_0-2kmAGL", "1/sec", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 1, 2);
  auto& sd   = shear->getFloat2D(Constants::PrimaryDataName)->ref();
  sd[0][0]   = 0.005f;
  sd[0][1]   = 0.012f;

  MemoryStreamBuffer shearBuf;
  shearBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(shearBuf, shear));
  shearBuf.seek(0);
  auto shearIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(shearBuf, shearBuf.readInt()));
  BOOST_REQUIRE(shearIn != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*shearIn, "hmrgDataScale-value"), "1000");
  BOOST_CHECK_CLOSE(shearIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 0.005f, 0.1f);
  BOOST_CHECK_CLOSE(shearIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][1], 0.012f, 0.1f);

  // 2b. Polar RhoHV / "none" (varUnit) -> scale 100
  auto rho = RadialSet::Create("RhoHV", "none", LLH(35.3, -97.3, 0.35), t, 0.5f, 250.0f, 250.0f, 2, 2);
  rho->setRadarName("KTLX");
  rho->setVCP(212);
  rho->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  rho->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  auto& rhd = rho->getFloat2D(Constants::PrimaryDataName)->ref();
  rhd[0][0] = 0.95f;
  rhd[0][1] = 0.88f;
  rhd[1][0] = 1.00f;
  rhd[1][1] = 0.72f;

  MemoryStreamBuffer rhoBuf;
  rhoBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgRadialSet::writeRadialSet(rhoBuf, rho));
  rhoBuf.seek(0);
  const std::string rhoRadar = rhoBuf.readString(4);
  auto rhoIn = std::dynamic_pointer_cast<RadialSet>(HmrgRadialSet::readRadialSet(rhoBuf, rhoRadar));
  BOOST_REQUIRE(rhoIn != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*rhoIn, "hmrgDataScale-value"), "100");
  BOOST_CHECK_CLOSE(rhoIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 0.95f, 0.1f);

  // 2c. MergedKdp / "degree" (6-byte wire-truncated unit) -> unambiguous match, scale 1000
  auto kdp = LatLonGrid::Create("MergedKdp", "degree", LLH(35.0, -97.0, 0.0), t, 0.01f, 0.01f, 1, 2);
  auto& kd = kdp->getFloat2D(Constants::PrimaryDataName)->ref();
  kd[0][0] = 1.234f;
  kd[0][1] = -0.567f;

  MemoryStreamBuffer kdpBuf;
  kdpBuf.setDataLittleEndian();
  BOOST_REQUIRE(HmrgLatLonGrids::writeLatLonGrids(kdpBuf, kdp));
  kdpBuf.seek(0);
  auto kdpIn = std::dynamic_pointer_cast<LatLonGrid>(HmrgLatLonGrids::readLatLonGrids(kdpBuf, kdpBuf.readInt()));
  BOOST_REQUIRE(kdpIn != nullptr);
  BOOST_CHECK_EQUAL(getAttr(*kdpIn, "hmrgDataScale-value"), "1000");
  BOOST_CHECK_CLOSE(kdpIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][0], 1.234f, 0.1f);
  BOOST_CHECK_CLOSE(kdpIn->getFloat2D(Constants::PrimaryDataName)->ref()[0][1], -0.567f, 0.1f);

  // 3. Truncated local .gz trailer (last 4 bytes removed) must be rejected by createDataType
  TempFileGuard intactTmp{ "/tmp/rtest_hmrg_intact.hmrg.gz" };
  TempFileGuard truncTmp{ "/tmp/rtest_hmrg_trunc_trailer.hmrg.gz" };

  auto g = LatLonGrid::Create("TrailerTest", "mm", LLH(36.0, -98.0, 0.0), t, 0.01f, 0.01f, 4, 4);
  auto& gd = g->getFloat2D(Constants::PrimaryDataName)->ref();
  for (size_t j = 0; j < 4; ++j) {
    for (size_t i = 0; i < 4; ++i) {
      gd[j][i] = static_cast<float>(j * 4 + i) * 0.5f;
    }
  }

  IOConfig gzCfg;
  gzCfg.set("filename", intactTmp.path);
  gzCfg.set("directfile", "true");
  gzCfg.set("hmrg_var_name", "TRAILER_TEST");
  gzCfg.set("hmrg_data_scale", "10");
  gzCfg.set("hmrg_missing", "-999");
  BOOST_REQUIRE(io.encodeDataType(g, gzCfg));

  // Verify intact file reads cleanly
  IOConfig rIntact;
  rIntact.setParams(intactTmp.path);
  BOOST_REQUIRE(io.createDataType(rIntact) != nullptr);

  // Copy file dropping trailing 4-byte ISIZE trailer
  std::vector<char> gzBytes;
  FILE * fin = std::fopen(intactTmp.path.c_str(), "rb");
  BOOST_REQUIRE(fin != nullptr);
  std::fseek(fin, 0, SEEK_END);
  const long gzLen = std::ftell(fin);
  BOOST_REQUIRE_GT(gzLen, 10L);
  std::fseek(fin, 0, SEEK_SET);
  gzBytes.resize(static_cast<size_t>(gzLen));
  BOOST_REQUIRE_EQUAL(std::fread(gzBytes.data(), 1, gzBytes.size(), fin), gzBytes.size());
  std::fclose(fin);

  FILE * fout = std::fopen(truncTmp.path.c_str(), "wb");
  BOOST_REQUIRE(fout != nullptr);
  const size_t truncLen = gzBytes.size() - 4;
  BOOST_REQUIRE_EQUAL(std::fwrite(gzBytes.data(), 1, truncLen, fout), truncLen);
  std::fclose(fout);

  IOConfig rTrunc;
  rTrunc.setParams(truncTmp.path);
  BOOST_CHECK(io.createDataType(rTrunc) == nullptr);

  // 4. encodeDataType with hmrg_uncompressed=true writes raw non-gzip file readable by createDataType
  TempFileGuard rawTmp{ "/tmp/rtest_hmrg_raw.hmrg" };
  IOConfig rawCfg = gzCfg;
  rawCfg.set("filename", rawTmp.path);
  rawCfg.set("hmrg_uncompressed", "true");
  BOOST_REQUIRE(io.encodeDataType(g, rawCfg));

  FILE * rfp = std::fopen(rawTmp.path.c_str(), "rb");
  BOOST_REQUIRE(rfp != nullptr);
  unsigned char magic[2] = { 0, 0 };
  BOOST_REQUIRE_EQUAL(std::fread(magic, 1, 2, rfp), 2u);
  std::fclose(rfp);
  BOOST_CHECK((magic[0] != 0x1fu) || (magic[1] != 0x8bu));

  IOConfig rRaw;
  rRaw.setParams(rawTmp.path);
  auto rawIn = std::dynamic_pointer_cast<LatLonGrid>(io.createDataType(rRaw));
  BOOST_REQUIRE(rawIn != nullptr);
  BOOST_CHECK_CLOSE(rawIn->getFloat2D(Constants::PrimaryDataName)->ref()[3][3], 7.5f, 0.1f);

  // 5. Invalid polar radar geometry rejected before writing any bytes
  auto makePolarBadGeom = [&](double lat, double lon, float firstGate) {
      auto rs = RadialSet::Create("BadGeom", "dBZ", LLH(lat, lon, 0.35), t, 0.5f, firstGate, 250.0f, 2, 2);
      rs->setRadarName("KTLX");
      rs->setVCP(212);
      rs->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
      rs->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
      return rs;
    };

  MemoryStreamBuffer emptyBuf;
  emptyBuf.setDataLittleEndian();
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(emptyBuf, makePolarBadGeom(120.0, -97.0, 250.0f)));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(emptyBuf,
    makePolarBadGeom(std::numeric_limits<double>::quiet_NaN(), -97.0, 250.0f)));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(emptyBuf, makePolarBadGeom(35.0, -97.0, -10.0f)));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);
}

BOOST_AUTO_TEST_CASE(OPERATIONAL_EDGE_CASES)
{
  IOHmrg io;

  io.initialize();

  const Time t(2025, 12, 1, 8, 15, 0, 0.0);

  // 1. Concatenated multi-member gzip buffer (two gzip streams joined back-to-back)
  auto g = LatLonGrid::Create("MultiGzTest", "mm", LLH(36.0, -98.0, 0.0), t, 0.01f, 0.01f, 2, 3);
  auto& gd = g->getFloat2D(Constants::PrimaryDataName)->ref();
  gd[0][0] = 1.0f;
  gd[0][1] = 2.5f;
  gd[0][2] = 3.0f;
  gd[1][0] = 4.5f;
  gd[1][1] = static_cast<float>(Constants::MissingData);
  gd[1][2] = 6.5f;

  IOConfig rawCfg;
  rawCfg.set("hmrg_var_name", "MULTIGZ_TEST");
  rawCfg.set("hmrg_data_scale", "10");
  rawCfg.set("hmrg_missing", "-999");
  rawCfg.set("hmrg_uncompressed", "true");

  std::vector<char> rawBytes;
  BOOST_REQUIRE_GT(io.encodeDataTypeBuffer(g, rawBytes, rawCfg), 0u);
  BOOST_REQUIRE_GT(rawBytes.size(), 40u);

  auto gzipChunk = [](const char * ptr, size_t len) {
      std::vector<char> out;
      z_stream s = { };
      BOOST_REQUIRE_EQUAL(deflateInit2(&s, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY), Z_OK);
      s.next_in  = reinterpret_cast<Bytef *>(const_cast<char *>(ptr));
      s.avail_in = static_cast<uInt>(len);
      unsigned char tmp[4096];
      int r = Z_OK;
      while (r != Z_STREAM_END) {
        s.next_out  = tmp;
        s.avail_out = static_cast<uInt>(sizeof(tmp));
        r           = deflate(&s, Z_FINISH);
        BOOST_REQUIRE((r == Z_OK) || (r == Z_STREAM_END));
        const size_t got = sizeof(tmp) - static_cast<size_t>(s.avail_out);
        if (got > 0) {
          out.insert(out.end(), reinterpret_cast<const char *>(tmp), reinterpret_cast<const char *>(tmp) + got);
        }
      }
      deflateEnd(&s);
      return out;
    };

  const size_t splitPos = rawBytes.size() / 2;
  std::vector<char> part1 = gzipChunk(rawBytes.data(), splitPos);
  std::vector<char> part2 = gzipChunk(rawBytes.data() + splitPos, rawBytes.size() - splitPos);
  std::vector<char> multiGz;
  multiGz.reserve(part1.size() + part2.size());
  multiGz.insert(multiGz.end(), part1.begin(), part1.end());
  multiGz.insert(multiGz.end(), part2.begin(), part2.end());

  auto multiIn = std::dynamic_pointer_cast<LatLonGrid>(io.createDataTypeFromBuffer(multiGz));
  BOOST_REQUIRE(multiIn != nullptr);
  auto& md = multiIn->getFloat2D(Constants::PrimaryDataName)->ref();
  BOOST_CHECK_CLOSE(md[0][0], 1.0f, 0.1f);
  BOOST_CHECK_CLOSE(md[0][1], 2.5f, 0.1f);
  BOOST_CHECK_EQUAL(md[1][1], static_cast<float>(Constants::MissingData));
  BOOST_CHECK_CLOSE(md[1][2], 6.5f, 0.1f);

  // 2. Truncated uncompressed HMRG file (cut mid-varName string) via FileStreamBuffer returns nullptr
  TempFileGuard truncRawTmp{ "/tmp/rtest_hmrg_trunc_varname.hmrg" };
  // Offset of varName in 2D Cart header: 6 time + 3 dims + proj(4B) + map_scale + 5 coords + xy_scale + dx/dy/dxy_scale + zhgt[0] + z_scale + 10 placeholder = 32 * 4 = 128 bytes
  const size_t truncRawSize = 128 + 6;
  BOOST_REQUIRE_GT(rawBytes.size(), truncRawSize);
  FILE * tf = std::fopen(truncRawTmp.path.c_str(), "wb");
  BOOST_REQUIRE(tf != nullptr);
  BOOST_REQUIRE_EQUAL(std::fwrite(rawBytes.data(), 1, truncRawSize, tf), truncRawSize);
  std::fclose(tf);

  FILE * rf = std::fopen(truncRawTmp.path.c_str(), "rb");
  BOOST_REQUIRE(rf != nullptr);
  FileStreamBuffer fsb(rf);
  fsb.setDataLittleEndian();
  IOConfig sCfg;
  BOOST_CHECK(io.createDataTypeFromStream(fsb, sCfg, truncRawTmp.path) == nullptr);
  std::fclose(rf);

  // 3. Cart write pre-validations reject bad NW lat, bad year, and >10000 radars with 0 bytes written
  MemoryStreamBuffer emptyBuf;
  emptyBuf.setDataLittleEndian();

  auto badLatGrid = LatLonGrid::Create("BadLat", "mm", LLH(120.0, -98.0, 0.0), t, 0.01f, 0.01f, 2, 2);
  badLatGrid->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 1.0f;
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(emptyBuf, badLatGrid));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  const Time badYearEarly(1800, 1, 1, 0, 0, 0, 0.0);
  auto badYearGrid = LatLonGrid::Create("BadYear", "mm", LLH(36.0, -98.0, 0.0), badYearEarly, 0.01f, 0.01f, 2, 2);
  badYearGrid->getFloat2D(Constants::PrimaryDataName)->ref()[0][0] = 1.0f;
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(emptyBuf, badYearGrid));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  std::string tooManyRadars;
  tooManyRadars.reserve(10001 * 5);
  for (int i = 0; i < 10001; ++i) {
    if (i > 0) { tooManyRadars += ','; }
    tooManyRadars += "KTLX";
  }
  IOConfig manyRadCfg;
  manyRadCfg.set("hmrg_radars", tooManyRadars);
  BOOST_CHECK(!HmrgLatLonGrids::writeLatLonGrids(emptyBuf, g, &manyRadCfg));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  // 4. Polar write pre-validation rejects out-of-range year with 0 bytes written
  //    (use 1800 rather than 2600 since 64-bit nanosecond system_clock wraps past 2262)
  const Time badYearPolarTime(1800, 1, 1, 0, 0, 0, 0.0);
  auto badYearPolar = RadialSet::Create("BadYearPolar", "dBZ", LLH(35.3, -97.3, 0.35), badYearPolarTime, 0.5f, 250.0f, 250.0f, 2, 2);
  badYearPolar->setRadarName("KTLX");
  badYearPolar->setVCP(212);
  badYearPolar->getFloat1D(RadialSet::Azimuth)->ref()[0] = 0.0f;
  badYearPolar->getFloat1D(RadialSet::Azimuth)->ref()[1] = 1.0f;
  BOOST_CHECK(!HmrgRadialSet::writeRadialSet(emptyBuf, badYearPolar));
  BOOST_CHECK_EQUAL(emptyBuf.getData()->size(), 0u);

  // 5. encodeDataType with compression=gz produces readable single-gzipped file and preserves config
  TempFileGuard compTmp{ "/tmp/rtest_hmrg_preserve_comp.hmrg.gz" };
  IOConfig compCfg;
  compCfg.set("filename", compTmp.path);
  compCfg.set("directfile", "true");
  compCfg.set("compression", "gz");
  compCfg.set("hmrg_var_name", "PRESERVE_COMP");
  compCfg.set("hmrg_data_scale", "10");
  compCfg.set("hmrg_missing", "-999");
  BOOST_REQUIRE(io.encodeDataType(g, compCfg));
  BOOST_CHECK_EQUAL(compCfg.get("compression"), "gz");

  IOConfig readCompCfg;
  readCompCfg.setParams(compTmp.path);
  auto compIn = std::dynamic_pointer_cast<LatLonGrid>(io.createDataType(readCompCfg));
  BOOST_REQUIRE(compIn != nullptr);
  BOOST_CHECK_CLOSE(compIn->getFloat2D(Constants::PrimaryDataName)->ref()[1][2], 6.5f, 0.1f);

  // 6. Valid year cap prevents 64-bit nanosecond system_clock overflow UB (> 2261)
  BOOST_CHECK(IOHmrg::isMRMSValidYear(2261));
  BOOST_CHECK(!IOHmrg::isMRMSValidYear(2262));
  BOOST_CHECK(!IOHmrg::isMRMSValidYear(2300));
  MemoryStreamBuffer yr2300;
  yr2300.setDataLittleEndian();
  yr2300.writeInt(2300);
  yr2300.writeInt(1);
  yr2300.writeInt(1);
  yr2300.writeInt(0);
  yr2300.writeInt(0);
  yr2300.writeInt(0);
  yr2300.seek(0);
  IOConfig yrCfg;
  BOOST_CHECK(io.createDataTypeFromStream(yr2300, yrCfg, "<year 2300>") == nullptr);

  // 7. Exact calendar days-in-month validation in StreamBuffer::readTime()
  auto makeTimeBuf = [](int y, int m, int d) {
      MemoryStreamBuffer b;
      b.setDataLittleEndian();
      b.writeInt(y);
      b.writeInt(m);
      b.writeInt(d);
      b.writeInt(0);
      b.writeInt(0);
      b.writeInt(0);
      b.seek(0);
      return b;
    };

  auto badFeb29 = makeTimeBuf(2025, 2, 29);
  BOOST_CHECK_THROW(badFeb29.readTime(), std::runtime_error);
  badFeb29.seek(0);
  BOOST_CHECK(io.createDataTypeFromStream(badFeb29, yrCfg, "<2025-02-29>") == nullptr);

  auto badFeb31 = makeTimeBuf(2025, 2, 31);
  BOOST_CHECK_THROW(badFeb31.readTime(), std::runtime_error);
  badFeb31.seek(0);
  BOOST_CHECK(io.createDataTypeFromStream(badFeb31, yrCfg, "<2025-02-31>") == nullptr);

  auto badApr31 = makeTimeBuf(2025, 4, 31);
  BOOST_CHECK_THROW(badApr31.readTime(), std::runtime_error);
  badApr31.seek(0);
  BOOST_CHECK(io.createDataTypeFromStream(badApr31, yrCfg, "<2025-04-31>") == nullptr);

  auto goodLeap = makeTimeBuf(2024, 2, 29);
  BOOST_CHECK(goodLeap.readTime() == Time(2024, 2, 29, 0, 0, 0, 0.0));

  // 8. GzipFileStreamBuffer(nullptr)::readString throws when length > 0 and returns "" for 0
  GzipFileStreamBuffer nullGz(nullptr);
  BOOST_CHECK_THROW(nullGz.readString(4), std::runtime_error);
  BOOST_CHECK_EQUAL(nullGz.readString(0), "");

  // 9. Local .gz file with a 1-bit flip in CRC32 trailer (bytes size-8..size-5) is rejected
  TempFileGuard badCrcTmp{ "/tmp/rtest_hmrg_bad_crc.hmrg.gz" };
  std::vector<char> gzBytes;
  FILE * fin = std::fopen(compTmp.path.c_str(), "rb");
  BOOST_REQUIRE(fin != nullptr);
  std::fseek(fin, 0, SEEK_END);
  const long gzLen = std::ftell(fin);
  BOOST_REQUIRE_GT(gzLen, 10L);
  std::fseek(fin, 0, SEEK_SET);
  gzBytes.resize(static_cast<size_t>(gzLen));
  BOOST_REQUIRE_EQUAL(std::fread(gzBytes.data(), 1, gzBytes.size(), fin), gzBytes.size());
  std::fclose(fin);

  gzBytes[gzBytes.size() - 8] ^= 0x01; // flip 1 bit in gzip CRC32 trailer
  FILE * fout = std::fopen(badCrcTmp.path.c_str(), "wb");
  BOOST_REQUIRE(fout != nullptr);
  BOOST_REQUIRE_EQUAL(std::fwrite(gzBytes.data(), 1, gzBytes.size(), fout), gzBytes.size());
  std::fclose(fout);

  IOConfig badCrcCfg;
  badCrcCfg.setParams(badCrcTmp.path);
  BOOST_CHECK(io.createDataType(badCrcCfg) == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
