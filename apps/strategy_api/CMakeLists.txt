# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

find_package(CapnProto CONFIG QUIET)
if(NOT TARGET CapnProto::capnp OR NOT TARGET CapnProto::capnp_tool)
    message(STATUS "Skipping strategy API (Cap'n Proto compiler and C++ library required)")
    return()
endif()

capnp_generate_cpp(wire_sources wire_headers strategy.capnp)
nom_lib(simulator_strategy_wire STATIC
    SOURCES ${wire_sources}
    HEADERS ${wire_headers}
    BASE_DIR ${CMAKE_CURRENT_BINARY_DIR}
    PUBLIC_DEPS CapnProto::capnp)
set_target_properties(simulator_strategy_wire PROPERTIES EXCLUDE_FROM_ALL TRUE)

add_subdirectory(poc_server)
add_subdirectory(poc_client)

if(TARGET poc_client AND TARGET poc_server)
    add_custom_target(strategy_api)
    add_dependencies(strategy_api poc_client poc_server)

    # Keep the original build command working after moving out of the sandbox.
    add_custom_target(sandbox)
    add_dependencies(sandbox strategy_api)
endif()
