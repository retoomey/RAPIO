#include "rMDMFileReader.h"

#include <rDataGrid.h>
#include <rError.h>
#include <rIOURL.h>
#include <rMultiDataType.h>

#include <algorithm>
#include <cstring>

namespace rapio {

namespace {

void
attachHeaderMetadata(
  DataGrid        & grid,
  const MDMHeader & hdr,
  const std::string& rawName,
  const std::string& verticalCoord,
  const std::string& verticalUnits)
{
  if (!hdr.siteId.empty()) {
    grid.setString("site_id", hdr.siteId);
  }
  grid.setString("product_name", hdr.productName);
  grid.setString("product_description", hdr.productDescription);
  grid.setLong("product_id", static_cast<long>(hdr.productId));
  grid.setLong("product_type", static_cast<long>(hdr.productType));

  grid.setString("model_name", hdr.modelName);
  grid.setLong("forecast_hour", static_cast<long>(hdr.forecastHour));
  grid.setString("model_run_date", hdr.modelRunDate);
  grid.setString("model_run_time", hdr.modelRunTime);
  grid.setString("valid_date", hdr.validDate);
  grid.setString("valid_time", hdr.validTimeStr);

  grid.setString("projection", hdr.projection);
  grid.setString("coord_system", hdr.coordSystem);
  grid.setDouble("lat_lower_left", hdr.latLowerLeft);
  grid.setDouble("lon_lower_left", hdr.lonLowerLeft);
  grid.setDouble("lat_upper_right", hdr.latUpperRight);
  grid.setDouble("lon_upper_right", hdr.lonUpperRight);
  grid.setDouble("lat_tang_pt", hdr.latTangent);
  grid.setDouble("lon_tang_pt", hdr.lonTangent);

  grid.setString("mdm_raw_name", rawName);
  grid.setString("vertical_coord", verticalCoord);
  grid.setString("vertical_units", verticalUnits);
}

} // namespace

std::shared_ptr<DataType>
MDMFileReader::readFile(const std::string& filename, IOConfig& config)
{
  URL               url(filename);
  std::vector<char> buf;

  if ((IOURL::read(url, buf) <= 0) || buf.empty()) {
    fLogSevere("MDMFileReader: Failed to read file '{}'", filename);
    return nullptr;
  }

  std::string siteHint = config.get("radar", config.get("site", config.get("s", "")));

  if (siteHint.empty()) {
    siteHint = MDMDecoder::extractSiteIdFromFilename(filename);
  }

  return readFromBuffer(buf, config, siteHint);
}

std::shared_ptr<DataType>
MDMFileReader::readFromBuffer(
  const std::vector<char>& buffer,
  IOConfig               & config,
  const std::string      & siteIdHint)
{
  if (buffer.empty()) {
    fLogSevere("MDMFileReader: Input buffer is empty");
    return nullptr;
  }

  MDMDecoder decoder;

  if (!siteIdHint.empty()) {
    decoder.setSiteIdHint(siteIdHint);
  } else {
    const std::string cfgSite = config.get("radar", config.get("site", config.get("s", "")));
    if (!cfgSite.empty()) {
      decoder.setSiteIdHint(cfgSite);
    }
  }

  if (!decoder.decode(buffer)) {
    fLogSevere("MDMFileReader: Failed to decode MDM payload: {}", decoder.getLastError());
    return nullptr;
  }

  const MDMHeader& hdr = decoder.getHeader();
  const LLH        centerLoc(
    0.5 * (hdr.latLowerLeft + hdr.latUpperRight),
    0.5 * (hdr.lonLowerLeft + hdr.lonUpperRight),
    0.0);

  const std::string filterVar = config.get("variable", config.get("type", ""));

  auto multi = MultiDataType::Create();

  // TODO(Phase 2): Implement Lambert Conformal -> Lat/Lon coordinate computation
  // (2D Latitude/Longitude grids) and resampling into LatLonGrid / LatLonHeightGrid,
  // plus generalized vertical coordinate support in RAPIO without modifying LatLonHeightGrid here.

  for (const auto& var3d : decoder.getVariables3D()) {
    if (!filterVar.empty() && (var3d.name != filterVar) && (var3d.rawName != filterVar)) {
      continue;
    }

    const size_t nLevels = var3d.pressureLevels.size();
    const size_t nY      = var3d.numY;
    const size_t nX      = var3d.numX;

    if ((nLevels == 0) || (nY == 0) || (nX == 0) ||
      (var3d.values.size() != (nLevels * nY * nX)))
    {
      fLogInfo("MDMFileReader: Skipping malformed 3D variable '{}'", var3d.name);
      continue;
    }

    auto grid = DataGrid::Create(
      var3d.name,
      var3d.units,
      centerLoc,
      hdr.validTime,
      { nLevels, nY, nX },
      { "Pressure", "Y", "X" });

    grid->setSubType("PressureLevels");

    auto& dataArr = grid->addFloat3DRef(Constants::PrimaryDataName, var3d.units, { 0, 1, 2 });
    const size_t totalElems = nLevels * nY * nX;

    std::memcpy(dataArr.data(), var3d.values.data(), totalElems * sizeof(float));

    auto& pressArr = grid->addFloat1DRef("Pressure", "mb", { 0 });

    std::memcpy(pressArr.data(), var3d.pressureLevels.data(), nLevels * sizeof(float));

    attachHeaderMetadata(*grid, hdr, var3d.rawName, "Pressure", "mb");
    multi->addDataType(grid);
  }

  for (const auto& var2d : decoder.getVariables2D()) {
    if (!filterVar.empty() && (var2d.name != filterVar) && (var2d.rawName != filterVar)) {
      continue;
    }

    const size_t nY = var2d.numY;
    const size_t nX = var2d.numX;

    if ((nY == 0) || (nX == 0) || (var2d.values.size() != (nY * nX))) {
      fLogInfo("MDMFileReader: Skipping malformed 2D variable '{}'", var2d.name);
      continue;
    }

    auto grid = DataGrid::Create(
      var2d.name,
      var2d.units,
      centerLoc,
      hdr.validTime,
      { nY, nX },
      { "Y", "X" });

    grid->setSubType("Surface");

    auto& dataArr = grid->addFloat2DRef(Constants::PrimaryDataName, var2d.units, { 0, 1 });

    std::memcpy(dataArr.data(), var2d.values.data(), nY * nX * sizeof(float));

    attachHeaderMetadata(*grid, hdr, var2d.rawName, var2d.levelName, "surface");
    multi->addDataType(grid);
  }

  if (multi->size() == 0) {
    fLogInfo("MDMFileReader: No matching MDM fields extracted");
    return nullptr;
  }

  return MultiDataType::Simplify(multi);
}

} // namespace rapio
