// Add this at top for any BOOST test
#include "rBOOSTTest.h"

#include "rEXEWatcher.h"

#include <string>

using namespace rapio;

namespace {
struct CaptureListener : public IOListener {
  std::string output;

  virtual void
  handleNewEvent(WatchEvent * e) override
  {
    if (e != nullptr) {
      output.append(e->myBuffer.begin(), e->myBuffer.end());
    }
  }
};
}

BOOST_AUTO_TEST_SUITE(EXEWATCHER)

BOOST_AUTO_TEST_CASE(EXEWATCHER_MULTI_SSO_ARGS)
{
  EXEWatcher watcher;
  CaptureListener listener;

  bool ok = watcher.attach("/bin/echo%a%b%c%d%e%f%g%h%i%j", false, false, &listener);
  BOOST_REQUIRE(ok);

  for (int i = 0; i < 30; ++i) {
    watcher.getEvents();
    watcher.processEvents();
    if (listener.output.find('\n') != std::string::npos) {
      break;
    }
  }
  // One extra poll to let EXEInfo observe EOF/HUP and reap the child cleanly.
  watcher.getEvents();

  BOOST_CHECK_EQUAL(listener.output, "a b c d e f g h i j\n");
}

BOOST_AUTO_TEST_CASE(EXEWATCHER_EMPTY_COMMAND)
{
  EXEWatcher watcher;
  CaptureListener listener;

  BOOST_CHECK_EQUAL(watcher.attach("", false, false, &listener), false);
  BOOST_CHECK_EQUAL(watcher.attach("%%%", false, false, &listener), false);
}

BOOST_AUTO_TEST_SUITE_END()
