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

#include "dav_locks.h"

#include <strings.h>

#include <algorithm>
#include <charconv>
#include <string_view>

namespace WebDav
{
    bool isPathWithin(const std::string &path, const std::string &folder)
    {
        size_t length = folder.size();
        return length > 0 && path.size() >= length
            && strncasecmp(path.c_str(), folder.c_str(), length) == 0
            && (path.size() == length || path[length] == '/' || folder.back() == '/');
    }

    bool Lock::covers(const std::string &other) const
    {
        return isPathWithin(other, path) && (deep || other.size() == path.size());
    }

    void LockTable::dropExpired(int64_t now)
    {
        std::erase_if(_locks, [now](const Lock &lock) { return lock.expires <= now; });
    }

    LockResult LockTable::acquire(const Lock &wanted, int64_t now)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        dropExpired(now);
        for (const Lock &lock : _locks)
        {
            bool overlaps = lock.covers(wanted.path) || wanted.covers(lock.path);
            if (overlaps && !(lock.shared && wanted.shared))
                return LockResult::Conflict;
        }
        if (_locks.size() >= MAX_LOCKS)
            return LockResult::TableFull;
        _locks.push_back(wanted);
        return LockResult::Granted;
    }

    Lock *LockTable::find(const std::string &token, const std::string &path, int64_t now)
    {
        dropExpired(now);
        for (Lock &lock : _locks)
            if (lock.token == token && lock.covers(path))
                return &lock;
        return nullptr;
    }

    bool LockTable::holds(const std::string &token, const std::string &path, int64_t now)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        return find(token, path, now) != nullptr;
    }

    success_is_true LockTable::refresh(const std::string &token, const std::string &path,
                                       int64_t now, int64_t expires)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        Lock *lock = find(token, path, now);
        if (!lock)
            RETURN_ERROR_AS_FALSE();
        lock->expires = expires;
        RETURN_SUCCESS_AS_TRUE();
    }

    std::vector<Lock> LockTable::covering(const std::string &path, int64_t now)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        dropExpired(now);
        std::vector<Lock> found;
        for (const Lock &lock : _locks)
            if (lock.covers(path))
                found.push_back(lock);
        return found;
    }

    void LockTable::release(const std::string &token)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        std::erase_if(_locks, [&token](const Lock &lock) { return lock.token == token; });
    }

    void LockTable::releaseWithin(const std::string &path)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        std::erase_if(_locks,
                      [&path](const Lock &lock) { return isPathWithin(lock.path, path); });
    }

    bool LockTable::blocks(const std::string &path, const LockTokens &held, int64_t now)
    {
        std::lock_guard<std::mutex> guard(_mutex);
        dropExpired(now);
        // Several locks on one path are all shared, and any one of their holders may write
        auto isRefused = [&](const std::string &target)
        {
            bool isCovered = false;
            for (const Lock &lock : _locks)
            {
                if (!lock.covers(target))
                    continue;
                if (std::find(held.begin(), held.end(), lock.token) != held.end())
                    return false;
                isCovered = true;
            }
            return isCovered;
        };

        if (isRefused(path))
            return true;
        return std::any_of(_locks.begin(), _locks.end(), [&](const Lock &lock)
                           { return isPathWithin(lock.path, path) && isRefused(lock.path); });
    }

    namespace
    {
        void skipSpace(std::string_view &text)
        {
            text.remove_prefix(std::min(text.find_first_not_of(" \t"), text.size()));
        }

        // Takes "<value>" or "[value]" off the front of text
        std::optional<std::string> takeEnclosed(std::string_view &text, char closing)
        {
            size_t end = text.find(closing);
            if (end == std::string_view::npos)
                return std::nullopt;
            std::string value(text.substr(1, end - 1));
            text.remove_prefix(end + 1);
            return value;
        }

        std::string withoutQuotes(std::string etag)
        {
            if (etag.starts_with("W/"))
                etag.erase(0, 2);
            std::erase(etag, '"');
            return etag;
        }

        // Takes the conditions up to and including the ")"
        success_is_true takeConditions(std::string_view &text,
                                       std::vector<IfCondition> &conditions)
        {
            constexpr std::string_view NOT = "Not";
            for (;;)
            {
                skipSpace(text);
                if (text.starts_with(')'))
                {
                    text.remove_prefix(1);
                    RETURN_SUCCESS_IF(!conditions.empty());
                }

                bool isNegated = text.starts_with(NOT);
                if (isNegated)
                {
                    text.remove_prefix(NOT.size());
                    skipSpace(text);
                }

                bool isETag = text.starts_with('[');
                if (!isETag && !text.starts_with('<'))
                    RETURN_ERROR_AS_FALSE();
                auto value = takeEnclosed(text, isETag ? ']' : '>');
                if (!value)
                    RETURN_ERROR_AS_FALSE();
                if (isETag)
                    value = withoutQuotes(*value);
                conditions.push_back({isNegated, isETag, *value});
            }
        }
    }

    std::optional<std::vector<IfList>> parseIfHeader(const std::string &header)
    {
        std::vector<IfList> lists;
        std::string resource;
        std::string_view text = header;
        for (skipSpace(text); !text.empty(); skipSpace(text))
        {
            if (text.starts_with('<'))
            {
                auto tag = takeEnclosed(text, '>');
                if (!tag)
                    return std::nullopt;
                resource = *tag;
                continue;
            }

            IfList list{resource, {}};
            if (!text.starts_with('('))
                return std::nullopt;
            text.remove_prefix(1);
            if (takeConditions(text, list.conditions).is_error())
                return std::nullopt;
            lists.push_back(std::move(list));
        }
        if (lists.empty())
            return std::nullopt;
        return lists;
    }

    uint32_t parseLockTimeout(const std::string &header)
    {
        // A client that goes away leaves its lock behind, so none lasts long without a refresh
        constexpr uint32_t DEFAULT_SECONDS = 600;
        constexpr uint32_t MAX_SECONDS = 3600;
        constexpr std::string_view UNIT = "Second-";

        size_t start = header.find(UNIT);
        if (start == std::string::npos)
            return DEFAULT_SECONDS;
        uint32_t seconds = 0;
        const char *digits = header.data() + start + UNIT.size();
        auto parsed = std::from_chars(digits, header.data() + header.size(), seconds);
        if (parsed.ec == std::errc::result_out_of_range)
            return MAX_SECONDS;
        if (parsed.ec != std::errc() || seconds == 0)
            return DEFAULT_SECONDS;
        return std::min(seconds, MAX_SECONDS);
    }
}
