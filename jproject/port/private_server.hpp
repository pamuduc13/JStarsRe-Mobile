// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <charconv>
#include <string_view>

namespace JStarsOnline {
inline bool IsPrivateIPv4(std::string_view address) {
    std::array<unsigned, 4> octets{};
    for (size_t i = 0; i < octets.size(); ++i) {
        const auto dot = address.find('.');
        const auto part = address.substr(0, dot);
        if (part.empty() || part.size() > 3 || (part.size() > 1 && part.front() == '0') ||
            ((dot == address.npos) != (i == octets.size() - 1))) {
            return false;
        }
        const auto end = part.data() + part.size();
        const auto result = std::from_chars(part.data(), end, octets[i]);
        if (result.ec != std::errc{} || result.ptr != end || octets[i] > 255) {
            return false;
        }
        if (dot != address.npos) {
            address.remove_prefix(dot + 1);
        }
    }
    return octets[0] == 10 ||
           (octets[0] == 172 && octets[1] >= 16 && octets[1] <= 31) ||
           (octets[0] == 192 && octets[1] == 168);
}
}
