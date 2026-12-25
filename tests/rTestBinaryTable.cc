// Add this at top for any BOOST test
#include "rBOOSTTest.h"

#include "rBinaryTable.h"
#include "rBinaryIO.h"
#include "rFusionBinaryTable.h"
#include "rMergerBinaryTable.h"
#include "rWindBinaryTable.h"
#include "rIONetcdf.h"
#include "rNetcdfBinaryTable.h"
#include "rConstants.h"
#include "rTime.h"
#include "rLLH.h"

#include <netcdf.h>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

using namespace rapio;

BOOST_AUTO_TEST_SUITE(_BinaryTable_)

/** Write a generic BinaryTable out to netcdf, read it back, and verify
*  that the globals and each supported column type survive the trip. */
BOOST_AUTO_TEST_CASE(_BinaryTable_Netcdf_RoundTrip)
{
  auto table = std::make_shared<BinaryTable>();

  table->setTypeName("TestType");
  table->setTime(Time(1609459200, 0.25));
  table->setLocation(LLH(35.333, -97.277, 0.4));

  const float missing = static_cast<float>(Constants::MissingData);

  std::vector<float> floats = { 1.0f, missing, -3.5f };
  std::vector<unsigned short> ushorts = { 10, 20, 65535 };
  std::vector<unsigned char> uchars   = { 0, 127, 255 };
  std::vector<std::string> strings    = { "alpha", "", "gamma" };

  table->addColumn("FloatCol", "dBZ", floats);
  table->addColumn("UShortCol", "meters", ushorts);
  table->addColumn("UCharCol", "count", uchars);
  table->addColumn("StringCol", "text", strings);

  const std::string filename = "test_binarytable_roundtrip.nc";
  int ncid = -1;

  // 1. Write it out
  BOOST_REQUIRE_EQUAL(nc_create(filename.c_str(), NC_CLOBBER | NC_NETCDF4, &ncid), NC_NOERR);

  NetcdfBinaryTable writer;
  IOConfig keys;

  BOOST_REQUIRE(writer.writeNETCDF(ncid, table, keys));
  BOOST_REQUIRE_EQUAL(nc_close(ncid), NC_NOERR);

  // 2. Read it back
  BOOST_REQUIRE_EQUAL(nc_open(filename.c_str(), NC_NOWRITE, &ncid), NC_NOERR);

  NetcdfBinaryTable reader;
  auto read = reader.readNETCDF(ncid, keys);

  BOOST_REQUIRE_EQUAL(nc_close(ncid), NC_NOERR);
  BOOST_REQUIRE(read != nullptr);

  auto rt = std::dynamic_pointer_cast<BinaryTable>(read);

  BOOST_REQUIRE(rt != nullptr);

  // 3. Globals should round trip
  BOOST_CHECK_EQUAL(rt->getTypeName(), "TestType");
  BOOST_CHECK_EQUAL(rt->getDataType(), "BinaryTable");
  BOOST_CHECK_EQUAL(rt->getTime().getSecondsSinceEpoch(), (time_t) 1609459200);

  // 4. Table layout should round trip
  auto info = rt->getTableInfo();

  BOOST_REQUIRE_EQUAL(info.size(), (size_t) 1);
  BOOST_CHECK_EQUAL(info[0].name, "rows");
  BOOST_CHECK_EQUAL(info[0].size, floats.size());
  BOOST_REQUIRE_EQUAL(info[0].columnNames.size(), (size_t) 4);
  BOOST_CHECK_EQUAL(info[0].columnNames[0], "FloatCol");
  BOOST_CHECK_EQUAL(info[0].columnNames[1], "UShortCol");
  BOOST_CHECK_EQUAL(info[0].columnNames[2], "UCharCol");
  BOOST_CHECK_EQUAL(info[0].columnNames[3], "StringCol");
  BOOST_CHECK_EQUAL(info[0].columnTypes[0], "float");
  BOOST_CHECK_EQUAL(info[0].columnTypes[1], "ushort");
  BOOST_CHECK_EQUAL(info[0].columnTypes[2], "uchar");
  BOOST_CHECK_EQUAL(info[0].columnTypes[3], "string");
  BOOST_CHECK_EQUAL(info[0].columnUnits[0], "dBZ");
  BOOST_CHECK_EQUAL(info[0].columnUnits[3], "text");

  // 5. Column data should round trip exactly
  auto rFloats  = rt->getFloatVector("FloatCol");
  auto rUshorts = rt->getUShortVector("UShortCol");
  auto rUchars  = rt->getUCharVector("UCharCol");
  auto rStrings = rt->getStringVector("StringCol");

  BOOST_REQUIRE_EQUAL(rFloats.size(), floats.size());
  BOOST_REQUIRE_EQUAL(rUshorts.size(), ushorts.size());
  BOOST_REQUIRE_EQUAL(rUchars.size(), uchars.size());
  BOOST_REQUIRE_EQUAL(rStrings.size(), strings.size());

  for (size_t i = 0; i < floats.size(); ++i) {
    BOOST_CHECK_EQUAL(rFloats[i], floats[i]);
  }
  for (size_t i = 0; i < ushorts.size(); ++i) {
    BOOST_CHECK_EQUAL(rUshorts[i], ushorts[i]);
  }
  for (size_t i = 0; i < uchars.size(); ++i) {
    BOOST_CHECK_EQUAL((int) rUchars[i], (int) uchars[i]);
  }
  for (size_t i = 0; i < strings.size(); ++i) {
    BOOST_CHECK_EQUAL(rStrings[i], strings[i]);
  }

  remove(filename.c_str());
}

BOOST_AUTO_TEST_CASE(_BinaryTable_MagicValidation)
{
  // 1. Arbitrary wrong magic must be rejected by BinaryTable::readBlock.
  const std::string badMagicFile = "test_bt_bad_magic.raw";
  {
    FILE * fp = fopen(badMagicFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_REQUIRE(BinaryIO::write_string8("NOPE", fp));
    BOOST_REQUIRE(BinaryIO::write_type<size_t>(size_t(1), fp));
    BOOST_REQUIRE(BinaryIO::write_string8("BinaryTable", fp));
    fclose(fp);
  }
  {
    BinaryTable bt;
    FILE * fp = fopen(badMagicFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(!bt.readBlock(badMagicFile, fp));
    fclose(fp);
  }
  remove(badMagicFile.c_str());

  // 2. FusionBinaryTable ("W2-F") must be accepted by FusionBinaryTable
  //    and rejected by WindBinaryTable ("W2-WIND") and WObsBinaryTable ("W2-W").
  const std::string fusionFile = "test_bt_fusion.raw";
  {
    FusionBinaryTable ft;
    ft.setString("Radarname", "KTLX");
    ft.setString("Typename", "Reflectivity");
    ft.setUnits("dBZ");
    FILE * fp = fopen(fusionFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_REQUIRE(ft.writeBlock(fp));
    fclose(fp);
  }
  {
    FusionBinaryTable ft;
    FILE * fp = fopen(fusionFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(ft.readBlock(fusionFile, fp));
    fclose(fp);
  }
  {
    WindBinaryTable wt;
    FILE * fp = fopen(fusionFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(!wt.readBlock(fusionFile, fp));
    fclose(fp);
  }
  {
    WObsBinaryTable wobs;
    FILE * fp = fopen(fusionFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(!wobs.readBlock(fusionFile, fp));
    fclose(fp);
  }
  remove(fusionFile.c_str());

  // 3. Level-3 RObsBinaryTable ("W2-W-R") vs Level-2 WObsBinaryTable ("W2-W").
  const std::string robsFile = "test_bt_robs.raw";
  const std::string wobsFile = "test_bt_wobs.raw";
  {
    RObsBinaryTable rt;
    FILE * fp = fopen(robsFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_REQUIRE(rt.writeBlock(fp));
    fclose(fp);
  }
  {
    WObsBinaryTable wobs;
    FILE * fp = fopen(wobsFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_REQUIRE(wobs.writeBlock(fp));
    fclose(fp);
  }
  {
    RObsBinaryTable rt;
    FILE * fp = fopen(robsFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(rt.readBlock(robsFile, fp));
    fclose(fp);
  }
  {
    RObsBinaryTable rt;
    FILE * fp = fopen(wobsFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(!rt.readBlock(wobsFile, fp));
    fclose(fp);
  }
  remove(robsFile.c_str());
  remove(wobsFile.c_str());
}

BOOST_AUTO_TEST_CASE(_WindBinaryTable_RoundTrip)
{
  const std::string filename = "test_wind_roundtrip.raw";

  WindBinaryTable wt;
  wt.setString("Radarname", "KTLX");
  wt.setString("Typename", "Wind");
  wt.setUnits("m/s");
  wt.setLong("xBase", 10);
  wt.setLong("yBase", 20);
  wt.setLocation(LLH(35.2, -97.4, 0.35f));
  wt.setTime(Time(1700000000, 0.25));

  wt.add(1.0f, 2.0f, 0.5f, 10.0f, -5.0f, 1, 2, 0);
  wt.add(1.5f, 2.5f, 0.25f, 12.0f, -3.0f, 3, 4, 1);
  wt.add(2.0f, 3.0f, -0.5f, 14.0f, -1.0f, 5, 6, 2);

  wt.addMissing(7, 8, 0, 4);
  wt.addMissing(9, 10, 1, 2);

  {
    FILE * fp = fopen(filename.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_REQUIRE(wt.writeBlock(fp));
    fclose(fp);
  }

  WindBinaryTable rt;
  {
    FILE * fp = fopen(filename.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_REQUIRE(rt.readBlock(filename, fp));
    fclose(fp);
  }

  std::string radarName, typeName;
  long xBase = 0, yBase = 0;
  rt.getString("Radarname", radarName);
  rt.getString("Typename", typeName);
  rt.getLong("xBase", xBase);
  rt.getLong("yBase", yBase);

  BOOST_CHECK_EQUAL(radarName, "KTLX");
  BOOST_CHECK_EQUAL(typeName, "Wind");
  BOOST_CHECK_EQUAL(rt.getUnits(), "m/s");
  BOOST_CHECK_EQUAL(xBase, 10L);
  BOOST_CHECK_EQUAL(yBase, 20L);
  BOOST_CHECK_CLOSE(rt.getLocation().getLatitudeDeg(), 35.2, 1e-4);
  BOOST_CHECK_CLOSE(rt.getLocation().getLongitudeDeg(), -97.4, 1e-4);
  BOOST_CHECK_CLOSE(rt.getLocation().getHeightKM(), 0.35, 1e-4);
  BOOST_CHECK_EQUAL(rt.getTime().getSecondsSinceEpoch(), (time_t) 1700000000);
  BOOST_CHECK_CLOSE(rt.getTime().getFractional(), 0.25, 1e-4);

  BOOST_CHECK_EQUAL(rt.getValueSize(), (size_t) 3);
  BOOST_CHECK_EQUAL(rt.getMissingSize(), (size_t) 2);

  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myXs.begin(), rt.myXs.end(), wt.myXs.begin(), wt.myXs.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myYs.begin(), rt.myYs.end(), wt.myYs.begin(), wt.myYs.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myZs.begin(), rt.myZs.end(), wt.myZs.begin(), wt.myZs.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myM11.begin(), rt.myM11.end(), wt.myM11.begin(), wt.myM11.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myM22.begin(), rt.myM22.end(), wt.myM22.begin(), wt.myM22.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myM12.begin(), rt.myM12.end(), wt.myM12.begin(), wt.myM12.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myP1.begin(), rt.myP1.end(), wt.myP1.begin(), wt.myP1.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myP2.begin(), rt.myP2.end(), wt.myP2.begin(), wt.myP2.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myXMissings.begin(), rt.myXMissings.end(), wt.myXMissings.begin(), wt.myXMissings.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myYMissings.begin(), rt.myYMissings.end(), wt.myYMissings.begin(), wt.myYMissings.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myZMissings.begin(), rt.myZMissings.end(), wt.myZMissings.begin(), wt.myZMissings.end());
  BOOST_CHECK_EQUAL_COLLECTIONS(rt.myLMissings.begin(), rt.myLMissings.end(), wt.myLMissings.begin(), wt.myLMissings.end());

  remove(filename.c_str());
}

BOOST_AUTO_TEST_CASE(_WindBinaryTable_CorruptAndTruncated)
{
  auto writeWindHeader = [](FILE * fp, size_t valueSize, size_t missingSize) {
    BinaryIO::write_string8("W2-WIND", fp);
    BinaryIO::write_type<size_t>(size_t(1), fp); // BinaryTable version
    BinaryIO::write_string8("WindBinaryTable", fp);
    BinaryIO::write_type<size_t>(size_t(1), fp); // WindBinaryTable version
    BinaryIO::write_type<char>(char(0), fp);     // missingMode
    BinaryIO::write_string8("KTLX", fp);
    BinaryIO::write_string8("Wind", fp);
    BinaryIO::write_string8("m/s", fp);
    BinaryIO::write_type<long>(0L, fp);
    BinaryIO::write_type<long>(0L, fp);
    BinaryIO::write_type<double>(35.0, fp);
    BinaryIO::write_type<double>(-97.0, fp);
    BinaryIO::write_type<float>(0.3f, fp);
    BinaryIO::write_type<time_t>(time_t(1700000000), fp);
    BinaryIO::write_type<double>(0.0, fp);
    BinaryIO::write_type<size_t>(valueSize, fp);
    BinaryIO::write_type<size_t>(missingSize, fp);
  };

  // A. Truncated header (stops right after WindBinaryTable version).
  const std::string truncFile = "test_wind_trunc.raw";
  {
    FILE * fp = fopen(truncFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    BinaryIO::write_string8("W2-WIND", fp);
    BinaryIO::write_type<size_t>(size_t(1), fp);
    BinaryIO::write_string8("WindBinaryTable", fp);
    BinaryIO::write_type<size_t>(size_t(1), fp);
    fclose(fp);
  }
  {
    WindBinaryTable wt;
    FILE * fp = fopen(truncFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(!wt.readBlock(truncFile, fp));
    fclose(fp);
  }
  remove(truncFile.c_str());

  // B. Mismatched header count (myValueSize = 2) vs empty serialized vectors.
  const std::string mismatchFile = "test_wind_mismatch.raw";
  {
    FILE * fp = fopen(mismatchFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    writeWindHeader(fp, 2, 0);
    std::vector<short> emptyShort;
    std::vector<char> emptyChar;
    std::vector<float> emptyFloat;
    BinaryIO::write_vector("X", emptyShort, fp);
    BinaryIO::write_vector("Y", emptyShort, fp);
    BinaryIO::write_vector("Z", emptyChar, fp);
    BinaryIO::write_vector("M11", emptyFloat, fp);
    BinaryIO::write_vector("M22", emptyFloat, fp);
    BinaryIO::write_vector("M12", emptyFloat, fp);
    BinaryIO::write_vector("P1", emptyFloat, fp);
    BinaryIO::write_vector("P2", emptyFloat, fp);
    BinaryIO::write_vector("Xm", emptyShort, fp);
    BinaryIO::write_vector("Ym", emptyShort, fp);
    BinaryIO::write_vector("Zm", emptyChar, fp);
    BinaryIO::write_vector("Lm", emptyShort, fp);
    fclose(fp);
  }
  {
    WindBinaryTable wt;
    FILE * fp = fopen(mismatchFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK(!wt.readBlock(mismatchFile, fp));
    fclose(fp);
  }
  remove(mismatchFile.c_str());

  // C. Absurd header size (OOM trigger in unpatched code via redundant resize()).
  const std::string hugeFile = "test_wind_huge.raw";
  {
    FILE * fp = fopen(hugeFile.c_str(), "wb");
    BOOST_REQUIRE(fp != nullptr);
    writeWindHeader(fp, static_cast<size_t>(0x1000000000ULL), 0);
    fclose(fp);
  }
  {
    WindBinaryTable wt;
    FILE * fp = fopen(hugeFile.c_str(), "rb");
    BOOST_REQUIRE(fp != nullptr);
    BOOST_CHECK_NO_THROW(BOOST_CHECK(!wt.readBlock(hugeFile, fp)));
    fclose(fp);
  }
  remove(hugeFile.c_str());
}

BOOST_AUTO_TEST_CASE(_IONetcdf_StringAndDoubleAttributes)
{
  const std::string filename = "test_ionetcdf_attrs.nc";
  int ncid  = -1;
  int dimid = -1;
  int varid = -1;

  BOOST_REQUIRE_EQUAL(nc_create(filename.c_str(), NC_CLOBBER | NC_NETCDF4, &ncid), NC_NOERR);
  BOOST_REQUIRE_EQUAL(nc_def_dim(ncid, "x", 2, &dimid), NC_NOERR);
  BOOST_REQUIRE_EQUAL(nc_def_var(ncid, "var1", NC_FLOAT, 1, &dimid, &varid), NC_NOERR);

  // Variable-level NC_DOUBLE attribute (repros HIGH #102 missing varid in case NC_DOUBLE).
  const double varDouble = 3.14159265;
  BOOST_REQUIRE_EQUAL(nc_put_att_double(ncid, varid, "VarDouble", NC_DOUBLE, 1, &varDouble), NC_NOERR);

  // Scalar NC_STRING attribute (len = 1).
  const char * singleStr = "hello";
  BOOST_REQUIRE_EQUAL(nc_put_att_string(ncid, NC_GLOBAL, "SingleStr", 1, &singleStr), NC_NOERR);

  // Empty NC_STRING attribute (len = 0).
  BOOST_REQUIRE_EQUAL(nc_put_att_string(ncid, NC_GLOBAL, "EmptyStr", 0, nullptr), NC_NOERR);

  // Multi-element NC_STRING attribute (len = 8) — stack buffer overflow in unpatched code (#006).
  const char * multiStr[8] = { "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7" };
  BOOST_REQUIRE_EQUAL(nc_put_att_string(ncid, NC_GLOBAL, "MultiStr", 8, multiStr), NC_NOERR);

  BOOST_REQUIRE_EQUAL(nc_close(ncid), NC_NOERR);

  BOOST_REQUIRE_EQUAL(nc_open(filename.c_str(), NC_NOWRITE, &ncid), NC_NOERR);
  BOOST_REQUIRE_EQUAL(nc_inq_varid(ncid, "var1", &varid), NC_NOERR);

  auto varAttrs = std::make_shared<DataAttributeList>();
  IONetcdf::getAttributes(ncid, varid, varAttrs);
  double readDouble = 0.0;
  BOOST_CHECK(varAttrs->getDouble("VarDouble", readDouble));
  BOOST_CHECK_CLOSE(readDouble, varDouble, 1e-6);

  auto globalAttrs = std::make_shared<DataAttributeList>();
  IONetcdf::getAttributes(ncid, NC_GLOBAL, globalAttrs);
  std::string readSingle;
  BOOST_CHECK(globalAttrs->getString("SingleStr", readSingle));
  BOOST_CHECK_EQUAL(readSingle, "hello");
  std::string readTmp;
  BOOST_CHECK(!globalAttrs->getString("MultiStr", readTmp));
  BOOST_CHECK(!globalAttrs->getString("EmptyStr", readTmp));

  BOOST_REQUIRE_EQUAL(nc_close(ncid), NC_NOERR);
  remove(filename.c_str());
}

BOOST_AUTO_TEST_SUITE_END()
