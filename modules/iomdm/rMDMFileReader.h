/**
 * @file rMDMFileReader.h
 * @brief Static file and in-memory buffer reader for NEXRAD ORPG MDM files.
 *
 * Reads MDM files via IOURL::read() or raw std::vector<char> buffers, decodes
 * the ORPG Message 29 / RPGP_ext_data_t payload via MDMDecoder, and packages
 * 2D/3D model fields into RAPIO DataGrid objects inside a MultiDataType.
 */

#pragma once

#include "rMDMDecoder.h"
#include <rDataType.h>
#include <rIOConfig.h>
#include <memory>
#include <string>
#include <vector>

namespace rapio {

/**
 * @class MDMFileReader
 * @brief Handles static reading of NEXRAD ORPG MDM files from disk or memory buffers.
 */
class MDMFileReader {
public:
  MDMFileReader()  = default;
  ~MDMFileReader() = default;

  /**
   * @brief Reads an MDM file via IOURL::read().
   * @param filename Path or URL to the MDM file.
   * @param config RAPIO IOConfig configuration.
   * @return Shared pointer to DataType (MultiDataType of DataGrids, simplified), or nullptr on failure.
   */
  std::shared_ptr<DataType>
  readFile(const std::string& filename, IOConfig& config);

  /**
   * @brief Reads an MDM payload from an in-memory byte buffer.
   * @param buffer Raw byte buffer containing MDM data.
   * @param config RAPIO IOConfig configuration.
   * @param siteIdHint Optional fallback site ID (e.g., extracted from filename).
   * @return Shared pointer to DataType (MultiDataType of DataGrids, simplified), or nullptr on failure.
   */
  std::shared_ptr<DataType>
  readFromBuffer(
    const std::vector<char>& buffer,
    IOConfig               & config,
    const std::string      & siteIdHint = "");
};

} // namespace rapio
