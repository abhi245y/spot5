// spot5 - Test stand-in for bell's HTTP client: each URL answers as the test
// scripts it. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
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
  struct StubReply {
    int status = 200;
    std::string body;
    size_t totalLen = 0;
    Headers headers;
  };
  // Legacy byte-range handler (used by playback_test.cpp).
  static inline std::function<std::string(const std::string& url,
                                          const std::string& range)>
      serve;
  // General HTTP handler (when set, overrides `serve` for both GET and POST).
  static inline std::function<StubReply(const std::string& method,
                                        const std::string& url,
                                        const Headers& headers,
                                        const std::vector<uint8_t>& body)>
      handler;

  // The time limit the last post() came with.
  static inline std::chrono::steady_clock::time_point lastPostDeadline{};

  class Response {
   public:
    void get(const std::string& url, Headers headers = {}) {
      if (handler) {
        apply(handler("GET", url, headers, {}));
        return;
      }
      status = 206;
      raw = serve(url, headers.empty() ? std::string() : headers.at(0).second);
      data.clear();
      data.str(raw);
      length = raw.size();
      total = 1 << 20;
      respHeaders.clear();
    }
    void post(const std::string& url, Headers headers = {},
              const std::vector<uint8_t>& body = {}) {
      if (!handler) {
        throw std::runtime_error("HTTPClient::handler not set for POST");
      }
      apply(handler("POST", url, headers, body));
    }
    int statusCode() const { return status; }
    size_t contentLength() const { return length; }
    size_t totalLength() const { return total; }
    std::istream& stream() { return data; }
    std::string_view body() const { return raw; }
    std::vector<uint8_t> bytes() const {
      return std::vector<uint8_t>(raw.begin(), raw.end());
    }
    std::string_view header(const std::string& name) const {
      for (const auto& kv : respHeaders) {
        if (kv.first.size() != name.size()) continue;
        bool match = true;
        for (size_t i = 0; i < name.size(); ++i) {
          if (std::tolower(static_cast<unsigned char>(kv.first[i])) !=
              std::tolower(static_cast<unsigned char>(name[i]))) {
            match = false;
            break;
          }
        }
        if (match) return kv.second;
      }
      return {};
    }

   private:
    void apply(StubReply reply) {
      status = reply.status;
      raw = std::move(reply.body);
      data.clear();
      data.str(raw);
      length = raw.size();
      total = reply.totalLen ? reply.totalLen : raw.size();
      respHeaders = std::move(reply.headers);
    }

    int status = 206;
    std::string raw;
    std::istringstream data;
    size_t length = 0;
    size_t total = 1 << 20;
    Headers respHeaders;
  };

  static std::unique_ptr<Response> get(const std::string& url,
                                       Headers headers = {}) {
    auto response = std::make_unique<Response>();
    response->get(url, headers);
    return response;
  }

  static std::unique_ptr<Response> post(const std::string& url,
                                        Headers headers = {},
                                        const std::vector<uint8_t>& body = {},
                                        std::chrono::steady_clock::time_point deadline =
                                            std::chrono::steady_clock::time_point::max()) {
    lastPostDeadline = deadline;
    auto response = std::make_unique<Response>();
    response->post(url, headers, body);
    return response;
  }
};
}  // namespace bell
