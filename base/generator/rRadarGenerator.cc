#include "rRadarGenerator.h"

#include "rConfigRadarInfo.h"
#include "rError.h"
#include "rFactory.h"
#include "rIODataType.h"
#include "rOS.h"
#include "rProject.h"
#include "rStrings.h"
#include "rTerrainBlockage2me.h"
#include "rTerrainBlockageLak.h"

#include <algorithm>
#include <cmath>
#include <random>

using namespace rapio;

namespace {
constexpr double kMetersPerDegreeLat = Constants::EarthRadiusM * DEG_TO_RAD;

bool
isKnownTerrainKey(std::string_view key)
{
  return key == "lak" || key == "2me";
}

bool
isSpecialProduct(std::string_view name)
{
  return name == "BeamBlockage" || name == "HybridScan";
}

void
splitTerrainSpec(std::string_view spec, std::string& algKey, std::string& pathOut)
{
  algKey = "lak";
  pathOut.assign(spec);

  const size_t colonPos = spec.find(':');
  const size_t commaPos = spec.find(',');
  size_t delimPos       = std::string_view::npos;

  if ((colonPos != std::string_view::npos) && (commaPos != std::string_view::npos)) {
    delimPos = std::min(colonPos, commaPos);
  } else if (colonPos != std::string_view::npos) {
    delimPos = colonPos;
  } else {
    delimPos = commaPos;
  }

  if (delimPos != std::string_view::npos) {
    const std::string candidate = Strings::makeLower(spec.substr(0, delimPos));
    if (isKnownTerrainKey(candidate)) {
      algKey = candidate;
      pathOut.assign(spec.substr(delimPos + 1));
    }
  }
}

std::string
formatElevSubtype(float elevDegs)
{
  return fmt::format("{:05.2f}", elevDegs);
}
} // namespace

void
RadarGenerator::introduceSelf()
{
  Factory<IOFakeDataGenerator>::introduce("radar", std::make_shared<RadarGenerator>());
}

std::vector<float>
RadarGenerator::getVCPElevations(int vcp)
{
  switch (vcp) {
      case 11:
        return { 0.5f, 1.45f, 2.4f, 3.35f, 4.3f, 5.25f, 6.2f, 7.5f, 8.7f, 10.0f, 12.0f, 14.0f, 16.7f, 19.5f };

      case 12:
        return { 0.5f, 0.9f, 1.3f, 1.8f, 2.4f, 3.1f, 4.0f, 5.1f, 6.4f, 8.0f, 10.0f, 12.5f, 15.6f, 19.5f };

      case 21:
        return { 0.5f, 1.45f, 2.4f, 3.35f, 4.3f, 6.0f, 9.9f, 14.6f, 19.5f };

      case 31:
      case 32:
        return { 0.5f, 1.5f, 2.5f, 3.5f, 4.5f };

      case 35:
        return { 0.5f, 0.9f, 1.3f, 1.8f, 2.4f, 3.1f, 4.0f, 5.1f, 6.4f };

      case 212:
        return { 0.5f, 0.9f, 1.3f, 1.8f, 2.4f, 3.1f, 4.0f, 5.1f, 6.4f, 8.0f, 10.0f, 12.5f, 15.6f, 19.5f };

      case 215:
        return { 0.5f, 0.9f, 1.3f, 1.8f, 2.4f, 3.1f, 4.0f, 5.1f, 6.4f, 8.0f, 10.0f, 12.0f, 14.0f, 16.7f, 19.5f };

      default:
        return { };
  }
}

std::string
RadarGenerator::getHelpString() const
{
  return "Synthetic polar RadialSet stream. Example: fake=radar/KTLX?vcp=212&volumes=1\n"
         "    Options: vcp=<list>, elevs=<list>, volumes=<N>, lat/lon/alt=<deg,km>,\n"
         "             bw=<deg>, az=<deg>, az_offset=<deg>, gw=<m>, range=<km>, gates=<N>, firstgate=<m>,\n"
         "             pattern=<gradient|constant|testgrid|missing|sparse_elev|cell>, val=<v>, bg=<v>,\n"
         "             cell_lat/cell_lon/cell_alt/cell_r/cell_h/u/v/peak,\n"
         "             terrain=<lak|2me>:<dem_dir_or_file>, twoway=<0|1>, block_thresh=<0..1>,\n"
         "             products=<Reflectivity,BeamBlockage,HybridScan>, units=<str>";
}

std::shared_ptr<TerrainBlockage>
RadarGenerator::createTerrain(const Config& cfg, const LLH& center, float rangeKMs)
{
  if (cfg.terrainSpec.empty()) {
    return nullptr;
  }

  TerrainBlockage::introduceSelf();

  std::string algKey;
  std::string path;

  splitTerrainSpec(cfg.terrainSpec, algKey, path);

  std::string demFile;

  if (OS::isRegularFile(path)) {
    demFile = path;
  } else if (OS::isRegularFile(path + ".gz")) {
    demFile = path + ".gz";
  } else {
    demFile = path;
    if (!demFile.empty() && (demFile.back() != '/')) {
      demFile += '/';
    }
    demFile += cfg.radarName + ".nc";
    if (!OS::isRegularFile(demFile) && OS::isRegularFile(demFile + ".gz")) {
      demFile += ".gz";
    }
  }

  auto dem = IODataType::read<LatLonGrid>(demFile);

  if (!dem) {
    fLogSevere("RadarGenerator failed to read terrain DEM '{}' (from terrain='{}')",
      demFile, cfg.terrainSpec);
    return nullptr;
  }

  if (algKey == "2me") {
    return std::make_shared<TerrainBlockage2me>(dem, center, rangeKMs, cfg.radarName, 0.0, 0.1);
  }
  if (algKey == "lak") {
    return std::make_shared<TerrainBlockageLak>(dem, center, rangeKMs, cfg.radarName, 0.0, 0.1);
  }

  fLogSevere("RadarGenerator unknown terrain algorithm '{}'", algKey);
  return nullptr;
} // RadarGenerator::createTerrain

std::shared_ptr<RadarGenerator>
RadarGenerator::create(const Config& cfgIn)
{
  Config cfg = cfgIn;

  if (cfg.radarName.empty()) {
    cfg.radarName = "KTLX";
  }

  // Resolve station location and default beamwidth
  if (!cfg.hasCustomCenter) {
    if (!ConfigRadarInfo::haveRadar(cfg.radarName)) {
      fLogSevere("No radar named '{}' in radarinfo (and no lat/lon provided), cannot create fake data.",
        cfg.radarName);
      return nullptr;
    }
    cfg.center = ConfigRadarInfo::getLocation(cfg.radarName);
    if (cfg.beamWidthDegs <= 0.0f) {
      const float infoBw = ConfigRadarInfo::getBeamwidth(cfg.radarName);
      cfg.beamWidthDegs = (infoBw > 0.0f) ? infoBw : 1.0f;
    }
  } else if (cfg.beamWidthDegs <= 0.0f) {
    cfg.beamWidthDegs = 1.0f;
  }

  // Resolve elevation list from explicit elevs or VCP list
  if (cfg.elevations.empty()) {
    if (cfg.vcps.empty()) {
      cfg.vcps.push_back(212);
    }
    for (int vcp : cfg.vcps) {
      auto vcpElevs = getVCPElevations(vcp);
      if (vcpElevs.empty()) {
        fLogSevere("RadarGenerator: unknown VCP {}", vcp);
        return nullptr;
      }
      cfg.elevations.insert(cfg.elevations.end(), vcpElevs.begin(), vcpElevs.end());
    }
    cfg.displayVcp = cfg.vcps.front();
  }

  if (cfg.elevations.empty()) {
    fLogSevere("RadarGenerator: elevation list is empty.");
    return nullptr;
  }

  // Validate geometry
  if ((cfg.azSpacingDegs <= 0.0f) || (cfg.azSpacingDegs > 360.0f)) {
    fLogSevere("RadarGenerator: invalid az spacing {}", cfg.azSpacingDegs);
    return nullptr;
  }
  if (cfg.gateWidthM <= 0.0f) {
    fLogSevere("RadarGenerator: invalid gate width {}", cfg.gateWidthM);
    return nullptr;
  }

  const size_t numRadials = std::max<size_t>(1, static_cast<size_t>(std::lround(360.0 / cfg.azSpacingDegs)));
  size_t numGates         = cfg.numGates;

  if (numGates == 0) {
    if (cfg.rangeKMs <= 0.0f) {
      fLogSevere("RadarGenerator: invalid range {}", cfg.rangeKMs);
      return nullptr;
    }
    numGates = std::max<size_t>(1, static_cast<size_t>(0.5 + (1000.0 * cfg.rangeKMs) / cfg.gateWidthM));
  } else {
    cfg.rangeKMs = (numGates * cfg.gateWidthM + cfg.firstGateM) / 1000.0f;
  }

  // Resolve products list
  if (cfg.products.empty()) {
    cfg.products.push_back(cfg.primaryProduct);
  } else {
    for (const auto& prod : cfg.products) {
      if (!isSpecialProduct(prod)) {
        cfg.primaryProduct = prod;
        break;
      }
    }
  }

  // Resolve pattern default
  if (cfg.pattern.empty()) {
    cfg.pattern = cfg.terrainSpec.empty() ? "gradient" : "constant";
  } else {
    cfg.pattern = Strings::makeLower(cfg.pattern);
  }

  // Default 3D storm cell location: 50 km NE of radar if unspecified
  if (!cfg.hasCellLatLon) {
    AngleDegs defLat = 0.0f;
    AngleDegs defLon = 0.0f;
    Project::LLBearingDistance(
      cfg.center.getLatitudeDeg(),
      cfg.center.getLongitudeDeg(),
      45.0f,
      50.0f,
      defLat,
      defLon);
    cfg.cellLatDeg = defLat;
    cfg.cellLonDeg = defLon;
  }

  // Load terrain blockage if requested
  std::shared_ptr<TerrainBlockage> tb;

  if (!cfg.terrainSpec.empty()) {
    tb = createTerrain(cfg, cfg.center, cfg.rangeKMs);
    if (!tb) {
      return nullptr;
    }
  }

  auto inst = std::make_shared<RadarGenerator>();

  inst->myConfig          = cfg;
  inst->myNumRadials      = numRadials;
  inst->myNumGates        = numGates;
  inst->myTerrainBlockage = tb;

  inst->myStartTime       = cfg.startTime;
  inst->myHasStartTime    = cfg.hasStartTime;
  inst->myEndTime         = cfg.endTime;
  inst->myHasEndTime      = cfg.hasEndTime;
  inst->myStepInterval    = cfg.stepInterval;
  inst->myPollInterval    = cfg.hasPollInterval ? cfg.pollInterval : cfg.stepInterval;
  inst->myHasPollInterval = cfg.hasPollInterval;
  inst->mySeed     = cfg.seed;
  inst->myProducts = cfg.products;

  if (cfg.hasCount) {
    inst->myCount    = cfg.count;
    inst->myHasCount = true;
  } else if (cfg.hasVolumes) {
    inst->myCount    = cfg.volumes * cfg.elevations.size();
    inst->myHasCount = true;
  } else {
    inst->myCount    = cfg.elevations.size(); // default 1 full volume
    inst->myHasCount = false;
  }

  return inst;
} // RadarGenerator::create

std::shared_ptr<IOFakeDataGenerator>
RadarGenerator::create(const FakeSpec& spec) const
{
  auto helper = std::make_shared<RadarGenerator>();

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

  if (!spec.target.empty()) {
    cfg.radarName = spec.target;
  }
  std::string strVal;

  if (getQueryString(url, "site", strVal) && !strVal.empty()) {
    cfg.radarName = strVal;
  } else if (getQueryString(url, "radar", strVal) && !strVal.empty()) {
    cfg.radarName = strVal;
  }

  // Optional custom center lat/lon/alt
  double lat = 0.0, lon = 0.0, alt = 0.0;
  const bool haveLat = url.hasQuery("lat");
  const bool haveLon = url.hasQuery("lon");

  if (haveLat != haveLon) {
    fLogSevere("RadarGenerator requires both lat and lon when overriding radar location.");
    return nullptr;
  }
  if (haveLat && haveLon) {
    if (!getQueryDouble(url, "lat", lat) || !getQueryDouble(url, "lon", lon)) {
      fLogSevere("RadarGenerator invalid lat/lon values.");
      return nullptr;
    }
    if (url.hasQuery("alt") && !getQueryDouble(url, "alt", alt)) {
      fLogSevere("RadarGenerator invalid alt value.");
      return nullptr;
    }
    cfg.center = LLH(lat, lon, alt);
    cfg.hasCustomCenter = true;
  }

  // VCPs
  if (getQueryString(url, "vcp", strVal)) {
    cfg.vcps.clear();
    for (const auto& tok : parseCommaList(strVal)) {
      try {
        cfg.vcps.push_back(std::stoi(tok));
      } catch (const std::exception&) {
        fLogSevere("RadarGenerator invalid vcp entry '{}'", tok);
        return nullptr;
      }
    }
    if (!cfg.vcps.empty()) {
      cfg.displayVcp = cfg.vcps.front();
    }
  }

  // Explicit elevation override
  if (getQueryString(url, "elevs", strVal)) {
    cfg.elevations.clear();
    for (const auto& tok : parseCommaList(strVal)) {
      try {
        cfg.elevations.push_back(std::stof(tok));
      } catch (const std::exception&) {
        fLogSevere("RadarGenerator invalid elevation entry '{}'", tok);
        return nullptr;
      }
    }
    if (!url.hasQuery("vcp")) {
      cfg.displayVcp = 0;
    }
  }

  // Volumes count
  size_t volumes = 1;

  if (url.hasQuery("volumes")) {
    if (!getQuerySizeT(url, "volumes", volumes)) {
      fLogSevere("RadarGenerator invalid volumes value '{}'", url.getQuery("volumes"));
      return nullptr;
    }
    cfg.volumes    = volumes;
    cfg.hasVolumes = true;
  }

  // Geometry
  double dval = 0.0;

  if (url.hasQuery("bw")) {
    if (!getQueryDouble(url, "bw", dval) || (dval <= 0.0)) {
      fLogSevere("RadarGenerator invalid bw value '{}'", url.getQuery("bw"));
      return nullptr;
    }
    cfg.beamWidthDegs = static_cast<float>(dval);
  }
  if (url.hasQuery("az")) {
    if (!getQueryDouble(url, "az", dval) || (dval <= 0.0)) {
      fLogSevere("RadarGenerator invalid az value '{}'", url.getQuery("az"));
      return nullptr;
    }
    cfg.azSpacingDegs = static_cast<float>(dval);
  }
  if (url.hasQuery("az_offset")) {
    if (!getQueryDouble(url, "az_offset", dval)) {
      fLogSevere("RadarGenerator invalid az_offset value '{}'", url.getQuery("az_offset"));
      return nullptr;
    }
    cfg.azOffsetDegs = static_cast<float>(dval);
  }
  if (url.hasQuery("gw")) {
    if (!getQueryDouble(url, "gw", dval) || (dval <= 0.0)) {
      fLogSevere("RadarGenerator invalid gw value '{}'", url.getQuery("gw"));
      return nullptr;
    }
    cfg.gateWidthM = static_cast<float>(dval);
  }
  if (url.hasQuery("range")) {
    if (!getQueryDouble(url, "range", dval) || (dval <= 0.0)) {
      fLogSevere("RadarGenerator invalid range value '{}'", url.getQuery("range"));
      return nullptr;
    }
    cfg.rangeKMs = static_cast<float>(dval);
  }
  if (url.hasQuery("gates")) {
    size_t g = 0;
    if (!getQuerySizeT(url, "gates", g) || (g == 0)) {
      fLogSevere("RadarGenerator invalid gates value '{}'", url.getQuery("gates"));
      return nullptr;
    }
    cfg.numGates = g;
  }
  if (url.hasQuery("firstgate")) {
    if (!getQueryDouble(url, "firstgate", dval) || (dval < 0.0)) {
      fLogSevere("RadarGenerator invalid firstgate value '{}'", url.getQuery("firstgate"));
      return nullptr;
    }
    cfg.firstGateM = static_cast<float>(dval);
  }

  // Pattern and values
  if (getQueryString(url, "pattern", strVal)) {
    cfg.pattern = strVal;
  }
  if (url.hasQuery("val") && getQueryDouble(url, "val", dval)) {
    cfg.constantValue = static_cast<float>(dval);
  }
  if (url.hasQuery("val_min") && getQueryDouble(url, "val_min", dval)) {
    cfg.valMin = static_cast<float>(dval);
  }
  if (url.hasQuery("val_max") && getQueryDouble(url, "val_max", dval)) {
    cfg.valMax = static_cast<float>(dval);
  }
  if (url.hasQuery("bg") && getQueryDouble(url, "bg", dval)) {
    cfg.background = static_cast<float>(dval);
  }
  if (getQueryString(url, "units", strVal)) {
    cfg.units = strVal;
  }

  // 3D storm cell parameters
  if (url.hasQuery("cell_lat") && url.hasQuery("cell_lon")) {
    if (getQueryDouble(url, "cell_lat", cfg.cellLatDeg) &&
      getQueryDouble(url, "cell_lon", cfg.cellLonDeg))
    {
      cfg.hasCellLatLon = true;
    }
  }
  if (url.hasQuery("cell_alt")) {
    getQueryDouble(url, "cell_alt", cfg.cellAltKM);
  }
  if (url.hasQuery("cell_r") && getQueryDouble(url, "cell_r", dval) && (dval > 0.0)) {
    cfg.cellRadiusKM = dval;
  }
  if (url.hasQuery("cell_h") && getQueryDouble(url, "cell_h", dval) && (dval > 0.0)) {
    cfg.cellHeightKM = dval;
  }
  if (url.hasQuery("u")) {
    getQueryDouble(url, "u", cfg.cellUms);
  }
  if (url.hasQuery("v")) {
    getQueryDouble(url, "v", cfg.cellVms);
  }
  if (url.hasQuery("peak") && getQueryDouble(url, "peak", dval)) {
    cfg.cellPeak = static_cast<float>(dval);
  }

  // Terrain options
  if (getQueryString(url, "terrain", strVal)) {
    cfg.terrainSpec = strVal;
  }
  if (url.hasQuery("twoway")) {
    bool tw = false;
    if (!getQueryBool(url, "twoway", tw)) {
      fLogSevere("RadarGenerator invalid twoway value '{}'", url.getQuery("twoway"));
      return nullptr;
    }
    cfg.twoWayLoss = tw;
  }
  if (url.hasQuery("block_thresh") && getQueryDouble(url, "block_thresh", dval)) {
    cfg.blockThresh = static_cast<float>(dval);
  }

  return RadarGenerator::create(cfg);
} // RadarGenerator::create

std::vector<Record>
RadarGenerator::generateRecords(size_t stepIndex, const Time& time, const std::string& instanceToken)
{
  std::vector<Record> records;
  const size_t elevCount    = myConfig.elevations.size();
  const size_t elevIdx      = stepIndex % elevCount;
  const float elevDegs      = myConfig.elevations[elevIdx];
  const std::string subType = formatElevSubtype(elevDegs);

  for (const auto& product : myConfig.products) {
    if (product == "HybridScan") {
      // Emit HybridScan once at the end of each volume (requires terrain)
      if ((elevIdx == elevCount - 1) && (myTerrainBlockage != nullptr)) {
        const std::string payload = fmt::format("step={};elev=0.00;prod=HybridScan", stepIndex);
        records.push_back(makeFakeRecord(instanceToken, payload, time,
          "HybridScan", "00.00", myConfig.radarName));
      }
      continue;
    }

    if ((product == "BeamBlockage") && (myTerrainBlockage == nullptr)) {
      continue;
    }

    const std::string payload = fmt::format("step={};elev={:.2f};prod={}",
        stepIndex, elevDegs, product);
    records.push_back(makeFakeRecord(instanceToken, payload, time,
      product, subType, myConfig.radarName));
  }

  return records;
}

std::shared_ptr<RadialSet>
RadarGenerator::buildRadialSetShell(
  const std::string& productName,
  const std::string& units,
  const std::string& colorMap,
  float            elevDegs,
  const Time       & time) const
{
  auto dt = RadialSet::Create(
    productName,
    units,
    myConfig.center,
    time,
    elevDegs,
    myConfig.firstGateM,
    myConfig.gateWidthM,
    myNumRadials,
    myNumGates);

  dt->setRadarName(myConfig.radarName);
  dt->setVCP(myConfig.displayVcp);
  if (!colorMap.empty()) {
    dt->setDataAttributeValue(Constants::ColorMap, colorMap);
  }
  dt->setString("MRMSWriterNote", "Generator:radar");

  // Populate explicit per-radial geometry arrays
  auto azPtr = dt->getAzimuthVector();
  auto bwPtr = dt->getBeamWidthVector();
  auto gwPtr = dt->getGateWidthVector();
  auto& az   = azPtr->ref();
  auto& bw   = bwPtr->ref();
  auto& gw   = gwPtr->ref();

  for (size_t r = 0; r < myNumRadials; ++r) {
    float angle = std::fmod(myConfig.azOffsetDegs + static_cast<float>(r) * myConfig.azSpacingDegs, 360.0f);
    if (angle < 0.0f) {
      angle += 360.0f;
    }
    az[r] = angle;
    bw[r] = myConfig.beamWidthDegs;
    gw[r] = myConfig.gateWidthM;
  }

  dt->addFloat1D(RadialSet::AzimuthalSpacing, "Degrees", { 0 }, myConfig.azSpacingDegs);
  return dt;
} // RadarGenerator::buildRadialSetShell

float
RadarGenerator::effectiveBlockage(float cbb) const
{
  const float clamped = std::max(0.0f, std::min(1.0f, cbb));

  if (myConfig.twoWayLoss) {
    const float passed = 1.0f - clamped;
    return 1.0f - (passed * passed);
  }
  return clamped;
}

void
RadarGenerator::fillPattern(RadialSet& rs, size_t stepIndex, float elevDegs, const Time& time) const
{
  auto dataPtr = rs.getFloat2D();
  auto& data   = dataPtr->ref();
  const std::string& pat = myConfig.pattern;

  if (pat == "missing") {
    dataPtr->fill(Constants::MissingData);
    return;
  }

  if (pat == "constant") {
    dataPtr->fill(myConfig.constantValue);
    return;
  }

  if (pat == "sparse_elev") {
    dataPtr->fill(getFillValueForAngle(elevDegs));
    return;
  }

  if (pat == "testgrid") {
    std::mt19937 rng(myConfig.seed + static_cast<uint32_t>(stepIndex));
    std::uniform_real_distribution<float> dist(0.0f, 60.0f);
    for (size_t r = 0; r < myNumRadials; ++r) {
      for (size_t g = 0; g < myNumGates; ++g) {
        if (g % 3 == 0) {
          data[r][g] = static_cast<float>(g + 20);
        } else if (g % 3 == 1) {
          data[r][g] = static_cast<float>(r);
        } else {
          data[r][g] = dist(rng);
        }
      }
    }
    return;
  }

  if (pat == "cell") {
    const double elapsedSec = (time - myStartTime).seconds();
    const double eastKM     = (myConfig.cellUms * elapsedSec) / 1000.0;
    const double northKM    = (myConfig.cellVms * elapsedSec) / 1000.0;

    const double cosLat     = std::max(0.01, std::cos(myConfig.cellLatDeg * DEG_TO_RAD));
    const double curCellLat = myConfig.cellLatDeg + (northKM * 1000.0) / kMetersPerDegreeLat;
    const double curCellLon = myConfig.cellLonDeg + (eastKM * 1000.0) / (kMetersPerDegreeLat * cosLat);
    const double curCellAlt = myConfig.cellAltKM;

    const double invR2 = 1.0 / (myConfig.cellRadiusKM * myConfig.cellRadiusKM);
    const double invH2 = 1.0 / (myConfig.cellHeightKM * myConfig.cellHeightKM);

    const auto& az           = rs.getAzimuthRef();
    const double stLat       = myConfig.center.getLatitudeDeg();
    const double stLon       = myConfig.center.getLongitudeDeg();
    const double stH         = myConfig.center.getHeightKM();
    const double firstGateKM = myConfig.firstGateM / 1000.0;
    const double gateKM      = myConfig.gateWidthM / 1000.0;

    for (size_t r = 0; r < myNumRadials; ++r) {
      const AngleDegs azDeg = az[r] + 0.5f * myConfig.azSpacingDegs;
      for (size_t g = 0; g < myNumGates; ++g) {
        const LengthKMs rangeKM = static_cast<LengthKMs>(firstGateKM + (static_cast<double>(g) + 0.5) * gateKM);
        LengthKMs relHeightKM = 0.0f;
        AngleDegs gLat = 0.0f, gLon = 0.0f;
        Project::BeamPath_AzRangeToLatLon(
          static_cast<AngleDegs>(stLat),
          static_cast<AngleDegs>(stLon),
          azDeg,
          rangeKM,
          elevDegs,
          relHeightKM,
          gLat,
          gLon);

        const double gHeightKM = relHeightKM + stH;
        const double avgLatRad = ((gLat + curCellLat) * 0.5) * DEG_TO_RAD;
        const double dyKM      = (gLat - curCellLat) * kMetersPerDegreeLat / 1000.0;
        const double dxKM      = (gLon - curCellLon) * kMetersPerDegreeLat * std::cos(avgLatRad) / 1000.0;
        const double dh2       = dxKM * dxKM + dyKM * dyKM;
        const double dz        = gHeightKM - curCellAlt;

        const double expo = -0.5 * (dh2 * invR2 + (dz * dz) * invH2);
        if (expo < -9.0) {
          data[r][g] = myConfig.background;
        } else {
          const float val = static_cast<float>(myConfig.cellPeak * std::exp(expo));
          data[r][g] = (val >= 1.0f) ? val : myConfig.background;
        }
      }
    }
    return;
  }

  // Default: "gradient" range ramp from valMin to valMax
  const float span = myConfig.valMax - myConfig.valMin;

  for (size_t g = 0; g < myNumGates; ++g) {
    const float val = myConfig.valMin + span * (static_cast<float>(g) / static_cast<float>(myNumGates));
    for (size_t r = 0; r < myNumRadials; ++r) {
      data[r][g] = val;
    }
  }
} // RadarGenerator::fillPattern

void
RadarGenerator::applyTerrainAttenuation(const std::shared_ptr<RadialSet>& rs) const
{
  if (!myTerrainBlockage || !rs) {
    return;
  }

  {
    std::lock_guard<std::mutex> lock(myTerrainMutex);
    myTerrainBlockage->calculateTerrainPerGate(rs);
  }

  auto& data      = rs->getFloat2DRef();
  const auto& cbb = rs->getTerrainCBBPercentRef();

  for (size_t r = 0; r < myNumRadials; ++r) {
    for (size_t g = 0; g < myNumGates; ++g) {
      float& val = data[r][g];
      if (Constants::isGood(val)) {
        const float eff = effectiveBlockage(cbb[r][g]);
        val = val * (1.0f - eff);
      }
    }
  }
}

void
RadarGenerator::fillBeamBlockage(const std::shared_ptr<RadialSet>& rs) const
{
  if (!myTerrainBlockage || !rs) {
    rs->getFloat2D()->fill(0.0f);
    return;
  }

  {
    std::lock_guard<std::mutex> lock(myTerrainMutex);
    myTerrainBlockage->calculateTerrainPerGate(rs);
  }

  auto& data      = rs->getFloat2DRef();
  const auto& cbb = rs->getTerrainCBBPercentRef();

  for (size_t r = 0; r < myNumRadials; ++r) {
    for (size_t g = 0; g < myNumGates; ++g) {
      data[r][g] = effectiveBlockage(cbb[r][g]);
    }
  }
}

std::shared_ptr<RadialSet>
RadarGenerator::buildHybridScan(const Time& time) const
{
  std::lock_guard<std::mutex> lock(myTerrainMutex);

  if (!myCachedHybridScan) {
    auto hybrid = buildRadialSetShell("HybridScan", "Degrees", "Height", 0.0f, time);
    hybrid->getFloat2D()->fill(Constants::MissingData);
    auto& hData = hybrid->getFloat2DRef();

    if (myTerrainBlockage) {
      for (float elevDegs : myConfig.elevations) {
        auto sweep = buildRadialSetShell("BeamBlockage", "dimensionless", "Percentage", elevDegs, time);
        myTerrainBlockage->calculateTerrainPerGate(sweep);
        const auto& cbb = sweep->getTerrainCBBPercentRef();

        for (size_t r = 0; r < myNumRadials; ++r) {
          for (size_t g = 0; g < myNumGates; ++g) {
            const float eff = effectiveBlockage(cbb[r][g]);
            if (eff < myConfig.blockThresh) {
              if (!Constants::isGood(hData[r][g]) || (elevDegs < hData[r][g])) {
                hData[r][g] = elevDegs;
              }
            }
          }
        }
      }
    }
    myCachedHybridScan = hybrid;
  }

  auto out = myCachedHybridScan->Clone();

  out->setTime(time);
  return out;
} // RadarGenerator::buildHybridScan

std::shared_ptr<DataType>
RadarGenerator::createDataType(const Record& rec) const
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

  float elevDegs = myConfig.elevations.front();
  auto elevIt    = payload.find("elev");

  if (elevIt != payload.end()) {
    try {
      elevDegs = std::stof(elevIt->second);
    } catch (const std::exception&) { }
  } else if (!rec.getSubType().empty()) {
    try {
      elevDegs = std::stof(rec.getSubType());
    } catch (const std::exception&) { }
  }

  std::string product = rec.getDataType();
  auto prodIt         = payload.find("prod");

  if ((prodIt != payload.end()) && !prodIt->second.empty()) {
    product = prodIt->second;
  }
  if (product.empty() || (product == "Unknown")) {
    product = myConfig.primaryProduct;
  }

  if (product == "HybridScan") {
    return buildHybridScan(rec.getTime());
  }

  if (product == "BeamBlockage") {
    auto dt = buildRadialSetShell("BeamBlockage", "dimensionless", "Percentage", elevDegs, rec.getTime());
    fillBeamBlockage(dt);
    return dt;
  }

  auto dt = buildRadialSetShell(product, myConfig.units, product, elevDegs, rec.getTime());

  fillPattern(*dt, stepIndex, elevDegs, rec.getTime());
  if (myTerrainBlockage && (myConfig.pattern != "missing")) {
    applyTerrainAttenuation(dt);
  }
  return dt;
} // RadarGenerator::createDataType

float
RadarGenerator::getFillValueForAngle(float angle)
{
  const int key = static_cast<int>(angle * 10.0 + 0.5);

  switch (key) {
      case 5:   return 5.0f;

      case 31:  return 8.0f;

      case 40:  return 10.0f;

      case 51:  return 12.0f;

      case 80:  return 15.0f;

      case 195: return 50.0f;

      default:  return Constants::MissingData;
  }
}
