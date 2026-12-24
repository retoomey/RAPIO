#pragma once

#include <RAPIO.h>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace rapio {
inline float
LWC_formula(float dbz)
{
  if (Constants::isGood(dbz)) {
    if (dbz > 56.0f) {
      dbz = 56.0f;
    }
    float db = std::pow(10.0f, 0.1f * dbz);
    return 3.44E-06f * std::pow(db, (4.0f / 7.0f));
  } else {
    fLogSevere("--->LWC_formula:  Bad dbz Data dbz={}", dbz);
    return 0.0f;
  }
}

// ---------------------------------------------------------
// DYNAMIC GRID CALCULATION (ALIGNED TO CONUS)
// ---------------------------------------------------------
inline std::shared_ptr<rapio::LatLonGrid>
createAlignedSubGrid(float radiusKMs, std::shared_ptr<rapio::RadialSet> rs)
{
  rapio::LLH radarLoc = rs->getLocation();
  float radarLat      = radarLoc.getLatitudeDeg();
  float radarLon      = radarLoc.getLongitudeDeg();

  // Define our target domain limits AND the Master CONUS anchor
  float latSpacing = 0.01f;
  float lonSpacing = 0.01f;

  // DEFAULT snap to grid: CONUS nw(50.0, -130.0)
  float masterNorth = 50.0f;
  float masterWest  = -130.0f;

  // Convert radiusKMs to Lat/Lon degrees using RAPIO constants
  float latOffset = (radiusKMs / rapio::Constants::EarthRadiusKM) * rapio::Constants::DegreesPerRadian;
  float lonOffset = latOffset / std::cos(radarLat * rapio::Constants::RadiansPerDegree);

  // Calculate the unaligned (raw) bounding box
  float rawNorth = radarLat + latOffset;
  float rawSouth = radarLat - latOffset;
  float rawWest  = radarLon - lonOffset;
  float rawEast  = radarLon + lonOffset;

  // SNAP the boundaries to the master CONUS grid
  float snappedNorth = masterNorth - std::round((masterNorth - rawNorth) / latSpacing) * latSpacing;
  float snappedSouth = masterNorth - std::round((masterNorth - rawSouth) / latSpacing) * latSpacing;

  float snappedWest = masterWest + std::round((rawWest - masterWest) / lonSpacing) * lonSpacing;
  float snappedEast = masterWest + std::round((rawEast - masterWest) / lonSpacing) * lonSpacing;

  // Calculate dimensions using the snapped boundaries
  size_t numLats = static_cast<size_t>(std::round((snappedNorth - snappedSouth) / latSpacing));
  size_t numLons = static_cast<size_t>(std::round((snappedEast - snappedWest) / lonSpacing));

  // Create the perfectly aligned North-West anchor point
  rapio::LLH nwAnchor(snappedNorth, snappedWest, radarLoc.getHeightKM());

  return rapio::LatLonGrid::Create(
    rs->getTypeName(),
    rs->getUnits(),
    nwAnchor,
    rs->getTime(),
    latSpacing,
    lonSpacing,
    numLats,
    numLons
  );
}

// Note: Inaccurate nearest neighbor
class NearestNeighborCallback : public rapio::LatLonGridCallback {
public:
  std::shared_ptr<rapio::DataProjection> proj;

  explicit NearestNeighborCallback(std::shared_ptr<rapio::DataProjection> p) : proj(std::move(p)){ }

  void
  handlePixel(rapio::LatLonGridIterator * iterator) override
  {
    double val = proj->getValueAtLL(
      iterator->getCurrentLatDegs(),
      iterator->getCurrentLonDegs()
    );

    iterator->setValue(static_cast<float>(val));
  }
};

// Note: Fast
class FiveGateCrossCallback : public rapio::LatLonGridCallback {
public:
  std::shared_ptr<rapio::RadialSetProjection> rsProj;
  float radarLat;
  float radarLon;

  rapio::ArrayFloat2DPtr rawDataPtr;
  int numRadials;
  int numGates;

  FiveGateCrossCallback(
    std::shared_ptr<rapio::RadialSetProjection> p,
    float rLat, float rLon,
    rapio::RadialSet& radialSet)
    : rsProj(std::move(p)),
    radarLat(rLat),
    radarLon(rLon),
    rawDataPtr(radialSet.getFloat2DPtr(rapio::Constants::PrimaryDataName)),
    numRadials(static_cast<int>(radialSet.getNumRadials())),
    numGates(static_cast<int>(radialSet.getNumGates())){ }

  void
  handlePixel(rapio::LatLonGridIterator * iterator) override
  {
    if (!rsProj || !rawDataPtr || (numRadials <= 0) || (numGates <= 0)) { return; }

    float pixelLat = iterator->getCurrentLatDegs();
    float pixelLon = iterator->getCurrentLonDegs();

    float azDegs;
    float rangeMeters;

    rapio::Project::LatLonToAzRange(
      radarLat, radarLon, pixelLat, pixelLon, azDegs, rangeMeters
    );

    int r, g;

    if (!rsProj->AzRangeToRadialGate(azDegs, rangeMeters / 1000.0, r, g)) {
      iterator->setValue(rapio::Constants::DataUnavailable);
      return;
    }

    double sum = 0.0;
    int count  = 0;

    auto addGate = [&](int testR, int testG) {
        if ((testG >= 0) && (testG < numGates)) {
          if (testR < 0) { testR = numRadials - 1; }
          if (testR >= numRadials) { testR = 0; }

          float val = (*rawDataPtr)[testR][testG];

          if (rapio::Constants::isGood(val)) {
            sum += val;
            count++;
          }
        }
      };

    addGate(r, g);         // Center
    addGate(r + 1, g);     // Right (Azimuth +)
    addGate(r - 1, g);     // Left  (Azimuth -)
    addGate(r, g + 1);     // Up    (Range +)
    addGate(r, g - 1);     // Down  (Range -)

    if (count > 0) {
      iterator->setValue(static_cast<float>(sum / count));
    } else {
      iterator->setValue(rapio::Constants::DataUnavailable);
    }
  }
};

// Note: Slow
class CressmanGridCallback : public rapio::LatLonGridCallback {
public:
  std::shared_ptr<rapio::RadialSetProjection> rsProj;
  float radarLat;
  float radarLon;

  CressmanGridCallback(std::shared_ptr<rapio::DataProjection> p, float rLat, float rLon)
    : radarLat(rLat), radarLon(rLon)
  {
    rsProj = std::dynamic_pointer_cast<rapio::RadialSetProjection>(p);
  }

  void
  handlePixel(rapio::LatLonGridIterator * iterator) override
  {
    if (!rsProj) { return; }

    float pixelLat = iterator->getCurrentLatDegs();
    float pixelLon = iterator->getCurrentLonDegs();

    float centerAzDegs;
    float centerRangeMeters;

    rapio::Project::LatLonToAzRange(
      radarLat, radarLon,
      pixelLat, pixelLon,
      centerAzDegs, centerRangeMeters
    );

    double centerRangeKMs = centerRangeMeters / 1000.0;
    double radiusKMs      = 1.0;

    double azRadius = (centerRangeKMs > 0) ?
      (radiusKMs / centerRangeKMs) * rapio::Constants::DegreesPerRadian : 0;

    double sumValue  = 0.0;
    double sumWeight = 0.0;
    int validCount   = 0;

    for (double rOffset = -radiusKMs; rOffset <= radiusKMs; rOffset += (radiusKMs / 2.0)) {
      for (double aOffset = -azRadius; aOffset <= azRadius; aOffset += (azRadius / 2.0)) {
        double sampleAz    = centerAzDegs + aOffset;
        double sampleRange = centerRangeKMs + rOffset;

        if (sampleAz >= 360.0) { sampleAz -= 360.0; }
        if (sampleAz < 0.0) { sampleAz += 360.0; }

        double val;
        int rIdx, gIdx;

        if (rsProj->getValueAtAzRange(sampleAz, sampleRange, val, rIdx, gIdx)) {
          if (rapio::Constants::isGood(val)) {
            double arcDist = (aOffset * rapio::Constants::RadiansPerDegree) * centerRangeKMs;
            double dist    = std::sqrt((rOffset * rOffset) + (arcDist * arcDist));

            if (dist < std::numeric_limits<double>::epsilon()) {
              iterator->setValue(static_cast<float>(val));
              return;
            }

            double weight = 1.0 / dist;
            sumValue  += val * weight;
            sumWeight += weight;
            validCount++;
          }
        }
      }
    }

    if (validCount > 0) {
      iterator->setValue(static_cast<float>(sumValue / sumWeight));
    } else {
      iterator->setValue(rapio::Constants::DataUnavailable);
    }
  }
};

class PolarVIL : public rapio::PolarAlgorithm {
protected:
  bool polar_only = false;

public:
  PolarVIL(){ }

  virtual void
  processNewData(rapio::RAPIOData& d) override
  {
    auto r = d.datatype<rapio::RadialSet>();

    if (r != nullptr) {
      // Safely adds the tilt to our virtual volume without triggering output generation.
      processRadialSet(r);
    }
  }

  virtual void
  processHeartbeat(const rapio::Time& /*n*/, const rapio::Time& /*p*/) override
  {
    if (!myElevationVolume) {
      return;
    }

    auto& tilts   = myElevationVolume->getVolume();
    bool haveTime = false;
    rapio::Time latestTime;

    for (const auto& tilt : tilts) {
      if (!tilt) { continue; }
      if (!haveTime || (tilt->getTime() > latestTime)) {
        latestTime = tilt->getTime();
        haveTime   = true;
      }
    }

    if (haveTime) {
      fLogInfo("Heartbeat fired! Generating VIL stamped at actual data time: {}", latestTime.getString());
      processVolume(latestTime, 0.0f, "AzRan");
    }
  }

  virtual void
  declareOptions(rapio::RAPIOOptions& o) override
  {
    o.setDescription("PolarVIL creates a single-radar polar VIL product.");
    // VIL is a reflectivity only algorithm. Nothing else is possible.
    o.setDefaultValue("I", "Reflectivity");
    o.boolean("p", "Limits the rPolarVIL to polar only output");
  }

  virtual void
  processOptions(RAPIOOptions& o) override
  {
    polar_only = o.getBoolean("p");
  }

  virtual void
  processVolume(const Time& useTime, float /*useElevDegs*/, const std::string& useSubtype) override
  {
    class VILCallback : public ElevationVolumeCallback {
public:
      // Pre-allocate our 2D array: myHeights[tilt_index][gate_index]
      std::vector<std::vector<float> > myHeights;

      virtual void
      handleBeginLoop(RadialSetIterator * it, const RadialSet& radial) override
      {
        ElevationVolumeCallback::handleBeginLoop(it, radial);

        auto& pc            = getPointerCache();
        auto const numgates = radial.getNumGates();

        myHeights.resize(pc.size());

        for (size_t i = 0; i < pc.size(); ++i) {
          RadialSetPointerCache * p = static_cast<RadialSetPointerCache *>(pc[i]);
          if (!p || !p->dt) {
            myHeights[i].clear();
            continue;
          }
          auto * rs = static_cast<RadialSet *>(p->dt);

          auto elevDegs         = rs->getElevationDegs();
          auto stationHeightKMs = rs->getLocation().getHeightKM();

          myHeights[i].resize(numgates);
          for (size_t g = 0; g < numgates; ++g) {
            auto atRangeKM = getRanges()[i][g];
            myHeights[i][g] = Project::attenuationHeightKMs(stationHeightKMs, atRangeKM, elevDegs);
          }
        }
      }

      virtual void
      handleGate(RadialSetIterator * it) override
      {
        const auto atAzDegs = it->getCenterAzimuthDegs();
        const auto g        = it->getCurrentGate();

        auto& pc = getPointerCache();

        if (pc.empty()) {
          it->setValue(Constants::DataUnavailable);
          return;
        }

        float vil         = 0.0f;
        bool weatherfound = false;
        bool missingMask  = false;
        int radialNo, gateNo;
        double value;

        float lastHeightKM = -10000.0f;
        float lastLWC      = 0.0f;

        // Iterate vertically through the tilts from top to bottom
        for (size_t idx = pc.size(); idx-- > 0;) {
          RadialSetPointerCache * p = static_cast<RadialSetPointerCache *>(pc[idx]);
          if (!p || !p->project) { continue; }
          RadialSetProjection * proj = static_cast<RadialSetProjection *>(p->project);

          auto atRangeKM = getRanges()[idx][g];

          if (proj->getValueAtAzRange(atAzDegs, atRangeKM, value, radialNo, gateNo)) {
            missingMask = true;

            if (Constants::isGood(value)) {
              float currentHeightKM = myHeights[idx][g];
              float currentLWC      = LWC_formula(static_cast<float>(value));

              if (lastHeightKM > -1000.0f) {
                float hdiff = lastHeightKM - currentHeightKM;
                if (hdiff < 0) {
                  hdiff = 0;
                }
                float avgLWC = (lastLWC + currentLWC) / 2.0f;
                vil += avgLWC * (hdiff * 1000.0f);
              }

              lastHeightKM = currentHeightKM;
              lastLWC      = currentLWC;
              weatherfound = true;
            }
          }
        }

        // Integrate the lowest beam down to the ground
        if (weatherfound) {
          RadialSetPointerCache * lowPc = static_cast<RadialSetPointerCache *>(pc[0]);
          if (lowPc && lowPc->dt) {
            auto * lowest_rs     = static_cast<RadialSet *>(lowPc->dt);
            float groundHeightKM = lowest_rs->getLocation().getHeightKM();

            if (lastHeightKM > groundHeightKM) {
              float hdiff = lastHeightKM - groundHeightKM;
              vil += lastLWC * (hdiff * 1000.0f);
            }
          }
        }

        if (weatherfound) {
          it->setValue(vil);
        } else {
          it->setValue(missingMask ? Constants::MissingData : Constants::DataUnavailable);
        }
      }
    };

    if (!myElevationVolume) { return; }

    auto& tilts = myElevationVolume->getVolume();

    if (tilts.size() < 1) { return; }

    auto vil = createOutputRadialSet(useTime, 0.0, "VIL", useSubtype);

    if (vil == nullptr) { return; }

    vil->setDataAttributeValue("ColorMap", "VIL");
    vil->setUnits("kg/m^2");

    VILCallback myCallback;

    myCallback.addVolume(*myElevationVolume);
    RadialSetIterator iter(*vil);

    iter.iterateRadialGates(myCallback);

    IOConfig myOverride;

    myOverride.set("fileprefix", "{source}/{datatype}/{subtype}/00.00/{time}");
    writeOutputProduct(vil->getTypeName(), vil, myOverride);

    if (!polar_only) {
      rapio::LLH radarLoc = vil->getLocation();
      float radarLat      = radarLoc.getLatitudeDeg();
      float radarLon      = radarLoc.getLongitudeDeg();

      auto targetGrid = createAlignedSubGrid(400.0, vil);
      auto projection = vil->getProjection(rapio::Constants::PrimaryDataName);

      rapio::LatLonGridIterator gridIt(*targetGrid);
      FiveGateCrossCallback gridCb(
        std::dynamic_pointer_cast<rapio::RadialSetProjection>(projection),
        radarLat, radarLon,
        *vil
      );

      gridIt.iterate(gridCb);

      std::string radarName;
      vil->getString("radarName-value", radarName);
      targetGrid->setDataAttributeValue("radarName", radarName);
      targetGrid->setDataAttributeValue("ColorMap", "VIL");
      targetGrid->setTypeName("VIL");
      targetGrid->setSubType("LatLon");

      writeOutputProduct(targetGrid->getTypeName(), targetGrid, myOverride);
    }
  }
};
} // namespace rapio
