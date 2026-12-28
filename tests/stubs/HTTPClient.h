// spot5 - Test stand-in for bell's HTTP client: each URL answers as the test
// scripts it. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace bell {
class HTTPClient {
 public:
  typedef std::pair<std::string, std::string> ValueHeader;
  typedef std::vector<ValueHeader> Headers;
  struct RangeHeader {
    static ValueHeader range(int from, int to) {
      return {"Range", std::to_string(from) + "-" + std::to_string(to)};
    }
    static ValueHeader last(int n) { return {"Range", "-" + std::to_string(n)}; }
  };
  // Bytes this request gets from `url`; throws when the address is down.
  static inline std::function<std::string(const std::string& url,
                                          const std::string& range)>
      serve;

  class Response {
   public:
    void get(const std::string& url, Headers headers = {}) {
      data.clear();
      data.str(serve(url, headers.at(0).second));
      length = data.str().size();
    }
    int statusCode() const { return 206; }
    size_t contentLength() const { return length; }
    size_t totalLength() const { return 1 << 20; }
    std::istream& stream() { return data; }

   private:
    std::istringstream data;
    size_t length = 0;
  };

  static std::unique_ptr<Response> get(const std::string& url,
                                       Headers headers = {}) {
    auto response = std::make_unique<Response>();
    response->get(url, headers);
    return response;
  }
};
}  // namespace bell
