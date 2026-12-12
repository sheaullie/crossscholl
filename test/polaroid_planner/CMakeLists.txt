add_executable(PolaroidPlannerTest PolaroidPlannerTest.cpp ${REPO_ROOT}/src/activities/util/PolaroidPlanner.cpp)
target_link_libraries(PolaroidPlannerTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(PolaroidPlannerTest PRIVATE ${REPO_ROOT}/src/activities/util)
gtest_discover_tests(PolaroidPlannerTest)
