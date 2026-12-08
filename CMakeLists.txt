cmake_minimum_required(VERSION 3.10)

project(Ingress-Field-Design)
configure_file(src/LABEL LABEL COPYONLY)

set(CMAKE_INSTALL_PREFIX ${CMAKE_SOURCE_DIR}/release.${CMAKE_SYSTEM_NAME}.${CMAKE_SYSTEM_PROCESSOR})

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_FLAGS_DEBUG "-g -Wall")

add_subdirectory(lib/json)

add_executable(BAFEngine src/BAF/baf-choose.cpp)
target_link_libraries(BAFEngine jsoncpp_lib)
set_target_properties(BAFEngine PROPERTIES OUTPUT_NAME baf-choose-engine)
install(TARGETS BAFEngine
        DESTINATION BAF)

add_executable(HCFEngine src/HCF/choose.cpp)
target_link_libraries(HCFEngine jsoncpp_lib)
set_target_properties(HCFEngine PROPERTIES OUTPUT_NAME choose-engine)
install(TARGETS HCFEngine
        DESTINATION HCF)
install(FILES src/HCF/result-sample.txt src/HCF/portal-sample.txt
        DESTINATION HCF)

add_executable(HCF-MoreKeysEngine src/HCF-MoreKeys/morekey.cpp)
target_link_libraries(HCF-MoreKeysEngine jsoncpp_lib)
set_target_properties(HCF-MoreKeysEngine PROPERTIES OUTPUT_NAME morekey-engine)
install(TARGETS HCF-MoreKeysEngine
        DESTINATION HCF-MoreKeys)
install(FILES src/HCF-MoreKeys/result-sample.txt src/HCF-MoreKeys/portal-sample.txt
        DESTINATION HCF-MoreKeys)

add_executable(HCF-RESWUEV1Engine src/HCF-RESWUEV1/reswue.cpp)
target_link_libraries(HCF-RESWUEV1Engine jsoncpp_lib)
set_target_properties(HCF-RESWUEV1Engine PROPERTIES OUTPUT_NAME reswue-engine)
install(TARGETS HCF-RESWUEV1Engine
        DESTINATION HCF-RESWUEV1)

add_executable(HCF-SingleWorkEngine src/HCF-SingleWork/act.cpp)
target_link_libraries(HCF-SingleWorkEngine jsoncpp_lib)
set_target_properties(HCF-SingleWorkEngine PROPERTIES OUTPUT_NAME act-engine)
install(TARGETS HCF-SingleWorkEngine
        DESTINATION HCF-SingleWork)
install(FILES src/HCF-SingleWork/act-sample.txt src/HCF-SingleWork/way-sample.txt
        DESTINATION HCF-SingleWork)

add_executable(MultFieldEngine src/MultField/mult-choose.cpp)
target_link_libraries(MultFieldEngine jsoncpp_lib)
set_target_properties(MultFieldEngine PROPERTIES OUTPUT_NAME mult-choose-engine)
install(TARGETS MultFieldEngine
        DESTINATION MultField)
install(FILES src/MultField/mult-result-sample.txt src/MultField/mult-portal-sample.txt
        DESTINATION MultField)

add_library(FanFieldCore src/FanField/fan-choose.cpp)
target_link_libraries(FanFieldCore PUBLIC jsoncpp_lib)
target_include_directories(FanFieldCore PUBLIC ${CMAKE_SOURCE_DIR}/src/FanField)
if(WIN32)
    target_link_libraries(FanFieldCore PUBLIC shell32)
endif()
add_executable(ExecutionWorker src/Tui/execution-worker.cpp)
target_link_libraries(ExecutionWorker FanFieldCore)
set_target_properties(ExecutionWorker PROPERTIES OUTPUT_NAME execution-worker)
install(TARGETS ExecutionWorker DESTINATION .)
function(add_ifd_module target id executable folder)
    add_executable(${target} src/Tui/module-main.cpp)
    target_compile_definitions(${target} PRIVATE IFD_MODULE_ID="${id}")
    target_link_libraries(${target} FanFieldCore)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME ${executable})
    add_dependencies(${target} ${target}Engine ExecutionWorker)
    install(TARGETS ${target} DESTINATION ${folder})
endfunction()
add_ifd_module(BAF baf baf-choose BAF)
add_ifd_module(HCF hcf choose HCF)
add_ifd_module(HCF-MoreKeys morekeys morekey HCF-MoreKeys)
add_ifd_module(HCF-RESWUEV1 reswue reswue HCF-RESWUEV1)
add_ifd_module(HCF-SingleWork single act HCF-SingleWork)
add_ifd_module(MultField mult mult-choose MultField)
add_ifd_module(TriField tri tri-choose TriField)

add_executable(FanField src/FanField/fan-main.cpp)
target_link_libraries(FanField FanFieldCore)
set_target_properties(FanField PROPERTIES OUTPUT_NAME fan-choose)
add_executable(FanFieldTUI src/Tui/project-tui.cpp)
target_link_libraries(FanFieldTUI FanFieldCore)
set_target_properties(FanFieldTUI PROPERTIES OUTPUT_NAME fan-tui)
add_executable(ProjectTUI src/Tui/project-tui.cpp)
target_link_libraries(ProjectTUI FanFieldCore)
set_target_properties(ProjectTUI PROPERTIES OUTPUT_NAME field-tui)
add_dependencies(FanFieldTUI BAF HCF HCF-MoreKeys HCF-RESWUEV1 HCF-SingleWork MultField)
add_dependencies(ProjectTUI BAF HCF HCF-MoreKeys HCF-RESWUEV1 HCF-SingleWork MultField)
install(TARGETS FanField FanFieldTUI
        DESTINATION FanField)
install(TARGETS ProjectTUI DESTINATION .)
install(FILES src/Tui/README.md src/Tui/unified-portals-sample.txt DESTINATION Tui)
install(FILES src/FanField/fan-portal-sample.txt src/FanField/fan-result-sample.txt src/FanField/README.md
              src/FanField/maxfield-portals-sample.txt src/FanField/maxfield-retained-sample.txt
              src/FanField/maxfield-ap-sample.txt src/FanField/TUI.md
        DESTINATION FanField)
install(FILES src/FanField/maxfield-portals-sample.txt
        DESTINATION FanField RENAME maxfield-portals.txt)
install(FILES src/FanField/agent-assignments-sample.txt
        DESTINATION FanField RENAME agent_assignments.txt)
install(FILES src/FanField/agent-1-assignment-sample.txt
        DESTINATION FanField RENAME agent_1_assignment.txt)
install(FILES src/FanField/agent-assignments-sample.csv
        DESTINATION FanField RENAME agent_assignments.csv)
install(FILES src/FanField/walking-route-sample.csv
        DESTINATION FanField RENAME walking-route.csv)
install(FILES src/FanField/walking-route-sample.txt
        DESTINATION FanField RENAME walking-route.txt)
install(FILES src/FanField/walking-route-drawtools-sample.txt
        DESTINATION FanField RENAME walking-route.drawtools.json)

include(CTest)
if(BUILD_TESTING)
    add_executable(FanFieldTUIActionsTest tests/tui-actions.cpp)
    target_link_libraries(FanFieldTUIActionsTest FanFieldCore)
    add_executable(ProjectTUIActionsTest tests/project-tui-actions.cpp)
    target_link_libraries(ProjectTUIActionsTest FanFieldCore)
    add_dependencies(ProjectTUIActionsTest ProjectTUI)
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
        add_test(NAME ProjectTUI
                 COMMAND ${FANFIELD_PYTHON} ${CMAKE_SOURCE_DIR}/tests/test_project_tui.py $<TARGET_FILE:ProjectTUI> $<TARGET_FILE:ProjectTUIActionsTest>)
    endif()
endif()

add_executable(TriFieldEngine src/TriField/tri-choose.cpp)
add_dependencies(FanFieldTUI TriField)
add_dependencies(ProjectTUI TriField)
target_link_libraries(TriFieldEngine jsoncpp_lib)
set_target_properties(TriFieldEngine PROPERTIES OUTPUT_NAME tri-choose-engine)
install(TARGETS TriFieldEngine
        DESTINATION TriField)
install(FILES src/TriField/result-sample.txt
        DESTINATION TriField)

install(FILES src/portals2json.user.js src/LABEL
        DESTINATION .)

if(MSVC)
    foreach(tool BAF HCF HCF-MoreKeys HCF-RESWUEV1 HCF-SingleWork MultField TriField FanFieldCore FanFieldTUI ProjectTUI ExecutionWorker BAFEngine HCFEngine HCF-MoreKeysEngine HCF-RESWUEV1Engine HCF-SingleWorkEngine MultFieldEngine TriFieldEngine)
        target_compile_options(${tool} PRIVATE /utf-8)
    endforeach()
    if(BUILD_TESTING)
        target_compile_options(ProjectTUIActionsTest PRIVATE /utf-8)
    endif()
endif()
