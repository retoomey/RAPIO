/**
 * @file rIOMDM.h
 * @brief Dynamic RAPIO IODataType plugin for NEXRAD ORPG MDM (Model Data Message).
 *
 * Exposes the iomdm module to RAPIO's runtime plugin architecture, supporting
 * static file reading and in-memory buffer decoding.
 */

#pragma once

#include <rIODataType.h>

namespace rapio {

/**
 * @class IOMDM
 * @brief Main I/O DataType module handler for NEXRAD ORPG MDM files.
 */
class IOMDM : public IODataType {
public:
  /** @brief Default constructor. */
  IOMDM();

  /** @brief Virtual destructor. */
  virtual
  ~IOMDM();

  /**
   * @brief Returns dynamic help information for configuration keys.
   * @param key Option key.
   * @return Formatted documentation string.
   */
  virtual std::string
  getHelpString(const std::string& key) override;

  /**
   * @brief Initializes the module.
   */
  virtual void
  initialize() override;

  /**
   * @brief Creates DataType from MDM file URL specified in IOConfig.
   * @param config I/O configuration settings.
   * @return Shared pointer to DataType, or nullptr on failure.
   */
  virtual std::shared_ptr<DataType>
  createDataType(IOConfig& config) override;

  /**
   * @brief Creates DataType directly from an in-memory buffer.
   * @param buffer Byte buffer containing MDM data.
   * @return Shared pointer to DataType, or nullptr on failure.
   */
  virtual std::shared_ptr<DataType>
  createDataTypeFromBuffer(std::vector<char>& buffer) override;
};

} // namespace rapio
