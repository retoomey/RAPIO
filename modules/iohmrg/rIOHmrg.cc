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
#include "rIOURL.h"

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

using namespace rapio;

namespace {
bool
isGzipMagic(const std::vector<char>& buf)
{
  return (buf.size() >= 2) &&
         (static_cast<unsigned char>(buf[0]) == 0x1f) &&
         (static_cast<unsigned char>(buf[1]) == 0x8b);
}

bool
isAsciiAlnum(unsigned char c)
{
  return ((c >= 'A') && (c <= 'Z')) ||
         ((c >= 'a') && (c <= 'z')) ||
         ((c >= '0') && (c <= '9'));
}

bool
isPolarRadarName(const unsigned char v[4], std::string& outName)
{
  if (!isAsciiAlnum(v[0])) {
    return false;
  }
  bool seenNull = false;

  for (size_t i = 1; i < 4; ++i) {
    const unsigned char c = v[i];
    if (c == '\0') {
      seenNull = true;
      continue;
    }
    if (seenNull) {
      if (c != ' ') {
        return false;
      }
      continue;
    }
    if (isAsciiAlnum(c) || (c == '_') || (c == '-') || (c == ' ')) {
      continue;
    }
    return false;
  }

  size_t len = 4;

  while ((len > 0) && ((v[len - 1] == ' ') || (v[len - 1] == '\0'))) {
    --len;
  }
  if (len == 0) {
    return false;
  }
  outName.assign(reinterpret_cast<const char *>(v), len);
  return true;
} // isPolarRadarName

bool
gunzipBuffer(const std::vector<char>& in, std::vector<char>& out, size_t maxBytes)
{
  out.clear();
  if (in.empty()) {
    return false;
  }

  z_stream strm = { };

  if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
    return false;
  }

  constexpr size_t kChunk    = 65536;
  constexpr size_t kMaxAvail = static_cast<size_t>(std::numeric_limits<uInt>::max());
  unsigned char temp[kChunk];
  size_t inOffset = 0;
  int ret         = Z_OK;

  while (ret != Z_STREAM_END) {
    if ((strm.avail_in == 0) && (inOffset < in.size())) {
      const size_t rem = std::min(in.size() - inOffset, kMaxAvail);
      strm.next_in  = reinterpret_cast<Bytef *>(const_cast<char *>(in.data() + inOffset));
      strm.avail_in = static_cast<uInt>(rem);
      inOffset     += rem;
    }

    strm.next_out  = temp;
    strm.avail_out = static_cast<uInt>(kChunk);
    ret = inflate(&strm, Z_NO_FLUSH);

    const size_t produced = kChunk - static_cast<size_t>(strm.avail_out);
    if (produced > 0) {
      if ((out.size() > maxBytes) || (produced > (maxBytes - out.size()))) {
        inflateEnd(&strm);
        out.clear();
        return false;
      }
      out.insert(out.end(), reinterpret_cast<const char *>(temp), reinterpret_cast<const char *>(temp) + produced);
    }

    if ((ret != Z_OK) && (ret != Z_STREAM_END)) {
      inflateEnd(&strm);
      out.clear();
      return false;
    }
    if (ret == Z_STREAM_END) {
      const size_t unreadPos = inOffset - static_cast<size_t>(strm.avail_in);
      if ((unreadPos + 2 <= in.size()) &&
        (static_cast<unsigned char>(in[unreadPos]) == 0x1f) &&
        (static_cast<unsigned char>(in[unreadPos + 1]) == 0x8b))
      {
        if (inflateReset(&strm) != Z_OK) {
          inflateEnd(&strm);
          out.clear();
          return false;
        }
        ret = Z_OK;
        continue;
      }
      break;
    }
    if ((ret == Z_OK) && (produced == 0) && (strm.avail_in == 0) && (inOffset >= in.size())) {
      // Truncated gzip stream
      inflateEnd(&strm);
      out.clear();
      return false;
    }
  }

  inflateEnd(&strm);
  return true;
} // gunzipBuffer

bool
gzipBuffer(const std::vector<char>& in, std::vector<char>& out)
{
  out.clear();

  z_stream strm = { };

  if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
    return false;
  }

  constexpr size_t kChunk    = 65536;
  constexpr size_t kMaxAvail = static_cast<size_t>(std::numeric_limits<uInt>::max());
  unsigned char temp[kChunk];
  size_t inOffset = 0;
  int ret         = Z_OK;

  while (ret != Z_STREAM_END) {
    if ((strm.avail_in == 0) && (inOffset < in.size())) {
      const size_t rem = std::min(in.size() - inOffset, kMaxAvail);
      strm.next_in  = reinterpret_cast<Bytef *>(const_cast<char *>(in.data() + inOffset));
      strm.avail_in = static_cast<uInt>(rem);
      inOffset     += rem;
    }

    const int flush = ((strm.avail_in == 0) && (inOffset >= in.size())) ? Z_FINISH : Z_NO_FLUSH;

    strm.next_out  = temp;
    strm.avail_out = static_cast<uInt>(kChunk);
    ret = deflate(&strm, flush);

    if ((ret != Z_OK) && (ret != Z_STREAM_END)) {
      deflateEnd(&strm);
      out.clear();
      return false;
    }

    const size_t produced = kChunk - static_cast<size_t>(strm.avail_out);
    if (produced > 0) {
      out.insert(out.end(), reinterpret_cast<const char *>(temp), reinterpret_cast<const char *>(temp) + produced);
    }
  }

  deflateEnd(&strm);
  return true;
} // gzipBuffer
} // namespace

ProductInfoSet IOHmrg::theProductInfos;
ProductInfoSet IOHmrg::thePolarProductInfos;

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
  thePolarProductInfos.readPolarConfigFile();
  // theProductInfos.dump();

  // Add the default classes we handle...
  HmrgRadialSet::introduceSelf(this);
  HmrgLatLonGrids::introduceSelf(this);
}

IOHmrg::~IOHmrg()
{ }

std::optional<ProductInfo>
IOHmrg::getProductInfo(const std::string& varName, const std::string& units, bool isPolar)
{
  return (isPolar ? thePolarProductInfos : theProductInfos).getProductInfo(varName, units);
}

std::optional<ProductInfo>
IOHmrg::getProductInfoByHmrgName(const std::string& hmrgVarName, const std::string& hmrgUnits, bool isPolar)
{
  return (isPolar ? thePolarProductInfos : theProductInfos).getProductInfoByHmrgName(hmrgVarName, hmrgUnits);
}

int
IOHmrg::resolveScaledNoCoverage(const std::string& hmrgVarName, const std::string& hmrgUnits, int dataScale,
  bool isPolar)
{
  std::optional<ProductInfo> pi = getProductInfoByHmrgName(hmrgVarName, hmrgUnits, isPolar);

  if (!pi.has_value()) {
    // Product is not in product table; do not invent a -9990 no-coverage sentinel
    // that could collide with missing or valid high-scale values.
    return std::numeric_limits<int>::min();
  }
  if (pi->varNoCoverage == ProductInfo::UNDEFINED) {
    // Product explicitly specifies "none" for no-coverage in table; return an out-of-short sentinel
    return std::numeric_limits<int>::min();
  }

  // Standard MRMS convention stores varNoCoverage unscaled (e.g., -999 -> -9990 at scale 10);
  // return out-of-short sentinel if scaling overflows int16_t rather than falling back to -9990.
  const double scaled = static_cast<double>(pi->varNoCoverage) * static_cast<double>(dataScale);

  if ((scaled >= static_cast<double>(std::numeric_limits<short int>::min())) &&
    (scaled <= static_cast<double>(std::numeric_limits<short int>::max())))
  {
    return static_cast<int>(std::lround(scaled));
  }
  return std::numeric_limits<int>::min();
}

bool
IOHmrg::HmrgToW2Name(const std::string& varName,
  std::string                         & outW2Name,
  const std::string                   & varUnit,
  bool                                isPolar)
{
  return (isPolar ? thePolarProductInfos : theProductInfos).HmrgToW2Name(varName, outW2Name, varUnit);
}

bool
IOHmrg::isMRMSValidYear(int year)
{
  return (!((year < 1900) || (year > 2261)));
}

std::shared_ptr<DataType>
IOHmrg::createDataTypeFromStream(StreamBuffer& g, IOConfig& config, const std::string& sourceLabel)
{
  std::shared_ptr<DataType> datatype = nullptr;

  try {
    unsigned char v[4] = { 0, 0, 0, 0 };
    g.readVector(v, 4);

    const uint32_t firstYearU =
      static_cast<uint32_t>(v[0])
      | (static_cast<uint32_t>(v[1]) << 8)
      | (static_cast<uint32_t>(v[2]) << 16)
      | (static_cast<uint32_t>(v[3]) << 24); // always decoded as little-endian
    const int firstYear  = static_cast<int>(firstYearU);
    const bool validYear = isMRMSValidYear(firstYear);

    std::string radarName;
    const bool validRadar = !validYear && isPolarRadarName(v, radarName);

    StreamBufferToKey(config, &g);

    if (validYear) {
      fLogInfo("HMRG reader: {} (Guess: MRMS Gridded Binary)", sourceLabel);
      std::shared_ptr<IOSpecializer> fmt = IOHmrg::getIOSpecializer("LatLonGrid");

      if (fmt != nullptr) {
        config.set("DataYear", std::to_string(firstYear));
        datatype = fmt->read(config);
      }
    } else if (validRadar) {
      fLogInfo("HMRG reader: {} (Guess: MRMS Polar Binary)", sourceLabel);
      std::shared_ptr<IOSpecializer> fmt = IOHmrg::getIOSpecializer("RadialSet");

      if (fmt != nullptr) {
        config.set("RadarName", radarName);
        datatype = fmt->read(config);
      }
    } else {
      fLogSevere("HMRG Reader: Unrecognizable radar name or valid year, can't process {}", sourceLabel);
    }
    StreamBufferToKey(config, nullptr);
  } catch (const ErrnoException& ex) {
    StreamBufferToKey(config, nullptr);
    fLogSevere("HMRG Errno: {} {}", ex.getErrnoVal(), ex.getErrnoStr());
    datatype = nullptr;
  } catch (const std::exception& ex) {
    StreamBufferToKey(config, nullptr);
    fLogSevere("HMRG read error on {}: {}", sourceLabel, ex.what());
    datatype = nullptr;
  }
  return datatype;
} // IOHmrg::createDataTypeFromStream

std::shared_ptr<DataType>
IOHmrg::createDataTypeFromBuffer(std::vector<char>& buffer)
{
  IOConfig config;

  if (buffer.size() < 4) {
    fLogSevere("HMRG buffer reader: buffer too small ({} bytes)", buffer.size());
    return nullptr;
  }

  constexpr size_t kMaxUncompressed = MAX_HMRG_PAYLOAD_BYTES + (size_t(1) << 20);
  std::vector<char> workBuf;

  if (isGzipMagic(buffer)) {
    if (!gunzipBuffer(buffer, workBuf, kMaxUncompressed)) {
      fLogSevere("HMRG buffer reader: failed to decompress gzip buffer");
      return nullptr;
    }
  } else {
    if (buffer.size() > kMaxUncompressed) {
      fLogSevere("HMRG buffer reader: uncompressed buffer ({} bytes) exceeds limit",
        buffer.size());
      return nullptr;
    }
    workBuf = buffer;
  }

  MemoryStreamBuffer mem(std::move(workBuf));

  mem.setDataLittleEndian();
  return createDataTypeFromStream(mem, config, "<memory buffer>");
}

std::shared_ptr<DataType>
IOHmrg::createDataType(IOConfig& config)
{
  URL url(config.getParamURL());

  if (!url.isLocal()) {
    std::vector<char> rawBuf;
    if (IOURL::readRaw(url, rawBuf) <= 0) {
      fLogSevere("HMRG reader couldn't read remote URL {}", url.toString());
      return nullptr;
    }
    if (rawBuf.size() < 4) {
      fLogSevere("HMRG reader: truncated remote buffer ({} bytes) for {}", rawBuf.size(), url.toString());
      return nullptr;
    }
    constexpr size_t kMaxUncompressed = MAX_HMRG_PAYLOAD_BYTES + (size_t(1) << 20);
    std::vector<char> workBuf;
    if (isGzipMagic(rawBuf)) {
      if (!gunzipBuffer(rawBuf, workBuf, kMaxUncompressed)) {
        fLogSevere("HMRG reader: failed to decompress gzip payload from {}", url.toString());
        return nullptr;
      }
    } else {
      if (rawBuf.size() > kMaxUncompressed) {
        fLogSevere("HMRG reader: uncompressed remote payload ({} bytes) exceeds limit for {}",
          rawBuf.size(), url.toString());
        return nullptr;
      }
      workBuf = std::move(rawBuf);
    }
    MemoryStreamBuffer mem(std::move(workBuf));
    mem.setDataLittleEndian();
    return createDataTypeFromStream(mem, config, url.toString());
  }

  std::shared_ptr<DataType> datatype = nullptr;
  gzFile fp = nullptr;

  errno = 0;
  try{
    const std::string target = url.getPath();
    fp = gzopen(target.c_str(), "rb");
    if (fp == nullptr) {
      fLogSevere("HMRG reader couldn't open local file at {}, errno is {}", target, errno);
      return nullptr;
    }

    GzipFileStreamBuffer g(fp);
    g.setDataLittleEndian();
    datatype = createDataTypeFromStream(g, config, url.toString());

    if (datatype != nullptr) {
      // Probe 1 trailing byte so zlib validates the gzip CRC32/ISIZE trailer
      // even when the payload read stopped at the exact uncompressed byte boundary.
      char trailing       = 0;
      const int extra     = gzread(fp, &trailing, 1);
      int gzErr           = Z_OK;
      const char * errMsg = gzerror(fp, &gzErr);
      if ((extra < 0) || ((gzErr != Z_OK) && (gzErr != Z_STREAM_END))) {
        fLogSevere("HMRG reader: corrupt or truncated gzip stream for {} ({})",
          url.toString(), (errMsg != nullptr) ? errMsg : "zlib error");
        datatype = nullptr;
      }
    }
  } catch (const ErrnoException& ex) {
    fLogSevere("HMRG Errno: {} {}", ex.getErrnoVal(), ex.getErrnoStr());
    datatype = nullptr;
  } catch (const std::exception& ex) {
    fLogSevere("HMRG read error on {}: {}", url.toString(), ex.what());
    datatype = nullptr;
  }
  if (fp != nullptr) {
    if (gzclose(fp) != Z_OK) {
      fLogSevere("HMRG reader: gzclose reported an error for {}", url.toString());
      datatype = nullptr;
    }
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
  const bool uncompressed = (config.get("hmrg_uncompressed") == "true");
  std::string filename;

  if (!resolveFileName(config, uncompressed ? "hmrg" : "hmrg.gz", "hmrg-", filename)) {
    return false;
  }

  // ----------------------------------------------------------
  // Write Hmrg
  bool successful = false;

  errno = 0;
  if (uncompressed) {
    FILE * rawFp = std::fopen(filename.c_str(), "wb");
    if (rawFp == nullptr) {
      fLogSevere("HMRG writer couldn't open local file at {}, errno is {}", filename, errno);
      return false;
    }
    try {
      FileStreamBuffer f(rawFp);
      f.setDataLittleEndian();
      StreamBufferToKey(config, &f);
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
    if (std::fclose(rawFp) != 0) {
      fLogSevere("HMRG writer: fclose reported an error for {}", filename);
      successful = false;
    }
  } else {
    gzFile fp = nullptr;
    try{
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
  }

  if (!successful) {
    OS::deleteFile(filename);
    return false;
  }

  // ----------------------------------------------------------
  // Post processing such as extra compression, ldm, etc.
  std::string savedCompress;

  if (!uncompressed) {
    const std::string compress = config.get("compression");

    if (!compress.empty()) {
      fLogDebug("Turning off compression option '{}', since hmrg uses gzip automatically", compress);
      savedCompress = compress;
      config.set("compression", ""); // global for this run unless alg setting it
    }
  }

  successful = postWriteProcess(filename, config);

  if (!savedCompress.empty()) {
    config.set("compression", savedCompress);
  }

  // Standard output
  if (successful) {
    showFileInfo("HMRG writer: ", config);
  } else {
    OS::deleteFile(filename);
  }

  return successful;
} // IOHmrg::encodeDataType

size_t
IOHmrg::encodeDataTypeBuffer(std::shared_ptr<DataType> dt,
  std::vector<char>                                    & buffer,
  IOConfig                                             & config)
{
  buffer.clear();
  if (dt == nullptr) {
    return 0;
  }

  const std::string type = dt->getDataType();
  std::shared_ptr<IOSpecializer> fmt = IOHmrg::getIOSpecializer(type);

  if (fmt == nullptr) {
    fLogSevere("Can't create a buffer writer for datatype {}", type);
    return 0;
  }

  MemoryStreamBuffer mem;

  mem.setDataLittleEndian();
  bool successful = false;

  try {
    StreamBufferToKey(config, &mem);
    successful = fmt->write(dt, config);
    StreamBufferToKey(config, nullptr);
  } catch (const std::exception& e) {
    StreamBufferToKey(config, nullptr);
    fLogSevere("Failed to encode hmrg buffer for DataType: {}", e.what());
    successful = false;
  } catch (...) {
    StreamBufferToKey(config, nullptr);
    fLogSevere("Failed to encode hmrg buffer for DataType");
    successful = false;
  }

  if (!successful) {
    return 0;
  }

  if (config.get("hmrg_uncompressed") == "true") {
    buffer = std::move(*mem.getData());
  } else {
    if (!gzipBuffer(*mem.getData(), buffer)) {
      fLogSevere("Failed to gzip-compress hmrg buffer");
      buffer.clear();
      return 0;
    }
  }
  return buffer.size();
} // IOHmrg::encodeDataTypeBuffer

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
