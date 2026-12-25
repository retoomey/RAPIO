# We wants headers in the current directory, even if bracketed. FIXME: Maybe we shouldn't bracket
# Get headers from core above us, or where ever RAPIO headers are
include_directories(. ${RAPIO_INCLUDE_DIRS})

# Not sure why we need this with cmake..we should be linking to rapio base
link_directories(../../lib)

# Guard against multiple inclusions or redundant setup
if(NOT TARGET Boost::unit_test_framework)
  find_package(Boost 1.66 REQUIRED COMPONENTS unit_test_framework)
endif()

# Define all standalone tests (rTestMain.cc is removed)
set(RAPIO_TESTS
  rTestArray
  rTestBimap
  rTestBinaryIO
  rTestBitset
  rTestColorMap
  rTestEXEWatcher
  rTestFactory
  rTestFakeGenerator
  rTestGrid
  rTestHeartbeat
  rTestIndexHistory
  rTestIODataType
  rTestIOPostProcessor
  rTestPipeline
  rTestOptions
  rTestRandomForest
  rTestSparseVector
  rTestSparse
  rTestStrings
  rTestTileJoin
  rTestTime
  rTestNetwork
  rTestURL
  rTestURLRecognizer
  rTestValueCompressor
)

# Loop through and create an executable/test target for each standalone file
foreach(TEST_NAME IN LISTS RAPIO_TESTS)
  add_executable(${TEST_NAME} ${TEST_NAME}.cc)
  target_link_libraries(${TEST_NAME} PRIVATE
    Boost::unit_test_framework
    rapio
    ZLIB::ZLIB
  )
  addRAPIOTest(${TEST_NAME} COMMAND ${TEST_NAME} --log_level=test_suite)
endforeach()

# Special case for rTestStage2Data.  It drives the underlying FusionBinaryTable
# stream read directly, so it links only the core rapio library.
add_executable(rTestStage2Data
  rTestStage2Data.cc
)
target_link_libraries(rTestStage2Data PRIVATE
  Boost::unit_test_framework
  rapio
  ZLIB::ZLIB
)
addRAPIOTest(rTestStage2Data COMMAND rTestStage2Data --log_level=test_suite)

# BinaryTable netcdf round-trip test.  This exercises the netcdf module, so it
# only builds when netcdf is available.  The find_package results from the
# module subdirectory are scoped there, so hunt again here.
find_package(Netcdf QUIET)
if(Netcdf_FOUND AND TARGET rapionetcdf)
  add_executable(rTestBinaryTable rTestBinaryTable.cc)
  target_include_directories(rTestBinaryTable PRIVATE
    ${CMAKE_SOURCE_DIR}/modules/ionetcdf
    ${Netcdf_INCLUDE_DIR}
  )
  target_link_libraries(rTestBinaryTable PRIVATE
    Boost::unit_test_framework
    rapio
    rapionetcdf
    ZLIB::ZLIB
    ${Netcdf_LIBRARIES}
  )
  addRAPIOTest(rTestBinaryTable COMMAND rTestBinaryTable --log_level=test_suite)
endif()

# HDF5 / ODIM_H5 unit tests (hdflib wrappers + ODIMDataHandler).
find_package(HDF5 QUIET)
if(HDF5_FOUND AND TARGET rapiohdf5)
  add_executable(rTestHDF5 rTestHDF5.cc)
  target_include_directories(rTestHDF5 PRIVATE
    ${CMAKE_SOURCE_DIR}/modules/iohdf5
    ${HDF5_INCLUDE_DIRS}
  )
  target_link_libraries(rTestHDF5 PRIVATE
    Boost::unit_test_framework
    rapio
    rapiohdf5
    ZLIB::ZLIB
    ${HDF5_LIBRARIES}
  )
  addRAPIOTest(rTestHDF5 COMMAND rTestHDF5 --log_level=test_suite)
endif()

# HMRG / MRMS binary unit tests.
if(TARGET rapiohmrg)
  add_executable(rTestHmrg rTestHmrg.cc)
  target_include_directories(rTestHmrg PRIVATE
    ${CMAKE_SOURCE_DIR}/modules/iohmrg
  )
  target_link_libraries(rTestHmrg PRIVATE
    Boost::unit_test_framework
    rapio
    rapiohmrg
    ZLIB::ZLIB
  )
  addRAPIOTest(rTestHmrg COMMAND rTestHmrg --log_level=test_suite)
endif()

