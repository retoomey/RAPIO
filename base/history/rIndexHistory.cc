#include "rIndexHistory.h"

#include "rIOIndex.h"
#include "rError.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

using namespace rapio;

namespace {
bool
tryParseFloat(const std::string& s, double& out)
{
  if (s.empty()) {
    return false;
  }
  char * endPtr = nullptr;

  out = std::strtod(s.c_str(), &endPtr);
  return (endPtr != s.c_str()) && (*endPtr == '\0');
}

bool
subtypeLess(const std::string& a, const std::string& b)
{
  return IndexHistory::compareSubtypes(a, b) < 0;
}

bool
timeStrMatches(const std::string& recTimeStr, const std::string& queryStr)
{
  if (recTimeStr == queryStr) {
    return true;
  }
  // Support legacy timestamps without fractional milliseconds (e.g. "19990503-213415" vs "19990503-213415.000")
  if ((recTimeStr.size() > queryStr.size()) &&
    (recTimeStr.compare(0, queryStr.size(), queryStr) == 0) &&
    (recTimeStr[queryStr.size()] == '.'))
  {
    return true;
  }
  if ((queryStr.size() > recTimeStr.size()) &&
    (queryStr.compare(0, recTimeStr.size(), recTimeStr) == 0) &&
    (queryStr[recTimeStr.size()] == '.'))
  {
    return true;
  }
  return false;
}

bool
isBracketedBy(const Record& test, const Record& first, const Record& second)
{
  const std::string& x = test.getSubType();
  const std::string& a = first.getSubType();
  const std::string& b = second.getSubType();

  if (x.empty() || a.empty() || b.empty()) {
    return false;
  }
  // Matches repeating subtype (e.g. 0.5, 4.5, 3.5, ..., 0.5) or VCP shift (a >= x >= b)
  if (IndexHistory::compareSubtypes(x, a) == 0) {
    return true;
  }
  return (IndexHistory::compareSubtypes(a, x) >= 0) &&
         (IndexHistory::compareSubtypes(x, b) >= 0);
}

bool
isVolumeComplete(std::vector<Record>& recs)
{
  if (recs.size() < 2) {
    return false;
  }
  if (recs.size() == 2) {
    return IndexHistory::compareSubtypes(recs[0].getSubType(), recs[1].getSubType()) == 0;
  }
  if (isBracketedBy(recs.back(), recs[0], recs[1])) {
    recs.pop_back();
    return true;
  }
  return false;
}

void
splitProtocolAndSpec(const std::string& urlOrSpec, std::string& outProtocol, std::string& outParams)
{
  outProtocol.clear();
  outParams = urlOrSpec;

  const size_t eqPos    = urlOrSpec.find('=');
  const size_t slashPos = urlOrSpec.find('/');
  const size_t qPos     = urlOrSpec.find('?');
  const size_t colonPos = urlOrSpec.find(':');

  if ((eqPos != std::string::npos) &&
    (eqPos > 0) &&
    ((slashPos == std::string::npos) || (eqPos < slashPos)) &&
    ((qPos == std::string::npos) || (eqPos < qPos)) &&
    ((colonPos == std::string::npos) || (eqPos < colonPos)))
  {
    outProtocol = urlOrSpec.substr(0, eqPos);
    outParams   = urlOrSpec.substr(eqPos + 1);
  }
}
} // namespace

IndexHistory::IndexHistory(std::string_view name)
  : myName(name)
{
  updateStatusText();
}

IndexHistory::~IndexHistory()
{
  disconnect();
}

IndexHistory::IndexHistory(IndexHistory&& other) noexcept
  : myName(std::move(other.myName)),
  myURL(std::move(other.myURL)),
  myMaxHistory(other.myMaxHistory),
  myRealtime(other.myRealtime),
  myArchive(other.myArchive),
  myConnected(other.myConnected),
  myStatusText(std::move(other.myStatusText)),
  myIndex(std::move(other.myIndex)),
  myProducts(std::move(other.myProducts)),
  myLatestTime(other.myLatestTime),
  myTotalRecords(other.myTotalRecords),
  myRevision(other.myRevision)
{
  if (myIndex) {
    myIndex->setRecordCallback([this](const Record& r) {
      addRecord(r);
    });
  }
  other.myConnected    = false;
  other.myTotalRecords = 0;
}

IndexHistory&
IndexHistory::operator = (IndexHistory&& other) noexcept
{
  if (this != &other) {
    disconnect();
    myName          = std::move(other.myName);
    myURL           = std::move(other.myURL);
    myMaxHistory    = other.myMaxHistory;
    myRealtime      = other.myRealtime;
    myArchive       = other.myArchive;
    myConnected     = other.myConnected;
    myStatusText    = std::move(other.myStatusText);
    myIndex         = std::move(other.myIndex);
    myProducts      = std::move(other.myProducts);
    myLatestTime    = other.myLatestTime;
    myTotalRecords  = std::move(other.myTotalRecords);
    myRevision      = other.myRevision;
    myInInitialRead = false;

    if (myIndex) {
      myIndex->setRecordCallback([this](const Record& r) {
        addRecord(r);
      });
    }
    other.myConnected    = false;
    other.myTotalRecords = 0;
  }
  return *this;
}

int
IndexHistory::compareSubtypes(const std::string& a, const std::string& b)
{
  double da = 0.0;
  double db = 0.0;

  if (tryParseFloat(a, da) && tryParseFloat(b, db)) {
    if (std::abs(da - db) > 1e-6) {
      return (da < db) ? -1 : 1;
    }
  }
  if (a < b) {
    return -1;
  }
  if (a > b) {
    return 1;
  }
  return 0;
}

bool
IndexHistory::connect(
  const std::string & urlOrSpec,
  const TimeDuration& maxHistory,
  bool              realtime,
  bool              archive)
{
  disconnect();

  myURL        = urlOrSpec;
  myMaxHistory = maxHistory;
  myRealtime   = realtime;
  myArchive    = archive;

  if (myURL.empty()) {
    updateStatusText();
    return false;
  }

  std::string protocol;
  std::string params;

  splitProtocolAndSpec(myURL, protocol, params);

  try {
    auto idx = IOIndex::createIndex(protocol, params, myMaxHistory);
    if (!idx) {
      myConnected = false;
      updateStatusText();
      return false;
    }

    idx->setName(myName);
    idx->setRecordCallback([this](const Record& rec) {
      addRecord(rec);
    });
    myIndex = idx;

    struct InitialReadGuard {
      bool & flag;
      ~InitialReadGuard(){ flag = false; }
    };
    myInInitialRead = true;
    InitialReadGuard guard{ myInInitialRead };

    const bool ok = idx->initialRead(myRealtime, myArchive);
    myInInitialRead = false;
    if (!ok) {
      idx->disconnect();
      myIndex.reset();
      clear();
      myConnected = false;
      updateStatusText();
      return false;
    }

    if ((myMaxHistory.milliseconds() > 0) && (myLatestTime.getSecondsSinceEpoch() > 0)) {
      ageOff(myLatestTime - myMaxHistory);
    }

    myConnected = true;
    updateStatusText();
    ++myRevision;
    return true;
  } catch (const std::exception& e) {
    fLogSevere("IndexHistory::connect failed for '{}': {}", myURL, e.what());
  } catch (...) {
    fLogSevere("IndexHistory::connect failed for '{}' with unknown exception", myURL);
  }

  if (myIndex) {
    myIndex->disconnect();
    myIndex.reset();
  }
  clear();
  myConnected = false;
  updateStatusText();
  return false;
} // IndexHistory::connect

void
IndexHistory::disconnect()
{
  if (myIndex) {
    myIndex->setRecordCallback(nullptr);
    myIndex->disconnect();
    myIndex.reset();
  }
  myConnected = false;
  clear();
  updateStatusText();
}

bool
IndexHistory::reconnect()
{
  if (myURL.empty()) {
    return false;
  }
  return connect(myURL, myMaxHistory, myRealtime, myArchive);
}

bool
IndexHistory::setMaxHistory(const TimeDuration& maxHistory)
{
  const TimeDuration oldHist = myMaxHistory;

  myMaxHistory = maxHistory;

  if (!myConnected) {
    return true;
  }

  // If shrinking a finite window, prune locally without dropping connection
  const bool wasFinite = (oldHist.milliseconds() > 0);
  const bool isFinite  = (maxHistory.milliseconds() > 0);

  if (isFinite && (!wasFinite || (maxHistory < oldHist))) {
    if (myLatestTime.getSecondsSinceEpoch() > 0) {
      ageOff(myLatestTime - myMaxHistory);
    }
    return true;
  }

  return reconnect();
}

void
IndexHistory::clear()
{
  myProducts.clear();
  myLatestTime   = Time();
  myTotalRecords = 0;
  ++myRevision;
}

void
IndexHistory::addRecord(const Record& rec)
{
  if (!rec.isData() || rec.isMessage()) {
    return;
  }

  const std::string& prodName = rec.getDataType();
  const std::string& subName  = rec.getSubType();

  if (prodName.empty()) {
    return;
  }

  const Time recTime = rec.getTime();

  if ((myMaxHistory.milliseconds() > 0) && (myLatestTime.getSecondsSinceEpoch() > 0) &&
    (recTime < (myLatestTime - myMaxHistory)))
  {
    return;
  }

  auto& prod = myProducts[prodName];

  if (prod.productName.empty()) {
    prod.productName = prodName;
  }

  auto subIt = prod.bySubtype.find(subName);

  if (subIt == prod.bySubtype.end()) {
    subIt = prod.bySubtype.emplace(subName, std::vector<Record>{ }).first;
    auto insertPos = std::lower_bound(prod.subtypes.begin(), prod.subtypes.end(), subName, subtypeLess);
    if ((insertPos == prod.subtypes.end()) || (*insertPos != subName)) {
      prod.subtypes.insert(insertPos, subName);
    }
  }

  auto& vec = subIt->second;
  auto pos  = std::lower_bound(vec.begin(), vec.end(), recTime,
      [](const Record& a, const Time& t) {
    return a.getTime() < t;
  });

  if ((pos != vec.end()) && (pos->getTime() == recTime)) {
    *pos = rec;
  } else {
    vec.insert(pos, rec);
    ++myTotalRecords;
  }

  if (recTime >= prod.latestTime) {
    prod.latestTime    = recTime;
    prod.latestSubtype = subName;
  }
  if (recTime > myLatestTime) {
    myLatestTime = recTime;
  }

  const uint64_t revBefore = myRevision;

  if (!myInInitialRead && (myMaxHistory.milliseconds() > 0) && (myLatestTime.getSecondsSinceEpoch() > 0)) {
    ageOff(myLatestTime - myMaxHistory);
  }
  if (myRevision == revBefore) {
    updateStatusText();
    ++myRevision;
  }
} // IndexHistory::addRecord

void
IndexHistory::ageOff(const Time& cutoff)
{
  size_t removed = 0;

  for (auto prodIt = myProducts.begin(); prodIt != myProducts.end();) {
    auto& prod       = prodIt->second;
    bool prodChanged = false;

    for (auto subIt = prod.bySubtype.begin(); subIt != prod.bySubtype.end();) {
      auto& vec   = subIt->second;
      auto keepIt = std::lower_bound(vec.begin(), vec.end(), cutoff,
          [](const Record& r, const Time& t) {
        return r.getTime() < t;
      });
      if (keepIt != vec.begin()) {
        removed += static_cast<size_t>(keepIt - vec.begin());
        vec.erase(vec.begin(), keepIt);
        prodChanged = true;
      }

      if (vec.empty()) {
        const std::string emptySub = subIt->first;
        subIt = prod.bySubtype.erase(subIt);
        prod.subtypes.erase(
          std::remove(prod.subtypes.begin(), prod.subtypes.end(), emptySub),
          prod.subtypes.end());
      } else {
        ++subIt;
      }
    }

    if (prod.bySubtype.empty()) {
      prodIt = myProducts.erase(prodIt);
    } else {
      if (prodChanged) {
        recomputeProductLatest(prod);
      }
      ++prodIt;
    }
  }

  if (removed > 0) {
    myTotalRecords = (myTotalRecords >= removed) ? (myTotalRecords - removed) : 0;
    recomputeGlobalLatest();
    updateStatusText();
    ++myRevision;
  }
} // IndexHistory::ageOff

void
IndexHistory::recomputeProductLatest(ProductHistory& prod)
{
  prod.latestTime = Time();
  prod.latestSubtype.clear();
  for (const auto& kv : prod.bySubtype) {
    if (!kv.second.empty() && (kv.second.back().getTime() >= prod.latestTime)) {
      prod.latestTime    = kv.second.back().getTime();
      prod.latestSubtype = kv.first;
    }
  }
}

void
IndexHistory::recomputeGlobalLatest()
{
  myLatestTime   = Time();
  myTotalRecords = 0;
  for (const auto& kv : myProducts) {
    if (kv.second.latestTime > myLatestTime) {
      myLatestTime = kv.second.latestTime;
    }
    for (const auto& skv : kv.second.bySubtype) {
      myTotalRecords += skv.second.size();
    }
  }
}

void
IndexHistory::updateStatusText()
{
  if (!myConnected) {
    myStatusText = "[Not Connected] " + myURL;
    return;
  }
  if (myLatestTime.getSecondsSinceEpoch() == 0) {
    myStatusText = "[---- --/-- --:--:-- UTC] " + myURL;
  } else {
    myStatusText = "[" + myLatestTime.getString(Time::DEFAULT_TIMESTAMP) + "] " + myURL;
  }
}

TimeDuration
IndexHistory::getHistoricalRange() const
{
  if (myTotalRecords == 0) {
    return TimeDuration();
  }
  Time earliest = myLatestTime;

  for (const auto& pkv : myProducts) {
    for (const auto& skv : pkv.second.bySubtype) {
      if (!skv.second.empty() && (skv.second.front().getTime() < earliest)) {
        earliest = skv.second.front().getTime();
      }
    }
  }
  if (myLatestTime > earliest) {
    return myLatestTime - earliest;
  }
  return TimeDuration();
}

std::vector<std::string>
IndexHistory::getProductNames() const
{
  std::vector<std::string> names;

  names.reserve(myProducts.size());
  for (const auto& kv : myProducts) {
    names.push_back(kv.first);
  }
  return names;
}

std::vector<std::string>
IndexHistory::getSubtypes(const std::string& product) const
{
  auto it = myProducts.find(product);

  if (it == myProducts.end()) {
    return { };
  }
  return it->second.subtypes;
}

std::vector<Record>
IndexHistory::getRecords(const std::string& product, const std::string& subtype) const
{
  auto pit = myProducts.find(product);

  if (pit == myProducts.end()) {
    return { };
  }
  auto sit = pit->second.bySubtype.find(subtype);

  if (sit == pit->second.bySubtype.end()) {
    return { };
  }
  return sit->second;
}

size_t
IndexHistory::getAllRecords(std::vector<Record>& out) const
{
  out.clear();
  out.reserve(myTotalRecords);
  for (const auto& pkv : myProducts) {
    for (const auto& skv : pkv.second.bySubtype) {
      out.insert(out.end(), skv.second.begin(), skv.second.end());
    }
  }
  std::sort(out.begin(), out.end());
  return out.size();
}

bool
IndexHistory::findInitialRecord(
  const std::string& product,
  const std::string& preferredSubtype,
  Record           & out) const
{
  auto pit = myProducts.find(product);

  if (pit == myProducts.end()) {
    return false;
  }
  const auto& cat = pit->second;

  if (!preferredSubtype.empty()) {
    auto sit = cat.bySubtype.find(preferredSubtype);
    if ((sit != cat.bySubtype.end()) && !sit->second.empty()) {
      out = sit->second.back();
      return true;
    }
  }

  if (!cat.subtypes.empty()) {
    auto sit = cat.bySubtype.find(cat.subtypes.front());
    if ((sit != cat.bySubtype.end()) && !sit->second.empty()) {
      out = sit->second.back();
      return true;
    }
  }
  return false;
}

bool
IndexHistory::findRecordByTimeStr(
  const std::string& product,
  const std::string& subtype,
  const std::string& timeStr,
  Record           & out) const
{
  if (!myConnected) {
    return false;
  }
  auto pit = myProducts.find(product);

  if (pit == myProducts.end()) {
    return false;
  }
  const auto& cat = pit->second;

  const std::string subKey = (subtype == "default") ? "" : subtype;
  auto sit = cat.bySubtype.find(subKey);

  if (sit == cat.bySubtype.end()) {
    if ((subtype.empty() || (subtype == "default")) && !cat.subtypes.empty()) {
      sit = cat.bySubtype.find(cat.subtypes.front());
    }
  }
  if ((sit == cat.bySubtype.end()) || sit->second.empty()) {
    return false;
  }

  const auto& vec = sit->second;

  if (timeStr.empty() || (timeStr == "default")) {
    out = vec.back();
    return true;
  }

  for (auto it = vec.rbegin(); it != vec.rend(); ++it) {
    if (timeStrMatches(it->getTimeString(), timeStr)) {
      out = *it;
      return true;
    }
  }
  return false;
} // IndexHistory::findRecordByTimeStr

bool
IndexHistory::findMostCurrentRecordAt(
  const std::string& product,
  const std::string& subtype,
  const Time       & atTime,
  Record           & out) const
{
  if (!myConnected) {
    return false;
  }
  auto pit = myProducts.find(product);

  if (pit == myProducts.end()) {
    return false;
  }
  const auto& cat = pit->second;

  const std::string subKey = (subtype == "default") ? "" : subtype;
  auto sit = cat.bySubtype.find(subKey);

  if (sit == cat.bySubtype.end()) {
    if ((subtype.empty() || (subtype == "default")) && !cat.subtypes.empty()) {
      sit = cat.bySubtype.find(cat.subtypes.front());
    }
  }
  if ((sit == cat.bySubtype.end()) || sit->second.empty()) {
    return false;
  }

  const auto& vec = sit->second;
  auto it         = std::upper_bound(vec.begin(), vec.end(), atTime,
      [](const Time& t, const Record& r) {
    return t < r.getTime();
  });

  if (it == vec.begin()) {
    return false;
  }
  out = *std::prev(it);
  return true;
} // IndexHistory::findMostCurrentRecordAt

bool
IndexHistory::findClosestRecord(
  const std::string& product,
  const std::string& subtype,
  const Time       & atTime,
  double           maxWindowSec,
  Record           & out) const
{
  auto pit = myProducts.find(product);

  if (pit == myProducts.end()) {
    return false;
  }
  auto sit = pit->second.bySubtype.find(subtype);

  if ((sit == pit->second.bySubtype.end()) || sit->second.empty()) {
    return false;
  }
  const auto& vec = sit->second;

  auto it = std::lower_bound(vec.begin(), vec.end(), atTime,
      [](const Record& r, const Time& t) {
    return r.getTime() < t;
  });

  const Record * best = nullptr;
  double bestDiff     = maxWindowSec;

  if (it != vec.end()) {
    const double diff = std::abs((it->getTime() - atTime).seconds());
    if (diff <= bestDiff) {
      bestDiff = diff;
      best     = &(*it);
    }
  }
  if (it != vec.begin()) {
    auto prev         = std::prev(it);
    const double diff = std::abs((prev->getTime() - atTime).seconds());
    if (diff <= bestDiff) {
      bestDiff = diff;
      best     = &(*prev);
    }
  }

  if (!best) {
    return false;
  }
  out = *best;
  return true;
} // IndexHistory::findClosestRecord

bool
IndexHistory::getNextRecord(
  const Record & fromRec,
  NavDirection dir,
  Record       & out) const
{
  auto pit = myProducts.find(fromRec.getDataType());

  if (pit == myProducts.end()) {
    return false;
  }
  const auto& cat = pit->second;

  if ((dir == NavDirection::PrevTime) ||
    (dir == NavDirection::NextTime) ||
    (dir == NavDirection::LatestTime))
  {
    auto sit = cat.bySubtype.find(fromRec.getSubType());
    if ((sit == cat.bySubtype.end()) || sit->second.empty()) {
      return false;
    }
    const auto& vec = sit->second;

    if (dir == NavDirection::LatestTime) {
      out = vec.back();
      return true;
    }

    size_t curIdx   = 0;
    double bestDiff = 1e18;
    for (size_t i = 0; i < vec.size(); ++i) {
      const double d = std::abs((vec[i].getTime() - fromRec.getTime()).seconds());
      if (d < bestDiff) {
        bestDiff = d;
        curIdx   = i;
      }
    }

    if (dir == NavDirection::PrevTime) {
      if (curIdx == 0) {
        return false;
      }
      out = vec[curIdx - 1];
      return true;
    }
    if (curIdx + 1 >= vec.size()) {
      return false;
    }
    out = vec[curIdx + 1];
    return true;
  }

  // Subtype navigation
  if (cat.subtypes.empty()) {
    return false;
  }

  if (dir == NavDirection::BaseSubType) {
    return findClosestRecord(fromRec.getDataType(), cat.subtypes.front(),
             fromRec.getTime(), 1e12, out);
  }

  auto subIt = std::find(cat.subtypes.begin(), cat.subtypes.end(), fromRec.getSubType());

  if (subIt == cat.subtypes.end()) {
    return false;
  }
  const size_t subIdx = static_cast<size_t>(subIt - cat.subtypes.begin());

  if (dir == NavDirection::PrevSubType) {
    if (subIdx == 0) {
      return false;
    }
    return findClosestRecord(fromRec.getDataType(), cat.subtypes[subIdx - 1],
             fromRec.getTime(), 1e12, out);
  }

  if (subIdx + 1 >= cat.subtypes.size()) {
    return false;
  }
  return findClosestRecord(fromRec.getDataType(), cat.subtypes[subIdx + 1],
           fromRec.getTime(), 1e12, out);
} // IndexHistory::getNextRecord

bool
IndexHistory::fetchVirtualVolume(
  const Record       & refRec,
  std::vector<Record>& outRecs,
  Time *             outCutoffTime) const
{
  outRecs.clear();
  if (!refRec.isData()) {
    return false;
  }

  auto pit = myProducts.find(refRec.getDataType());

  if (pit == myProducts.end()) {
    return false;
  }
  const auto& cat = pit->second;

  if ((cat.subtypes.size() <= 1) || refRec.getSubType().empty()) {
    if (!cat.subtypes.empty()) {
      Record latest;
      if (findMostCurrentRecordAt(refRec.getDataType(), refRec.getSubType(), refRec.getTime(), latest)) {
        outRecs.push_back(latest);
        return true;
      }
    }
    outRecs.push_back(refRec);
    return true;
  }

  // Gather all records of this product up to refRec.getTime(), sorted chronologically
  std::vector<Record> allRecs;
  const Time refTime = refRec.getTime();

  for (const auto& skv : cat.bySubtype) {
    for (const auto& r : skv.second) {
      if (r.getTime() <= refTime) {
        allRecs.push_back(r);
      }
    }
  }
  if (allRecs.empty()) {
    return false;
  }
  std::sort(allRecs.begin(), allRecs.end());

  // Walk backwards from the latest record <= refTime until a complete volume is bracketed
  std::vector<Record> collected;

  for (auto it = allRecs.rbegin(); it != allRecs.rend(); ++it) {
    const Record& cur = *it;
    // Stop if records are more than 20 minutes older than the newest scan in the virtual volume
    if (!collected.empty() && ((collected.front().getTime() - cur.getTime()).seconds() > 1200.0)) {
      break;
    }

    if ((outCutoffTime != nullptr) && !collected.empty()) {
      if (compareSubtypes(collected.back().getSubType(), cur.getSubType()) < 0) {
        *outCutoffTime = collected.back().getTime();
      }
    }

    collected.push_back(cur);
    if (isVolumeComplete(collected)) {
      break;
    }
  }

  // Deduplicate subtypes (keep newest per subtype) and sort ascending by subtype
  std::set<std::string> seenSubtypes;

  for (const auto& r : collected) {
    if (seenSubtypes.insert(r.getSubType()).second) {
      outRecs.push_back(r);
    }
  }
  std::sort(outRecs.begin(), outRecs.end(), [](const Record& a, const Record& b) {
    return subtypeLess(a.getSubType(), b.getSubType());
  });

  return !outRecs.empty();
} // IndexHistory::fetchVirtualVolume

bool
IndexHistory::fetchTraditionalVolume(
  const Record       & refRec,
  std::vector<Record>& outRecs) const
{
  outRecs.clear();
  if (!refRec.isData()) {
    return false;
  }

  auto pit = myProducts.find(refRec.getDataType());

  if (pit == myProducts.end()) {
    return false;
  }
  const auto& cat = pit->second;

  if ((cat.subtypes.size() <= 1) || refRec.getSubType().empty()) {
    outRecs.push_back(refRec);
    return true;
  }

  std::vector<Record> allRecs;

  for (const auto& skv : cat.bySubtype) {
    allRecs.insert(allRecs.end(), skv.second.begin(), skv.second.end());
  }
  if (allRecs.empty()) {
    return false;
  }
  std::sort(allRecs.begin(), allRecs.end());

  // Locate refRec (exact time + subtype match, or closest time for that subtype)
  size_t refIdx   = allRecs.size();
  double bestDiff = 1e18;

  for (size_t i = 0; i < allRecs.size(); ++i) {
    if (allRecs[i].getSubType() == refRec.getSubType()) {
      const double d = std::abs((allRecs[i].getTime() - refRec.getTime()).seconds());
      if (d < bestDiff) {
        bestDiff = d;
        refIdx   = i;
      }
    }
  }
  if (refIdx >= allRecs.size()) {
    outRecs.push_back(refRec);
    return true;
  }

  std::vector<Record> tmp;

  tmp.push_back(allRecs[refIdx]);

  // Walk backward while subtypes decrease
  std::string curSub = allRecs[refIdx].getSubType();
  Time curTime       = allRecs[refIdx].getTime();

  for (size_t i = refIdx; i-- > 0;) {
    const Record& prev = allRecs[i];
    if ((curTime - prev.getTime()).seconds() > 1200.0) {
      break;
    }
    if (compareSubtypes(prev.getSubType(), curSub) < 0) {
      tmp.push_back(prev);
      curSub  = prev.getSubType();
      curTime = prev.getTime();
    } else {
      break;
    }
  }

  // Walk forward while subtypes increase
  curSub  = allRecs[refIdx].getSubType();
  curTime = allRecs[refIdx].getTime();
  for (size_t i = refIdx + 1; i < allRecs.size(); ++i) {
    const Record& next = allRecs[i];
    if ((next.getTime() - curTime).seconds() > 1200.0) {
      break;
    }
    if (compareSubtypes(next.getSubType(), curSub) > 0) {
      tmp.push_back(next);
      curSub  = next.getSubType();
      curTime = next.getTime();
    } else {
      break;
    }
  }

  std::sort(tmp.begin(), tmp.end(), [](const Record& a, const Record& b) {
    return subtypeLess(a.getSubType(), b.getSubType());
  });
  outRecs = std::move(tmp);
  return !outRecs.empty();
} // IndexHistory::fetchTraditionalVolume
