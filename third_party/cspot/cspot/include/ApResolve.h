#pragma once

#include <string>  // for string
#include <vector>  // for vector
#ifdef BELL_ONLY_CJSON
#include "cJSON.h"
#else
#endif

namespace cspot {
class ApResolve {
 public:
  ApResolve(std::string apOverride);

  /**
   * @brief Asks spotify for its access points, the preferred one first
   * @returns Addresses in form of url:port
   */
  std::vector<std::string> fetchApAddresses();

 private:
  std::string apOverride;
};
}  // namespace cspot
