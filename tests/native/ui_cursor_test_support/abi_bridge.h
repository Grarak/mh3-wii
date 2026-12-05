#pragma once

// Minimal ABI stub for standalone native graphics tests that compile
// native_display_utilities.cpp without the full translated runtime.
struct CpuContext {};

#ifndef REGISTER_NATIVE_FUNCTION_AS
#define REGISTER_NATIVE_FUNCTION_AS(addr, fn, name)
#endif
