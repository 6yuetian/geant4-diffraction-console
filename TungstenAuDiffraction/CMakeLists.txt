cmake_minimum_required(VERSION 3.16)
project(TungstenAuDiffraction LANGUAGES CXX)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(TUNGSTEN_AU_WITH_VIS "Build the interactive Geant4 visualization" ON)
if(TUNGSTEN_AU_WITH_VIS)
    find_package(Geant4 11.0 REQUIRED multithreaded ui_all vis_all)
else()
    find_package(Geant4 11.0 REQUIRED multithreaded)
endif()
include(${Geant4_USE_FILE})
configure_file(macros/rotation.mac macros/rotation.mac COPYONLY)

add_executable(tungsten_au
    src/main.cc
    src/Simulation.cc
    src/Beamline.cc
    src/Capillary.cc
    src/GoldOptics.cc
    src/Crystal.cc)
if(TUNGSTEN_AU_WITH_VIS)
    target_sources(tungsten_au PRIVATE src/Visualization.cc)
    target_compile_definitions(tungsten_au PRIVATE TUNGSTEN_AU_WITH_VIS)
endif()

target_compile_features(tungsten_au PRIVATE cxx_std_17)
target_include_directories(tungsten_au PRIVATE include)
target_link_libraries(tungsten_au PRIVATE ${Geant4_LIBRARIES})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tungsten_au PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MSVC)
    target_compile_options(tungsten_au PRIVATE /utf-8)
endif()

set(GEANT4_CAD_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../console" CACHE PATH
    "Directory containing the optional Geant4 console CadMesh.hh")
if(EXISTS "${GEANT4_CAD_INCLUDE}/CadMesh.hh")
    target_include_directories(tungsten_au PRIVATE "${GEANT4_CAD_INCLUDE}")
    target_compile_definitions(tungsten_au PRIVATE GEANT4_CONSOLE_CAD)
endif()

set(GEANT4_PHYSICS_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../console" CACHE PATH
    "Directory containing optional shared PhysicsSettings.hh")
if(EXISTS "${GEANT4_PHYSICS_INCLUDE}/PhysicsSettings.hh")
    target_include_directories(tungsten_au PRIVATE "${GEANT4_PHYSICS_INCLUDE}")
    target_compile_definitions(tungsten_au PRIVATE GEANT4_CONSOLE_PHYSICS)
endif()
