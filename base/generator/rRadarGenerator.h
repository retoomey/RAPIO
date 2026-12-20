#pragma once

#include <rIOFakeDataGenerator.h>
#include <rLLH.h>
#include <rRadialSet.h>
#include <rTerrainBlockage.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace rapio {
/** Synthetic polar radar (RadialSet) generator.
 *
 * Supports:
 * - Standard NEXRAD VCP presets (11, 12, 21, 31, 32, 35, 212, 215) or custom elevs=
 * - Full geometry overrides (bw, az, gw, range, gates, firstgate, az_offset, lat/lon/alt)
 * - Fill patterns: gradient, constant, testgrid, missing, sparse_elev, cell (3D Gaussian storm)
 * - Optional terrain blockage (lak or 2me) with 2-way power loss
 * - Multi-product emission: primary product (default Reflectivity), BeamBlockage, HybridScan
 */
class RadarGenerator : public IOFakeDataGenerator {
public:

  /** Programmatic configuration for RadarGenerator (used by both URL parser and tests). */
  struct Config {
    std::string              radarName = "KTLX";
    LLH                      center;
    bool                     hasCustomCenter = false;

    std::vector<int>         vcps = { 212 };
    std::vector<float>       elevations; ///< Explicit override; if empty, populated from vcps
    int                      displayVcp = 212;

    float                    beamWidthDegs = 0.0f; ///< <= 0 means lookup from ConfigRadarInfo (fallback 1.0)
    float                    azSpacingDegs = 1.0f;
    float                    azOffsetDegs  = 0.0f;
    float                    gateWidthM    = 250.0f;
    float                    rangeKMs      = 250.0f;
    size_t                   numGates      = 0; ///< 0 means compute from rangeKMs / gateWidthM
    float                    firstGateM    = 0.0f;

    std::string              pattern; ///< Empty = "constant" when terrain active, else "gradient"
    float                    constantValue = 30.0f;
    float                    valMin        = 0.0f;
    float                    valMax        = 60.0f;
    float                    background    = Constants::MissingData;

    // 3D Gaussian storm cell parameters (for pattern=cell)
    double                   cellLatDeg    = 0.0;
    double                   cellLonDeg    = 0.0;
    bool                     hasCellLatLon = false;
    double                   cellAltKM     = 4.0;
    double                   cellRadiusKM  = 25.0;
    double                   cellHeightKM  = 4.0;
    double                   cellUms       = 0.0; ///< Eastward advection speed (m/s)
    double                   cellVms       = 0.0; ///< Northward advection speed (m/s)
    float                    cellPeak      = 60.0f;

    // Terrain blockage parameters
    std::string              terrainSpec; ///< e.g. "lak:/dems", "2me:/dems/KTLX.nc", or "/dems/KTLX.nc"
    bool                     twoWayLoss  = false;
    float                    blockThresh = 0.5f;

    // Products & schedule
    std::vector<std::string> products; ///< Empty = { "Reflectivity" }
    std::string              primaryProduct = "Reflectivity";
    std::string              units      = "dBZ";
    size_t                   volumes    = 1;
    bool                     hasVolumes = false;

    Time                     startTime{ 2026, 2, 24, 21, 0, 0, 0.0 };
    bool                     hasStartTime = false;
    Time                     endTime;
    bool                     hasEndTime      = false;
    size_t                   count           = 0;
    bool                     hasCount        = false;
    TimeDuration             stepInterval    = TimeDuration::Seconds(21);
    TimeDuration             pollInterval    = TimeDuration::Seconds(21);
    bool                     hasPollInterval = false;
    uint32_t                 seed = 42;
  };

  /** Register prototype under "radar" in Factory<IOFakeDataGenerator>. */
  static void
  introduceSelf();

  /** Return elevation angle list (degrees) for a known NEXRAD VCP, or empty if unknown. */
  static std::vector<float>
  getVCPElevations(int vcp);

  /** Create a configured stateful instance from a Config struct. */
  static std::shared_ptr<RadarGenerator>
  create(const Config& cfg);

  RadarGenerator() = default;

  virtual std::string
  getHelpString() const override;

  virtual std::shared_ptr<IOFakeDataGenerator>
  create(const FakeSpec& spec) const override;

  virtual std::vector<Record>
  generateRecords(size_t stepIndex, const Time& time, const std::string& instanceToken) override;

  virtual std::shared_ptr<DataType>
  createDataType(const Record& rec) const override;

private:
  /** Construct a base RadialSet with geometry and metadata populated. */
  std::shared_ptr<RadialSet>
  buildRadialSetShell(
    const std::string& productName,
    const std::string& units,
    const std::string& colorMap,
    float            elevDegs,
    const Time       & time) const;

  /** Fill primary 2D array according to myConfig.pattern. */
  void
  fillPattern(RadialSet& rs, size_t stepIndex, float elevDegs, const Time& time) const;

  /** Apply terrain blockage attenuation to a primary product RadialSet. */
  void
  applyTerrainAttenuation(const std::shared_ptr<RadialSet>& rs) const;

  /** Compute effective blockage fraction accounting for optional two-way loss. */
  float
  effectiveBlockage(float cbb) const;

  /** Fill a BeamBlockage RadialSet. */
  void
  fillBeamBlockage(const std::shared_ptr<RadialSet>& rs) const;

  /** Lazily build and return a cloned HybridScan RadialSet stamped with time. */
  std::shared_ptr<RadialSet>
  buildHybridScan(const Time& time) const;

  /** Legacy elevation-keyed sparse fill values. */
  static float
  getFillValueForAngle(float angle);

  /** Load DEM and construct TerrainBlockage from myConfig.terrainSpec. */
  static std::shared_ptr<TerrainBlockage>
  createTerrain(const Config& cfg, const LLH& center, float rangeKMs);

  Config myConfig;
  size_t myNumRadials = 360;
  size_t myNumGates   = 1000;

  std::shared_ptr<TerrainBlockage> myTerrainBlockage;
  mutable std::mutex myTerrainMutex;
  mutable std::shared_ptr<RadialSet> myCachedHybridScan;
};
} // namespace rapio
