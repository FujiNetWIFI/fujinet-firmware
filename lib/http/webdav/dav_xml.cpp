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

#include "dav_xml.h"

#include <expat.h>
#include <string.h>

#include <memory>
#include <type_traits>

namespace WebDav
{
    namespace
    {
        constexpr char NAMESPACE_END = '\n';
        constexpr const char *DAV_PROP = "DAV:\nprop";
        constexpr const char *DAV_LOCKINFO = "DAV:\nlockinfo";
        constexpr const char *DAV_OWNER = "DAV:\nowner";
        constexpr const char *DAV_SHARED = "DAV:\nshared";

        struct Reader
        {
            XML_Parser parser;
            RequestXml result;
            std::vector<std::string> open;

            bool isInOwner() const
            {
                return open.size() >= 2 && open[0] == DAV_LOCKINFO && open[1] == DAV_OWNER;
            }
        };

        // expat reports "namespace\nname"
        std::string elementName(const std::string &full, std::string &attributes)
        {
            size_t end = full.find(NAMESPACE_END);
            if (end == std::string::npos)
                return full;
            attributes = " xmlns:N=\"" + xmlEscape(full.substr(0, end)) + "\"";
            return "N:" + full.substr(end + 1);
        }

        void onStart(void *context, const XML_Char *name, const XML_Char **)
        {
            auto *reader = static_cast<Reader *>(context);
            std::string attributes;
            std::string element = elementName(name, attributes);
            if (reader->open.empty())
                reader->result.isLock = strcmp(name, DAV_LOCKINFO) == 0;
            else if (reader->isInOwner())
                reader->result.lockOwner += "<" + element + attributes + ">";
            else if (reader->open.back() == DAV_PROP)
                reader->result.properties.push_back("<" + element + attributes + "/>");
            else if (strcmp(name, DAV_SHARED) == 0)
                reader->result.isSharedLock = true;
            reader->open.push_back(name);
        }

        void onEnd(void *context, const XML_Char *name)
        {
            auto *reader = static_cast<Reader *>(context);
            reader->open.pop_back();
            std::string attributes;
            if (reader->isInOwner())
                reader->result.lockOwner += "</" + elementName(name, attributes) + ">";
        }

        void onText(void *context, const XML_Char *text, int length)
        {
            auto *reader = static_cast<Reader *>(context);
            if (reader->isInOwner())
                reader->result.lockOwner += xmlEscape(std::string(text, length));
        }

        // No client sends a DTD, and the entities in one could expand without end
        void onDoctype(void *context, const XML_Char *, const XML_Char *, const XML_Char *, int)
        {
            XML_StopParser(static_cast<Reader *>(context)->parser, XML_FALSE);
        }
    }

    std::optional<RequestXml> parseRequestXml(const std::string &body)
    {
        if (body.empty())
            return RequestXml{};

        std::unique_ptr<std::remove_pointer_t<XML_Parser>, decltype(&XML_ParserFree)> parser(
            XML_ParserCreateNS(nullptr, NAMESPACE_END), XML_ParserFree);
        if (!parser)
            return std::nullopt;

        Reader reader{parser.get(), {}, {}};
        XML_SetUserData(parser.get(), &reader);
        XML_SetElementHandler(parser.get(), onStart, onEnd);
        XML_SetCharacterDataHandler(parser.get(), onText);
        XML_SetStartDoctypeDeclHandler(parser.get(), onDoctype);
        if (XML_Parse(parser.get(), body.data(), static_cast<int>(body.size()), XML_TRUE)
            != XML_STATUS_OK)
            return std::nullopt;
        return std::move(reader.result);
    }

    std::string xmlEscape(const std::string &text)
    {
        std::string out;
        out.reserve(text.size());
        for (char chr : text)
        {
            switch (chr)
            {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += chr;
            }
        }
        return out;
    }
}
