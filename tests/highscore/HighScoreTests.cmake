# High-score tests, each linked like the platform test target it sits beside.
# All carry the ctest label "highscore".
function(add_highscore_test name source base base_source)
  if(NOT TARGET ${base})
    return()
  endif()
  get_target_property(sources ${base} SOURCES)
  list(REMOVE_ITEM sources ${base_source})
  add_executable(${name} highscore/${source} ${sources})
  foreach(property COMPILE_DEFINITIONS COMPILE_OPTIONS INCLUDE_DIRECTORIES LINK_LIBRARIES)
    get_target_property(value ${base} ${property})
    if(value)
      set_property(TARGET ${name} PROPERTY ${property} "${value}")
    endif()
  endforeach()
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES LABELS highscore)
endfunction()

add_highscore_test(sio_highscore_tests SIOHighScoreTests.cpp
  sio_disk_tests SIODiskTests.cpp)
add_highscore_test(iwm_highscore_tests IWMHighScoreTests.cpp
  iwm_disk_tests IWMDiskTests.cpp)
add_highscore_test(mediatype2mg_highscore_tests MediaType2MGHighScoreTests.cpp
  mediatype2mg_tests MediaType2MGTests.cpp)
add_highscore_test(drivewire_highscore_tests DrivewireHighScoreTests.cpp
  drivewire_disk_tests DrivewireDiskTests.cpp)
