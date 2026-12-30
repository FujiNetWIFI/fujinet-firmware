#include "util_uuid.h"

#include "fnSystem.h"

std::string util_uuid()
{
    static const char hex[] = "0123456789abcdef";
    std::string uuid(36, '-');

    for (size_t pos = 0; pos < uuid.size(); pos++)
    {
        switch (pos)
        {
        case 8:
        case 13:
        case 18:
        case 23:
            break;

        case 14:
            /* UUID version 4 */
            uuid[pos] = '4';
            break;

        case 19:
            /* UUID variant: 8, 9, a, or b */
            uuid[pos] = hex[(fnSystem.random() & 0x3) | 0x8];
            break;

        default:
            uuid[pos] = hex[fnSystem.random() & 0xF];
            break;
        }
    }
    return uuid;
}
