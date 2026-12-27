#!/bin/sh
# Builds one image and its merged flash file, with ESP-IDF's export.sh loaded:
#   BLOOD=... BLOOD_STD_STORE=... BLOOD_CC=... tools/build.sh PORT CHIP OPT
# PORT is a name for the results, CHIP is esp32s3, esp32p4-v1 or esp32p4-v3, and OPT is 3 or s.
set -eu
[ $# -eq 3 ] || { sed -n '2,4s/^# //p' "$0" >&2; exit 2; }
cd "$(dirname "$0")/.."
export BENCH_PORT="$1" BENCH_OPT="$3"
chip=${2%-v?}
dir=build/$1-$2-O$3
defaults=sdkconfig.defaults
[ "$chip" = "$2" ] || defaults="$defaults;config/p4-${2#*-}"
idf.py -B "$dir" -DSDKCONFIG="$dir/sdkconfig" -DSDKCONFIG_DEFAULTS="$defaults" -DIDF_TARGET="$chip" build
(cd "$dir" && python -m esptool --chip "$chip" merge-bin -o bench.bin @flash_args)
python -m esp_idf_size --files --format json2 -o "$dir/size.json" "$dir/blood_esp32_bench.map"
echo "$dir/bench.bin"
