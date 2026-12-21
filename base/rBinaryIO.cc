#include "rBinaryIO.h"
#include "rDataFilter.h"

#include <rError.h>
#include <rOS.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

using namespace rapio;
using namespace std;

namespace {
void
gzReadExact(gzFile gz, void * dst, size_t totalBytes)
{
  if (gz == nullptr) {
    throw std::runtime_error("GzipFileStreamBuffer: null gzFile");
  }
  auto * out       = static_cast<unsigned char *>(dst);
  size_t remaining = totalBytes;
  constexpr size_t MAX_CHUNK = static_cast<size_t>(std::numeric_limits<int>::max());

  while (remaining > 0) {
    const unsigned int chunk =
      static_cast<unsigned int>(std::min<size_t>(remaining, MAX_CHUNK));
    const int n = gzread(gz, out, chunk);
    if (n <= 0) {
      throw std::runtime_error("Failed to read from gzip stream (EOF or I/O error)");
    }
    out       += static_cast<size_t>(n);
    remaining -= static_cast<size_t>(n);
  }
}

void
gzWriteExact(gzFile gz, const void * src, size_t totalBytes)
{
  if (gz == nullptr) {
    throw std::runtime_error("GzipFileStreamBuffer: null gzFile");
  }
  const auto * in  = static_cast<const unsigned char *>(src);
  size_t remaining = totalBytes;
  constexpr size_t MAX_CHUNK = static_cast<size_t>(std::numeric_limits<int>::max());

  while (remaining > 0) {
    const unsigned int chunk =
      static_cast<unsigned int>(std::min<size_t>(remaining, MAX_CHUNK));
    const int n = gzwrite(gz, in, chunk);
    if (n <= 0) {
      throw std::runtime_error("Failed to write to gzip stream");
    }
    in        += static_cast<size_t>(n);
    remaining -= static_cast<size_t>(n);
  }
}
} // namespace

bool
FileStreamBuffer::seek(size_t position)
{
  if ((file == nullptr) || (position > static_cast<size_t>(std::numeric_limits<long>::max()))) {
    return false;
  }
  return (fseek(file, static_cast<long>(position), SEEK_SET) == 0);
}

bool
GzipFileStreamBuffer::seek(size_t position)
{
  if ((gzfile == nullptr) || (position > static_cast<size_t>(std::numeric_limits<z_off_t>::max()))) {
    return false;
  }
  return (gzseek(gzfile, static_cast<z_off_t>(position), SEEK_SET) != -1);
}

bool
MemoryStreamBuffer::seek(size_t position)
{
  if (position > myData.size()) {
    return false;
  }
  myMarker = position;
  return true;
}

size_t
FileStreamBuffer::tell() const
{
  if (file == nullptr) {
    return 0;
  }
  const long pos = ftell(file);

  if (pos < 0) {
    throw std::runtime_error("FileStreamBuffer::tell failed");
  }
  return static_cast<size_t>(pos);
}

size_t
GzipFileStreamBuffer::tell() const
{
  if (gzfile == nullptr) {
    return 0;
  }
  const z_off_t pos = gztell(gzfile);

  if (pos < 0) {
    throw std::runtime_error("GzipFileStreamBuffer::tell failed");
  }
  return static_cast<size_t>(pos);
}

size_t
MemoryStreamBuffer::tell() const
{
  return myMarker;
}

void
FileStreamBuffer::backward(size_t count)
{
  if (file == nullptr) {
    return;
  }
  long currentPos = ftell(file);

  if (currentPos == -1) {
    return; // Error: Failed to get current position
  }

  long newPos = 0;

  if (count < static_cast<size_t>(currentPos)) {
    newPos = currentPos - static_cast<long>(count);
  }

  if (fseek(file, newPos, SEEK_SET) != 0) {
    throw std::runtime_error("FileStreamBuffer::backward seek failed");
  }
}

void
GzipFileStreamBuffer::backward(size_t count)
{
  if (gzfile == nullptr) {
    return;
  }
  z_off_t currentPos = gztell(gzfile);

  if (currentPos == -1) {
    return; // Error: Failed to get current position
  }

  z_off_t newPos = 0;

  if (count < static_cast<size_t>(currentPos)) {
    newPos = currentPos - static_cast<z_off_t>(count);
  }

  if (gzseek(gzfile, newPos, SEEK_SET) == -1) {
    throw std::runtime_error("GzipFileStreamBuffer::backward seek failed");
  }
}

void
MemoryStreamBuffer::backward(size_t count)
{
  if (count >= myMarker) {
    myMarker = 0;
  } else {
    myMarker -= count;
  }
}

void
FileStreamBuffer::forward(size_t count)
{
  if (file == nullptr) {
    return;
  }
  long currentPos = ftell(file);

  if (currentPos == -1) {
    return; // Error: Failed to get current position
  }

  if (count > static_cast<size_t>(std::numeric_limits<long>::max() - currentPos)) {
    throw std::out_of_range("FileStreamBuffer::forward offset overflow");
  }
  long newPos = currentPos + static_cast<long>(count);

  if (fseek(file, newPos, SEEK_SET) != 0) {
    throw std::runtime_error("FileStreamBuffer::forward seek failed");
  }
}

void
GzipFileStreamBuffer::forward(size_t count)
{
  if (gzfile == nullptr) {
    return;
  }
  z_off_t currentPos = gztell(gzfile);

  if (currentPos == -1) {
    return; // Error: Failed to get current position
  }

  if (count > static_cast<size_t>(std::numeric_limits<z_off_t>::max() - currentPos)) {
    throw std::out_of_range("GzipFileStreamBuffer::forward offset overflow");
  }
  z_off_t newPos = currentPos + static_cast<z_off_t>(count);

  if (gzseek(gzfile, newPos, SEEK_SET) == -1) {
    throw std::runtime_error("GzipFileStreamBuffer::forward seek failed");
  }
}

void
MemoryStreamBuffer::forward(size_t count)
{
  ensureAvailable(count);
  myMarker += count;
}

int
FileStreamBuffer::readInt()
{
  int temp = 0;

  if ((file == nullptr) || (fread(&temp, sizeof(int), 1, file) != 1)) {
    throw std::runtime_error("Failed to read int from file stream (EOF or I/O error)");
  }
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
FileStreamBuffer::writeInt(int i)
{
  int temp = i;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  if ((file == nullptr) || (fwrite(&temp, sizeof(int), 1, file) != 1)) {
    throw std::runtime_error("Failed to write int to file stream");
  }
}

short
FileStreamBuffer::readShort()
{
  short temp = 0;

  if ((file == nullptr) || (fread(&temp, sizeof(short), 1, file) != 1)) {
    throw std::runtime_error("Failed to read short from file stream (EOF or I/O error)");
  }
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
FileStreamBuffer::writeShort(short s)
{
  short temp = s;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  if ((file == nullptr) || (fwrite(&temp, sizeof(short), 1, file) != 1)) {
    throw std::runtime_error("Failed to write short to file stream");
  }
}

float
FileStreamBuffer::readFloat()
{
  float temp = 0.0f;

  if ((file == nullptr) || (fread(&temp, sizeof(float), 1, file) != 1)) {
    throw std::runtime_error("Failed to read float from file stream (EOF or I/O error)");
  }
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
FileStreamBuffer::writeFloat(float f)
{
  float temp = f;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  if ((file == nullptr) || (fwrite(&temp, sizeof(float), 1, file) != 1)) {
    throw std::runtime_error("Failed to write float to file stream");
  }
}

long
FileStreamBuffer::bytesRemaining()
{
  return BinaryIO::remainingFileBytes(file);
}

int
GzipFileStreamBuffer::readInt()
{
  int temp = 0;

  gzReadExact(gzfile, &temp, sizeof(int));
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
GzipFileStreamBuffer::writeInt(int i)
{
  int temp = i;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  gzWriteExact(gzfile, &temp, sizeof(int));
}

short
GzipFileStreamBuffer::readShort()
{
  short temp = 0;

  gzReadExact(gzfile, &temp, sizeof(short));
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
GzipFileStreamBuffer::writeShort(short s)
{
  short temp = s;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  gzWriteExact(gzfile, &temp, sizeof(short));
}

float
GzipFileStreamBuffer::readFloat()
{
  float temp = 0.0f;

  gzReadExact(gzfile, &temp, sizeof(float));
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
GzipFileStreamBuffer::writeFloat(float f)
{
  float temp = f;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  gzWriteExact(gzfile, &temp, sizeof(float));
}

int
MemoryStreamBuffer::readInt()
{
  ensureAvailable(sizeof(int));
  int temp = 0;

  std::memcpy(&temp, myData.data() + myMarker, sizeof(int));
  myMarker += sizeof(int);
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  return temp;
}

void
MemoryStreamBuffer::writeInt(int i)
{
  makeSpace(sizeof(int));

  int temp = i;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  std::memcpy(myData.data() + myMarker, &temp, sizeof(int));
  myMarker += sizeof(int);
}

short
MemoryStreamBuffer::readShort()
{
  ensureAvailable(sizeof(short));
  short temp = 0;

  std::memcpy(&temp, myData.data() + myMarker, sizeof(short));
  myMarker += sizeof(short);
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));

  return temp;
}

float
MemoryStreamBuffer::readFloat()
{
  ensureAvailable(sizeof(float));
  float temp = 0.0f;

  std::memcpy(&temp, myData.data() + myMarker, sizeof(float));
  myMarker += sizeof(float);
  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));

  return temp;
}

void
MemoryStreamBuffer::writeFloat(float f)
{
  makeSpace(sizeof(float));

  float temp = f;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  std::memcpy(myData.data() + myMarker, &temp, sizeof(float));
  myMarker += sizeof(float);
}

void
MemoryStreamBuffer::writeShort(short s)
{
  makeSpace(sizeof(short));

  short temp = s;

  ON_ENDIAN_DIFF(myDataBigEndian, OS::byteswap(temp));
  std::memcpy(myData.data() + myMarker, &temp, sizeof(short));
  myMarker += sizeof(short);
}

char
FileStreamBuffer::readChar()
{
  char ch = 0;

  if ((file == nullptr) || (fread(&ch, sizeof(char), 1, file) != 1)) {
    throw std::runtime_error("Failed to read char from file stream (EOF or I/O error)");
  }
  return ch;
}

void
FileStreamBuffer::writeChar(char c)
{
  if ((file == nullptr) || (fwrite(&c, sizeof(char), 1, file) != 1)) {
    throw std::runtime_error("Failed to write char to file stream");
  }
}

std::string
FileStreamBuffer::readString(size_t length)
{
  if (length == 0) {
    return { };
  }
  if (file == nullptr) {
    throw std::runtime_error("FileStreamBuffer::readString: null FILE*");
  }
  std::string name(length, '\0'); // Allocate exact size

  if (fread(&name[0], 1, length, file) != length) {
    throw std::runtime_error("Failed to read string from file stream (EOF or I/O error)");
  }

  // Find first null terminator in read portion
  auto pos = std::find(name.begin(), name.end(), '\0');

  // Trim string to before null terminator if found
  name.resize(std::distance(name.begin(), pos));
  return name;
}

void
FileStreamBuffer::writeString(const std::string& c, size_t upto)
{
  if (file == nullptr) {
    throw std::runtime_error("FileStreamBuffer::writeString: null FILE*");
  }
  size_t toWrite = std::min<size_t>(c.size(), upto);

  if ((toWrite > 0) && (fwrite(c.data(), 1, toWrite, file) != toWrite)) {
    throw std::runtime_error("Failed to write string data to file: Short write or I/O error.");
  }

  // Pad with nulls if string is shorter than `upto`
  if (toWrite < upto) {
    size_t pad = upto - toWrite;
    static const char zeros[16] = { }; // small zero buffer

    while (pad > 0) {
      size_t chunk = std::min<size_t>(pad, sizeof(zeros));
      if (fwrite(zeros, 1, chunk, file) != chunk) {
        throw std::runtime_error("Failed to write null padding to file: Short write or I/O error.");
      }
      pad -= chunk;
    }
  }
}

void
FileStreamBuffer::readVector(void * data, size_t size)
{
  if (size == 0) {
    return;
  }
  if ((file == nullptr) || (data == nullptr)) {
    throw std::runtime_error("FileStreamBuffer::readVector: null stream or destination");
  }
  size_t bytesRead = fread(data, 1, size, file);

  if (bytesRead != size) {
    throw std::runtime_error("Failed to read vector from file stream");
  }
}

void
FileStreamBuffer::writeVector(const void * data, size_t size)
{
  if (size == 0) {
    return;
  }
  if ((file == nullptr) || (data == nullptr)) {
    throw std::runtime_error("FileStreamBuffer::writeVector: null stream or source");
  }
  if (fwrite(data, 1, size, file) != size) {
    throw std::runtime_error("Failed to write vector to file stream");
  }
}

char
GzipFileStreamBuffer::readChar()
{
  char ch = 0;

  gzReadExact(gzfile, &ch, sizeof(char));
  return ch;
}

void
GzipFileStreamBuffer::writeChar(char c)
{
  gzWriteExact(gzfile, &c, sizeof(char));
}

std::string
GzipFileStreamBuffer::readString(size_t length)
{
  if (length == 0) {
    return { };
  }
  if (length > static_cast<size_t>(std::numeric_limits<int>::max())) {
    throw std::length_error("GzipFileStreamBuffer::readString length exceeds INT_MAX");
  }
  std::string name(length, '\0'); // Pre-allocate buffer

  gzReadExact(gzfile, &name[0], length);

  // Trim at first null terminator
  auto pos = std::find(name.begin(), name.end(), '\0');

  name.resize(std::distance(name.begin(), pos));
  return name;
}

void
GzipFileStreamBuffer::writeString(const std::string& c, size_t upto)
{
  size_t toWrite = std::min(c.size(), upto);

  if (toWrite > 0) {
    gzWriteExact(gzfile, c.data(), toWrite);
  }

  // Optionally pad with nulls if needed
  if (toWrite < upto) {
    size_t pad = upto - toWrite;
    static const char zeros[16] = { };

    while (pad > 0) {
      size_t chunk = std::min(pad, sizeof(zeros));
      gzWriteExact(gzfile, zeros, chunk);
      pad -= chunk;
    }
  }
}

void
GzipFileStreamBuffer::readVector(void * data, size_t size)
{
  if (size == 0) {
    return;
  }
  if (data == nullptr) {
    throw std::runtime_error("GzipFileStreamBuffer::readVector: null destination");
  }
  gzReadExact(gzfile, data, size);
}

void
GzipFileStreamBuffer::writeVector(const void * data, size_t size)
{
  if (size == 0) {
    return;
  }
  if (data == nullptr) {
    throw std::runtime_error("GzipFileStreamBuffer::writeVector: null source");
  }
  gzWriteExact(gzfile, data, size);
}

char
MemoryStreamBuffer::readChar()
{
  ensureAvailable(sizeof(char));
  char ch = myData[myMarker++];

  return ch;
}

void
MemoryStreamBuffer::writeChar(char c)
{
  makeSpace(sizeof(char));
  myData[myMarker++] = c;
}

std::string
MemoryStreamBuffer::readString(size_t length)
{
  ensureAvailable(length);
  if (length == 0) {
    return { };
  }

  // Read `length` bytes from the memory buffer
  std::string result(length, '\0');

  std::memcpy(&result[0], myData.data() + myMarker, length);

  // Advance the marker
  myMarker += length;

  // Find the first occurrence of '\0' within the read portion
  auto pos = std::find(result.begin(), result.end(), '\0');

  // Resize the string to remove any trailing zero bytes
  if (pos != result.end()) {
    result.resize(std::distance(result.begin(), pos));
  }

  return result;
}

void
MemoryStreamBuffer::writeString(const std::string& c, size_t length)
{
  if (length == 0) {
    return;
  }
  makeSpace(length); // Check if we can write 'length' bytes

  // 1. Determine the number of characters to copy from the string
  size_t toCopy = std::min(c.size(), length);

  // 2. Copy the string content
  if (toCopy > 0) {
    std::memcpy(myData.data() + myMarker, c.data(), toCopy);
  }

  // 3. Pad with null characters if the string is shorter than 'length'
  if (toCopy < length) {
    size_t padding = length - toCopy;
    std::memset(myData.data() + myMarker + toCopy, '\0', padding);
  }

  // 4. Advance the marker by the fixed length
  myMarker += length;
}

void
MemoryStreamBuffer::readVector(void * data, size_t size)
{
  if (size == 0) {
    return;
  }
  if (data == nullptr) {
    throw std::runtime_error("MemoryStreamBuffer::readVector: null destination");
  }
  ensureAvailable(size); // Check if 'size' bytes are available for reading

  // Copy 'size' bytes from the memory buffer at 'marker' to the external buffer 'data'
  std::memcpy(data, myData.data() + myMarker, size);

  // Advance the marker
  myMarker += size;
}

void
MemoryStreamBuffer::writeVector(const void * data, size_t size)
{
  if (size == 0) {
    return;
  }
  if (data == nullptr) {
    throw std::runtime_error("MemoryStreamBuffer::writeVector: null source");
  }
  makeSpace(size); // Check if we have space to write 'size' bytes

  // Copy 'size' bytes from the external buffer 'data' to the memory buffer at 'marker'
  std::memcpy(myData.data() + myMarker, data, size);

  // Advance the marker
  myMarker += size;
}

// FIXME: We could generalize to take a passed filter
MemoryStreamBuffer
MemoryStreamBuffer::readBZIP2()
{
  std::vector<char> destination;

  try{
    BZIP2DataFilter bz2;
    bz2.apply(myData, destination, tell(), 0);
    // fLogInfo("Destination size {} to {}", data.size(), destination.size());
  }catch (std::exception& e) {
    fLogSevere("BZIP2 uncompress Failed: {}", e.what());
  }
  MemoryStreamBuffer mm(std::move(destination));

  setSameEndian(mm);
  return mm; // Removed std::move to allow copy elision / NRVO
}

MemoryStreamBuffer
MemoryStreamBuffer::writeBZIP2()
{
  std::vector<char> destination;

  try{
    BZIP2DataFilter bz2;
    bz2.reverse(myData, destination, 0, 0);
    // fLogInfo("Source size {} and {}", data.size(), destination.size());
  }catch (std::exception& e) {
    fLogSevere("BZIP2 compression failed: {}", e.what());
  }

  MemoryStreamBuffer mm(std::move(destination));

  setSameEndian(mm);
  return mm; // Removed std::move to allow copy elision / NRVO
}

void
StreamBuffer::setSameEndian(StreamBuffer& m)
{
  m.myDataBigEndian = myDataBigEndian;
}

bool
BinaryIO::write_string16(const std::string& s, FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }
  size_t lenlong = s.size();

  if (lenlong > 65535) { lenlong = 65535; }
  unsigned short len = static_cast<unsigned short>(lenlong);

  if (fwrite(&len, sizeof(len), 1, fp) != 1) {
    return false;
  }
  if ((len > 0) && (fwrite(s.data(), sizeof(char), len, fp) != len)) {
    return false;
  }
  return true;
}

bool
BinaryIO::write_string8(const std::string& s, FILE * fp)
{
  if (fp == nullptr) {
    return false;
  }
  size_t lenlong = s.size();

  if (lenlong > 255) { lenlong = 255; }
  unsigned char len = static_cast<unsigned char>(lenlong);

  if (fwrite(&len, sizeof(len), 1, fp) != 1) {
    return false;
  }
  if ((len > 0) && (fwrite(s.data(), sizeof(char), len, fp) != len)) {
    return false;
  }
  return true;
}

bool
BinaryIO::read_string16(std::string& s, FILE * fp, size_t maxlen)
{
  if (fp == nullptr) {
    s.clear();
    return false;
  }

  /** Read the length of the wanted string */
  uint16_t len = 0;

  if (fread(&len, sizeof(len), 1, fp) != 1) {
    s.clear();
    return false;
  }

  if (len > maxlen) {
    s.clear();
    return false;
  }

  return rawReadString(s, len, fp);
}

bool
BinaryIO::read_string8(std::string& s, FILE * fp)
{
  if (fp == nullptr) {
    s.clear();
    return false;
  }

  /** Read the length of the wanted string */
  unsigned char len = 0;

  if (fread(&len, 1, 1, fp) != 1) { // read 1 byte
    s.clear();
    return false;
  }

  return rawReadString(s, len, fp);
}

Time
StreamBuffer::readTime(int year)
{
  // Time
  // We preread year in some cases during the guessing
  // of datatype since mrms binary doesn't have a type field
  // So we sometimes already have read the year
  if (year == -99) {
    year = readInt();
  }
  const int month = readInt();
  const int day   = readInt();
  const int hour  = readInt();
  const int min   = readInt();
  const int sec   = readInt();

  if ((year < 1900) || (year > 2261) ||
    (month < 1) || (month > 12) ||
    (hour < 0) || (hour > 23) ||
    (min < 0) || (min > 59) ||
    (sec < 0) || (sec > 60))
  {
    throw std::runtime_error(
            "StreamBuffer::readTime: invalid timestamp "
            + std::to_string(year) + "-" + std::to_string(month) + "-" + std::to_string(day)
            + " " + std::to_string(hour) + ":" + std::to_string(min) + ":" + std::to_string(sec));
  }

  static constexpr int kDaysInMonth[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  const bool isLeap = ((year % 4) == 0) && (((year % 100) != 0) || ((year % 400) == 0));
  const int maxDay  = ((month == 2) && isLeap) ? 29 : kDaysInMonth[month - 1];

  if ((day < 1) || (day > maxDay)) {
    throw std::runtime_error(
            "StreamBuffer::readTime: invalid timestamp "
            + std::to_string(year) + "-" + std::to_string(month) + "-" + std::to_string(day)
            + " " + std::to_string(hour) + ":" + std::to_string(min) + ":" + std::to_string(sec));
  }

  Time dataTime(year, month, day, hour, min, sec, 0.0);

  return dataTime;
} // StreamBuffer::readTime

void
StreamBuffer::writeTime(const Time& t)
{
  // Time
  writeInt(t.getYear());
  writeInt(t.getMonth());
  writeInt(t.getDay());
  writeInt(t.getHour());
  writeInt(t.getMinute());
  writeInt(t.getSecond());
}
