// This code uses code from the Meatloaf Project:
// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2020 James Johnston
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


#include "peoples_url_parser.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../../include/debug.h"
#include "utils.h"

#include "string_utils.h"

void PeoplesUrlParser::processHostPort(std::string hostPort) {
    auto byColon = mstr::split(hostPort,':',2);
    host = byColon[0];
    if(byColon.size()>1) {
        port = byColon[1];
    }
}

void PeoplesUrlParser::processAuthorityPath(std::string authorityPath) {
    //             /path
    // authority:80/path
    // authority:100
    // authority
    auto pos = authorityPath.find('/');
    if (pos == std::string::npos) {
        pos = authorityPath.find('?');
        if (pos == std::string::npos) {
            pos = authorityPath.find('#');
        }
    }

    processHostPort(authorityPath.substr(0, pos));
    if(pos != std::string::npos) {
        // keep the rest (incl. query) in path, it will be processed by processPath()
        path = authorityPath.substr(pos);
    }
}

void PeoplesUrlParser::processUserPass(std::string userPass) {
    // user:pass
    auto byColon = mstr::split(userPass,':',2);
    if(byColon.size()==1) {
        user = byColon[0];
    }
    else {
        user = byColon[0];
        password = byColon[1];
    }
}

void PeoplesUrlParser::processAuthority(std::string pastTheColon) {
    // //user:password@/path
    // //user:password@host:80/path
    // //          host:100
    // //          host:30/path            
    auto authorityPath = mstr::drop(pastTheColon, 2);
    // The last '@' before the path, or before a '?' or '#' after the first '@', ends the user name.
    auto firstAt = authorityPath.find('@');
    auto end = std::min(authorityPath.find('/'), authorityPath.find_first_of("?#", firstAt));
    auto at = authorityPath.rfind('@', end);

    if(at == std::string::npos) {
        // just address, port, path
        processAuthorityPath(authorityPath);
    }
    else {
        // user:password
        processUserPass(authorityPath.substr(0, at));
        // address, port, path
        processAuthorityPath(authorityPath.substr(at + 1));
    }
}

void PeoplesUrlParser::cleanPath() {
    if(path.size() == 0)
        return;

    // apc: keep trailing '/'
    // it's needed to list a directory on N:
    // while(mstr::endsWith(path,"/")) {
    //     path=mstr::dropLast(path, 1);
    // }
    path = util_get_canonical_path(path);
}

static int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// A malformed escape is kept as-is, and %00 too, so a path never holds a NUL.
std::string PeoplesUrlParser::percentDecode(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++)
    {
        if (s[i] == '%' && i + 2 < s.size())
        {
            int hi = hexValue(s[i + 1]), lo = hexValue(s[i + 2]);
            if (hi >= 0 && lo >= 0 && (hi | lo) != 0)
            {
                out += (char)(hi * 16 + lo);
                i += 2;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

std::string PeoplesUrlParser::getFilePath(bool decode) const
{
    std::string p = decode ? percentDecode(_filePath) : _filePath;
    if (!mstr::startsWith(p, "/"))
        p = "/" + p;
    return util_get_canonical_path(p);
}

void PeoplesUrlParser::processPath()
{
    if(path.size() == 0)
        return;

    // find path end
    auto pos = path.find('?');
    if (pos == std::string::npos) {
        pos = path.find('#');
    }

    if (pos != std::string::npos)
    {
        // ?query#fragment
        // ?query
        // #fragment
        auto queryParts = mstr::split(path.substr(pos), '?', 2);
        auto fragmentParts = mstr::split(*(--queryParts.end()), '#', 2);

        // query
        if(queryParts.size() > 1)
            query = fragmentParts[0];
        
        // fragment
        if(fragmentParts.size() > 1)
            fragment = fragmentParts[1];
    }

    // remove query and fragment part from path
    path = path.substr(0, pos);
    processName();
}

void PeoplesUrlParser::processName()
{
    // file name (without path), empty for directory
    auto pathParts = mstr::split(path, '/');
    if(pathParts.size() > 1)
        name = *(--pathParts.end());
    else
        name = path;

    // file extension
    auto nameParts = mstr::split(name, '.');
    if(nameParts.size() > 1)
        extension = *(--nameParts.end());

    // file base name
    if (extension.size() > 0)
        base_name = name.substr(0, name.size() - extension.size() - 1);
    else
        base_name = name;
}


std::string PeoplesUrlParser::pathToFile(void)
{
    if (name.size() > 0)
        return path.substr(0, path.size() - name.size());
    else
        return path;
}

std::string PeoplesUrlParser::root(void)
{
    // set root URL
    std::string root;
    if ( scheme.size() )
        root = scheme + ":";

    if ( host.size() )
        root += "//";

    if ( user.size() )
    {
        root += user;
        if ( password.size() )
            root += ':' + password;
        root += '@';
    }

    root += host;

    if ( port.size() )
        root += ':' + port;

    //Debug_printv("root[%s]", root.c_str());
    return root;
}

std::string PeoplesUrlParser::base(void)
{
    // set base URL
    //Debug_printv("base[%s]", (root() + "/" + path).c_str());
    if ( !mstr::startsWith(path, "/") )
        path = "/" + path;

    cleanPath();

    return root() + pathToFile() ;
}



uint16_t PeoplesUrlParser::getPort() {
    int value = util_stoi(port).value_or(0);
    return (value > 0 && value <= UINT16_MAX) ? value : 0;
}

std::string PeoplesUrlParser::queryParam(const std::string &key, const std::string &def) const {
    // Scan "key=value" pairs separated by '&'.
    std::string::size_type pos = 0;
    while (pos < query.length()) {
        std::string::size_type amp = query.find('&', pos);
        std::string pair = (amp == std::string::npos)
            ? query.substr(pos)
            : query.substr(pos, amp - pos);

        std::string::size_type eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == key)
            return pair.substr(eq + 1);

        if (amp == std::string::npos)
            break;
        pos = amp + 1;
    }
    return def;
}


void PeoplesUrlParser::resetURL(const std::string u) {

    if ( u.empty() )
        return;

    //Debug_printv("u[%s]", u.c_str());

    url = u;
    mRawUrl = u;

    //Debug_printv("Before [%s]", url.c_str());

    auto byColon = mstr::split(url, ':', 2);

    scheme = "";
    path = "";
    user = "";
    password = "";
    host = "";
    port = "";
    name = "";
    base_name = "";
    extension = "";
    query = "";
    fragment = "";

    std::string pastTheScheme;
    if(byColon.size()==1) {
        // no scheme
        pastTheScheme = byColon[0];
    }
    else {
        scheme = byColon[0];
        pastTheScheme = byColon[1];
    }

    if(pastTheScheme[0]=='/' && pastTheScheme[1]=='/') {
        // //user:pass@/path
        // //user:pass@authority:80/path
        // //authority:100
        // //authority:30/path            

        processAuthority(pastTheScheme);
    }
    else {
        // we have just a plain old path
        // /path
        // user@server
        // etc.
        path = pastTheScheme;
    }

    _filePath = path;
    processPath();

    // Clean things up before exiting
    cleanPath();
    rebuildUrl();

    //dump();

    return;        
}

std::string PeoplesUrlParser::rebuildUrl(void)
{
    // set full URL
    if ( !mstr::startsWith(path, "/") )
        path = "/" + path;

    cleanPath();

    url = root() + path;
    //Debug_printv("url[%s]", url.c_str());
    // url += name;
    // Debug_printv("url[%s]", url.c_str());
    if ( query.size() )
        url += '?' + query;
    if ( fragment.size() )
        url += '#' + fragment;

    return url;
}


// void dump() {
//     printf("scheme: %s\r\n", scheme.c_str());
//     printf("user pass: %s -- %s\r\n", user.c_str(), pass.c_str());
//     printf("host port: %s -- %s\r\n", host.c_str(), port.c_str());
//     printf("path: %s\r\n", path.c_str());
//     printf("name: %s\r\n", name.c_str());
//     printf("extension: %s\r\n", extension.c_str());
//     printf("root: %s\r\n", root().c_str());
//     printf("base: %s\r\n", base().c_str());
//     printf("pathToFile: %s\r\n", pathToFile().c_str());
// }

bool PeoplesUrlParser::isValidUrl()
{
#ifdef VERBOSE_HTTP
    dump();
#endif
    return !scheme.empty() && !(path.empty() && port.empty());
}
