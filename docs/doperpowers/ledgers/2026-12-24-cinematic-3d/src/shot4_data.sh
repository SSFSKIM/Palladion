#!/bin/bash
# shot4_data.sh: what shot 4 is made from, fetched on the machine that draws, into ~/cin3d/dl4 (public, no account)
mkdir -p ~/cin3d/dl4 && cd ~/cin3d/dl4 || exit 1
g() { [ -s "$1" ] && { file -b "$1" | grep -qi html || return 0; }; for u in "${@:2}"; do curl -fsSL --retry 3 --max-time 1500 -o "$1.part" "$u" && mv "$1.part" "$1" && { ls -la "$1"; return 0; }; done; echo "FAILED $1"; }
B=https://assets.science.nasa.gov/content/dam/science/esd/eo/images; E=https://eoimages.gsfc.nasa.gov/images/imagerecords
g bm_topo_01.jpg $E/73000/73580/world.topo.bathy.200401.3x21600x10800.jpg $B/bmng/bmng-topography-bathymetry/january/world.topo.bathy.200401.3x21600x10800.jpg &
g hyg.csv.gz https://raw.githubusercontent.com/astronexus/HYG-Database/main/hyg/CURRENT/hygdata_v41.csv https://raw.githubusercontent.com/astronexus/HYG-Database/master/hyg/v3/hyg_v38.csv.gz https://raw.githubusercontent.com/astronexus/HYG-Database/main/hyg/v3/hyg_v38.csv.gz &
wait
F=https://raw.githubusercontent.com/google/fonts/main/ofl
g LibreCaslonText-Regular.ttf "$F/librecaslontext/LibreCaslonText%5Bwght%5D.ttf"
g LibreCaslonText-Italic.ttf "$F/librecaslontext/LibreCaslonText-Italic%5Bwght%5D.ttf"
g LibreCaslonDisplay-Regular.ttf $F/librecaslondisplay/LibreCaslonDisplay-Regular.ttf
# the 4th of January 2018: the wind of 18 UTC (ERA5, Google's public copy; hours since 1900-01-01), the picture and the cold of the cloud tops (VIIRS on Suomi NPP, NASA GIBS)
H=$(( ($(date -u -d '2018-01-04 18:00' +%s) - $(date -u -d '1900-01-01' +%s)) / 3600 )); A=https://storage.googleapis.com/gcp-public-data-arco-era5/ar/full_37-1h-0p25deg-chunk-1.zarr-v3
for v in 10m_u_component_of_wind 10m_v_component_of_wind total_cloud_cover; do g era5_$v.blosc $A/$v/$H.0.0; done; g era5_2t.blosc $A/2m_temperature/$H.0.0
g bt.xml https://gibs.earthdata.nasa.gov/colormaps/v1.3/VIIRS_Brightness_Temp_BandI5.xml
W='https://gibs.earthdata.nasa.gov/wms/epsg4326/best/wms.cgi?SERVICE=WMS&REQUEST=GetMap&VERSION=1.1.1&SRS=EPSG:4326&TIME=2018-01-04'
mkdir -p gibs; jobs=()
t() { [ -s gibs/$1 ] || curl -fsS --retry 4 --max-time 120 -o gibs/$1 "$W&$2" || echo "FAILED $1"; }
export -f t; export W
{ for x in $(seq -110 10 20); do for y in $(seq -20 10 60); do
 echo "tc_${x}_${y}.jpg LAYERS=VIIRS_SNPP_CorrectedReflectance_TrueColor&FORMAT=image/jpeg&WIDTH=1024&HEIGHT=1024&BBOX=$x,$y,$((x+10)),$((y+10))"
 for d in Day Night; do echo "bt${d}_${x}_${y}.png LAYERS=VIIRS_SNPP_Brightness_Temp_BandI5_$d&FORMAT=image/png&WIDTH=512&HEIGHT=512&BBOX=$x,$y,$((x+10)),$((y+10))"; done; done; done
for x in $(seq -180 45 135); do for y in $(seq -90 45 45); do
 echo "g_tc_${x}_${y}.jpg LAYERS=VIIRS_SNPP_CorrectedReflectance_TrueColor&FORMAT=image/jpeg&WIDTH=1024&HEIGHT=1024&BBOX=$x,$y,$((x+45)),$((y+45))"
 for d in Day Night; do echo "g_bt${d}_${x}_${y}.png LAYERS=VIIRS_SNPP_Brightness_Temp_BandI5_$d&FORMAT=image/png&WIDTH=1024&HEIGHT=1024&BBOX=$x,$y,$((x+45)),$((y+45))"; done; done; done; } | xargs -P 8 -L 1 bash -c 't "$0" "$1"'
ls gibs | wc -l; du -sh gibs; ls -la
# then the shot's own files, in ~/cin3d/assets/s4
cd ~/cin3d; [ -x venv4/bin/python ] || { python3 -m venv venv4 && venv4/bin/pip -q install numpy scipy numcodecs opencv-python-headless; }
mkdir -p assets/s4; cp dl4/Libre*.ttf assets/s4/; venv4/bin/python src/shot4_relief.py; venv4/bin/python -I src/shot4_prep.py ground relief coast stars wind cloud; venv4/bin/python -I src/shot4_paths.py; ls -la assets/s4
