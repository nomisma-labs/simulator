# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: MIT

if(TARGET sim_okx_feeder OR TARGET example_strategy OR TARGET sim_feeder
    OR TARGET sim_feed_handler_app OR TARGET sync_sim_feeder)
    find_package(Python 3.10 REQUIRED COMPONENTS Interpreter)
endif()

if(TARGET sim_okx_feeder)
    add_test(NAME simulator_okx_feeder_replay
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sim_okx_feeder_test.py
            $<TARGET_FILE:sim_okx_feeder>)
    set_tests_properties(simulator_okx_feeder_replay PROPERTIES LABELS integration)
endif()

if(TARGET example_strategy)
    add_test(NAME simulator_example_strategy_replay
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/example_strategy_test.py
            $<TARGET_FILE:example_strategy>)
    set_tests_properties(simulator_example_strategy_replay PROPERTIES LABELS integration)
endif()

if(TARGET sim_feeder)
    add_test(NAME simulator_sim_feeder
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sim_feeder_test.py
            $<TARGET_FILE:sim_feeder>)
    set_tests_properties(simulator_sim_feeder PROPERTIES LABELS integration)
endif()

if(TARGET sim_feed_handler_app)
    add_test(NAME simulator_sim_feed_handler
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sim_feed_handler_test.py
            $<TARGET_FILE:sim_feed_handler_app>)
    set_tests_properties(simulator_sim_feed_handler PROPERTIES LABELS integration)
endif()

if(TARGET sync_sim_feeder)
    add_test(NAME simulator_sync_sim_feeder
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sync_sim_feeder_test.py
            $<TARGET_FILE:sync_sim_feeder>)
    set_tests_properties(simulator_sync_sim_feeder PROPERTIES LABELS integration TIMEOUT 10)
endif()
