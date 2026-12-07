cmake_minimum_required(VERSION 4.4)
project(c_stack_operations C)

set(CMAKE_C_STANDARD 23)

add_executable(c_stack_operations main.c)

# Add file to the build process
add_custom_command(
    TARGET c_stack_operations POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/stack.asm
        ${CMAKE_BINARY_DIR}/stack.asm
)