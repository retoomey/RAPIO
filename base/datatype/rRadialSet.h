#pragma once

#include <rDataGrid.h>
#include <rLLH.h>
#include <rTime.h>

namespace rapio {
/** Store collection of pointers for fast access to the RadialSet.
 * Useful for massive loops like in fusion.  Gets around the safety
 * checks, etc.  This works for the 'general' most used fields.
 * With custom arrays you're still stuck with the get methods. */
class RadialSet;
class RadialSetPointerCache : public DataTypePointerCache {
public:
  // Arrays will be nullptr if they don't exist
  ArrayFloat1DPtr bw;       ///< Beamwidth reference array
  ArrayFloat2DPtr cbb;      ///< One Terrain Cumulative beam blockage array per layer
  ArrayFloat2DPtr pbb;      ///< One Terrain Partial beam blockage array per layer
  ArrayByte2DPtr bottomHit; ///< One Terrain bottom hit array per layer
  ArrayFloat2DPtr weights;  ///< Weight array for fusion 2
};

/** A Radial set is a collection of radials containing gates.  This makes
 * it a 2D data structure.  It stores 1D information for each radials.
 * It can store multiple bands of 2D data.
 *
 * @author Robert Toomey
 */
class RadialSet : public DataGrid {
public:

  // Constants for special fields
  static constexpr const char * BeamWidth        = "BeamWidth";
  static constexpr const char * Azimuth          = "Azimuth";
  static constexpr const char * GateWidth        = "GateWidth";
  static constexpr const char * AzimuthalSpacing = "AzimuthalSpacing";
  static constexpr const char * AzimuthSpacing   = "AzimuthSpacing";
  static constexpr const char * NyquistVelocity  = "NyquistVelocity";
  static constexpr const char * RadialTime       = "RadialTime";

  /** Construct uninitialized RadialSet, usually for
   * factories.  You probably want the Create method */
  RadialSet();

  /** Public API for users to create a single band RadialSet quickly,
   * using polar grid style.  RadialSets are typically small enough that
   * we don't gain anything from variable radial length.
   * Note that data is uninitialized/random memory since most algorithms
   * you'll fill it in and it wastes time to double fill it. */
  static std::shared_ptr<RadialSet>
  Create(
    std::string_view TypeName,
    std::string_view Units,
    const LLH        & center,
    const Time       & datatime,
    const float      elevationDegrees,
    const float      firstGateDistanceMeters,
    const float      gateWidthMeters,
    const size_t     num_radials,
    const size_t     num_gates);

  /** Public API for users to clone a RadialSet */
  std::shared_ptr<RadialSet>
  Clone() const;

  /** Remap to another RadialSet resolution, optionally projecting
   * slant range to ground.  Useful for polar algorithms that need to
   * march in vertical polar with multiple elevation angles. */
  std::shared_ptr<RadialSet>
  Remap(const float gateWidthMeters,
    const size_t    num_radials,
    const size_t    num_gates,
    bool            projectToGround);

  /** Normalize a RadialSet if there are non-standard azimuth patterns,
   * typically a sector or jitter overlap in the tilt such as 362 azimuths.
   * We pin to 360 or 720 true azimuths.  This also helps with wrap around
   * in cases where we avoid using ghost cells.  Lak used ghost cells in
   * his image processing so it may come to that at some point. */
  static std::shared_ptr<RadialSet>
  Normalize(std::shared_ptr<RadialSet> rsIn);

  /** Adjust radial velocity gate values (assumed to be in m/s) in-place for storm motion (SRM).
   * @param speedMs Storm motion speed in m/s
   * @param directionDeg Storm motion direction in degrees */
  void
  stormMotionAdjust(float speedMs, float directionDeg);

  /** Get a pointer cache to critical things.  Note, changing the RadialSet
   * massively might invalidate these pointers.  They can also go out of scope.
   */
  std::shared_ptr<DataTypePointerCache>
  getDataTypePointerCache() override
  {
    // Cache the storage...
    if (myPointerCache == nullptr) {
      myPointerCache     = std::make_shared<RadialSetPointerCache>();
      myPointerCache->dt = this;
    }
    auto p  = std::static_pointer_cast<RadialSetPointerCache>(myPointerCache);
    auto& n = *p;

    // ...But we update it in case things changed
    // All these objects are cached as shared_ptr in RadialSet
    // So they will stay in scope.
    // Humm this is creating.  Do we always need it?
    n.project = getProjection().get(); // Using primary (main one)

    n.bw        = getFloat1DPtr(BeamWidth);
    n.cbb       = getFloat2DPtr(Constants::TerrainCBBPercent);
    n.pbb       = getFloat2DPtr(Constants::TerrainPBBPercent);
    n.bottomHit = getByte2DPtr(Constants::TerrainBeamBottomHit);
    n.weights   = getFloat2DPtr("Weights");

    return myPointerCache;
  }

  /** Return the location of the radar. */
  const LLH&
  getRadarLocation() const
  {
    // We use the location as the center
    return myLocation;
  };

  /** Elevation of radial set */
  AngleDegs
  getElevationDegs() const
  {
    return (myElevAngleDegs);
  };

  /** Radar name for radial set, if any */
  std::string
  getRadarName() const
  {
    std::string aName;

    getString("radarName-value", aName);
    return aName;
  }

  /** Radar VCP number for radial set, if any */
  int
  getVCP() const
  {
    int vcp = -99;
    std::string vcpstr;

    getString("vcp-value", vcpstr);
    try {
      vcp = std::stoi(vcpstr);
    }catch (const std::exception&) { }
    return vcp;
  }

  /** Cached sin of elevation angle, used in speed calculations in volumes */
  double
  getElevationCos() const
  {
    return (myElevCos);
  }

  /** Cached tan of elevation angle, used in speed calculation in volumes */
  double
  getElevationTan() const
  {
    return (myElevTan);
  }

  /** Get an estimated gatewidth of RadialSet, this will be gatewidth of first radial, if any */
  LengthKMs
  getGateWidthKMs() const
  {
    LengthKMs widthKM = .250;
    auto& gw = getFloat1DRef(GateWidth);

    if (gw.size() > 0) {
      widthKM = gw[0] / 1000.0;
    }
    return widthKM;
  }

  /** Set the target elevation of this sweep. */
  void
  setElevationDegs(AngleDegs targetElev)
  {
    myElevAngleDegs = targetElev;
    myElevCos       = cos(targetElev * DEG_TO_RAD);
    myElevTan       = tan(targetElev * DEG_TO_RAD);
    // We also use elevation as our subtype, so update that
    setSubType(getGeneratedSubtype());
  };

  /** Set the radar name for this radial set */
  void
  setRadarName(std::string_view aName)
  {
    setDataAttributeValue("radarName", aName, "dimensionless");
  }

  /** Set the radar vcp number */
  void
  setVCP(int vcp)
  {
    setDataAttributeValue("vcp", std::to_string(vcp), "dimensionless");
  }

  // -----------------------
  // Vector access

  /** Allow reader/writer access to full vector */
  std::shared_ptr<Array<float, 1> >
  getAzimuthVector(){ return getFloat1D(Azimuth); }

  /** Return quick ref to azimuths */
  ArrayFloat1DRef
  getAzimuthRef()
  {
    return (getFloat1D(Azimuth))->ref();
  }

  /** Allow reader/writer access to full vector */
  std::shared_ptr<Array<float, 1> >
  getAzimuthSpacingVector() const
  {
    auto array = getFloat1D(AzimuthalSpacing);

    if (array == nullptr) {
      array = getFloat1D(AzimuthSpacing);
    }
    if (array == nullptr) {
      array = getFloat1D(BeamWidth);
    }
    return array;
  }

  /** Allow reader/writer access to full vector */
  std::shared_ptr<Array<float, 1> >
  getBeamWidthVector(){ return getFloat1D(BeamWidth); }

  /** Return quick ref to beam width, assuming it exists. */
  ArrayFloat1DRef
  getBeamWidthRef()
  {
    return (getFloat1D(BeamWidth))->ref();
  }

  /** Allow reader/writer access to full vector */
  std::shared_ptr<Array<float, 1> >
  getGateWidthVector(){ return getFloat1D(GateWidth); }

  // ------------------------------------------------
  // Nyquist is optional and special. It can be global,
  // or a dedicated array per radial

  /** Get the global Nyquist Velocity (checking legacy and modern attribute names). */
  float
  getGlobalNyquistVelocity() const;

  /** Set a single global Nyquist Velocity. This wipes any existing Nyquist arrays. */
  void
  setGlobalNyquistVelocity(float nyquist);

  /** Check if the full 1D Array exists for Nyquist Velocity */
  bool
  haveNyquistArray() const;

  /** Allow reader/writer access to full vector (call be nullptr) */
  std::shared_ptr<Array<float, 1> >
  getNyquistVector(){ return getFloat1D(NyquistVelocity); }

  /** Return quick ref to Nyquist vector, assuming it exists.
   * It is up to caller to call hasNyquistArray first or you will
   * crash. */
  ArrayFloat1DRef
  getNyquistRef()
  {
    return (getFloat1D(NyquistVelocity))->ref();
  }

  /** Add a Nyquist 1D Array. This wipes any existing global Nyquist attributes. */
  void
  addNyquistArray(float initialValue = 0);

  // ------------------------------------------------
  // RadialTime optional and special.  It's a delta
  // from the DataType time

  bool
  haveRadialTimeArray();

  std::shared_ptr<Array<int, 1> >
  getRadialTimeVector(){ return getInt1D(RadialTime); }

  ArrayInt1DRef
  getRadialTimeRef()
  {
    return (getInt1D(RadialTime))->ref();
  }

  void
  addRadialTimeArray(int initialValue = 0);

  // ------------------------------------------------

  /** Get number of radials for radial set */
  size_t
  getNumRadials() const
  {
    return myDims.size() > 0 ? myDims[0].size() : 0;
  };

  /** Get number of gates for radial set */
  size_t
  getNumGates() const
  {
    return myDims.size() > 1 ? myDims[1].size() : 0;
  };

  /** Distance from radar center to the first gate */
  double
  getDistanceToFirstGateM() const
  {
    return myFirstGateDistanceM;
  };

  /** Generated default string for subtype from the data */
  virtual std::string
  getGeneratedSubtype() const override;

  /** Projection for data type */
  virtual std::shared_ptr<DataProjection>
  getProjection(const std::string& layer = Constants::PrimaryDataName) override;

  /** Update global attribute list for RadialSet */
  virtual void
  updateGlobalAttributes(std::string_view encoded_type) override;

  /** Sync any internal stuff to data from current attribute list,
   * return false on fail. */
  virtual bool
  initFromGlobalAttributes() override;

  /** Validate mandatory RadialSet arrays */
  void
  validateArrays(bool warnOnMissing, float gateWidthMeters);

  /** Initialize a RadialSet to given parameters */
  bool
  init(
    std::string_view TypeName,
    std::string_view Units,
    const LLH        & center,
    const Time       & datatime,
    const float      elevationDegrees,
    const float      firstGateDistanceMeters,
    const float      gateWidthMeters,
    const size_t     num_radials,
    const size_t     num_gates);

  /** Handle post read by sparse uncompression if wanted */
  virtual void
  postRead(IOConfig& keys) override;

  /** Make ourselves MRMS sparse iff we're non-sparse.  This keeps
   * any DataGrid writers like netcdf generic not knowing about our
   * special sparse formats. */
  virtual void
  preWrite(IOConfig& keys) override;

  /** Make ourselves MRMS non-sparse iff we're sparse */
  virtual void
  postWrite(IOConfig& keys) override;

  // ------------------------------------------------
  // Terrain information methods
  // Optional arrays if a polar terrain has been run on this RadialSet

  /** Add or prepare the terrain arrays, pointers, and access methods.
   * Call this before calling haveTerrain or the array fetch routines.
   * If you're crashing calling the terrain ref functions, you probably
   * didn't do this. */
  void
  initTerrain();

  /** Do we have valid terrain arrays? */
  inline bool
  haveTerrain() const
  {
    return myHaveTerrain;
  }

  /** Return quick ref to terrain CBB, valid if have terrain is true */
  ArrayFloat2DRef
  getTerrainCBBPercentRef()
  {
    return (getFloat2D(Constants::TerrainCBBPercent))->ref();
  }

  /** Return quick ref to terrain PBB, valid if have terrain is true */
  ArrayFloat2DRef
  getTerrainPBBPercentRef()
  {
    return (getFloat2D(Constants::TerrainPBBPercent))->ref();
  }

  /** Return quick ref to terrain bottom hit, valid if have terrain is true */
  ArrayByte2DRef
  getTerrainBeamBottomHitRef()
  {
    return (getByte2D(Constants::TerrainBeamBottomHit))->ref();
  }

  // ------------------------------------------------

protected:

  /** Deep copy our fields to a new subclass */
  void
  deep_copy(const std::shared_ptr<RadialSet>& n) const;

  /** The elevation angle of radial set in degrees */
  double myElevAngleDegs;

  /** The cached cos of current elevation angle */
  double myElevCos;

  /** The cached tan of current elevation angle */
  double myElevTan;

  /** Distance to the first gate */
  double myFirstGateDistanceM;

  /** Do we have the terrain arrays? */
  bool myHaveTerrain;
};
}
