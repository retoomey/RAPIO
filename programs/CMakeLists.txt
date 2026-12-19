##################################################################
# CMakeLists for building programs
#

##################################################################
# Grib2Reader 
add_executable(rGrib2Reader
	rGrib2Reader.cc
)
target_link_libraries(rGrib2Reader PRIVATE rapio)
target_include_directories(rGrib2Reader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
install(TARGETS rGrib2Reader
   DESTINATION ${CMAKE_INSTALL_BINDIR}
)

##################################################################
# REST Tile Server (WMS/TMS/MVT/GeoJSON + static Leaflet/OpenLayers viewers)
add_executable(rTileServer
  RESTserver/rTileServer.cc
)
target_link_libraries(rTileServer PRIVATE rapio)
target_include_directories(rTileServer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/RESTserver)
install(TARGETS rTileServer
   DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES
  RESTserver/web/favicon.ico
  RESTserver/web/leafletWMS.html
  RESTserver/web/leafletTMS.html
  RESTserver/web/openlayersTMS.html
  RESTserver/web/testmvt.html
  DESTINATION ${CMAKE_INSTALL_BINDIR}/web
)

##################################################################
# Algorithms
#
add_subdirectory(volume) # Main focus is processVolume on 3D
add_subdirectory(polar)  # Main focus is PolarAlgorithm radial sets

add_subdirectory(fusion)
add_subdirectory(nse)

##################################################################
# Utility/GUI stuff
#
add_subdirectory(util)
