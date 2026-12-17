#!/bin/bash
# Run from the project root. Supply scene stems to select individual studies.
set -eu
out="$PWD/images/garden"
mkdir -p "$out/sky"
if [ "$#" -eq 0 ]; then
    set -- garden_depth depth_qwantani_dawn depth_sundowner_overlook depth_ferndale_studio_12
fi
for scene in "$@"; do
    sky=$(sed -n 's/.*imagePath = "\([^"]*\)".*/\1/p' "scenes/$scene.vx")
    if [ "$scene" != garden_depth ] && [ ! -s "scenes/$sky" ]; then
        name=${scene#depth_}
        ffmpeg -nostdin -loglevel error -i "$HOME/Documents/HDRI/${name}_8k.hdr" \
          -vf setsar=1 -frames:v 1 -pix_fmt gbrpf32le -compression zip16 -update 1 "scenes/$sky"
    fi
    test -s "scenes/$sky" || { echo "Missing sky $sky" >&2; exit 1; }
    echo "Rendering $scene"
    ./build/vxR -r -scene "scenes/$scene.vx" --quiet --threads 16 --seed 271828 \
      --accel bvh --res 3840x2160 --samples 192 --stats-out "$out/$scene.json" \
      --out "$out/$scene.png" > "$out/$scene.log" 2>&1
    grep 'Loaded HDR EXR' "$out/$scene.log"
    sips -Z 1200 -s format jpeg -s formatOptions 97 "$out/$scene.png" --out "$out/${scene}_preview.jpg"
done
