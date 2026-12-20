#pragma once

#include <rIODataType.h>
#include <rRecord.h>
#include <rTime.h>
#include <rTimeDuration.h>
#include <rURL.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rapio {
/** Parsed specification for a fake data generator.
 *
 * Accepts:
 *   radar/KTLX?vcp=212&bw=1.0
 *   radar:KTLX
 *   radar:KTLX?elevs=0.5,1.5
 *   fake://radar/KTLX?volumes=2
 *   grid?nw=37,-100&se=33,-95&res=0.05
 */
struct FakeSpec {
  std::string generatorName; ///< Lowercase generator key (e.g. "radar", "grid")
  std::string target;        ///< Optional path target after generator name (e.g. "KTLX")
  URL         url;           ///< Normalized URL ("/<path>?<query>#<frag>") for query access
  std::string rawSpec;       ///< Original spec string passed by caller
};

/** Base class and factory interface for synthetic data generators.
 *
 * Registered instances act as stateless prototypes in
 * Factory<IOFakeDataGenerator>. Calling create(const FakeSpec&) returns a
 * fresh, stateful instance owned by a FakeIndex (or caller).
 *
 * @ingroup rapio_io
 */
class IOFakeDataGenerator {
public:
  virtual
  ~IOFakeDataGenerator() = default;

  /** Parse a raw generator specification into a FakeSpec.
   * Returns false if the spec has no generator name. */
  static bool
  parseSpec(std::string_view rawSpec, FakeSpec& out);

  /** Human-readable help describing this generator and its URL options. */
  virtual std::string
  getHelpString() const
  {
    return "";
  }

  /** Factory method: parse spec options and return a fresh stateful instance.
   * Returns nullptr on invalid options. */
  virtual std::shared_ptr<IOFakeDataGenerator>
  create(const FakeSpec& spec) const = 0;

  // ------------------------------------------------------------------
  // Schedule & pacing (overridable by subclasses)

  /** Archive start time (or explicit start time when start= was provided). */
  virtual Time
  getStartTime() const
  {
    return myStartTime;
  }

  /** True if start= was explicitly provided in the spec. */
  virtual bool
  hasExplicitStartTime() const
  {
    return myHasStartTime;
  }

  /** Simulated time step between consecutive generateRecords() calls. */
  virtual TimeDuration
  getStepInterval() const
  {
    return myStepInterval;
  }

  /** Wall-clock timer interval for realtime mode (defaults to step interval). */
  virtual TimeDuration
  getPollInterval() const
  {
    return myHasPollInterval ? myPollInterval : myStepInterval;
  }

  /** True while archive generation should emit stepIndex at nextTime. */
  virtual bool
  hasMoreArchive(size_t stepIndex, const Time& nextTime) const;

  // ------------------------------------------------------------------
  // Generation & materialization

  /** Emit 0..N Records for a single stepIndex/time. */
  virtual std::vector<Record>
  generateRecords(size_t stepIndex, const Time& time, const std::string& instanceToken) = 0;

  /** Materialize the DataType payload for a Record emitted by this generator. */
  virtual std::shared_ptr<DataType>
  createDataType(const Record& rec) const = 0;

  // ------------------------------------------------------------------
  // Shared query / payload parsing helpers

  static bool
  getQueryString(const URL& url, std::string_view key, std::string& out);

  static bool
  getQueryDouble(const URL& url, std::string_view key, double& out);

  static bool
  getQueryInt(const URL& url, std::string_view key, int& out);

  static bool
  getQuerySizeT(const URL& url, std::string_view key, size_t& out);

  static bool
  getQueryBool(const URL& url, std::string_view key, bool& out);

  static bool
  parseTimestamp(std::string_view text, Time& out);

  static std::vector<std::string>
  parseCommaList(std::string_view text);

  /** Parse semicolon-delimited "key=val;key2=val2" payload metadata from Record params. */
  static std::map<std::string, std::string>
  parsePayload(std::string_view payload);

  /** Construct a standard fake Record with sourceName populated. */
  static Record
  makeFakeRecord(
    const std::string& instanceToken,
    const std::string& payloadSpec,
    const Time       & time,
    std::string_view dataType,
    std::string_view subType,
    std::string_view sourceName = "");

  /** Copy common schedule fields into another generator instance (helper). */
  uint32_t
  getSeed() const
  {
    return mySeed;
  }

  const std::vector<std::string>&
  getProducts() const
  {
    return myProducts;
  }

protected:
  /** Parse common URL parameters: start, end, count, dt, poll_ms, seed, products. */
  bool
  parseCommonOptions(const FakeSpec& spec);

  /** Set default start/step/count/seed/products values before parsing. */
  Time myStartTime{ 2026, 2, 24, 21, 0, 0, 0.0 };
  bool myHasStartTime = false;
  Time myEndTime;
  bool myHasEndTime = false;
  size_t myCount    = 14;
  bool myHasCount   = false;
  TimeDuration myStepInterval = TimeDuration::Seconds(21);
  bool myHasStepInterval      = false;
  TimeDuration myPollInterval = TimeDuration::Seconds(21);
  bool myHasPollInterval      = false;
  uint32_t mySeed = 42;
  std::vector<std::string> myProducts;
};
} // namespace rapio
