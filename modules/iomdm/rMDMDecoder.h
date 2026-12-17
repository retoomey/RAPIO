/**
 * @file rMDMDecoder.h
 * @brief Low-level binary decoder for NEXRAD ORPG Model Data Message (MDM) files.
 *
 * Decodes LDM-framed / BZIP2-compressed ORPG Message 29 (RPGP_ext_data_t) payloads
 * encoded in RFC 4506 XDR into structured metadata and 2D/3D gridded variables.
 */

#pragma once

#include <rTime.h>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rapio {

/**
 * @struct MDMParameter
 * @brief Key/attribute parameter entry from RPGP_parameter_t.
 */
struct MDMParameter {
  std::string id;
  std::string rawAttrs;
  std::string name;
  std::string units;
  std::string type;
  std::string value;
};

/**
 * @struct MDMHeader
 * @brief Decoded MDM product header and projection/grid metadata.
 */
struct MDMHeader {
  std::string siteId;
  std::string productName;
  std::string productDescription;
  int32_t     productId   = 0;
  int32_t     productType = 0;
  uint32_t    genTime     = 0;
  Time        validTime;

  std::string modelName;
  std::string modelRunDate;
  std::string modelRunTime;
  std::string validDate;
  std::string validTimeStr;
  int         forecastHour = 0;

  std::string projection;
  std::string coordSystem;
  size_t      numX          = 0;
  size_t      numY          = 0;
  double      latLowerLeft  = 0.0;
  double      lonLowerLeft  = 0.0;
  double      latUpperRight = 0.0;
  double      lonUpperRight = 0.0;
  double      latTangent    = 0.0;
  double      lonTangent    = 0.0;

  std::vector<float>                  pressureLevels;
  std::map<std::string, MDMParameter> parameters;
};

/**
 * @struct MDMGridComponent
 * @brief Single decoded RPGP_grid_t slice (one 2D level of one variable).
 */
struct MDMGridComponent {
  std::string         rawName;
  std::string         canonicalName;
  std::string         units;
  std::string         dataType;
  bool                isSurface  = false;
  std::string         levelName;
  std::string         levelUnits;
  float               levelValue = 0.0f;
  std::vector<size_t> dims;
  uint32_t            gridType   = 0;
  std::vector<float>  values;
};

/**
 * @struct MDMVariable3D
 * @brief Aggregated 3D variable stacked across pressure levels [level][y][x].
 */
struct MDMVariable3D {
  std::string        name;
  std::string        rawName;
  std::string        units;
  size_t             numY = 0;
  size_t             numX = 0;
  std::vector<float> pressureLevels;
  std::vector<float> values;
};

/**
 * @struct MDMVariable2D
 * @brief Single 2D surface/level variable [y][x].
 */
struct MDMVariable2D {
  std::string        name;
  std::string        rawName;
  std::string        units;
  std::string        levelName;
  float              levelValue = 0.0f;
  size_t             numY       = 0;
  size_t             numX       = 0;
  std::vector<float> values;
};

/**
 * @class MDMDecoder
 * @brief Decodes NEXRAD ORPG MDM (Message 29 / RPGP_ext_data_t) binary payloads.
 */
class MDMDecoder {
public:
  MDMDecoder()  = default;
  ~MDMDecoder() = default;

  /** @brief Clear all decoded state and error message. */
  void
  reset();

  /** @brief Set optional fallback radar site ID (e.g., from IOConfig or filename). */
  void
  setSiteIdHint(const std::string& siteId);

  /** @brief Decode raw MDM bytes from a pointer/length pair. */
  bool
  decode(const char * data, size_t len);

  /** @brief Decode raw MDM bytes from a vector buffer. */
  bool
  decode(const std::vector<char>& buffer);

  const MDMHeader&
  getHeader() const { return myHeader; }

  const std::vector<MDMGridComponent>&
  getComponents() const { return myComponents; }

  const std::vector<MDMVariable3D>&
  getVariables3D() const { return myVariables3D; }

  const std::vector<MDMVariable2D>&
  getVariables2D() const { return myVariables2D; }

  const std::string&
  getLastError() const { return myLastError; }

  /** @brief Parse semicolon-separated ORPG attribute string ("key=val;..."). */
  static std::map<std::string, std::string>
  parseAttributeString(const std::string& attrs);

  /** @brief Map ORPG raw variable name to canonical RAPIO field name. */
  static std::string
  canonicalVariableName(const std::string& rawName, bool isSurface);

  /** @brief Extract 4-character ICAO site ID prefix from an MDM filename if present. */
  static std::string
  extractSiteIdFromFilename(const std::string& path);

private:
  bool
  deframeAndDecompressOuter(const std::vector<char>& rawBuf, std::vector<char>& outerBuf);

  bool
  unwrapAndDecompressMessage29(const std::vector<char>& outerBuf, std::vector<char>& innerBuf);

  bool
  parseXDRProduct(std::vector<char>&& innerBuf);

  void
  applyProductParameters();

  void
  groupVariables();

  std::string                   mySiteIdHint;
  MDMHeader                     myHeader;
  std::vector<MDMGridComponent> myComponents;
  std::vector<MDMVariable3D>    myVariables3D;
  std::vector<MDMVariable2D>    myVariables2D;
  std::string                   myLastError;
};

} // namespace rapio
