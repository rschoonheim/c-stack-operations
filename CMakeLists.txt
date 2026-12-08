cmake_minimum_required(VERSION 4.4)
project(c_stack_operations C)

set(CMAKE_C_STANDARD 23)

add_executable(basic basic/main.c)
add_custom_command(
        TARGET basic POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/basic/stack.asm
        ${CMAKE_BINARY_DIR}/basic/stack.asm
)

add_executable(basic_02_compiler basic_02/compiler.c)
add_custom_command(
        TARGET basic_02_compiler POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/basic_02/stack.asm
        ${CMAKE_BINARY_DIR}/basic_02/stack.asm
)

add_executable(basic_02_runtime basic_02/runtime.c)
add_custom_command(
    TARGET basic_02_runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/basic_02/stack.asm
        ${CMAKE_BINARY_DIR}/basic_02/stack.asm
)

add_executable(basic_03_compiler basic_03/compiler.c)
add_custom_command(
        TARGET basic_03_compiler POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/basic_03/basic_03.asm
        ${CMAKE_BINARY_DIR}/basic_03/basic_03.asm
)

add_executable(basic_03_runtime basic_03/runtime.c)
add_custom_command(
    TARGET basic_03_runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/basic_03/basic_03.asm
        ${CMAKE_BINARY_DIR}/basic_03/basic_03.asm
)