#include "rIOHmrg.h"

#include "rOS.h"

#include "rHmrgProductInfo.h"

// Hand off classes to try to organize code a bit more
#include "rHmrgRadialSet.h"
#include "rHmrgLatLonGrids.h"

#include "rRadialSet.h"
#include "rLatLonGrid.h"
#include "rLatLonHeightGrid.h"
#include "rBinaryIO.h"

#include <cmath>
#include <cstdint>
#include <limits>

using namespace rapio;

ProductInfoSet IOHmrg::theProductInfos;

// Library dynamic link to create this factory
extern "C"
{
void *
createRAPIOIO(void)
{
  auto * z = new IOHmrg();

  z->initialize();
  return reinterpret_cast<void *>(z);
}
}

std::string
IOHmrg::getHelpString(const std::string&)
{
  std::string help;

  help += "builder that reads/writes HMET hmrg binary files.";
  return help;
}

void
IOHmrg::initialize()
{
  theProductInfos.readConfigFile();
  // theProductInfos.dump();

  // Add the default classes we handle...
  HmrgRadialSet::introduceSelf(this);
  HmrgLatLonGrids::introduceSelf(this);
}

IOHmrg::~IOHmrg()
{ }

ProductInfo *
IOHmrg::getProductInfo(const std::string& varName, const std::string& units)
{
  return theProductInfos.getProductInfo(varName, units);
}

ProductInfo *
IOHmrg::getProductInfoByHmrgName(const std::string& hmrgVarName, const std::string& hmrgUnits)
{
  return theProductInfos.getProductInfoByHmrgName(hmrgVarName, hmrgUnits);
}

int
IOHmrg::resolveScaledNoCoverage(const std::string& hmrgVarName, const std::string& hmrgUnits, int dataScale)
{
  float ncVal      = -999.0f;
  ProductInfo * pi = getProductInfoByHmrgName(hmrgVarName, hmrgUnits);

  if (pi != nullptr) {
    if (pi->varNoCoverage != ProductInfo::UNDEFINED) {
      ncVal = pi->varNoCoverage;
    } else {
      // Product explicitly specifies "none" for no-coverage in table; return an out-of-short sentinel
      return std::numeric_limits<int>::min();
    }
  }

  // Standard MRMS convention stores varNoCoverage unscaled (e.g., -999 -> -9990 at scale 10);
  // guard against overflow if a high-scale product (e.g., scale 100/1000) exceeds int16_t range.
  const double scaled = static_cast<double>(ncVal) * static_cast<double>(dataScale);

  if ((scaled >= static_cast<double>(std::numeric_limits<short int>::min())) &&
    (scaled <= static_cast<double>(std::numeric_limits<short int>::max())))
  {
    return static_cast<int>(std::lround(scaled));
  }
  return -9990;
}

bool
IOHmrg::HmrgToW2Name(const std::string& varName,
  std::string                         & outW2Name)
{
  return theProductInfos.HmrgToW2Name(varName, outW2Name);
}

bool
IOHmrg::isMRMSValidYear(int year)
{
  return (!((year < 1900) || (year > 2500)));
}

std::shared_ptr<DataType>
IOHmrg::createDataType(IOConfig& config)
{
  URL url(config.getParamURL());

  std::shared_ptr<DataType> datatype = nullptr;
  gzFile fp = nullptr;

  errno = 0;
  try{
    // FIXME: add a url to local temp file function to RAPIO.  We use URL's which can be remote.
    const std::string target = url.isLocal() ? url.getPath() : url.toString();
    fp = gzopen(target.c_str(), "rb");
    if (fp == nullptr) {
      fLogSevere("HMRG reader couldn't open local file at {}, errno is {}", target, errno);
      return nullptr;
    }
    // --------------------------------------------------------------------------
    // Guessing the binary format based on the first four characters, which is either
    // a Radar name, or a Year in little endian.  Some fuzzy logic here
    // We check names match letters and numbers, and year matches reasonably around
    // data expected.
    unsigned char v[4] = { 0, 0, 0, 0 };
    const int nread    = gzread(fp, v, 4);
    if (nread != 4) {
      fLogSevere("HMRG reader: truncated or unreadable 4-byte header in {}", target);
      gzclose(fp);
      return nullptr;
    }

    bool validASCII = true;
    for (size_t i = 0; i < 4; i++) {
      const int c = v[i];
      if ((c >= 65) && (c <= 90)) { continue; }  // A-Z
      if ((c >= 97) && (c <= 122)) { continue; } // a-z
      if ((c >= 48) && (c <= 57)) { continue; }  // 0-9
      validASCII = false;
      break;
    }
    const uint32_t firstYearU =
      static_cast<uint32_t>(v[0])
      | (static_cast<uint32_t>(v[1]) << 8)
      | (static_cast<uint32_t>(v[2]) << 16)
      | (static_cast<uint32_t>(v[3]) << 24); // always decoded as little-endian
    const int firstYear  = static_cast<int>(firstYearU);
    const bool validYear = isMRMSValidYear(firstYear);

    // --------------------------------------------------------------------------
    // Factory
    GzipFileStreamBuffer g(fp);
    g.setDataLittleEndian();
    StreamBufferToKey(config, &g);

    if (validASCII) {
      fLogInfo("HMRG reader: {} (Guess: MRMS Polar Binary)", url.toString());
      std::shared_ptr<IOSpecializer> fmt = IOHmrg::getIOSpecializer("RadialSet");

      if (fmt != nullptr) {
        std::string radarName(reinterpret_cast<const char *>(v), 4);
        config.set("RadarName", radarName);
        datatype = fmt->read(config);
      }
    } else if (validYear) {
      fLogInfo("HMRG reader: {} (Guess: MRMS Gridded Binary)", url.toString());
      std::shared_ptr<IOSpecializer> fmt = IOHmrg::getIOSpecializer("LatLonGrid");

      if (fmt != nullptr) {
        config.set("DataYear", std::to_string(firstYear));
        datatype = fmt->read(config);
      }
    } else {
      fLogSevere("HMRG Reader: Unrecognizable radar name or valid year, can't process {}", url.toString());
    }
    StreamBufferToKey(config, nullptr);
  } catch (const ErrnoException& ex) {
    StreamBufferToKey(config, nullptr);
    fLogSevere("HMRG Errno: {} {}", ex.getErrnoVal(), ex.getErrnoStr());
    datatype = nullptr;
  } catch (const std::exception& ex) {
    StreamBufferToKey(config, nullptr);
    fLogSevere("HMRG read error on {}: {}", url.toString(), ex.what());
    datatype = nullptr;
  }
  if (fp != nullptr) {
    gzclose(fp);
  }
  return datatype;
} // IOHmrg::createDataType

bool
IOHmrg::encodeDataType(std::shared_ptr<DataType> dt,
  IOConfig                                       & config
)
{
  if (dt == nullptr) {
    return false;
  }

  // ----------------------------------------------------------
  // Get specializer for the data type
  const std::string type = dt->getDataType();

  std::shared_ptr<IOSpecializer> fmt = IOHmrg::getIOSpecializer(type);

  if (fmt == nullptr) {
    fLogSevere("Can't create a writer for datatype {}", type);
    return false;
  }

  // ----------------------------------------------------------
  // Get the filename we should write to
  std::string filename;

  if (!resolveFileName(config, "hmrg.gz", "hmrg-", filename)) {
    return false;
  }

  // ----------------------------------------------------------
  // Write Hmrg
  bool successful = false;
  gzFile fp       = nullptr;

  errno = 0;
  try{
    // FIXME: Do we want to gzopen/write everything?  We have rapio compression methods
    // so in theory should wrap with those for generic compression.  This file format is
    // a special use case however
    fp = gzopen(filename.c_str(), "wb");
    if (fp == nullptr) {
      fLogSevere("HMRG writer couldn't open local file at {}, errno is {}", filename, errno);
      return false;
    }

    // Write hmrg binary to a disk file here
    try {
      GzipFileStreamBuffer g(fp);
      g.setDataLittleEndian();
      StreamBufferToKey(config, &g);
      successful = fmt->write(dt, config);
      StreamBufferToKey(config, nullptr);
    } catch (const std::exception& e) {
      StreamBufferToKey(config, nullptr);
      successful = false;
      fLogSevere("Failed to write hmrg file for DataType: {}", e.what());
    } catch (...) {
      StreamBufferToKey(config, nullptr);
      successful = false;
      fLogSevere("Failed to write hmrg file for DataType");
    }
  } catch (const ErrnoException& ex) {
    fLogSevere("Errno: {} {}", ex.getErrnoVal(), ex.getErrnoStr());
    successful = false;
  }
  if (fp != nullptr) {
    if (gzclose(fp) != Z_OK) {
      fLogSevere("HMRG writer: gzclose reported an error for {}", filename);
      successful = false;
    }
  }

  if (!successful) {
    OS::deleteFile(filename);
    return false;
  }

  // ----------------------------------------------------------
  // Post processing such as extra compression, ldm, etc.
  const std::string compress = config.get("compression");

  if (!compress.empty()) {
    fLogDebug("Turning off compression option '{}', since hmrg uses gzip automatically", compress);
    config.set("compression", ""); // global for this run unless alg setting it
  }

  successful = postWriteProcess(filename, config);

  // Standard output
  if (successful) {
    showFileInfo("HMRG writer: ", config);
  }

  return successful;
} // IOHmrg::encodeDataType

StreamBuffer *
IOHmrg::keyToStreamBuffer(IOConfig& keys)
{
  try{
    const std::string val = keys.get("BUFFER_ID");
    if (val.empty()) {
      return nullptr;
    }
    const unsigned long long rawPointer = std::stoull(val);
    return reinterpret_cast<StreamBuffer *>(static_cast<uintptr_t>(rawPointer));
  }catch (...) {
    return nullptr;
  }
}

void
IOHmrg::StreamBufferToKey(IOConfig& keys, StreamBuffer * sb)
{
  if (sb == nullptr) {
    keys.set("BUFFER_ID", "0");
  } else {
    keys.set("BUFFER_ID", std::to_string(static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(sb))));
  }
}
