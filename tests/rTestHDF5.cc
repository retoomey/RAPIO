// Add this at top for any BOOST test
#include "rBOOSTTest.h"

#include "rIOHDF5.h"
#include "rHDF5Attribute.h"
#include "rHDF5DataSet.h"
#include "rHDF5DataSpace.h"
#include "rHDF5DataType.h"
#include "rHDF5Group.h"
#include "rODIMDataHandler.h"

#include "rConstants.h"
#include "rConfig.h"
#include "rConfigIODataType.h"
#include "rDataFilter.h"
#include "rIOConfig.h"
#include "rMultiDataType.h"
#include "rPTreeData.h"
#include "rRadialSet.h"
#include "rURLRecognizer.h"
#include "config.h"

#include <hdf5.h>
#include <zlib.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace rapio;
using namespace hdflib;

namespace
{
struct TempFileGuard {
  std::string path;
  explicit TempFileGuard(std::string p) : path(std::move(p)) { }
  ~TempFileGuard() { std::remove(path.c_str()); }
};

void
writeScalarAttr(hid_t loc, const char * name, hid_t fileType, hid_t memType, const void * val)
{
  hid_t space = H5Screate(H5S_SCALAR);
  BOOST_REQUIRE_GE(space, 0);
  hid_t attr = H5Acreate2(loc, name, fileType, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  BOOST_REQUIRE_GE(H5Awrite(attr, memType, val), 0);
  H5Aclose(attr);
  H5Sclose(space);
}

void
writeDoubleAttr(hid_t loc, const char * name, double val)
{
  writeScalarAttr(loc, name, H5T_IEEE_F64LE, H5T_NATIVE_DOUBLE, &val);
}

void
writeFloatAttr(hid_t loc, const char * name, float val)
{
  writeScalarAttr(loc, name, H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, &val);
}

void
writeInt32Attr(hid_t loc, const char * name, int val)
{
  writeScalarAttr(loc, name, H5T_STD_I32LE, H5T_NATIVE_INT, &val);
}

void
writeDoubleArrayAttr(hid_t loc, const char * name, const std::vector<double>& vals)
{
  hsize_t dim = vals.size();
  hid_t space = H5Screate_simple(1, &dim, nullptr);
  BOOST_REQUIRE_GE(space, 0);
  hid_t attr = H5Acreate2(loc, name, H5T_IEEE_F64LE, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  BOOST_REQUIRE_GE(H5Awrite(attr, H5T_NATIVE_DOUBLE, vals.data()), 0);
  H5Aclose(attr);
  H5Sclose(space);
}

void
writeFloatArrayAttr(hid_t loc, const char * name, const std::vector<float>& vals)
{
  hsize_t dim = vals.size();
  hid_t space = H5Screate_simple(1, &dim, nullptr);
  BOOST_REQUIRE_GE(space, 0);
  hid_t attr = H5Acreate2(loc, name, H5T_IEEE_F32LE, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  BOOST_REQUIRE_GE(H5Awrite(attr, H5T_NATIVE_FLOAT, vals.data()), 0);
  H5Aclose(attr);
  H5Sclose(space);
}

void
writeFixedStringAttr(hid_t loc, const char * name, const std::string& val)
{
  hid_t space = H5Screate(H5S_SCALAR);
  BOOST_REQUIRE_GE(space, 0);
  hid_t strType = H5Tcopy(H5T_C_S1);
  BOOST_REQUIRE_GE(strType, 0);
  BOOST_REQUIRE_GE(H5Tset_size(strType, val.size() + 1), 0);
  BOOST_REQUIRE_GE(H5Tset_strpad(strType, H5T_STR_NULLTERM), 0);
  hid_t attr = H5Acreate2(loc, name, strType, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  BOOST_REQUIRE_GE(H5Awrite(attr, strType, val.c_str()), 0);
  H5Aclose(attr);
  H5Tclose(strType);
  H5Sclose(space);
}

void
writeSpacePaddedStringAttr(hid_t loc, const char * name, const std::string& val, size_t width)
{
  std::string padded = val;
  if (padded.size() < width) {
    padded.append(width - padded.size(), ' ');
  }
  hid_t space = H5Screate(H5S_SCALAR);
  BOOST_REQUIRE_GE(space, 0);
  hid_t strType = H5Tcopy(H5T_C_S1);
  BOOST_REQUIRE_GE(strType, 0);
  BOOST_REQUIRE_GE(H5Tset_size(strType, width), 0);
  BOOST_REQUIRE_GE(H5Tset_strpad(strType, H5T_STR_SPACEPAD), 0);
  hid_t attr = H5Acreate2(loc, name, strType, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  BOOST_REQUIRE_GE(H5Awrite(attr, strType, padded.data()), 0);
  H5Aclose(attr);
  H5Tclose(strType);
  H5Sclose(space);
}

void
writeMultiElementFixedStringAttr(hid_t loc, const char * name, const char * a, const char * b)
{
  const size_t width = 4;
  hsize_t dim = 2;
  hid_t space = H5Screate_simple(1, &dim, nullptr);
  BOOST_REQUIRE_GE(space, 0);
  hid_t strType = H5Tcopy(H5T_C_S1);
  BOOST_REQUIRE_GE(strType, 0);
  BOOST_REQUIRE_GE(H5Tset_size(strType, width), 0);
  BOOST_REQUIRE_GE(H5Tset_strpad(strType, H5T_STR_NULLTERM), 0);
  hid_t attr = H5Acreate2(loc, name, strType, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  char buf[8] = {};
  std::snprintf(buf, width, "%s", a);
  std::snprintf(buf + width, width, "%s", b);
  BOOST_REQUIRE_GE(H5Awrite(attr, strType, buf), 0);
  H5Aclose(attr);
  H5Tclose(strType);
  H5Sclose(space);
}

void
writeVarStringAttr(hid_t loc, const char * name, const char * val)
{
  hid_t space = H5Screate(H5S_SCALAR);
  BOOST_REQUIRE_GE(space, 0);
  hid_t strType = H5Tcopy(H5T_C_S1);
  BOOST_REQUIRE_GE(strType, 0);
  BOOST_REQUIRE_GE(H5Tset_size(strType, H5T_VARIABLE), 0);
  hid_t attr = H5Acreate2(loc, name, strType, space, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(attr, 0);
  BOOST_REQUIRE_GE(H5Awrite(attr, strType, &val), 0);
  H5Aclose(attr);
  H5Tclose(strType);
  H5Sclose(space);
}

template <typename T>
void
writeDataset2D(hid_t loc, const char * name, hid_t fileType, hid_t memType,
  hsize_t rows, hsize_t cols, const std::vector<T>& vals)
{
  BOOST_REQUIRE_EQUAL(vals.size(), static_cast<size_t>(rows * cols));
  hsize_t dims[2] = { rows, cols };
  hid_t space = H5Screate_simple(2, dims, nullptr);
  BOOST_REQUIRE_GE(space, 0);
  hid_t dset = H5Dcreate2(loc, name, fileType, space, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(dset, 0);
  BOOST_REQUIRE_GE(H5Dwrite(dset, memType, H5S_ALL, H5S_ALL, H5P_DEFAULT, vals.data()), 0);
  H5Dclose(dset);
  H5Sclose(space);
}

std::shared_ptr<DataType>
readWithIOHDF5(const std::string& urlOrPath, IOConfig cfg)
{
  IOHDF5 io;
  io.initialize();
  cfg.setParams(urlOrPath);
  return io.createDataType(cfg);
}

std::shared_ptr<DataType>
readWithIOHDF5(const std::string& urlOrPath)
{
  IOConfig cfg;
  return readWithIOHDF5(urlOrPath, cfg);
}
} // namespace

BOOST_AUTO_TEST_SUITE(_HDF5_)

BOOST_AUTO_TEST_CASE(_HDF5_Wrapper_TypeConversion_Strings_And_Move)
{
  const std::string fname = "test_hdf5_wrappers.h5";
  TempFileGuard guard(fname);

  hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  writeInt32Attr(file, "i32_val", 360);
  writeFloatAttr(file, "f32_val", 1.25f);
  writeFloatArrayAttr(file, "f32_arr", { 0.5f, 1.5f, 2.5f });
  writeFixedStringAttr(file, "fixed_str", "ODIM_H5/V2_4");
  writeVarStringAttr(file, "vlen_str", "hello_vlen");
  writeVarStringAttr(file, "vlen_null", nullptr);

  hid_t sub = H5Gcreate2(file, "child_grp", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(sub, 0);
  H5Gclose(sub);
  H5Fclose(file);

  file = H5Fopen(fname.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  // Verify IOHDF5::isObjectExists links and works
  BOOST_CHECK(IOHDF5::isObjectExists(file, "child_grp"));
  BOOST_CHECK(!IOHDF5::isObjectExists(file, "does_not_exist"));

  {
    HDF5Group root(file, "/");

    // 32-bit int into size_t and long (must not leave upper bytes as stack garbage)
    size_t szVal = 999999;
    BOOST_REQUIRE(root.getAttribute("i32_val", &szVal));
    BOOST_CHECK_EQUAL(szVal, 360u);

    long lVal = -1;
    BOOST_REQUIRE(root.getAttribute("i32_val", &lVal));
    BOOST_CHECK_EQUAL(lVal, 360L);

    // 32-bit float into double
    double dVal = -1.0;
    BOOST_REQUIRE(root.getAttribute("f32_val", &dVal));
    BOOST_CHECK_CLOSE(dVal, 1.25, 1e-6);

    // 32-bit float array into std::vector<double>
    std::vector<double> dArr;
    BOOST_REQUIRE(getAttributeValues(root.getId(), "f32_arr", dArr));
    BOOST_REQUIRE_EQUAL(dArr.size(), 3u);
    BOOST_CHECK_CLOSE(dArr[0], 0.5, 1e-6);
    BOOST_CHECK_CLOSE(dArr[1], 1.5, 1e-6);
    BOOST_CHECK_CLOSE(dArr[2], 2.5, 1e-6);

    // Missing attribute returns false and leaves default untouched
    double missingDefault = 42.0;
    BOOST_CHECK(!root.getAttribute("nonexistent", &missingDefault));
    BOOST_CHECK_CLOSE(missingDefault, 42.0, 1e-9);

    // Fixed-length and variable-length strings (including NULL vlen)
    std::string sVal;
    BOOST_REQUIRE(root.getAttribute("fixed_str", sVal));
    BOOST_CHECK_EQUAL(sVal, "ODIM_H5/V2_4");

    BOOST_REQUIRE(root.getAttribute("vlen_str", sVal));
    BOOST_CHECK_EQUAL(sVal, "hello_vlen");

    sVal = "sentinel";
    BOOST_REQUIRE(root.getAttribute("vlen_null", sVal));
    BOOST_CHECK(sVal.empty());

    // Move semantics & re-open
    HDF5Group movedGroup = root.getSubGroup("child_grp");
    BOOST_CHECK_GE(movedGroup.getId(), 0);
    HDF5Group movedAgain(std::move(movedGroup));
    BOOST_CHECK_LT(movedGroup.getId(), 0);
    BOOST_CHECK_GE(movedAgain.getId(), 0);
    BOOST_CHECK(movedAgain.open(file, "/"));
  }

  H5Fclose(file);
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_V24_PVOL_AllFixes)
{
  const std::string fname = "test_odim_v24.h5";
  TempFileGuard guard(fname);

  hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

  hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeFixedStringAttr(what, "object", "PVOL");
  writeFixedStringAttr(what, "source", "PLC:TestSite,NOD:ktest_no_info");
  writeFixedStringAttr(what, "date", "20240501");
  writeFixedStringAttr(what, "time", "120000");
  H5Gclose(what);

  hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleAttr(where, "lat", 35.5);
  writeDoubleAttr(where, "lon", -97.5);
  writeDoubleAttr(where, "height", 350.0);
  H5Gclose(where);

  hid_t how = H5Gcreate2(file, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleAttr(how, "beamwH", 0.9);
  H5Gclose(how);

  // dataset1: LATER time (12:02:00), 4 rays crossing 359.5 -> 0.5 boundary
  // Earliest timestamp is ray index 2 (12:02:00.000), misleading a1gate = 1
  {
    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    writeFixedStringAttr(dwhat, "startdate", "20240501");
    writeFixedStringAttr(dwhat, "starttime", "120200");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 1); // Intentionally misleading
    writeDoubleAttr(dwhere, "elangle", 1.5);
    writeInt32Attr(dwhere, "nbins", 3);
    writeInt32Attr(dwhere, "nrays", 4);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    writeDoubleAttr(dwhere, "rstart", 0.5);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 359.5, 0.5, 1.5, 2.5 });
    // Epoch for 2024-05-01 12:02:00 UTC = 1714564920
    writeDoubleArrayAttr(dhow, "startT", {
      1714564920.200,
      1714564920.300,
      1714564920.000, // Earliest -> ray index 2
      1714564920.100
    });
    writeDoubleAttr(dhow, "NI", 28.5);
    writeFixedStringAttr(dhow, "malfunc", "True");
    H5Gclose(dhow);

    // data1: uint8 DBZH with gain=0.5, offset=-32.0, nodata=255, undetect=0
    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    writeDoubleAttr(d1w, "gain", 0.5);
    writeDoubleAttr(d1w, "offset", -32.0);
    writeDoubleAttr(d1w, "nodata", 255.0);
    writeDoubleAttr(d1w, "undetect", 0.0);
    H5Gclose(d1w);
    std::vector<unsigned char> dbzh = {
      100, 0, 255,  // ri=0 (az 359.5)
      110, 120, 0,  // ri=1 (az 0.5)
      124, 255, 0,  // ri=2 (az 1.5) <- first radiated ray (r=0)
      130, 140, 150 // ri=3 (az 2.5)
    };
    writeDataset2D(d1, "data", H5T_STD_U8LE, H5T_NATIVE_UCHAR, 4, 3, dbzh);
    H5Gclose(d1);

    // data2: float32 RHOHV with nodata=NaN and omitted undetect
    hid_t d2 = H5Gcreate2(ds, "data2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d2w = H5Gcreate2(d2, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d2w, "quantity", "RHOHV");
    writeDoubleAttr(d2w, "gain", 1.0);
    writeDoubleAttr(d2w, "offset", 0.0);
    writeDoubleAttr(d2w, "nodata", std::numeric_limits<double>::quiet_NaN());
    H5Gclose(d2w);
    const float nanF = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> rho = {
      0.95f, 0.0f, nanF, // ri=0
      0.96f, 0.97f, 0.98f,
      0.975f, nanF, 0.5f, // ri=2 (r=0)
      0.99f, 0.91f, 0.85f
    };
    writeDataset2D(d2, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 4, 3, rho);
    H5Gclose(d2);

    // data3: bad moment (1D dataset) - must be skipped without aborting valid moments
    hid_t d3 = H5Gcreate2(ds, "data3", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d3w = H5Gcreate2(d3, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d3w, "quantity", "BAD1D");
    H5Gclose(d3w);
    hsize_t oneDim = 3;
    hid_t badSpace = H5Screate_simple(1, &oneDim, nullptr);
    hid_t badDs = H5Dcreate2(d3, "data", H5T_STD_I32LE, badSpace, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    H5Dclose(badDs);
    H5Sclose(badSpace);
    H5Gclose(d3);

    H5Gclose(ds);
  }

  // dataset2: non-SCAN product (must be skipped cleanly)
  {
    hid_t ds = H5Gcreate2(file, "dataset2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "COMP");
    writeFixedStringAttr(dwhat, "startdate", "20240501");
    writeFixedStringAttr(dwhat, "starttime", "115900");
    H5Gclose(dwhat);
    H5Gclose(ds);
  }

  // dataset3: EARLIER time (12:00:00) after numbering gap; nodata omitted, undetect=0
  {
    hid_t ds = H5Gcreate2(file, "dataset3", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    writeFixedStringAttr(dwhat, "startdate", "20240501");
    writeFixedStringAttr(dwhat, "starttime", "120000");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 0);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 2);
    writeInt32Attr(dwhere, "nrays", 2);
    writeDoubleAttr(dwhere, "rscale", 500.0);
    writeDoubleAttr(dwhere, "rstart", 0.0);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 0.0, 180.0 });
    H5Gclose(dhow);

    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "TH");
    writeDoubleAttr(d1w, "gain", 1.0);
    writeDoubleAttr(d1w, "offset", 0.0);
    writeDoubleAttr(d1w, "undetect", 0.0);
    // Intentionally omit 'nodata'
    H5Gclose(d1w);
    std::vector<int> th = { 0, 25, 30, 0 };
    writeDataset2D(d1, "data", H5T_STD_I32LE, H5T_NATIVE_INT, 2, 2, th);
    H5Gclose(d1);

    H5Gclose(ds);
  }

  H5Fclose(file);

  // Verify *.h5 URL recognition rule from RAPIOConfig/rapiosettings.xml
  const std::string settingsPath = std::string(SOURCE_PATH) + "/RAPIOConfig/rapiosettings.xml";
  auto settingsDoc = IODataType::read<PTreeData>(settingsPath, "xml");
  BOOST_REQUIRE(settingsDoc != nullptr);
  BOOST_REQUIRE(ConfigIODataType::readSettings(settingsDoc));
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("file:///tmp/" + fname), "hdf5");

  // Read via valid file:///abs/path URL to verify URL::getPath() fix
  const std::string absPath = std::filesystem::absolute(fname).string();
  std::shared_ptr<DataType> dt = readWithIOHDF5("file://" + absPath);
  BOOST_REQUIRE(dt != nullptr);
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);
  BOOST_REQUIRE(multi != nullptr);
  // Expect 3 valid moments: dataset3/data1 (12:00), dataset1/data1 (12:02), dataset1/data2 (12:02)
  BOOST_REQUIRE_EQUAL(multi->size(), 3u);

  // 1) First item must be dataset3 (earlier timestamp 12:00:00)
  auto rs0 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0));
  BOOST_REQUIRE(rs0 != nullptr);
  BOOST_CHECK_EQUAL(rs0->getRadarName(), "KTEST_NO_INFO");
  BOOST_CHECK_CLOSE(rs0->getElevationDegs(), 0.5f, 1e-4);
  const auto& v0 = rs0->getFloat2DRef();
  // Omitted nodata must NOT turn undetect=0 into DataUnavailable!
  BOOST_CHECK_EQUAL(v0[0][0], Constants::MissingData);
  BOOST_CHECK_CLOSE(v0[0][1], 25.0f, 1e-4);
  // Empty radar_msg should not be written
  std::string msgVal;
  BOOST_CHECK(!rs0->getString("ODIM_H5_radar_msg-value", msgVal));

  // 2) Second item: dataset1/data1 (DBZH)
  auto rs1 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(1));
  BOOST_REQUIRE(rs1 != nullptr);
  BOOST_CHECK_CLOSE(rs1->getElevationDegs(), 1.5f, 1e-4);
  const auto& az1 = rs1->getFloat1DRef(RadialSet::Azimuth);
  const auto& azsp1 = rs1->getFloat1DRef(RadialSet::AzimuthalSpacing);
  const auto& bw1 = rs1->getFloat1DRef(RadialSet::BeamWidth);
  BOOST_CHECK_CLOSE(bw1[0], 0.9f, 1e-4); // beamwH

  // Temporal order starting from ri=2: [1.5, 2.5, 359.5, 0.5]
  BOOST_CHECK_CLOSE(az1[0], 1.5f, 1e-4);
  BOOST_CHECK_CLOSE(az1[1], 2.5f, 1e-4);
  BOOST_CHECK_CLOSE(az1[2], 359.5f, 1e-4);
  BOOST_CHECK_CLOSE(az1[3], 0.5f, 1e-4);
  // Wrap-around spacing from 359.5 -> 0.5 must be 1.0 deg
  BOOST_CHECK_CLOSE(azsp1[2], 1.0f, 1e-4);

  // Per-radial timestamps in ms deltas from 12:02:00.000
  BOOST_REQUIRE(rs1->haveRadialTimeArray());
  const auto& rt1 = rs1->getRadialTimeRef();
  BOOST_CHECK_EQUAL(rt1[0], 0);
  BOOST_CHECK_EQUAL(rt1[1], 100);
  BOOST_CHECK_EQUAL(rt1[2], 200);
  BOOST_CHECK_EQUAL(rt1[3], 300);

  // Check unpacked DBZH values for r=0 (ri=2: 124, 255, 0)
  const auto& v1 = rs1->getFloat2DRef();
  BOOST_CHECK_CLOSE(v1[0][0], 30.0f, 1e-4); // 0.5 * 124 - 32
  BOOST_CHECK_EQUAL(v1[0][1], Constants::DataUnavailable);
  BOOST_CHECK_EQUAL(v1[0][2], Constants::MissingData);

  // Check malfunc stored as "true"
  std::string malfuncVal;
  BOOST_CHECK(rs1->getString("ODIM_H5_malfunc-value", malfuncVal));
  BOOST_CHECK_EQUAL(malfuncVal, "true");

  // 3) Third item: dataset1/data2 (float32 RHOHV with NaN nodata)
  auto rs2 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(2));
  BOOST_REQUIRE(rs2 != nullptr);
  const auto& v2 = rs2->getFloat2DRef();
  // r=0 is ri=2: [0.975, NaN, 0.5]
  BOOST_CHECK_CLOSE(v2[0][0], 0.975f, 1e-4);
  BOOST_CHECK_EQUAL(v2[0][1], Constants::DataUnavailable);
  BOOST_CHECK_CLOSE(v2[0][2], 0.5f, 1e-4);
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_V22_NoHowGroups_And_Fallbacks)
{
  const std::string fname = "test_odim_v22_nohow.h5";
  TempFileGuard guard(fname);

  hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_2");

  hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeFixedStringAttr(what, "object", "SCAN");
  // No NOD:, test RAD: fallback
  writeFixedStringAttr(what, "source", "RAD:TEST_RAD,CTY:999");
  writeFixedStringAttr(what, "date", "20230615");
  writeFixedStringAttr(what, "time", "083000");
  H5Gclose(what);

  hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleAttr(where, "lat", 40.0);
  writeDoubleAttr(where, "lon", -100.0);
  writeDoubleAttr(where, "height", 500.0);
  H5Gclose(where);

  // Deliberately omit both /how and /dataset1/how
  hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeFixedStringAttr(dwhat, "product", "SCAN");
  // Omit startdate/starttime to exercise root fallback
  H5Gclose(dwhat);

  hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeInt32Attr(dwhere, "a1gate", 0);
  writeDoubleAttr(dwhere, "elangle", 0.5);
  writeInt32Attr(dwhere, "nbins", 2);
  writeInt32Attr(dwhere, "nrays", 4);
  writeDoubleAttr(dwhere, "rscale", 250.0);
  writeDoubleAttr(dwhere, "rstart", 0.25);
  H5Gclose(dwhere);

  hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeFixedStringAttr(d1w, "quantity", "DBZH");
  writeDoubleAttr(d1w, "gain", 1.0);
  writeDoubleAttr(d1w, "offset", 0.0);
  H5Gclose(d1w);
  std::vector<float> vals = { 10.f, 20.f, 30.f, 40.f, 50.f, 60.f, 70.f, 80.f };
  writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 4, 2, vals);
  H5Gclose(d1);
  H5Gclose(ds);
  H5Fclose(file);

  std::shared_ptr<DataType> dt = readWithIOHDF5(fname);
  BOOST_REQUIRE(dt != nullptr);
  auto rs = std::dynamic_pointer_cast<RadialSet>(dt);
  BOOST_REQUIRE(rs != nullptr);
  BOOST_CHECK_EQUAL(rs->getRadarName(), "TEST_RAD");
  BOOST_CHECK_EQUAL(rs->getNumRadials(), 4u);
  BOOST_CHECK_EQUAL(rs->getNumGates(), 2u);
  // Synthesized uniform azimuths: 0, 90, 180, 270
  const auto& az = rs->getFloat1DRef(RadialSet::Azimuth);
  BOOST_CHECK_CLOSE(az[0], 0.0f, 1e-4);
  BOOST_CHECK_CLOSE(az[1], 90.0f, 1e-4);
  BOOST_CHECK_CLOSE(az[2], 180.0f, 1e-4);
  BOOST_CHECK_CLOSE(az[3], 270.0f, 1e-4);
  BOOST_CHECK_CLOSE(rs->getFloat2DRef()[3][1], 80.0f, 1e-4);
}

BOOST_AUTO_TEST_CASE(_HDF5_SpacePad_MultiString_And_BufferSizeCheck)
{
  const std::string fname = "test_hdf5_spacepad_bufcheck.h5";
  TempFileGuard guard(fname);

  hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  writeSpacePaddedStringAttr(file, "space_str", "PVOL", 12);
  writeMultiElementFixedStringAttr(file, "multi_str", "AB", "CD");
  std::vector<int> vals = { 1, 2, 3, 4 };
  writeDataset2D(file, "dset_2x2", H5T_STD_I32LE, H5T_NATIVE_INT, 2, 2, vals);
  writeFloatAttr(file, "f32_scalar", 2.5f);
  writeInt32Attr(file, "i32_scalar", 17);
  H5Fclose(file);

  file = H5Fopen(fname.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);
  {
    HDF5Group root(file, "/");

    // H5T_STR_SPACEPAD trims trailing spaces
    std::string sVal;
    BOOST_REQUIRE(root.getAttribute("space_str", sVal));
    BOOST_CHECK_EQUAL(sVal, "PVOL");

    // Multi-element fixed-length string attribute is rejected
    sVal = "untouched";
    BOOST_CHECK(!root.getAttribute("multi_str", sVal));
    BOOST_CHECK_EQUAL(sVal, "untouched");

    // Free getAttribute<T> instantiations for float*, int*, unsigned int*, unsigned long*
    float fVal = 0.0f;
    BOOST_REQUIRE(getAttribute(root.getId(), "f32_scalar", &fVal));
    BOOST_CHECK_CLOSE(fVal, 2.5f, 1e-5);
    int iVal = 0;
    BOOST_REQUIRE(getAttribute(root.getId(), "i32_scalar", &iVal));
    BOOST_CHECK_EQUAL(iVal, 17);
    unsigned int uiVal = 0;
    BOOST_REQUIRE(getAttribute(root.getId(), "i32_scalar", &uiVal));
    BOOST_CHECK_EQUAL(uiVal, 17u);
    unsigned long ulVal = 0;
    BOOST_REQUIRE(getAttribute(root.getId(), "i32_scalar", &ulVal));
    BOOST_CHECK_EQUAL(ulVal, 17ul);

    // HDF5DataSet::getValues rejects empty and undersized buffers for non-empty dataset
    HDF5DataSet dset(root.getId(), "dset_2x2");
    std::vector<int> emptyInt;
    BOOST_CHECK(!dset.getValues(emptyInt));
    std::vector<int> smallInt(3, 0);
    BOOST_CHECK(!dset.getValues(smallInt));
    std::vector<int> exactInt(4, 0);
    BOOST_REQUIRE(dset.getValues(exactInt));
    BOOST_CHECK_EQUAL(exactInt[3], 4);

    std::vector<double> emptyDbl;
    BOOST_CHECK(!dset.getValues(emptyDbl));
    std::vector<double> smallDbl(2, 0.0);
    BOOST_CHECK(!dset.getValues(smallDbl));
    std::vector<double> exactDbl(4, 0.0);
    BOOST_REQUIRE(dset.getValues(exactDbl));
    BOOST_CHECK_CLOSE(exactDbl[2], 3.0, 1e-9);
  }
  H5Fclose(file);
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_FloatSpecialValues_NearZero)
{
  const std::string fname = "test_odim_float_special.h5";
  TempFileGuard guard(fname);

  hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  writeSpacePaddedStringAttr(file, "Conventions", "ODIM_H5/V2_4", 16);

  hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeSpacePaddedStringAttr(what, "object", "SCAN", 8);
  writeSpacePaddedStringAttr(what, "source", "NOD:kfloat_test", 20);
  writeSpacePaddedStringAttr(what, "date", "20240501", 10);
  writeSpacePaddedStringAttr(what, "time", "120000", 8);
  H5Gclose(what);

  hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleAttr(where, "lat", 35.0);
  writeDoubleAttr(where, "lon", -97.0);
  writeDoubleAttr(where, "height", 300.0);
  H5Gclose(where);

  hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeSpacePaddedStringAttr(dwhat, "product", "SCAN", 8);
  // Whitespace-padded date and fractional-second starttime
  writeFixedStringAttr(dwhat, "startdate", "  20240501  ");
  writeFixedStringAttr(dwhat, "starttime", " 120200.250 ");
  H5Gclose(dwhat);

  hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeInt32Attr(dwhere, "a1gate", 0);
  writeDoubleAttr(dwhere, "elangle", 0.5);
  writeInt32Attr(dwhere, "nbins", 4);
  writeInt32Attr(dwhere, "nrays", 2);
  writeDoubleAttr(dwhere, "rscale", 250.0);
  writeDoubleAttr(dwhere, "rstart", 0.0);
  H5Gclose(dwhere);

  hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleArrayAttr(dhow, "startazA", { 0.0, 90.0 });
  H5Gclose(dhow);

  // data1: float32 with undetect=0.0 and nodata=-9999.0; preserve 0.002f and -0.003f
  hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeSpacePaddedStringAttr(d1w, "quantity", "ZDR", 8);
  writeDoubleAttr(d1w, "gain", 1.0);
  writeDoubleAttr(d1w, "offset", 0.0);
  writeDoubleAttr(d1w, "undetect", 0.0);
  writeDoubleAttr(d1w, "nodata", -9999.0);
  H5Gclose(d1w);
  std::vector<float> zdr = {
    0.0f, 0.002f, -0.003f, -9999.0f,
    0.0049f, -0.0049f, 1.5f, 0.0f
  };
  writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 4, zdr);
  H5Gclose(d1);

  // data2: float32 with nodata=0.1 and undetect=0.0
  hid_t d2 = H5Gcreate2(ds, "data2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  hid_t d2w = H5Gcreate2(d2, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeFixedStringAttr(d2w, "quantity", "KDP");
  writeDoubleAttr(d2w, "gain", 1.0);
  writeDoubleAttr(d2w, "offset", 0.0);
  writeDoubleAttr(d2w, "undetect", 0.0);
  writeDoubleAttr(d2w, "nodata", 0.1);
  H5Gclose(d2w);
  std::vector<float> kdp = {
    0.1f, 0.099f, 0.101f, 0.0f,
    0.001f, -0.001f, 0.5f, 0.1f
  };
  writeDataset2D(d2, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 4, kdp);
  H5Gclose(d2);

  H5Gclose(ds);
  H5Fclose(file);

  std::shared_ptr<DataType> dt = readWithIOHDF5(fname);
  BOOST_REQUIRE(dt != nullptr);
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);
  BOOST_REQUIRE(multi != nullptr);
  BOOST_REQUIRE_EQUAL(multi->size(), 2u);

  auto rsZdr = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0));
  BOOST_REQUIRE(rsZdr != nullptr);
  // Check fractional-second timestamp preserved (2024-05-01 12:02:00.250 UTC = 1714564920.250)
  BOOST_CHECK_EQUAL(rsZdr->getTime().getSecondsSinceEpoch(), static_cast<time_t>(1714564920));
  BOOST_CHECK_CLOSE(rsZdr->getTime().getFractional(), 0.25, 1e-3);

  const auto& vz = rsZdr->getFloat2DRef();
  BOOST_CHECK_EQUAL(vz[0][0], Constants::MissingData);
  BOOST_CHECK_CLOSE(vz[0][1], 0.002f, 1e-3);
  BOOST_CHECK_CLOSE(vz[0][2], -0.003f, 1e-3);
  BOOST_CHECK_EQUAL(vz[0][3], Constants::DataUnavailable);
  BOOST_CHECK_CLOSE(vz[1][0], 0.0049f, 1e-3);
  BOOST_CHECK_CLOSE(vz[1][1], -0.0049f, 1e-3);

  auto rsKdp = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(1));
  BOOST_REQUIRE(rsKdp != nullptr);
  const auto& vk = rsKdp->getFloat2DRef();
  BOOST_CHECK_EQUAL(vk[0][0], Constants::DataUnavailable);
  BOOST_CHECK_CLOSE(vk[0][1], 0.099f, 1e-3);
  BOOST_CHECK_CLOSE(vk[0][2], 0.101f, 1e-3);
  BOOST_CHECK_EQUAL(vk[0][3], Constants::MissingData);
  BOOST_CHECK_CLOSE(vk[1][0], 0.001f, 1e-3);
  BOOST_CHECK_CLOSE(vk[1][1], -0.001f, 1e-3);
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_StartT_NaN_Mismatch_Overflow_And_CCW)
{
  // 1) NaN in startT[0], earliest finite at index 2; RadialTime omitted safely
  {
    const std::string fname = "test_odim_startt_nan.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");
    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:knan_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);
    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    H5Gclose(dwhat);
    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 1); // Should be overridden by min finite startT index 2
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 2);
    writeInt32Attr(dwhere, "nrays", 4);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    writeDoubleAttr(dwhere, "rstart", 0.0);
    H5Gclose(dwhere);
    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    // Counter-clockwise scan crossing 0.5 -> 359.5
    writeDoubleArrayAttr(dhow, "startazA", { 1.5, 0.5, 359.5, 358.5 });
    const double nanD = std::numeric_limits<double>::quiet_NaN();
    writeDoubleArrayAttr(dhow, "startT", { nanD, 1714564800.3, 1714564800.1, 1714564800.2 });
    H5Gclose(dhow);
    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    std::vector<float> vals = { 1, 2, 3, 4, 5, 6, 7, 8 };
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 4, 2, vals);
    H5Gclose(d1);
    H5Gclose(ds);
    H5Fclose(file);

    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);
    const auto& az = rs->getFloat1DRef(RadialSet::Azimuth);
    const auto& azsp = rs->getFloat1DRef(RadialSet::AzimuthalSpacing);
    // Starts at index 2 (startazA=359.5); stored as CW lower edge [startazA - spacing, startazA)
    BOOST_CHECK_CLOSE(az[0], 358.5f, 1e-4);
    BOOST_CHECK_CLOSE(az[1], 178.5f, 1e-4);
    BOOST_CHECK_CLOSE(az[2], 0.5f, 1e-4);
    BOOST_CHECK_CLOSE(az[3], 359.5f, 1e-4);
    // CCW spacings: r=0 (ri=2: 359.5->358.5 = 1.0), r=2 (ri=0: 1.5->0.5 = 1.0), r=3 (ri=1: 0.5->359.5 = 1.0)
    // r=1 (ri=3: 358.5->1.5 = 357.0 clipped to maxSpacing = 180.0)
    BOOST_CHECK_CLOSE(azsp[0], 1.0f, 1e-4);
    BOOST_CHECK_CLOSE(azsp[1], 180.0f, 1e-4);
    BOOST_CHECK_CLOSE(azsp[2], 1.0f, 1e-4);
    BOOST_CHECK_CLOSE(azsp[3], 1.0f, 1e-4);
    // RadialTime omitted because of NaN
    BOOST_CHECK(!rs->haveRadialTimeArray());
  }

  // 2) Mismatched startT length falls back to a1gate; RadialTime omitted
  {
    const std::string fname = "test_odim_startt_mismatch.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");
    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:kmismatch_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);
    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    H5Gclose(dwhat);
    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 1);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 1);
    writeInt32Attr(dwhere, "nrays", 4);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);
    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 0.0, 90.0, 180.0, 270.0 });
    writeDoubleArrayAttr(dhow, "startT", { 1714564800.0, 1714564790.0 }); // Wrong length (2 != 4)
    H5Gclose(dhow);
    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    std::vector<float> vals = { 10.f, 20.f, 30.f, 40.f };
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 4, 1, vals);
    H5Gclose(d1);
    H5Gclose(ds);
    H5Fclose(file);

    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);
    // Falls back to a1gate=1 (value 20.f at az=90.0)
    BOOST_CHECK_CLOSE(rs->getFloat1DRef(RadialSet::Azimuth)[0], 90.0f, 1e-4);
    BOOST_CHECK_CLOSE(rs->getFloat2DRef()[0][0], 20.0f, 1e-4);
    BOOST_CHECK(!rs->haveRadialTimeArray());
  }

  // 3) Out-of-range startT (1e15) does not overflow or emit corrupt RadialTime
  {
    const std::string fname = "test_odim_startt_overflow.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");
    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:koverflow_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);
    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    H5Gclose(dwhat);
    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 0);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 1);
    writeInt32Attr(dwhere, "nrays", 2);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);
    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 0.0, 180.0 });
    writeDoubleArrayAttr(dhow, "startT", { 1e15, 1e15 + 1.0 });
    H5Gclose(dhow);
    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    std::vector<float> vals = { 5.f, 6.f };
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 1, vals);
    H5Gclose(d1);
    H5Gclose(ds);
    H5Fclose(file);

    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);
    BOOST_CHECK(!rs->haveRadialTimeArray());
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_MandatoryAttributeValidation)
{
  // 1) Missing /where/lat for unknown radar returns nullptr
  {
    const std::string fname = "test_odim_missing_lat.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");
    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:kno_lat_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);
    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    // Omit lat
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);
    H5Fclose(file);

    BOOST_CHECK(readWithIOHDF5(fname) == nullptr);
  }

  // 2) dataset with rscale == 0.0 is skipped; moment missing quantity is skipped without aborting sibling
  {
    const std::string fname = "test_odim_bad_rscale_quantity.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");
    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "PVOL");
    writeFixedStringAttr(what, "source", "NOD:kval_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);
    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    // dataset1: invalid rscale == 0.0
    {
      hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      H5Gclose(dwhat);
      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 0.5);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 0.0);
      H5Gclose(dwhere);
      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d1w, "quantity", "DBZH");
      H5Gclose(d1w);
      std::vector<float> vals = { 1, 2, 3, 4 };
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, vals);
      H5Gclose(d1);
      H5Gclose(ds);
    }

    // dataset2: data1 missing quantity (skipped), data2 valid
    {
      hid_t ds = H5Gcreate2(file, "dataset2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      H5Gclose(dwhat);
      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 1.5);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 250.0);
      H5Gclose(dwhere);

      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      // Omit quantity
      H5Gclose(d1w);
      std::vector<float> vals = { 1, 2, 3, 4 };
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, vals);
      H5Gclose(d1);

      hid_t d2 = H5Gcreate2(ds, "data2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d2w = H5Gcreate2(d2, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d2w, "quantity", "DBZH");
      H5Gclose(d2w);
      std::vector<float> vals2 = { 10, 20, 30, 40 };
      writeDataset2D(d2, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, vals2);
      H5Gclose(d2);
      H5Gclose(ds);
    }

    H5Fclose(file);

    // MultiDataType::Simplify collapses the single surviving moment to a RadialSet
    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);
    BOOST_CHECK_CLOSE(rs->getElevationDegs(), 1.5f, 1e-4);
    BOOST_CHECK_CLOSE(rs->getFloat2DRef()[0][0], 10.0f, 1e-4);
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_Int32SpecialValues_AzimuthNorm_And_NonFiniteGuards)
{
  // 1) uint32 exact special values, unnormalized startazA, inf beamwH fallback, NaN gain skip, lowercase malfunc
  {
    const std::string fname = "test_odim_uint32_aznorm_guards.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:kuint32_guard_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);

    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t how = H5Gcreate2(file, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(how, "beamwH", std::numeric_limits<double>::infinity());
    writeDoubleAttr(how, "beamwidth", 0.75);
    H5Gclose(how);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 0);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 4);
    writeInt32Attr(dwhere, "nrays", 4);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { -0.5, 359.9999999, 360.5, 90.0 });
    writeFixedStringAttr(dhow, "malfunc", "true");
    H5Gclose(dhow);

    // data1: NaN gain -> skipped without aborting sibling data2
    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "BADGAIN");
    writeDoubleAttr(d1w, "gain", std::numeric_limits<double>::quiet_NaN());
    writeDoubleAttr(d1w, "offset", 0.0);
    H5Gclose(d1w);
    std::vector<unsigned int> badVals(16, 1u);
    writeDataset2D(d1, "data", H5T_STD_U32LE, H5T_NATIVE_UINT, 4, 4, badVals);
    H5Gclose(d1);

    // data2: uint32 with nodata = 4294967295; 4294967294 and 4294967000 must NOT match nodata
    hid_t d2 = H5Gcreate2(ds, "data2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d2w = H5Gcreate2(d2, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d2w, "quantity", "U32TEST");
    writeDoubleAttr(d2w, "gain", 1.0);
    writeDoubleAttr(d2w, "offset", 0.0);
    writeDoubleAttr(d2w, "nodata", 4294967295.0);
    H5Gclose(d2w);
    std::vector<unsigned int> u32Vals = {
      4294967295u, 4294967294u, 4294967000u, 100u,
      1u, 2u, 3u, 4u,
      5u, 6u, 7u, 8u,
      9u, 10u, 11u, 12u
    };
    writeDataset2D(d2, "data", H5T_STD_U32LE, H5T_NATIVE_UINT, 4, 4, u32Vals);
    H5Gclose(d2);

    H5Gclose(ds);
    H5Fclose(file);

    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);

    // Exact integer special value matching
    const auto& v = rs->getFloat2DRef();
    BOOST_CHECK_EQUAL(v[0][0], Constants::DataUnavailable);
    BOOST_CHECK_NE(v[0][1], Constants::DataUnavailable);
    BOOST_CHECK_NE(v[0][2], Constants::DataUnavailable);
    BOOST_CHECK_CLOSE(v[0][1], static_cast<float>(4294967294.0), 1e-3);
    BOOST_CHECK_CLOSE(v[0][2], static_cast<float>(4294967000.0), 1e-3);
    BOOST_CHECK_CLOSE(v[0][3], 100.0f, 1e-4);

    // Azimuth normalization into [0.0f, 360.0f) and finite positive spacing
    const auto& az   = rs->getFloat1DRef(RadialSet::Azimuth);
    const auto& azsp = rs->getFloat1DRef(RadialSet::AzimuthalSpacing);
    const auto& bw   = rs->getFloat1DRef(RadialSet::BeamWidth);
    for (size_t r = 0; r < 4; ++r) {
      BOOST_CHECK_GE(az[r], 0.0f);
      BOOST_CHECK_LT(az[r], 360.0f);
      BOOST_CHECK(std::isfinite(azsp[r]));
      BOOST_CHECK_GT(azsp[r], 0.0f);
      BOOST_CHECK_CLOSE(bw[r], 0.75f, 1e-4); // inf beamwH fell back to beamwidth=0.75
    }
    BOOST_CHECK_CLOSE(az[0], 359.5f, 1e-4);
    BOOST_CHECK_EQUAL(az[1], 0.0f); // 359.9999999 rounded to 360.0f -> wrapped to 0.0f
    BOOST_CHECK_CLOSE(az[2], 0.5f, 1e-4);
    BOOST_CHECK_CLOSE(az[3], 90.0f, 1e-4);

    // Lowercase malfunc="true" recognized
    std::string malfuncVal;
    BOOST_REQUIRE(rs->getString("ODIM_H5_malfunc-value", malfuncVal));
    BOOST_CHECK_EQUAL(malfuncVal, "true");
  }

  // 2) Non-finite startazA (NaN) falls back cleanly to finite uniform azimuths
  {
    const std::string fname = "test_odim_nan_startaza.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:knan_az_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);

    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 0);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 1);
    writeInt32Attr(dwhere, "nrays", 4);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 0.0, std::numeric_limits<double>::quiet_NaN(), 180.0, 270.0 });
    H5Gclose(dhow);

    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    std::vector<float> vals = { 1.f, 2.f, 3.f, 4.f };
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 4, 1, vals);
    H5Gclose(d1);
    H5Gclose(ds);
    H5Fclose(file);

    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);
    const auto& az = rs->getFloat1DRef(RadialSet::Azimuth);
    BOOST_CHECK_CLOSE(az[0], 0.0f, 1e-4);
    BOOST_CHECK_CLOSE(az[1], 90.0f, 1e-4);
    BOOST_CHECK_CLOSE(az[2], 180.0f, 1e-4);
    BOOST_CHECK_CLOSE(az[3], 270.0f, 1e-4);
  }

  // 3) Null pointer to HDF5Group::getAttribute<T> and closed HDF5DataSet::getValues
  {
    const std::string fname = "test_hdf5_null_closed.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    H5Fclose(file);

    file = H5Fopen(fname.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    {
      HDF5Group root(file, "/");
      double * nullDbl = nullptr;
      BOOST_CHECK(!root.getAttribute("missing_attr", nullDbl));
      size_t * nullSz = nullptr;
      BOOST_CHECK(!root.getAttribute("missing_attr", nullSz));
    }
    H5Fclose(file);

    HDF5DataSet closedDset;
    std::vector<int> bufInt(4, 0);
    std::vector<double> bufDbl(4, 0.0);
    BOOST_CHECK(!closedDset.getValues(bufInt));
    BOOST_CHECK(!closedDset.getValues(bufDbl));
    BOOST_CHECK_EQUAL(closedDset.getClassType(), H5T_NO_CLASS);
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_RemainingEdgeCases_Audit)
{
  // 1) Non-finite dataset values (NaN, +Inf, gain overflow), single-ray startazA spacing,
  //    whitespace-padded null-terminated ODIM strings, and integer malfunc=1
  {
    const std::string fname = "test_odim_remaining_edge_cases.h5";
    TempFileGuard guard(fname);

    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    writeFixedStringAttr(file, "Conventions", " ODIM_H5/V2_4 ");

    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", " SCAN ");
    writeFixedStringAttr(what, "source", "NOD:kaudit_edge");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);

    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t how = H5Gcreate2(file, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(how, "beamwH", 1.2);
    H5Gclose(how);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", " SCAN ");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 0);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 4);
    writeInt32Attr(dwhere, "nrays", 1);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 45.0 });
    writeInt32Attr(dhow, "malfunc", 1);
    H5Gclose(dhow);

    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    writeDoubleAttr(d1w, "gain", 10.0);
    writeDoubleAttr(d1w, "offset", 0.0);
    writeDoubleAttr(d1w, "nodata", -9999.0);
    H5Gclose(d1w);

    const float nanF = std::numeric_limits<float>::quiet_NaN();
    const float infF = std::numeric_limits<float>::infinity();
    const float hugeF = 1e38f; // overflows float when multiplied by gain=10.0
    std::vector<float> vals = { nanF, infF, hugeF, 2.5f };
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 1, 4, vals);
    H5Gclose(d1);

    H5Gclose(ds);
    H5Fclose(file);

    auto rs = std::dynamic_pointer_cast<RadialSet>(readWithIOHDF5(fname));
    BOOST_REQUIRE(rs != nullptr);

    // Single-ray spacing equals effBeamWidth (1.2 deg), not 0.0 deg
    BOOST_CHECK_CLOSE(rs->getFloat1DRef(RadialSet::Azimuth)[0], 45.0f, 1e-4);
    BOOST_CHECK_CLOSE(rs->getFloat1DRef(RadialSet::AzimuthalSpacing)[0], 1.2f, 1e-4);

    // Integer malfunc=1 sets ODIM_H5_malfunc-value == "true"
    std::string malfuncVal;
    BOOST_REQUIRE(rs->getString("ODIM_H5_malfunc-value", malfuncVal));
    BOOST_CHECK_EQUAL(malfuncVal, "true");

    // NaN, +Inf, and float-overflow values become DataUnavailable; valid finite value is scaled
    const auto& v = rs->getFloat2DRef();
    BOOST_CHECK_EQUAL(v[0][0], Constants::DataUnavailable);
    BOOST_CHECK_EQUAL(v[0][1], Constants::DataUnavailable);
    BOOST_CHECK_EQUAL(v[0][2], Constants::DataUnavailable);
    BOOST_CHECK_CLOSE(v[0][3], 25.0f, 1e-4);
  }

  // 2) Wrapper edge cases: getAttributeValues clears on failure, hyperslab buffer validation,
  //    closed HDF5AttrType reset, and negative/closed handle guards
  {
    const std::string fname = "test_hdf5_audit_wrappers.h5";
    TempFileGuard guard(fname);

    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    writeFixedStringAttr(file, "str_attr", "hello");
    std::vector<int> vals = { 10, 20, 30, 40 };
    writeDataset2D(file, "dset_2x2", H5T_STD_I32LE, H5T_NATIVE_INT, 2, 2, vals);
    H5Fclose(file);

    file = H5Fopen(fname.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    {
      // getAttributeValues clears stale entries on missing or wrong-type attribute
      std::vector<double> stale = { 1.0, 2.0, 3.0 };
      BOOST_CHECK(!getAttributeValues(file, "does_not_exist", stale));
      BOOST_CHECK(stale.empty());

      stale = { 4.0, 5.0 };
      BOOST_CHECK(!getAttributeValues(file, "str_attr", stale));
      BOOST_CHECK(stale.empty());

      // Closed HDF5AttrType resets class type and isVariableString returns false
      HDF5Attribute attr(file, "str_attr");
      HDF5AttrType attrType(attr.getId());
      BOOST_CHECK(attrType.isString());
      BOOST_CHECK(attrType.close());
      BOOST_CHECK_EQUAL(attrType.getClassType(), H5T_NO_CLASS);
      BOOST_CHECK(!attrType.isString());
      BOOST_CHECK(!attrType.isVariableString());

      // Hyperslab selection buffer-size validation in HDF5DataSet::getValues
      HDF5DataSet dset(file, "dset_2x2");
      hid_t fileSpace = H5Dget_space(dset.getId());
      BOOST_REQUIRE_GE(fileSpace, 0);
      hsize_t start[2] = { 1, 0 };
      hsize_t count[2] = { 1, 2 };
      BOOST_REQUIRE_GE(H5Sselect_hyperslab(fileSpace, H5S_SELECT_SET, start, nullptr, count, nullptr), 0);

      hsize_t memDim = 2;
      hid_t memSpace = H5Screate_simple(1, &memDim, nullptr);
      BOOST_REQUIRE_GE(memSpace, 0);

      std::vector<int> emptyBuf;
      BOOST_CHECK(!dset.getValues(emptyBuf, H5T_NATIVE_INT, memSpace, fileSpace));
      std::vector<int> oneBuf(1, 0);
      BOOST_CHECK(!dset.getValues(oneBuf, H5T_NATIVE_INT, memSpace, fileSpace));
      std::vector<int> twoBuf(2, 0);
      BOOST_REQUIRE(dset.getValues(twoBuf, H5T_NATIVE_INT, memSpace, fileSpace));
      BOOST_CHECK_EQUAL(twoBuf[0], 30);
      BOOST_CHECK_EQUAL(twoBuf[1], 40);

      // Also check fileSpace-only selection (nativeSpace == H5S_ALL)
      std::vector<int> oneFileOnly(1, 0);
      BOOST_CHECK(!dset.getValues(oneFileOnly, H5T_NATIVE_INT, H5S_ALL, fileSpace));

      H5Sclose(memSpace);
      H5Sclose(fileSpace);
    }

    H5Fclose(file);

    // Negative / closed handle guards
    HDF5Group closedGroup;
    double dVal = 0.0;
    std::string sVal;
    size_t szVal = 0;
    BOOST_CHECK(!HDF5Group::hasGroup(-1, "x"));
    BOOST_CHECK(!closedGroup.hasSubGroup("x"));
    BOOST_CHECK(!closedGroup.getAttribute("x", &dVal));
    BOOST_CHECK(!closedGroup.getAttribute("x", sVal));
    BOOST_CHECK(!closedGroup.getAttribute("x", &szVal));
    BOOST_CHECK(!closedGroup.getObjectCount(szVal));
    BOOST_CHECK(!isHDF5AttrExists(-1, "x"));
    BOOST_CHECK(!IOHDF5::isObjectExists(-1, "x"));
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_HardeningPass_Buffer_Rank_SizeT_And_URL)
{
  // 1) Dataset buffer validation: offset nativeSpace hyperslab, fileSpace-only selection,
  //    and mismatched nativeDataType size
  {
    const std::string fname = "test_hdf5_hardening_buf.h5";
    TempFileGuard guard(fname);
    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    std::vector<int> vals = { 10, 20, 30, 40 };
    writeDataset2D(file, "dset_2x2", H5T_STD_I32LE, H5T_NATIVE_INT, 2, 2, vals);

    writeDoubleAttr(file, "f_inf", std::numeric_limits<double>::infinity());
    writeDoubleAttr(file, "f_nan", std::numeric_limits<double>::quiet_NaN());
    writeDoubleAttr(file, "f_huge", 1e30);
    writeDoubleAttr(file, "f_frac", 3.5);
    writeDoubleAttr(file, "f_ok", 360.0);
    const long long negI64 = -42;
    writeScalarAttr(file, "i64_neg", H5T_STD_I64LE, H5T_NATIVE_LLONG, &negI64);
    const unsigned long long bigU64 = 10000000000000000000ULL;
    writeScalarAttr(file, "u64_big", H5T_STD_U64LE, H5T_NATIVE_ULLONG, &bigU64);

    H5Fclose(file);

    // URL scheme check: http://localhost/<existing_file> must NOT be treated as a local file
    const std::string absPath = std::filesystem::absolute(fname).string();
    BOOST_CHECK(readWithIOHDF5("http://localhost" + absPath) == nullptr);

    file = H5Fopen(fname.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    {
      HDF5DataSet dset(file, "dset_2x2");
      HDF5DatasetSpace dspace(dset.getId());

      // getDimensions(1) on 2D dataspace must throw instead of overflowing buffer
      BOOST_CHECK_THROW(dspace.getDimensions(1), std::runtime_error);

      // Offset hyperslab in nativeSpace: extent 4, selecting indices [2..3]
      hid_t fileSpace = H5Dget_space(dset.getId());
      BOOST_REQUIRE_GE(fileSpace, 0);
      hsize_t fStart[2] = { 1, 0 };
      hsize_t fCount[2] = { 1, 2 };
      BOOST_REQUIRE_GE(H5Sselect_hyperslab(fileSpace, H5S_SELECT_SET, fStart, nullptr, fCount, nullptr), 0);

      hsize_t memDim = 4;
      hid_t memSpace = H5Screate_simple(1, &memDim, nullptr);
      BOOST_REQUIRE_GE(memSpace, 0);
      hsize_t mStart = 2;
      hsize_t mCount = 2;
      BOOST_REQUIRE_GE(H5Sselect_hyperslab(memSpace, H5S_SELECT_SET, &mStart, nullptr, &mCount, nullptr), 0);

      std::vector<int> smallMem(2, 0);
      BOOST_CHECK(!dset.getValues(smallMem, H5T_NATIVE_INT, memSpace, fileSpace));
      std::vector<int> fullMem(4, 0);
      BOOST_REQUIRE(dset.getValues(fullMem, H5T_NATIVE_INT, memSpace, fileSpace));
      BOOST_CHECK_EQUAL(fullMem[2], 30);
      BOOST_CHECK_EQUAL(fullMem[3], 40);

      // fileSpace-only selection (nativeSpace == H5S_ALL): requires full 2x2 extent
      std::vector<int> smallFileOnly(2, 0);
      BOOST_CHECK(!dset.getValues(smallFileOnly, H5T_NATIVE_INT, H5S_ALL, fileSpace));
      std::vector<int> fullFileOnly(4, 0);
      BOOST_REQUIRE(dset.getValues(fullFileOnly, H5T_NATIVE_INT, H5S_ALL, fileSpace));
      BOOST_CHECK_EQUAL(fullFileOnly[2], 30);
      BOOST_CHECK_EQUAL(fullFileOnly[3], 40);

      // Mismatched nativeDataType size (double into vector<int>) must be rejected
      std::vector<int> wrongTypeBuf(4, 0);
      BOOST_CHECK(!dset.getValues(wrongTypeBuf, H5T_NATIVE_DOUBLE, H5S_ALL, H5S_ALL));

      H5Sclose(memSpace);
      H5Sclose(fileSpace);

      // Closed HDF5DataSpaceBase guards
      dspace.close();
      BOOST_CHECK(!dspace.isSimple());
      BOOST_CHECK_THROW(dspace.getElementCount(), std::runtime_error);
      BOOST_CHECK_THROW(dspace.getRank(), std::runtime_error);
      BOOST_CHECK_THROW(dspace.getDimensions(2), std::runtime_error);

      // HDF5Group::getAttribute(size_t*) float and integer range/sign handling
      HDF5Group root(file, "/");
      size_t szVal = 123;
      BOOST_CHECK(!root.getAttribute("f_inf", &szVal));
      BOOST_CHECK(!root.getAttribute("f_nan", &szVal));
      BOOST_CHECK(!root.getAttribute("f_huge", &szVal));
      BOOST_CHECK(!root.getAttribute("f_frac", &szVal));
      BOOST_CHECK(!root.getAttribute("i64_neg", &szVal));
      BOOST_CHECK_EQUAL(szVal, 123u);

      BOOST_REQUIRE(root.getAttribute("f_ok", &szVal));
      BOOST_CHECK_EQUAL(szVal, 360u);
      BOOST_REQUIRE(root.getAttribute("u64_big", &szVal));
      BOOST_CHECK_EQUAL(szVal, static_cast<size_t>(bigU64));
    }

    H5Fclose(file);
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_HardeningPass_Dates_Inheritance_Enum_And_Bounds)
{
  // 1) Invalid calendar dates, root /how inheritance with H5T_ENUM malfunc,
  //    dataset#/what inheritance into data1 without data1/what, leading-zero dataset01,
  //    and physical/float-overflow range validation
  {
    const std::string fname = "test_odim_hardening_pass.h5";
    TempFileGuard guard(fname);

    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "PVOL");
    writeFixedStringAttr(what, "source", "NOD:khard_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);

    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    // Root /how with beamwH=500 (invalid -> fallback to beamwidth=0.8),
    // H5T_ENUM malfunc=TRUE, radar_msg, NI, astart
    hid_t how = H5Gcreate2(file, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(how, "beamwH", 500.0);
    writeDoubleAttr(how, "beamwidth", 0.8);
    writeDoubleAttr(how, "NI", 27.5);
    writeDoubleAttr(how, "astart", 15.0);
    writeFixedStringAttr(how, "radar_msg", "inherited_msg");
    {
      hid_t enumType = H5Tenum_create(H5T_STD_I8LE);
      BOOST_REQUIRE_GE(enumType, 0);
      signed char fVal = 0;
      signed char tVal = 1;
      BOOST_REQUIRE_GE(H5Tenum_insert(enumType, "FALSE", &fVal), 0);
      BOOST_REQUIRE_GE(H5Tenum_insert(enumType, "TRUE", &tVal), 0);
      hid_t space = H5Screate(H5S_SCALAR);
      hid_t attr = H5Acreate2(how, "malfunc", enumType, space, H5P_DEFAULT, H5P_DEFAULT);
      BOOST_REQUIRE_GE(attr, 0);
      BOOST_REQUIRE_GE(H5Awrite(attr, enumType, &tVal), 0);
      H5Aclose(attr);
      H5Sclose(space);
      H5Tclose(enumType);
    }
    H5Gclose(how);

    // dataset01: leading zero -> must be ignored
    {
      hid_t ds = H5Gcreate2(file, "dataset01", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      H5Gclose(dwhat);
      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 9.0);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 250.0);
      H5Gclose(dwhere);
      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d1w, "quantity", "DBZH");
      H5Gclose(d1w);
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 1, 2, 3, 4 });
      H5Gclose(d1);
      H5Gclose(ds);
    }

    // dataset1: invalid elangle=95.0 -> skipped
    {
      hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      H5Gclose(dwhat);
      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 95.0);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 250.0);
      H5Gclose(dwhere);
      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d1w, "quantity", "DBZH");
      H5Gclose(d1w);
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 1, 2, 3, 4 });
      H5Gclose(d1);
      H5Gclose(ds);
    }

    // dataset2: rscale=1e40 (float overflow) -> skipped
    {
      hid_t ds = H5Gcreate2(file, "dataset2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      H5Gclose(dwhat);
      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 0.5);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 1e40);
      H5Gclose(dwhere);
      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d1w, "quantity", "DBZH");
      H5Gclose(d1w);
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 1, 2, 3, 4 });
      H5Gclose(d1);
      H5Gclose(ds);
    }

    // dataset3: rstart=1e36 (rstart*1000 float overflow) -> skipped
    {
      hid_t ds = H5Gcreate2(file, "dataset3", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      H5Gclose(dwhat);
      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 0.5);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 250.0);
      writeDoubleAttr(dwhere, "rstart", 1e36);
      H5Gclose(dwhere);
      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d1w, "quantity", "DBZH");
      H5Gclose(d1w);
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 1, 2, 3, 4 });
      H5Gclose(d1);
      H5Gclose(ds);
    }

    // dataset4: valid sweep WITHOUT dataset4/how (inherits root /how),
    // invalid calendar date 20240231 (falls back to root 20240501 120000),
    // dataset4/what provides quantity/gain/offset/nodata/undetect inherited by data1 (no data1/what),
    // data2 has string-typed dataset (skipped cleanly without aborting data1)
    {
      hid_t ds = H5Gcreate2(file, "dataset4", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      writeFixedStringAttr(dwhat, "startdate", "20240231");
      writeFixedStringAttr(dwhat, "starttime", "090000");
      writeFixedStringAttr(dwhat, "quantity", "DBZH");
      writeDoubleAttr(dwhat, "gain", 0.5);
      writeDoubleAttr(dwhat, "offset", -32.0);
      writeDoubleAttr(dwhat, "nodata", 255.0);
      writeDoubleAttr(dwhat, "undetect", 0.0);
      H5Gclose(dwhat);

      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 1.5);
      writeInt32Attr(dwhere, "nbins", 3);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 250.0);
      H5Gclose(dwhere);

      // data1: intentionally omit data1/what
      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDataset2D(d1, "data", H5T_STD_U8LE, H5T_NATIVE_UCHAR, 2, 3,
        std::vector<unsigned char>{ 124, 0, 255, 130, 140, 150 });
      H5Gclose(d1);

      // data2: string-typed dataset -> skipped cleanly
      hid_t d2 = H5Gcreate2(ds, "data2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d2w = H5Gcreate2(d2, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d2w, "quantity", "STRDATA");
      H5Gclose(d2w);
      {
        hsize_t dims[2] = { 2, 3 };
        hid_t space = H5Screate_simple(2, dims, nullptr);
        hid_t strType = H5Tcopy(H5T_C_S1);
        H5Tset_size(strType, 4);
        hid_t badDset = H5Dcreate2(d2, "data", strType, space, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
        const char raw[24] = {
          'a', 0, 0, 0, 'b', 0, 0, 0, 'c', 0, 0, 0,
          'd', 0, 0, 0, 'e', 0, 0, 0, 'f', 0, 0, 0
        };
        H5Dwrite(badDset, strType, H5S_ALL, H5S_ALL, H5P_DEFAULT, raw);
        H5Dclose(badDset);
        H5Tclose(strType);
        H5Sclose(space);
      }
      H5Gclose(d2);

      H5Gclose(ds);
    }

    // dataset5: negative NI=-15.0 resets to 0.0
    {
      hid_t ds = H5Gcreate2(file, "dataset5", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(dwhat, "product", "SCAN");
      writeFixedStringAttr(dwhat, "startdate", "20240501");
      writeFixedStringAttr(dwhat, "starttime", "120500");
      H5Gclose(dwhat);

      hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dwhere, "elangle", 2.5);
      writeInt32Attr(dwhere, "nbins", 2);
      writeInt32Attr(dwhere, "nrays", 2);
      writeDoubleAttr(dwhere, "rscale", 250.0);
      H5Gclose(dwhere);

      hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeDoubleAttr(dhow, "NI", -15.0);
      H5Gclose(dhow);

      hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      writeFixedStringAttr(d1w, "quantity", "DBZH");
      H5Gclose(d1w);
      writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 10, 20, 30, 40 });
      H5Gclose(d1);

      H5Gclose(ds);
    }

    H5Fclose(file);

    auto dt = readWithIOHDF5(fname);
    BOOST_REQUIRE(dt != nullptr);
    auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);
    BOOST_REQUIRE(multi != nullptr);
    // Only dataset4/data1 (12:00 fallback) and dataset5/data1 (12:05) should survive
    BOOST_REQUIRE_EQUAL(multi->size(), 2u);

    auto rs4 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0));
    BOOST_REQUIRE(rs4 != nullptr);
    BOOST_CHECK_CLOSE(rs4->getElevationDegs(), 1.5f, 1e-4);
    // Fallback timestamp from root (2024-05-01 12:00:00 UTC = 1714564800)
    BOOST_CHECK_EQUAL(rs4->getTime().getSecondsSinceEpoch(), static_cast<time_t>(1714564800));
    // Inherited beamwidth=0.8 (beamwH=500 rejected), astart=15.0, NI=27.5, malfunc=true, radar_msg
    BOOST_CHECK_CLOSE(rs4->getFloat1DRef(RadialSet::BeamWidth)[0], 0.8f, 1e-4);
    BOOST_CHECK_CLOSE(rs4->getFloat1DRef(RadialSet::Azimuth)[0], 15.0f, 1e-4);
    BOOST_CHECK_CLOSE(rs4->getGlobalNyquistVelocity(), 27.5f, 1e-4);
    std::string malfuncVal;
    BOOST_REQUIRE(rs4->getString("ODIM_H5_malfunc-value", malfuncVal));
    BOOST_CHECK_EQUAL(malfuncVal, "true");
    std::string msgVal;
    BOOST_REQUIRE(rs4->getString("ODIM_H5_radar_msg-value", msgVal));
    BOOST_CHECK_EQUAL(msgVal, "inherited_msg");
    // Inherited dataset4/what gain/offset/nodata/undetect applied to data1
    const auto& v4 = rs4->getFloat2DRef();
    BOOST_CHECK_CLOSE(v4[0][0], 30.0f, 1e-4); // 0.5 * 124 - 32
    BOOST_CHECK_EQUAL(v4[0][1], Constants::MissingData);
    BOOST_CHECK_EQUAL(v4[0][2], Constants::DataUnavailable);

    auto rs5 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(1));
    BOOST_REQUIRE(rs5 != nullptr);
    BOOST_CHECK_CLOSE(rs5->getElevationDegs(), 2.5f, 1e-4);
    // Negative NI=-15.0 reset to 0.0
    BOOST_CHECK_CLOSE(rs5->getGlobalNyquistVelocity(), 0.0f, 1e-4);
  }

  // 2) Invalid calendar date 20240431 with no root fallback skips dataset
  {
    const std::string fname = "test_odim_bad_date_nofallback.h5";
    TempFileGuard guard(fname);

    hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);
    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:kbaddate");
    H5Gclose(what);

    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.0);
    writeDoubleAttr(where, "lon", -97.0);
    writeDoubleAttr(where, "height", 300.0);
    H5Gclose(where);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    writeFixedStringAttr(dwhat, "startdate", "20240431");
    writeFixedStringAttr(dwhat, "starttime", "120000");
    H5Gclose(dwhat);
    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 2);
    writeInt32Attr(dwhere, "nrays", 2);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);
    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 1, 2, 3, 4 });
    H5Gclose(d1);
    H5Gclose(ds);
    H5Fclose(file);

    BOOST_CHECK(readWithIOHDF5(fname) == nullptr);
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_Compressed_Gzip_And_InvalidBuffer)
{
  // Register built-in DataFilters (including "gz") so IOURL::read auto-decompresses
  DataFilter::introduceSelf();

  // Verify *.h5.gz URL recognition rule from RAPIOConfig/rapiosettings.xml
  const std::string settingsPath = std::string(SOURCE_PATH) + "/RAPIOConfig/rapiosettings.xml";
  auto settingsDoc = IODataType::read<PTreeData>(settingsPath, "xml");
  BOOST_REQUIRE(settingsDoc != nullptr);
  BOOST_REQUIRE(ConfigIODataType::readSettings(settingsDoc));
  BOOST_CHECK_EQUAL(URLRecognizer::recognizeBuilder("file:///tmp/test_odim_compressed.h5.gz"), "hdf5");

  // 1) Valid gzip-compressed ODIM_H5 SCAN file
  {
    const std::string h5Name = "test_odim_compressed.h5";
    const std::string gzName = "test_odim_compressed.h5.gz";
    TempFileGuard h5Guard(h5Name);
    TempFileGuard gzGuard(gzName);

    hid_t file = H5Fcreate(h5Name.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    BOOST_REQUIRE_GE(file, 0);

    writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

    hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(what, "object", "SCAN");
    writeFixedStringAttr(what, "source", "NOD:kgzip_test");
    writeFixedStringAttr(what, "date", "20240501");
    writeFixedStringAttr(what, "time", "120000");
    H5Gclose(what);

    hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(where, "lat", 35.5);
    writeDoubleAttr(where, "lon", -97.5);
    writeDoubleAttr(where, "height", 350.0);
    H5Gclose(where);

    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    writeFixedStringAttr(dwhat, "startdate", "20240501");
    writeFixedStringAttr(dwhat, "starttime", "120000");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeInt32Attr(dwhere, "a1gate", 0);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 2);
    writeInt32Attr(dwhere, "nrays", 2);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    writeDoubleAttr(dwhere, "rstart", 0.0);
    H5Gclose(dwhere);

    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    writeDoubleAttr(d1w, "gain", 0.5);
    writeDoubleAttr(d1w, "offset", -32.0);
    writeDoubleAttr(d1w, "nodata", 255.0);
    writeDoubleAttr(d1w, "undetect", 0.0);
    H5Gclose(d1w);

    std::vector<unsigned char> dbzh = { 124, 255, 0, 100 };
    writeDataset2D(d1, "data", H5T_STD_U8LE, H5T_NATIVE_UCHAR, 2, 2, dbzh);
    H5Gclose(d1);
    H5Gclose(ds);
    H5Fclose(file);

    // Compress the HDF5 file into .h5.gz
    std::ifstream ifs(h5Name, std::ios::binary);
    BOOST_REQUIRE(ifs.good());
    std::vector<char> rawBytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    BOOST_REQUIRE(!rawBytes.empty());

    gzFile gz = gzopen(gzName.c_str(), "wb");
    BOOST_REQUIRE(gz != nullptr);
    const int written = gzwrite(gz, rawBytes.data(), static_cast<unsigned int>(rawBytes.size()));
    BOOST_REQUIRE_EQUAL(written, static_cast<int>(rawBytes.size()));
    BOOST_REQUIRE_EQUAL(gzclose(gz), Z_OK);

    // Read via both relative path and file:// URL
    const std::string absGzPath = std::filesystem::absolute(gzName).string();
    for (const std::string& input : { gzName, std::string("file://") + absGzPath }) {
      std::shared_ptr<DataType> dt = readWithIOHDF5(input);
      BOOST_REQUIRE(dt != nullptr);
      auto rs = std::dynamic_pointer_cast<RadialSet>(dt);
      BOOST_REQUIRE(rs != nullptr);
      BOOST_CHECK_EQUAL(rs->getRadarName(), "KGZIP_TEST");
      BOOST_CHECK_EQUAL(rs->getNumRadials(), 2u);
      BOOST_CHECK_EQUAL(rs->getNumGates(), 2u);
      const auto& v = rs->getFloat2DRef();
      BOOST_CHECK_CLOSE(v[0][0], 30.0f, 1e-4); // 0.5 * 124 - 32
      BOOST_CHECK_EQUAL(v[0][1], Constants::DataUnavailable);
      BOOST_CHECK_EQUAL(v[1][0], Constants::MissingData);
      BOOST_CHECK_CLOSE(v[1][1], 18.0f, 1e-4); // 0.5 * 100 - 32
    }
  }

  // 2) Gzipped non-HDF5 buffer must fail cleanly and return nullptr
  {
    const std::string badGzName = "test_invalid_hdf5.h5.gz";
    TempFileGuard badGuard(badGzName);
    const std::string junk = "not an hdf5 file";
    gzFile gz = gzopen(badGzName.c_str(), "wb");
    BOOST_REQUIRE(gz != nullptr);
    BOOST_REQUIRE_EQUAL(gzwrite(gz, junk.data(), static_cast<unsigned int>(junk.size())),
      static_cast<int>(junk.size()));
    BOOST_REQUIRE_EQUAL(gzclose(gz), Z_OK);

    BOOST_CHECK(readWithIOHDF5(badGzName) == nullptr);
  }
}

BOOST_AUTO_TEST_CASE(_HDF5_ODIM_IOConfigOverrides)
{
  const std::string fname = "test_odim_ioconfig_overrides.h5";
  TempFileGuard guard(fname);

  hid_t file = H5Fcreate(fname.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
  BOOST_REQUIRE_GE(file, 0);

  writeFixedStringAttr(file, "Conventions", "ODIM_H5/V2_4");

  hid_t what = H5Gcreate2(file, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeFixedStringAttr(what, "object", "PVOL");
  writeFixedStringAttr(what, "source", "NOD:korig_site");
  writeFixedStringAttr(what, "date", "20240501");
  writeFixedStringAttr(what, "time", "120000");
  H5Gclose(what);

  hid_t where = H5Gcreate2(file, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleAttr(where, "lat", 35.0);
  writeDoubleAttr(where, "lon", -97.0);
  writeDoubleAttr(where, "height", 300.0);
  H5Gclose(where);

  hid_t how = H5Gcreate2(file, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
  writeDoubleAttr(how, "beamwH", 1.2);
  H5Gclose(how);

  // dataset1: later timestamp (12:05:00), elangle=1.5, sweep-level beamwH=1.1
  {
    hid_t ds = H5Gcreate2(file, "dataset1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    writeFixedStringAttr(dwhat, "startdate", "20240501");
    writeFixedStringAttr(dwhat, "starttime", "120500");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(dwhere, "elangle", 1.5);
    writeInt32Attr(dwhere, "nbins", 2);
    writeInt32Attr(dwhere, "nrays", 2);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(dhow, "beamwH", 1.1);
    writeDoubleArrayAttr(dhow, "startazA", { 0.0, 180.0 });
    H5Gclose(dhow);

    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 1, 2, 3, 4 });
    H5Gclose(d1);
    H5Gclose(ds);
  }

  // dataset2: earlier timestamp (12:00:00), elangle=0.5 (inherits root beamwH=1.2)
  {
    hid_t ds = H5Gcreate2(file, "dataset2", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t dwhat = H5Gcreate2(ds, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(dwhat, "product", "SCAN");
    writeFixedStringAttr(dwhat, "startdate", "20240501");
    writeFixedStringAttr(dwhat, "starttime", "120000");
    H5Gclose(dwhat);

    hid_t dwhere = H5Gcreate2(ds, "where", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleAttr(dwhere, "elangle", 0.5);
    writeInt32Attr(dwhere, "nbins", 2);
    writeInt32Attr(dwhere, "nrays", 2);
    writeDoubleAttr(dwhere, "rscale", 250.0);
    H5Gclose(dwhere);

    hid_t dhow = H5Gcreate2(ds, "how", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeDoubleArrayAttr(dhow, "startazA", { 0.0, 180.0 });
    H5Gclose(dhow);

    hid_t d1 = H5Gcreate2(ds, "data1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    hid_t d1w = H5Gcreate2(d1, "what", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeFixedStringAttr(d1w, "quantity", "DBZH");
    H5Gclose(d1w);
    writeDataset2D(d1, "data", H5T_IEEE_F32LE, H5T_NATIVE_FLOAT, 2, 2, std::vector<float>{ 5, 6, 7, 8 });
    H5Gclose(d1);
    H5Gclose(ds);
  }

  H5Fclose(file);

  // 1) Default (no overrides): sorted temporally -> dataset2 (0.5) then dataset1 (1.5)
  {
    auto multi = std::dynamic_pointer_cast<MultiDataType>(readWithIOHDF5(fname));
    BOOST_REQUIRE(multi != nullptr);
    BOOST_REQUIRE_EQUAL(multi->size(), 2u);
    auto rs0 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0));
    auto rs1 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(1));
    BOOST_REQUIRE(rs0 != nullptr);
    BOOST_REQUIRE(rs1 != nullptr);
    BOOST_CHECK_EQUAL(rs0->getRadarName(), "KORIG_SITE");
    BOOST_CHECK_CLOSE(rs0->getElevationDegs(), 0.5f, 1e-4);
    BOOST_CHECK_CLOSE(rs0->getFloat1DRef(RadialSet::BeamWidth)[0], 1.2f, 1e-4);
    BOOST_CHECK_CLOSE(rs1->getElevationDegs(), 1.5f, 1e-4);
    BOOST_CHECK_CLOSE(rs1->getFloat1DRef(RadialSet::BeamWidth)[0], 1.1f, 1e-4);
  }

  // 2) Valid overrides: radar uppercased/trimmed, beamwidth overrides root & sweep, sortSweeps=false
  {
    IOConfig cfg;
    cfg.set("radar", " ktest_ovr ");
    cfg.set("beamwidth", "0.89");
    cfg.set("sortSweeps", "false");
    auto multi = std::dynamic_pointer_cast<MultiDataType>(readWithIOHDF5(fname, cfg));
    BOOST_REQUIRE(multi != nullptr);
    BOOST_REQUIRE_EQUAL(multi->size(), 2u);
    auto rs0 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0));
    auto rs1 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(1));
    BOOST_REQUIRE(rs0 != nullptr);
    BOOST_REQUIRE(rs1 != nullptr);
    BOOST_CHECK_EQUAL(rs0->getRadarName(), "KTEST_OVR");
    BOOST_CHECK_EQUAL(rs1->getRadarName(), "KTEST_OVR");
    BOOST_CHECK_CLOSE(rs0->getElevationDegs(), 1.5f, 1e-4); // dataset1 first (unsorted)
    BOOST_CHECK_CLOSE(rs1->getElevationDegs(), 0.5f, 1e-4);
    BOOST_CHECK_CLOSE(rs0->getFloat1DRef(RadialSet::BeamWidth)[0], 0.89f, 1e-4);
    BOOST_CHECK_CLOSE(rs1->getFloat1DRef(RadialSet::BeamWidth)[0], 0.89f, 1e-4);
  }

  // 3) Invalid overrides ignored gracefully without failing read
  for (const char * badBw : { "bad", "-1.0", "0.89abc" }) {
    IOConfig cfg;
    cfg.set("beamwidth", badBw);
    cfg.set("sortSweeps", "maybe");
    auto multi = std::dynamic_pointer_cast<MultiDataType>(readWithIOHDF5(fname, cfg));
    BOOST_REQUIRE(multi != nullptr);
    BOOST_REQUIRE_EQUAL(multi->size(), 2u);
    auto rs0 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(0));
    auto rs1 = std::dynamic_pointer_cast<RadialSet>(multi->getDataType(1));
    BOOST_REQUIRE(rs0 != nullptr);
    BOOST_REQUIRE(rs1 != nullptr);
    BOOST_CHECK_CLOSE(rs0->getElevationDegs(), 0.5f, 1e-4); // Kept default sortSweeps=true
    BOOST_CHECK_CLOSE(rs0->getFloat1DRef(RadialSet::BeamWidth)[0], 1.2f, 1e-4);
    BOOST_CHECK_CLOSE(rs1->getFloat1DRef(RadialSet::BeamWidth)[0], 1.1f, 1e-4);
  }
}

BOOST_AUTO_TEST_SUITE_END()
