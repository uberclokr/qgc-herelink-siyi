find_package(Qt6 REQUIRED COMPONENTS Core Network Positioning)

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        SiyiAiModule.cc
        SiyiAiModule.h
        SiyiGimbal.cc
        SiyiGimbal.h
        SiyiLink.cc
        SiyiLink.h
        SiyiLoiterController.cc
        SiyiLoiterController.h
        SiyiManager.cc
        SiyiManager.h
        SiyiProtocol.cc
        SiyiProtocol.h
        SiyiTargetSolver.cc
        SiyiTargetSolver.h
)

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Network Qt6::Positioning)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
