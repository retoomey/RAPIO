##################################################################################################
# Toomey Sept 2021
#
# Helper script for 'simple' searching of libraries in Linux and macOS.
#
function(find_third_party the_package)
  cmake_parse_arguments(
    PARSE_ARGV 1 FIND_THIRD "REQUIRED" "" "HEADER;LIBRARY;HEADER_PATHS;LIBRARY_PATHS")
  #message(STATUS "Hunting for package=${the_package}")

  set(_rapio_mac_inc_paths "")
  set(_rapio_mac_lib_paths "")
  if(APPLE)
    list(APPEND _rapio_mac_inc_paths /opt/homebrew/include /usr/local/include)
    list(APPEND _rapio_mac_lib_paths /opt/homebrew/lib /usr/local/lib)
  endif()

  find_path(${the_package}_INCLUDE_DIR
    NO_DEFAULT_PATH
    NAMES ${FIND_THIRD_HEADER}
    PATHS ${FIND_THIRD_HEADER_PATHS} ${_rapio_mac_inc_paths}
  )
  find_library(${the_package}_LIBRARY
    NO_DEFAULT_PATH
    NAMES ${FIND_THIRD_LIBRARY}
    PATHS ${FIND_THIRD_LIBRARY_PATHS} ${_rapio_mac_lib_paths}
  )

  INCLUDE(FindPackageHandleStandardArgs)
  FIND_PACKAGE_HANDLE_STANDARD_ARGS(${the_package} DEFAULT_MSG ${the_package}_LIBRARY ${the_package}_INCLUDE_DIR)

  # If found, set _FOUND and the _LIBRARIES
  if (${the_package}_FOUND)
    #message(STATUS ">>>>>>>>>>>>>>The library ${the_package} was FOUND")
    set(${the_package}_FOUND TRUE PARENT_SCOPE)
    set(${the_package}_LIBRARIES ${${the_package}_LIBRARY} PARENT_SCOPE)
  else()
    if (${FIND_THIRD_REQUIRED})
      message(FATAL_ERROR "Couldn't find required package ${the_package}")
    endif()
    # Set to empty so cmake doesn't whine on smart conditional subcmakes
    set(${the_package}_LIBRARIES "" PARENT_SCOPE)
    set(${the_package}_INCLUDE_DIR "" PARENT_SCOPE)
  endif()
endfunction()
