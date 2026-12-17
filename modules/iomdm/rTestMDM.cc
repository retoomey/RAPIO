#include "rBOOSTTest.h"

#include "rIOMDM.h"
#include "rMDMDecoder.h"
#include "rMDMFileReader.h"

#include <rDataGrid.h>
#include <rIODataType.h>
#include <rMultiDataType.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <vector>

#ifndef MDM_TEST_FILE
# define MDM_TEST_FILE "webexample/KAKQ20200815_165737_V06_MDM"
#endif

using namespace rapio;

namespace {

std::string
resolveTestFile()
{
  std::string filePath = MDM_TEST_FILE;

  if (!std::filesystem::exists(filePath)) {
    filePath = "webexample/KAKQ20200815_165737_V06_MDM";
  }
  if (!std::filesystem::exists(filePath)) {
    filePath = "../../webexample/KAKQ20200815_165737_V06_MDM";
  }
  return filePath;
}

struct FieldStats {
  double minVal  = std::numeric_limits<double>::infinity();
  double maxVal  = -std::numeric_limits<double>::infinity();
  double meanVal = 0.0;
  size_t count   = 0;
  bool   allFinite = true;
};

FieldStats
computeStats(const float * ptr, size_t n)
{
  FieldStats st;
  double     sum = 0.0;

  st.count = n;
  for (size_t i = 0; i < n; ++i) {
    const float v = ptr[i];
    if (!std::isfinite(v)) {
      st.allFinite = false;
      continue;
    }
    if (v < st.minVal) {
      st.minVal = v;
    }
    if (v > st.maxVal) {
      st.maxVal = v;
    }
    sum += static_cast<double>(v);
  }
  if (n > 0) {
    st.meanVal = sum / static_cast<double>(n);
  }
  return st;
}

} // namespace

BOOST_AUTO_TEST_CASE(TEST_MDM_READ_REAL_FILE_VIA_PLUGIN)
{
  const std::string filePath = resolveTestFile();

  BOOST_REQUIRE_MESSAGE(std::filesystem::exists(filePath),
    "MDM test file not found: " << filePath);

  IOConfig config;

  config.setParams(filePath);

  auto dt    = IODataType::read("mdm", config);
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);

  BOOST_REQUIRE_MESSAGE(dt != nullptr, "IODataType::read(\"mdm\", config) returned nullptr");
  BOOST_REQUIRE_MESSAGE(multi != nullptr, "Expected MultiDataType from MDM reader");
  BOOST_CHECK_EQUAL(multi->size(), 6u);

  std::map<std::string, std::shared_ptr<DataGrid> > gridsByName;

  for (size_t i = 0; i < multi->size(); ++i) {
    auto grid = std::dynamic_pointer_cast<DataGrid>(multi->getDataType(i));
    BOOST_REQUIRE(grid != nullptr);
    gridsByName[grid->getTypeName()] = grid;
  }

  // Verify expected 3D and 2D variables are present
  const std::vector<std::string> expected3D = {
    "GeopotentialHeight",
    "RelativeHumidity",
    "Temperature",
    "Uwind",
    "Vwind"
  };

  for (const auto& name : expected3D) {
    BOOST_REQUIRE_MESSAGE(gridsByName.count(name) == 1, "Missing 3D variable: " << name);
  }
  BOOST_REQUIRE_MESSAGE(gridsByName.count("SfcPressure") == 1, "Missing 2D variable: SfcPressure");

  // Print header & pressure levels from the Temperature grid
  auto tempGrid = gridsByName["Temperature"];

  std::string siteId, prodName, prodDesc, modelName, runDate, runTime, valDate, valTime, proj, coordSys;
  long        prodId = 0, prodType = 0, fhr = 0;
  double      latLL = 0.0, lonLL = 0.0, latUR = 0.0, lonUR = 0.0, latTan = 0.0, lonTan = 0.0;

  BOOST_CHECK(tempGrid->getString("site_id", siteId));
  BOOST_CHECK(tempGrid->getString("product_name", prodName));
  BOOST_CHECK(tempGrid->getString("product_description", prodDesc));
  BOOST_CHECK(tempGrid->getLong("product_id", prodId));
  BOOST_CHECK(tempGrid->getLong("product_type", prodType));
  BOOST_CHECK(tempGrid->getString("model_name", modelName));
  BOOST_CHECK(tempGrid->getLong("forecast_hour", fhr));
  BOOST_CHECK(tempGrid->getString("model_run_date", runDate));
  BOOST_CHECK(tempGrid->getString("model_run_time", runTime));
  BOOST_CHECK(tempGrid->getString("valid_date", valDate));
  BOOST_CHECK(tempGrid->getString("valid_time", valTime));
  BOOST_CHECK(tempGrid->getString("projection", proj));
  BOOST_CHECK(tempGrid->getString("coord_system", coordSys));
  BOOST_CHECK(tempGrid->getDouble("lat_lower_left", latLL));
  BOOST_CHECK(tempGrid->getDouble("lon_lower_left", lonLL));
  BOOST_CHECK(tempGrid->getDouble("lat_upper_right", latUR));
  BOOST_CHECK(tempGrid->getDouble("lon_upper_right", lonUR));
  BOOST_CHECK(tempGrid->getDouble("lat_tang_pt", latTan));
  BOOST_CHECK(tempGrid->getDouble("lon_tang_pt", lonTan));

  BOOST_CHECK_EQUAL(siteId, "KAKQ");
  BOOST_CHECK_EQUAL(prodName, "Env Grid Data");
  BOOST_CHECK_EQUAL(prodId, 99);
  BOOST_CHECK_EQUAL(prodType, 7);
  BOOST_CHECK_EQUAL(modelName, "RUC 13km");
  BOOST_CHECK_EQUAL(fhr, 2);
  BOOST_CHECK_EQUAL(proj, "Lambert Conformal");
  BOOST_CHECK_EQUAL(coordSys, "Cartesian");
  BOOST_CHECK_EQUAL(tempGrid->getTime().getString("%Y-%m-%d %H:%M:%S"), "2020-08-15 17:00:00");

  std::cout << "\n==================== MDM DECODED DUMP ====================\n"
            << "File          : " << filePath << "\n"
            << "Site ID       : " << siteId << "\n"
            << "Product       : " << prodName << " (" << prodDesc << ") id=" << prodId
            << " type=" << prodType << "\n"
            << "Model         : " << modelName << " (forecast_hr=" << fhr << ")\n"
            << "Model Run     : " << runDate << " " << runTime << " UTC\n"
            << "Valid Time    : " << valDate << " " << valTime << " UTC ("
            << tempGrid->getTime().getString() << ")\n"
            << "Projection    : " << proj << " (" << coordSys << ")\n"
            << "Tangent Point : lat=" << latTan << ", lon=" << lonTan << "\n"
            << "Domain Bounds : LL=(" << latLL << ", " << lonLL << ") UR=("
            << latUR << ", " << lonUR << ")\n";

  const auto& pressArr = tempGrid->getFloat1DRef("Pressure");

  BOOST_CHECK_EQUAL(pressArr.size(), 33u);
  BOOST_CHECK_CLOSE(pressArr[0], 1000.0f, 1e-4f);
  BOOST_CHECK_CLOSE(pressArr[32], 100.0f, 1e-4f);

  std::cout << "Pressure Lvls : [" << pressArr.size() << "] ";
  for (size_t k = 0; k < pressArr.size(); ++k) {
    std::cout << pressArr[k] << (k + 1 < pressArr.size() ? ", " : " mb\n");
  }
  std::cout << "----------------------------------------------------------\n";

  // Check each 3D variable
  for (const auto& name : expected3D) {
    auto grid = gridsByName[name];
    const auto& dims = grid->getDims();

    BOOST_REQUIRE_EQUAL(dims.size(), 3u);
    BOOST_CHECK_EQUAL(dims[0].name(), "Pressure");
    BOOST_CHECK_EQUAL(dims[0].size(), 33u);
    BOOST_CHECK_EQUAL(dims[1].name(), "Y");
    BOOST_CHECK_EQUAL(dims[1].size(), 60u);
    BOOST_CHECK_EQUAL(dims[2].name(), "X");
    BOOST_CHECK_EQUAL(dims[2].size(), 60u);
    BOOST_CHECK_EQUAL(grid->getSubType(), "PressureLevels");

    auto pCoord = grid->getFloat1D("Pressure");
    BOOST_REQUIRE(pCoord != nullptr);
    BOOST_CHECK_EQUAL(pCoord->ref().size(), 33u);

    auto& arr3d = grid->getFloat3DRef();
    const FieldStats st = computeStats(arr3d.data(), arr3d.num_elements());

    BOOST_CHECK(st.allFinite);
    BOOST_CHECK_EQUAL(st.count, 33u * 60u * 60u);

    if (name == "Temperature") {
      BOOST_CHECK_GT(st.minVal, 150.0);
      BOOST_CHECK_LT(st.maxVal, 350.0);
    } else if (name == "RelativeHumidity") {
      BOOST_CHECK_GE(st.minVal, 0.0);
      BOOST_CHECK_LE(st.maxVal, 105.0);
    } else if (name == "GeopotentialHeight") {
      BOOST_CHECK_GT(st.minVal, -500.0);
      BOOST_CHECK_LT(st.maxVal, 25000.0);
    } else if ((name == "Uwind") || (name == "Vwind")) {
      BOOST_CHECK_GT(st.minVal, -150.0);
      BOOST_CHECK_LT(st.maxVal, 150.0);
    }

    std::cout << std::fixed << std::setprecision(4)
              << "3D Field: " << std::setw(18) << std::left << name
              << " units=" << std::setw(6) << grid->getUnits()
              << " dims=[" << dims[0].size() << "x" << dims[1].size() << "x" << dims[2].size() << "]"
              << " min=" << st.minVal
              << " max=" << st.maxVal
              << " mean=" << st.meanVal
              << " samples(lvl0[0,0], lvl0[30,30], lvl32[30,30])=("
              << arr3d[0][0][0] << ", " << arr3d[0][30][30] << ", " << arr3d[32][30][30] << ")\n";
  }

  // Check 2D surface variable
  {
    auto sfcGrid = gridsByName["SfcPressure"];
    const auto& dims = sfcGrid->getDims();

    BOOST_REQUIRE_EQUAL(dims.size(), 2u);
    BOOST_CHECK_EQUAL(dims[0].name(), "Y");
    BOOST_CHECK_EQUAL(dims[0].size(), 60u);
    BOOST_CHECK_EQUAL(dims[1].name(), "X");
    BOOST_CHECK_EQUAL(dims[1].size(), 60u);
    BOOST_CHECK_EQUAL(sfcGrid->getSubType(), "Surface");

    auto& arr2d = sfcGrid->getFloat2DRef();
    const FieldStats st = computeStats(arr2d.data(), arr2d.num_elements());

    BOOST_CHECK(st.allFinite);
    BOOST_CHECK_EQUAL(st.count, 60u * 60u);
    BOOST_CHECK_GT(st.minVal, 50000.0);
    BOOST_CHECK_LT(st.maxVal, 110000.0);

    std::cout << std::fixed << std::setprecision(4)
              << "2D Field: " << std::setw(18) << std::left << "SfcPressure"
              << " units=" << std::setw(6) << sfcGrid->getUnits()
              << " dims=[" << dims[0].size() << "x" << dims[1].size() << "]"
              << " min=" << st.minVal
              << " max=" << st.maxVal
              << " mean=" << st.meanVal
              << " samples([0,0], [30,30], [59,59])=("
              << arr2d[0][0] << ", " << arr2d[30][30] << ", " << arr2d[59][59] << ")\n";
  }
  std::cout << "==========================================================\n";
}

BOOST_AUTO_TEST_CASE(TEST_MDM_READ_FROM_BUFFER)
{
  const std::string filePath = resolveTestFile();

  BOOST_REQUIRE(std::filesystem::exists(filePath));

  std::ifstream ifs(filePath, std::ios::binary | std::ios::ate);

  BOOST_REQUIRE(ifs.is_open());
  const std::streamsize sz = ifs.tellg();

  BOOST_REQUIRE_GT(sz, 0);
  ifs.seekg(0, std::ios::beg);

  std::vector<char> rawBytes(static_cast<size_t>(sz));

  BOOST_REQUIRE(ifs.read(rawBytes.data(), sz));

  auto dt    = IODataType::readBuffer<DataType>(rawBytes, "mdm");
  auto multi = std::dynamic_pointer_cast<MultiDataType>(dt);

  BOOST_REQUIRE(dt != nullptr);
  BOOST_REQUIRE(multi != nullptr);
  BOOST_CHECK_EQUAL(multi->size(), 6u);

  for (size_t i = 0; i < multi->size(); ++i) {
    auto grid = std::dynamic_pointer_cast<DataGrid>(multi->getDataType(i));
    BOOST_REQUIRE(grid != nullptr);
    const auto& dims = grid->getDims();

    if (dims.size() == 3) {
      BOOST_CHECK_EQUAL(dims[0].size(), 33u);
      BOOST_CHECK_EQUAL(dims[1].size(), 60u);
      BOOST_CHECK_EQUAL(dims[2].size(), 60u);
      auto& arr = grid->getFloat3DRef();
      BOOST_CHECK(computeStats(arr.data(), arr.num_elements()).allFinite);
    } else {
      BOOST_REQUIRE_EQUAL(dims.size(), 2u);
      BOOST_CHECK_EQUAL(dims[0].size(), 60u);
      BOOST_CHECK_EQUAL(dims[1].size(), 60u);
      auto& arr = grid->getFloat2DRef();
      BOOST_CHECK(computeStats(arr.data(), arr.num_elements()).allFinite);
    }
  }
}

BOOST_AUTO_TEST_CASE(TEST_MDM_FILTER_AND_ERROR_HANDLING)
{
  const std::string filePath = resolveTestFile();

  BOOST_REQUIRE(std::filesystem::exists(filePath));

  IOConfig config;

  config.setParams(filePath);
  config.set("variable", "Temperature");

  auto dt   = IODataType::read("mdm", config);
  auto grid = std::dynamic_pointer_cast<DataGrid>(dt);

  BOOST_REQUIRE_MESSAGE(grid != nullptr, "Filtered read should simplify to a single DataGrid");
  BOOST_CHECK_EQUAL(grid->getTypeName(), "Temperature");
  BOOST_REQUIRE_EQUAL(grid->getDims().size(), 3u);
  BOOST_CHECK_EQUAL(grid->getDims()[0].size(), 33u);
  BOOST_CHECK_EQUAL(grid->getDims()[1].size(), 60u);
  BOOST_CHECK_EQUAL(grid->getDims()[2].size(), 60u);

  // Empty and invalid buffers should fail gracefully
  std::vector<char> emptyBuf;
  std::vector<char> badBuf = { 'N', 'O', 'T', '_', 'M', 'D', 'M', '!' };

  BOOST_CHECK(IODataType::readBuffer<DataType>(emptyBuf, "mdm") == nullptr);
  BOOST_CHECK(IODataType::readBuffer<DataType>(badBuf, "mdm") == nullptr);
}
