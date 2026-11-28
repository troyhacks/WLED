# The ESP-Hosted coprocessor firmware - the C6's side of the link.
#
# This is a plain ESP-IDF project.  It builds the coprocessor firmware from
# the esp-hosted component that the P4's own build uses - the one in
# managed_components - so the two sides of the hosted link are always the
# same version of the protocol.  The component is pulled in with an
# "override_path" in main/idf_component.yml, which points at that directory
# instead of the registry: whatever the P4's build resolved is what the
# coprocessor is built from.
#
# The project name is the one the older coprocessor firmware used, because
# the P4 looks for the file by name (see wled00/ota_littlefs.cpp): the
# update file has to start with "network_adapter".
#
# The build itself is driven by pio-scripts/build_cp_firmware.py, which runs
# it as part of the P4's build and drops the resulting binary into
# wled00/data - from where it rides into the filesystem image and the board
# pushes it to the coprocessor at boot.

cmake_minimum_required(VERSION 3.16.0)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# The version the coprocessor reports over the hosted link.  It is the
# version of the esp-hosted component the image is built from, and the
# build script passes it in - the P4 compares the version in the image with
# the version the coprocessor reports, and the two have to be the same
# string or the P4 pushes the image over and over again.
if(DEFINED WLED_CP_VERSION AND NOT WLED_CP_VERSION STREQUAL "")
    project(network_adapter VERSION ${WLED_CP_VERSION})
else()
    project(network_adapter)
endif()
