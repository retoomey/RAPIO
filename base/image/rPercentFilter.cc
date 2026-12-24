#include <rPercentFilter.h>
#include <rFactory.h>
#include <rError.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace rapio;

void
PercentFilter::introduceSelf()
{
  std::shared_ptr<ArrayFilter> newOne = std::make_shared<PercentFilter>();
  Factory<ArrayFilter>::introduce("percent", newOne);
}

bool
PercentFilter::parseOptions(const std::string& params)
{
  if (params.empty()) { return true; }

  std::vector<std::string> parts;

  Strings::splitWithoutEnds(params, ':', &parts);

  float cutoff  = myPercentile * 100.0f;
  float minFill = 0.33f;

  try {
    int halfX = myHalfX;
    int halfY = myHalfY;
    if (parts.size() > 0) { cutoff = std::stof(parts[0]); }
    if (parts.size() > 1) { halfX = std::stoi(parts[1]); }
    if (parts.size() > 2) { minFill = std::stof(parts[2]); }
    halfY = halfX;
    if (parts.size() > 3) { halfY = std::stoi(parts[3]); }

    constexpr int kMaxHalf = std::numeric_limits<int>::max() / 2 - 1;
    if ((halfX < 0) || (halfY < 0) || (halfX > kMaxHalf) || (halfY > kMaxHalf) ||
      !std::isfinite(cutoff) || !std::isfinite(minFill))
    {
      fLogSevere("PercentFilter invalid params: '{}'", params);
      return false;
    }

    if (cutoff < 0.0f) { cutoff = 0.0f; }
    if (cutoff > 100.0f) { cutoff = 100.0f; }
    if (minFill < 0.0f) { minFill = 0.0f; }
    if (minFill > 1.0f) { minFill = 1.0f; }

    const size_t winX = 2 * static_cast<size_t>(halfX) + 1;
    const size_t winY = 2 * static_cast<size_t>(halfY) + 1;
    if (winX > (static_cast<size_t>(std::numeric_limits<int>::max()) / winY)) {
      fLogSevere("PercentFilter window size overflow: '{}'", params);
      return false;
    }
    const size_t totalWindowSize = winX * winY;

    myHalfX        = halfX;
    myHalfY        = halfY;
    myPercentile   = cutoff / 100.0f;
    myMinFillCount = std::max(1, static_cast<int>(minFill * static_cast<float>(totalWindowSize) + 0.5f));
  } catch (const std::exception& e) {
    fLogSevere("PercentFilter param error: {}", e.what());
    return false;
  }
  return true;
} // PercentFilter::parseOptions

std::string
PercentFilter::getHelpString()
{
  return "{percent=50}:{halfSizeX=5}:{minFill=0.33}:{halfSizeY=5} -- Nth percentile filter.";
}

// ---------------------------------------------------------
// The Templated Inner Loop
// ---------------------------------------------------------
template <typename BndX, typename BndY>
void
PercentFilter::applyFilter(const std::shared_ptr<Array<float, 2> >& src,
  const std::shared_ptr<Array<float, 2> >                         & dst)
{
  if ((myHalfX < 0) || (myHalfY < 0)) {
    return;
  }

  auto& srcData = src->ref();
  auto& dstData = dst->ref();
  int width     = src->getX();
  int height    = src->getY();

  std::vector<float> neighbors;

  neighbors.reserve((2 * static_cast<size_t>(myHalfX) + 1) * (2 * static_cast<size_t>(myHalfY) + 1));

  const size_t minCount = static_cast<size_t>(std::max(1, myMinFillCount));

  for (int i = 0; i < width; ++i) {
    for (int j = 0; j < height; ++j) {
      neighbors.clear();

      for (int m = i - myHalfX; m <= i + myHalfX; ++m) {
        int memX = m;
        if (!BndX::resolve(memX, width)) {
          continue; // Resolves boundary immediately
        }
        for (int n = j - myHalfY; n <= j + myHalfY; ++n) {
          int memY = n;
          if (!BndY::resolve(memY, height)) {
            continue; // Resolves boundary immediately
          }
          float val = srcData[memX][memY];
          if (std::isfinite(val) && Constants::isGood(val)) {
            neighbors.push_back(val);
          }
        }
      }

      if (!neighbors.empty() && (neighbors.size() >= minCount)) {
        size_t nIndex = static_cast<size_t>(neighbors.size() * myPercentile);
        if (nIndex >= neighbors.size()) { nIndex = neighbors.size() - 1; }
        std::nth_element(neighbors.begin(), neighbors.begin() + nIndex, neighbors.end());
        dstData[i][j] = neighbors[nIndex];
      } else {
        dstData[i][j] = Constants::MissingData;
      }
    }
  }
} // PercentFilter::applyFilter

// ---------------------------------------------------------
// The Runtime Dispatcher
// ---------------------------------------------------------
void
PercentFilter::process2D(const std::shared_ptr<Array<float, 2> >& src,
  const std::shared_ptr<Array<float, 2> >                       & dst)
{
  if (!src || !dst) { return; }
  RAPIO_DISPATCH_BOUNDARIES(myXBoundary, myYBoundary, applyFilter, src, dst);
}
