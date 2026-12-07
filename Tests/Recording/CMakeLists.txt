cmake_minimum_required(VERSION 3.16)
project(RdkRecordingContract LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt5 REQUIRED COMPONENTS Core)
find_package(ZLIB REQUIRED)
enable_testing()
add_executable(recording_contract recording_contract.cpp
    ../../Core/Utilities/Recording/ChunkTrace.cpp
    ../../Core/Utilities/Recording/RecordingSession.cpp)
target_link_libraries(recording_contract PRIVATE Qt5::Core ZLIB::ZLIB)
add_test(NAME recording_contract COMMAND recording_contract)
