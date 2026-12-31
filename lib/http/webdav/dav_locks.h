// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2026 James Johnston
//
// Meatloaf is free software : you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Meatloaf is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Meatloaf. If not, see <http://www.gnu.org/licenses/>.

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "../../include/global_types.h"

// WebDAV's locks (RFC 4918 6 and 7) and its If header (10.4). Needs no ESP-IDF, host-tested by
// tests/WebDavUtilTests.cpp. Times are seconds on a clock that never goes back.

namespace WebDav
{
    // True for the folder itself too. FAT ignores case.
    bool isPathWithin(const std::string &path, const std::string &folder);

    struct Lock
    {
        std::string path;
        std::string token;
        std::string owner; // XML
        bool deep = false; // covers everything below path
        bool shared = false;
        int64_t expires = 0;

        bool covers(const std::string &other) const;
    };

    enum class LockResult
    {
        Granted,
        Conflict,
        TableFull,
    };

    using LockTokens = std::vector<std::string>;

    // Two tasks answer requests, so every call is safe from either
    class LockTable
    {
    public:
        // Every lock is a client that is writing, so more would be a client that leaks them
        static constexpr size_t MAX_LOCKS = 32;

        LockResult acquire(const Lock &wanted, int64_t now);

        // True when there is a live lock with this token that covers path
        bool holds(const std::string &token, const std::string &path, int64_t now);
        // Error when holds() would be false
        success_is_true refresh(const std::string &token, const std::string &path, int64_t now,
                                int64_t expires);
        std::vector<Lock> covering(const std::string &path, int64_t now);

        void release(const std::string &token);
        // For a path that no longer exists
        void releaseWithin(const std::string &path);

        // True when a lock on path, or on anything below it, has none of its tokens in held
        bool blocks(const std::string &path, const LockTokens &held, int64_t now);

    private:
        // The caller has _mutex
        void dropExpired(int64_t now);
        Lock *find(const std::string &token, const std::string &path, int64_t now);

        std::mutex _mutex;
        std::vector<Lock> _locks;
    };

    struct IfCondition
    {
        bool negated = false;
        bool isETag = false;
        std::string value; // token or ETag, without its quotes
    };

    // One parenthesised list: true when all its conditions are
    struct IfList
    {
        std::string resource; // URI, empty for the one of the request
        std::vector<IfCondition> conditions;
    };

    // Nothing when the header is malformed
    std::optional<std::vector<IfList>> parseIfHeader(const std::string &header);

    // Seconds to grant for a Timeout header
    uint32_t parseLockTimeout(const std::string &header);
}
