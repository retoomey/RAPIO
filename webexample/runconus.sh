# Display a LatLonGrid in a localhost:8080 webserver
rm -rf CACHE
../../bin/rTileServer -i file=20210324-154439.netcdf.gz -o CACHE --port=8080 
