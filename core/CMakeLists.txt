# core/ — pure C++ PC-1500 emulator core (no Qt, no Apple dependencies)
#
# pc1500core      static library, consumed by the Swift app via the
#                 module map at include/module.modulemap
# pc1500coretest  headless smoke test: boots a ROM for N emulated seconds
#                 and dumps the LCD framebuffer as ASCII

add_library(pc1500core STATIC
    src/lh5801.cpp
    src/memory.cpp
    src/ioport.cpp
    src/emulator.cpp
)

# Public:  include/  (module.modulemap + PC1500Core/*.h for Swift and users)
# Private: include/PC1500Core/ (so sources can use plain "lh5801.h" includes,
#          keeping lh5801.cpp byte-identical to the reference implementation)
target_include_directories(pc1500core
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/PC1500Core
)

option(BUILD_CORE_TEST "Build the headless core smoke test" ON)
if(BUILD_CORE_TEST)
    add_executable(pc1500coretest test/coretest.cpp)
    target_link_libraries(pc1500coretest PRIVATE pc1500core)
    target_include_directories(pc1500coretest
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/PC1500Core)
endif()
