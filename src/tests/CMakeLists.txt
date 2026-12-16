IF(BUILD_TESTING)
    FIND_PACKAGE(GTest REQUIRED)

    ADD_EXECUTABLE(tests
        core/test_CdmBridge.cpp
        utils/test_DateUtils.cpp
        utils/test_StringUtils.cpp
        test_main.cpp
    )
    
    TARGET_LINK_LIBRARIES(tests PRIVATE
        VCLvACDM
        GTest::gtest_main
        GTest::gtest
    )

    TARGET_INCLUDE_DIRECTORIES(tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src 
        ${CMAKE_BINARY_DIR}      
        ${CMAKE_SOURCE_DIR}/external/include  
    )
    
    INCLUDE(GoogleTest)
    gtest_discover_tests(tests)
ENDIF()
