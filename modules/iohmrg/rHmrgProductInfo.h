#pragma once

#include <string>
#include <iostream>
#include <optional>
#include <shared_mutex>
#include <vector>

namespace rapio {
/** Stores product information required to convert WDSS-II NetCDF to
 * MRMS binary (QVS displayable) and back again.
 *
 * @author Carrie Langston
 *
 */
class ProductInfo
{
public:

  /** Build an empty product info (STL) */
  ProductInfo();

  /** Build a product info with fields set */
  ProductInfo(std::string vN, std::string vU, std::string vP, float vM, float vNC, int vS,
    std::string pD, std::string wN, std::string wU, float wM, float wNC, bool convMm = false) :
    varName(std::move(vN)), varUnit(std::move(vU)), varPrefix(std::move(vP)), varMissing(vM),
    varNoCoverage(vNC), varScale(vS),
    productDir(std::move(pD)), w2Name(std::move(wN)), w2Unit(std::move(wU)), w2Missing(wM), w2NoCoverage(wNC),
    convertInchToMm(convMm)
  { }

  /** Build a product info from another one */
  ProductInfo(const ProductInfo& pI);

  /** Destroy a product info */
  ~ProductInfo();

  /** Empty a product info */
  void
  clear();

  /** Undefined value for the Hmrg product table */
  static const float UNDEFINED;

  // Table columns

  std::string varName;
  std::string varUnit;
  std::string varPrefix;
  float varMissing;
  float varNoCoverage;
  int varScale;
  std::string productDir;
  std::string w2Name;
  std::string w2Unit;
  float w2Missing;
  float w2NoCoverage;
  bool convertInchToMm;
};

/** Store a group of ProductInfos */
class ProductInfoSet {
public:

  /** Create a product info set */
  ProductInfoSet(){ }

  /** Store set of product infos */
  void
  readConfigFile();

  /** Store set of polar product infos (W2POLAR_TO_MRMS_PRODUCTS.dat) */
  void
  readPolarConfigFile();

  /** Get the product info based on W2 name and units */
  std::optional<ProductInfo>
  getProductInfo(const std::string& w2Name, const std::string& w2Units);

  /** Get the product info based on HMRG variable name (and optional units) */
  std::optional<ProductInfo>
  getProductInfoByHmrgName(const std::string& hmrgVarName, const std::string& hmrgUnits = "");

  /** Give back W2 info based on passed in HMRG */
  bool
  HmrgToW2Name(const std::string& varName,
    std::string                 & outW2Name,
    const std::string           & varUnit = "");

  /** Print the table for debugging */
  void
  dump();

protected:

  /** Guards concurrent reads/reloads of myProductInfos */
  mutable std::shared_mutex myMutex;

  /** Row storage in our table */
  std::vector<ProductInfo> myProductInfos;
};
}
