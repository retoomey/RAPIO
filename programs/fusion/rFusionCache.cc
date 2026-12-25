#include "rFusionCache.h"

#include "rLLCoverageArea.h"

#include <cstdint>
#include <fstream>
#include <limits>

using namespace rapio;

std::string FusionCache::theRosterDir = "/home/mrms";

bool
FusionCache::writeRangeFile(const std::string& filefinal, LLCoverageArea& outg,
  std::vector<std::shared_ptr<AzRanElevCache> >& myLLProjections,
  LengthKMs /*maxRangeKMs*/)
{
  bool success = true;

  // Letting stage1 overwrite file each time for moment.  This 'could'
  // possibly be good enough for a marker.  These files are tiny so should be
  // ok....we'll see in practice.
  std::string filename = OS::getUniqueTemporaryFile("fusion");

  std::ofstream outFile(filename, std::ios::binary);

  if (!outFile.is_open()) {
    fLogSevere("Can't write cache tmp file: {}", filename);
    return false;
  }

  // FIXME: Could I create an iterator for this?
  // The iterator should keep lat, lon, etc. inline
  // My concern is ordering and ease of breaking here

  // FIXME: general gzip binary file class, we could clean up and compress

  // Header (write the grid out so roster doesn't have to bother recalculating it):
  auto x  = outg.getNumX();
  auto y  = outg.getNumY();
  auto sx = outg.getStartX();
  auto sy = outg.getStartY();

  size_t count = 0;

  outFile.write(reinterpret_cast<char *>(&x), sizeof(x));
  outFile.write(reinterpret_cast<char *>(&y), sizeof(y));
  outFile.write(reinterpret_cast<char *>(&sx), sizeof(sx));
  outFile.write(reinterpret_cast<char *>(&sy), sizeof(sy));

  // F(Lat,Lat,Height) --> Virtual Az, Elev, Range projection add spacing/2 to get cell cellcenters
  const AngleDegs startLat = outg.getNWLat() - (outg.getLatSpacing() / 2.0); // move south (lat decreasing)
  const AngleDegs startLon = outg.getNWLon() + (outg.getLonSpacing() / 2.0); // move east (lon increasing)
  auto heightsKM = outg.getHeightsKM();

  std::vector<FusionRangeCache> buffer;

  for (size_t layer = 0; layer < heightsKM.size(); layer++) {
    auto& llp = *myLLProjections[layer];
    llp.reset();

    AngleDegs atLat = startLat;
    for (size_t atY = 0; atY < outg.getNumY(); atY++, atLat -= outg.getLatSpacing()) { // a north to south
      AngleDegs atLon = startLon;
      // Note: The 'range' is 0 to numX always, however the index to global grid is x+out.startX;
      for (size_t atX = 0; atX < outg.getNumX(); atX++, atLon += outg.getLonSpacing(), llp.next()) { // a east to west row, changing lon per cell
        LengthKMs aLengthKMs;

        // Store as 2 bytes meters for space.  8 bytes is about 128 mb per file currently
        llp.getRangeKMsAt(aLengthKMs);

        // FusionRangeCache storedMeters = std::round(aLengthKMs * 1000.0);
        FusionRangeCache storedMeters = aLengthKMs;

        buffer.push_back(storedMeters);
      }
    }
  }

  // Write the array
  count = buffer.size();
  if (count != x * y * heightsKM.size()) {
    fLogSevere("Size mismatch? {}, {}, {} != {}", x, y, heightsKM.size(), count);
  }
  outFile.write(reinterpret_cast<char *>(&count), sizeof(count));
  outFile.write(reinterpret_cast<char *>(buffer.data()), count * sizeof(FusionRangeCache));

  // Extra check file wrote successfully
  if (!outFile) {
    fLogSevere("Couldn't write to tmp cache file {} for {}", filename, filefinal);
    outFile.close();
    return false;
  }

  outFile.close();

  // Finally move the tmp file to final location
  // Current multi-moment can clash on the move since both will write the same file,
  // so we'll try a couple times, then delete our tmp file to avoid filing the disk
  size_t attemptNumber      = 1;
  const size_t MAX_ATTEMPTS = 2;

  while (true) {
    if (OS::moveFile(filename, filefinal, true)) {
      fLogInfo("Wrote cache file to {} with {} points.", filefinal, count);
      break;
    } else {
      if (attemptNumber > MAX_ATTEMPTS) {
        fLogInfo("Couldn't move tmp {} to {}", filename, filefinal);
        OS::deleteFile(filename);
        success = false;
        break;
      } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
      }
    }

    attemptNumber++;
  }

  #if 0
  // FIXME: Could write a unit test, but so much is required to reflect real time
  // operations, so I have a test here.
  // Read every file after writing test.
  fLogInfo("Reading back cache file to check...");
  std::vector<FusionRangeCache> data2;
  size_t sx2, sy2, x2, y2;

  readRangeFile(filefinal, sx2, sy2, x2, y2, data2);
  bool bad = ((sx != sx2) || (sy != sy2) || (x != x2) || (y != y2) || (buffer.size() != data2.size()));

  if (bad) {
    fLogSevere("Uh oh ...read back not correct: ({},{})({},{})({},{})({},{}){},{}", sx, sx2, sy, sy2, x, x2, y, y2,
      buffer.size(), data2.size());
  } else {
    fLogInfo("...Seems ok?");
  }
  #endif // if 0

  return success;
} // AzRanElevCache::writeRangeFile

bool
FusionCache::readRangeFile(const std::string& filename,
  size_t& sx, size_t& sy,
  size_t& x, size_t& y,
  std::vector<FusionRangeCache>& data)
{
  std::ifstream infile(filename, std::ios::binary);

  if (!infile) {
    fLogInfo("No Cache file {} exists.", filename);
    return false;
  }

  size_t count = 0;

  infile.read(reinterpret_cast<char *>(&x), sizeof(x));
  infile.read(reinterpret_cast<char *>(&y), sizeof(y));
  infile.read(reinterpret_cast<char *>(&sx), sizeof(sx));
  infile.read(reinterpret_cast<char *>(&sy), sizeof(sy));

  // Why is count needed?  Isn't it a multiple of x,y,z or something?
  infile.read(reinterpret_cast<char *>(&count), sizeof(count));

  if (!infile) {
    fLogSevere("Couldn't read header of existing cache file {}", filename);
    data.clear();
    infile.close();
    return false;
  }

  if (count > std::numeric_limits<size_t>::max() / sizeof(FusionRangeCache)) {
    fLogSevere("Cache file {} count {} overflows byte size", filename, count);
    data.clear();
    infile.close();
    return false;
  }

  const std::streampos dataPos = infile.tellg();
  infile.seekg(0, std::ios::end);
  const std::streampos endPos = infile.tellg();
  infile.seekg(dataPos);

  const uint64_t requiredBytes = static_cast<uint64_t>(count) * sizeof(FusionRangeCache);
  if ((dataPos < 0) || (endPos < dataPos) || (static_cast<uint64_t>(endPos - dataPos) < requiredBytes)) {
    fLogSevere("Cache file {} truncated for count {}", filename, count);
    data.clear();
    infile.close();
    return false;
  }

  try {
    data.resize(count);
    if (count > 0) {
      infile.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(requiredBytes));
    }
  } catch (const std::bad_alloc&) {
    fLogSevere("Failed to allocate space for {} in {}", count, filename);
    data.clear();
    infile.close();
    return false;
  }

  if (!infile) {
    fLogSevere("Couldn't read existing cache file {}", filename);
    data.clear();
    infile.close();
    return false;
  }
  infile.close();

  return true;
} // FusionCache::readRangeFile

bool
FusionCache::writeMaskFile(const std::string& name, const std::string& filefinal, const Bitset& mask)
{
  bool success = true;

  std::string filename = OS::getUniqueTemporaryFile("fusion");

  // FIXME: any 'extra' header stuff
  std::ofstream outFile(filename, std::ios::binary);

  if (outFile.is_open()) {
    mask.writeBits(outFile);
    size_t on     = mask.getAllOnBits();
    size_t all    = mask.size();
    float percent = (all > 0) ? (float) (on) / (float) (all) : 0;
    percent = 100.0 - (percent * 100.0);

    // fLogInfo("Wrote {} ({}) {} of {}", filename, percent ,on, all);
    fLogInfo("Wrote {} ({} % saved) {} of {}", name, percent, on, all);
  } else {
    fLogSevere("Couldn't write bitset to {}", filename);
    success = false;
  }
  outFile.close();

  // On successful write, move tmp file
  if (success) {
    if (OS::moveFile(filename, filefinal)) {
      fLogInfo("Wrote mask file to {}", filefinal);
    } else {
      fLogInfo("Couldn't move tmp {} to {}", filename, filefinal);
      success = false;
    }
  }

  #if 0
  // FIXME: Could write a unit test, but so much is required to reflect real time
  // operations, so I have a test here.
  // Read every file after writing test.
  Bitset newmask;

  fLogInfo("Reading back mask to check...");
  readMaskFile(filefinal, newmask);
  if (newmask.size() != mask.size()) {
    fLogSevere("Uh oh ...read back not correct {} != {}", newmask.size(), mask.size());
  } else {
    fLogInfo("...Seems ok?");
  }
  #endif // if 0

  return success;
} // FusionCache::writeMaskFile

bool
FusionCache::readMaskFile(const std::string& filename, Bitset& mask)
{
  bool success = true;

  // FIXME: any 'extra' header stuff
  std::ifstream inFile(filename, std::ios::binary);

  if (inFile.is_open()) {
    mask.readBits(inFile);
  } else {
    success = false;
  }
  return success;
}

void
FusionCache::setRosterDir(const std::string& folder)
{
  if (!OS::isDirectory(folder)) {
    if (!OS::ensureDirectory(folder)) {
      throw StartupException(
        fmt::format("Roster folder path '{}' can't be accessed or created.", folder)
      );
    }
  }
  theRosterDir = folder;
  if (!Strings::endsWith(theRosterDir, "/")) {
    theRosterDir += "/";
  }
  fLogInfo("Using roster directory: {}", theRosterDir);
}
