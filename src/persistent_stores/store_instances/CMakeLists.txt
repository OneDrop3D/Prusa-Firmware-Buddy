target_include_directories(firmware PRIVATE .)

add_subdirectory(config_store)

target_precompile_headers(
  firmware PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/include/common/one_turn_find_if.hpp>
                   $<$<COMPILE_LANGUAGE:CXX>:config_store/store_instance.hpp>
  )
