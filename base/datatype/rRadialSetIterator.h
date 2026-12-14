#pragma once

#include <rRadialSet.h>

namespace rapio {
class RadialSetIterator;

/**
 * @brief Callback for a radial set iterator using a visitor pattern.
 *
 * Implement this class to handle processing of each gate within a
 * RadialSet by subclassing and defining the `handleGate` method.
 * @ingroup rapio_utility
 * @brief Callback for a RadialSetIterator
 */
class RadialSetCallback {
public:
  /** Called to handle a particular gate */
  virtual void
  handleGate(RadialSetIterator * it) = 0;

  /** Called before any loop */
  virtual void
  handleBeginLoop(RadialSetIterator *, const RadialSet&){ };

  /** Called after any loop */
  virtual void
  handleEndLoop(RadialSetIterator *, const RadialSet&){ };
};

/**.
 * @brief Iterator for RadialSet data with optimized performance.
 *
 * This iterator uses a visitor pattern for efficient processing of
 * large data sets, minimizing the overhead of standard iterators.
 * Iteration metadata (such as azimuth and range) are calculated once
 * per radial and are accessible to the callback.
 *
 * Example usage:
 * @code
 * class MyRadialCallback : public RadialSetCallback {
 * public:
 *     void handleGate(RadialSetIterator* it) override {
 *         // Set each gate's value to 5.0
 *         it->setValue(5.0);
 *     }
 * };
 *
 * RadialSet myRadialSet = ...; // Initialize RadialSet as needed
 * RadialSetIterator iterator(myRadialSet);
 * MyRadialCallback callback;
 *
 * iterator.iterateRadialGates(callback);
 * @endcode
 *
 * @author Robert Toomey
 * @ingroup rapio_utility
 * @brief An iterator class for processing a RadialSet
 */
class RadialSetIterator {
public:
  RadialSetIterator(RadialSet& set)
    : myRadialSet(set),
  // Use pointer so we can change which array we use
  myOutputArray(set.getFloat2DPtr()){ }

  /** Set the array for output of the iterator */
  void
  setOutputArray(const std::string& key = Constants::PrimaryDataName)
  {
    // fLogSevere("Primary before  {}", (void*)(myOutputArray->data()));
    myOutputArray = myRadialSet.getFloat2DPtr(key);
    // fLogSevere("Primary after is {}", (void*)(myOutputArray->data()));
  }

  /** Iterate over radial set  */
  inline void
  iterateRadialGates(RadialSetCallback& callback)
  {
    auto const radials      = myRadialSet.getNumRadials();
    auto const gates        = myRadialSet.getNumGates();
    auto const fgMeters     = myRadialSet.getDistanceToFirstGateM();
    auto const& azDegs      = myRadialSet.getFloat1DRef(RadialSet::Azimuth);
    auto const& bwDegs      = myRadialSet.getFloat1DRef(RadialSet::BeamWidth);
    const auto * azSpacePtr = myRadialSet.getFloat1DPtr(RadialSet::AzimuthalSpacing);

    if (!azSpacePtr) {
      azSpacePtr = myRadialSet.getFloat1DPtr(RadialSet::AzimuthSpacing);
    }
    auto const& gwMeters     = myRadialSet.getFloat1DRef(RadialSet::GateWidth);
    const bool hasNyquist    = myRadialSet.haveNyquistArray();
    const float * nyqArray   = hasNyquist ? myRadialSet.getNyquistRef().data() : nullptr;
    const float globalNyq    = hasNyquist ? 0.0f : myRadialSet.getGlobalNyquistVelocity();
    const bool hasRadialTime = myRadialSet.haveRadialTimeArray();
    const int * rtArray      = hasRadialTime ? myRadialSet.getRadialTimeRef().data() : nullptr;

    callback.handleBeginLoop(this, myRadialSet);
    for (size_t r = 0; r < radials; ++r) {
      // ------------------------------------------
      // Calculate meta data for the radial
      // This keeps users from having to do this stuff and
      // possibly make mistakes.
      //
      myCurrentRadial = r;

      myBeamWidthDegs      = bwDegs[r];
      myAzimuthDegs        = azDegs[r];
      myAzimuthSpacingDegs = (azSpacePtr && (r < azSpacePtr->size())) ? (*azSpacePtr)[r] : myBeamWidthDegs;
      myCenterAzimuthDegs  = azDegs[r] + (myAzimuthSpacingDegs * 0.5f); // center
      myGateWidthMeters    = gwMeters[r];
      myRangeMeters        = fgMeters;
      myCenterRangeMeters  = fgMeters + (myGateWidthMeters * 0.5);
      myNyquistVelocity    = hasNyquist ? nyqArray[r] : globalNyq;
      myRadialTimeDeltaMs  = hasRadialTime ? rtArray[r] : 0;

      // FIXME: Maybe later callback.handleRayStart(this);

      for (size_t g = 0; g < gates; ++g) {
        myCurrentGate = g;

        // Invoke the callback, passing `this` to allow access to the iterator’s methods
        callback.handleGate(this);

        // Move to the next gate along the ray in range
        myCenterRangeMeters += myGateWidthMeters;
        myRangeMeters       += myGateWidthMeters;
      }
    }
    callback.handleEndLoop(this, myRadialSet);
  } // iterateRadialGates

  /** Set the primary data value */
  inline void
  setValue(float v)
  {
    //   fLogSevere("Primary on set is {}", (void*)(myOutputArray->data()));
    // exit(1);
    (*myOutputArray)[myCurrentRadial][myCurrentGate] = v;
  }

  inline size_t
  getCurrentRadial() const { return myCurrentRadial; }

  inline size_t
  getCurrentGate() const { return myCurrentGate; }

  inline float
  getStartAzimuthDegs() const { return myAzimuthDegs; }

  inline float
  getBeamWidthDegs() const { return myBeamWidthDegs; }

  inline float
  getAzimuthSpacingDegs() const { return myAzimuthSpacingDegs; }

  inline float
  getCenterAzimuthDegs() const { return myCenterAzimuthDegs; }

  inline float
  getStartGateWidthMeters() const { return myGateWidthMeters; }

  inline float
  getRangeMeters() const { return myRangeMeters; }

  inline float
  getCenterRangeMeters() const { return myCenterRangeMeters; }

  inline float
  getCurrentNyquistVelocity() const { return myNyquistVelocity; }

  inline int
  getCurrentRadialTimeDeltaMs() const { return myRadialTimeDeltaMs; }

  inline Time
  getCurrentRadialTime() const
  {
    return myRadialSet.getTime() + TimeDuration::MilliSeconds(myRadialTimeDeltaMs);
  }

private:
  /** Reference to our RadialSet */
  RadialSet& myRadialSet;

  // Cache for speed
  ArrayFloat2DPtr myOutputArray;

  // Iterator variables

  size_t myCurrentRadial; ///< Current radial number iterating
  size_t myCurrentGate;   ///< Current gate index iterating

  float myAzimuthDegs;               ///< Current start azimuth
  float myBeamWidthDegs;             ///< Current beamwidth of the radial
  float myAzimuthSpacingDegs = 0.0f; ///< Current azimuthal spacing of the radial
  float myCenterAzimuthDegs;         ///< Current center of gate azimuth (middle of current gate)
  float myRangeMeters;               ///< Current range in meters of the current gate
  float myCenterRangeMeters;         ///< Current center range (middle of current gate)
  float myGateWidthMeters;           ///< Current gate width in meters
  float myNyquistVelocity;           ///< Current Nyquist value or 0
  int myRadialTimeDeltaMs;           ///< Current Radial Time dela milliseconds
};
}
