# Phase 1 feasibility spike programs.
add_library(spike_jsbench STATIC jsbench.c)
target_include_directories(spike_jsbench PUBLIC ${CMAKE_SOURCE_DIR})
target_link_libraries(spike_jsbench PUBLIC mvmz_host)
target_compile_options(spike_jsbench PRIVATE -Wall -Wextra -Wno-unused-parameter)

if(NOT PS4)
  add_executable(jsbench jsbench.c)
  target_include_directories(jsbench PRIVATE ${CMAKE_SOURCE_DIR})
  target_link_libraries(jsbench PRIVATE mvmz_host m)
endif()

add_library(spike_headless STATIC headless.c)
target_include_directories(spike_headless PUBLIC ${CMAKE_SOURCE_DIR})
target_link_libraries(spike_headless PUBLIC mvmz_host)
target_compile_options(spike_headless PRIVATE -Wall -Wextra -Wno-unused-parameter)

if(NOT PS4)
  add_executable(headless headless.c)
  target_include_directories(headless PRIVATE ${CMAKE_SOURCE_DIR})
  target_link_libraries(headless PRIVATE mvmz_host m)
  target_compile_options(headless PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

if(NOT PS4)
  add_executable(jsrun jsrun.c)
  target_include_directories(jsrun PRIVATE ${CMAKE_SOURCE_DIR})
  target_link_libraries(jsrun PRIVATE mvmz_host m)
endif()
