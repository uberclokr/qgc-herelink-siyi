target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        SiyiProtocolTest.cc
        SiyiProtocolTest.h
        SiyiTargetSolverTest.cc
        SiyiTargetSolverTest.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
