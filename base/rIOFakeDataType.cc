#include "rIOFakeDataType.h"

#include "rColorTerm.h"
#include "rError.h"
#include "rFactory.h"
#include "rIOConfig.h"
#include "rIOFakeDataGenerator.h"
#include "rGridGenerator.h"
#include "rRadarGenerator.h"

#include <atomic>
#include <map>
#include <mutex>

using namespace rapio;

namespace {
std::mutex&
registryMutex()
{
  static std::mutex mtx;

  return mtx;
}

std::map<std::string, std::weak_ptr<IOFakeDataGenerator> >&
instanceRegistry()
{
  static std::map<std::string, std::weak_ptr<IOFakeDataGenerator> > reg;

  return reg;
}

std::atomic<uint64_t> gNextInstanceId{ 1 };

void
pruneExpiredLocked(std::map<std::string, std::weak_ptr<IOFakeDataGenerator> >& reg)
{
  for (auto it = reg.begin(); it != reg.end();) {
    if (it->second.expired()) {
      it = reg.erase(it);
    } else {
      ++it;
    }
  }
}
} // namespace

std::string
IOFakeDataType::getHelpString(const std::string& /*key*/)
{
  return "Fake DataType builder (used by fake index or direct fake reads; read-only).";
}

void
IOFakeDataType::ensureInitialized()
{
  static std::once_flag initFlag;

  std::call_once(initFlag, []() {
    RadarGenerator::introduceSelf();
    GridGenerator::introduceSelf();
  });
}

void
IOFakeDataType::initialize()
{
  ensureInitialized();
}

std::string
IOFakeDataType::introduceHelp()
{
  ensureInitialized();
  std::string help;

  help += "Format: fake=<generator>[/<target>][?key=val&...]\n";
  help +=
    "Common options: start=<time|now>, end=<time>, count=<N>, dt=<sec>, poll_ms=<ms>, seed=<N>, products=<list>\n";
  help += ColorTerm::blue() + "Registered generators:" + ColorTerm::reset() + "\n";

  const auto all = Factory<IOFakeDataGenerator>::getAll();

  for (const auto& [name, proto] : all) {
    help += "  " + ColorTerm::red() + name + ColorTerm::reset() + " : " + proto->getHelpString() + "\n";
  }
  return help;
}

std::shared_ptr<IOFakeDataGenerator>
IOFakeDataType::createGenerator(const std::string& rawSpec)
{
  ensureInitialized();

  FakeSpec spec;

  if (!IOFakeDataGenerator::parseSpec(rawSpec, spec)) {
    fLogSevere("Invalid fake generator spec: '{}'", rawSpec);
    return nullptr;
  }

  auto proto = Factory<IOFakeDataGenerator>::get(spec.generatorName);

  if (!proto) {
    fLogSevere("IOFakeDataType could not find generator plugin: '{}' (from '{}')",
      spec.generatorName, rawSpec);
    return nullptr;
  }

  return proto->create(spec);
}

std::string
IOFakeDataType::registerInstance(std::shared_ptr<IOFakeDataGenerator> instance)
{
  if (!instance) {
    return "";
  }
  const uint64_t id       = gNextInstanceId.fetch_add(1, std::memory_order_relaxed);
  const std::string token = "@" + std::to_string(id);

  std::lock_guard<std::mutex> lock(registryMutex());
  auto& reg = instanceRegistry();

  pruneExpiredLocked(reg);
  reg[token] = instance;
  return token;
}

void
IOFakeDataType::unregisterInstance(const std::string& token)
{
  if (token.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(registryMutex());
  auto& reg = instanceRegistry();

  reg.erase(token);
  pruneExpiredLocked(reg);
}

std::shared_ptr<IOFakeDataGenerator>
IOFakeDataType::findInstance(const std::string& token)
{
  if (token.empty()) {
    return nullptr;
  }
  std::lock_guard<std::mutex> lock(registryMutex());
  auto& reg = instanceRegistry();
  auto it   = reg.find(token);

  if (it == reg.end()) {
    return nullptr;
  }
  auto sp = it->second.lock();

  if (!sp) {
    reg.erase(it);
  }
  return sp;
}

std::shared_ptr<DataType>
IOFakeDataType::createDataType(IOConfig& config)
{
  ensureInitialized();

  auto * r = Record::getCreatingRecord();

  if (r != nullptr) {
    const auto& params = r->getParams();
    if (params.size() < 2) {
      fLogSevere("Record missing parameters to determine fake generator plugin.");
      return nullptr;
    }

    const std::string& tokenOrSpec = params[1];
    std::shared_ptr<IOFakeDataGenerator> inst;
    if (!tokenOrSpec.empty() && (tokenOrSpec.front() == '@')) {
      inst = findInstance(tokenOrSpec);
      if (!inst) {
        fLogSevere("Fake generator instance '{}' is no longer active.", tokenOrSpec);
        return nullptr;
      }
    } else {
      inst = createGenerator(tokenOrSpec);
      if (!inst) {
        return nullptr;
      }
    }

    return inst->createDataType(*r);
  }

  // Direct non-Record read: e.g. IODataType::read("radar/KTLX?...", "fake")
  std::string rawSpec = config.getParams();

  if (rawSpec.empty()) {
    rawSpec = config.get("filename");
  }
  if (rawSpec.empty()) {
    rawSpec = config.get("url");
  }
  if (rawSpec.empty()) {
    fLogSevere("No creating record or generator spec available for fake data read.");
    return nullptr;
  }

  auto inst = createGenerator(rawSpec);

  if (!inst) {
    return nullptr;
  }

  const auto recs = inst->generateRecords(0, inst->getStartTime(), rawSpec);

  if (recs.empty()) {
    return nullptr;
  }
  return inst->createDataType(recs.front());
} // IOFakeDataType::createDataType

bool
IOFakeDataType::encodeDataType(std::shared_ptr<DataType>, IOConfig&)
{
  fLogSevere("Unable to write fake data directly.");
  return false;
}
