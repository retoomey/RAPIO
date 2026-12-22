#include "rBinaryTable.h"

#include "rError.h"
#include "rBinaryIO.h"
#include "rStrings.h"

#include <iomanip>

using namespace rapio;
using namespace std;

// Out-of-line definition for C++14 ODR compatibility if address/reference is ever taken
constexpr size_t BinaryTable::BLOCK_LEVEL;

BinaryTable::BinaryTable() : myRowSize(0), myLastFileVersion(0)
{
  setDataType("BinaryTable");
  // Current the default write for all binary tables is raw which makes sense
  setReadFactory("raw");
}

void
BinaryTable::addColumn(std::string_view name, std::string_view units,
  const std::vector<std::string>& data)
{
  GenericColumn c;

  c.name    = name;
  c.units   = units;
  c.type    = "string";
  c.strings = data;
  myColumns.push_back(std::move(c));
  if (data.size() > myRowSize) { myRowSize = data.size(); }
}

void
BinaryTable::addColumn(std::string_view name, std::string_view units,
  const std::vector<float>& data)
{
  GenericColumn c;

  c.name   = name;
  c.units  = units;
  c.type   = "float";
  c.floats = data;
  myColumns.push_back(std::move(c));
  if (data.size() > myRowSize) { myRowSize = data.size(); }
}

void
BinaryTable::addColumn(std::string_view name, std::string_view units,
  const std::vector<unsigned short>& data)
{
  GenericColumn c;

  c.name    = name;
  c.units   = units;
  c.type    = "ushort";
  c.ushorts = data;
  myColumns.push_back(std::move(c));
  if (data.size() > myRowSize) { myRowSize = data.size(); }
}

void
BinaryTable::addColumn(std::string_view name, std::string_view units,
  const std::vector<unsigned char>& data)
{
  GenericColumn c;

  c.name   = name;
  c.units  = units;
  c.type   = "uchar";
  c.uchars = data;
  myColumns.push_back(std::move(c));
  if (data.size() > myRowSize) { myRowSize = data.size(); }
}

int
BinaryTable::findColumn(std::string_view name) const
{
  const size_t size = myColumns.size();

  for (size_t i = 0; i < size; ++i) {
    if (myColumns[i].name == name) { return (static_cast<int>(i)); }
  }
  return (-1);
}

std::vector<BinaryTable::TableInfo>
BinaryTable::getTableInfo()
{
  std::vector<TableInfo> info;
  TableInfo i;

  i.name = "rows"; // First 'collection' of data called rows
  i.size = myRowSize;

  const size_t size = myColumns.size();

  for (size_t c = 0; c < size; ++c) {
    i.columnNames.push_back(myColumns[c].name);
    i.columnUnits.push_back(myColumns[c].units);
    i.columnTypes.push_back(myColumns[c].type);
  }
  info.push_back(i);
  return (info);
}

std::vector<std::string>
BinaryTable::getStringVector(const std::string& name)
{
  const int at = findColumn(name);

  if ((at >= 0) && (myColumns[at].type == "string")) {
    return (myColumns[at].strings);
  }
  return (std::vector<std::string>());
}

std::vector<float>
BinaryTable::getFloatVector(const std::string& name)
{
  const int at = findColumn(name);

  if ((at >= 0) && (myColumns[at].type == "float")) {
    return (myColumns[at].floats);
  }
  return (std::vector<float>());
}

std::vector<unsigned char>
BinaryTable::getUCharVector(const std::string& name)
{
  const int at = findColumn(name);

  if ((at >= 0) && (myColumns[at].type == "uchar")) {
    return (myColumns[at].uchars);
  }
  return (std::vector<unsigned char>());
}

std::vector<unsigned short>
BinaryTable::getUShortVector(const std::string& name)
{
  const int at = findColumn(name);

  if ((at >= 0) && (myColumns[at].type == "ushort")) {
    return (myColumns[at].ushorts);
  }
  return (std::vector<unsigned short>());
}

void
BinaryTable::getBlockLevels(std::vector<std::string>& levels) const
{
  // The root level...every binary file will have this
  // Subclasses should call this and then append their own unique block level
  levels.push_back("W2");
}

size_t
BinaryTable::getVersion() const
{
  // Version number to change on major changes.  Subclasses
  // can use to verify readability.
  return (1); // Version 1 Jan 2018
}

size_t
BinaryTable::getLastFileVersion() const
{
  // Version number of last read file.  Subclasses could use this
  // to handle older version for compatibility.
  return (myLastFileVersion);
}

bool
BinaryTable::canHandleVersion(size_t version) const
{
  const size_t ourVersion = getVersion();

  if (version > ourVersion) {
    return (false);
  }
  return (true);
}

bool
BinaryTable::matchBlockLevel(size_t level) const
{
  // Virtual.  Get the FULL available block level stack
  // based on current subclass we are
  std::vector<std::string> classLevels;

  getBlockLevels(classLevels);

  // We need to match every one up to the level we ask for...
  const size_t classLevelSize = classLevels.size();
  const size_t fileLevelSize  = myLastFileBlockLevels.size();

  if ((level == 0) || (level > fileLevelSize) || (level > classLevelSize)) {
    return false;
  }

  // Match every level top down (level is 1-based; check indices [0..level-1]).
  for (size_t i = 0; i < level; ++i) {
    if (classLevels[i] != myLastFileBlockLevels[i]) {
      return false;
    }
  }
  return true;
}

void
BinaryTable::blockLevelsToMagic(
  const std::vector<std::string>& levels,
  std::string                   & magic)
{
  const size_t aSize = levels.size();

  std::stringstream s;

  for (size_t i = 0; i < aSize; i++) {
    s << levels[i];

    if (i != aSize - 1) {
      s << "-";
    }
  }
  magic = s.str();
}

void
BinaryTable::magicToBlockLevels(
  std::string_view        source,
  std::vector<std::string>& blocks)
{
  blocks.clear();
  // We might read a bad file and have some crazy string...so we'll
  // do some sanity first...
  if (source.size() > 1000) {
    fLogSevere("Magic string for file seems suspicious, probably bad data...");
  } else {
    Strings::split(source, '-', &blocks);
  }
}

bool
BinaryTable::readBlock(const std::string& /*path*/, FILE * fp)
{
  myLastFileBlockLevels.clear();
  myLastFileVersion = 0;

  if (fp == nullptr) {
    fLogSevere("BinaryTable: null FILE* passed to readBlock");
    return false;
  }

  // 1. Read the magic marker name...
  std::string disk_magic;

  if (!BinaryIO::read_string8(disk_magic, fp)) {
    fLogSevere("BinaryTable: failed to read magic header");
    return false;
  }
  magicToBlockLevels(disk_magic, myLastFileBlockLevels);

  // Check block level...this is the base class, so
  // every raw file MUST have our level (The "W2-" part basically)
  // and also a bad file, etc would catch here quickly
  if (!matchBlockLevel(BinaryTable::BLOCK_LEVEL)) {
    fLogSevere("This file doesn't have a marker as a WDSS2 raw file");
    return false;
  }

  // 2. Read the file version number...
  size_t file_version = 0;

  if (!BinaryIO::read_type<size_t>(file_version, fp)) {
    fLogSevere("BinaryTable: truncated header reading version");
    return false;
  }
  myLastFileVersion = file_version;

  // Check the file version number....
  if (!canHandleVersion(file_version)) {
    const size_t ourVersion = getVersion();
    fLogSevere(
      "Trying to read a binary file with version number {} while is too new vs our version of {}. You need a newer build", file_version,
      ourVersion);
    return false;
  }

  // Get the full data type (specialization)
  if (!BinaryIO::read_string8(myDataType, fp)) {
    fLogSevere("BinaryTable: truncated header reading data type");
    myLastFileVersion = 0;
    return false;
  }

  return true;
} // BinaryTable::readBlock

bool
BinaryTable::writeBlock(FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }

  // 1. Write the magic marker name...
  std::string magic;
  std::vector<std::string> classLevels;

  getBlockLevels(classLevels); // Virtual so full subclass name
  blockLevelsToMagic(classLevels, magic);
  if (!BinaryIO::write_string8(magic, fp)) {
    return false;
  }

  // 2. Write the file version number...
  const size_t version = getVersion();

  if (!BinaryIO::write_type<size_t>(version, fp)) {
    return false;
  }

  // 3. Write a data type always.  We can use this to create the
  // proper class on read.  Makes the whole block thing kinda silly
  // but we need to be able to back read MRMS at least for now
  // "Toomey was here" still in MRMS, we'll assume RObsBinaryTable;
  if (!BinaryIO::write_string8(myDataType, fp)) {
    return false;
  }

  return true;
}
