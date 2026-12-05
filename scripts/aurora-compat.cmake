# Include standard declarations before the compatibility SDK headers.
function(mh3_preinclude_standard_headers)
  if(TARGET fmt)
    target_compile_options(fmt PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdlib -include cfloat>")
  endif()
endfunction()

cmake_language(DEFER CALL mh3_preinclude_standard_headers)
