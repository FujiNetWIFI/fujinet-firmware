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

#ifndef AFP_PATH_H
#define AFP_PATH_H

#include <string>

struct AFPPath
{
    std::string volume; // first path component; empty when the URL names no volume
    std::string path;   // relative to the volume, "/" for its root; empty with no volume
};

// "/Volume/dir/file" -> {"Volume", "/dir/file"}
AFPPath afp_split_path(const std::string &url_path);

#endif /* AFP_PATH_H */
