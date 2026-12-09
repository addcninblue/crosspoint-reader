add_executable(OpdsNewBooksTest
  OpdsNewBooksTest.cpp
  ${REPO_ROOT}/src/util/OpdsNewBooks.cpp
  ${REPO_ROOT}/src/util/UrlUtils.cpp
)

target_include_directories(OpdsNewBooksTest PRIVATE
  ../library_builder/stubs
  ${REPO_ROOT}/src/util
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/freeink-sdk/libs/network/Opds/include
)

target_link_libraries(OpdsNewBooksTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(OpdsNewBooksTest)
