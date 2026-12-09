add_executable(BootTrialTest BootTrialTest.cpp)

target_include_directories(BootTrialTest PRIVATE ../../src)

target_link_libraries(BootTrialTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BootTrialTest)
