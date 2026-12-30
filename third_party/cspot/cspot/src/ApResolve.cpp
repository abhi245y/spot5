#include "ApResolve.h"

#include <initializer_list>  // for initializer_list
#include <map>               // for operator!=, operator==
#include <memory>            // for allocator, unique_ptr
#include <string_view>       // for string_view
#include <vector>            // for vector

#include "ConstantParameters.h"  // for userAgent
#include "HTTPClient.h"          // for HTTPClient, HTTPClient::Response
#ifdef BELL_ONLY_CJSON
#include "cJSON.h"
#else
#include "nlohmann/json.hpp"      // for basic_json<>::object_t, basic_json
#include "nlohmann/json_fwd.hpp"  // for json
#endif

using namespace cspot;

ApResolve::ApResolve(std::string apOverride) {
  this->apOverride = apOverride;
}

std::vector<std::string> ApResolve::fetchApAddresses() {
  if (apOverride != "") {
    return {apOverride};
  }

  auto request = bell::HTTPClient::get(
      "https://apresolve.spotify.com/", {{"User-Agent", cspot::userAgent}});
  std::string_view responseStr = request->body();
  std::vector<std::string> addresses;

  // parse json with nlohmann
#ifdef BELL_ONLY_CJSON
  cJSON* json = cJSON_ParseWithLength(responseStr.data(), responseStr.size());
  cJSON* entry = nullptr;
  cJSON_ArrayForEach(entry, cJSON_GetObjectItem(json, "ap_list")) {
    addresses.push_back(entry->valuestring);
  }
  cJSON_Delete(json);
#else
  auto json = nlohmann::json::parse(responseStr);
  for (auto& entry : json["ap_list"]) {
    if (entry.is_string()) {
      addresses.push_back(entry.get<std::string>());
    }
  }
#endif
  return addresses;
}
