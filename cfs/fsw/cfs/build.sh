#!/bin/sh
# Build cFS for Linux in the current directory: objects in b/, the runnable tree in exe/cpu1/.
#   sh build.sh [make flags, default -j2]
# The date, host and user are fixed because cFS prints them in telemetry.
set -e
[ -d /opt/svf-tools/bin ] && PATH=/opt/svf-tools/bin:$PATH   # agent-c keeps CMake there
BUILDDATE=202601010000 HOSTNAME=fsw USER=fsw CC=gcc CCACHE_DISABLE=1
export PATH BUILDDATE HOSTNAME USER CC CCACHE_DISABLE
cmake -S cfe -B b -DSIMULATION=native -DMISSIONCONFIG=fsw -DENABLE_UNIT_TESTS=OFF -DCFE_EDS_ENABLED=OFF \
  -DCMAKE_BUILD_TYPE=debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_INSTALL_PREFIX="$PWD/exe" >b.cmake.log 2>&1 \
  || { grep -A6 'Error' b.cmake.log | head -40 >&2; exit 1; }
make -C b "${@:--j2}" mission-install >b.make.log 2>&1 || { grep -n -A6 ' error: \|undefined reference\|\*\*\*' b.make.log | head -60 >&2; exit 1; }
