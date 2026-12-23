cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# IMPORTANT: Keep project name as "radar21en" so the stock GeekMagic Radar 360
# /api/ota validator accepts the first custom firmware upload.
project(radar21en)
