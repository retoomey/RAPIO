#include "rFusionBinaryTable.h"

#include "rError.h"
#include "rBinaryIO.h"
#include "rStrings.h"

#include <algorithm>
#include <iomanip>
#include <limits>

using namespace rapio;
using namespace std;

constexpr size_t FusionBinaryTable::BLOCK_LEVEL;

bool FusionBinaryTable::myStreamRead = false;

namespace {
constexpr size_t kValueRecordBytes    = (2 * sizeof(short)) + sizeof(char) + (2 * sizeof(float)); // 13 bytes
constexpr size_t kMissingRecordBytes  = (3 * sizeof(short)) + sizeof(char);                       // 7 bytes
constexpr size_t kMaxFusionTableBytes = (size_t(2) << 30);                                        // 2 GiB cap
}

FusionBinaryTable::~FusionBinaryTable()
{
  // Ensure any open stream file is closed
  if (myFile != nullptr) {
    fclose(myFile);
    myFile = nullptr;
  }
}

FusionBinaryTable::FusionBinaryTable(FusionBinaryTable&& other) noexcept
  : BinaryTable(std::move(other)),
    myVersionID(other.myVersionID),
    myMissingMode(other.myMissingMode),
    myValueSize(other.myValueSize),
    myMissingSize(other.myMissingSize),
    myDataPosition(other.myDataPosition),
    myFilePath(std::move(other.myFilePath)),
    myFile(other.myFile),
    myValueAt(other.myValueAt),
    myMissingAt(other.myMissingAt),
    myRLECounter(other.myRLECounter),
    myXBlock(other.myXBlock),
    myYBlock(other.myYBlock),
    myZBlock(other.myZBlock),
    myLengthBlock(other.myLengthBlock),
    myNums(std::move(other.myNums)),
    myDems(std::move(other.myDems)),
    myXs(std::move(other.myXs)),
    myYs(std::move(other.myYs)),
    myZs(std::move(other.myZs)),
    myXMissings(std::move(other.myXMissings)),
    myYMissings(std::move(other.myYMissings)),
    myZMissings(std::move(other.myZMissings)),
    myLMissings(std::move(other.myLMissings))
{
  other.myFile         = nullptr;
  other.myDataPosition = 0;
  other.myValueSize    = 0;
  other.myMissingSize  = 0;
  other.myValueAt      = 0;
  other.myMissingAt    = 0;
  other.myRLECounter   = 0;
  other.myXBlock       = 0;
  other.myYBlock       = 0;
  other.myZBlock       = 0;
  other.myLengthBlock  = 0;
}

FusionBinaryTable&
FusionBinaryTable::operator=(FusionBinaryTable&& other) noexcept
{
  if (this == &other) {
    return *this;
  }

  if (myFile != nullptr) {
    fclose(myFile);
    myFile = nullptr;
  }

  BinaryTable::operator=(std::move(other));
  myVersionID    = other.myVersionID;
  myMissingMode  = other.myMissingMode;
  myValueSize    = other.myValueSize;
  myMissingSize  = other.myMissingSize;
  myDataPosition = other.myDataPosition;
  myFilePath     = std::move(other.myFilePath);
  myFile         = other.myFile;
  myValueAt      = other.myValueAt;
  myMissingAt    = other.myMissingAt;
  myRLECounter   = other.myRLECounter;
  myXBlock       = other.myXBlock;
  myYBlock       = other.myYBlock;
  myZBlock       = other.myZBlock;
  myLengthBlock  = other.myLengthBlock;
  myNums         = std::move(other.myNums);
  myDems         = std::move(other.myDems);
  myXs           = std::move(other.myXs);
  myYs           = std::move(other.myYs);
  myZs           = std::move(other.myZs);
  myXMissings    = std::move(other.myXMissings);
  myYMissings    = std::move(other.myYMissings);
  myZMissings    = std::move(other.myZMissings);
  myLMissings    = std::move(other.myLMissings);

  other.myFile         = nullptr;
  other.myDataPosition = 0;
  other.myValueSize    = 0;
  other.myMissingSize  = 0;
  other.myValueAt      = 0;
  other.myMissingAt    = 0;
  other.myRLECounter   = 0;
  other.myXBlock       = 0;
  other.myYBlock       = 0;
  other.myZBlock       = 0;
  other.myLengthBlock  = 0;

  return *this;
}

void
FusionBinaryTable::rewind()
{
  if (myFile != nullptr) {
    fclose(myFile);
    myFile = nullptr;
  }
  myValueAt     = 0;
  myMissingAt   = 0;
  myRLECounter  = 0;
  myXBlock      = 0;
  myYBlock      = 0;
  myZBlock      = 0;
  myLengthBlock = 0;
}

void
FusionBinaryTable::getBlockLevels(std::vector<std::string>& levels) const
{
  // Level stack
  BinaryTable::getBlockLevels(levels);
  levels.push_back("F");
}

bool
FusionBinaryTable::readBlock(const std::string& path, FILE * fp)
{
  auto clearVectors = [this]() {
      myXs.clear();
      myYs.clear();
      myZs.clear();
      myNums.clear();
      myDems.clear();
      myXMissings.clear();
      myYMissings.clear();
      myZMissings.clear();
      myLMissings.clear();
      myValueSize   = 0;
      myMissingSize = 0;
    };

  rewind();
  clearVectors();
  myDataPosition = 0;
  myFilePath.clear();
  myVersionID = 0;

  // Blocks have to be ordered by magic string
  // If superclass was able to read its block, then...
  if (BinaryTable::readBlock(path, fp) &&
    matchBlockLevel(FusionBinaryTable::BLOCK_LEVEL))
  {
    // Adding a version number for future use
    if (!BinaryIO::read_type<size_t>(myVersionID, fp)) {
      fLogSevere("FusionBinaryTable: truncated header reading version in {}", path);
      return false;
    }
    if (myVersionID != Version) {
      fLogSevere("Error reading raw file.  Version is unknown {}", myVersionID);
      return false;
    }

    std::string radarName, typeName, units;
    long xBase = 0, yBase = 0;
    if (!BinaryIO::read_type<char>(myMissingMode, fp) ||
      !BinaryIO::read_string8(radarName, fp) ||
      !BinaryIO::read_string8(typeName, fp) ||
      !BinaryIO::read_string8(units, fp) ||
      !BinaryIO::read_type<long>(xBase, fp) ||
      !BinaryIO::read_type<long>(yBase, fp))
    {
      fLogSevere("FusionBinaryTable: truncated metadata header in {}", path);
      return false;
    }
    setString("Radarname", radarName);
    setString("Typename", typeName);
    setUnits(units);
    setLong("xBase", xBase);
    setLong("yBase", yBase);

    // LLH
    double lat = 0.0, lon = 0.0;
    float ht = 0.0f;
    if (!BinaryIO::read_type<double>(lat, fp) ||
      !BinaryIO::read_type<double>(lon, fp) ||
      !BinaryIO::read_type<float>(ht, fp))
    {
      fLogSevere("FusionBinaryTable: truncated location header in {}", path);
      return false;
    }
    setLocation(LLH(lat, lon, ht));

    // Time
    time_t t = 0;
    double f = 0.0;
    if (!BinaryIO::read_type<time_t>(t, fp) ||
      !BinaryIO::read_type<double>(f, fp))
    {
      fLogSevere("FusionBinaryTable: truncated timestamp header in {}", path);
      return false;
    }
    setTime(Time(t, f));

    // Read the sizes of the value/missing arrays
    if (!BinaryIO::read_type<size_t>(myValueSize, fp) ||
      !BinaryIO::read_type<size_t>(myMissingSize, fp))
    {
      fLogSevere("FusionBinaryTable: truncated size header in {}", path);
      myValueSize   = 0;
      myMissingSize = 0;
      return false;
    }

    // Validate payload sizes against overflow, max bound, and actual remaining file bytes
    if ((myValueSize > (kMaxFusionTableBytes / kValueRecordBytes)) ||
      (myMissingSize > (kMaxFusionTableBytes / kMissingRecordBytes)))
    {
      fLogSevere("FusionBinaryTable: corrupt record counts (values={}, missings={}) in {}",
        myValueSize, myMissingSize, path);
      myValueSize   = 0;
      myMissingSize = 0;
      return false;
    }
    const size_t valueBytes   = myValueSize * kValueRecordBytes;
    const size_t missingBytes = myMissingSize * kMissingRecordBytes;
    if (valueBytes > (kMaxFusionTableBytes - missingBytes)) {
      fLogSevere("FusionBinaryTable: combined payload exceeds 2 GiB limit in {}", path);
      myValueSize   = 0;
      myMissingSize = 0;
      return false;
    }
    const size_t neededBytes = valueBytes + missingBytes;
    const long remBytes      = BinaryIO::remainingFileBytes(fp);
    if ((remBytes >= 0) && (neededBytes > static_cast<size_t>(remBytes))) {
      fLogSevere("FusionBinaryTable: truncated file {} (need {} bytes, only {} remain)",
        path, neededBytes, remBytes);
      myValueSize   = 0;
      myMissingSize = 0;
      return false;
    }

    // If not streaming, store in our internal fields (which can be large),
    // otherwise record file position and stream on demand in get()
    if (!myStreamRead) {
      myDataPosition = 0;

      myXs.resize(myValueSize);
      myYs.resize(myValueSize);
      myZs.resize(myValueSize);
      myNums.resize(myValueSize);
      myDems.resize(myValueSize);
      myXMissings.resize(myMissingSize);
      myYMissings.resize(myMissingSize);
      myZMissings.resize(myMissingSize);
      myLMissings.resize(myMissingSize);

      for (size_t i = 0; i < myValueSize; ++i) {
        if (!BinaryIO::read_type<short>(myXs[i], fp) ||
          !BinaryIO::read_type<short>(myYs[i], fp) ||
          !BinaryIO::read_type<char>(myZs[i], fp) ||
          !BinaryIO::read_type<float>(myNums[i], fp) ||
          !BinaryIO::read_type<float>(myDems[i], fp))
        {
          fLogSevere("FusionBinaryTable: short read on value row {} of {} in {}", i, myValueSize, path);
          clearVectors();
          return false;
        }
      }
      for (size_t i = 0; i < myMissingSize; ++i) {
        if (!BinaryIO::read_type<short>(myXMissings[i], fp) ||
          !BinaryIO::read_type<short>(myYMissings[i], fp) ||
          !BinaryIO::read_type<char>(myZMissings[i], fp) ||
          !BinaryIO::read_type<short>(myLMissings[i], fp))
        {
          fLogSevere("FusionBinaryTable: short read on missing row {} of {} in {}", i, myMissingSize, path);
          clearVectors();
          return false;
        }
      }
    } else {
      myDataPosition = ftell(fp);
      if ((myDataPosition < 1) || path.empty()) {
        fLogSevere("FusionBinaryTable: invalid stream data offset {} or empty path '{}'", myDataPosition, path);
        myDataPosition = 0;
        myValueSize    = 0;
        myMissingSize  = 0;
        return false;
      }
      myFilePath = path;
    }
    return true;
  }
  return false;
} // FusionBinaryTable::readBlock

bool
FusionBinaryTable::get(float& n, float& d, short& x, short& y, short& z)
{
  // -------------------------------------------------------------------------
  // Case 1: Non-streaming (in-memory) mode — myDataPosition == 0
  // -------------------------------------------------------------------------
  if (myDataPosition < 1) {
    const size_t availValues = std::min({
      myXs.size(), myYs.size(), myZs.size(), myNums.size(), myDems.size()
    });
    if (myValueAt < availValues) {
      x = myXs[myValueAt];
      y = myYs[myValueAt];
      z = static_cast<short>(myZs[myValueAt]);
      n = myNums[myValueAt];
      d = myDems[myValueAt];
      myValueAt++;
      return true;
    }

    const size_t availMissings = std::min({
      myXMissings.size(), myYMissings.size(), myZMissings.size(), myLMissings.size()
    });
    while (myMissingAt < availMissings) {
      if (myRLECounter == 0) {
        myXBlock      = myXMissings[myMissingAt];
        myYBlock      = myYMissings[myMissingAt];
        myZBlock      = myZMissings[myMissingAt];
        myLengthBlock = myLMissings[myMissingAt];
        if (myLengthBlock <= 0) {
          // Skip degenerate/corrupt 0- or negative-length RLE run
          myMissingAt++;
          continue;
        }
      }
      n = Constants::MissingData;
      d = 1.0f;
      x = static_cast<short>(myXBlock + static_cast<int>(myRLECounter));
      y = myYBlock;
      z = static_cast<short>(myZBlock);

      myRLECounter++;
      if (myRLECounter >= static_cast<size_t>(myLengthBlock)) {
        myRLECounter = 0;
        myMissingAt++;
      }
      return true;
    }
    return false;
  }

  // -------------------------------------------------------------------------
  // Case 2: Streaming (on-disk) mode — myDataPosition >= 1
  // -------------------------------------------------------------------------
  if (myFile == nullptr) {
    if ((myValueAt >= myValueSize) && (myMissingAt >= myMissingSize)) {
      return false;
    }
    myFile = fopen(myFilePath.c_str(), "rb");
    if (myFile == nullptr) {
      fLogSevere("FusionBinaryTable: unable to open '{}' for streaming", myFilePath);
      return false;
    }
    if (fseek(myFile, myDataPosition, SEEK_SET) != 0) {
      fLogSevere("Couldn't read at position {} in {}...", myDataPosition, myFilePath);
      fclose(myFile);
      myFile = nullptr;
      return false;
    }
  }

  // First read the non-missing values...
  if (myValueAt < myValueSize) {
    char zc = 0;
    if (!BinaryIO::read_type<short>(x, myFile) ||
      !BinaryIO::read_type<short>(y, myFile) ||
      !BinaryIO::read_type<char>(zc, myFile) ||
      !BinaryIO::read_type<float>(n, myFile) ||
      !BinaryIO::read_type<float>(d, myFile))
    {
      fLogSevere("FusionBinaryTable: short read during streaming value {} of {} in {}",
        myValueAt, myValueSize, myFilePath);
      fclose(myFile);
      myFile = nullptr;
      return false;
    }
    z = static_cast<short>(zc);
    myValueAt++;
    return true;
  }

  // ...then read the missing values from RLE arrays and expand
  while (myMissingAt < myMissingSize) {
    if (myRLECounter == 0) {
      if (!BinaryIO::read_type<short>(myXBlock, myFile) ||
        !BinaryIO::read_type<short>(myYBlock, myFile) ||
        !BinaryIO::read_type<char>(myZBlock, myFile) ||
        !BinaryIO::read_type<short>(myLengthBlock, myFile))
      {
        fLogSevere("FusionBinaryTable: short read during streaming missing {} of {} in {}",
          myMissingAt, myMissingSize, myFilePath);
        fclose(myFile);
        myFile = nullptr;
        return false;
      }
      if (myLengthBlock <= 0) {
        // Skip degenerate/corrupt 0- or negative-length RLE run
        myMissingAt++;
        continue;
      }
    }
    n = Constants::MissingData;
    d = 1.0f; // doesn't matter weighted average ignores missing
    x = static_cast<short>(myXBlock + static_cast<int>(myRLECounter));
    y = myYBlock;
    z = static_cast<short>(myZBlock);

    myRLECounter++;
    if (myRLECounter >= static_cast<size_t>(myLengthBlock)) {
      myRLECounter = 0;
      myMissingAt++;
    }
    return true;
  }

  // Nothing left...close file
  fclose(myFile);
  myFile = nullptr;
  return false;
} // FusionBinaryTable::get

bool
FusionBinaryTable::writeBlock(FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }
  if (BinaryTable::writeBlock(fp)) {
    std::string radarName, typeName, units;
    getString("Radarname", radarName);
    getString("Typename", typeName);
    units = getUnits();
    long xBase = 0, yBase = 0;
    getLong("xBase", xBase);
    getLong("yBase", yBase);

    LLH center = getLocation();
    Time t     = getTime();

    myValueSize = std::min({
      myXs.size(), myYs.size(), myZs.size(), myNums.size(), myDems.size()
    });
    myMissingSize = std::min({
      myXMissings.size(), myYMissings.size(), myZMissings.size(), myLMissings.size()
    });

    bool ok = true;
    ok = ok && BinaryIO::write_type<size_t>(myVersionID, fp);
    ok = ok && BinaryIO::write_type<char>(myMissingMode, fp);
    ok = ok && BinaryIO::write_string8(radarName, fp);
    ok = ok && BinaryIO::write_string8(typeName, fp);
    ok = ok && BinaryIO::write_string8(units, fp);
    ok = ok && BinaryIO::write_type<long>(xBase, fp);
    ok = ok && BinaryIO::write_type<long>(yBase, fp);

    // Write LLH
    ok = ok && BinaryIO::write_type<double>(center.getLatitudeDeg(), fp);
    ok = ok && BinaryIO::write_type<double>(center.getLongitudeDeg(), fp);
    ok = ok && BinaryIO::write_type<float>(center.getHeightKM(), fp);

    // Write Time
    ok = ok && BinaryIO::write_type<time_t>(t.getSecondsSinceEpoch(), fp);
    ok = ok && BinaryIO::write_type<double>(t.getFractional(), fp);

    // Write the sizes of the value/missing arrays
    ok = ok && BinaryIO::write_type<size_t>(myValueSize, fp);
    ok = ok && BinaryIO::write_type<size_t>(myMissingSize, fp);

    for (size_t i = 0; ok && (i < myValueSize); ++i) {
      ok = ok && BinaryIO::write_type<short>(myXs[i], fp);
      ok = ok && BinaryIO::write_type<short>(myYs[i], fp);
      ok = ok && BinaryIO::write_type<char>(myZs[i], fp);
      ok = ok && BinaryIO::write_type<float>(myNums[i], fp);
      ok = ok && BinaryIO::write_type<float>(myDems[i], fp);
    }
    for (size_t i = 0; ok && (i < myMissingSize); ++i) {
      ok = ok && BinaryIO::write_type<short>(myXMissings[i], fp);
      ok = ok && BinaryIO::write_type<short>(myYMissings[i], fp);
      ok = ok && BinaryIO::write_type<char>(myZMissings[i], fp);
      ok = ok && BinaryIO::write_type<short>(myLMissings[i], fp);
    }

    if (!ok) {
      fLogSevere("FusionBinaryTable: I/O error writing block");
    }
    return ok;
  }
  return false;
} // FusionBinaryTable::writeBlock

// ------------------------------------------------------------------------
// Introspection Implementation
// ------------------------------------------------------------------------

std::vector<BinaryTable::TableInfo>
FusionBinaryTable::getTableInfo()
{
  std::vector<TableInfo> info;

  // Table 1: Valid Data
  TableInfo dataTable;

  dataTable.name        = "Data";
  dataTable.size        = (myDataPosition > 0) ? myValueSize : myXs.size();
  dataTable.columnNames = { "X", "Y", "Z", "N", "D" };
  dataTable.columnTypes = { "short", "short", "char", "float", "float" };
  dataTable.columnUnits = { "index", "index", "index", "sum", "weight_sum" };
  info.push_back(dataTable);

  // Table 2: Missing Data (RLE)
  TableInfo missingTable;

  missingTable.name        = "MissingData";
  missingTable.size        = (myDataPosition > 0) ? myMissingSize : myXMissings.size();
  missingTable.columnNames = { "Xm", "Ym", "Zm", "Lm" };
  missingTable.columnTypes = { "short", "short", "char", "short" };
  missingTable.columnUnits = { "index", "index", "index", "run_length" };
  info.push_back(missingTable);

  return info;
}

std::vector<float>
FusionBinaryTable::getFloatVector(const std::string& name)
{
  if (name == "N") { return myNums; }
  if (name == "D") { return myDems; }
  return std::vector<float>();
}

std::vector<short>
FusionBinaryTable::getShortVector(const std::string& name)
{
  if (name == "X") { return myXs; }
  if (name == "Y") { return myYs; }
  if (name == "Xm") { return myXMissings; }
  if (name == "Ym") { return myYMissings; }
  if (name == "Lm") { return myLMissings; }
  return std::vector<short>();
}

std::vector<char>
FusionBinaryTable::getCharVector(const std::string& name)
{
  if (name == "Z") { return myZs; }
  if (name == "Zm") { return myZMissings; }
  return std::vector<char>();
}
