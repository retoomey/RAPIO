#pragma once

#include <rConfig.h>
#include <rColorMap.h>

#include <functional>
#include <string>
#include <string_view>

namespace rapio {
/** Does the work of reading in color map configurations */
class ConfigColorMap : public ConfigType {
public:

  /** Get/load a color map from a key, usually DataType */
  static std::shared_ptr<ColorMap>
  getColorMap(std::string_view key);

  /** Clear cached color maps so config edits take effect on next lookup */
  static void
  clearCache();

  /** Read color config for a single colormap record
   * We could fully cache the colormap configuration stuff, but this is
   * wasteful since most algorithms may never request a colormap or will request limited
   * numbers of colormaps.  So we do a fresh hunt for each and only cache the final colormap.
   * This gives up speed for the gain of RAM.  We could add another implementation ability
   * for something dealing with massive numbers of product/types.  Even so, the color maps
   * themselves do cache so we do this once per product type.
   */
  static bool
  read1ColorConfig(std::string_view key, std::map<std::string, std::string> & attributes);

  // PAL Color map -----------------------------------

  /** Read a colormap from a .pal file */
  static std::shared_ptr<ColorMap>
  readPalColorMap(const URL& url);

  /** Read a colormap from a .pal file */
  static std::shared_ptr<ColorMap>
  readPalColorMap(std::string_view key, std::map<std::string, std::string>& attributes);

  // W2 Color map ------------------------------------

  /** Read a W2 color map from a given URL */
  static std::shared_ptr<ColorMap>
  readW2ColorMap(const URL& u);

  /** Read a W2 Color map */
  static std::shared_ptr<ColorMap>
  readW2ColorMap(std::string_view key, std::map<std::string, std::string>& attributes);

  // Paraview Color map ------------------------------

  /** Read a Paraview Coloor Map from a given URL */
  static std::shared_ptr<ColorMap>
  readParaColorMap(const URL& url, std::map<std::string, std::string>& attributes);

  /** Read a Paraview Color map */
  static std::shared_ptr<ColorMap>
  readParaColorMap(std::string_view key, std::map<std::string, std::string>& attributes);

private:

  /** Cache of keys to color maps */
  static std::map<std::string, std::shared_ptr<ColorMap>, std::less<> > myColorMaps;
};
}
