cmake_minimum_required(VERSION 3.16)
project(msr_uwp_portable_checks LANGUAGES CXX)
find_package(Threads REQUIRED)
add_executable(msr-uwp-tests tests.cpp scanout.cpp pad.cpp frame_bridge.cpp runtime_api.cpp)
target_compile_features(msr-uwp-tests PRIVATE cxx_std_17)
target_link_libraries(msr-uwp-tests PRIVATE Threads::Threads)
enable_testing()
add_test(NAME portable COMMAND msr-uwp-tests)

add_executable(msr-uwp-session-tests session_tests.cpp runtime_session.cpp
    runtime_api.cpp frame_bridge.cpp scanout.cpp pad.cpp)
target_compile_features(msr-uwp-session-tests PRIVATE cxx_std_17)
target_link_libraries(msr-uwp-session-tests PRIVATE Threads::Threads)
add_test(NAME session COMMAND msr-uwp-session-tests)
