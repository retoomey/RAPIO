##################################################################
# CMakeLists for building programs
#
##################################################################
# Shared code
add_library(fusionshared STATIC 
  rStage2Data.cc
  rFusionCache.cc
)
target_link_libraries(fusionshared PRIVATE rapio_interface)
target_include_directories(fusionshared PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

##################################################################
# Fusion1
add_executable(rFusion1
  rRobertLinear1Resolver.cc
  rLak2DResolver.cc
  rLakResolver1.cc
  rVelResolver.cc  # Gathering stuff for Wicker
  rWindResolver.cc # Toomey new velocity conus experiment
  rLakRadialSmoother.cc
  rFusion1.cc
)
target_link_libraries(rFusion1 PRIVATE fusionshared ZLIB::ZLIB rapio)
install(TARGETS rFusion1
   DESTINATION ${CMAKE_INSTALL_PREFIX}/bin
)

if(RAPIO_BUILD_TESTS)
  add_executable(rTestFusion1
    rTestFusion1.cc
    rFusion1.cc
    rRobertLinear1Resolver.cc
    rLak2DResolver.cc
    rLakResolver1.cc
    rVelResolver.cc
    rWindResolver.cc
    rLakRadialSmoother.cc
  )
  target_compile_definitions(rTestFusion1 PRIVATE RAPIO_NO_MAIN)
  target_include_directories(rTestFusion1 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(rTestFusion1 PRIVATE fusionshared ZLIB::ZLIB rapio)
  addRAPIOTest(rTestFusion1 COMMAND rTestFusion1)
endif()

##################################################################
# Fusion2
add_executable(rFusion2
  rFusionDatabase.cc
  rFusion2.cc
  rMergerStrategy.cc
)

target_link_libraries(rFusion2 PRIVATE fusionshared rapio)
install(TARGETS rFusion2
   DESTINATION ${CMAKE_INSTALL_PREFIX}/bin
)

if(RAPIO_BUILD_TESTS)
  add_executable(rTestFusion2
    rTestFusion2.cc
    rFusion2.cc
    rFusionDatabase.cc
    rMergerStrategy.cc
    rWindResolver.cc
  )
  target_compile_definitions(rTestFusion2 PRIVATE RAPIO_NO_MAIN)
  target_include_directories(rTestFusion2 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(rTestFusion2 PRIVATE fusionshared rapio)
  addRAPIOTest(rTestFusion2 COMMAND rTestFusion2)
endif()

##################################################################
# FusionAlgs
add_executable(rFusionAlgs
  rFusionAlgs.cc
)

target_link_libraries(rFusionAlgs PRIVATE fusionshared rapio)
install(TARGETS rFusionAlgs
   DESTINATION ${CMAKE_INSTALL_PREFIX}/bin
)

if(RAPIO_BUILD_TESTS)
  add_executable(rTestFusionAlgs
    rTestFusionAlgs.cc
    rFusionAlgs.cc
  )
  target_compile_definitions(rTestFusionAlgs PRIVATE RAPIO_NO_MAIN)
  target_include_directories(rTestFusionAlgs PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/programs/volume/3DVIL
    ${CMAKE_SOURCE_DIR}/programs/volume/3DHDA
    ${CMAKE_SOURCE_DIR}/programs/volume/3DColumnStats
    ${CMAKE_SOURCE_DIR}/programs/volume/3DLayerAverage
    ${CMAKE_SOURCE_DIR}/programs/volume/3DSCIT
  )
  target_link_libraries(rTestFusionAlgs PRIVATE
    fusionshared
    rapio
    rapioalgVIL
    rapioalgHDA
    rapioalgColumnStats
    rapioalgLayerAverage
    rapioalgSCIT
  )
  addRAPIOTest(rTestFusionAlgs COMMAND rTestFusionAlgs)
endif()

##################################################################
# FusionRoster
add_executable(rFusionRoster
  rFusionRoster.cc
)

target_link_libraries(rFusionRoster PRIVATE fusionshared rapio)
install(TARGETS rFusionRoster
   DESTINATION ${CMAKE_INSTALL_PREFIX}/bin
)

if(RAPIO_BUILD_TESTS)
  add_executable(rTestFusionRoster
    rTestFusionRoster.cc
    rFusionRoster.cc
  )
  target_compile_definitions(rTestFusionRoster PRIVATE RAPIO_NO_MAIN)
  target_include_directories(rTestFusionRoster PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(rTestFusionRoster PRIVATE fusionshared rapio)
  addRAPIOTest(rTestFusionRoster COMMAND rTestFusionRoster)
endif()

##################################################################
# TileJoin
add_executable(rTileJoin
  rTileJoin.cc
)

target_link_libraries(rTileJoin PRIVATE fusionshared rapio)
install(TARGETS rTileJoin
   DESTINATION ${CMAKE_INSTALL_PREFIX}/bin
)

if(RAPIO_BUILD_TESTS)
  add_executable(rTestFusionTileJoin
    rTestFusionTileJoin.cc
    rTileJoin.cc
  )
  target_compile_definitions(rTestFusionTileJoin PRIVATE RAPIO_NO_MAIN)
  target_include_directories(rTestFusionTileJoin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(rTestFusionTileJoin PRIVATE fusionshared rapio)
  addRAPIOTest(rTestFusionTileJoin COMMAND rTestFusionTileJoin)
endif()

##################################################################
# PointCloud
add_executable(rPointCloud1
  rPointCloud.cc
)

target_link_libraries(rPointCloud1 PRIVATE fusionshared rapio)
install(TARGETS rPointCloud1
   DESTINATION ${CMAKE_INSTALL_PREFIX}/bin
)

if(RAPIO_BUILD_TESTS)
  add_executable(rTestPointCloud
    rTestPointCloud.cc
    rPointCloud.cc
  )
  target_compile_definitions(rTestPointCloud PRIVATE RAPIO_NO_MAIN)
  target_include_directories(rTestPointCloud PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(rTestPointCloud PRIVATE fusionshared rapio)
  addRAPIOTest(rTestPointCloud COMMAND rTestPointCloud)
endif()
