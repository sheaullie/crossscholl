add_executable(CollagePlannerTest CollagePlannerTest.cpp ${REPO_ROOT}/src/activities/util/CollagePlanner.cpp)
target_link_libraries(CollagePlannerTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(CollagePlannerTest PRIVATE ${REPO_ROOT}/src/activities/util)
gtest_discover_tests(CollagePlannerTest)
