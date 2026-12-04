#pragma once

#include <rIndexType.h>
#include <rRecord.h>
#include <rTime.h>
#include <rTimeDuration.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rapio {
/**
 * @brief Navigation directions within an IndexHistory.
 */
enum class NavDirection {
  PrevTime,
  NextTime,
  LatestTime,
  PrevSubType,
  NextSubType,
  BaseSubType
};

/**
 * @brief Per-product catalog of records grouped by subtype and sorted in time.
 */
struct ProductHistory {
  std::string                                 productName;
  std::vector<std::string>                    subtypes;  ///< Sorted ascending (numeric when possible)
  std::map<std::string, std::vector<Record> > bySubtype; ///< Chronologically sorted per subtype
  Time                                        latestTime;
  std::string                                 latestSubtype;
};

/**
 * @class IndexHistory
 * @ingroup rapio_data
 * @brief Stores an entire searchable history of Records from a connected IndexType source.
 *
 * Replaces legacy WDSS-II code::Index / code::InMemoryIndex metadata storage for
 * interactive displays and time-navigating tools. Connects to any IOIndex protocol
 * (XMLIndex, FMLIndex, WebIndex, FileIndex, StreamIndex, RedisIndex, FakeIndex),
 * receives records via callback, enforces optional history-window age-off, and
 * supports time, subtype, and virtual/traditional volume queries.
 *
 * @note Single-threaded: callers and EventLoop::poll() are expected to run on
 * the same thread without concurrent mutation.
 */
class IndexHistory {
public:
  explicit
  IndexHistory(std::string_view name = "");
  ~IndexHistory();

  IndexHistory(const IndexHistory&) = delete;
  IndexHistory&
  operator = (const IndexHistory&) = delete;
  IndexHistory(IndexHistory&&) noexcept;
  IndexHistory&
  operator = (IndexHistory&&) noexcept;

  // -------------------------------------------------------------------------
  // Source lifecycle

  /** Connect to an index URL or protocol=location string. */
  bool
  connect(
    const std::string & urlOrSpec,
    const TimeDuration& maxHistory = TimeDuration(),
    bool              realtime = true,
    bool              archive  = true);

  /** Disconnect active index/watchers and clear stored records. */
  void
  disconnect();

  /** Reconnect using the previously configured URL and history window. */
  bool
  reconnect();

  /** Update the maximum history duration. Ages off or reconnects as needed. */
  bool
  setMaxHistory(const TimeDuration& maxHistory);

  // -------------------------------------------------------------------------
  // Record ingestion & maintenance

  /** Insert or update a record in chronological order and enforce age-off. */
  void
  addRecord(const Record& rec);

  /** Remove all records strictly older than cutoff. */
  void
  ageOff(const Time& cutoff);

  /** Clear all stored records without disconnecting. */
  void
  clear();

  // -------------------------------------------------------------------------
  // Metadata & status accessors

  void
  setName(std::string_view name)
  {
    myName = name;
    if (myIndex) {
      myIndex->setName(myName);
    }
  }

  const std::string&
  getName() const { return myName; }

  const std::string&
  getURL() const { return myURL; }

  const TimeDuration&
  getMaxHistory() const { return myMaxHistory; }

  bool
  isConnected() const { return myConnected; }

  const std::string&
  getStatusText() const { return myStatusText; }

  std::shared_ptr<IndexType>
  getIndex() const { return myIndex; }

  uint64_t
  getRevision() const { return myRevision; }

  size_t
  getTotalRecords() const { return myTotalRecords; }

  Time
  getLatestTime() const { return myLatestTime; }

  TimeDuration
  getHistoricalRange() const;

  const std::map<std::string, ProductHistory>&
  getProducts() const { return myProducts; }

  std::vector<std::string>
  getProductNames() const;

  std::vector<std::string>
  getSubtypes(const std::string& product) const;

  std::vector<Record>
  getRecords(const std::string& product, const std::string& subtype) const;

  size_t
  getAllRecords(std::vector<Record>& out) const;

  // -------------------------------------------------------------------------
  // Navigation & volume queries

  /** Find initial/latest record for a product (preferring preferredSubtype if present). */
  bool
  findInitialRecord(
    const std::string& product,
    const std::string& preferredSubtype,
    Record           & out) const;

  /** Find record matching a timestamp string (accepts full or prefix without .ms). */
  bool
  findRecordByTimeStr(
    const std::string& product,
    const std::string& subtype,
    const std::string& timeStr,
    Record           & out) const;

  /** Find the most recent record with time <= atTime. */
  bool
  findMostCurrentRecordAt(
    const std::string& product,
    const std::string& subtype,
    const Time       & atTime,
    Record           & out) const;

  /** Find the record closest in time to atTime within maxWindowSec. */
  bool
  findClosestRecord(
    const std::string& product,
    const std::string& subtype,
    const Time       & atTime,
    double           maxWindowSec,
    Record           & out) const;

  /** Step from a reference record in time or subtype. */
  bool
  getNextRecord(
    const Record & fromRec,
    NavDirection dir,
    Record       & out) const;

  /** Collect a virtual volume (latest tilts <= refRec across wrap boundary). */
  bool
  fetchVirtualVolume(
    const Record       & refRec,
    std::vector<Record>& outRecs,
    Time *             outCutoffTime = nullptr) const;

  /** Collect a traditional volume (contiguous monotonic sweep around refRec). */
  bool
  fetchTraditionalVolume(
    const Record       & refRec,
    std::vector<Record>& outRecs) const;

  /** Compare two subtype strings (numeric when both parse as numbers, else lexicographic). */
  static int
  compareSubtypes(const std::string& a, const std::string& b);

private:
  void
  updateStatusText();

  void
  recomputeProductLatest(ProductHistory& prod);

  void
  recomputeGlobalLatest();

  std::string myName;
  std::string myURL;
  TimeDuration myMaxHistory;
  bool myRealtime  = true;
  bool myArchive   = true;
  bool myConnected = false;
  std::string myStatusText;

  std::shared_ptr<IndexType> myIndex;
  std::map<std::string, ProductHistory> myProducts;
  Time myLatestTime;
  size_t myTotalRecords = 0;
  uint64_t myRevision   = 0;
  bool myInInitialRead  = false;
};
} // namespace rapio
