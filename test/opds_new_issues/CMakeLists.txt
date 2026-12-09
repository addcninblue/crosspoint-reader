add_executable(OpdsNewIssuesTest
  OpdsNewIssuesTest.cpp
  ${REPO_ROOT}/src/util/OpdsIssue.cpp
  ${REPO_ROOT}/src/util/OpdsNewIssues.cpp
  ${REPO_ROOT}/src/util/UrlUtils.cpp
)

target_include_directories(OpdsNewIssuesTest PRIVATE
  ../library_builder/stubs
  ${REPO_ROOT}/src/util
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/freeink-sdk/libs/network/Opds/include
)

target_link_libraries(OpdsNewIssuesTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(OpdsNewIssuesTest)
