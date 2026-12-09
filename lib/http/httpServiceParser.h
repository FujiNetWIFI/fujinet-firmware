/* FujiNet web server helper class

Broke out parsing functions to make things easier to read.

If a file has an extention pre-determined to support parsing (see/update
    fnHttpServiceParser::is_parsable() for a the list) then the
    following happens:

    * Anything with the pattern <%PARSE_TAG%> is replaced with an
    * appropriate value as determined by the 
    *       string substitute_tag(const string &tag)
    * function.
    * 
See const fnHttpServiceParser::substitute_tag() for
currently supported tags.

*/
#ifndef HTTPSERVICEPARSER_H
#define HTTPSERVICEPARSER_H

#include <string>

#ifdef ESP_PLATFORM
#include <cstdio>
#include <functional>
#include <string_view>
#include "esp_err.h"
#endif

class fnHttpServiceParser
{
    static std::string format_uptime();
    static long uptime_seconds();
    static const std::string substitute_tag(const std::string &tag);
public:
    static std::string parse_contents(const std::string &contents);
#ifdef ESP_PLATFORM
    static esp_err_t stream_file(FILE *file, const std::function<esp_err_t(std::string_view)> &emit);
#endif
    static bool is_parsable(const char *extension);
#ifdef BUILD_MAC
    // FN_MAC_SLOTS, also served as /mac/slots
    static std::string mac_slots_json();
#endif
};

#endif // HTTPSERVICEPARSER_H
