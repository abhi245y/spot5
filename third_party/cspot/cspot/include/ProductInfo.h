// spot5: the account type and plan capabilities out of the access point's
// product info (packet 0x50), an XML such as
// <products><product><type>premium</type>...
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

// spot5: keep lookups within the first complete product.
inline std::string_view productTag(std::string_view xml, std::string_view open,
                                   std::string_view close) {
  const auto product = xml.find("<product>");
  if (product == xml.npos)
    return {};
  const auto productEnd = xml.find("</product>", product);
  if (productEnd == xml.npos)
    return {};
  const std::string_view scope = xml.substr(product, productEnd - product);
  const auto start = scope.find(open);
  if (start == scope.npos)
    return {};
  const auto from = start + open.size();
  const auto end = scope.find(close, from);
  if (end == scope.npos)
    return {};
  return scope.substr(from, end - from);
}

inline std::string productCatalogue(std::string_view xml) {
  return std::string(productTag(xml, "<catalogue>", "</catalogue>"));
}

// true when the product info indicates a lossless-capable plan
// (<audio-quality> is 2 or more, or
// <multiuserplan-member-type>PLATINUM_MEMBER</multiuserplan-member-type> is
// present); false when neither or when the XML is missing/truncated.
inline bool losslessCapable(std::string_view xml) {
  const std::string_view quality =
      productTag(xml, "<audio-quality>", "</audio-quality>");
  if (!quality.empty() &&
      quality.find_first_not_of("0123456789") == quality.npos) {
    int level = 0;
    for (char c : quality) {
      if (level < 100)
        level = level * 10 + (c - '0');
    }
    if (level >= 2)
      return true;
  }

  const std::string_view memberType = productTag(
      xml, "<multiuserplan-member-type>", "</multiuserplan-member-type>");
  return memberType == "PLATINUM_MEMBER";
}
}  // namespace cspot
