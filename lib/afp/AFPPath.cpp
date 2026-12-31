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

#include "AFPPath.h"

AFPPath afp_split_path(const std::string &url_path)
{
    AFPPath out;

    size_t start = url_path.find_first_not_of('/');
    if (start == std::string::npos)
        return out;

    size_t slash = url_path.find('/', start);
    if (slash == std::string::npos)
    {
        out.volume = url_path.substr(start);
        out.path = "/";
        return out;
    }

    out.volume = url_path.substr(start, slash - start);
    out.path = url_path.substr(slash);
    while (out.path.size() > 1 && out.path.back() == '/')
        out.path.pop_back();
    return out;
}
