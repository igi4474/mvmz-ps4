# cmake -DDIR=<dir> -DPATCH_DIR=<dir with *.patch> -P apply-patches.cmake
# Applies the unified diffs (paths a/<file>, b/<file>) in name order to the copies in DIR.
find_program(PATCH_EXE patch REQUIRED)
file(GLOB PATCHES ${PATCH_DIR}/*.patch)
list(SORT PATCHES)
foreach(p IN LISTS PATCHES)
  execute_process(COMMAND ${PATCH_EXE} -p1 -N -s -i ${p} WORKING_DIRECTORY ${DIR} RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "patch failed: ${p}")
  endif()
endforeach()
