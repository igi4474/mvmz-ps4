# cmake -DDIR=<dir> -DPATCHES=<a.patch;b.patch> -P apply-patches.cmake
# Applies unified diffs (paths a/<file>, b/<file>) to the copies in DIR, in order.
find_program(PATCH_EXE patch REQUIRED)
foreach(p IN LISTS PATCHES)
  execute_process(COMMAND ${PATCH_EXE} -p1 -N -s -i ${p} WORKING_DIRECTORY ${DIR} RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "patch failed: ${p}")
  endif()
endforeach()
