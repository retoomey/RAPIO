#pragma once

#include <rDataType.h>
#include <rColor.h>
#include <rURL.h>

#include <memory>
#include <map>
#include <string_view>

namespace rapio
{
/** Store a constant or linear/gradiant color bin directly. Was subclasees, but
 * this is much faster in practice.
 *
 * @ingroup rapio_data
 * @brief Stores information for a single bin of a larger color map.
 * @see ColorMap
 * */
class ColorBin {
public:
  ColorBin(bool linear, std::string_view label,
    double l_, double u_,
    unsigned char& r_, unsigned char& g_, unsigned char& b_, unsigned char& a_,
    unsigned char& r2_, unsigned char& g2_, unsigned char& b2_, unsigned char& a2_
  ) : myLabel(label), myIsLinear(linear), l(l_), u(u_), r(r_), g(g_), b(b_), a(a_), r2(r2_), g2(g2_), b2(b2_), a2(a2_),
    d(std::abs(
        u_ - l_)){ };

  std::string myLabel;
  bool myIsLinear;
  double l;
  double u;
  unsigned char r;
  unsigned char g;
  unsigned char b;
  unsigned char a;
  unsigned char r2;
  unsigned char g2;
  unsigned char b2;
  unsigned char a2;
  double d;
};


/** Color map converts values to colors
 *
 * @ingroup rapio_data
 * @brief Abstract base for storing information for a lookup of values to colors.
 * */
class ColorMap
{
public:

  /* Default constructor */
  ColorMap() : myMissingColor(Color(0, 0, 255, 255)), myUnavailableColor(Color(0, 255, 255, 255)){ } // FIXME: green for now to make mistake obvious

  // Static ability for getting colormaps, etc.

  /** Get/load a color map from a key */
  static std::shared_ptr<ColorMap>
  getColorMap(std::string_view key);

  /** Given a value, return data color for it.  This ignores special data values like missing, etc. and
   * treats those values as data, which you normally don't want. */
  virtual void
  getDataColor(double v, unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a) const = 0;

  /** Given a value, return colors for it */
  virtual void
  getColor(double v, unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a) const = 0;

  /** Set the missing color for colormap */
  void
  setMissingColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255)
  {
    myMissingColor = Color(r, g, b, a);
  }

  /** Set the unavailable color for colormap */
  void
  setUnavailableColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255)
  {
    myUnavailableColor = Color(r, g, b, a);
  }

  /** Set special colors from parsable strings */
  void
  setSpecialColorStrings(std::string_view missing, std::string_view unavailable);

  /** Get the colormap key/name */
  const std::string&
  getName() const { return myName; }

  /** Get the display unit of this colormap, if specified */
  const std::string&
  getUnit() const { return myUnit; }

  /** Set the display unit of this colormap */
  void
  setUnit(std::string_view u){ myUnit = u; }

  /** Whether continuous interpolation between values is appropriate for this colormap */
  bool
  canInterpolateBetweenValues() const { return myCanInterpolate; }

  /** Set whether continuous interpolation between values is allowed */
  void
  setCanInterpolateBetweenValues(bool v){ myCanInterpolate = v; }

  /** Get ordered color bins for legend/key rendering */
  virtual const std::vector<ColorBin>&
  getBins() const;

  /** For the GUI experiment a JSON streamed color map format we can apply
   * client size using javascript. */
  virtual void toJSON(std::ostream&, std::string_view /*units*/ = ""){ }

  /** For the GUI experiment a SVG color map */
  virtual void
  toSVG(std::ostream&, std::string_view /*units*/ = "", const size_t /*width*/ = 80, const size_t /*height*/ = 600)
  { }

protected:
  friend class ConfigColorMap;

  /** Key that was used to get this color map */
  std::string myName;

  /** Display units associated with this color map */
  std::string myUnit;

  /** Whether value interpolation is allowed (true by default, false for discrete maps like HCA) */
  bool myCanInterpolate = true;

  /** The missing value of colormap */
  Color myMissingColor;

  /** The unavailable value of colormap */
  Color myUnavailableColor;
};

/** A color map that tries to be more efficient and prepare for the web assembly equivalent
 *
 * @ingroup rapio_data
 * @brief The default color map implementation using a set of ColorBin.
 * */
class DefaultColorMap : public ColorMap
{
public:

  /** For the GUI experiment a JSON streamed color map format we can apply
   * client size using javascript. */
  virtual void
  toJSON(std::ostream&, std::string_view units) override;

  /** Create SVG format */
  virtual void
  toSVG(std::ostream&, std::string_view units = "", const size_t width = 80, const size_t height = 600) override;

  /** Add a bin to us */
  virtual void
  addBin(bool linear, std::string_view label, double u, double l,
    unsigned char r_, unsigned char g_, unsigned char b_, unsigned char a_,
    unsigned char r2_, unsigned char g2_, unsigned char b2_, unsigned char a2_);

  /** Given a value, return data color for it.  This ignores special data values like missing, etc. and
   * treats those values as data, which you normally don't want. */
  virtual void
  getDataColor(double v, unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a) const override;

  /** Given a value, return colors for it */
  virtual void
  getColor(double v, unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a) const override;

  /** Get ordered color bins for legend/key rendering */
  virtual const std::vector<ColorBin>&
  getBins() const override { return myColorInfo; }

protected:

  /** Upper bound of each color bin */
  std::vector<double> myUpperBounds;

  /** The bin information for each section of colormap */
  std::vector<ColorBin> myColorInfo;
};

/*
 * @ingroup rapio_data
 * @brief A color map to fall back to giving some static colors for debugging.
 */
class NullColorMap : public ColorMap
{
  /** Given a value, return data color for it.  This ignores special data values like missing, etc. and
   * treats those values as data, which you normally don't want. */
  virtual void
  getDataColor(double v, unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a) const;

  /** Given a value, return colors for it */
  virtual void
  getColor(double v, unsigned char& r, unsigned char& g, unsigned char& b, unsigned char& a) const;
};
}
