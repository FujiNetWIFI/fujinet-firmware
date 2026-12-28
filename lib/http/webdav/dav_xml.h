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

#include <optional>
#include <string>
#include <vector>

namespace WebDav
{
    // What the server needs to know of a request's XML body.
    struct RequestXml
    {
        std::vector<std::string> properties; // each child of a <prop>, as an empty element
        bool isLock = false;                 // the root is <lockinfo>
        bool isSharedLock = false;
        std::string lockOwner;               // XML inside <owner>, valid on its own
    };

    // Nothing when the body isn't well-formed. No body at all is fine.
    std::optional<RequestXml> parseRequestXml(const std::string &body);

    std::string xmlEscape(const std::string &text);
}
