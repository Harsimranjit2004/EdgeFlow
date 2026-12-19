cmake_minimum_required(VERSION 3.20)

project(
    EdgeFlowABIExperiment
    LANGUAGES C CXX
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(
    calculator SHARED
    calculator.cpp
)

target_include_directories(
    calculator PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

add_executable(
    calculator_demo
    main.c
)

target_link_libraries(
    calculator_demo PRIVATE
    calculator
)

enable_testing()

add_test(
    NAME CalculatorABITest
    COMMAND calculator_demo
)
