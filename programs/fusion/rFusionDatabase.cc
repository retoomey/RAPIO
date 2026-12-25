#include "rFusionDatabase.h"
#include "rProcessTimer.h"
#include "rArith.h"

#include <algorithm>

using namespace rapio;

void
FusionDatabase::ingestNewData(std::shared_ptr<BinaryTable> data, time_t cutoff, size_t& missingcounter, size_t& points, size_t& total)
{
  if (!data) {
    return;
  }

  ProcessTimer timer("Ingest Source");
  
  auto windTable   = std::dynamic_pointer_cast<WindBinaryTable>(data);
  auto fusionTable = std::dynamic_pointer_cast<FusionBinaryTable>(data);

  // 1. SAFELY IDENTIFY AND LOCK PAYLOAD FIRST
  if (windTable) {
    if (!myObservationManager.lockPayloadSize(5)) {
        fLogSevere("Payload mismatch! Database locked to size {}, but incoming data is size 5", 
                   myObservationManager.getPayloadSize());
        return;
    }
  } else if (fusionTable) {
    if (!myObservationManager.lockPayloadSize(2)) {
        fLogSevere("Payload mismatch! Database locked to size {}, but incoming data is size 2", 
                   myObservationManager.getPayloadSize());
        return;
    }
  } else {
    fLogSevere("Unrecognized BinaryTable type provided to FusionDatabase.");
    return;
  }

  // 2. NOW GRAB THE METADATA AND ALLOCATE THE MEMORY LISTS
  std::string name;
  std::string aTypeName;
  data->getString("Radarname", name);
  data->getString("Typename", aTypeName);

  Time dataTime               = data->getTime();
  const bool dataNoMissingSet = data->getUseMissingAsUnavailable();

  long xBase = 0, yBase = 0;
  data->getLong("xBase", xBase);
  data->getLong("yBase", yBase);

  // These will now safely generate the correctly typed and correctly sized PayloadSourceList
  auto radarPtr = getSourceList(name);
  if (!radarPtr) {
    return;
  }
  auto& radar   = *radarPtr;
  const time_t t = dataTime.getSecondsSinceEpoch();
  if (dataTime > radar.myTime) {
    radar.myTime = dataTime;
  }

  auto newSourcePtr = getNewSourceList("newone");
  auto& newSource   = *newSourcePtr;
  myHaves.clearAllBits();

  missingcounter         = 0;
  points                 = 0;
  total                  = 0;
  size_t outOfRangeCount = 0;

  const long offX = static_cast<long>(myOffsetX);
  const long offY = static_cast<long>(myOffsetY);
  const long endX = offX + static_cast<long>(myNumX);
  const long endY = offY + static_cast<long>(myNumY);

  // 3. INGESTION
  if (windTable) {
    auto payloadSource = std::static_pointer_cast<PayloadSourceList<5>>(newSourcePtr);
    const size_t valSize = windTable->getValueSize();

    for (size_t i = 0; i < valSize; ++i) {
      total++;
      const long gx = static_cast<long>(windTable->myXs[i]) + xBase;
      const long gy = static_cast<long>(windTable->myYs[i]) + yBase;
      const long gz = static_cast<long>(windTable->myZs[i]);

      if ((gx < offX) || (gy < offY) || (gz < 0)) {
        outOfRangeCount++;
        continue;
      }

      const size_t lx = static_cast<size_t>(gx - offX);
      const size_t ly = static_cast<size_t>(gy - offY);
      const size_t lz = static_cast<size_t>(gz);

      if ((lx >= myNumX) || (ly >= myNumY) || (lz >= myNumZ)) {
        outOfRangeCount++;
        continue;
      }

      std::array<float, 5> payload = {
        windTable->myM11[i],
        windTable->myM22[i],
        windTable->myM12[i],
        windTable->myP1[i],
        windTable->myP2[i]
      };

      payloadSource->addObservation(static_cast<short>(lx), static_cast<short>(ly), static_cast<char>(lz), payload, t);
      myHaves.set13D(lx, ly, lz);
      points++;
    }

    const size_t missSize = windTable->getMissingSize();
    for (size_t i = 0; i < missSize; ++i) {
      const long startX = static_cast<long>(windTable->myXMissings[i]) + xBase;
      const long startY = static_cast<long>(windTable->myYMissings[i]) + yBase;
      const long startZ = static_cast<long>(windTable->myZMissings[i]);
      const long length = static_cast<long>(windTable->myLMissings[i]);

      if (length <= 0) {
        continue;
      }
      if ((startY < offY) || (startY >= endY) || (startZ < 0) || (static_cast<size_t>(startZ) >= myNumZ)) {
        continue;
      }

      const long clipStartX = std::max(startX, offX);
      const long clipEndX   = std::min(startX + length, endX);
      if (clipStartX >= clipEndX) {
        continue;
      }

      const size_t ly = static_cast<size_t>(startY - offY);
      const size_t lz = static_cast<size_t>(startZ);
      for (long curX = clipStartX; curX < clipEndX; ++curX) {
        const size_t lx = static_cast<size_t>(curX - offX);
        addMissing(newSource, lx, ly, lz, t, dataNoMissingSet);
        missingcounter++;
      }
    }

  } else if (fusionTable) {
    auto payloadSource = std::static_pointer_cast<PayloadSourceList<2>>(newSourcePtr);
    float v, w;
    short rawX, rawY, rawZ;
    
    while (fusionTable->get(v, w, rawX, rawY, rawZ)) {
      total++;
      const long gx = static_cast<long>(rawX) + xBase;
      const long gy = static_cast<long>(rawY) + yBase;
      const long gz = static_cast<long>(rawZ);

      if ((gx < offX) || (gy < offY) || (gz < 0)) {
        outOfRangeCount++;
        continue;
      }

      const size_t lx = static_cast<size_t>(gx - offX);
      const size_t ly = static_cast<size_t>(gy - offY);
      const size_t lz = static_cast<size_t>(gz);

      if ((lx >= myNumX) || (ly >= myNumY) || (lz >= myNumZ)) {
        outOfRangeCount++;
        continue;
      }
      
      if (v == Constants::MissingData) {
        addMissing(newSource, lx, ly, lz, t, dataNoMissingSet);
        missingcounter++;
      } else {
        std::array<float, 2> payload = {v, w};
        payloadSource->addObservation(static_cast<short>(lx), static_cast<short>(ly), static_cast<char>(lz), payload, t);
        myHaves.set13D(lx, ly, lz);
        points++;
      }
    }
  }

  if (outOfRangeCount > 0) {
    fLogSevere("Skipped {} out-of-range stage2 observation(s) for {} (db size {}x{}x{}, offset {},{})",
      outOfRangeCount, name, myNumX, myNumY, myNumZ, myOffsetX, myOffsetY);
  }

  fLogInfo("{}", timer);
  {
    ProcessTimer fail("Merge source");
    mergeObservations(radarPtr, newSourcePtr, cutoff);
    fLogInfo("{}", fail);
  }
}

void
FusionDatabase::timePurge(Time atTime, TimeDuration d)
{
  const Time cutoffTime = atTime - d;
  const time_t cutoff   = cutoffTime.getSecondsSinceEpoch();
  for (auto it = myObservationManager.begin(); it != myObservationManager.end(); ++it) {
    it->second->timePurge(cutoff);
  }
}

void
FusionDatabase::addMissing(SourceListBase& list, size_t x, size_t y, size_t z, time_t t, bool dataNoMissingSet)
{
  list.addMissing(x, y, z, t); 
  size_t i = myHaves.getIndex3D(x, y, z);
  if (!dataNoMissingSet) {
    if (myMissings[i] < t) {
      myMissings[i] = t;
    }
  }
  myHaves.set1(i);
}

void
FusionDatabase::mergeObservations(std::shared_ptr<SourceListBase> oldSourcePtr,
  std::shared_ptr<SourceListBase> newSourcePtr, const time_t cutoff)
{
  auto& oldSource = *oldSourcePtr;
  auto& newSource = *newSourcePtr;
  newSource.myName = oldSource.myName;
  newSource.myID   = oldSource.myID;
  newSource.myTime = oldSource.myTime;

  size_t hadSize = 0;
  size_t newSize = 0;

  if (myObservationManager.getPayloadSize() == 5) {
      auto oldList = std::static_pointer_cast<PayloadSourceList<5>>(oldSourcePtr);
      auto newList = std::static_pointer_cast<PayloadSourceList<5>>(newSourcePtr);
      for (size_t l = 0; l < myNumZ; ++l) {
          hadSize += oldList->myObs[l].size() + oldList->myAMObs[l].size();
          newSize += newList->myObs[l].size() + newList->myAMObs[l].size();
      }
  } else {
      auto oldList = std::static_pointer_cast<PayloadSourceList<2>>(oldSourcePtr);
      auto newList = std::static_pointer_cast<PayloadSourceList<2>>(newSourcePtr);
      for (size_t l = 0; l < myNumZ; ++l) {
          hadSize += oldList->myObs[l].size() + oldList->myAMObs[l].size();
          newSize += newList->myObs[l].size() + newList->myAMObs[l].size();
      }
  }

  size_t oldRestore = 0;
  size_t timePurged = 0;
  oldSource.unionMerge(newSource, myHaves, cutoff, timePurged, oldRestore);
  
  myObservationManager.setSourceList(newSource.myID, newSourcePtr);
  
  fLogInfo("{} Had: {} New: {} Kept: {} Expired: {} Final: {}",
    newSource.myName, hadSize, newSize, oldRestore, timePurged, newSize + oldRestore);
}

void
FusionDatabase::dumpSources()
{
  // Don't calculate, etc. if not debug logging
  if (!wouldLogDebug()) {
    return;
  }
  
  size_t counter     = 0;
  size_t mcounter    = 0;
  size_t sizeCounter = 0;
  size_t obsDelta    = 0;
  
  // For all sources
  for (auto it = myObservationManager.begin(); it != myObservationManager.end(); ++it) {
    auto &r = *(it->second);

    // Get size of points.  Probably should be a method
    // I think we keep a running counter save these loops
    size_t numObs     = 0;
    size_t numMObs    = 0;
    size_t numObsCap  = 0;
    size_t numMObsCap = 0;

    if (myObservationManager.getPayloadSize() == 5) {
        auto pl = std::static_pointer_cast<PayloadSourceList<5>>(it->second);
        for (size_t l = 0; l < myNumZ; ++l) {
            numObs     += pl->myObs[l].size();
            numObsCap  += pl->myObs[l].capacity();
            numMObs    += pl->myAMObs[l].size();
            numMObsCap += pl->myAMObs[l].capacity();
        }
        sizeCounter += (numObsCap * sizeof(GenericObservation<5>));
        sizeCounter += (numMObsCap * sizeof(MObservation));
    } else {
        auto pl = std::static_pointer_cast<PayloadSourceList<2>>(it->second);
        for (size_t l = 0; l < myNumZ; ++l) {
            numObs     += pl->myObs[l].size();
            numObsCap  += pl->myObs[l].capacity();
            numMObs    += pl->myAMObs[l].size();
            numMObsCap += pl->myAMObs[l].capacity();
        }
        sizeCounter += (numObsCap * sizeof(GenericObservation<2>));
        sizeCounter += (numMObsCap * sizeof(MObservation));
    }

    fLogInfo("{}: {}: {} v. {} m. Latest: {}", static_cast<uint32_t>(r.myID), r.myName, numObs, numMObs, r.myTime);
    counter  += numObs;
    mcounter += numMObs;
    obsDelta += (numObsCap - numObs);
  }
  
  double vm, rssm;
  OS::getProcessSizeKB(vm, rssm);
  vm   *= 1024;
  rssm *= 1024;
  
  fLogDebug("Total: {} v. {} m. ({}) ~RAM: {} {} , VWaste: {}",
    counter, mcounter, counter + mcounter,
    Strings::formatBytes(sizeCounter), Strings::formatBytes(rssm), Strings::formatBytes(obsDelta));
}
