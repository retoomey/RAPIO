#pragma once

#include "rIODataType.h"

#include "rHmrgProductInfo.h"
#include "rOS.h"
#include "rBinaryIO.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <zlib.h>

namespace rapio {
/**
 * Read HMRG binary files, an internal format we use in NSSL
 * Based on reader work done by others
 *
 * @author Jian Zhang
 * @author Carrie Langston
 * @author Robert Toomey
 */
class IOHmrg : public IODataType {
public:

  /** Maximum allowed binary payload size (2 GiB) to guard against corrupt headers */
  static constexpr size_t MAX_HMRG_PAYLOAD_BYTES = (size_t(2) << 30);

  /** Help for iohmrg module */
  virtual std::string
  getHelpString(const std::string& key) override;

  // Registering of classes ---------------------------------------------
  virtual void
  initialize() override;

  // READING ------------------------------------------------------------
  //

  /** Reader call back */
  virtual std::shared_ptr<DataType>
  createDataType(IOConfig& config) override;

  /** Read HMRG binary (gzipped or raw) from an in-memory buffer */
  virtual std::shared_ptr<DataType>
  createDataTypeFromBuffer(std::vector<char>& buffer) override;

  /** Read HMRG binary from an already-opened little-endian StreamBuffer */
  std::shared_ptr<DataType>
  createDataTypeFromStream(StreamBuffer& g, IOConfig& config, const std::string& sourceLabel);

  /** Convert scaled compressed int to float.  Grouping the uncompression logic here inline,
   * this 'should' optimize in compiler to inline. */
  static inline float
  fromHmrgValue(short int v, const int dataUnavailable, const int dataMissing,
    const float dataScale)
  {
    float out;

    ON_BIG_ENDIAN(OS::byteswap(v));
    if (v == dataMissing) {
      out = Constants::MissingData;
    } else if (v == dataUnavailable) {
      out = Constants::DataUnavailable;
    } else {
      out = static_cast<float>(v) / dataScale;
    }
    return out;
  }

  /** Convert float to scaled compressed int. */
  static inline short int
  toHmrgValue(float v, const int dataUnavailable, const int dataMissing,
    const float dataScale,
    SentinelDouble w2missing     = Constants::MissingData,
    SentinelDouble w2unavailable = Constants::DataUnavailable)
  {
    auto clampShort = [](long val) -> short int {
        constexpr long kMin = static_cast<long>(std::numeric_limits<short int>::min());
        constexpr long kMax = static_cast<long>(std::numeric_limits<short int>::max());

        return static_cast<short int>(std::clamp(val, kMin, kMax));
      };

    short int out;

    // Some netcdf products aren't formatted 100% correctly, so the hmrg
    // sends in the special values
    if ((v == w2unavailable) || (v == Constants::DataUnavailable)) {
      out = clampShort(dataUnavailable);
    } else if ((v == w2missing) || (v == Constants::MissingData) || (v == Constants::RangeFolded)) {
      out = clampShort(dataMissing);
    } else if (!std::isfinite(v)) {
      out = clampShort(dataMissing);
    } else {
      const double scaled = static_cast<double>(v) * static_cast<double>(dataScale);
      if (scaled >= static_cast<double>(std::numeric_limits<short int>::max())) {
        out = std::numeric_limits<short int>::max();
      } else if (scaled <= static_cast<double>(std::numeric_limits<short int>::min())) {
        out = std::numeric_limits<short int>::min();
      } else {
        out = static_cast<short int>(std::lround(scaled));
      }
    }
    ON_BIG_ENDIAN(OS::byteswap(out));
    return out;
  }

  /** Resolve the pre-scaled HMRG no-coverage integer sentinel for a product */
  static int
  resolveScaledNoCoverage(const std::string& hmrgVarName, const std::string& hmrgUnits, int dataScale,
    bool isPolar = false);

  /** What we consider a valid year in the MRMS binary file,
   * used for validation of datatype */
  static bool
  isMRMSValidYear(int year);

  /** Give back unique product info table entry based on fields */
  static std::optional<ProductInfo>
  getProductInfo(const std::string& varName, const std::string& units, bool isPolar = false);

  /** Give back product info table entry based on HMRG variable name */
  static std::optional<ProductInfo>
  getProductInfoByHmrgName(const std::string& hmrgVarName, const std::string& hmrgUnits = "",
    bool isPolar = false);

  /** Give back W2 info based on passed in HMRG */
  static bool
  HmrgToW2Name(const std::string& varName,
    std::string                 & outW2Name,
    const std::string           & varUnit = "",
    bool                        isPolar = false);

  /** Convert keys string to StreamBuffer pointer in generic parameter passing */
  static StreamBuffer *
  keyToStreamBuffer(IOConfig& keys);

  /** Convert StreamBuffer pointer to keys string in generic parameter passing */
  static void
  StreamBufferToKey(IOConfig& config, StreamBuffer * b);
  // WRITING ------------------------------------------------------------

  /** Encode this data type to path given format settings */
  virtual bool
  encodeDataType(std::shared_ptr<DataType> dt,
    IOConfig                               & config
  ) override;

  /** Encode this data type to an in-memory buffer (gzipped unless hmrg_uncompressed=true) */
  virtual size_t
  encodeDataTypeBuffer(std::shared_ptr<DataType> dt,
    std::vector<char>                            & buffer,
    IOConfig                                     & config) override;

  virtual
  ~IOHmrg();

  /** The database of product info for conversion stuff */
  static ProductInfoSet theProductInfos;

  /** The database of polar product info (W2POLAR_TO_MRMS_PRODUCTS.dat) */
  static ProductInfoSet thePolarProductInfos;
};
}
