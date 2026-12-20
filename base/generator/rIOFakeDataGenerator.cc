#include "rIOFakeDataGenerator.h"

#include <rError.h>
#include <rStrings.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

using namespace rapio;

bool
IOFakeDataGenerator::parseSpec(std::string_view rawSpec, FakeSpec& out)
{
  out = FakeSpec{ };
  out.rawSpec.assign(rawSpec);

  std::string_view work = rawSpec;

  // Trim surrounding whitespace
  while (!work.empty() && std::isspace(static_cast<unsigned char>(work.front()))) {
    work.remove_prefix(1);
  }
  while (!work.empty() && std::isspace(static_cast<unsigned char>(work.back()))) {
    work.remove_suffix(1);
  }

  if (work.empty()) {
    return false;
  }

  // Strip optional fake:// prefix
  if (Strings::beginsWith(work, "fake://")) {
    work.remove_prefix(7);
  }

  // Separate path part from query/fragment part so ':' in query values does not interfere
  const size_t qPos = work.find('?');
  const size_t hPos = work.find('#');
  size_t splitAt    = std::string_view::npos;

  if ((qPos != std::string_view::npos) && (hPos != std::string_view::npos)) {
    splitAt = std::min(qPos, hPos);
  } else if (qPos != std::string_view::npos) {
    splitAt = qPos;
  } else {
    splitAt = hPos;
  }

  std::string_view pathPart      = (splitAt == std::string_view::npos) ? work : work.substr(0, splitAt);
  std::string_view queryFragPart = (splitAt == std::string_view::npos) ? std::string_view{ } : work.substr(splitAt);

  // Strip any leading slashes
  while (!pathPart.empty() && pathPart.front() == '/') {
    pathPart.remove_prefix(1);
  }

  if (pathPart.empty()) {
    return false;
  }

  // Split pathPart on the earliest '/' or ':'
  const size_t slashPos = pathPart.find('/');
  const size_t colonPos = pathPart.find(':');
  size_t delimPos       = std::string_view::npos;

  if ((slashPos != std::string_view::npos) && (colonPos != std::string_view::npos)) {
    delimPos = std::min(slashPos, colonPos);
  } else if (slashPos != std::string_view::npos) {
    delimPos = slashPos;
  } else {
    delimPos = colonPos;
  }

  std::string normalizedPath;

  if (delimPos == std::string_view::npos) {
    out.generatorName = Strings::makeLower(pathPart);
    out.target.clear();
    normalizedPath = "/" + out.generatorName;
  } else {
    out.generatorName = Strings::makeLower(pathPart.substr(0, delimPos));
    out.target.assign(pathPart.substr(delimPos + 1));
    normalizedPath = "/" + out.generatorName;
    if (!out.target.empty()) {
      normalizedPath += "/" + out.target;
    }
  }

  if (out.generatorName.empty()) {
    return false;
  }

  // Prefix with '/' so rapio::URL does not prepend OS::getCurrentDirectory()
  out.url = URL(normalizedPath + std::string(queryFragPart));
  return true;
} // IOFakeDataGenerator::parseSpec

bool
IOFakeDataGenerator::hasMoreArchive(size_t stepIndex, const Time& nextTime) const
{
  if (myHasEndTime) {
    if (nextTime > myEndTime) {
      return false;
    }
    if (myHasCount && (stepIndex >= myCount)) {
      return false;
    }
    return true;
  }
  return stepIndex < myCount;
}

bool
IOFakeDataGenerator::getQueryString(const URL& url, std::string_view key, std::string& out)
{
  if (!url.hasQuery(key)) {
    return false;
  }
  out = url.getQuery(key);
  return true;
}

bool
IOFakeDataGenerator::getQueryDouble(const URL& url, std::string_view key, double& out)
{
  std::string val;

  if (!getQueryString(url, key, val) || val.empty()) {
    return false;
  }
  char * endPtr       = nullptr;
  const double parsed = std::strtod(val.c_str(), &endPtr);

  if ((endPtr == val.c_str()) || (*endPtr != '\0')) {
    return false;
  }
  out = parsed;
  return true;
}

bool
IOFakeDataGenerator::getQueryInt(const URL& url, std::string_view key, int& out)
{
  std::string val;

  if (!getQueryString(url, key, val) || val.empty()) {
    return false;
  }
  char * endPtr     = nullptr;
  const long parsed = std::strtol(val.c_str(), &endPtr, 10);

  if ((endPtr == val.c_str()) || (*endPtr != '\0')) {
    return false;
  }
  out = static_cast<int>(parsed);
  return true;
}

bool
IOFakeDataGenerator::getQuerySizeT(const URL& url, std::string_view key, size_t& out)
{
  std::string val;

  if (!getQueryString(url, key, val) || val.empty()) {
    return false;
  }
  if (val.front() == '-') {
    return false;
  }
  char * endPtr = nullptr;
  const unsigned long long parsed = std::strtoull(val.c_str(), &endPtr, 10);

  if ((endPtr == val.c_str()) || (*endPtr != '\0')) {
    return false;
  }
  out = static_cast<size_t>(parsed);
  return true;
}

bool
IOFakeDataGenerator::getQueryBool(const URL& url, std::string_view key, bool& out)
{
  std::string val;

  if (!getQueryString(url, key, val)) {
    return false;
  }
  const std::string lower = Strings::makeLower(val);

  if ((lower == "1") || (lower == "true") || (lower == "yes") || (lower == "on")) {
    out = true;
    return true;
  }
  if ((lower == "0") || (lower == "false") || (lower == "no") || (lower == "off")) {
    out = false;
    return true;
  }
  return false;
}

bool
IOFakeDataGenerator::parseTimestamp(std::string_view text, Time& out)
{
  std::string s(text);

  Strings::trim(s);
  if (s.empty()) {
    return false;
  }
  if (Strings::makeLower(s) == "now") {
    out = Time::ClockTime();
    return true;
  }

  // Try supported formats in order
  static const char * kFormats[] = {
    "%Y%m%d-%H%M%S.%/ms",
    "%Y%m%d-%H%M%S",
    "%Y-%m-%dT%H:%M:%SZ",
    "%Y-%m-%dT%H:%M:%S",
    "%Y-%m-%d %H:%M:%S"
  };

  for (const char * fmtStr : kFormats) {
    Time candidate;
    if (candidate.putString(s, fmtStr)) {
      out = candidate;
      return true;
    }
  }
  return false;
}

std::vector<std::string>
IOFakeDataGenerator::parseCommaList(std::string_view text)
{
  std::vector<std::string> result;

  if (text.empty()) {
    return result;
  }
  std::vector<std::string> raw;

  Strings::split(text, ',', &raw);
  for (auto& item : raw) {
    Strings::trim(item);
    if (!item.empty()) {
      result.push_back(std::move(item));
    }
  }
  return result;
}

std::map<std::string, std::string>
IOFakeDataGenerator::parsePayload(std::string_view payload)
{
  std::map<std::string, std::string> out;

  if (payload.empty()) {
    return out;
  }
  std::vector<std::string> pairs;

  Strings::split(payload, ';', &pairs);
  for (const auto& entry : pairs) {
    std::vector<std::string> kv;
    if (Strings::splitOnFirst(entry, "=", kv) && (kv.size() == 2)) {
      out[kv[0]] = kv[1];
    }
  }
  return out;
}

Record
IOFakeDataGenerator::makeFakeRecord(
  const std::string& instanceToken,
  const std::string& payloadSpec,
  const Time       & time,
  std::string_view dataType,
  std::string_view subType,
  std::string_view sourceName)
{
  std::vector<std::string> recParams = { "fake", instanceToken, payloadSpec };
  Record rec(recParams, "fake", time, dataType, subType);

  if (!sourceName.empty()) {
    rec.setSourceName(sourceName);
  }
  return rec;
}

bool
IOFakeDataGenerator::parseCommonOptions(const FakeSpec& spec)
{
  const URL& url = spec.url;

  std::string strVal;

  if (getQueryString(url, "start", strVal)) {
    Time t;
    if (!parseTimestamp(strVal, t)) {
      fLogSevere("Invalid fake generator start timestamp: '{}'", strVal);
      return false;
    }
    myStartTime    = t;
    myHasStartTime = true;
  }

  if (getQueryString(url, "end", strVal)) {
    Time t;
    if (!parseTimestamp(strVal, t)) {
      fLogSevere("Invalid fake generator end timestamp: '{}'", strVal);
      return false;
    }
    myEndTime    = t;
    myHasEndTime = true;
  }

  size_t countVal = 0;

  if (url.hasQuery("count")) {
    if (!getQuerySizeT(url, "count", countVal)) {
      fLogSevere("Invalid fake generator count parameter: '{}'", url.getQuery("count"));
      return false;
    }
    myCount    = countVal;
    myHasCount = true;
  }

  double dtSec = 0.0;

  if (url.hasQuery("dt")) {
    if (!getQueryDouble(url, "dt", dtSec) || (dtSec <= 0.0)) {
      fLogSevere("Invalid fake generator dt parameter: '{}'", url.getQuery("dt"));
      return false;
    }
    myStepInterval    = TimeDuration::Seconds(dtSec);
    myHasStepInterval = true;
  }

  double pollMs = 0.0;

  if (url.hasQuery("poll_ms")) {
    if (!getQueryDouble(url, "poll_ms", pollMs) || (pollMs <= 0.0)) {
      fLogSevere("Invalid fake generator poll_ms parameter: '{}'", url.getQuery("poll_ms"));
      return false;
    }
    myPollInterval    = TimeDuration::MilliSeconds(pollMs);
    myHasPollInterval = true;
  }

  size_t seedVal = 0;

  if (url.hasQuery("seed")) {
    if (!getQuerySizeT(url, "seed", seedVal)) {
      fLogSevere("Invalid fake generator seed parameter: '{}'", url.getQuery("seed"));
      return false;
    }
    mySeed = static_cast<uint32_t>(seedVal);
  }

  if (getQueryString(url, "products", strVal)) {
    myProducts = parseCommaList(strVal);
  }

  return true;
} // IOFakeDataGenerator::parseCommonOptions
