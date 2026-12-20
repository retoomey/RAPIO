#pragma once

#include <rIODataType.h>
#include <rIOFakeDataGenerator.h>

#include <memory>
#include <string>

namespace rapio {
/** Create fake DataTypes from records created by FakeIndex or direct reads.
 *
 * @author Robert Toomey
 * @ingroup rapio_io
 * @brief Create fake DataType from Record made by FakeIndex
 */
class IOFakeDataType : public IODataType {
public:

  /** Help for XML */
  virtual std::string
  getHelpString(const std::string& key) override;

  /** Register built-in fake data generators. */
  virtual void
  initialize() override;

  /** Ensure built-in fake data generators are registered. */
  static void
  ensureInitialized();

  /** Build formatted help listing all registered fake data generators. */
  static std::string
  introduceHelp();

  // READING ------------------------------------------------------------

  /** Reader call back */
  virtual std::shared_ptr<DataType>
  createDataType(IOConfig& config) override;

  // WRITING ------------------------------------------------------------

  /** Encode this data type to path given format settings */
  virtual bool
  encodeDataType(std::shared_ptr<DataType> dt,
    IOConfig                               & config
  ) override;

  // GENERATOR FACTORY & INSTANCE REGISTRY ------------------------------

  /** Parse rawSpec and return a fresh stateful generator instance, or nullptr on error. */
  static std::shared_ptr<IOFakeDataGenerator>
  createGenerator(const std::string& rawSpec);

  /** Register a live generator instance and return its "@<id>" lookup token. */
  static std::string
  registerInstance(std::shared_ptr<IOFakeDataGenerator> instance);

  /** Remove a previously registered instance token. */
  static void
  unregisterInstance(const std::string& token);

  /** Look up a live generator instance by its "@<id>" token. */
  static std::shared_ptr<IOFakeDataGenerator>
  findInstance(const std::string& token);
};
} // namespace rapio
