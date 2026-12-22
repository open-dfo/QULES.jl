# The C and C++ binding tests, built as a consumer of the CMake package:
#   cmake -S bindings/tests -B build/tests -DQULES_BUNDLE_DIR=/path/to/bundle
#   cmake --build build/tests --config Release
#   ctest --test-dir build/tests -C Release --output-on-failure
cmake_minimum_required(VERSION 3.21...3.30)
project(qules_tests LANGUAGES C CXX)

set(QULES_PACKAGE "" CACHE FILEPATH "qules-cpp.zip to test; empty: this source tree")
if(NOT MSVC)
    add_compile_options(-Wall -Wextra)
endif()
if(QULES_PACKAGE)
    include(FetchContent)
    FetchContent_Declare(qules URL "${QULES_PACKAGE}")
    FetchContent_MakeAvailable(qules)
else()
    add_subdirectory(.. qules)
endif()

enable_testing()

add_executable(test_c ../c/tests/test_qules_client.c)
target_link_libraries(test_c PRIVATE qules::c)
set_target_properties(test_c PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)

add_executable(test_cpp ../cpp/tests/test_qules.cpp)
target_link_libraries(test_cpp PRIVATE qules::cpp)
set_target_properties(test_cpp PROPERTIES CXX_EXTENSIONS OFF)

add_executable(test_stress_c ../c/tests/test_stress.c)
target_link_libraries(test_stress_c PRIVATE qules::c)
set_target_properties(test_stress_c PROPERTIES C_STANDARD 11 C_EXTENSIONS OFF)

add_executable(test_stress_cpp ../cpp/tests/test_stress.cpp)
target_link_libraries(test_stress_cpp PRIVATE qules::cpp)
set_target_properties(test_stress_cpp PROPERTIES CXX_EXTENSIONS OFF)

# A bundle whose library lacks the QULES exports.
add_library(stub MODULE stub.c)
set(stub_bundle "${CMAKE_CURRENT_BINARY_DIR}/stub-bundle")
if(WIN32)
    set(stub_library "${stub_bundle}/bin/qules.dll")
elseif(APPLE)
    set(stub_library "${stub_bundle}/lib/libqules.dylib")
else()
    set(stub_library "${stub_bundle}/lib/libqules.so")
endif()
get_filename_component(stub_directory "${stub_library}" DIRECTORY)
add_custom_command(TARGET stub POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${stub_directory}"
    COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:stub>" "${stub_library}")
add_dependencies(test_cpp stub)

add_test(NAME test_c COMMAND test_c "${QULES_BUNDLE_PATH}")
add_test(NAME test_cpp COMMAND test_cpp "${QULES_BUNDLE_PATH}" "${stub_bundle}")
add_test(NAME test_stress_c COMMAND test_stress_c "${QULES_BUNDLE_PATH}")
add_test(NAME test_stress_cpp COMMAND test_stress_cpp "${QULES_BUNDLE_PATH}")
# Each takes about half an hour on a laptop; CTest stops a test after 25 minutes.
set_tests_properties(test_stress_c test_stress_cpp PROPERTIES TIMEOUT 3600)

# These find the bundle through the QULES_BUNDLE_DIR definition, as users do.
add_executable(definition_c definition.c)
target_link_libraries(definition_c PRIVATE qules::c)
add_executable(definition_cpp definition.cpp)
target_link_libraries(definition_cpp PRIVATE qules::cpp)
foreach(name definition_c definition_cpp)
    add_test(NAME ${name} COMMAND ${name})
endforeach()
