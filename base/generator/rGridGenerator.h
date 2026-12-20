#pragma once

#include <rIOFakeDataGenerator.h>
#include <rLatLonGrid.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rapio {
/** Synthetic LatLonGrid generator (replaces MRMS create_synthetic_input).
 *
 * Supports moving/growing Gaussian storms, constant fields, gradients,
 * checkerboards, deterministic noise, and all-missing grids.
 */
class GridGenerator : public IOFakeDataGenerator {
public:

  struct Config {
    double                   nwLatDeg   = 37.0;
    double                   nwLonDeg   = -100.0;
    double                   seLatDeg   = 33.0;
    double                   seLonDeg   = -95.0;
    double                   latSpacing = 0.05;
    double                   lonSpacing = 0.05;
    double                   altKM      = 0.0;

    std::string              product = "Reflectivity";
    std::string              units   = "dBZ";
    std::string              colorMap;
    std::vector<std::string> products;

    std::string              pattern     = "storm"; ///< storm | constant | gradient | checker | noise | missing
    float                    constantVal = 30.0f;
    float                    background  = Constants::MissingData;
    float                    peak        = 55.0f;
    size_t                   checkerSize = 4;

    // Moving/growing ellipse parameters (for pattern=storm)
    double                   centerLatDeg    = 0.0;
    double                   centerLonDeg    = 0.0;
    bool                     hasCustomCenter = false;
    double                   rxKM      = 40.0; ///< East-west Gaussian radius (km)
    double                   ryKM      = 25.0; ///< North-south Gaussian radius (km)
    double                   uMs       = 10.0; ///< Eastward advection speed (m/s)
    double                   vMs       = 5.0;  ///< Northward advection speed (m/s)
    double                   gxPerStep = 0.0;  ///< Multiplicative X growth per step (e.g. 0.05)
    double                   gyPerStep = 0.0;  ///< Multiplicative Y growth per step (e.g. -0.02)

    Time                     startTime{ 2026, 2, 24, 21, 0, 0, 0.0 };
    bool                     hasStartTime = false;
    Time                     endTime;
    bool                     hasEndTime      = false;
    size_t                   count           = 10;
    bool                     hasCount        = false;
    TimeDuration             stepInterval    = TimeDuration::Seconds(300);
    TimeDuration             pollInterval    = TimeDuration::Seconds(300);
    bool                     hasPollInterval = false;
    uint32_t                 seed = 42;
  };

  /** Register prototype under "grid" in Factory<IOFakeDataGenerator>. */
  static void
  introduceSelf();

  /** Create a configured stateful instance from a Config struct. */
  static std::shared_ptr<GridGenerator>
  create(const Config& cfg);

  GridGenerator() = default;

  virtual std::string
  getHelpString() const override;

  virtual std::shared_ptr<IOFakeDataGenerator>
  create(const FakeSpec& spec) const override;

  virtual std::vector<Record>
  generateRecords(size_t stepIndex, const Time& time, const std::string& instanceToken) override;

  virtual std::shared_ptr<DataType>
  createDataType(const Record& rec) const override;

private:
  void
  fillGrid(LatLonGrid& grid, size_t stepIndex, const Time& time) const;

  Config myConfig;
  size_t myNumLats = 0;
  size_t myNumLons = 0;
};
} // namespace rapio
