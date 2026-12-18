# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: MIT

if(TARGET sim_okx_feeder)
    find_package(Python 3.10 REQUIRED COMPONENTS Interpreter)
    add_test(NAME simulator_okx_feeder_replay
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sim_okx_feeder_test.py
            $<TARGET_FILE:sim_okx_feeder>)
    set_tests_properties(simulator_okx_feeder_replay PROPERTIES LABELS integration)
endif()
