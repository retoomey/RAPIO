#include "rMDMDecoder.h"

#include <sstream>
#include <rBinaryIO.h>
#include <rDataFilter.h>
#include <rError.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <endian.h>
#include <filesystem>
#include <limits>
#include <stdexcept>

namespace rapio {

namespace {

uint16_t
readBE16Ptr(const char * ptr)
{
  uint16_t val = 0;

  std::memcpy(&val, ptr, sizeof(val));
  return be16toh(val);
}

uint32_t
readBE32Ptr(const char * ptr)
{
  uint32_t val = 0;

  std::memcpy(&val, ptr, sizeof(val));
  return be32toh(val);
}

int32_t
readBES32Ptr(const char * ptr)
{
  return static_cast<int32_t>(readBE32Ptr(ptr));
}

bool
hasBZip2Magic(const char * ptr, size_t remaining)
{
  return (remaining >= 3) && (ptr[0] == 'B') && (ptr[1] == 'Z') && (ptr[2] == 'h');
}

uint16_t
readStreamU16(MemoryStreamBuffer& stream)
{
  return static_cast<uint16_t>(stream.readShort());
}

int32_t
readStreamI32(MemoryStreamBuffer& stream)
{
  return static_cast<int32_t>(stream.readInt());
}

uint32_t
readStreamU32(MemoryStreamBuffer& stream)
{
  return static_cast<uint32_t>(stream.readInt());
}

std::string
readXDRString(MemoryStreamBuffer& stream)
{
  const uint32_t len = readStreamU32(stream);
  constexpr uint32_t kMaxXDRStringLen = 16u * 1024u * 1024u;

  if (len > kMaxXDRStringLen) {
    throw std::runtime_error("XDR string length exceeds sanity limit");
  }

  std::string result;

  if (len > 0) {
    result = stream.readString(static_cast<size_t>(len));
  }

  const size_t pad = (4u - (static_cast<size_t>(len) % 4u)) % 4u;

  if (pad > 0) {
    stream.forward(pad);
  }
  return result;
}

std::string
trimCopy(const std::string& s)
{
  size_t start = 0;

  while ((start < s.size()) && std::isspace(static_cast<unsigned char>(s[start]))) {
    ++start;
  }

  size_t end = s.size();

  while ((end > start) && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
    --end;
  }
  return s.substr(start, end - start);
}

std::string
stripSpacesAndNonAlnum(const std::string& s)
{
  std::string out;

  out.reserve(s.size());
  for (unsigned char ch : s) {
    if (std::isalnum(ch) || (ch == '_')) {
      out.push_back(static_cast<char>(ch));
    }
  }
  return out;
}

} // namespace

void
MDMDecoder::reset()
{
  myHeader = MDMHeader();
  myComponents.clear();
  myVariables3D.clear();
  myVariables2D.clear();
  myLastError.clear();
}

void
MDMDecoder::setSiteIdHint(const std::string& siteId)
{
  mySiteIdHint = siteId;
}

std::map<std::string, std::string>
MDMDecoder::parseAttributeString(const std::string& attrs)
{
  std::map<std::string, std::string> result;
  size_t pos = 0;

  while (pos < attrs.size()) {
    size_t semi = attrs.find(';', pos);

    if (semi == std::string::npos) {
      semi = attrs.size();
    }

    const std::string token = trimCopy(attrs.substr(pos, semi - pos));
    const size_t      eq    = token.find('=');

    if (eq != std::string::npos) {
      const std::string key = trimCopy(token.substr(0, eq));
      const std::string val = trimCopy(token.substr(eq + 1));

      if (!key.empty()) {
        result[key] = val;
      }
    }
    pos = semi + 1;
  }
  return result;
}

std::string
MDMDecoder::canonicalVariableName(const std::string& rawName, bool isSurface)
{
  if (isSurface) {
    if (rawName == "Pressure") {
      return "SfcPressure";
    }
    if (rawName == "Temperature") {
      return "SfcTemperature";
    }
    if (rawName == "Relative Humidity") {
      return "SfcRelativeHumidity";
    }
    if (rawName == "U Wind Component") {
      return "SfcUwind";
    }
    if (rawName == "V Wind Component") {
      return "SfcVwind";
    }
    if (rawName == "Geopotential Height") {
      return "SfcGeopotentialHeight";
    }
    return "Sfc" + stripSpacesAndNonAlnum(rawName);
  }

  if (rawName == "Geopotential Height") {
    return "GeopotentialHeight";
  }
  if (rawName == "Relative Humidity") {
    return "RelativeHumidity";
  }
  if (rawName == "Temperature") {
    return "Temperature";
  }
  if (rawName == "U Wind Component") {
    return "Uwind";
  }
  if (rawName == "V Wind Component") {
    return "Vwind";
  }
  return stripSpacesAndNonAlnum(rawName);
}

std::string
MDMDecoder::extractSiteIdFromFilename(const std::string& path)
{
  if (path.empty()) {
    return "";
  }

  const std::string base = std::filesystem::path(path).filename().string();

  if (base.size() >= 4) {
    bool allAlphaNum = true;
    bool allUpper    = true;

    for (size_t i = 0; i < 4; ++i) {
      unsigned char ch = static_cast<unsigned char>(base[i]);

      if (!std::isalnum(ch)) {
        allAlphaNum = false;
        break;
      }
      if (std::isalpha(ch) && !std::isupper(ch)) {
        allUpper = false;
        break;
      }
    }
    if (allAlphaNum && allUpper && std::isalpha(static_cast<unsigned char>(base[0]))) {
      return base.substr(0, 4);
    }
  }
  return "";
}

bool
MDMDecoder::decode(const std::vector<char>& buffer)
{
  return decode(buffer.data(), buffer.size());
}

bool
MDMDecoder::decode(const char * data, size_t len)
{
  reset();

  if ((data == nullptr) || (len < 8)) {
    myLastError = "MDMDecoder: Input buffer is null or too small";
    fLogSevere("{}", myLastError);
    return false;
  }

  std::vector<char> rawBuf(data, data + len);
  std::vector<char> outerBuf;

  if (!deframeAndDecompressOuter(rawBuf, outerBuf)) {
    fLogSevere("{}", myLastError);
    return false;
  }

  std::vector<char> innerBuf;

  if (!unwrapAndDecompressMessage29(outerBuf, innerBuf)) {
    fLogSevere("{}", myLastError);
    return false;
  }

  if (!parseXDRProduct(std::move(innerBuf))) {
    fLogSevere("{}", myLastError);
    return false;
  }

  if (myHeader.siteId.empty() && !mySiteIdHint.empty()) {
    myHeader.siteId = mySiteIdHint;
  }

  return true;
}

bool
MDMDecoder::deframeAndDecompressOuter(const std::vector<char>& rawBuf, std::vector<char>& outerBuf)
{
  outerBuf.clear();
  size_t pos = 0;

  // Optional 24-byte AR2V / ARCHIVE2 volume header
  if ((rawBuf.size() >= 24) &&
    ((std::memcmp(rawBuf.data(), "AR2V", 4) == 0) ||
    (std::memcmp(rawBuf.data(), "ARCHIVE2", 8) == 0)))
  {
    std::string hdrSite(rawBuf.data() + 20, 4);
    size_t      nul = hdrSite.find('\0');

    if (nul != std::string::npos) {
      hdrSite.resize(nul);
    }
    if (!hdrSite.empty()) {
      myHeader.siteId = hdrSite;
    }
    pos = 24;
  }

  if (pos >= rawBuf.size()) {
    myLastError = "MDMDecoder: No payload following volume header";
    return false;
  }

  // Case A: LDM-framed BZIP2 records (4-byte BE signed length + BZh...)
  if (((rawBuf.size() - pos) >= 7) &&
    !hasBZip2Magic(rawBuf.data() + pos, rawBuf.size() - pos))
  {
    const int32_t  firstLen = readBES32Ptr(rawBuf.data() + pos);
    const int64_t  absLen64 = std::llabs(static_cast<long long>(firstLen));

    if ((absLen64 >= 3) &&
      (static_cast<uint64_t>(absLen64) <= (rawBuf.size() - pos - 4)) &&
      hasBZip2Magic(rawBuf.data() + pos + 4, rawBuf.size() - pos - 4))
    {
      BZIP2DataFilter bz2;
      std::vector<char> mutableRaw(rawBuf.begin(), rawBuf.end());

      while (pos + 4 <= mutableRaw.size()) {
        const int32_t recLen = readBES32Ptr(mutableRaw.data() + pos);

        pos += 4;
        if (recLen == 0) {
          continue;
        }

        const uint64_t chunkLen64 = static_cast<uint64_t>(std::llabs(static_cast<long long>(recLen)));

        if (chunkLen64 > (mutableRaw.size() - pos)) {
          myLastError = "MDMDecoder: Truncated LDM record in outer MDM stream";
          return false;
        }

        const size_t chunkLen = static_cast<size_t>(chunkLen64);

        if (hasBZip2Magic(mutableRaw.data() + pos, chunkLen)) {
          std::vector<char> decompressed;

          if (!bz2.apply(mutableRaw, decompressed, pos, chunkLen)) {
            myLastError = "MDMDecoder: Outer BZIP2 decompression failed on LDM chunk";
            return false;
          }
          outerBuf.insert(outerBuf.end(), decompressed.begin(), decompressed.end());
        } else {
          outerBuf.insert(outerBuf.end(),
            mutableRaw.begin() + static_cast<std::ptrdiff_t>(pos),
            mutableRaw.begin() + static_cast<std::ptrdiff_t>(pos + chunkLen));
        }
        pos += chunkLen;
      }
      return !outerBuf.empty();
    }
  }

  // Case B: Unframed raw BZIP2 stream
  if (hasBZip2Magic(rawBuf.data() + pos, rawBuf.size() - pos)) {
    BZIP2DataFilter bz2;
    std::vector<char> mutableRaw(rawBuf.begin(), rawBuf.end());

    if (!bz2.apply(mutableRaw, outerBuf, pos, mutableRaw.size() - pos)) {
      myLastError = "MDMDecoder: Outer BZIP2 decompression failed";
      return false;
    }
    return !outerBuf.empty();
  }

  // Case C: Already decompressed Message 29 or raw packet 29 XDR
  outerBuf.assign(rawBuf.begin() + static_cast<std::ptrdiff_t>(pos), rawBuf.end());
  return !outerBuf.empty();
}

bool
MDMDecoder::unwrapAndDecompressMessage29(const std::vector<char>& outerBuf, std::vector<char>& innerBuf)
{
  innerBuf.clear();

  // Check for raw packet 29 XDR without CTM/Msg29 envelope (packet_code=29, reserved=0)
  if ((outerBuf.size() >= 8) && (readBE16Ptr(outerBuf.data()) == 29) &&
    (readBE16Ptr(outerBuf.data() + 2) == 0))
  {
    innerBuf = outerBuf;
    return true;
  }

  // Expect 12-byte CTM + 16-byte NEXRAD Msg Header + 12-byte Msg 29 compression header = 40 bytes
  if (outerBuf.size() < 40) {
    myLastError = "MDMDecoder: Outer Message 29 buffer too small (< 40 bytes)";
    return false;
  }

  const uint8_t msgType = static_cast<uint8_t>(outerBuf[15]);

  if (msgType != 29) {
    myLastError = "MDMDecoder: Expected NEXRAD message type 29, got " +
      std::to_string(static_cast<unsigned int>(msgType));
    return false;
  }

  const uint16_t divider           = readBE16Ptr(outerBuf.data() + 28);
  const uint32_t compressionMethod = readBE32Ptr(outerBuf.data() + 32);
  const uint32_t uncompressedSize  = readBE32Ptr(outerBuf.data() + 36);

  if (divider != 0xFFFF) {
    fLogInfo("MDMDecoder: Unexpected Message 29 sub-header divider 0x{:04x}", divider);
  }

  const size_t payloadOffset = 40;
  const size_t payloadLen    = outerBuf.size() - payloadOffset;

  if (compressionMethod == 0) {
    innerBuf.assign(outerBuf.begin() + static_cast<std::ptrdiff_t>(payloadOffset), outerBuf.end());
  } else if (compressionMethod == 1) {
    BZIP2DataFilter   bz2;
    std::vector<char> mutableOuter(outerBuf.begin(), outerBuf.end());

    if (!bz2.apply(mutableOuter, innerBuf, payloadOffset, payloadLen)) {
      myLastError = "MDMDecoder: Inner Message 29 BZIP2 decompression failed";
      return false;
    }
  } else if (compressionMethod == 2) {
    // ZLIBDataFilter::apply ignores startIndex/length, so slice into a temporary vector first.
    ZLIBDataFilter    zlibFilter;
    std::vector<char> sliced(outerBuf.begin() + static_cast<std::ptrdiff_t>(payloadOffset), outerBuf.end());

    if (!zlibFilter.apply(sliced, innerBuf)) {
      myLastError = "MDMDecoder: Inner Message 29 ZLIB decompression failed";
      return false;
    }
  } else {
    myLastError = "MDMDecoder: Unsupported Message 29 compression method " +
      std::to_string(compressionMethod);
    return false;
  }

  if ((uncompressedSize > 0) && (innerBuf.size() != uncompressedSize)) {
    fLogInfo("MDMDecoder: Uncompressed Message 29 size {} differs from header {}",
      innerBuf.size(), uncompressedSize);
  }

  return !innerBuf.empty();
}

bool
MDMDecoder::parseXDRProduct(std::vector<char>&& innerBuf)
{
  const size_t totalBytes = innerBuf.size();

  if (totalBytes < 8) {
    myLastError = "MDMDecoder: Inner payload too small for XDR product";
    return false;
  }

  MemoryStreamBuffer stream(std::move(innerBuf));

  stream.setDataBigEndian();

  try {
    // 8-byte RPG packet prefix: packet_code (29), reserved (0), xdr_length
    const uint16_t packetCode = readStreamU16(stream);
    const uint16_t reserved   = readStreamU16(stream);
    const uint32_t xdrLength  = readStreamU32(stream);

    if (packetCode != 29) {
      myLastError = "MDMDecoder: Expected RPG packet code 29, got " + std::to_string(packetCode);
      return false;
    }
    (void)reserved;
    if ((xdrLength > 0) && ((static_cast<size_t>(xdrLength) + 8) > totalBytes)) {
      fLogInfo("MDMDecoder: XDR length ({}) exceeds inner buffer size ({})", xdrLength, totalBytes);
    }

    // RPGP_ext_data_t top-level header
    myHeader.productName        = readXDRString(stream);
    myHeader.productDescription = readXDRString(stream);
    myHeader.productId          = readStreamI32(stream);
    myHeader.productType        = readStreamI32(stream);
    myHeader.genTime            = readStreamU32(stream);

    // 7 XDR words: spare[5] (5 * 4B) + compress_type (4B) + size_decompressed (4B)
    stream.forward(28);

    // Product parameters: numof_prod_params + XDR array length
    const uint32_t numParamsField = readStreamU32(stream);
    const uint32_t numParamsArr   = readStreamU32(stream);
    constexpr uint32_t kMaxParams = 10000u;

    (void)numParamsField;
    if (numParamsArr > kMaxParams) {
      myLastError = "MDMDecoder: Unreasonable product parameter count " + std::to_string(numParamsArr);
      return false;
    }

    for (uint32_t i = 0; i < numParamsArr; ++i) {
      MDMParameter param;

      param.id       = readXDRString(stream);
      param.rawAttrs = readXDRString(stream);

      const auto kv = parseAttributeString(param.rawAttrs);

      auto itName  = kv.find("name");
      auto itUnits = kv.find("units");
      auto itType  = kv.find("type");
      auto itVal   = kv.find("value");

      if (itName != kv.end()) {
        param.name = itName->second;
      }
      if (itUnits != kv.end()) {
        param.units = itUnits->second;
      }
      if (itType != kv.end()) {
        param.type = itType->second;
      }
      if (itVal != kv.end()) {
        param.value = itVal->second;
      }

      myHeader.parameters[param.id] = param;
    }

    applyProductParameters();

    // Components: numof_components + XDR array length
    const uint32_t numCompField = readStreamU32(stream);
    const uint32_t numCompArr   = readStreamU32(stream);
    constexpr uint32_t kMaxComps = 100000u;

    (void)numCompField;
    if (numCompArr > kMaxComps) {
      myLastError = "MDMDecoder: Unreasonable component count " + std::to_string(numCompArr);
      return false;
    }

    myComponents.reserve(numCompArr);

    for (uint32_t ci = 0; ci < numCompArr; ++ci) {
      const uint32_t ptrFlag = readStreamU32(stream);

      if (ptrFlag == 0) {
        continue;
      }

      const uint32_t compType = readStreamU32(stream);

      if (compType != 2u) {
        myLastError = "MDMDecoder: Unsupported RPGP component type " + std::to_string(compType) +
          " at component " + std::to_string(ci);
        return false;
      }

      const uint32_t nDims   = readStreamU32(stream);
      const uint32_t dimsLen = readStreamU32(stream);
      constexpr uint32_t kMaxDims = 16u;

      (void)nDims;
      if ((dimsLen < 2u) || (dimsLen > kMaxDims)) {
        myLastError = "MDMDecoder: Invalid grid dimsLen " + std::to_string(dimsLen) +
          " at component " + std::to_string(ci);
        return false;
      }

      MDMGridComponent comp;

      comp.dims.resize(dimsLen);
      for (uint32_t d = 0; d < dimsLen; ++d) {
        comp.dims[d] = static_cast<size_t>(readStreamU32(stream));
      }

      comp.gridType = readStreamU32(stream);

      const uint32_t nCompParams   = readStreamU32(stream);
      const uint32_t compParamsLen = readStreamU32(stream);

      (void)nCompParams;
      if (compParamsLen > kMaxParams) {
        myLastError = "MDMDecoder: Invalid component parameter count at component " + std::to_string(ci);
        return false;
      }

      for (uint32_t pi = 0; pi < compParamsLen; ++pi) {
        const std::string pId    = readXDRString(stream);
        const std::string pAttrs = readXDRString(stream);

        if ((pi == 0) || (pId == "Level")) {
          const auto kv = parseAttributeString(pAttrs);

          auto itName  = kv.find("name");
          auto itUnits = kv.find("units");
          auto itVal   = kv.find("value");

          if (itName != kv.end()) {
            comp.levelName = itName->second;
            comp.isSurface = (comp.levelName.find("Surface") != std::string::npos);
          }
          if (itUnits != kv.end()) {
            comp.levelUnits = itUnits->second;
          }
          if (itVal != kv.end()) {
            try {
              comp.levelValue = std::stof(itVal->second);
            } catch (...) {
              comp.levelValue = 0.0f;
            }
          }
        }
      }

      const std::string dataAttrs = readXDRString(stream);
      const auto        dataKV    = parseAttributeString(dataAttrs);

      auto itVarName  = dataKV.find("name");
      auto itVarUnits = dataKV.find("units");
      auto itVarType  = dataKV.find("type");

      comp.rawName       = (itVarName != dataKV.end()) ? itVarName->second : ("Component_" + std::to_string(ci));
      comp.units         = (itVarUnits != dataKV.end()) ? itVarUnits->second : "dimensionless";
      comp.dataType      = (itVarType != dataKV.end()) ? itVarType->second : "float";
      comp.canonicalName = canonicalVariableName(comp.rawName, comp.isSurface);

      const uint32_t dataLen = readStreamU32(stream);

      size_t expectedElems = 1;

      for (size_t dimSz : comp.dims) {
        if ((dimSz > 0) && (expectedElems > (std::numeric_limits<size_t>::max() / dimSz))) {
          myLastError = "MDMDecoder: Grid dimension overflow";
          return false;
        }
        expectedElems *= dimSz;
      }

      if (static_cast<size_t>(dataLen) != expectedElems) {
        myLastError = "MDMDecoder: Data length " + std::to_string(dataLen) +
          " does not match grid dimensions product " + std::to_string(expectedElems);
        return false;
      }

      comp.values.resize(dataLen);
      if ((comp.dataType == "float") || comp.dataType.empty()) {
        for (uint32_t k = 0; k < dataLen; ++k) {
          comp.values[k] = stream.readFloat();
        }
      } else if (comp.dataType == "int") {
        for (uint32_t k = 0; k < dataLen; ++k) {
          comp.values[k] = static_cast<float>(stream.readInt());
        }
      } else if (comp.dataType == "short") {
        for (uint32_t k = 0; k < dataLen; ++k) {
          comp.values[k] = static_cast<float>(stream.readShort());
        }
      } else if ((comp.dataType == "byte") || (comp.dataType == "char")) {
        for (uint32_t k = 0; k < dataLen; ++k) {
          comp.values[k] = static_cast<float>(static_cast<int8_t>(stream.readChar()));
        }
      } else {
        myLastError = "MDMDecoder: Unsupported grid element type '" + comp.dataType + "'";
        return false;
      }

      myComponents.push_back(std::move(comp));
    }

    groupVariables();
    return !myComponents.empty();
  } catch (const std::exception& e) {
    myLastError = std::string("MDMDecoder: XDR parse failure: ") + e.what();
    return false;
  }
}

void
MDMDecoder::applyProductParameters()
{
  auto getStr = [this](const std::string& key) -> std::string {
      auto it = myHeader.parameters.find(key);
      return (it != myHeader.parameters.end()) ? it->second.value : std::string();
    };

  auto getDouble = [&getStr](const std::string& key, double defVal) -> double {
      const std::string s = getStr(key);
      if (s.empty()) {
        return defVal;
      }
      try {
        return std::stod(s);
      } catch (...) {
        return defVal;
      }
    };

  auto getSizeT = [&getStr](const std::string& key, size_t defVal) -> size_t {
      const std::string s = getStr(key);
      if (s.empty()) {
        return defVal;
      }
      try {
        const long long v = std::stoll(s);
        return (v >= 0) ? static_cast<size_t>(v) : defVal;
      } catch (...) {
        return defVal;
      }
    };

  myHeader.numX          = getSizeT("numXpts", 0);
  myHeader.numY          = getSizeT("numYpts", 0);
  myHeader.projection    = getStr("proj");
  myHeader.coordSystem   = getStr("coord_system");
  myHeader.modelName     = getStr("mod_name");
  myHeader.modelRunDate  = getStr("mod_run_date");
  myHeader.modelRunTime  = getStr("mod_run_time");
  myHeader.validDate     = getStr("val_date");
  myHeader.validTimeStr  = getStr("val_time");
  myHeader.forecastHour  = static_cast<int>(getSizeT("forecast_hr", 0));
  myHeader.latLowerLeft  = getDouble("lat_lower_left", 0.0);
  myHeader.lonLowerLeft  = getDouble("lon_lower_left", 0.0);
  myHeader.latUpperRight = getDouble("lat_upper_right", 0.0);
  myHeader.lonUpperRight = getDouble("lon_upper_right", 0.0);
  myHeader.latTangent    = getDouble("lat_tang_pt", 0.0);
  myHeader.lonTangent    = getDouble("lon_tang_pt", 0.0);

  if (myHeader.genTime > 0) {
    myHeader.validTime = Time::SecondsSinceEpoch(static_cast<time_t>(myHeader.genTime));
  } else if (!myHeader.validDate.empty() && !myHeader.validTimeStr.empty()) {
    myHeader.validTime = Time(myHeader.validDate + " " + myHeader.validTimeStr, "%Y%m%d %H:%M:%S");
  }
}

void
MDMDecoder::groupVariables()
{
  myVariables3D.clear();
  myVariables2D.clear();
  myHeader.pressureLevels.clear();

  std::map<std::string, size_t> var3DIndex;

  for (const auto& comp : myComponents) {
    const size_t ny = (comp.dims.size() >= 2) ? comp.dims[0] : myHeader.numY;
    const size_t nx = (comp.dims.size() >= 2) ? comp.dims[1] : myHeader.numX;

    if (comp.isSurface) {
      MDMVariable2D v2d;

      v2d.name       = comp.canonicalName;
      v2d.rawName    = comp.rawName;
      v2d.units      = comp.units;
      v2d.levelName  = comp.levelName;
      v2d.levelValue = comp.levelValue;
      v2d.numY       = ny;
      v2d.numX       = nx;
      v2d.values     = comp.values;
      myVariables2D.push_back(std::move(v2d));
      continue;
    }

    auto it = var3DIndex.find(comp.canonicalName);

    if (it == var3DIndex.end()) {
      const size_t idx = myVariables3D.size();
      var3DIndex[comp.canonicalName] = idx;

      MDMVariable3D v3d;

      v3d.name    = comp.canonicalName;
      v3d.rawName = comp.rawName;
      v3d.units   = comp.units;
      v3d.numY    = ny;
      v3d.numX    = nx;
      myVariables3D.push_back(std::move(v3d));
      it = var3DIndex.find(comp.canonicalName);
    }

    MDMVariable3D& target = myVariables3D[it->second];

    target.pressureLevels.push_back(comp.levelValue);
    target.values.insert(target.values.end(), comp.values.begin(), comp.values.end());
  }

  // Fallback header grid dims if product parameters omitted numXpts/numYpts
  if ((myHeader.numY == 0) && !myComponents.empty() && (myComponents[0].dims.size() >= 2)) {
    myHeader.numY = myComponents[0].dims[0];
    myHeader.numX = myComponents[0].dims[1];
  }

  if (!myVariables3D.empty()) {
    myHeader.pressureLevels = myVariables3D[0].pressureLevels;
  }
}

} // namespace rapio
