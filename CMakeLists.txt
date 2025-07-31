cmake_minimum_required(VERSION 3.25)
project(QMVEPlayer_Grock3 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)

# find_package(SDL2 REQUIRED)

set(EXE_NAME "QMVEPlayer_Grok4")
add_executable(${EXE_NAME})
target_sources(
    ${EXE_NAME} PRIVATE
    main.cpp
    MVEParser.cpp
    MVEVideoDecoder.cpp
)

# target_link_libraries(
#     ${EXE_NAME} PRIVATE
#     SDL2::SDL2
# )

