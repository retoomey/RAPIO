#pragma once

#include <rConstants.h>

#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

namespace rapio {
/** Represents a sector of Latitude Longitude that is broken up into a grid,
 * with the ability to mark a subset of that area.
 *
 * FIXME: I use grids other places so maybe combine/simplify this.  The image marching
 * and lat lon grids, etc. might just have a shared object.  There is a LLCoverage
 * in DataProjection that's used slightly differently and a bit messier.
 *
 * @author Robert Toomey
 **/
class LLCoverageArea
{
public:

  /** Create a blank coverage grid */
  LLCoverageArea() = default;

  /** Create a coverage grid */
  LLCoverageArea(AngleDegs north, AngleDegs west, AngleDegs south, AngleDegs east, AngleDegs southDelta,
    AngleDegs eastSpacing,
    size_t aNumX, size_t aNumY) : nwLat(north), nwLon(west), seLat(south), seLon(east),
    latSpacing(southDelta), lonSpacing(eastSpacing), startX(0), startY(0), numX(aNumX), numY(aNumY)
  {
    sync();
  }

  /** Sync anything relying on the values, such as distances */
  void
  sync();

  /** Set values, called by readers */
  void
  set(AngleDegs north, AngleDegs west, AngleDegs south, AngleDegs east, AngleDegs southDelta,
    AngleDegs eastSpacing, size_t aNumX, size_t aNumY);

  /** Lookup a string such as "NMQWD" and return the incr/upto lists used
   * to generate a height list */
  bool
  lookupIncrUpto(std::string_view key, std::vector<int>& incr, std::vector<int>& upto);

  /** Parse the heights from parameter information such as "ne" and "55, -130" */
  bool
  parseHeights(std::string_view label, std::string_view list, std::vector<double>& heightsMs);

  /** Parse a pair of degrees, used for nw, se, and spacing functions */
  bool
  parseDegrees(std::string_view label, std::string_view p, AngleDegs& lat, AngleDegs& lon);

  /** Parse from strings, used to generate from command line options.  This supports
   * the legacy -t -b -s and the combined cleaner -grid option */
  bool
  parse(std::string_view grid, std::string_view t = "", std::string_view b = "", std::string_view s = "");

  /** Inset our grid to a given radar center and range */
  LLCoverageArea
  insetRadarRange(
    // Input Radar center and max range for box clipping.
    AngleDegs cLat, AngleDegs cLon, LengthKMs rangeKMs
  ) const;

  /** Partition our grid into X by Y subgrids.  X is east-west, Y is north-south.
   * Tiles will be numbered from left to right 0 at the northwest corner in row major.
   * For example, for a 3, 2 tiling, there will be 6 total tiles, in the following
   * order (base 1):
   * 1 2 3
   * 4 5 6
   */
  bool
  tile(const size_t x, const size_t y, std::vector<LLCoverageArea>& tiles) const;

  inline AngleDegs
  getNWLat() const { return nwLat; } ///<Get north side of box

  inline AngleDegs
  getNWLon() const { return nwLon; } ///<Get west side of box

  inline AngleDegs
  getSELat() const { return seLat; } ///<Get south side of box

  inline AngleDegs
  getSELon() const { return seLon; } ///<Get east side of box

  inline AngleDegs
  getLatSpacing() const { return latSpacing; } ///<Get the spacing per cell east to west

  inline AngleDegs
  getLonSpacing() const { return lonSpacing; } ///<Get the spacing per cell north to south

  inline size_t
  getStartX() const { return startX; } ///<Get the start X

  inline size_t
  getStartY() const { return startY; } ///<Get the start Y

  inline size_t
  getNumX() const { return numX; } ///<Get the total X count

  inline size_t
  getNumY() const { return numY; } ///<Get the total Y count

  inline size_t
  getNumZ() const { return heightsKM.size(); } // <Get the number of optional layers

  inline LengthKMs
  getLatKMPerPixel() const { return latKMPerPixel; } ///< Estimate of KMs per cell in latitude

  inline LengthKMs
  getLonKMPerPixel() const { return lonKMPerPixel; } ///< Estimate of KMS per cell in longitude

  /** Get the list of optional heights */
  std::vector<double>
  getHeightsKM() const { return heightsKM; }

  /** Get unique parse string using a _ format that can be used as part of a unique folder name */
  std::string
  getParseUniqueString() const;

  /** Comparison of grid coverage */
  bool
  operator == (const LLCoverageArea& other) const;

  /** Not equal test */
  bool
  operator != (const LLCoverageArea& other) const
  {
    return !(*this == other);
  }

  /** Allow operator << to access our internal fields */
  friend std::ostream&
  operator << (std::ostream&, const LLCoverageArea&);

protected:
  // Angles of the four sides
  AngleDegs nwLat = 0.0; ///< North side of box
  AngleDegs nwLon = 0.0; ///< West side of box
  AngleDegs seLat = 0.0; ///< South side of box
  AngleDegs seLon = 0.0; ///< East side of box

  // Marching information
  AngleDegs latSpacing = 0.0; ///< Spacing per cell east to west
  AngleDegs lonSpacing = 0.0; ///< Spacing per cell north to south

  // Index information
  size_t startX = 0; ///< Starting grid X or longitude cell
  size_t startY = 0; ///< Starting grid Y or latitude cell

  size_t numX = 0; ///< Total number of longitude cells
  size_t numY = 0; ///< Total number of latitude cells

  LengthKMs latKMPerPixel = 0.0; ///< Estimate of KMs per cell in latitude
  LengthKMs lonKMPerPixel = 0.0; ///< Estimate of KMS per cell in longitude

  /** An optional collection of heights in meters */
  std::vector<double> heightsKM;

  /** If created by parsing heights, this holds the unique string
   * that was used before parsing */
  std::string myHeightParse;
};

std::ostream&
operator << (std::ostream&, const LLCoverageArea&);
}

/** Format library support for LLCoverageArea */
template <>
struct fmt::formatter<rapio::LLCoverageArea> {
  constexpr auto
  parse(fmt::format_parse_context& ctx)
  {
    return ctx.begin();
  }

  template <typename FormatContext>
  auto
  format(const rapio::LLCoverageArea& g, FormatContext& ctx) const
  {
    return fmt::format_to(
      ctx.out(),
      "nw({}, {}) se({}, {}) s({}, {}) numheights({}) cells(start: {}, {}, size: {}, {})",
      g.getNWLat(), g.getNWLon(), g.getSELat(), g.getSELon(),
      g.getLatSpacing(), g.getLonSpacing(),
      g.getNumZ(), // heightsKM.size()
      g.getStartX(), g.getStartY(),
      g.getNumX(), g.getNumY()
    );
  }
};
