#include "rODIMDataHandler.h"
#include "rConfigODIMProductInfo.h"
#include "rHDF5Group.h"
#include "rHDF5Attribute.h"
#include "rHDF5DataSet.h"
#include "rHDF5DataSpace.h"
#include "rRadialSet.h"
#include "rStrings.h"
#include <rConfigRadarInfo.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

using namespace rapio;
using namespace std;
using namespace hdflib;

namespace // anonymous
{
std::string
trimSpaces(const std::string& str)
{
  const size_t first = str.find_first_not_of(" \t\r\n");

  if (first == std::string::npos) {
    return "";
  }
  const size_t last = str.find_last_not_of(" \t\r\n");

  return str.substr(first, last - first + 1);
}

// ----------------------------------------------------------------------------
// Parse radar name from the /what/source attribute value.
//
// Splits comma-separated KEY:VALUE pairs per ODIM_H5 table 1/table 3.
// Prefers NOD identifier, with fallbacks to RAD, WMO, and PLC.
// ----------------------------------------------------------------------------
std::string
parseRadarName(const std::string& t_source)
{
  std::map<std::string, std::string> fields;
  std::stringstream ss(t_source);
  std::string token;

  while (std::getline(ss, token, ',')) {
    const size_t colonPos = token.find(':');
    if (colonPos == std::string::npos) {
      continue;
    }
    std::string key = trimSpaces(token.substr(0, colonPos));
    std::string val = trimSpaces(token.substr(colonPos + 1));
    Strings::toUpper(key);
    if (!key.empty() && !val.empty()) {
      fields[key] = std::move(val);
    }
  }

  static const char * kPriorityKeys[] = { "NOD", "RAD", "WMO", "PLC" };

  for (const char * key : kPriorityKeys) {
    auto it = fields.find(key);
    if (it != fields.end()) {
      std::string radarName = it->second;
      Strings::toUpper(radarName);
      return radarName;
    }
  }

  return "";
} // end of std::string parseRadarName(const std::string& t_source)

// ----------------------------------------------------------------------------
// Derive the index of the earliest finite unix epoch in the vector.
// ----------------------------------------------------------------------------
bool
tryIndexMinTime(const std::vector<double>& t_times, size_t& outIdx)
{
  bool found     = false;
  double minTime = std::numeric_limits<double>::infinity();

  for (size_t i = 0; i < t_times.size(); ++i) {
    if (!std::isfinite(t_times[i])) {
      continue;
    }
    if (!found || (t_times[i] < minTime)) {
      minTime = t_times[i];
      outIdx  = i;
      found   = true;
    }
  }
  return found;
}

// ----------------------------------------------------------------------------
// Enumerate immediate child groups named <prefix><positive integer>, sorted
// ascending by numeric suffix. Handles numbering gaps and indices >= 10.
// ----------------------------------------------------------------------------
std::vector<std::string>
extractIndexedGroups(const HDF5Group& parent, const std::string& prefix)
{
  struct IndexedGroup {
    size_t      index;
    std::string name;
  };

  std::vector<IndexedGroup> found;
  const std::vector<std::string> subGroups = parent.getSubGroupNames(prefix);

  for (const auto& name : subGroups) {
    if (name.size() <= prefix.size()) {
      continue;
    }
    const std::string suffix = name.substr(prefix.size());
    if (suffix[0] == '0') {
      continue;
    }
    bool allDigits = true;
    for (unsigned char c : suffix) {
      if (!std::isdigit(c)) {
        allDigits = false;
        break;
      }
    }
    if (!allDigits) {
      continue;
    }
    try {
      const size_t idx = std::stoull(suffix);
      if (idx > 0) {
        found.push_back({ idx, name });
      }
    }catch (const std::exception&) {
      continue;
    }
  }

  std::sort(found.begin(), found.end(),
    [](const IndexedGroup& a, const IndexedGroup& b) {
      return a.index < b.index;
    });

  std::vector<std::string> ordered;

  ordered.reserve(found.size());
  for (auto& g : found) {
    ordered.push_back(std::move(g.name));
  }
  return ordered;
} // extractIndexedGroups

double
normalizeAzimuthDeg(double deg)
{
  double a = std::fmod(deg, 360.0);

  if (a < 0.0) {
    a += 360.0;
  }
  if ((a >= 360.0) || (a == 0.0)) {
    a = 0.0;
  }
  return a;
}

bool
matchesSpecialValue(double val, double target, bool isFloatDataset)
{
  if (std::isnan(target)) {
    return std::isnan(val);
  }
  if (std::isnan(val)) {
    return false;
  }
  if (val == target) {
    return true;
  }
  if (!isFloatDataset || (target == 0.0) || !std::isfinite(target)) {
    return false;
  }
  return std::fabs(val - target) <= (1e-6 * std::fabs(target));
}

bool
isValidBeamWidth(double bw)
{
  return std::isfinite(bw) && (bw > 0.0) && (bw <= 360.0);
}

bool
isLeapYear(int year)
{
  return ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
}

int
daysInMonth(int year, int month)
{
  static const int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

  if ((month < 1) || (month > 12)) {
    return 0;
  }
  if ((month == 2) && isLeapYear(year)) {
    return 29;
  }
  return kDays[month - 1];
}

bool
tryReadBoolAttribute(hid_t groupId, const std::string& name, bool& outVal)
{
  if (!isHDF5AttrExists(groupId, name)) {
    return false;
  }
  try {
    HDF5Attribute attr(groupId, name);
    HDF5AttrType attrType(attr.getId());
    if (attrType.isString()) {
      std::string strVal;
      attr.getValue(strVal);
      strVal = trimSpaces(strVal);
      Strings::toLower(strVal);
      if ((strVal == "true") || (strVal == "1")) {
        outVal = true;
        return true;
      }
      if ((strVal == "false") || (strVal == "0")) {
        outVal = false;
        return true;
      }
      fLogSevere("ODIM attribute '{}' has unrecognized boolean string '{}'", name, strVal);
      return false;
    }
    if (attrType.isInteger()) {
      long intVal = 0;
      attr.getValue(&intVal);
      outVal = (intVal != 0);
      return true;
    }
    if (attrType.getClassType() == H5T_ENUM) {
      HDF5AttributeSpace attrSpace(attr.getId());
      if (attrSpace.getElementCount() != 1) {
        fLogSevere("ODIM enum attribute '{}' is not scalar", name);
        return false;
      }
      const size_t enumSize = attrType.getNativeSize();
      std::vector<unsigned char> buf(enumSize, 0);
      if (H5Aread(attr.getId(), attrType.getNativeId(), buf.data()) < 0) {
        fLogSevere("H5Aread failed for ODIM enum attribute '{}'", name);
        return false;
      }
      char nameBuf[64] = { };
      if (H5Tenum_nameof(attrType.getNativeId(), buf.data(), nameBuf, sizeof(nameBuf)) >= 0) {
        std::string enumName = trimSpaces(nameBuf);
        Strings::toLower(enumName);
        if ((enumName == "true") || (enumName == "1")) {
          outVal = true;
          return true;
        }
        if ((enumName == "false") || (enumName == "0")) {
          outVal = false;
          return true;
        }
      }
      bool anyNonZero = false;
      for (unsigned char b : buf) {
        if (b != 0) {
          anyNonZero = true;
          break;
        }
      }
      outVal = anyNonZero;
      return true;
    }
    fLogSevere("ODIM attribute '{}' has unsupported datatype class {} for bool",
      name, static_cast<int>(attrType.getClassType()));
  }catch (const std::exception& e) {
    fLogSevere("Failure reading ODIM '{}' attribute: {}", name, e.what());
  }
  return false;
} // tryReadBoolAttribute

bool
tryParseCombinedODIMDateTime(const std::string& combinedRaw, Time& outTime)
{
  const std::string combined = trimSpaces(combinedRaw);
  const size_t dotPos        = combined.find('.');
  const std::string intPart  = (dotPos == std::string::npos) ? combined : combined.substr(0, dotPos);

  if (intPart.size() != 14) {
    return false;
  }
  for (unsigned char c : intPart) {
    if (!std::isdigit(c)) {
      return false;
    }
  }

  const int year   = std::stoi(intPart.substr(0, 4));
  const int month  = std::stoi(intPart.substr(4, 2));
  const int day    = std::stoi(intPart.substr(6, 2));
  const int hour   = std::stoi(intPart.substr(8, 2));
  const int minute = std::stoi(intPart.substr(10, 2));
  const int second = std::stoi(intPart.substr(12, 2));

  const int maxDay = daysInMonth(year, month);

  if ((month < 1) || (month > 12) || (day < 1) || (day > maxDay) ||
    (hour < 0) || (hour > 23) || (minute < 0) || (minute > 59) ||
    (second < 0) || (second > 60))
  {
    fLogSevere("Invalid ODIM calendar date/time '{}'", combined);
    return false;
  }

  double fracSec = 0.0;

  if (dotPos != std::string::npos) {
    const std::string fracPart = combined.substr(dotPos + 1);
    if (fracPart.empty()) {
      return false;
    }
    for (unsigned char c : fracPart) {
      if (!std::isdigit(c)) {
        return false;
      }
    }
    try {
      fracSec = std::stod("0." + fracPart);
    }catch (const std::exception&) {
      return false;
    }
    if (!std::isfinite(fracSec) || (fracSec < 0.0) || (fracSec >= 1.0)) {
      return false;
    }
  }

  try {
    Time parsed(intPart, "%Y%m%d%H%M%S");
    if (second < 60) {
      if ((parsed.getYear() != year) || (parsed.getMonth() != month) ||
        (parsed.getDay() != day) || (parsed.getHour() != hour) ||
        (parsed.getMinute() != minute) || (parsed.getSecond() != second))
      {
        fLogSevere("ODIM date/time '{}' rolled over during parsing", combined);
        return false;
      }
    }
    if (fracSec > 0.0) {
      outTime = Time(parsed.getSecondsSinceEpoch(), fracSec);
    } else {
      outTime = parsed;
    }
    return true;
  }catch (const std::exception& e) {
    fLogSevere("Failed to parse ODIM date/time '{}': {}", combined, e.what());
    return false;
  }
} // tryParseCombinedODIMDateTime

bool
tryParseODIMDateTime(const std::string& dateStr, const std::string& timeStr,
  const std::string& fallbackDateTime, Time& outTime, bool logErrors = true)
{
  const std::string dateTrimmed = trimSpaces(dateStr);
  const std::string timeTrimmed = trimSpaces(timeStr);

  if (!dateTrimmed.empty() || !timeTrimmed.empty()) {
    if ((dateTrimmed.size() == 8) && tryParseCombinedODIMDateTime(dateTrimmed + timeTrimmed, outTime)) {
      return true;
    }
    if (logErrors) {
      fLogSevere("Invalid ODIM date/time (date='{}', time='{}'); trying fallback '{}'",
        dateTrimmed, timeTrimmed, fallbackDateTime);
    }
  }

  return tryParseCombinedODIMDateTime(fallbackDateTime, outTime);
}

const std::set<std::string>&
supportedODIMVersions()
{
  static const std::set<std::string> versions = {
    "ODIM_H5/V2_2",
    "ODIM_H5/V2_3",
    "ODIM_H5/V2_4"
  };

  return versions;
}
} // namespace anonymous

ODIMDataHandler::~ODIMDataHandler()
{ }

void
ODIMDataHandler::introduceSelf(IOHDF5 * owner)
{
  std::shared_ptr<IOSpecializer> io = std::make_shared<ODIMDataHandler>();

  owner->introduce("ODIM", io);
}

std::shared_ptr<DataType>
ODIMDataHandler::readHDF5(hid_t hdf5id,
  IOConfig                      & keys)
{
  try{
    double beamWidth(0.0);
    bool haveBeamWidth(false);

    // --------------------------------------------------------------------
    // ODIM required root group "/"
    // --------------------------------------------------------------------
    HDF5Group root(hdf5id, "/"); // throws
    std::string convention;
    if (!root.getAttribute("Conventions", convention)) {
      fLogSevere("ODIM_H5 file missing mandatory '/Conventions' attribute");
    } else {
      convention = trimSpaces(convention);
      if (supportedODIMVersions().count(convention) == 0) {
        fLogSevere("ODIM_H5 Information Model '{}' may not be supported; attempting read", convention);
      } else {
        fLogDebug("/ (Conventions): {}", convention);
      }
    }

    // Find out what we're working with
    if (!root.hasSubGroup("what")) {
      fLogSevere("ODIM_H5 file missing mandatory '/what' group");
      return nullptr;
    }
    auto what = root.getSubGroup("what");
    std::string odimObject;
    what.getAttribute("object", odimObject);
    odimObject = trimSpaces(odimObject);
    fLogDebug("/what/object (ODIM File Object): {}", odimObject);

    // Root fallback date/time
    std::string rootDate;
    std::string rootTime;
    what.getAttribute("date", rootDate);
    what.getAttribute("time", rootTime);
    const std::string rootDateTrimmed  = trimSpaces(rootDate);
    const std::string rootTimeTrimmed  = trimSpaces(rootTime);
    const std::string fallbackDateTime =
      (rootDateTrimmed.size() == 8) ? (rootDateTrimmed + rootTimeTrimmed) : std::string();

    // Get source radar name (preserve "Unknown" if missing or unparseable)
    std::string sourceName("Unknown");
    std::string rawSource;
    if (what.getAttribute("source", rawSource) && !rawSource.empty()) {
      std::string parsed = parseRadarName(rawSource);
      if (!parsed.empty()) {
        sourceName = std::move(parsed);
      } else {
        fLogSevere("Could not parse radar name from /what/source: '{}'", rawSource);
      }
    }

    // Optional IOConfig radar name override (applied before ConfigRadarInfo lookups)
    std::string radarOverride = trimSpaces(keys.get("radar", ""));
    if (!radarOverride.empty()) {
      Strings::toUpper(radarOverride);
      fLogInfo("Overriding ODIM radar name '{}' with IOConfig radar='{}'", sourceName, radarOverride);
      sourceName = std::move(radarOverride);
    }

    // Optional root-level /how group (defaults inherited by sweeps)
    ODIMHowContext howDefaults;
    if (root.hasSubGroup("how")) {
      auto how     = root.getSubGroup("how");
      const auto g = how.getId();
      // ODIM_H5 v2.3+ uses 'beamwH'; fall back to deprecated v2.2 'beamwidth'
      double candidateBw(0.0);
      if (how.getAttribute("beamwH", &candidateBw) && isValidBeamWidth(candidateBw)) {
        beamWidth     = candidateBw;
        haveBeamWidth = true;
      } else if (how.getAttribute("beamwidth", &candidateBw) && isValidBeamWidth(candidateBw)) {
        beamWidth     = candidateBw;
        haveBeamWidth = true;
      }
      fLogDebug("/how/beamwH|beamwidth (Beamwidth): {}", beamWidth);

      double rootAstart = 0.0;
      if (how.getAttribute("astart", &rootAstart)) {
        if (std::isfinite(rootAstart)) {
          howDefaults.azimuthStartOffset = rootAstart;
        } else {
          fLogSevere("ODIM root has non-finite '/how/astart'; resetting to 0.0");
        }
      }

      double rootNi = 0.0;
      if (how.getAttribute("NI", &rootNi)) {
        if (std::isfinite(rootNi) && (rootNi >= 0.0) && std::isfinite(static_cast<float>(rootNi))) {
          howDefaults.nyquistVelocity = rootNi;
        } else {
          fLogSevere("ODIM root has invalid '/how/NI' ({}); resetting to 0.0", rootNi);
        }
      }

      how.getAttribute("radar_msg", howDefaults.radarMsg);
      tryReadBoolAttribute(g, "malfunc", howDefaults.isMalfunction);
    }

    if (!haveBeamWidth) {
      if ((sourceName != "Unknown") && ConfigRadarInfo::haveRadar(sourceName)) {
        const double cfgBw = ConfigRadarInfo::getBeamwidth(sourceName);
        if (isValidBeamWidth(cfgBw)) {
          beamWidth     = cfgBw;
          haveBeamWidth = true;
          fLogInfo("Using beamwidth {} from radarinfo.xml for {}", beamWidth, sourceName);
        }
      }
    }

    // Optional IOConfig beamwidth override (prevents sweep-level overwrite too)
    const std::string bwOverrideStr = trimSpaces(keys.get("beamwidth", ""));
    if (!bwOverrideStr.empty()) {
      bool parsedOk     = false;
      double bwOverride = 0.0;
      try {
        size_t parsedLen = 0;
        bwOverride = std::stod(bwOverrideStr, &parsedLen);
        parsedOk   = (parsedLen == bwOverrideStr.size()) && isValidBeamWidth(bwOverride);
      }catch (const std::exception&) {
        parsedOk = false;
      }

      if (parsedOk) {
        constexpr double kBeamLimit = 0.1;
        if (haveBeamWidth && (std::fabs(bwOverride - beamWidth) > kBeamLimit)) {
          fLogSevere("IOConfig beamwidth={} overriding native={} (difference={} exceeds +-{} deg tolerance)",
            bwOverride, beamWidth, std::fabs(bwOverride - beamWidth), kBeamLimit);
        } else {
          fLogInfo("Overriding ODIM beamwidth with IOConfig beamwidth={}", bwOverride);
        }
        beamWidth     = bwOverride;
        haveBeamWidth = true;
        howDefaults.beamWidthOverridden = true;
      } else {
        fLogSevere("Ignoring invalid IOConfig beamwidth='{}' (expected finite degrees in (0, 360])",
          bwOverrideStr);
      }
    }

    if (!haveBeamWidth) {
      beamWidth = 1.0; // Default to 1 degree if missing
    }
    howDefaults.beamWidth = beamWidth;

    // Optional IOConfig sortSweeps toggle (default true)
    bool sortSweeps     = true;
    std::string sortStr = trimSpaces(keys.get("sortSweeps", ""));
    if (!sortStr.empty()) {
      Strings::toLower(sortStr);
      if ((sortStr == "false") || (sortStr == "0")) {
        sortSweeps = false;
        fLogInfo("Disabling ODIM temporal sweep sorting via IOConfig sortSweeps='{}'", sortStr);
      } else if ((sortStr == "true") || (sortStr == "1")) {
        sortSweeps = true;
      } else {
        fLogSevere("Ignoring invalid IOConfig sortSweeps='{}' (expected true/false/1/0); keeping default true",
          sortStr);
      }
    }

    // Mandatory /where group
    if (!root.hasSubGroup("where")) {
      fLogSevere("ODIM_H5 file missing mandatory '/where' group");
      return nullptr;
    }
    LLH location;
    auto where = root.getSubGroup("where");
    double latitudeDegs(0.0);
    const bool hasLat = where.getAttribute("lat", &latitudeDegs);
    double longitudeDegs(0.0);
    const bool hasLon = where.getAttribute("lon", &longitudeDegs);
    double heightMeters(0.0);
    const bool hasHeight = where.getAttribute("height", &heightMeters);

    const bool validFileLoc = hasLat && hasLon && hasHeight &&
      std::isfinite(latitudeDegs) && std::isfinite(longitudeDegs) && std::isfinite(heightMeters) &&
      (latitudeDegs >= -90.0) && (latitudeDegs <= 90.0) &&
      (longitudeDegs >= -180.0) && (longitudeDegs <= 180.0);

    bool haveLocation = false;
    if (validFileLoc) {
      location     = LLH(latitudeDegs, longitudeDegs, heightMeters / 1000.0);
      haveLocation = true;
    }

    if ((sourceName != "Unknown") && ConfigRadarInfo::haveRadar(sourceName)) {
      const LLH cfgLoc = ConfigRadarInfo::getLocation(sourceName);
      location     = cfgLoc;
      haveLocation = true;
      fLogInfo("Using radar location from radarinfo.xml for {}: {}", sourceName, location);
    }

    if (!haveLocation) {
      fLogSevere("ODIM_H5 file missing or invalid mandatory '/where' location (lat={}, lon={}, height={})",
        latitudeDegs, longitudeDegs, heightMeters);
      return nullptr;
    }

    // --------------------------------------------------------------------
    // Dispatcher
    // --------------------------------------------------------------------
    Strings::toUpper(odimObject);
    if ((odimObject == "SCAN") || (odimObject == "PVOL")) {
      return readODIM_SCANPVOL(hdf5id, howDefaults, location, sourceName, fallbackDateTime, sortSweeps);
    } else {
      fLogSevere("HDF5 ODIM is type '{}', which is unimplemented", odimObject);
    }
  }catch (const std::exception& e) {
    fLogSevere("Error reading ODIM HDF5 file: {}", e.what());
    return nullptr;
  }

  return nullptr;
} // ODIMDataHandler::readHDF5

std::shared_ptr<DataType>
ODIMDataHandler::readODIM_SCANPVOL(hid_t hdf5id, const ODIMHowContext& howDefaults, LLH location,
  const std::string& sourceName, const std::string& fallbackDateTime, bool sortSweeps)
{
  auto m = MultiDataType::Create();
  HDF5Group root(hdf5id, "/");

  // Enumerate all dataset<N> groups regardless of numbering gaps
  const std::vector<std::string> datasetNames = extractIndexedGroups(root, "dataset");

  if (!sortSweeps) {
    for (const auto& dsName : datasetNames) {
      try {
        HDF5Group dataset(hdf5id, dsName);
        readODIM_SCANPVOL_DATASET(m, dataset, howDefaults, location, sourceName, fallbackDateTime);
      }catch (const std::exception& e) {
        fLogSevere("Skipping ODIM dataset '{}' due to error: {}", dsName, e.what());
      }
    }
    return MultiDataType::Simplify(m);
  }

  // Collect sweep start times so sweeps can be processed in temporal order
  struct SweepEntry {
    std::string name;
    Time        startTime;
    bool        hasTime;
  };

  std::vector<SweepEntry> sweeps;

  sweeps.reserve(datasetNames.size());

  for (const auto& dsName : datasetNames) {
    SweepEntry entry{ dsName, Time(), false };
    try {
      HDF5Group dataset(hdf5id, dsName);
      if (dataset.hasSubGroup("what")) {
        auto what = dataset.getSubGroup("what");
        std::string startDate;
        std::string startTime;
        what.getAttribute("startdate", startDate);
        what.getAttribute("starttime", startTime);
        entry.hasTime = tryParseODIMDateTime(startDate, startTime, fallbackDateTime, entry.startTime, false);
      }
    }catch (const std::exception& e) {
      fLogSevere("Error inspecting ODIM dataset '{}': {}", dsName, e.what());
    }
    sweeps.push_back(std::move(entry));
  }

  std::stable_sort(sweeps.begin(), sweeps.end(),
    [](const SweepEntry& a, const SweepEntry& b) {
    if (a.hasTime != b.hasTime) {
      return a.hasTime; // Valid timestamps sort before missing ones
    }
    if (a.hasTime && b.hasTime) {
      return a.startTime < b.startTime;
    }
    return false;
  });

  for (const auto& entry : sweeps) {
    try {
      HDF5Group dataset(hdf5id, entry.name);
      readODIM_SCANPVOL_DATASET(m, dataset, howDefaults, location, sourceName, fallbackDateTime);
    }catch (const std::exception& e) {
      fLogSevere("Skipping ODIM dataset '{}' due to error: {}", entry.name, e.what());
    }
  }

  // Reduce to single DataType or keep complicated if needed
  return MultiDataType::Simplify(m);
} // ODIMDataHandler::readODIM_SCANPVOL

bool
ODIMDataHandler::readODIM_SCANPVOL_DATASET(std::shared_ptr<MultiDataType>& output,
  HDF5Group& dataset, const ODIMHowContext& howDefaults, LLH location, const std::string& sourceName,
  const std::string& fallbackDateTime)
{
  if (!dataset.hasSubGroup("what")) {
    fLogSevere("ODIM dataset missing mandatory 'what' group");
    return false;
  }
  auto what = dataset.getSubGroup("what");

  // Validate product type if present (only SCAN sweeps are supported)
  std::string productName;

  if (what.getAttribute("product", productName)) {
    productName = trimSpaces(productName);
    if (!productName.empty()) {
      Strings::toUpper(productName);
      if (productName != "SCAN") {
        fLogSevere("ODIM dataset product '{}' is not supported (expected SCAN); skipping", productName);
        return false;
      }
    }
  }

  std::string startDate;
  std::string startTime;

  what.getAttribute("startdate", startDate);
  what.getAttribute("starttime", startTime);

  Time time;

  if (!tryParseODIMDateTime(startDate, startTime, fallbackDateTime, time)) {
    fLogSevere("Cannot determine valid ODIM dataset date/time; skipping dataset");
    return false;
  }

  // Optional dataset-level moment defaults inherited by /dataset#/data#/what
  ODIMMomentWhatDefaults whatDefaults;

  what.getAttribute("quantity", whatDefaults.quantity);
  whatDefaults.quantity = trimSpaces(whatDefaults.quantity);
  what.getAttribute("gain", &whatDefaults.gain);
  what.getAttribute("offset", &whatDefaults.offset);
  whatDefaults.hasNoData   = what.getAttribute("nodata", &whatDefaults.nodata);
  whatDefaults.hasUndetect = what.getAttribute("undetect", &whatDefaults.undetect);

  // --------------------------------------------------------------------
  // DATASET#/WHERE: a1gate, elangle, nbins, nrays, rscale, rstart
  // --------------------------------------------------------------------
  if (!dataset.hasSubGroup("where")) {
    fLogSevere("ODIM dataset missing mandatory 'where' group");
    return false;
  }
  auto where = dataset.getSubGroup("where");

  size_t m_a1gate(0); /**< Index of 1st gate radiated */

  where.getAttribute("a1gate", &m_a1gate);
  fLogDebug("/dataset#/where/a1gate (Index to 1st radiated gate in sweep): {}", m_a1gate);

  double m_elevationDegs(0); /**< Elevation (degrees) of sweep */
  const bool hasElangle = where.getAttribute("elangle", &m_elevationDegs);

  if (!hasElangle || !std::isfinite(m_elevationDegs) ||
    (m_elevationDegs < -90.0) || (m_elevationDegs > 90.0))
  {
    fLogSevere("ODIM dataset missing or invalid mandatory '/where/elangle' ({})", m_elevationDegs);
    return false;
  }
  fLogDebug("/dataset#/where/elangle (Sweep Elevation): {}", m_elevationDegs);

  size_t m_binCount(0); /**< Count of bins (Gates) in sweep */

  where.getAttribute("nbins", &m_binCount);
  fLogDebug("/dataset#/where/nbins (Number of bins in sweep): {}", m_binCount);

  size_t m_rayCount(0); /**< Count of rays (Azimuth) in sweep */

  where.getAttribute("nrays", &m_rayCount);
  fLogDebug("/dataset#/where/nrays (Number of rays in sweep): {}", m_rayCount);

  double m_gateWidthMeters(0); /**< Range (width) between gates */
  const bool hasRscale = where.getAttribute("rscale", &m_gateWidthMeters);

  if (!hasRscale || !std::isfinite(m_gateWidthMeters) || (m_gateWidthMeters <= 0.0) ||
    !std::isfinite(static_cast<float>(m_gateWidthMeters)) ||
    (static_cast<float>(m_gateWidthMeters) <= 0.0f))
  {
    fLogSevere("ODIM dataset missing or invalid mandatory '/where/rscale' ({})", m_gateWidthMeters);
    return false;
  }
  fLogDebug("/dataset#/where/rscale (Width of gate): {}", m_gateWidthMeters);

  double m_gate1RangeKMs(0); /**< Range to ray's 1st gate */
  const bool hasRstart = where.getAttribute("rstart", &m_gate1RangeKMs);

  if (hasRstart && (!std::isfinite(m_gate1RangeKMs) || (m_gate1RangeKMs < 0.0) ||
    !std::isfinite(static_cast<float>(m_gate1RangeKMs * 1000.0))))
  {
    fLogSevere("ODIM dataset has invalid '/where/rstart' ({})", m_gate1RangeKMs);
    return false;
  }
  fLogDebug("/dataset#/where/rstart (Range to ray's 1st Gate): {}", m_gate1RangeKMs);

  // --------------------------------------------------------------------
  // DATASET#/HOW (optional; inherits from root /how)
  // --------------------------------------------------------------------
  double beamWidth = howDefaults.beamWidth;
  std::vector<double> m_azimuthStartAngles;                     /**< Starting Azimuth angles in sweep */
  std::vector<double> m_azimuthTimes;                           /**< Starting Azimuth times in sweep */
  size_t m_scanIndex(0);                                        /**< Temporal sequence # of scan (1-based) */
  size_t m_scanCount(0);                                        /**< Number of scans in volume */
  double m_azimuthStartOffset = howDefaults.azimuthStartOffset; /**< Starting azimuth offset from 0 */
  double m_nyquistVelocity    = howDefaults.nyquistVelocity;    /**< Nyquist Velocity for sweep */
  std::string m_radarMsg      = howDefaults.radarMsg;           /**< Status Message for sweep */
  bool m_isMalfunction        = howDefaults.isMalfunction;      /**< Radar malfunctioned indicator */

  if (dataset.hasSubGroup("how")) {
    auto how     = dataset.getSubGroup("how");
    const auto g = how.getId();

    if (!howDefaults.beamWidthOverridden) {
      double sweepBeamWidth(0.0);
      if (how.getAttribute("beamwH", &sweepBeamWidth) && isValidBeamWidth(sweepBeamWidth)) {
        beamWidth = sweepBeamWidth;
      } else if (how.getAttribute("beamwidth", &sweepBeamWidth) && isValidBeamWidth(sweepBeamWidth)) {
        beamWidth = sweepBeamWidth;
      }
    }

    if (!getAttributeValues(g, "startazA", m_azimuthStartAngles)) {
      m_azimuthStartAngles.clear();
    }

    // ODIM_H5 v2.4 replaced 'startazT' with 'startT'
    if (!getAttributeValues(g, "startT", m_azimuthTimes)) {
      if (!getAttributeValues(g, "startazT", m_azimuthTimes)) {
        m_azimuthTimes.clear();
      }
    }

    how.getAttribute("scan_index", &m_scanIndex);
    fLogDebug("/dataset#/how/scan_index (Index of 1st Sweep in volume): {}", m_scanIndex);

    how.getAttribute("scan_count", &m_scanCount);
    fLogDebug("/dataset#/how/scan_count (Number of scans in volume): {}", m_scanCount);

    double sweepAstart = 0.0;
    if (how.getAttribute("astart", &sweepAstart)) {
      if (std::isfinite(sweepAstart)) {
        m_azimuthStartOffset = sweepAstart;
      } else {
        fLogSevere("ODIM dataset has non-finite '/how/astart'; resetting to 0.0");
        m_azimuthStartOffset = 0.0;
      }
    }
    fLogDebug("/dataset#/how/astart (Azimuthal offset from 1st ray): {}", m_azimuthStartOffset);

    double sweepNi = 0.0;
    if (how.getAttribute("NI", &sweepNi)) {
      if (std::isfinite(sweepNi) && (sweepNi >= 0.0) && std::isfinite(static_cast<float>(sweepNi))) {
        m_nyquistVelocity = sweepNi;
      } else {
        fLogSevere("ODIM dataset has invalid '/how/NI' ({}); resetting to 0.0", sweepNi);
        m_nyquistVelocity = 0.0;
      }
    }
    fLogDebug("/dataset#/how/NI (Nyquist Velocity): {}", m_nyquistVelocity);

    std::string sweepRadarMsg;
    if (how.getAttribute("radar_msg", sweepRadarMsg)) {
      m_radarMsg = std::move(sweepRadarMsg);
    }

    tryReadBoolAttribute(g, "malfunc", m_isMalfunction);
  } else {
    fLogDebug("ODIM dataset has no optional 'how' group");
  }

  // --------------------------------------------------------------------
  // Moments (data1, data2, ... handling gaps and indices >= 10)
  // --------------------------------------------------------------------
  const std::vector<std::string> dataNames = extractIndexedGroups(dataset, "data");
  bool anyLoaded = false;

  for (const auto& dataName : dataNames) {
    try {
      auto data = dataset.getSubGroup(dataName);
      if (readODIM_MOMENT(output, data, beamWidth, location, time,
        sourceName,
        m_elevationDegs, m_gate1RangeKMs, m_gateWidthMeters,
        m_rayCount, m_binCount, m_a1gate, m_azimuthStartOffset,
        m_azimuthStartAngles, m_azimuthTimes,
        m_nyquistVelocity, m_radarMsg, m_isMalfunction, whatDefaults))
      {
        anyLoaded = true;
      }
    }catch (const std::exception& e) {
      fLogSevere("Skipping ODIM moment '{}' due to error: {}", dataName, e.what());
    }
  }
  return anyLoaded;
} // ODIMDataHandler::readODIM_SCANPVOL_DATASET

bool
ODIMDataHandler::readODIM_MOMENT(
  std::shared_ptr<MultiDataType>& output,
  HDF5Group& data,
  double beamWidth, LLH location, Time time,
  const std::string& sourceName,
  double m_elevationDegs,
  double m_gate1RangeKMs, double m_gateWidthMeters, size_t m_rayCount,
  size_t m_binCount, size_t m_a1gate, double m_azimuthStartOffset,
  const std::vector<double>& m_azimuthStartAngles,
  const std::vector<double>& m_azimuthTimes,
  double m_nyquistVelocity, const std::string& radarMsg, bool isMalfunction,
  const ODIMMomentWhatDefaults& whatDefaults)
{
  // Initialize moment metadata from dataset#/what defaults per ODIM_H5 inheritance
  double m_gainCoeff(whatDefaults.gain);     /**< Coefficient a in y=ax+b conversion */
  double m_nodataValue(whatDefaults.nodata); /**< Default value for no data in sweep */
  bool hasNoData(whatDefaults.hasNoData);
  double m_offsetCoeff(whatDefaults.offset);     /**< Coefficient b in y=ax+b conversion */
  std::string m_name(whatDefaults.quantity);     /**< Moment name or Product name (quantity) */
  double m_undetectValue(whatDefaults.undetect); /**< Default value for undetected values */
  bool hasUndetect(whatDefaults.hasUndetect);

  if (data.hasSubGroup("what")) {
    auto what = data.getSubGroup("what");

    what.getAttribute("gain", &m_gainCoeff);

    double localNoData(0.0);
    if (what.getAttribute("nodata", &localNoData)) {
      m_nodataValue = localNoData;
      hasNoData     = true;
    }

    what.getAttribute("offset", &m_offsetCoeff);

    std::string localName;
    if (what.getAttribute("quantity", localName)) {
      m_name = trimSpaces(localName);
    }

    double localUndetect(0.0);
    if (what.getAttribute("undetect", &localUndetect)) {
      m_undetectValue = localUndetect;
      hasUndetect     = true;
    }
  } else if (m_name.empty()) {
    fLogSevere("ODIM moment missing mandatory 'what' group and no inherited quantity");
    return false;
  }

  fLogDebug("ODIM_H5 gain coefficient 'a' in y=ax+b: {}", m_gainCoeff);
  fLogDebug("ODIM_H5 'nodata' (present={}): {}", hasNoData, m_nodataValue);
  fLogDebug("ODIM_H5 offset coefficient 'b' in y=ax+b: {}", m_offsetCoeff);

  if (!std::isfinite(m_gainCoeff) || !std::isfinite(m_offsetCoeff)) {
    fLogSevere("ODIM moment has non-finite gain ({}) or offset ({}); skipping",
      m_gainCoeff, m_offsetCoeff);
    return false;
  }

  if (m_name.empty()) {
    fLogSevere("ODIM moment missing or empty mandatory 'quantity' attribute; skipping");
    return false;
  }
  fLogDebug("Moment name: {}", m_name);
  fLogDebug("ODIM_H5 'undetect' (present={}): {}", hasUndetect, m_undetectValue);

  // --------------------------------------------------------------------
  // Read data#/data dataset as double to preserve float and uint32 values
  // --------------------------------------------------------------------
  HDF5DataSet hdf5Dataset(data.getId(), "data");
  HDF5DatasetSpace datasetSpace(hdf5Dataset.getId());
  const size_t maxDimensionsAllowed(2);
  const size_t rank = datasetSpace.getRank();

  if (rank != maxDimensionsAllowed) {
    throw std::runtime_error("Unsupported dataspace (expected two dimensions)");
  }
  const std::vector<hsize_t> dimSizes = datasetSpace.getDimensions(rank);
  const size_t dataRayCount     = static_cast<size_t>(dimSizes[0]);
  const size_t dataBinCount     = static_cast<size_t>(dimSizes[1]);
  const size_t dataElementCount = datasetSpace.getElementCount();

  fLogDebug("Number of Rays: {}", dataRayCount);
  fLogDebug("Number of Bins: {}", dataBinCount);
  fLogDebug("Number of Elements: {}", dataElementCount);

  if ((dataRayCount == 0) || (dataBinCount == 0)) {
    throw std::runtime_error("Empty dataspace (zero rays or zero bins)");
  }
  if (dataRayCount > (std::numeric_limits<size_t>::max() / dataBinCount)) {
    throw std::runtime_error("Dataspace dimensions overflow size_t");
  }
  if (dataElementCount != (dataRayCount * dataBinCount)) {
    throw std::runtime_error("Issue with dataspace (element count != dimensional space)");
  }

  if (((m_rayCount > 0) && (m_rayCount != dataRayCount)) ||
    ((m_binCount > 0) && (m_binCount != dataBinCount)))
  {
    fLogSevere("ODIM '{}' dimension mismatch: /where=({},{}) vs data=({},{}); using dataset dimensions",
      m_name, m_rayCount, m_binCount, dataRayCount, dataBinCount);
  }

  const H5T_class_t dsetClass = hdf5Dataset.getClassType();

  if ((dsetClass != H5T_INTEGER) && (dsetClass != H5T_FLOAT)) {
    throw std::runtime_error("Unsupported dataset datatype class (expected integer or float)");
  }
  const bool isFloatDataset = (dsetClass == H5T_FLOAT);

  std::vector<double> elements(dataElementCount, 0.0);

  if (!hdf5Dataset.getValues(elements)) {
    throw std::runtime_error("Issue getting dataset values for 'data'");
  }

  // Derive 1st ray radiated from earliest finite azimuth timestamp when array
  // size matches dataset ray count (per ODIM_H5 v2.4 / odimtonc commit 71162e8bc);
  // otherwise fall back to a1gate.
  size_t firstRayRadiated = m_a1gate;

  if (m_azimuthTimes.size() == dataRayCount) {
    size_t minTimeIdx = 0;
    if (tryIndexMinTime(m_azimuthTimes, minTimeIdx)) {
      firstRayRadiated = minTimeIdx;
    }
  }
  if (firstRayRadiated >= dataRayCount) {
    fLogSevere("First ray index {} >= ray count {}; clamping to 0", firstRayRadiated, dataRayCount);
    firstRayRadiated = 0;
  }

  // --------------------------------------------------------------------
  // Build RadialSet using validated dataset dimensions
  // --------------------------------------------------------------------
  auto info = ConfigODIMProductInfo::getProductInfo(m_name);

  auto n = RadialSet::Create(
    info.getMRMSDataType(),
    info.getUnits(),
    location,
    time,
    static_cast<float>(m_elevationDegs),
    static_cast<float>(m_gate1RangeKMs * 1000.0),
    static_cast<float>(m_gateWidthMeters),
    dataRayCount,
    dataBinCount);

  // -------------------------------------------------------------------------
  // First, populate 1D arrays (Azimuth, BeamWidth, AzimuthalSpacing, RadialTime)
  // -------------------------------------------------------------------------
  auto& values = n->getFloat2DRef();
  auto& bw     = n->getFloat1DRef(RadialSet::BeamWidth);
  auto& azsp   = n->addFloat1DRef(RadialSet::AzimuthalSpacing, "Degrees", { 0 });
  auto& az     = n->getFloat1DRef(RadialSet::Azimuth);

  const double effBeamWidth = (beamWidth > 0.0) ?
    beamWidth :
    (360.0 / static_cast<double>(dataRayCount));
  const double adjBeamWidth = effBeamWidth / (static_cast<double>(dataRayCount) / 360.0);
  const double maxSpacing   = adjBeamWidth * 2.0;

  size_t clipped = 0;

  bool haveValidStartAz = (m_azimuthStartAngles.size() == dataRayCount);

  if (haveValidStartAz) {
    for (size_t i = 0; i < dataRayCount; ++i) {
      if (!std::isfinite(m_azimuthStartAngles[i])) {
        fLogSevere("ODIM '{}' has non-finite startazA at ray {}; synthesizing uniform azimuths",
          m_name, i);
        haveValidStartAz = false;
        break;
      }
    }
  } else {
    fLogSevere("ODIM '{}' missing/mismatched startazA (got {} for {} rays); synthesizing uniform azimuths",
      m_name, m_azimuthStartAngles.size(), dataRayCount);
  }

  if (haveValidStartAz) {
    size_t cwVotes  = 0;
    size_t ccwVotes = 0;

    for (size_t i = 0; i < dataRayCount; ++i) {
      const size_t nextI = (i + 1 < dataRayCount) ? (i + 1) : 0;
      double diff        = std::fmod(m_azimuthStartAngles[nextI] - m_azimuthStartAngles[i], 360.0);
      if (diff <= -180.0) {
        diff += 360.0;
      }
      if (diff > 180.0) {
        diff -= 360.0;
      }
      if ((diff > 0.0) && (diff < 180.0)) {
        ++cwVotes;
      } else if ((diff < 0.0) && (diff > -180.0)) {
        ++ccwVotes;
      }
    }
    const bool isCCW = (ccwVotes > cwVotes);

    for (size_t r = 0; r < dataRayCount; ++r) {
      const size_t ri     = (firstRayRadiated + r) % dataRayCount;
      const size_t nextRi = (ri + 1 < dataRayCount) ? (ri + 1) : 0;

      double spacing = 0.0;
      if (dataRayCount == 1) {
        spacing = std::min(effBeamWidth, 360.0);
      } else {
        const double rawDelta = isCCW ?
          (m_azimuthStartAngles[ri] - m_azimuthStartAngles[nextRi]) :
          (m_azimuthStartAngles[nextRi] - m_azimuthStartAngles[ri]);
        spacing = std::fmod(rawDelta, 360.0);
        if (spacing < 0.0) {
          spacing += 360.0;
        }
        if (spacing > maxSpacing) {
          spacing = maxSpacing;
          clipped++;
        }
      }

      const double azStartDeg = isCCW ?
        (m_azimuthStartAngles[ri] - spacing) :
        m_azimuthStartAngles[ri];
      float azF = static_cast<float>(normalizeAzimuthDeg(azStartDeg));
      if ((azF >= 360.0f) || (azF < 0.0f)) {
        azF = 0.0f;
      }
      az[r]   = azF;
      bw[r]   = static_cast<float>(effBeamWidth);
      azsp[r] = static_cast<float>(spacing);
    }
    if (clipped > 0) {
      fLogSevere("Dampened {} AzimuthalSpacing values to max {:.3f} degrees", clipped, maxSpacing);
    }
  } else {
    const double step = 360.0 / static_cast<double>(dataRayCount);
    for (size_t r = 0; r < dataRayCount; ++r) {
      const size_t ri = (firstRayRadiated + r) % dataRayCount;
      double angle    = normalizeAzimuthDeg(m_azimuthStartOffset + (static_cast<double>(ri) * step));
      float azF       = static_cast<float>(angle);
      if ((azF >= 360.0f) || (azF < 0.0f)) {
        azF = 0.0f;
      }
      az[r]   = azF;
      bw[r]   = static_cast<float>(effBeamWidth);
      azsp[r] = static_cast<float>(step);
    }
  }

  // Populate per-radial timestamp deltas (ms from sweep start time) if available and in range
  if (m_azimuthTimes.size() == dataRayCount) {
    const double sweepEpoch      = static_cast<double>(time.getSecondsSinceEpoch()) + time.getFractional();
    constexpr double kMaxDeltaMs = 2147483647.0;
    std::vector<int> radialMs(dataRayCount, 0);
    bool allTimesValid = true;

    for (size_t r = 0; r < dataRayCount; ++r) {
      const size_t ri = (firstRayRadiated + r) % dataRayCount;
      const double t  = m_azimuthTimes[ri];
      if (!std::isfinite(t)) {
        fLogSevere("ODIM '{}' has non-finite azimuth timestamp at ray {}; omitting RadialTime",
          m_name, ri);
        allTimesValid = false;
        break;
      }
      const double deltaMs = (t - sweepEpoch) * 1000.0;
      if (!std::isfinite(deltaMs) || (deltaMs < -kMaxDeltaMs) || (deltaMs > kMaxDeltaMs)) {
        fLogSevere("ODIM '{}' azimuth timestamp delta ({} ms) out of int range at ray {}; omitting RadialTime",
          m_name, deltaMs, ri);
        allTimesValid = false;
        break;
      }
      radialMs[r] = static_cast<int>(std::llround(deltaMs));
    }

    if (allTimesValid) {
      n->addRadialTimeArray(0);
      auto& rt        = n->getRadialTimeRef();
      double prevTime = 0.0;
      for (size_t r = 0; r < dataRayCount; ++r) {
        const size_t ri = (firstRayRadiated + r) % dataRayCount;
        const double t  = m_azimuthTimes[ri];
        if ((r > 0) && (t < (prevTime - 120.0))) {
          fLogSevere("ODIM '{}' radial time moved backwards by {:.1f} s at ray {}",
            m_name, prevTime - t, ri);
        }
        prevTime = t;
        rt[r]    = radialMs[r];
      }
    }
  }

  // -------------------------------------------------------------------------
  // Second, unpack the 2D data array in temporal ray order
  // -------------------------------------------------------------------------
  for (size_t r = 0; r < dataRayCount; ++r) {
    const size_t ri      = (firstRayRadiated + r) % dataRayCount;
    const size_t rowBase = ri * dataBinCount;

    for (size_t g = 0; g < dataBinCount; ++g) {
      const double vi = elements[rowBase + g];
      auto& vo        = values[r][g];

      if (hasNoData && matchesSpecialValue(vi, m_nodataValue, isFloatDataset)) {
        vo = Constants::DataUnavailable;
      } else if (hasUndetect && matchesSpecialValue(vi, m_undetectValue, isFloatDataset)) {
        vo = Constants::MissingData;
      } else {
        const float unpacked = static_cast<float>((m_gainCoeff * vi) + m_offsetCoeff);
        vo = std::isfinite(unpacked) ? unpacked : static_cast<float>(Constants::DataUnavailable);
      }
    }
  }

  // Attributes
  n->setRadarName(sourceName);
  n->setDataAttributeValue("ColorMap", info.getColorMap());
  n->setDataAttributeValue("Nyquist_Vel", std::to_string(m_nyquistVelocity), "MetersPerSecond");
  n->setDataAttributeValue("ODIM_H5_malfunc", isMalfunction ? "true" : "false", "dimensionless");
  if (!radarMsg.empty()) {
    n->setDataAttributeValue("ODIM_H5_radar_msg", radarMsg, "dimensionless");
  }

  output->addDataType(n);
  return true;
} // ODIMDataHandler::readODIM_MOMENT

bool
ODIMDataHandler::writeHDF5(hid_t /*hdf5id*/,
  std::shared_ptr<DataType>,
  IOConfig                       &)
{
  return false;
} // ODIMDataHandler::writeHDF5
