addRAPIOModule(rapiomdm SHARED
  rIOMDM.cc
  rMDMDecoder.cc
  rMDMFileReader.cc
)

addRAPIONote("      Found: NEXRAD ORPG MDM (Model Data Message)")

if(RAPIO_BUILD_TESTS)
  if(NOT TARGET Boost::unit_test_framework)
    find_package(Boost 1.66 REQUIRED COMPONENTS unit_test_framework)
  endif()

  add_executable(rTestMDM
    rTestMDM.cc
  )

  target_include_directories(rTestMDM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/tests
  )

  target_compile_definitions(rTestMDM PRIVATE
    MDM_TEST_FILE="${CMAKE_SOURCE_DIR}/webexample/KAKQ20200815_165737_V06_MDM"
  )

  target_link_libraries(rTestMDM PRIVATE
    Boost::unit_test_framework
    rapio
    rapiomdm
  )

  addRAPIOTest(rTestMDM
    COMMAND rTestMDM --log_level=test_suite
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  )
endif()
