#include "rGridGenerator.h"

#include "rError.h"
#include "rFactory.h"
#include "rStrings.h"

#include <algorithm>
#include <cmath>
#include <random>

using namespace rapio;

namespace {
constexpr double kMetersPerDegreeLat = Constants::EarthRadiusM * DEG_TO_RAD;

bool
parsePair(std::string_view text, double& first, double& second)
{
  const auto parts = IOFakeDataGenerator::parseCommaList(text);

  if (parts.empty()) {
    return false;
  }
  try {
    first  = std::stod(parts[0]);
    second = (parts.size() >= 2) ? std::stod(parts[1]) : first;
  } catch (const std::exception&) {
    return false;
  }
  return true;
}
} // namespace

void
GridGenerator::introduceSelf()
{
  Factory<IOFakeDataGenerator>::introduce("grid", std::make_shared<GridGenerator>());
}

std::string
GridGenerator::getHelpString() const
{
  return
    "Synthetic LatLonGrid stream (replaces create_synthetic_input). Example: fake=grid?nw=37,-100&se=33,-95&res=0.05&count=10\n"
    "    Options: nw=<lat,lon>, se=<lat,lon>, res=<dlat[,dlon]>, alt=<km>, type=<name>, units=<str>,\n"
    "             pattern=<storm|constant|gradient|checker|noise|missing>, val=<v>, bg=<v>, peak=<v>,\n"
    "             lat/lon=<storm center>, rx/ry=<km>, u/v=<m/s>, gx/gy=<growth/step>, checker=<cells>";
}

std::shared_ptr<GridGenerator>
GridGenerator::create(const Config& cfgIn)
{
  Config cfg = cfgIn;

  if ((cfg.nwLatDeg <= cfg.seLatDeg) || (cfg.seLonDeg <= cfg.nwLonDeg)) {
    fLogSevere("GridGenerator invalid bounds: nw=({},{}) se=({},{})",
      cfg.nwLatDeg, cfg.nwLonDeg, cfg.seLatDeg, cfg.seLonDeg);
    return nullptr;
  }
  if ((cfg.latSpacing <= 0.0) || (cfg.lonSpacing <= 0.0)) {
    fLogSevere("GridGenerator invalid resolution: ({},{})", cfg.latSpacing, cfg.lonSpacing);
    return nullptr;
  }

  const size_t numLats = std::max<size_t>(1,
      static_cast<size_t>(std::lround((cfg.nwLatDeg - cfg.seLatDeg) / cfg.latSpacing)));
  const size_t numLons = std::max<size_t>(1,
      static_cast<size_t>(std::lround((cfg.seLonDeg - cfg.nwLonDeg) / cfg.lonSpacing)));

  if (cfg.products.empty()) {
    cfg.products.push_back(cfg.product);
  } else {
    cfg.product = cfg.products.front();
  }
  if (cfg.colorMap.empty()) {
    cfg.colorMap = cfg.product;
  }
  cfg.pattern = Strings::makeLower(cfg.pattern);

  if (!cfg.hasCustomCenter) {
    cfg.centerLatDeg = 0.5 * (cfg.nwLatDeg + cfg.seLatDeg);
    cfg.centerLonDeg = 0.5 * (cfg.nwLonDeg + cfg.seLonDeg);
  }

  auto inst = std::make_shared<GridGenerator>();

  inst->myConfig          = cfg;
  inst->myNumLats         = numLats;
  inst->myNumLons         = numLons;
  inst->myStartTime       = cfg.startTime;
  inst->myHasStartTime    = cfg.hasStartTime;
  inst->myEndTime         = cfg.endTime;
  inst->myHasEndTime      = cfg.hasEndTime;
  inst->myCount           = cfg.count;
  inst->myHasCount        = cfg.hasCount;
  inst->myStepInterval    = cfg.stepInterval;
  inst->myPollInterval    = cfg.hasPollInterval ? cfg.pollInterval : cfg.stepInterval;
  inst->myHasPollInterval = cfg.hasPollInterval;
  inst->mySeed     = cfg.seed;
  inst->myProducts = cfg.products;

  return inst;
} // GridGenerator::create

std::shared_ptr<IOFakeDataGenerator>
GridGenerator::create(const FakeSpec& spec) const
{
  auto helper = std::make_shared<GridGenerator>();

  // Set grid-friendly defaults before parsing common options
  helper->myStepInterval = TimeDuration::Seconds(300);
  helper->myCount        = 10;
  if (!helper->parseCommonOptions(spec)) {
    return nullptr;
  }

  Config cfg;

  cfg.startTime       = helper->myStartTime;
  cfg.hasStartTime    = helper->myHasStartTime;
  cfg.endTime         = helper->myEndTime;
  cfg.hasEndTime      = helper->myHasEndTime;
  cfg.count           = helper->myCount;
  cfg.hasCount        = helper->myHasCount;
  cfg.stepInterval    = helper->myStepInterval;
  cfg.pollInterval    = helper->myPollInterval;
  cfg.hasPollInterval = helper->myHasPollInterval;
  cfg.seed     = helper->mySeed;
  cfg.products = helper->myProducts;

  const URL& url = spec.url;
  std::string strVal;
  double dval = 0.0;

  if (getQueryString(url, "nw", strVal)) {
    if (!parsePair(strVal, cfg.nwLatDeg, cfg.nwLonDeg)) {
      fLogSevere("GridGenerator invalid nw parameter '{}'", strVal);
      return nullptr;
    }
  }
  if (getQueryString(url, "se", strVal)) {
    if (!parsePair(strVal, cfg.seLatDeg, cfg.seLonDeg)) {
      fLogSevere("GridGenerator invalid se parameter '{}'", strVal);
      return nullptr;
    }
  }
  if (getQueryString(url, "res", strVal)) {
    if (!parsePair(strVal, cfg.latSpacing, cfg.lonSpacing)) {
      fLogSevere("GridGenerator invalid res parameter '{}'", strVal);
      return nullptr;
    }
  }
  if (url.hasQuery("alt") && getQueryDouble(url, "alt", dval)) {
    cfg.altKM = dval;
  }
  if (getQueryString(url, "type", strVal) && !strVal.empty()) {
    cfg.product = strVal;
  }
  if (getQueryString(url, "units", strVal)) {
    cfg.units = strVal;
  }
  if (getQueryString(url, "colormap", strVal)) {
    cfg.colorMap = strVal;
  }
  if (getQueryString(url, "pattern", strVal)) {
    cfg.pattern = strVal;
  }
  if (url.hasQuery("val") && getQueryDouble(url, "val", dval)) {
    cfg.constantVal = static_cast<float>(dval);
  }
  if (url.hasQuery("bg") && getQueryDouble(url, "bg", dval)) {
    cfg.background = static_cast<float>(dval);
  }
  if (url.hasQuery("peak") && getQueryDouble(url, "peak", dval)) {
    cfg.peak = static_cast<float>(dval);
  }
  if (url.hasQuery("checker")) {
    size_t c = 0;
    if (getQuerySizeT(url, "checker", c) && (c > 0)) {
      cfg.checkerSize = c;
    }
  }

  if (url.hasQuery("lat") && url.hasQuery("lon")) {
    if (getQueryDouble(url, "lat", cfg.centerLatDeg) &&
      getQueryDouble(url, "lon", cfg.centerLonDeg))
    {
      cfg.hasCustomCenter = true;
    }
  }
  if (url.hasQuery("rx") && getQueryDouble(url, "rx", dval) && (dval > 0.0)) {
    cfg.rxKM = dval;
  }
  if (url.hasQuery("ry") && getQueryDouble(url, "ry", dval) && (dval > 0.0)) {
    cfg.ryKM = dval;
  }
  if (url.hasQuery("u")) {
    getQueryDouble(url, "u", cfg.uMs);
  }
  if (url.hasQuery("v")) {
    getQueryDouble(url, "v", cfg.vMs);
  }
  if (url.hasQuery("gx")) {
    getQueryDouble(url, "gx", cfg.gxPerStep);
  }
  if (url.hasQuery("gy")) {
    getQueryDouble(url, "gy", cfg.gyPerStep);
  }

  return GridGenerator::create(cfg);
} // GridGenerator::create

std::vector<Record>
GridGenerator::generateRecords(size_t stepIndex, const Time& time, const std::string& instanceToken)
{
  std::vector<Record> records;
  const std::string subType = fmt::format("{:05.2f}", static_cast<float>(myConfig.altKM));

  for (const auto& prod : myConfig.products) {
    const std::string payload = fmt::format("step={};prod={}", stepIndex, prod);
    records.push_back(makeFakeRecord(instanceToken, payload, time, prod, subType, "GRID"));
  }
  return records;
}

void
GridGenerator::fillGrid(LatLonGrid& grid, size_t stepIndex, const Time& time) const
{
  auto dataPtr = grid.getFloat2D();
  auto& data   = dataPtr->ref();
  const std::string& pat = myConfig.pattern;

  if (pat == "missing") {
    dataPtr->fill(Constants::MissingData);
    return;
  }

  if (pat == "constant") {
    dataPtr->fill(myConfig.constantVal);
    return;
  }

  if (pat == "gradient") {
    for (size_t i = 0; i < myNumLats; ++i) {
      const float latFrac = (myNumLats > 1) ?
        static_cast<float>(i) / static_cast<float>(myNumLats - 1) : 0.0f;
      for (size_t j = 0; j < myNumLons; ++j) {
        const float lonFrac = (myNumLons > 1) ?
          static_cast<float>(j) / static_cast<float>(myNumLons - 1) : 0.0f;
        data[i][j] = 60.0f * (0.5f * latFrac + 0.5f * lonFrac);
      }
    }
    return;
  }

  if (pat == "checker") {
    const size_t sz = std::max<size_t>(1, myConfig.checkerSize);
    for (size_t i = 0; i < myNumLats; ++i) {
      for (size_t j = 0; j < myNumLons; ++j) {
        const bool on = (((i / sz) + (j / sz)) % 2) == 0;
        data[i][j] = on ? myConfig.constantVal : 0.0f;
      }
    }
    return;
  }

  if (pat == "noise") {
    std::mt19937 rng(myConfig.seed + static_cast<uint32_t>(stepIndex));
    std::uniform_real_distribution<float> dist(0.0f, 60.0f);
    for (size_t i = 0; i < myNumLats; ++i) {
      for (size_t j = 0; j < myNumLons; ++j) {
        data[i][j] = dist(rng);
      }
    }
    return;
  }

  // Default: "storm" — advecting/growing Gaussian ellipse
  const double elapsedSec = (time - myStartTime).seconds();
  const double eastKM     = (myConfig.uMs * elapsedSec) / 1000.0;
  const double northKM    = (myConfig.vMs * elapsedSec) / 1000.0;

  const double cosLat = std::max(0.01, std::cos(myConfig.centerLatDeg * DEG_TO_RAD));
  const double curLat = myConfig.centerLatDeg + (northKM * 1000.0) / kMetersPerDegreeLat;
  const double curLon = myConfig.centerLonDeg + (eastKM * 1000.0) / (kMetersPerDegreeLat * cosLat);

  const double scaleX = std::max(0.05, std::pow(1.0 + myConfig.gxPerStep, static_cast<double>(stepIndex)));
  const double scaleY = std::max(0.05, std::pow(1.0 + myConfig.gyPerStep, static_cast<double>(stepIndex)));
  const double rxKM   = myConfig.rxKM * scaleX;
  const double ryKM   = myConfig.ryKM * scaleY;
  const double invRx2 = 1.0 / (rxKM * rxKM);
  const double invRy2 = 1.0 / (ryKM * ryKM);

  for (size_t i = 0; i < myNumLats; ++i) {
    const double latDeg      = myConfig.nwLatDeg - static_cast<double>(i) * myConfig.latSpacing;
    const double dyKM        = (latDeg - curLat) * kMetersPerDegreeLat / 1000.0;
    const double dyTerm      = dyKM * dyKM * invRy2;
    const double avgLatRad   = ((latDeg + curLat) * 0.5) * DEG_TO_RAD;
    const double kmPerDegLon = kMetersPerDegreeLat * std::cos(avgLatRad) / 1000.0;

    for (size_t j = 0; j < myNumLons; ++j) {
      const double lonDeg = myConfig.nwLonDeg + static_cast<double>(j) * myConfig.lonSpacing;
      const double dxKM   = (lonDeg - curLon) * kmPerDegLon;
      const double expo   = -0.5 * (dxKM * dxKM * invRx2 + dyTerm);
      if (expo < -9.0) {
        data[i][j] = myConfig.background;
      } else {
        const float val = static_cast<float>(myConfig.peak * std::exp(expo));
        data[i][j] = (val >= 1.0f) ? val : myConfig.background;
      }
    }
  }
} // GridGenerator::fillGrid

std::shared_ptr<DataType>
GridGenerator::createDataType(const Record& rec) const
{
  const auto& params = rec.getParams();
  std::map<std::string, std::string> payload;

  if (params.size() >= 3) {
    payload = parsePayload(params[2]);
  }

  size_t stepIndex = 0;
  auto stepIt      = payload.find("step");

  if (stepIt != payload.end()) {
    try {
      stepIndex = static_cast<size_t>(std::stoull(stepIt->second));
    } catch (const std::exception&) { }
  }

  std::string prod = rec.getDataType();
  auto prodIt      = payload.find("prod");

  if ((prodIt != payload.end()) && !prodIt->second.empty()) {
    prod = prodIt->second;
  }
  if (prod.empty() || (prod == "Unknown")) {
    prod = myConfig.product;
  }

  const LLH nw(myConfig.nwLatDeg, myConfig.nwLonDeg, myConfig.altKM);
  auto grid = LatLonGrid::Create(
    prod,
    myConfig.units,
    nw,
    rec.getTime(),
    static_cast<float>(myConfig.latSpacing),
    static_cast<float>(myConfig.lonSpacing),
    myNumLats,
    myNumLons);

  grid->setDataAttributeValue(Constants::ColorMap, myConfig.colorMap);
  grid->setString("MRMSWriterNote", "Generator:grid");

  fillGrid(*grid, stepIndex, rec.getTime());
  return grid;
} // GridGenerator::createDataType
