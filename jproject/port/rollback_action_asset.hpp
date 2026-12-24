// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>

namespace JStarsRollback {

// Tables published by the native LFAO loader at 0x89090. The owner must keep
// the authored data immutable and pin its lifetime while using this view.
class ActionAsset {
public:
    enum Table : size_t { Groups, Edges, Redirects, RedirectKeys, Commands, Animations,
                          Events, EventKeys, Parameters, Conditions, ConditionKeys };

    static constexpr std::array<size_t, 11> Widths{8, 8, 8, 4, 8, 60, 12, 4, 32, 12, 16};

    template<class T> static T Read(std::span<const uint8_t> bytes, size_t offset) noexcept {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    ActionAsset() = default;
    explicit ActionAsset(std::span<const uint8_t> bytes) {
        if (bytes.size() < 4 || Read<uint32_t>(bytes, 0) != 0x4f41464c)
            throw std::invalid_argument("authored action format");
        size_t offset = 4;
        for (size_t table = 0; table < tables_.size(); ++table) {
            if (bytes.size() - offset < 4) throw std::invalid_argument("authored action table header");
            const auto count = Read<uint32_t>(bytes, offset);
            offset += 4;
            if (count > UINT32_MAX / 2 || count > (bytes.size() - offset) / Widths[table])
                throw std::invalid_argument("authored action table extent");
            const auto size = count * Widths[table];
            tables_[table] = bytes.subspan(offset, size);
            offset += size;
        }
        extent_ = offset;
    }

    size_t Extent() const noexcept { return extent_; }
    size_t Count(Table table) const noexcept { return tables_[table].size() / Widths[table]; }
    std::span<const uint8_t> Data(Table table) const noexcept { return tables_[table]; }
    std::span<const uint8_t> Record(Table table, size_t index) const noexcept {
        if (index >= Count(table)) return {};
        return Data(table).subspan(index * Widths[table], Widths[table]);
    }

    bool Matches(std::span<const uint8_t> view) const noexcept {
        if (view.size() < 0xc0) return false;
        for (size_t table = 0; table < tables_.size(); ++table) {
            const auto type = static_cast<Table>(table);
            const auto bytes = Data(type);
            if (Read<const void*>(view, 0x10 + table * 0x10) != (bytes.empty() ? nullptr : bytes.data()) ||
                Read<uint32_t>(view, 0x18 + table * 0x10) != Count(type) * 2) return false;
        }
        return true;
    }

    // The native parser publishes these table pointers and doubled counts.
    // All extents have already been checked against the owned bank bytes.
    void RestoreView(std::span<uint8_t> view) const noexcept {
        for (size_t table = 0; table < tables_.size(); ++table) {
            const auto type = static_cast<Table>(table);
            const auto bytes = Data(type);
            const auto* pointer = bytes.empty() ? nullptr : bytes.data();
            const auto count = static_cast<uint32_t>(Count(type) * 2);
            std::memcpy(view.data() + 0x10 + table * 0x10, &pointer, sizeof(pointer));
            std::memcpy(view.data() + 0x18 + table * 0x10, &count, sizeof(count));
        }
    }

private:
    size_t extent_{};
    std::array<std::span<const uint8_t>, Widths.size()> tables_{};
};

}
