cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_rs232)

spiffs_create_partition_image(storage data FLASH_IN_PROJECT)