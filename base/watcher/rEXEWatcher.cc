#include "rEXEWatcher.h"

#include "rError.h" // for fLogInfo()
#include "rOS.h"
#include "rStrings.h"

#include <cerrno>
#include <queue>

#include <spawn.h>    // posix_spawn
#include <poll.h>     // poll
#include <sys/wait.h> // waitpid
#include <unistd.h>   // env

using namespace rapio;

/** Default constant for a exe watcher */
const std::string EXEWatcher::EXE_WATCH = "exe";

void
EXEWatcher::EXEInfo::createEvents(WatcherType * w)
{
  if (!myConnected) {
    // Reconnect on fail? For now I'll just warn
    fLogSevere(">>>Not connected to exe watched process");
    return;
  }

  // FIXME: Could make configurable if needed
  const size_t POLL_BUFFER_SIZE = 1024;
  const int TIMEOUT    = 100;
  const size_t MAXPASS = 5;

  std::vector<char> buffer(POLL_BUFFER_SIZE);

  // Could store this in class maybe
  std::vector<pollfd> plist = { { myCoutPipe[0], POLLIN, 0 }, { myCerrPipe[0], POLLIN, 0 } };

  size_t counter = 0;
  bool ended     = false;

  WatchEvent aCoutEvent(myListener, "pipe", "");

  for (;;) {
    plist[0].fd      = myCoutPipe[0];
    plist[0].revents = 0;
    plist[1].fd      = myCerrPipe[0];
    plist[1].revents = 0;

    if ((plist[0].fd < 0) && (plist[1].fd < 0)) {
      ended = true;
      break;
    }

    int rval = poll(plist.data(), plist.size(), TIMEOUT);
    if (rval < 0) {
      if (errno == EINTR) {
        continue;
      }
      ended = true;
      break;
    }
    if (rval == 0) {
      break; // timeout, yield back to event loop
    }

    bool madeProgress = false;

    if ((plist[0].fd >= 0) && (plist[0].revents & POLLIN)) {
      ssize_t bytes_read = read(myCoutPipe[0], buffer.data(), POLL_BUFFER_SIZE);
      if (bytes_read > 0) {
        aCoutEvent.myBuffer.insert(
          aCoutEvent.myBuffer.end(), buffer.data(), buffer.data() + bytes_read);
        madeProgress = true;
      } else if (bytes_read == 0) {
        close(myCoutPipe[0]);
        myCoutPipe[0] = -1;
      } else if (errno == EINTR) {
        madeProgress = true;
      }
    }

    if ((plist[1].fd >= 0) && (plist[1].revents & POLLIN)) {
      ssize_t bytes_read = read(myCerrPipe[0], buffer.data(), POLL_BUFFER_SIZE);
      if (bytes_read > 0) {
        madeProgress = true;
      } else if (bytes_read == 0) {
        close(myCerrPipe[0]);
        myCerrPipe[0] = -1;
      } else if (errno == EINTR) {
        madeProgress = true;
      }
    }

    if (!madeProgress) {
      // POLLHUP / POLLERR / POLLNVAL with no unread bytes left
      ended = true;
      break;
    }

    // The normal loop only breaks if the process has not generated output
    // in the TIMEOUT period. However if it's spamming, we'd never break,
    // so we process at most MAXPASS messages before yielding
    counter++;
    if (counter > MAXPASS) {
      break;
    }
  } // END FOR

  // Add new event if we got data
  if (!aCoutEvent.myBuffer.empty()) {
    w->addEvent(aCoutEvent);
  }

  if (ended) {
    fLogInfo("Watched process external termination.");
    int exit_code = 0;
    while ((waitpid(myPid, &exit_code, 0) < 0) && (errno == EINTR)) { }
    fLogInfo("--->Exit code: {}", exit_code);
    // Make sure our pipes and file actions are closed cleanly
    posix_spawn_file_actions_destroy(&myFA);
    if (myCoutPipe[0] >= 0) {
      close(myCoutPipe[0]);
      myCoutPipe[0] = -1;
    }
    if (myCerrPipe[0] >= 0) {
      close(myCerrPipe[0]);
      myCerrPipe[0] = -1;
    }
    myConnected = false;
  }
} // EXEWatcher::EXEInfo::createEvents

void
EXEWatcher::getEvents()
{
  // Watches can create events if the event creation process
  // is independent of other event processes.
  for (auto& w:myWatches) {
    w->createEvents(this);
  }
} // EXEWatcher::getEvents

bool
EXEWatcher::EXEInfo::connect()
{
  // Using % to separate arguments since ", ' and / are already used heavily for grouping
  std::vector<std::string> argsin;

  Strings::splitWithoutEnds(myParams, '%', &argsin);
  if (argsin.empty() || argsin[0].empty()) {
    fLogSevere("EXEWatcher: empty command line.");
    return false;
  }

  auto closePipes = [this]() {
      if (myCoutPipe[0] >= 0) { close(myCoutPipe[0]); myCoutPipe[0] = -1; }
      if (myCoutPipe[1] >= 0) { close(myCoutPipe[1]); myCoutPipe[1] = -1; }
      if (myCerrPipe[0] >= 0) { close(myCerrPipe[0]); myCerrPipe[0] = -1; }
      if (myCerrPipe[1] >= 0) { close(myCerrPipe[1]); myCerrPipe[1] = -1; }
    };

  // Create our own pipes separately so a second failure doesn't leak the first pair.
  if (pipe(myCoutPipe) != 0) {
    myCoutPipe[0] = myCoutPipe[1] = -1;
    fLogSevere("Failed to create stdout pipe for process");
    return false;
  }
  if (pipe(myCerrPipe) != 0) {
    myCerrPipe[0] = myCerrPipe[1] = -1;
    closePipes();
    fLogSevere("Failed to create stderr pipe for process");
    return false;
  }

  int ret = posix_spawn_file_actions_init(&myFA);
  if (ret != 0) {
    closePipes();
    fLogSevere("Failed to initialize posix_spawn_file_actions");
    return false;
  }

  // Make child send stuff to us
  ret = posix_spawn_file_actions_addclose(&myFA, myCoutPipe[0]);
  if (ret == 0) { ret = posix_spawn_file_actions_addclose(&myFA, myCerrPipe[0]); }
  if (ret == 0) { ret = posix_spawn_file_actions_adddup2(&myFA, myCoutPipe[1], 1); }
  if (ret == 0) { ret = posix_spawn_file_actions_adddup2(&myFA, myCerrPipe[1], 2); }
  if (ret != 0) {
    posix_spawn_file_actions_destroy(&myFA);
    closePipes();
    fLogSevere("Failed to configure posix_spawn_file_actions");
    return false;
  }

  // Copy args once before capturing char* pointers so vector reallocation
  // can never invalidate SSO string buffers.
  std::vector<std::string> args = argsin;
  std::vector<char *> cargs;
  cargs.reserve(args.size() + 1);
  for (auto& s : args) {
    cargs.push_back(s.data());
  }
  cargs.push_back(nullptr);

  // Spawn child with our ENV, close write ends of pipes
  ret = posix_spawnp(&myPid, cargs[0], &myFA, NULL, cargs.data(), environ);
  close(myCoutPipe[1]);
  myCoutPipe[1] = -1;
  close(myCerrPipe[1]);
  myCerrPipe[1] = -1;

  if (ret != 0) {
    posix_spawn_file_actions_destroy(&myFA);
    closePipes();
    fLogSevere("Spawned EXE watcher failed to call external process. Is the executable in path?");
    return false;
  }

  fLogInfo("Spawned EXE watcher");
  myConnected = true;
  return true;
} // EXEWatcher::EXEInfo::connect

bool
EXEWatcher::attach(const std::string & param,
  bool                              /*realtime*/,
  bool                              /*archive*/,
  IOListener *                       l)
{
  std::shared_ptr<EXEInfo> newWatch = std::make_shared<EXEInfo>(l, param);
  bool success = newWatch->connect();

  if (success) {
    myWatches.push_back(newWatch);
  } else {
    fLogSevere("Unable to connect to EXE watcher");
  }

  return success;
}

void
EXEWatcher::introduceSelf()
{
  std::shared_ptr<EXEWatcher> io = std::make_shared<EXEWatcher>();

  IOWatcher::introduce(EXE_WATCH, io);
}
