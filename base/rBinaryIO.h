#pragma once

#include <rProcessTimer.h>
#include <rError.h>
#include <zlib.h>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <sys/stat.h>

// Most of these currently are meant to be called externally...
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"

// included in .cc files that need binary IO capability
namespace rapio {
class MemoryStreamBuffer;

/*** Class for weak wrapping a marching data source
 * using C style function calls.  Many libraries make
 * this way of calling more convenient and cleaner than
 * using C++ streams.
 * We store if the data is expected in big or little endian,
 * which is then swapped if needed for the system endian.
 * @ingroup rapio_data
 * @brief Base class for direct IO writing calls vs streaming
 * */
class StreamBuffer {
public:

  /** Create a StreamBuffer.  Assuming data little endian. */
  StreamBuffer() : myDataBigEndian(false){ }

  virtual
  ~StreamBuffer() = default;

  /** Reads an integer from the stream buffer */
  virtual int
  readInt() = 0;

  /** Writes an integer to the stream buffer */
  virtual void
  writeInt(int i) = 0;

  /** Read a scaled integer in a float */
  inline float
  readScaledInt(float scale)
  {
    int temp = readInt();

    return float(temp) / scale;
  }

  /** Read a scaled integer in a double */
  inline double
  readScaledIntDouble(double scale)
  {
    int temp = readInt();

    return static_cast<double>(temp) / scale;
  }

  /** Write a scaled integer */
  inline void
  writeScaledInt(double w, double scale)
  {
    if (!std::isfinite(w) || !std::isfinite(scale)) {
      throw std::out_of_range("StreamBuffer::writeScaledInt: non-finite input");
    }
    const double prod = w * scale;

    if (!std::isfinite(prod) ||
      (prod < static_cast<double>(std::numeric_limits<int>::min())) ||
      (prod > static_cast<double>(std::numeric_limits<int>::max())))
    {
      throw std::out_of_range("StreamBuffer::writeScaledInt: value out of int range");
    }
    const long rounded = std::lround(prod);

    if ((rounded < static_cast<long>(std::numeric_limits<int>::min())) ||
      (rounded > static_cast<long>(std::numeric_limits<int>::max())))
    {
      throw std::out_of_range("StreamBuffer::writeScaledInt: rounded value out of int range");
    }
    writeInt(static_cast<int>(rounded));
  }

  /** Read a time from stream */
  Time
  readTime(int year = -99);

  /** Convenience method to write time */
  void
  writeTime(const Time& time);

  /** Reads a short from the stream buffer */
  virtual short
  readShort() = 0;

  /** Writes a short from the stream buffer */
  virtual void
  writeShort(short s) = 0;

  /** Reads a float from the stream buffer */
  virtual float
  readFloat() = 0;

  /** Writes a float to the stream buffer */
  virtual void
  writeFloat(float i) = 0;

  /** Read a single character */
  virtual char
  readChar() = 0;

  /** Write a single character */
  virtual void
  writeChar(char c) = 0;

  /** Read a std::string from a character length */
  virtual std::string
  readString(size_t length) = 0;

  /** Write a fixed length string from a std::string,
   * padding with null if too short, clip if too long. */
  virtual void
  writeString(const std::string& c, size_t length) = 0;

  /** Read a vector of data */
  virtual void
  readVector(void * data, size_t size) = 0;

  /** Write a vector of data */
  virtual void
  writeVector(const void * data, size_t size) = 0;

  /** Read bzip2 to end of data */
  virtual MemoryStreamBuffer
  readBZIP2() = 0;

  /** Write bzip2 to end of data */
  virtual MemoryStreamBuffer
  writeBZIP2() = 0;

  // Movement ----------------------------
  /** Add a method to reset or seek to a specific position */
  virtual bool
  seek(size_t position) = 0;

  /** Go backward a given number of bytes */
  virtual void
  backward(size_t count) = 0;

  /** Go forward a given number of bytes */
  virtual void
  forward(size_t count) = 0;
  // -------------------------------------

  /** Get the current position */
  virtual size_t
  tell() const = 0;

  /** Do we expect the data itself to be big endian? */
  void setDataBigEndian(){ myDataBigEndian = true; }

  /** Do we expect the data itself to be little endian? */
  void setDataLittleEndian(){ myDataBigEndian = false; }

  /** Set another stream to our endian */
  void
  setSameEndian(StreamBuffer& m);

protected:

  /** Set the endian of the data.  If it's opposite to the
   * system endian, we swap bytes */
  bool myDataBigEndian;
};

/** Wrap a std::vector<unsigned char>
 * @ingroup rapio_data
 * @brief Direct IO calls on a memory buffer
 */
class MemoryStreamBuffer : public StreamBuffer {
public:

  /** Take ownership of a passed in std::vector<char>.  This
   * allows us to avoid copying in certain cases */
  explicit MemoryStreamBuffer(std::vector<char>&& data)
    : myData(std::move(data)), myMarker(0){ }

  /** Create an empty MemoryStreamBuffer, typically for
   * writing/appending to */
  explicit MemoryStreamBuffer() : myMarker(0){ }

  /** Check overflow of memory buffer during read operations (overflow-safe) */
  inline void
  ensureAvailable(size_t bytes) const
  {
    if ((myMarker > myData.size()) || (bytes > (myData.size() - myMarker))) {
      throw std::out_of_range("Not enough space in memory buffer");
    }
  }

  /** Increase memory buffer during write operations (overflow-safe) */
  inline void
  makeSpace(size_t size)
  {
    if (size > (std::numeric_limits<size_t>::max() - myMarker)) {
      throw std::length_error("MemoryStreamBuffer size overflow");
    }
    size_t requiredSize = myMarker + size;

    // If the required size exceeds the current size, resize the vector
    if (requiredSize > myData.size()) {
      myData.resize(requiredSize);
    }
  }

  /** Reads an integer from the stream buffer */
  int
  readInt() override;

  /** Writes an integer to the stream buffer */
  void
  writeInt(int i) override;

  /** Reads a short from the stream buffer */
  short
  readShort() override;

  /** Writes a short from the stream buffer */
  void
  writeShort(short s) override;

  /** Reads a float from the stream buffer */
  float
  readFloat() override;

  /** Write a float */
  void
  writeFloat(float w) override;

  /** Read a single character */
  char
  readChar() override;

  /** Write a single character */
  void
  writeChar(char c) override;

  /** Read a std::string from a character length */
  std::string
  readString(size_t length) override;

  /** Write a fixed length string from a std::string,
   * padding with null if too short, clip if too long. */
  void
  writeString(const std::string& c, size_t length) override;

  /** Read a vector of data */
  void
  readVector(void * data, size_t size) override;

  /** Write a vector of data */
  void
  writeVector(const void * data, size_t size) override;

  /** Read bzip2 to end of data */
  MemoryStreamBuffer
  readBZIP2() override;

  /** Write bzip2 to end of data */
  MemoryStreamBuffer
  writeBZIP2() override;

  // Movement ----------------------------
  /** Add a method to reset or seek to a specific position */
  bool
  seek(size_t position) override;

  /** Go backward a given number of bytes */
  void
  backward(size_t count) override;

  /** Go forward a given number of bytes */
  void
  forward(size_t count) override;
  // -------------------------------------

  size_t
  tell() const override;

  /** Memory buffer only, get reference to the data */
  std::vector<char> * getData(){ return &myData; }

private:
  /** Buffer owned by this stream */
  std::vector<char> myData;

  /** Location in the vector we're at */
  size_t myMarker;
};

/** Wrap a FILE*
 * @ingroup rapio_data
 * @brief Direct IO calls on a FILE* object
 */
class FileStreamBuffer : public StreamBuffer {
public:

  /** Create a FileStreamBuffer referring to a FILE*
   * We don't own it or close it.  Up to caller */
  explicit FileStreamBuffer(FILE * filein) : file(filein)
  { }

  /** Reads an integer from the stream buffer */
  int
  readInt() override;

  /** Writes an integer to the stream buffer */
  void
  writeInt(int i) override;

  /** Reads a short from the stream buffer */
  short
  readShort() override;

  /** Writes a short from the stream buffer */
  void
  writeShort(short s) override;

  /** Reads a float from the stream buffer */
  float
  readFloat() override;

  /** Write a float */
  void
  writeFloat(float w) override;

  /** Read a single character */
  char
  readChar() override;

  /** Write a single character */
  void
  writeChar(char c) override;

  /** Read a std::string from a character length */
  std::string
  readString(size_t length) override;

  /** Write a fixed length string from a std::string,
   * padding with null if too short, clip if too long. */
  virtual void
  writeString(const std::string& c, size_t length) override;

  /** Read a vector of data */
  virtual void
  readVector(void * data, size_t size) override;

  /** Write a vector of data */
  virtual void
  writeVector(const void * data, size_t size) override;

  /** Read bzip2 to end of data */
  virtual MemoryStreamBuffer
  readBZIP2() override { return MemoryStreamBuffer(); }

  /** Write bzip2 to end of data */
  MemoryStreamBuffer
  writeBZIP2() override { return MemoryStreamBuffer(); }

  // Movement ----------------------------
  /** Add a method to reset or seek to a specific position */
  bool
  seek(size_t position) override;

  /** Go backward a given number of bytes */
  void
  backward(size_t count) override;

  /** Go forward a given number of bytes */
  void
  forward(size_t count) override;
  // -------------------------------------

  /** Get the current position */
  size_t
  tell() const override;

  // -----------------------------
  // Unique for moment
  //
  /** How many bytes remaining? */
  long
  bytesRemaining();

private:
  FILE * file;
};

/** Wrap a gzfile
 * @ingroup rapio_data
 * @brief Direct IO calls on a gzfile object
 */
class GzipFileStreamBuffer : public StreamBuffer {
public:
  explicit GzipFileStreamBuffer(gzFile gzfilein) : gzfile(gzfilein){ }

  /** Reads an integer from the stream buffer */
  int
  readInt() override;

  /** Writes an integer to the stream buffer */
  void
  writeInt(int i) override;

  /** Reads a short from the stream buffer */
  short
  readShort() override;

  /** Writes a short from the stream buffer */
  void
  writeShort(short s) override;

  /** Reads a float from the stream buffer */
  float
  readFloat() override;

  /** Writes a float to the stream buffer */
  void
  writeFloat(float f) override;

  /** Read a single character */
  char
  readChar() override;

  /** Write a single character */
  void
  writeChar(char c) override;

  /** Read a std::string from a character length */
  std::string
  readString(size_t length) override;

  /** Write a fixed length string from a std::string,
   * padding with null if too short, clip if too long. */
  virtual void
  writeString(const std::string& c, size_t length) override;

  /** Read a vector of data */
  virtual void
  readVector(void * data, size_t size) override;

  /** Write a vector of data */
  virtual void
  writeVector(const void * data, size_t size) override;

  /** Read bzip2 to end of data */
  virtual MemoryStreamBuffer
  readBZIP2() override { return MemoryStreamBuffer(); }

  /** Write bzip2 to end of data */
  MemoryStreamBuffer
  writeBZIP2() override { return MemoryStreamBuffer(); }

  // Movement ----------------------------
  /** Add a method to reset or seek to a specific position */
  bool
  seek(size_t position) override;

  /** Go backward a given number of bytes */
  void
  backward(size_t count) override;

  /** Go forward a given number of bytes */
  void
  forward(size_t count) override;
  // -------------------------------------

  /** Get the current position */
  size_t
  tell() const override;

private:
  gzFile gzfile;
};

/** This is a helper class of functions for binary IO.
 * 'Maybe' would be better using all C++ streams everywhere, but
 * I find the C style can be cleaner for certain byte reading/writing,
 * partly because a lot of third party stuff does it this way with
 * FILE*, etc.
 * @ingroup rapio_utility
 * @brief Utilities for reading/writing binary files.
 */
class BinaryIO {
public:

  /** Helper: remaining bytes in a seekable FILE*, or -1 if unseekable (pipe/socket) */
  static long
  remainingFileBytes(FILE * fp)
  {
    if (fp == nullptr) {
      return -1;
    }
    const long cur = ftell(fp);

    if (cur < 0) {
      return -1;
    }
    const int fd = ::fileno(fp);

    if (fd < 0) {
      return -1;
    }
    struct stat st;

    if ((::fstat(fd, &st) != 0) || !S_ISREG(st.st_mode)) {
      return -1;
    }
    if (st.st_size < cur) {
      return -1;
    }
    return static_cast<long>(st.st_size - cur);
  }

  /** Z compress a single vector column.  This is actually pretty
   * efficient since all items in the column share a number domain */
  template <typename T> static bool
  compressZLIB(
    const std::vector<T>      & input, // Input vector of stuff to compress
    std::vector<unsigned char>& out_data)
  {
    if (!input.empty() && (input.size() > (std::numeric_limits<size_t>::max() / sizeof(T)))) {
      return false;
    }
    size_t remaining_in = input.size() * sizeof(T);
    const unsigned char * next_in_ptr =
      input.empty() ? nullptr : reinterpret_cast<const unsigned char *>(input.data());

    std::vector<unsigned char> buffer;

    const size_t BUFSIZE = 128 * 1024;
    unsigned char temp_buffer[BUFSIZE];

    z_stream strm = { };

    strm.next_in   = nullptr;
    strm.avail_in  = 0;
    strm.next_out  = temp_buffer;
    strm.avail_out = BUFSIZE;

    if (deflateInit(&strm, Z_BEST_COMPRESSION) != Z_OK) {
      return false;
    }

    constexpr size_t MAX_ZLIB_CHUNK = static_cast<size_t>(std::numeric_limits<uInt>::max());

    // Feed input in <= 4 GiB uInt-safe chunks so avail_in never truncates
    while ((remaining_in > 0) || (strm.avail_in > 0)) {
      if ((strm.avail_in == 0) && (remaining_in > 0)) {
        const size_t chunk = (remaining_in > MAX_ZLIB_CHUNK) ? MAX_ZLIB_CHUNK : remaining_in;
        strm.next_in  = const_cast<Bytef *>(next_in_ptr);
        strm.avail_in = static_cast<uInt>(chunk);
        next_in_ptr  += chunk;
        remaining_in -= chunk;
      }

      int res = deflate(&strm, Z_NO_FLUSH);

      if (res != Z_OK) {
        deflateEnd(&strm);
        return false;
      }

      if (strm.avail_out == 0) {
        buffer.insert(buffer.end(), temp_buffer, temp_buffer + BUFSIZE);
        strm.next_out  = temp_buffer;
        strm.avail_out = BUFSIZE;
      }
    }

    int deflate_res = Z_OK;

    while (deflate_res == Z_OK) {
      if (strm.avail_out == 0) {
        buffer.insert(buffer.end(), temp_buffer, temp_buffer + BUFSIZE);
        strm.next_out  = temp_buffer;
        strm.avail_out = BUFSIZE;
      }
      deflate_res = deflate(&strm, Z_FINISH);
    }

    if (deflate_res != Z_STREAM_END) {
      deflateEnd(&strm);
      return false;
    }
    buffer.insert(
      buffer.end(), temp_buffer, temp_buffer + BUFSIZE - strm.avail_out);
    deflateEnd(&strm);

    out_data.swap(buffer);
    return (true);
  } // compressZLIB

  /** Uncompress a vector column that was compressed with the compressZLIB routine
   */
  template <typename T> static bool
  uncompressZLIB(
    const std::vector<unsigned char>& input,
    std::vector<T>                  & out_data,
    size_t                          knownEndSize) // T.size(), not bytes
  {
    if (knownEndSize == 0) {
      out_data.clear();
      return input.empty();
    }
    if (input.empty()) {
      fLogSevere("ZLIB ERROR: empty compressed buffer for non-zero output size {}", knownEndSize);
      out_data.clear();
      return false;
    }
    if ((input.size() > std::numeric_limits<uLong>::max()) ||
      (knownEndSize > (std::numeric_limits<uLongf>::max() / sizeof(T))))
    {
      fLogSevere("ZLIB ERROR: buffer byte size overflows uLongf ({} elements)", knownEndSize);
      out_data.clear();
      return false;
    }

    out_data.resize(knownEndSize);
    const uLong is      = static_cast<uLong>(input.size() * sizeof(unsigned char));
    const uLongf expect = static_cast<uLongf>(knownEndSize * sizeof(T));
    uLongf os = expect;
    int error =
      uncompress(reinterpret_cast<unsigned char *>(out_data.data()),
        &os,
        input.data(),
        is);

    if (error != Z_OK) {
      fLogSevere("ZLIB ERROR:{}", error);
      out_data.clear();
      return false;
    }
    if (os != expect) {
      fLogSevere("ZLIB ERROR: uncompressed size mismatch (got {} bytes, expected {})", os, expect);
      out_data.clear();
      return false;
    }
    return true;
  } // uncompressZLIB

  /** Write a generic object with a fixed size  */
  template <typename T> static bool
  write_type(const T& s, FILE * fp)
  {
    if (fp == nullptr) {
      return false;
    }
    return (fwrite(&s, sizeof(T), 1, fp) == 1);
  }

  /** Write a vector.  Make sure it matches the read vector */
  template <class T>
  static bool
  write_vector(const std::string& label,
    const std::vector<T>        & vec,
    FILE *                      fp,
    int                         mode = 1 /* ZLIB default */)
  {
    if (fp == nullptr) {
      return false;
    }
    const size_t len = vec.size();

    // Don't try compression with zero length vectors...
    if (len == 0) { mode = 0; }

    /** Store depending on the storage mode */

    // Could enum these but only used here and the read below
    // 0 -- Normal 1 -- ZLIB ... add more if needed and enum if needed.

    if (mode == 1) { // ZLIB
      std::vector<unsigned char> compressed;
      ProcessTimer timer("ZLIB compression " + label + " took:");
      bool success = compressZLIB<T>(vec, compressed);

      if (success) {
        const size_t csize     = compressed.size();
        const size_t cBYTESize = csize * sizeof(unsigned char);
        const size_t vBYTESize = len * sizeof(T);

        if ((csize > 0) && (cBYTESize < vBYTESize)) {
          // ------------------------------------------------------------
          // ZLIB -------------------------------------------------------

          /** Store the mode, full length (units of T), compressed length (bytes), and payload */
          if ((fwrite(&mode, sizeof(mode), 1, fp) != 1) ||
            (fwrite(&len, sizeof(len), 1, fp) != 1) ||
            (fwrite(&csize, sizeof(csize), 1, fp) != 1) ||
            (fwrite(compressed.data(), sizeof(unsigned char), csize, fp) != csize))
          {
            fLogSevere("BinaryIO::write_vector I/O error writing compressed '{}'", label);
            return false;
          }

          // Print out the saving percentage for now...
          const float percent =
            ((float) (vBYTESize - cBYTESize) / (float) (vBYTESize)) * 100.0f;
          fLogDebug("ZLIB SAVED: {} size percent {}% {} --> {}",
            label, percent, vBYTESize, cBYTESize);
        } else {
          fLogDebug("ZLIB didn't save any space {} < {} skipping compression of vector",
            cBYTESize, vBYTESize);
          mode = 0;
        }

        // -----------------------------------------------------------
      } else {
        fLogSevere("ZLIB compression failure, failing back to uncompressed column");
        mode = 0;
      }
      fLogDebug("{}", timer);
    }

    /** Normal uncompressed data */
    if (mode == 0) { // Normal mode
      // ------------------------------------------------------------
      // Normal -----------------------------------------------------

      if ((fwrite(&mode, sizeof(mode), 1, fp) != 1) ||
        (fwrite(&len, sizeof(len), 1, fp) != 1))
      {
        fLogSevere("BinaryIO::write_vector I/O error writing header for '{}'", label);
        return false;
      }

      if ((len > 0) && (fwrite(vec.data(), sizeof(T), len, fp) != len)) {
        fLogSevere("BinaryIO::write_vector I/O error writing payload for '{}'", label);
        return false;
      }

      // ------------------------------------------------------------
    }
    return true;
  } // write_vector

  /** Read a vector (default maxBytes cap = 2 GiB per vector column to prevent OOM on corrupt headers) */
  template <class T>
  static bool
  read_vector(std::vector<T>& vec,
    FILE *                  fp,
    size_t                  maxBytes = (size_t(2) << 30))
  {
    vec.clear();
    if (fp == nullptr) {
      fLogSevere("BinaryIO::read_vector called with null FILE*");
      return false;
    }

    /** Read the storage mode */
    int mode = -1;

    if (fread(&mode, sizeof(mode), 1, fp) != 1) {
      fLogSevere("BinaryIO::read_vector failed to read storage mode (EOF or I/O error).");
      return false;
    }

    /** Read the full length of the vector */
    size_t len = 0;

    if (fread(&len, sizeof(len), 1, fp) != 1) {
      fLogSevere("BinaryIO::read_vector failed to read vector length (EOF or I/O error).");
      return false;
    }

    // Guard against size_t multiplication overflow and absurd allocation requests
    if (len > (maxBytes / sizeof(T))) {
      fLogSevere("BinaryIO::read_vector length {} ({} bytes/elem) exceeds max allowed {} bytes.",
        len, sizeof(T), maxBytes);
      return false;
    }

    const long remBytes = remainingFileBytes(fp);

    if (mode == 1) { // ZLIB
      // ------------------------------------------------------------
      // ZLIB -------------------------------------------------------

      /** Read the compressed length of the vector */
      size_t csize = 0;
      if (fread(&csize, sizeof(csize), 1, fp) != 1) {
        fLogSevere("BinaryIO::read_vector failed to read compressed size (EOF or I/O error).");
        return false;
      }

      if ((csize == 0) || (csize > maxBytes)) {
        fLogSevere("BinaryIO::read_vector invalid compressed size: {} bytes.", csize);
        return false;
      }

      // If fp is a regular seekable file, ensure csize bytes actually exist after the csize field
      if ((remBytes >= 0) &&
        ((static_cast<size_t>(remBytes) < sizeof(csize)) ||
        (csize > (static_cast<size_t>(remBytes) - sizeof(csize)))))
      {
        fLogSevere("BinaryIO::read_vector truncated file: need {} compressed bytes, only {} remain.",
          csize, (static_cast<size_t>(remBytes) >= sizeof(csize)) ? (remBytes - long(sizeof(csize))) : 0L);
        return false;
      }

      /** Read the compressed vector */
      std::vector<unsigned char> compressed(csize);
      if (fread(compressed.data(), sizeof(unsigned char), csize, fp) != csize) {
        fLogSevere("BinaryIO::read_vector short read on compressed payload ({} bytes).", csize);
        return false;
      }

      /** ZLIB uncompress */
      rapio::ProcessTimer timer("ZLIB UNCOMPRESSION took:");

      if (!uncompressZLIB<T>(compressed, vec, len)) {
        fLogSevere("ZLIB uncompress failure. Different .raw format file?");
        vec.clear();
        return false;
      }
      return true;

      // -----------------------------------------------------------
    } else if (mode == 0) { // Normal
      if (len == 0) {
        return true;
      }
      const size_t neededBytes = len * sizeof(T);
      if ((remBytes >= 0) && (neededBytes > static_cast<size_t>(remBytes))) {
        fLogSevere("BinaryIO::read_vector truncated file: need {} bytes, only {} remain.",
          neededBytes, remBytes);
        return false;
      }

      vec.resize(len);
      if (fread(vec.data(), sizeof(T), len, fp) != len) {
        fLogSevere("BinaryIO::read_vector short read on uncompressed payload ({} elements).", len);
        vec.clear();
        return false;
      }
      return true;
    } else {
      fLogSevere("Storage mode unrecognized: {}, can't handle data file.", mode);
      fLogSevere("This file is probably too new or corrupted, you probably need to update your build.");
      vec.clear(); // Return nothing...
      return false;
    }
  } // read_vector

  /** Write a string (not bothering to compress it) */
  static bool
  write_string16(const std::string& s, FILE * fp);

  /** Write a string with max size of 255 (8 bits for length)*/
  static bool
  write_string8(const std::string& s, FILE * fp);

  /** private read string code */
  static inline bool
  rawReadString(std::string& s, size_t len, FILE * fp)
  {
    if (fp == nullptr) {
      s.clear();
      return false;
    }
    if (len == 0) {
      s.clear();
      return true;
    }
    s.resize(len); // allocate the final size up front
    size_t nread = fread(&s[0], 1, len, fp);

    if (nread != len) {
      s.resize(nread);
      return false;
    }
    return true;
  }

  /** Read a string with a two byte length, default maxlen of 10000 */
  static bool
  read_string16(std::string& s, FILE * fp, size_t maxlen = 10000);

  /** Read a string with max size of 255 (8 bits for length)*/
  static bool
  read_string8(std::string& s, FILE * fp);

  /** Read a generic type with a fixed size (this doesn't work for dynamic sized
   * things
   * like strings or vectors of objects (it will write the address) */
  template <typename T> static bool
  read_type(T& s, FILE * fp)
  {
    static_assert(std::is_trivial<T>::value && std::is_standard_layout<T>::value,
      "read_type only works for POD types");

    if (fp == nullptr) {
      return false;
    }
    return (fread(&s, sizeof(T), 1, fp) == 1);
  }
};
}
#pragma GCC diagnostic pop
