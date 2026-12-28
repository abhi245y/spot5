// spot5: the account type out of the access point's product info (packet 0x50),
// an XML such as <products><product><type>premium</type>...
// (librespot core/src/session.rs reads the same).
#pragma once

#include <string>
#include <string_view>

namespace cspot {
// "premium", "free", ...; empty when it cannot be read.
inline std::string accountType(std::string_view xml) {
  const auto product = xml.find("<product>");
  const auto start =
      product == xml.npos ? xml.npos : xml.find("<type>", product);
  if (start == xml.npos)
    return {};
  const auto from = start + 6;
  const auto end = xml.find("</type>", from);
  if (end == xml.npos)
    return {};
  const std::string_view value = xml.substr(from, end - from);
  if (value.find_first_not_of("abcdefghijklmnopqrstuvwxyz_-") != value.npos)
    return {};
  return std::string(value);
}
}  // namespace cspot
