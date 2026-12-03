cmake_minimum_required(VERSION 3.10)

project(Ingress-Field-Design)

set(CMAKE_INSTALL_PREFIX ${CMAKE_SOURCE_DIR}/release.${CMAKE_SYSTEM_NAME}.${CMAKE_SYSTEM_PROCESSOR})

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_FLAGS_DEBUG "-g -Wall")

add_subdirectory(lib/json)

add_executable(BAF src/BAF/baf-choose.cpp)
target_link_libraries(BAF jsoncpp_lib)
set_target_properties(BAF PROPERTIES OUTPUT_NAME baf-choose)
install(TARGETS BAF
        DESTINATION BAF)

add_executable(HCF src/HCF/choose.cpp)
target_link_libraries(HCF jsoncpp_lib)
set_target_properties(HCF PROPERTIES OUTPUT_NAME choose)
install(TARGETS HCF
        DESTINATION HCF)
install(FILES src/HCF/result-sample.txt src/HCF/portal-sample.txt
        DESTINATION HCF)

add_executable(HCF-MoreKeys src/HCF-MoreKeys/morekey.cpp)
target_link_libraries(HCF-MoreKeys jsoncpp_lib)
set_target_properties(HCF-MoreKeys PROPERTIES OUTPUT_NAME morekey)
install(TARGETS HCF-MoreKeys
        DESTINATION HCF-MoreKeys)
install(FILES src/HCF-MoreKeys/result-sample.txt src/HCF-MoreKeys/portal-sample.txt
        DESTINATION HCF-MoreKeys)

add_executable(HCF-RESWUEV1 src/HCF-RESWUEV1/reswue.cpp)
target_link_libraries(HCF-RESWUEV1 jsoncpp_lib)
set_target_properties(HCF-RESWUEV1 PROPERTIES OUTPUT_NAME reswue)
install(TARGETS HCF-RESWUEV1
        DESTINATION HCF-RESWUEV1)

add_executable(HCF-SingleWork src/HCF-SingleWork/act.cpp)
target_link_libraries(HCF-SingleWork jsoncpp_lib)
set_target_properties(HCF-SingleWork PROPERTIES OUTPUT_NAME act)
install(TARGETS HCF-SingleWork
        DESTINATION HCF-SingleWork)
install(FILES src/HCF-SingleWork/act-sample.txt src/HCF-SingleWork/way-sample.txt
        DESTINATION HCF-SingleWork)

add_executable(MultField src/MultField/mult-choose.cpp)
target_link_libraries(MultField jsoncpp_lib)
set_target_properties(MultField PROPERTIES OUTPUT_NAME mult-choose)
install(TARGETS MultField
        DESTINATION MultField)
install(FILES src/MultField/mult-result-sample.txt src/MultField/mult-portal-sample.txt
        DESTINATION MultField)

add_library(FanFieldCore src/FanField/fan-choose.cpp)
target_link_libraries(FanFieldCore PUBLIC jsoncpp_lib)
target_include_directories(FanFieldCore PUBLIC ${CMAKE_SOURCE_DIR}/src/FanField)
if(WIN32)
    target_link_libraries(FanFieldCore PUBLIC shell32)
endif()
add_executable(FanField src/FanField/fan-main.cpp)
target_link_libraries(FanField FanFieldCore)
set_target_properties(FanField PROPERTIES OUTPUT_NAME fan-choose)
add_executable(FanFieldTUI src/FanField/fan-tui.cpp)
target_link_libraries(FanFieldTUI FanFieldCore)
set_target_properties(FanFieldTUI PROPERTIES OUTPUT_NAME fan-tui)
install(TARGETS FanField FanFieldTUI
        DESTINATION FanField)
install(FILES src/FanField/fan-portal-sample.txt src/FanField/fan-result-sample.txt src/FanField/README.md
              src/FanField/maxfield-portals-sample.txt src/FanField/maxfield-retained-sample.txt src/FanField/TUI.md
        DESTINATION FanField)
install(FILES src/FanField/maxfield-portals-sample.txt
        DESTINATION FanField RENAME maxfield-portals.txt)
install(FILES src/FanField/agent-assignments-sample.txt
        DESTINATION FanField RENAME agent_assignments.txt)
install(FILES src/FanField/agent-1-assignment-sample.txt
        DESTINATION FanField RENAME agent_1_assignment.txt)
install(FILES src/FanField/agent-assignments-sample.csv
        DESTINATION FanField RENAME agent_assignments.csv)

include(CTest)
if(BUILD_TESTING)
    add_executable(FanFieldTUIActionsTest tests/tui-actions.cpp)
    target_link_libraries(FanFieldTUIActionsTest FanFieldCore)
    if(CMAKE_VERSION VERSION_LESS "3.12")
        find_package(PythonInterp 3 QUIET)
        set(FANFIELD_PYTHON "${PYTHON_EXECUTABLE}")
    else()
        if(PYTHON_EXECUTABLE AND NOT Python3_EXECUTABLE)
            set(Python3_EXECUTABLE "${PYTHON_EXECUTABLE}")
        endif()
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            set(FANFIELD_PYTHON "${Python3_EXECUTABLE}")
        endif()
    endif()
    if(FANFIELD_PYTHON)
        add_test(NAME FanField
                 COMMAND ${FANFIELD_PYTHON} ${CMAKE_SOURCE_DIR}/tests/test_fanfield.py $<TARGET_FILE:FanField>)
        add_test(NAME FanFieldTUI
                 COMMAND ${FANFIELD_PYTHON} ${CMAKE_SOURCE_DIR}/tests/test_tui.py $<TARGET_FILE:FanFieldTUI> $<TARGET_FILE:FanField> $<TARGET_FILE:FanFieldTUIActionsTest>)
    endif()
endif()

add_executable(TriField src/TriField/tri-choose.cpp)
target_link_libraries(TriField jsoncpp_lib)
set_target_properties(TriField PROPERTIES OUTPUT_NAME tri-choose)
install(TARGETS TriField
        DESTINATION TriField)
install(FILES src/TriField/result-sample.txt
        DESTINATION TriField)

install(FILES src/portals2json.user.js src/LABEL
        DESTINATION .)
