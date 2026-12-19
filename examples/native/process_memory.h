#pragma once

#include <cstdint>
#include <optional>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <sys/resource.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <unistd.h>
#include <fstream>
#endif

namespace edgeflow::process_memory {

inline std::optional<std::uint64_t> resident_bytes() {
#if defined(__APPLE__)
  mach_task_basic_info_data_t info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  const kern_return_t result = task_info(
      mach_task_self(), MACH_TASK_BASIC_INFO,
      reinterpret_cast<task_info_t>(&info), &count);
  if (result != KERN_SUCCESS) {
    return std::nullopt;
  }
  return static_cast<std::uint64_t>(info.resident_size);
#elif defined(__linux__)
  std::ifstream statm("/proc/self/statm");
  std::uint64_t total_pages = 0;
  std::uint64_t resident_pages = 0;
  if (!(statm >> total_pages >> resident_pages)) {
    return std::nullopt;
  }
  (void)total_pages;
  const long page_size = sysconf(_SC_PAGESIZE);
  if (page_size <= 0 || resident_pages >
          UINT64_MAX / static_cast<std::uint64_t>(page_size)) {
    return std::nullopt;
  }
  return resident_pages * static_cast<std::uint64_t>(page_size);
#else
  return std::nullopt;
#endif
}

inline std::optional<std::uint64_t> peak_resident_bytes() {
#if defined(__APPLE__) || defined(__linux__)
  rusage usage{};
  if (getrusage(RUSAGE_SELF, &usage) != 0) {
    return std::nullopt;
  }
#if defined(__APPLE__)
  return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
  if (usage.ru_maxrss < 0 ||
      static_cast<std::uint64_t>(usage.ru_maxrss) > UINT64_MAX / 1024) {
    return std::nullopt;
  }
  return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
#endif
#else
  return std::nullopt;
#endif
}

} // namespace edgeflow::process_memory
