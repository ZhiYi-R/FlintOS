/**
 * @file Ports/hp39gii/runtime/atexit.cpp
 * @brief Minimal __dso_handle and no-op __cxa_atexit stub for bare-metal C++
 */


void * __dso_handle = nullptr;

// Bare-metal firmware never exits or unloads shared libraries.

extern "C" int __cxa_atexit(void (*dtor)(void *), void * object, void * handle) {
  return 0;
}
