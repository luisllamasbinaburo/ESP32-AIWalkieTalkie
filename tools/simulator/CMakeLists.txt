cmake_minimum_required(VERSION 3.10)
project(walkie_sim CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SKETCH_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../AIWalkieTalkie)

# Only the hardware-free parts of the sketch: the screen and the text layout
add_executable(walkie_sim main.cpp ${SKETCH_DIR}/WalkieView.cpp ${SKETCH_DIR}/TextLayout.cpp)
target_include_directories(walkie_sim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/fake ${SKETCH_DIR})

if(MSVC)
  target_compile_options(walkie_sim PRIVATE /W3 /utf-8 /wd4244 /wd4305 /D_CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(walkie_sim PRIVATE -Wall -Wextra)
endif()
