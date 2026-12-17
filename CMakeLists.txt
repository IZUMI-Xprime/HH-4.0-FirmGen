# Top-level ESP-IDF v5.5 project file for Modular Five-Finger Robotic Hand (GD002-Glyph-C6)
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
set(COMPONENTS main)
project(my_firmware)
