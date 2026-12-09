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
