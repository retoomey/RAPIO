#include "rHmrgProductInfo.h"

#include "rConfig.h"
#include "rIOURL.h"

#include <cctype>
#include <mutex>

using namespace rapio;
using namespace std;

const float ProductInfo::UNDEFINED = 12345.0f;

void
ProductInfoSet::readConfigFile()
{
  std::vector<ProductInfo> parsed;

  // On start up attempt to read the conversion file.  We can still
  // run without it kinda...
  URL url      = Config::getConfigFile("W2_TO_MRMS_PRODUCTS.dat");
  bool success = false;

  if (!url.empty()) {
    std::vector<char> buf;
    if (IOURL::read(url, buf) > 0) {
      buf.push_back('\0');
      std::istringstream is(&buf.front());
      std::string s;
      // Each line
      success = true;
      bool header = true;
      while (getline(is, s, '\n')) {
        if (!s.empty() && (s.back() == '\r')) {
          s.pop_back();
        }
        size_t firstNonWs = 0;
        while ((firstNonWs < s.size()) && std::isspace(static_cast<unsigned char>(s[firstNonWs]))) {
          ++firstNonWs;
        }
        if (firstNonWs >= s.size()) { continue; }
        if (s[firstNonWs] == '#') { continue; } // comments
        if (header) { header = false; continue; }

        std::string varName, varUnit, varPrefix, w2Name, w2Unit;
        std::string productDir, temp;
        float varMissing    = ProductInfo::UNDEFINED;
        float w2Missing     = ProductInfo::UNDEFINED;
        float varNoCoverage = ProductInfo::UNDEFINED;
        float w2NoCoverage  = ProductInfo::UNDEFINED;
        int varScale        = 0;

        try{
          std::istringstream line{ s };

          // Just snag each of the unique fields
          if (!(line >> varName >> varUnit >> varPrefix >> productDir >> temp)) {
            continue;
          }
          varMissing = (temp == "none") ? ProductInfo::UNDEFINED : std::stof(temp);
          if (!(line >> temp)) {
            continue;
          }
          varNoCoverage = (temp == "none") ? ProductInfo::UNDEFINED : std::stof(temp);
          if (!(line >> varScale >> w2Name >> w2Unit >> w2Missing >> w2NoCoverage)) {
            fLogSevere("Malformed line in HMRG product info file: {}", s);
            success = false;
            continue;
          }

          parsed.push_back(ProductInfo(varName, varUnit, varPrefix,
            varMissing, varNoCoverage, varScale, productDir, w2Name, w2Unit, w2Missing, w2NoCoverage));
        }catch (const std::exception& e) {
          fLogSevere("Error reading HMRG product info file: {}", e.what());
          success = false;
        }
      }
    }
  }
  {
    std::unique_lock<std::shared_mutex> lock(myMutex);
    myProductInfos.swap(parsed);
  }
  if (success) {
    fLogInfo("HMRG module: Successful reading of W2/HMRG product info table.");
  } else {
    fLogSevere("HMRG module: Errors reading W2/HMRG product info module.");
  }
} // ProductInfoSet::readConfigFile

void
ProductInfoSet::readPolarConfigFile()
{
  std::vector<ProductInfo> parsed;

  URL url = Config::getConfigFile("W2POLAR_TO_MRMS_PRODUCTS.dat");

  if (url.empty()) {
    std::unique_lock<std::shared_mutex> lock(myMutex);
    myProductInfos.swap(parsed);
    fLogInfo("HMRG module: No W2POLAR_TO_MRMS_PRODUCTS.dat found; polar product table empty.");
    return;
  }

  bool success = false;
  std::vector<char> buf;

  if (IOURL::read(url, buf) > 0) {
    buf.push_back('\0');
    std::istringstream is(&buf.front());
    std::string s;
    success = true;
    bool header = true;
    while (getline(is, s, '\n')) {
      if (!s.empty() && (s.back() == '\r')) {
        s.pop_back();
      }
      size_t firstNonWs = 0;
      while ((firstNonWs < s.size()) && std::isspace(static_cast<unsigned char>(s[firstNonWs]))) {
        ++firstNonWs;
      }
      if (firstNonWs >= s.size()) { continue; }
      if (s[firstNonWs] == '#') { continue; }
      if (header) { header = false; continue; }

      std::string varName, varUnit, varMissingStr, varNoCoverageStr, w2Name, w2Unit;
      float varMissing    = ProductInfo::UNDEFINED;
      float varNoCoverage = ProductInfo::UNDEFINED;
      float w2Missing     = ProductInfo::UNDEFINED;
      float w2NoCoverage  = ProductInfo::UNDEFINED;
      int varScale        = 0;

      try {
        std::istringstream line{ s };

        if (!(line >> varName >> varUnit >> varScale >> varMissingStr >> varNoCoverageStr >>
          w2Name >> w2Unit >> w2Missing >> w2NoCoverage))
        {
          fLogSevere("Malformed line in HMRG polar product info file: {}", s);
          success = false;
          continue;
        }
        varMissing    = (varMissingStr == "none") ? ProductInfo::UNDEFINED : std::stof(varMissingStr);
        varNoCoverage = (varNoCoverageStr == "none") ? ProductInfo::UNDEFINED : std::stof(varNoCoverageStr);
        int convertFlag = 0;
        const bool convertInchToMm = (line >> convertFlag) && (convertFlag != 0);

        parsed.push_back(ProductInfo(varName, varUnit, "",
          varMissing, varNoCoverage, varScale, "", w2Name, w2Unit, w2Missing, w2NoCoverage,
          convertInchToMm));
      } catch (const std::exception& e) {
        fLogSevere("Error reading HMRG polar product info file: {}", e.what());
        success = false;
      }
    }
  }
  {
    std::unique_lock<std::shared_mutex> lock(myMutex);
    myProductInfos.swap(parsed);
  }
  if (success) {
    fLogInfo("HMRG module: Successful reading of W2/HMRG polar product info table.");
  } else {
    fLogSevere("HMRG module: Errors reading W2/HMRG polar product info table.");
  }
} // ProductInfoSet::readPolarConfigFile

std::optional<ProductInfo>
ProductInfoSet::getProductInfo(const std::string& w2Name, const std::string& w2Units)
{
  std::shared_lock<std::shared_mutex> lock(myMutex);
  const ProductInfo * varUnitMatch   = nullptr;
  const ProductInfo * firstNameMatch = nullptr;
  bool nameUnambiguous = true;

  for (const auto& p : myProductInfos) {
    if (p.w2Name != w2Name) {
      continue;
    }
    if (p.w2Unit == w2Units) {
      return p;
    }
    if ((varUnitMatch == nullptr) && (p.varUnit == w2Units)) {
      varUnitMatch = &p;
    }
    if (firstNameMatch == nullptr) {
      firstNameMatch = &p;
    } else if (p.varName != firstNameMatch->varName) {
      nameUnambiguous = false;
    }
  }
  if (varUnitMatch != nullptr) {
    return *varUnitMatch;
  }
  if ((firstNameMatch != nullptr) && nameUnambiguous) {
    return *firstNameMatch;
  }
  return std::nullopt;
}

std::optional<ProductInfo>
ProductInfoSet::getProductInfoByHmrgName(const std::string& hmrgVarName, const std::string& hmrgUnits)
{
  std::shared_lock<std::shared_mutex> lock(myMutex);
  const ProductInfo * nameOnlyMatch = nullptr;

  for (const auto& p : myProductInfos) {
    if (p.varName == hmrgVarName) {
      if (!hmrgUnits.empty() && (p.varUnit == hmrgUnits)) {
        return p;
      }
      if (nameOnlyMatch == nullptr) {
        nameOnlyMatch = &p;
      }
    }
  }
  if (nameOnlyMatch != nullptr) {
    return *nameOnlyMatch;
  }
  return std::nullopt;
}

bool
ProductInfoSet::HmrgToW2Name(const std::string& varName,
  std::string                                 & outW2Name,
  const std::string                           & varUnit)
{
  std::shared_lock<std::shared_mutex> lock(myMutex);
  const ProductInfo * nameOnlyMatch = nullptr;

  for (const auto& p : myProductInfos) {
    if (p.varName == varName) {
      if (!varUnit.empty() && (p.varUnit == varUnit)) {
        outW2Name = p.w2Name;
        return true;
      }
      if (nameOnlyMatch == nullptr) {
        nameOnlyMatch = &p;
      }
    }
  }
  if (nameOnlyMatch != nullptr) {
    outW2Name = nameOnlyMatch->w2Name;
    return true;
  }
  return false;
}

ProductInfo::ProductInfo()
{
  clear();
}

void
ProductInfoSet::dump()
{
  std::shared_lock<std::shared_mutex> lock(myMutex);

  fLogInfo("There are {} product infos stored:", myProductInfos.size());
  for (auto& p:myProductInfos) {
    std::cout << p.varName << ", ";
    std::cout << p.varUnit << ", ";
    std::cout << p.varPrefix << ", ";
    std::cout << p.productDir << ", ";
    std::cout << p.varMissing << ", ";
    std::cout << p.varNoCoverage << ", ";
    std::cout << p.varScale << ", ";
    std::cout << p.w2Name << ", ";
    std::cout << p.w2Unit << ", ";
    std::cout << p.w2Missing << ", ";
    std::cout << p.w2NoCoverage << ", ";
    std::cout << "\n";
  }
}

ProductInfo::ProductInfo(const ProductInfo& pI)
{
  varName       = pI.varName;
  varUnit       = pI.varUnit;
  varPrefix     = pI.varPrefix;
  varMissing    = pI.varMissing;
  varNoCoverage = pI.varNoCoverage;
  varScale      = pI.varScale;

  productDir = pI.productDir;

  w2Name          = pI.w2Name;
  w2Unit          = pI.w2Unit;
  w2Missing       = pI.w2Missing;
  w2NoCoverage    = pI.w2NoCoverage;
  convertInchToMm = pI.convertInchToMm;
}

ProductInfo::~ProductInfo(){ }

void
ProductInfo::clear()
{
  varName.clear();
  varUnit.clear();
  varPrefix.clear();
  varMissing    = UNDEFINED;
  varNoCoverage = UNDEFINED;
  varScale      = static_cast<int>(UNDEFINED);

  productDir.clear();

  w2Name.clear();
  w2Unit.clear();
  w2Missing       = UNDEFINED;
  w2NoCoverage    = UNDEFINED;
  convertInchToMm = false;
}
