# Display a HMRG RadialSet binary file in a localhost:8080 webserver
rm -rf CACHE
../../bin/rTileServer -i hmrg:REFL.20220202.222000.gz --port=8080 
