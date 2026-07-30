cmake_minimum_required(VERSION 3.20)
project(StepViewer CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Chemin d'accès MSYS2 UCRT64
set(CMAKE_PREFIX_PATH "C:/msys64/ucrt64")

find_package(Qt6 COMPONENTS Widgets REQUIRED)
find_package(OpenCASCADE REQUIRED)

add_executable(StepViewer main.cpp)

# Répertoires d'en-tête
target_include_directories(StepViewer PRIVATE 
    ${OpenCASCADE_INCLUDE_DIRS}
    ${Qt6Widgets_INCLUDE_DIRS}
)

# Liaisons avec les bibliothèques OpenCASCADE et Qt6
target_link_libraries(StepViewer PRIVATE
    Qt6::Widgets
    TKDESTEP
    TKXSBase
    TKXCAF
    TKOpenGl
    TKV3d
    TKService
    TKMath
    TKBRep
    TKTopAlgo
    TKMesh
    TKernel
)