#pragma once

#include <rEventTimer.h>
#include <rIOFakeDataGenerator.h>
#include <rIOIndex.h>
#include <rIndexType.h>
#include <rURL.h>

#include <memory>
#include <string>

namespace rapio {
/**
 * An index that generates fake records using an IOFakeDataGenerator instance
 * and the 'fake' IODataType builder. Supports deterministic archive emission
 * and EventTimer-driven realtime polling.
 *
 * @author Robert Toomey
 */
class FakeIndex : public IndexType {
public:

  /** Default constant for a fake index */
  static const std::string FAKEINDEX;

  FakeIndex() = default;

  virtual
  ~FakeIndex() override;

  /** Get help including registered fake data generators. */
  virtual std::string
  getHelpString(const std::string& fkey) override;

  /** Match fake:// URLs when protocol is omitted. */
  static bool
  canHandle(const URL& url, std::string& protocol, std::string& indexparams);

  // Factory methods ------------------------------------------

  virtual std::shared_ptr<IndexType>
  createIndexType(
    const std::string  & protocol,
    const std::string  & location,
    const TimeDuration & maximumHistory) override;

  static void
  introduceSelf();

  /** Params specify generator type and options (e.g. "radar/KTLX?vcp=212"). */
  FakeIndex(const std::string& params,
    const TimeDuration       & maximumHistory);

  // Index methods ------------------------------------------

  /** Handle realtime vs. archive mode generation. */
  virtual bool
  initialRead(bool realtime, bool archive) override;

  /** Stop realtime timer if active. */
  virtual void
  disconnect() override;

  // IOListener methods ---------------------------------------

  /** Realtime timer callback: emit the next step. */
  virtual bool
  handlePoll() override;

  /** Generate and emit all records for a single time step. */
  virtual bool
  generateRecord(const Time& time);

  /** Access the owned generator instance (may be null if spec was invalid). */
  std::shared_ptr<IOFakeDataGenerator>
  getGenerator() const
  {
    return myGenerator;
  }

private:

  /** Emit all records produced by myGenerator at myStepIndex/time. */
  bool
  emitStep(const Time& time);

  /** Raw generator specification passed via -i fake=<params>. */
  std::string myParams;

  /** Stateful generator instance owned by this FakeIndex. */
  std::shared_ptr<IOFakeDataGenerator> myGenerator;

  /** Registry token ("@<id>") embedded in emitted Records. */
  std::string myInstanceToken;

  /** Current step counter passed to IOFakeDataGenerator::generateRecords(). */
  size_t myStepIndex = 0;

  /** Most recently emitted simulated/realtime timestamp. */
  Time myCurrentTime;

  /** Whether realtime polling is active. */
  bool myRealtime = false;

  /** Realtime poll timer (null in pure archive mode). */
  std::shared_ptr<EventTimer> myTimer;
};
} // namespace rapio
