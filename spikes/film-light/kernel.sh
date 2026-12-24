# kernel.sh OUT FILE ENTRY DEFINES...: one kernel to SPIR-V
o=$1 f=$2 e=$3; shift 3
${SLANGC:-slangc} ${SHADERS:-.}/$f.slang -target spirv -profile spirv_1_6 -emit-spirv-directly -O3 -fvk-use-scalar-layout -fvk-use-entrypoint-name -matrix-layout-row-major \
  -warnings-disable 41024,30081,41016,41012,30514,41035 -entry $e -stage compute "$@" -o $o.new && mv $o.new $o
