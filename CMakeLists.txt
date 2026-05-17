cmake_minimum_required(VERSION 3.15)
project(WalletDatReader VERSION 1.0.0 LANGUAGES CXX)

# C++17 standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler options
if(MSVC)
    add_compile_options(/W4 /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Find SQLite3
find_package(SQLite3 QUIET)
if(SQLite3_FOUND)
    message(STATUS "Found SQLite3: ${SQLite3_VERSION}")
    add_definitions(-DHAVE_SQLITE3)
    set(SQLITE3_LIBS SQLite::SQLite3)
else()
    message(WARNING "SQLite3 not found. SQLite wallet support will be disabled.")
    set(SQLITE3_LIBS "")
endif()

# Find threading library
find_package(Threads REQUIRED)

# Source files
set(SOURCES
    main.cpp
    WalletDatReader.cpp
    Exporter.cpp
)

set(HEADERS
    WalletDatReader.h
)

# Create executable
add_executable(WalletDatReader ${SOURCES} ${HEADERS})

# Include header file directories
target_include_directories(WalletDatReader PRIVATE include)

# Link libraries
target_link_libraries(WalletDatReader PRIVATE 
    ${SQLITE3_LIBS}
    Threads::Threads
)

# Windows specific settings
if(WIN32)
    target_link_libraries(WalletDatReader PRIVATE ws2_32)
endif()

# Test executable
option(BUILD_TESTS "Build unit tests" ON)
if(BUILD_TESTS)
    enable_testing()
    
    add_executable(test_wallet_reader test_wallet_reader.cpp ${HEADERS})
    target_sources(test_wallet_reader PRIVATE WalletDatReader.cpp Exporter.cpp)
    target_link_libraries(test_wallet_reader PRIVATE 
        ${SQLITE3_LIBS}
        Threads::Threads
    )
    
    if(WIN32)
        target_link_libraries(test_wallet_reader PRIVATE ws2_32)
    endif()
    
    add_test(NAME WalletReaderTests COMMAND test_wallet_reader)
endif()

# Installation rules
install(TARGETS WalletDatReader DESTINATION bin)

# Print configuration information
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "SQLite3 Support: ${SQLite3_FOUND}")
message(STATUS "Build Tests: ${BUILD_TESTS}")