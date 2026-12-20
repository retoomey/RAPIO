#include "rFakeIndex.h"

#include "rError.h"
#include "rEventLoop.h"
#include "rIOFakeDataType.h"
#include "rStrings.h"

#include <algorithm>
#include <mutex>

using namespace rapio;

namespace {
class FakeIndexTimer : public EventTimer {
public:
  FakeIndexTimer(size_t delayMs, const std::string& name, FakeIndex * owner)
    : EventTimer(delayMs, name), myOwner(owner)
  { }

  void
  detach()
  {
    std::lock_guard<std::mutex> lock(myMutex);

    myOwner = nullptr;
  }

  virtual void
  action() override
  {
    FakeIndex * owner = nullptr;

    {
      std::lock_guard<std::mutex> lock(myMutex);
      owner = myOwner;
    }
    if (owner != nullptr) {
      owner->handlePoll();
    }
  }

private:
  std::mutex myMutex;
  FakeIndex * myOwner;
};
} // namespace

/** Default constant for a fake index */
const std::string FakeIndex::FAKEINDEX = "fake";

void
FakeIndex::introduceSelf()
{
  std::shared_ptr<IndexType> newOne = std::make_shared<FakeIndex>();

  IOIndex::introduce(FAKEINDEX, newOne);
}

FakeIndex::FakeIndex(const std::string & params,
  const TimeDuration                   & maximumHistory) :
  IndexType(maximumHistory),
  myParams(params)
{
  myGenerator = IOFakeDataType::createGenerator(myParams);
  if (myGenerator) {
    myInstanceToken = IOFakeDataType::registerInstance(myGenerator);
  }
}

FakeIndex::~FakeIndex()
{
  disconnect();
  if (!myInstanceToken.empty()) {
    IOFakeDataType::unregisterInstance(myInstanceToken);
    myInstanceToken.clear();
  }
}

void
FakeIndex::disconnect()
{
  if (myTimer) {
    auto fakeTimer = std::dynamic_pointer_cast<FakeIndexTimer>(myTimer);
    if (fakeTimer) {
      fakeTimer->detach();
    }
    myTimer->stop();
    myTimer.reset();
  }
  myRealtime = false;
}

std::string
FakeIndex::getHelpString(const std::string& /*fkey*/)
{
  return "Fake data generator index for testing and synthetic datasets.\n"
         + IOFakeDataType::introduceHelp();
}

bool
FakeIndex::canHandle(const URL&, std::string& protocol, std::string& indexparams)
{
  if (protocol.empty() && Strings::beginsWith(indexparams, "fake://")) {
    protocol = FAKEINDEX;
    return true;
  }
  return false;
}

bool
FakeIndex::initialRead(bool realtime, bool archive)
{
  if (!myGenerator) {
    fLogSevere("FakeIndex cannot initialize: invalid generator spec '{}'", myParams);
    return false;
  }

  disconnect();
  myRealtime  = realtime;
  myStepIndex = 0;

  if (archive) {
    fLogInfo("FakeIndex archive mode generating from '{}'", myParams);
    Time t = myGenerator->getStartTime();
    const TimeDuration dt = myGenerator->getStepInterval();
    while (myGenerator->hasMoreArchive(myStepIndex, t)) {
      emitStep(t);
      myCurrentTime = t;
      ++myStepIndex;
      t += dt;
    }
  }

  if (realtime) {
    if (!archive) {
      const Time firstTime = myGenerator->hasExplicitStartTime() ?
        myGenerator->getStartTime() :
        Time::ClockTime();
      emitStep(firstTime);
      myCurrentTime = firstTime;
      ++myStepIndex;
    }

    const size_t pollMs = std::max<size_t>(
      10,
      static_cast<size_t>(myGenerator->getPollInterval().milliseconds() + 0.5));
    myTimer = std::make_shared<FakeIndexTimer>(pollMs, "FakeIndex:" + myParams, this);
    EventLoop::addEventHandler(myTimer);
  }

  return true;
} // FakeIndex::initialRead

bool
FakeIndex::handlePoll()
{
  if (!myGenerator) {
    return false;
  }
  const Time now = Time::ClockTime();

  emitStep(now);
  myCurrentTime = now;
  ++myStepIndex;
  return true;
}

bool
FakeIndex::generateRecord(const Time& time)
{
  if (!myGenerator) {
    return false;
  }
  const bool ok = emitStep(time);

  myCurrentTime = time;
  ++myStepIndex;
  return ok;
}

bool
FakeIndex::emitStep(const Time& time)
{
  auto records = myGenerator->generateRecords(myStepIndex, time, myInstanceToken);

  for (auto& rec : records) {
    rec.setIndexNumber(getIndexLabel());
    emitRecord(rec);
  }
  return true;
}

std::shared_ptr<IndexType>
FakeIndex::createIndexType(
  const std::string  & /*protocol*/,
  const std::string  & indexparams,
  const TimeDuration & maximumHistory)
{
  return std::make_shared<FakeIndex>(indexparams, maximumHistory);
}
