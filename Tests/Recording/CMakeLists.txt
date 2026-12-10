cmake_minimum_required(VERSION 3.16)
project(RdkRecordingContract LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(WIN32)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
  add_compile_options(/utf-8)
endif()
set(RECORDING_QT_MAJOR "5" CACHE STRING "Qt major version for recording contract checks")
if(NOT RECORDING_QT_MAJOR MATCHES "^[56]$")
  message(FATAL_ERROR "Recording checks require Qt 5 or Qt 6")
endif()
find_package(Qt${RECORDING_QT_MAJOR} REQUIRED COMPONENTS Core)
find_package(ZLIB REQUIRED)
enable_testing()
add_executable(recording_disk_full recording_disk_full.cpp
    ../../Core/Utilities/Recording/ChunkTrace.cpp ../../Core/Utilities/Recording/RecordingSession.cpp)
target_link_libraries(recording_disk_full PRIVATE Qt${RECORDING_QT_MAJOR}::Core ZLIB::ZLIB)
add_executable(recording_model_store model_store_contract.cpp
    ../../Core/Utilities/Recording/ChunkTrace.cpp ../../Core/Utilities/Recording/RecordingSession.cpp)
target_link_libraries(recording_model_store PRIVATE Qt${RECORDING_QT_MAJOR}::Core ZLIB::ZLIB)
add_test(NAME recording_model_store COMMAND recording_model_store)
add_executable(recording_contract recording_contract.cpp
    ../../Core/Utilities/Recording/ChunkTrace.cpp
    ../../Core/Utilities/Recording/RecordingSession.cpp)
target_link_libraries(recording_contract PRIVATE Qt${RECORDING_QT_MAJOR}::Core ZLIB::ZLIB)
add_test(NAME recording_contract COMMAND recording_contract)
add_test(NAME recording_file_exclusivity COMMAND recording_contract files)
add_test(NAME recording_faults COMMAND recording_contract faults)
add_test(NAME recording_addressed_diagnostics COMMAND recording_contract diagnostics)
add_test(NAME recording_artifacts COMMAND recording_contract artifacts)
add_test(NAME recording_semantic_reader COMMAND recording_contract semantics)
add_test(NAME recording_interleaved_streams COMMAND recording_contract interleaved)
add_test(NAME recording_model_revisions COMMAND recording_contract revisions)
add_test(NAME recording_semantic_session COMMAND recording_contract session "${CMAKE_CURRENT_BINARY_DIR}/semantic-session.nmrec")
add_test(NAME recording_tiled_matrix COMMAND recording_contract matrix "${CMAKE_CURRENT_BINARY_DIR}/matrix.nmrec")
if(DEFINED RECORDING_BASIC_SOURCE)
  set(GFLAGS_USE_TARGET_NAMESPACE TRUE)
  find_package(gflags CONFIG REQUIRED)
  if(NOT TARGET gflags AND TARGET gflags::gflags)
    add_library(gflags INTERFACE IMPORTED)
    set_property(TARGET gflags PROPERTY INTERFACE_LINK_LIBRARIES gflags::gflags)
  endif()
  find_package(glog CONFIG REQUIRED)
  find_package(Qt${RECORDING_QT_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Network Sql)
  add_library(recording_statistic_syntax OBJECT "${RECORDING_BASIC_SOURCE}/Core/UStatistic.cpp" statistic_templates.cpp)
  target_include_directories(recording_statistic_syntax PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../Deploy/Include"
    "${RECORDING_BASIC_SOURCE}/Core"
    "${RECORDING_EXTRA_INCLUDE}")
  target_compile_definitions(recording_statistic_syntax PRIVATE RDK_QT RDK_USE_GLOG RDK_LIB_CVS_REVISION=0)
  target_link_libraries(recording_statistic_syntax PRIVATE glog::glog Qt${RECORDING_QT_MAJOR}::Core Qt${RECORDING_QT_MAJOR}::Gui Qt${RECORDING_QT_MAJOR}::Widgets Qt${RECORDING_QT_MAJOR}::Network Qt${RECORDING_QT_MAJOR}::Sql)
endif()
if(DEFINED RECORDING_CONSOLE_SOURCE)
  find_package(Qt${RECORDING_QT_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Network Sql)
  set(GFLAGS_USE_TARGET_NAMESPACE TRUE)
  find_package(gflags CONFIG REQUIRED)
  if(NOT TARGET gflags AND TARGET gflags::gflags)
    add_library(gflags INTERFACE IMPORTED)
    set_property(TARGET gflags PROPERTY INTERFACE_LINK_LIBRARIES gflags::gflags)
  endif()
  find_package(glog CONFIG REQUIRED)
  add_library(recording_console_syntax OBJECT
    "${RECORDING_CONSOLE_SOURCE}/App/NeuroModelerConsole/TimeLearnerTrainingJob.cpp"
    "${RECORDING_CONSOLE_SOURCE}/App/NeuroModelerConsole/TimeLearnerProbeJob.cpp"
    "${RECORDING_CONSOLE_SOURCE}/App/NeuroModelerConsole/TimeLearnerTransportJob.cpp"
    "${RECORDING_CONSOLE_SOURCE}/App/NeuroModelerConsole/TimeLearnerCalibrationJob.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionTrial.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionObservationValidation.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeCalibratedState.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionState.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/NNeuronTimeLearner.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/NNeuronTimeLearnerBranch.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeCalibrationAssessment.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/ModelIdentity.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeCalibrationProposal.cpp")
  target_include_directories(recording_console_syntax PRIVATE
    "${RECORDING_CONSOLE_SOURCE}/Rdk/Deploy/Include"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core"
    "${RECORDING_CONSOLE_SOURCE}/Libraries" "${RECORDING_EXTRA_INCLUDE}")
  target_compile_definitions(recording_console_syntax PRIVATE RDK_QT RDK_USE_GLOG RDK_LIB_CVS_REVISION=0)
  target_link_libraries(recording_console_syntax PRIVATE glog::glog Qt${RECORDING_QT_MAJOR}::Core Qt${RECORDING_QT_MAJOR}::Gui Qt${RECORDING_QT_MAJOR}::Widgets Qt${RECORDING_QT_MAJOR}::Network Qt${RECORDING_QT_MAJOR}::Sql)
  add_executable(recording_recognition_reader recognition_reader_contract.cpp
    ../../Core/Math/MMatrixBase.cpp
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionTrial.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/CanonicalModelData.cpp"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/StrictNativeJson.cpp"
    ../../Core/Utilities/Recording/ChunkTrace.cpp ../../Core/Utilities/Recording/RecordingSession.cpp)
  target_include_directories(recording_recognition_reader PRIVATE
    "${RECORDING_CONSOLE_SOURCE}/Rdk/Deploy/Include"
    "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core"
    "${RECORDING_CONSOLE_SOURCE}/Libraries" "${RECORDING_EXTRA_INCLUDE}")
  target_compile_definitions(recording_recognition_reader PRIVATE RDK_QT RDK_USE_GLOG RDK_LIB_CVS_REVISION=0)
  target_link_libraries(recording_recognition_reader PRIVATE glog::glog Qt${RECORDING_QT_MAJOR}::Core Qt${RECORDING_QT_MAJOR}::Gui Qt${RECORDING_QT_MAJOR}::Widgets Qt${RECORDING_QT_MAJOR}::Network Qt${RECORDING_QT_MAJOR}::Sql ZLIB::ZLIB)
  # Exercise the production observation codec and recording adapters without
  # linking unused physical executor functions into this contract fixture.
  if(MSVC)
    target_compile_options(recording_recognition_reader PRIVATE /Gy /Gw)
    target_link_options(recording_recognition_reader PRIVATE /OPT:REF)
  elseif(UNIX AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(recording_recognition_reader PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(recording_recognition_reader PRIVATE -Wl,--gc-sections)
  endif()
  add_test(NAME recording_recognition_reader COMMAND recording_recognition_reader)
  if(UNIX AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # Link the actual pure matrix codec/validator. Unused physical-owner/import
    # functions are discarded; this target does not stand in for the full SDK.
    add_executable(recording_compact_matrix compact_matrix_contract.cpp
      ../../Core/Math/MMatrixBase.cpp
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/CanonicalModelData.cpp"
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/StrictNativeJson.cpp"
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionTrial.cpp"
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeRecognitionObservationValidation.cpp"
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core/TimeLearner/NativeCalibratedState.cpp")
    target_include_directories(recording_compact_matrix PRIVATE
      "${RECORDING_CONSOLE_SOURCE}/Rdk/Deploy/Include"
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core"
      "${RECORDING_CONSOLE_SOURCE}/Libraries")
    target_compile_definitions(recording_compact_matrix PRIVATE RDK_QT RDK_USE_GLOG RDK_LIB_CVS_REVISION=0)
    target_compile_options(recording_compact_matrix PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(recording_compact_matrix PRIVATE -Wl,--gc-sections)
    target_link_libraries(recording_compact_matrix PRIVATE glog::glog Qt${RECORDING_QT_MAJOR}::Core
      Qt${RECORDING_QT_MAJOR}::Gui Qt${RECORDING_QT_MAJOR}::Widgets
      Qt${RECORDING_QT_MAJOR}::Network Qt${RECORDING_QT_MAJOR}::Sql)
    add_test(NAME recording_compact_matrix COMMAND recording_compact_matrix)
  endif()
  if(DEFINED RECORDING_NATIVE_ARCHIVE_TEST)
    find_package(GTest CONFIG REQUIRED)
    add_library(recording_native_archive_syntax OBJECT "${RECORDING_NATIVE_ARCHIVE_TEST}")
    target_include_directories(recording_native_archive_syntax PRIVATE
      "${RECORDING_CONSOLE_SOURCE}/Rdk/Deploy/Include"
      "${RECORDING_CONSOLE_SOURCE}/Libraries/Nmsdk-PulseLib/Core"
      "${RECORDING_CONSOLE_SOURCE}/Libraries" "${RECORDING_EXTRA_INCLUDE}")
    target_compile_definitions(recording_native_archive_syntax PRIVATE RDK_QT RDK_USE_GLOG RDK_LIB_CVS_REVISION=0)
    target_link_libraries(recording_native_archive_syntax PRIVATE GTest::gtest glog::glog
      Qt${RECORDING_QT_MAJOR}::Core Qt${RECORDING_QT_MAJOR}::Gui Qt${RECORDING_QT_MAJOR}::Widgets
      Qt${RECORDING_QT_MAJOR}::Network Qt${RECORDING_QT_MAJOR}::Sql ZLIB::ZLIB)
  endif()
endif()
