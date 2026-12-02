cmake_minimum_required(VERSION 3.16)
project(AuSingleCrystalElectronDiffraction LANGUAGES CXX)

option(AU_ELECTRON_WITH_VIS "Build the Geant4 OpenGL preview" ON)
if(AU_ELECTRON_WITH_VIS)
    if(WIN32)
        find_package(Geant4 11.0 REQUIRED ui_win32 vis_all)
        get_target_property(geant4_tools_flags Geant4::G4ToolsSG INTERFACE_COMPILE_DEFINITIONS)
        if(NOT "G4VIS_USE_TOOLSSG_WINDOWS_GLES" IN_LIST geant4_tools_flags)
            message(FATAL_ERROR "The Geant4 preview requires the ToolsSG Windows OpenGL backend")
        endif()
    else()
        find_package(Geant4 11.0 REQUIRED qt)
    endif()
else()
    find_package(Geant4 11.0 REQUIRED)
endif()

add_executable(au_single_crystal_diffraction
    src/main.cc
    src/SingleCrystalDiffraction.cc)
if(AU_ELECTRON_WITH_VIS)
    target_compile_definitions(au_single_crystal_diffraction PRIVATE AU_ELECTRON_WITH_VIS)
endif()
target_compile_features(au_single_crystal_diffraction PRIVATE cxx_std_17)
target_include_directories(au_single_crystal_diffraction SYSTEM PRIVATE ${Geant4_INCLUDE_DIRS})
target_link_libraries(au_single_crystal_diffraction PRIVATE ${Geant4_LIBRARIES})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(au_single_crystal_diffraction PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MSVC)
    target_compile_options(au_single_crystal_diffraction PRIVATE /utf-8)
endif()

set(GEANT4_CAD_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../console" CACHE PATH
    "Directory containing the optional Geant4 console CadMesh.hh")
if(EXISTS "${GEANT4_CAD_INCLUDE}/CadMesh.hh")
    target_include_directories(au_single_crystal_diffraction PRIVATE "${GEANT4_CAD_INCLUDE}")
    target_compile_definitions(au_single_crystal_diffraction PRIVATE GEANT4_CONSOLE_CAD)
endif()

set(GEANT4_PHYSICS_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../console" CACHE PATH
    "Directory containing optional shared PhysicsSettings.hh")
if(EXISTS "${GEANT4_PHYSICS_INCLUDE}/PhysicsSettings.hh")
    target_include_directories(au_single_crystal_diffraction PRIVATE "${GEANT4_PHYSICS_INCLUDE}")
    target_compile_definitions(au_single_crystal_diffraction PRIVATE GEANT4_CONSOLE_PHYSICS)
endif()
