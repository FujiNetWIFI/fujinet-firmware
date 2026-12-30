/**
 * fnFTP implementation
 */

#include "fnFTP.h"

#include <cstdio>
#include <string.h>
#include <strings.h>

#include "../../include/debug.h"

#include "fnSystem.h"
#include "Protocol.h"
#include "peoples_url_parser.h"

/*
ftpparse(&fp,buf,len) tries to parse one line of LIST output.

The line is an array of len characters stored in buf.
It should not include the terminating CR LF; so buf[len] is typically CR.

If ftpparse() can't find a filename, it returns 0.

If ftpparse() can find a filename, it fills in fp and returns 1.
fp is a struct ftpparse, defined below.
The name is an array of fp.namelen characters stored in fp.name;
fp.name points somewhere within buf.
*/

struct ftpparse
{
    char *name; /* not necessarily 0-terminated */
    int namelen;
    int flagtrycwd;  /* 0 if cwd is definitely pointless, 1 otherwise */
    int flagtryretr; /* 0 if retr is definitely pointless, 1 otherwise */
    int sizetype;
    long size; /* number of octets */
    int mtimetype;
    time_t mtime; /* modification time */
    int idtype;
    char *id; /* not necessarily 0-terminated */
    int idlen;
};

#define FTPPARSE_SIZE_UNKNOWN 0
#define FTPPARSE_SIZE_BINARY 1 /* size is the number of octets in TYPE I */
#define FTPPARSE_SIZE_ASCII 2  /* size is the number of octets in TYPE A */

#define FTPPARSE_MTIME_UNKNOWN 0
#define FTPPARSE_MTIME_LOCAL 1        /* time is correct */
#define FTPPARSE_MTIME_REMOTEMINUTE 2 /* time zone and secs are unknown */
#define FTPPARSE_MTIME_REMOTEDAY 3    /* time zone and time of day are unknown */
/*
When a time zone is unknown, it is assumed to be GMT. You may want
to use localtime() for LOCAL times, along with an indication that the
time is correct in the local time zone, and gmtime() for REMOTE* times.
*/

#define FTPPARSE_ID_UNKNOWN 0
#define FTPPARSE_ID_FULL 1 /* unique identifier for files on this FTP server */

/* ftpparse.c, ftpparse.h: library for parsing FTP LIST responses
20001223
D. J. Bernstein, djb@cr.yp.to
http://cr.yp.to/ftpparse.html

Commercial use is fine, if you let me know what programs you're using this in.

Currently covered formats:
EPLF.
UNIX ls, with or without gid.
Microsoft FTP Service.
Windows NT FTP Server.
VMS.
WFTPD.
NetPresenz (Mac).
NetWare.
MSDOS.

Definitely not covered:
Long VMS filenames, with information split across two lines.
NCSA Telnet FTP server. Has LIST = NLST (and bad NLST for directories).
*/

#include <time.h>

static long totai(long year, long month, long mday)
{
    long result;
    if (month >= 2)
        month -= 2;
    else
    {
        month += 10;
        --year;
    }
    result = (mday - 1) * 10 + 5 + 306 * month;
    result /= 10;
    if (result == 365)
    {
        year -= 3;
        result = 1460;
    }
    else
        result += 365 * (year % 4);
    year /= 4;
    result += 1461 * (year % 25);
    year /= 25;
    if (result == 36524)
    {
        year -= 3;
        result = 146096;
    }
    else
    {
        result += 36524 * (year % 4);
    }
    year /= 4;
    result += 146097 * (year - 5);
    result += 11017;
    return result * 86400;
}

static int flagneedbase = 1;
static time_t base; /* time() value on this OS at the beginning of 1970 TAI */
static long now;    /* current time */
static int flagneedcurrentyear = 1;
static long currentyear; /* approximation to current year */

static void initbase(void)
{
    struct tm *t;
    if (!flagneedbase)
        return;

    base = 0;
    t = gmtime(&base);
    base = -(totai(t->tm_year + 1900, t->tm_mon, t->tm_mday) + t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec);
    /* assumes the right time_t, counting seconds. */
    /* base may be slightly off if time_t counts non-leap seconds. */
    flagneedbase = 0;
}

static void initnow(void)
{
    long day;
    long year;

    initbase();
    now = time((time_t *)0) - base;

    if (flagneedcurrentyear)
    {
        day = now / 86400;
        if ((now % 86400) < 0)
            --day;
        day -= 11017;
        year = 5 + day / 146097;
        day = day % 146097;
        if (day < 0)
        {
            day += 146097;
            --year;
        }
        year *= 4;
        if (day == 146096)
        {
            year += 3;
            day = 36524;
        }
        else
        {
            year += day / 36524;
            day %= 36524;
        }
        year *= 25;
        year += day / 1461;
        day %= 1461;
        year *= 4;
        if (day == 1460)
        {
            year += 3;
            day = 365;
        }
        else
        {
            year += day / 365;
            day %= 365;
        }
        day *= 10;
        if ((day + 5) / 306 >= 10)
            ++year;
        currentyear = year;
        flagneedcurrentyear = 0;
    }
}

/* UNIX ls does not show the year for dates in the last six months. */
/* So we have to guess the year. */
/* Apparently NetWare uses ``twelve months'' instead of ``six months''; ugh. */
/* Some versions of ls also fail to show the year for future dates. */
static long guesstai(long month, long mday)
{
    long year;
    long t;

    initnow();

    for (year = currentyear - 1; year < currentyear + 100; ++year)
    {
        t = totai(year, month, mday);
        if (now - t < 350 * 86400)
            return t;
    }
    return -1;
}

static int check(char *buf, const char *monthname)
{
    if ((buf[0] != monthname[0]) && (buf[0] != monthname[0] - 32))
        return 0;
    if ((buf[1] != monthname[1]) && (buf[1] != monthname[1] - 32))
        return 0;
    if ((buf[2] != monthname[2]) && (buf[2] != monthname[2] - 32))
        return 0;
    return 1;
}

static const char *months[12] = {
    "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};

static int getmonth(char *buf, int len)
{
    int i;
    if (len == 3)
        for (i = 0; i < 12; ++i)
            if (check(buf, months[i]))
                return i;
    return -1;
}

static long getlong(char *buf, int len)
{
    long u = 0;
    while (len-- > 0)
        u = u * 10 + (*buf++ - '0');
    return u;
}

int ftpparse(struct ftpparse *fp, char *buf, int len)
{
    int i = 0;
    int j = 0;
    int state = 0;
    long size = 0;
    long year = 0;
    long month = 0;
    long mday = 0;
    long hour = 0;
    long minute = 0;

    fp->name = 0;
    fp->namelen = 0;
    fp->flagtrycwd = 0;
    fp->flagtryretr = 0;
    fp->sizetype = FTPPARSE_SIZE_UNKNOWN;
    fp->size = 0;
    fp->mtimetype = FTPPARSE_MTIME_UNKNOWN;
    fp->mtime = 0;
    fp->idtype = FTPPARSE_ID_UNKNOWN;
    fp->id = 0;
    fp->idlen = 0;

    if (len < 2) /* an empty name in EPLF, with no info, could be 2 chars */
        return 0;

    switch (*buf)
    {
    /* see http://pobox.com/~djb/proto/eplf.txt */
    /* "+i8388621.29609,m824255902,/,\tdev" */
    /* "+i8388621.44468,m839956783,r,s10376,\tRFCEPLF" */
    case '+':
        i = 1;
        for (j = 1; j < len; ++j)
        {
            if (buf[j] == 9)
            {
                fp->name = buf + j + 1;
                fp->namelen = len - j - 1;
                return 1;
            }
            if (buf[j] == ',')
            {
                switch (buf[i])
                {
                case '/':
                    fp->flagtrycwd = 1;
                    break;
                case 'r':
                    fp->flagtryretr = 1;
                    break;
                case 's':
                    fp->sizetype = FTPPARSE_SIZE_BINARY;
                    fp->size = getlong(buf + i + 1, j - i - 1);
                    break;
                case 'm':
                    fp->mtimetype = FTPPARSE_MTIME_LOCAL;
                    initbase();
                    fp->mtime = base + getlong(buf + i + 1, j - i - 1);
                    break;
                case 'i':
                    fp->idtype = FTPPARSE_ID_FULL;
                    fp->id = buf + i + 1;
                    fp->idlen = j - i - 1;
                }
                i = j + 1;
            }
        }
        return 0;

    /* UNIX-style listing, without inum and without blocks */
    /* "-rw-r--r--   1 root     other        531 Jan 29 03:26 README" */
    /* "dr-xr-xr-x   2 root     other        512 Apr  8  1994 etc" */
    /* "dr-xr-xr-x   2 root     512 Apr  8  1994 etc" */
    /* "lrwxrwxrwx   1 root     other          7 Jan 25 00:17 bin -> usr/bin" */
    /* Also produced by Microsoft's FTP servers for Windows: */
    /* "----------   1 owner    group         1803128 Jul 10 10:18 ls-lR.Z" */
    /* "d---------   1 owner    group               0 May  9 19:45 Softlib" */
    /* Also WFTPD for MSDOS: */
    /* "-rwxrwxrwx   1 noone    nogroup      322 Aug 19  1996 message.ftp" */
    /* Also NetWare: */
    /* "d [R----F--] supervisor            512       Jan 16 18:53    login" */
    /* "- [R----F--] rhesus             214059       Oct 20 15:27    cx.exe" */
    /* Also NetPresenz for the Mac: */
    /* "-------r--         326  1391972  1392298 Nov 22  1995 MegaPhone.sit" */
    /* "drwxrwxr-x               folder        2 May 10  1996 network" */
    case 'b':
    case 'c':
    case 'd':
    case 'l':
    case 'p':
    case 's':
    case '-':

        if (*buf == 'd')
            fp->flagtrycwd = 1;
        if (*buf == '-')
            fp->flagtryretr = 1;
        if (*buf == 'l')
            fp->flagtrycwd = fp->flagtryretr = 1;

        state = 1;
        i = 0;
        for (j = 1; j < len; ++j)
            if ((buf[j] == ' ') && (buf[j - 1] != ' '))
            {
                switch (state)
                {
                case 1: /* skipping perm */
                    state = 2;
                    break;
                case 2: /* skipping nlink */
                    state = 3;
                    if ((j - i == 6) && (buf[i] == 'f')) /* for NetPresenz */
                        state = 4;
                    break;
                case 3: /* skipping uid */
                    state = 4;
                    break;
                case 4: /* getting tentative size */
                    size = getlong(buf + i, j - i);
                    state = 5;
                    break;
                case 5: /* searching for month, otherwise getting tentative size */
                    month = getmonth(buf + i, j - i);
                    if (month >= 0)
                        state = 6;
                    else
                        size = getlong(buf + i, j - i);
                    break;
                case 6: /* have size and month */
                    mday = getlong(buf + i, j - i);
                    state = 7;
                    break;
                case 7: /* have size, month, mday */
                    if ((j - i == 4) && (buf[i + 1] == ':'))
                    {
                        hour = getlong(buf + i, 1);
                        minute = getlong(buf + i + 2, 2);
                        fp->mtimetype = FTPPARSE_MTIME_REMOTEMINUTE;
                        initbase();
                        fp->mtime = base + guesstai(month, mday) + hour * 3600 + minute * 60;
                    }
                    else if ((j - i == 5) && (buf[i + 2] == ':'))
                    {
                        hour = getlong(buf + i, 2);
                        minute = getlong(buf + i + 3, 2);
                        fp->mtimetype = FTPPARSE_MTIME_REMOTEMINUTE;
                        initbase();
                        fp->mtime = base + guesstai(month, mday) + hour * 3600 + minute * 60;
                    }
                    else if (j - i >= 4)
                    {
                        year = getlong(buf + i, j - i);
                        fp->mtimetype = FTPPARSE_MTIME_REMOTEDAY;
                        initbase();
                        fp->mtime = base + totai(year, month, mday);
                    }
                    else
                        return 0;
                    fp->name = buf + j + 1;
                    fp->namelen = len - j - 1;
                    state = 8;
                    break;
                case 8: /* twiddling thumbs */
                    break;
                }
                i = j + 1;
                while ((i < len) && (buf[i] == ' '))
                    ++i;
            }

        if (state != 8)
            return 0;

        fp->size = size;
        fp->sizetype = FTPPARSE_SIZE_BINARY;

        if (*buf == 'l')
            for (i = 0; i + 3 < fp->namelen; ++i)
                if (fp->name[i] == ' ')
                    if (fp->name[i + 1] == '-')
                        if (fp->name[i + 2] == '>')
                            if (fp->name[i + 3] == ' ')
                            {
                                fp->namelen = i;
                                break;
                            }

        /* eliminate extra NetWare spaces */
        if ((buf[1] == ' ') || (buf[1] == '['))
            if (fp->namelen > 3)
                if (fp->name[0] == ' ')
                    if (fp->name[1] == ' ')
                        if (fp->name[2] == ' ')
                        {
                            fp->name += 3;
                            fp->namelen -= 3;
                        }

        return 1;
    }

    /* MultiNet (some spaces removed from examples) */
    /* "00README.TXT;1      2 30-DEC-1996 17:44 [SYSTEM] (RWED,RWED,RE,RE)" */
    /* "CORE.DIR;1          1  8-SEP-1996 16:09 [SYSTEM] (RWE,RWE,RE,RE)" */
    /* and non-MutliNet VMS: */
    /* "CII-MANUAL.TEX;1  213/216  29-JAN-1996 03:33:12  [ANONYMOU,ANONYMOUS]   (RWED,RWED,,)" */
    for (i = 0; i < len; ++i)
        if (buf[i] == ';')
            break;
    if (i < len)
    {
        fp->name = buf;
        fp->namelen = i;
        if (i > 4)
            if (buf[i - 4] == '.')
                if (buf[i - 3] == 'D')
                    if (buf[i - 2] == 'I')
                        if (buf[i - 1] == 'R')
                        {
                            fp->namelen -= 4;
                            fp->flagtrycwd = 1;
                        }
        if (!fp->flagtrycwd)
            fp->flagtryretr = 1;
        while (buf[i] != ' ')
            if (++i == len)
                return 0;
        while (buf[i] == ' ')
            if (++i == len)
                return 0;
        while (buf[i] != ' ')
            if (++i == len)
                return 0;
        while (buf[i] == ' ')
            if (++i == len)
                return 0;
        j = i;
        while (buf[j] != '-')
            if (++j == len)
                return 0;
        mday = getlong(buf + i, j - i);
        while (buf[j] == '-')
            if (++j == len)
                return 0;
        i = j;
        while (buf[j] != '-')
            if (++j == len)
                return 0;
        month = getmonth(buf + i, j - i);
        if (month < 0)
            return 0;
        while (buf[j] == '-')
            if (++j == len)
                return 0;
        i = j;
        while (buf[j] != ' ')
            if (++j == len)
                return 0;
        year = getlong(buf + i, j - i);
        while (buf[j] == ' ')
            if (++j == len)
                return 0;
        i = j;
        while (buf[j] != ':')
            if (++j == len)
                return 0;
        hour = getlong(buf + i, j - i);
        while (buf[j] == ':')
            if (++j == len)
                return 0;
        i = j;
        while ((buf[j] != ':') && (buf[j] != ' '))
            if (++j == len)
                return 0;
        minute = getlong(buf + i, j - i);

        fp->mtimetype = FTPPARSE_MTIME_REMOTEMINUTE;
        initbase();
        fp->mtime = base + totai(year, month, mday) + hour * 3600 + minute * 60;

        return 1;
    }

    /* MSDOS format */
    /* 04-27-00  09:09PM       <DIR>          licensed */
    /* 07-18-00  10:16AM       <DIR>          pub */
    /* 04-14-00  03:47PM                  589 readme.htm */
    if ((*buf >= '0') && (*buf <= '9'))
    {
        i = 0;
        j = 0;
        while (buf[j] != '-')
            if (++j == len)
                return 0;
        month = getlong(buf + i, j - i) - 1;
        while (buf[j] == '-')
            if (++j == len)
                return 0;
        i = j;
        while (buf[j] != '-')
            if (++j == len)
                return 0;
        mday = getlong(buf + i, j - i);
        while (buf[j] == '-')
            if (++j == len)
                return 0;
        i = j;
        while (buf[j] != ' ')
            if (++j == len)
                return 0;
        year = getlong(buf + i, j - i);
        if (year < 50)
            year += 2000;
        if (year < 1000)
            year += 1900;
        while (buf[j] == ' ')
            if (++j == len)
                return 0;
        i = j;
        while (buf[j] != ':')
            if (++j == len)
                return 0;
        hour = getlong(buf + i, j - i);
        while (buf[j] == ':')
            if (++j == len)
                return 0;
        i = j;
        while ((buf[j] != 'A') && (buf[j] != 'P'))
            if (++j == len)
                return 0;
        minute = getlong(buf + i, j - i);
        if (hour == 12)
            hour = 0;
        if (buf[j] == 'A')
            if (++j == len)
                return 0;
        if (buf[j] == 'P')
        {
            hour += 12;
            if (++j == len)
                return 0;
        }
        if (buf[j] == 'M')
            if (++j == len)
                return 0;

        while (buf[j] == ' ')
            if (++j == len)
                return 0;
        if (buf[j] == '<')
        {
            fp->flagtrycwd = 1;
            while (buf[j] != ' ')
                if (++j == len)
                    return 0;
        }
        else
        {
            i = j;
            while (buf[j] != ' ')
                if (++j == len)
                    return 0;
            fp->size = getlong(buf + i, j - i);
            fp->sizetype = FTPPARSE_SIZE_BINARY;
            fp->flagtryretr = 1;
        }
        while (buf[j] == ' ')
            if (++j == len)
                return 0;

        fp->name = buf + j;
        fp->namelen = len - j;

        fp->mtimetype = FTPPARSE_MTIME_REMOTEMINUTE;
        initbase();
        fp->mtime = base + totai(year, month, mday) + hour * 3600 + minute * 60;

        return 1;
    }

    /* Some useless lines, safely ignored: */
    /* "Total of 11 Files, 10966 Blocks." (VMS) */
    /* "total 14786" (UNIX) */
    /* "DISK$ANONFTP:[ANONYMOUS]" (VMS) */
    /* "Directory DISK$PCSA:[ANONYM]" (VMS) */

    return 0;
}

fnFTP::fnFTP()
{
    _stor = false;
    _expect_control_response = false;
    control = std::make_unique<FtpConnection>();
    data = std::make_unique<FtpConnection>();
}

fnFTP::~fnFTP() = default;

void fnFTP::set_security(const PeoplesUrlParser &url)
{
    _security.reset();
    if (strcasecmp(url.scheme.c_str(), "ftps") == 0)
        _security = tls_verify_from(url);
}

fujiError_t fnFTP::login(const string &_username, const string &_password, const string &_hostname, unsigned short _port)
{
    username = _username;
    password = _password;
    hostname = _hostname;
    control_port = _port;

    Debug_printf("fnFTP::login(%s,%u)\r\n", hostname.c_str(), control_port);

    // Attempt to open control socket.
    if (control->connect(hostname, control_port, FTP_TIMEOUT).is_error())
    {
        Debug_printf("Could not log in, errno = %u\r\n", errno);
        _statusCode = 421; // service not available
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (_security && control_port == FTPS_IMPLICIT_PORT
        && control->startTls(hostname, *_security, FTP_TIMEOUT).is_error())
    {
        _statusCode = 421;
        return FUJI_ERROR::UNSPECIFIED;
    }

    Debug_printf("Connected, waiting for 220.\r\n");

    // Wait for banner.
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for 220 banner.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    Debug_printf("Sending USER.\r\n");

    if (is_positive_completion_reply() && is_connection())
    {
        if (secure_control() != FUJI_ERROR::NONE)
            return FUJI_ERROR::UNSPECIFIED;

        // send username.
        USER();
    }
    else
    {
        Debug_printf("Could not send username. Response was: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for 331 or 230.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_intermediate_reply() && is_authentication())
    {
        Debug_printf("Sending PASS.\r\n");
        // Send password
        PASS();

        if (parse_response() != FUJI_ERROR::NONE)
        {
            Debug_printf("Timed out waiting for 230.\r\n");
            return FUJI_ERROR::UNSPECIFIED;
        }
    }
    else
    {
        Debug_printf("Will not send password. Response was: %s\r\n", controlResponse.c_str());
    }

    if (is_positive_completion_reply() && is_authentication())
    {
        if (request_secure_data() != FUJI_ERROR::NONE)
            return FUJI_ERROR::UNSPECIFIED;

        Debug_printf("Logged in successfully. Setting type.\r\n");
        TYPE();
    }
    else
    {
        Debug_printf("Could not finish log in. Response was: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for 200.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_completion_reply() && is_syntax())
    {
        Debug_printf("Logged in\r\n");
    }
    else
    {
        Debug_printf("Could not set image type. Ignoring.\r\n");
    }

    return FUJI_ERROR::NONE;
}

fujiError_t fnFTP::secure_control()
{
    if (!_security || control->isSecure())
        return FUJI_ERROR::NONE;

    AUTH();
    if (parse_response() != FUJI_ERROR::NONE || !is_positive_completion_reply())
    {
        Debug_printf("Server refuses TLS. Response was: %s\r\n", controlResponse.c_str());
        control->stop();
        return FUJI_ERROR::UNSPECIFIED;
    }
    if (control->startTls(hostname, *_security, FTP_TIMEOUT).is_error())
    {
        _statusCode = 421;
        return FUJI_ERROR::UNSPECIFIED;
    }
    return FUJI_ERROR::NONE;
}

fujiError_t fnFTP::request_secure_data()
{
    if (!_security)
        return FUJI_ERROR::NONE;

    PBSZ();
    if (parse_response() == FUJI_ERROR::NONE)
    {
        PROT();
        if (parse_response() == FUJI_ERROR::NONE && is_positive_completion_reply())
            return FUJI_ERROR::NONE;
    }

    // Files must not go in clear text when the URL asked for TLS
    Debug_printf("Server refuses TLS for data. Response was: %s\r\n", controlResponse.c_str());
    control->stop();
    return FUJI_ERROR::UNSPECIFIED;
}

fujiError_t fnFTP::secure_data()
{
    if (!_security || data->startTls(hostname, *_security, FTP_TIMEOUT).is_success())
        return FUJI_ERROR::NONE;

    Debug_printf("TLS failed on the data connection.\r\n");
    _stor = false;
    _expect_control_response = false;
    if (parse_response() == FUJI_ERROR::NONE)
        _statusCode = 425; // the server did not notice
    return FUJI_ERROR::UNSPECIFIED;
}

fujiError_t fnFTP::logout()
{
    Debug_printf("fnFTP::logout()\r\n");
    if (!control->connected())
    {
        Debug_printf("Logout called when not connected.\r\n");
        return FUJI_ERROR::NONE;
    }

    if (data->connected())
    {
        ABOR();
        parse_response(); // Ignored.
        data->stop();
    }

    QUIT();

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for 221.\r\n");
    }

    control->stop();

    return FUJI_ERROR::NONE;
}

fujiError_t fnFTP::reconnect()
{
    Debug_println("Trying to re-login");
    if (control->connected()) logout();
    return login(username, password, hostname, control_port);
}

int32_t fnFTP::get_file_size(string path)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::get_file_size(%s) attempted while not logged in. Aborting.\r\n", path.c_str());
        return -1;
    }

    // Send SIZE command
    SIZE(path);

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for 213 response.\r\n");
        return -1;
    }

    if (status() == 213)
    {
        // Parse size from response
        int32_t size = strtoull(controlResponse.substr(4).c_str(), nullptr, 10);
        Debug_printf("File size of %s is %lu bytes.\r\n", path.c_str(), size);
        return size;
    }
    else
    {
        Debug_printf("Could not get file size. Response was: %s\r\n", controlResponse.c_str());
        return -1;
    }
}

bool fnFTP::can_restart()
{
    if (!control->connected())
        return false;

    REST(0);
    return parse_response() == FUJI_ERROR::NONE && is_positive_intermediate_reply();
}

fujiError_t fnFTP::open_file(string path, bool stor, unsigned long offset)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::open_file(%s) attempted while not logged in. Aborting.\r\n", path.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    int retries = 2;
    while (get_data_port() != FUJI_ERROR::NONE)
    {
        if ((is_negative_permanent_reply() || is_negative_transient_reply()) && retries--)
        {
            // recovery attempt
            fnSystem.delay(2000);
            if (reconnect() == FUJI_ERROR::NONE)
                continue; // successfully reconnected
        }
        Debug_printf("fnFTP::open_file(%s, %s) could not get data port. Aborting.\n", path.c_str(), stor ? "STOR" : "RETR");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (offset > 0)
    {
        REST(offset);
        if (parse_response() != FUJI_ERROR::NONE || !is_positive_intermediate_reply())
        {
            Debug_printf("Server cannot start at %lu. Response was: %s\r\n", offset, controlResponse.c_str());
            data->stop();
            if (_active_mode)
                _active_server.stop();
            return FUJI_ERROR::UNSPECIFIED;
        }
    }

    // Do command
    if (stor == true)
    {
        STOR(path);
    }
    else
    {
        RETR(path);
    }

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for transfer to start.\r\n");
        if (_active_mode)
            _active_server.stop();
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_transfer_starting())
    {
        if (accept_active_connection() != FUJI_ERROR::NONE)
        {
            Debug_printf("fnFTP::open_file(%s, %s) - active mode connection failed.\r\n", path.c_str(), stor ? "STOR" : "RETR");
            return FUJI_ERROR::UNSPECIFIED;
        }

        _stor = stor;
        _expect_control_response = !stor;
        Debug_printf("Server began transfer.\r\n");
#ifndef ESP_PLATFORM
        if (stor)
        {
            // A PC queues megabytes, which a slow link cannot send while close()
            // waits for the server's reply. The boards queue 64 KB.
            int queue = 65536;
            data->setSocketOption(SO_SNDBUF, reinterpret_cast<char *>(&queue), sizeof(queue));
        }
#endif
        return secure_data();
    }
    else
    {
        Debug_printf("Server could not begin transfer. Response was: %s\r\n", controlResponse.c_str());
        if (_active_mode)
            _active_server.stop();
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t fnFTP::open_directory(string path, string pattern)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::open_directory(%s%s) attempted while not logged in. Aborting.\r\n", path.c_str(), pattern.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    int retries = 2;
    while (get_data_port() != FUJI_ERROR::NONE)
    {
        if ((is_negative_permanent_reply() || is_negative_transient_reply()) && retries--)
        {
            // recovery attempt
            fnSystem.delay(2000);
            if (reconnect() == FUJI_ERROR::NONE)
                continue; // successfully reconnected
        }
        Debug_printf("fnFTP::open_directory(%s%s) could not get data port, aborting.\n", path.c_str(), pattern.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    // perform LIST
    LIST(path, pattern);

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::open_directory(%s%s) Timed out waiting for transfer to start.\r\n", path.c_str(), pattern.c_str());
        if (_active_mode)
            _active_server.stop();
        return FUJI_ERROR::UNSPECIFIED;
    }

    Debug_printf("fnFTP::open_directory(%s%s) - %s\r\n", path.c_str(), pattern.c_str(), controlResponse.c_str());

    if (is_transfer_starting())
    {
        // Do nothing.
        Debug_printf("Server began transfer.\r\n");
    }
    else
    {
        Debug_printf("Server could not begin transfer.\r\n");
        if (_active_mode)
            _active_server.stop();
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (accept_active_connection() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::open_directory(%s%s) - active mode connection failed.\r\n", path.c_str(), pattern.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (secure_data() != FUJI_ERROR::NONE)
        return FUJI_ERROR::UNSPECIFIED;

    uint8_t buf[256];

    // if (buf == nullptr)
    // {
    //     Debug_printf("fnFTP::open_directory() - Could not allocate 2048 bytes.\r\n");
    //     return FUJI_ERROR::UNSPECIFIED;
    // }

    int tmout_counter = 1 + FTP_TIMEOUT / 50;
    bool got_response = false;
    fujiError_t resp_res = FUJI_ERROR::NONE;

    // Reset buffer
    dirBuffer.str("");
    dirBuffer.clear();
    // Retrieve listing into buffer.
    do
    {
        if (data->available() == 0)
        {
            if (--tmout_counter == 0)
            {
                // no data & no control message
                Debug_printf("fnFTP::open_directory - Timeout\r\n");
                break;
            }
            fnSystem.delay(50); // wait for more data or control message
        }
        if (data->available() > 0)
        {
            Debug_printf("Retrieving directory list\r\n");
            while (data->available())
            {
                int len = data->available();
                memset(buf, 0, sizeof(buf));
                int num_read = data->read(buf, len > sizeof(buf) ? sizeof(buf) : len);
                dirBuffer << string((const char *)buf, num_read);
            }
            tmout_counter = 1 + FTP_TIMEOUT / 50; // reset timeout counter
        }
        if (!got_response && control->available())
        {
            resp_res = parse_response();
            got_response = true;
        }
    } while (data->available() > 0 || data->connected());

    data->stop();

    if (!got_response && tmout_counter > 0)
    {
        resp_res = parse_response();
        if (resp_res == FUJI_ERROR::NONE || _statusCode != 0)
            got_response = true;
    }

    if (tmout_counter == 0 || !got_response || resp_res != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::open_directory(%s%s) Timed out waiting for 226 response.\r\n", path.c_str(), pattern.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    string lower_resp = controlResponse;
    for (char &c : lower_resp)
        c = tolower((unsigned char)c);
    if (lower_resp.find("failed to open directory") != string::npos)
    {
        Debug_printf("fnFTP::open_directory(%s%s) - server failed to open directory: %s\r\n", path.c_str(), pattern.c_str(), controlResponse.c_str());
        _statusCode = 550;
        dirBuffer.str("");
        dirBuffer.clear();
        return FUJI_ERROR::UNSPECIFIED;
    }

    return FUJI_ERROR::NONE; // all good.
}

fujiError_t fnFTP::read_directory(string &name, long &filesize, bool &is_dir)
{
    string line;
    struct ftpparse parse;

    while (getline(dirBuffer, line))
    {
        // Strip trailing \r if present (CRLF normalization)
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        if (line.empty())
            continue;

        if (ftpparse(&parse, (char *)line.c_str(), line.length()))
        {
            name = string(parse.name ? parse.name : "???");

            // Strip symlink target from name (e.g., "transfer -> crossplatform/transfer/" becomes "transfer")
            size_t arrow_pos = name.find(" -> ");
            if (arrow_pos != string::npos)
            {
                name = name.substr(0, arrow_pos);
            }

            filesize = parse.size;
            is_dir = (parse.flagtrycwd == 1);
            return FUJI_ERROR::NONE; // Successfully parsed one entry
        }
    }

    return FUJI_ERROR::UNSPECIFIED; // End of directory (EOF)
}


fujiError_t fnFTP::read_file(uint8_t *buf, unsigned short len, unsigned long range_begin, unsigned long range_end)
{
    // Debug_printv("fnFTP::read_file(%p, %u, %lu, %lu)", buf, len, range_begin, range_end);

    // If range parameters are provided and different from current, send RANG command
    if ((range_begin > 0 || range_end > 0) && (range_begin != _range_begin || range_end != _range_end))
    {
        RANG(range_begin, range_end);
        _range_begin = range_begin;
        _range_end = range_end;
    }

    if (!data->connected() && data->available() == 0)
    {
        Debug_printf("fnFTP::read_file(%p,%u) - data socket not connected, aborting.\r\n", buf, len);
        return FUJI_ERROR::UNSPECIFIED;
    }
    return (len != data->read(buf, len)) ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

fujiError_t fnFTP::write_file(uint8_t *buf, unsigned short len)
{
    //Debug_printf("fnFTP::write_file(%p,%u)\r\n", buf, len);
    if (!data->connected())
    {
        Debug_printf("fnFTP::write_file(%p,%u) - data socket not connected, aborting.\r\n", buf, len);
        return FUJI_ERROR::UNSPECIFIED;
    }

    return (len != data->write(buf, len)) ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

fujiError_t fnFTP::close()
{
    fujiError_t res = FUJI_ERROR::NONE;
    Debug_printf("fnFTP::close()\r\n");
    if (_stor)
    {
        if (data->connected())
        {
            data->stop();
        }
        if (parse_response() != FUJI_ERROR::NONE)
        {
            Debug_printf("Timed out waiting for 226.\r\n");
            res = FUJI_ERROR::UNSPECIFIED;
        }
    }
    _stor = false;
    _expect_control_response = false;
    control->flush();
    return res;
}

void fnFTP::end_transfer()
{
    // Close our end first: some servers wait for that before they reply.
    data->stop();

    if (_expect_control_response)
    {
        _expect_control_response = false;
        if (parse_response() != FUJI_ERROR::NONE)
            Debug_printf("fnFTP::end_transfer() - no 226: %s\r\n", controlResponse.c_str());
        // A reply that still comes would pass for the one to the next command
        if (_statusCode == 421)
            control->stop();
    }
}

int fnFTP::status()
{
    return _statusCode;
}

int fnFTP::data_available()
{
    return data->available();
}

#define FTP_DATA_POLL_MS 10

fujiError_t fnFTP::wait_for_data()
{
    for (int waited = 0; data->available() == 0; waited += FTP_DATA_POLL_MS)
    {
        // The end of the transfer can show up together with its last data
        if (data_connected() == FUJI_ERROR::NONE && data->available() == 0)
            return FUJI_ERROR::UNSPECIFIED;
        if (waited >= FTP_TIMEOUT)
        {
            Debug_printf("fnFTP::wait_for_data() - the server stopped sending\r\n");
            _statusCode = 421; // service not available
            return FUJI_ERROR::UNSPECIFIED;
        }
        fnSystem.delay(FTP_DATA_POLL_MS);
    }
    return FUJI_ERROR::NONE;
}

fujiError_t fnFTP::data_connected()
{
    if (_expect_control_response)
    {
        // Any reply ends the transfer, also one that reports a failure
        if (control->available())
        {
            parse_response();
            _expect_control_response = false;
        }
        else if (!control->connected())
        {
            _statusCode = 421; // server went away without a reply
            _expect_control_response = false;
        }
    }
    return (_expect_control_response || data->connected())
        ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

bool fnFTP::control_connected()
{
    return control != nullptr && control->connected();
}

/** FTP UTILITY FUNCTIONS **********************************************************************/

fujiError_t fnFTP::parse_response()
{
    char respBuf[384];  // room for control message incl. file path and file size
    int num_read = 0;
    bool multi_line = false;

    controlResponse.clear();

    while(true)
    {
        num_read = read_response_line(respBuf, sizeof(respBuf));
        if (num_read < 0)
        {
            // Timeout
            _statusCode = 421;  // service not available
            return FUJI_ERROR::UNSPECIFIED;        // error
        }
        if (num_read >= 4)
        {
            if (isdigit(respBuf[0]) && isdigit(respBuf[1]) && isdigit(respBuf[2]))
            {
                if (respBuf[3] == ' ')  // done, got NNN<space>
                    break;
                if (respBuf[3] == '-')
                {
                    // head of multi-line response
                    multi_line = true;
                    continue;
                }
            }
        }
        if (multi_line) // ignore body of multi-line response
            continue;
        // error - nothing above
        Debug_printf("fnFTP::parse_response() - failed\r\n");
        _statusCode = 501;  //syntax error
        return FUJI_ERROR::UNSPECIFIED;        // error
    }

    // update control response and status code
    controlResponse = string((char *)respBuf, num_read);
    _statusCode = atoi(controlResponse.substr(0, 3).c_str());
    Debug_printf("fnFTP::parse_response() - %d, \"%s\"\r\n", _statusCode, controlResponse.c_str());

    if (_statusCode >= 400)
        return FUJI_ERROR::UNSPECIFIED;

    return FUJI_ERROR::NONE; // ok
}

int fnFTP::read_response_line(char *buf, int buflen)
{
    int num_read = 0;
    int c;
    int tmout_counter = 1 + FTP_TIMEOUT / 50;

    while(true)
    {
        if (control->available() == 0)
        {
            // No reply can come from a server that hung up
            if (!control->connected() || --tmout_counter == 0)
            {
                Debug_printf("fnFTP::read_response_line() - No response\r\n");
                return -1;
            }
            fnSystem.delay(50);
            continue;
        }

        c = control->read(); // singe byte
        if (c < 0)
            break;  // read error

        if(c == '\n' || c == '\r') // almost done, got line
        {
            // eat all line terminators
            if (control->available())
            {
                // test next byte
                c = control->peek();
                if (c == '\n' || c== '\r')
                    continue; // read it
            }
            break; // done
        }
        // store char, ignore rest of too long response
        if (num_read < buflen)
            buf[num_read++] = (char) c;
        tmout_counter = 1 + FTP_TIMEOUT / 50; // reset timeout counter
    }
    return num_read;
}

fujiError_t fnFTP::get_data_port()
{
    Debug_printf("fnFTP::get_data_port()\r\n");

    _active_mode = false;
    control->flush();

    if (get_data_port_epsv() == FUJI_ERROR::NONE)
        return FUJI_ERROR::NONE; // success

    Debug_printf("EPSV failed (%s), falling back to PASV.\r\n", controlResponse.c_str());

    if (get_data_port_pasv() == FUJI_ERROR::NONE)
        return FUJI_ERROR::NONE; // success

    Debug_printf("PASV failed (%s), falling back to PORT (active mode).\r\n", controlResponse.c_str());

    return get_data_port_port();
}

fujiError_t fnFTP::get_data_port_epsv()
{
    size_t port_pos_beg, port_pos_end;

    Debug_printf("fnFTP::get_data_port_epsv()\r\n");

    control->flush();
    EPSV();

    Debug_printf("Did EPSV, getting response.\r\n");

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for response.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

/*
    if (is_negative_permanent_reply())
    {
        Debug_printf("Server unable to reserve port. Response was: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_negative_transient_reply())
    {
        Debug_printf("Cannot get data port. Response was: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_negative_transient_reply())
    {
        Debug_printf("Cannot get data port. Response was: %s\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }
*/

    // accept only 229 response: Entering Extended Passive Mode (|||nnnn|)
    if (_statusCode != 229)
    {
        Debug_printf("Cannot get data port. Response was: %s\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    // At this point, we have a port mapping trapped in (|||1234|), peel it out of there.
    port_pos_beg = controlResponse.find_first_of("|") + 3;
    port_pos_end = controlResponse.find_last_of("|");
    data_port = atoi(controlResponse.substr(port_pos_beg, port_pos_end).c_str());

    Debug_printf("Server gave us data port: %u\r\n", data_port);

    // Go ahead and connect to data port, so that control port is unblocked, if it's blocked.
    if (data->connect(hostname, data_port, FTP_TIMEOUT).is_error())
    {
        Debug_printf("Could not open data port %u, errno = %u\r\n", data_port, errno);
        return FUJI_ERROR::UNSPECIFIED;
    }
    else
    {
        Debug_printf("Data port %u opened (EPSV).\r\n", data_port);
    }

    return FUJI_ERROR::NONE;
}

fujiError_t fnFTP::get_data_port_pasv()
{
    PASV();

    Debug_printf("Did PASV, getting response.\r\n");

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for response.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    // accept only 227 response: Entering Passive Mode (h1,h2,h3,h4,p1,p2)
    if (_statusCode != 227)
    {
        Debug_printf("Cannot get data port. Response was: %s\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    size_t paren_beg = controlResponse.find('(');
    size_t paren_end = controlResponse.find(')', paren_beg == string::npos ? 0 : paren_beg);
    if (paren_beg == string::npos || paren_end == string::npos)
    {
        Debug_printf("Could not parse PASV response: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    string nums = controlResponse.substr(paren_beg + 1, paren_end - paren_beg - 1);
    unsigned int h1, h2, h3, h4, p1, p2;
    if (sscanf(nums.c_str(), "%u,%u,%u,%u,%u,%u", &h1, &h2, &h3, &h4, &p1, &p2) != 6)
    {
        Debug_printf("Could not parse PASV address: %s\r\n", nums.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    char ip_str[16];
    snprintf(ip_str, sizeof(ip_str), "%u.%u.%u.%u", h1, h2, h3, h4);
    data_port = (uint16_t)((p1 << 8) | p2);

    Debug_printf("Server gave us data address %s:%u\r\n", ip_str, data_port);

    // Note: some servers behind NAT report an internal/unreachable IP here;
    // we use it as given, per RFC 959.
    if (data->connect(ip_str, data_port, FTP_TIMEOUT).is_error())
    {
        Debug_printf("Could not open data port %s:%u, errno = %u\r\n", ip_str, data_port, errno);
        return FUJI_ERROR::UNSPECIFIED;
    }
    else
    {
        Debug_printf("Data port %s:%u opened (PASV).\r\n", ip_str, data_port);
    }
    return FUJI_ERROR::NONE;
}


fujiError_t fnFTP::get_data_port_port()
{
    if (!_active_server.begin(0))
    {
        Debug_printf("Could not start listening socket for active mode.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    in_addr_t local_ip = control->localIP();
    uint16_t local_port = _active_server.port();
    const uint8_t *ip_bytes = (const uint8_t *)&local_ip;

    PORT(ip_bytes[0], ip_bytes[1], ip_bytes[2], ip_bytes[3], local_port);

    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("Timed out waiting for response.\r\n");
        _active_server.stop();
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (!is_positive_completion_reply())
    {
        Debug_printf("Server rejected PORT. Response was: %s\r\n", controlResponse.c_str());
        _active_server.stop();
        return FUJI_ERROR::UNSPECIFIED;
    }

    _active_mode = true;
    Debug_printf("Listening on port %u for server to connect (PORT).\r\n", local_port);

    return FUJI_ERROR::NONE;
}

fujiError_t fnFTP::accept_active_connection()
{
    if (!_active_mode)
        return FUJI_ERROR::NONE; // nothing to do, EPSV/PASV already connected

    int tmout_counter = 1 + FTP_TIMEOUT / 50;
    while (!_active_server.hasClient())
    {
        if (--tmout_counter == 0)
        {
            Debug_printf("fnFTP::accept_active_connection() - timed out waiting for server to connect.\r\n");
            _active_server.stop();
            return FUJI_ERROR::UNSPECIFIED;
        }
        fnSystem.delay(50);
    }

    data->accept(_active_server.client());
    _active_server.stop(); // done listening, we only needed the one connection

    Debug_printf("fnFTP::accept_active_connection() - server connected.\r\n");
    return FUJI_ERROR::NONE;
}

/** FTP VERBS **********************************************************************************/

void fnFTP::USER()
{
    control->write("USER " + username + "\r\n");
}

void fnFTP::PASS()
{
    control->write("PASS " + password + "\r\n");
}

void fnFTP::AUTH()
{
    control->write("AUTH TLS\r\n");
}

void fnFTP::PBSZ()
{
    control->write("PBSZ 0\r\n");
}

void fnFTP::PROT()
{
    control->write("PROT P\r\n");
}

void fnFTP::TYPE()
{
    Debug_printf("fnFTP::TYPE()\r\n");
    control->write("TYPE I\r\n");
}

void fnFTP::QUIT()
{
    Debug_printf("fnFTP::QUIT()\r\n");
    control->write("QUIT\r\n");
}

void fnFTP::EPSV()
{
    Debug_printf("fnFTP::EPSV()\r\n");
    control->write("EPSV\r\n");
}

void fnFTP::PASV()
{
    Debug_printf("fnFTP::PASV()\r\n");
    control->write("PASV\r\n");
}

void fnFTP::PORT(uint8_t h1, uint8_t h2, uint8_t h3, uint8_t h4, uint16_t port)
{
    Debug_printf("fnFTP::PORT(%u.%u.%u.%u:%u)\r\n", h1, h2, h3, h4, port);
    control->write("PORT " + std::to_string(h1) + "," + std::to_string(h2) + "," +
                   std::to_string(h3) + "," + std::to_string(h4) + "," +
                   std::to_string(port >> 8) + "," + std::to_string(port & 0xff) + "\r\n");
}

void fnFTP::RETR(string path)
{
    Debug_printf("fnFTP::RETR(%s)\r\n",path.c_str());
    control->write("RETR " + path + "\r\n");
}

void fnFTP::REST(unsigned long offset)
{
    Debug_printf("fnFTP::REST(%lu)\r\n", offset);
    control->write("REST " + std::to_string(offset) + "\r\n");
}

void fnFTP::CWD(string path)
{
    Debug_printf("fnFTP::CWD(%s)\r\n",path.c_str());
    control->write("CWD " + path + "\r\n");
}

void fnFTP::LIST(string path, string pattern)
{
    Debug_printf("fnFTP::LIST(%s,%s)\r\n",path.c_str(),pattern.c_str());
    control->write("LIST " + path + pattern + "\r\n");
}

void fnFTP::ABOR()
{
    Debug_printf("fnFTP::ABOR()\r\n");
    control->write("ABOR\r\n");
}

void fnFTP::STOR(string path)
{
    Debug_printf("fnFTP::STOR(%s)\r\n",path.c_str());
    control->write("STOR " + path + "\r\n");
}

void fnFTP::RANG(unsigned long start, unsigned long end)
{
    Debug_printf("fnFTP::RANG(%lu,%lu)\r\n", start, end);
    control->write("RANG " + std::to_string(start) + "-" + std::to_string(end) + "\r\n");
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::RANG - error response from server\r\n");
    }
}

void fnFTP::SIZE(string path)
{
    Debug_printf("fnFTP::SIZE(%s)\r\n",path.c_str());
    control->write("SIZE " + path + "\r\n");
}

void fnFTP::NOOP()
{
    Debug_printf("fnFTP::NOOP\r\n");
    control->write("NOOP\r\n");
}

fujiError_t fnFTP::keep_alive()
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::keep_alive() attempted while not logged in. Aborting.\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    NOOP();
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::keep_alive - timeout\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_completion_reply())
    {
        Debug_printf("fnFTP::keep_alive - successful\r\n");
        return FUJI_ERROR::NONE;
    }
    else
    {
        Debug_printf("fnFTP::keep_alive - error: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }
}


fujiError_t fnFTP::delete_file(string path)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::delete_file(%s) attempted while not logged in. Aborting.\r\n", path.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    DELE(path);
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::delete_file - timeout\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_completion_reply())
    {
        Debug_printf("fnFTP::delete_file - file deleted\r\n");
        return FUJI_ERROR::NONE;
    }
    else
    {
        Debug_printf("fnFTP::delete_file - error: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t fnFTP::rename_file(string pathFrom, string pathTo)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::rename_file(%s -> %s) attempted while not logged in. Aborting.\r\n", pathFrom.c_str(), pathTo.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    RNFR(pathFrom);
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::rename_file - timeout on RNFR\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (!is_positive_intermediate_reply())
    {
        Debug_printf("fnFTP::rename_file - RNFR error: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    RNTO(pathTo);
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::rename_file - timeout on RNTO\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_completion_reply())
    {
        Debug_printf("fnFTP::rename_file - file renamed\r\n");
        return FUJI_ERROR::NONE;
    }
    else
    {
        Debug_printf("fnFTP::rename_file - RNTO error: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t fnFTP::make_directory(string path)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::make_directory(%s) attempted while not logged in. Aborting.\r\n", path.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    MKD(path);
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::make_directory - timeout\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_completion_reply())
    {
        Debug_printf("fnFTP::make_directory - directory created\r\n");
        return FUJI_ERROR::NONE;
    }
    else
    {
        Debug_printf("fnFTP::make_directory - error: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t fnFTP::remove_directory(string path)
{
    if (!control->connected())
    {
        Debug_printf("fnFTP::remove_directory(%s) attempted while not logged in. Aborting.\r\n", path.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }

    RMD(path);
    if (parse_response() != FUJI_ERROR::NONE)
    {
        Debug_printf("fnFTP::remove_directory - timeout\r\n");
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (is_positive_completion_reply())
    {
        Debug_printf("fnFTP::remove_directory - directory removed\r\n");
        return FUJI_ERROR::NONE;
    }
    else
    {
        Debug_printf("fnFTP::remove_directory - error: %s\r\n", controlResponse.c_str());
        return FUJI_ERROR::UNSPECIFIED;
    }
}

void fnFTP::DELE(string path)
{
    Debug_printf("fnFTP::DELE(%s)\r\n", path.c_str());
    control->write("DELE " + path + "\r\n");
}

void fnFTP::RNFR(string pathFrom)
{
    Debug_printf("fnFTP::RNFR(%s)\r\n", pathFrom.c_str());
    control->write("RNFR " + pathFrom + "\r\n");
}

void fnFTP::RNTO(string pathTo)
{
    Debug_printf("fnFTP::RNTO(%s)\r\n", pathTo.c_str());
    control->write("RNTO " + pathTo + "\r\n");
}

void fnFTP::MKD(string path)
{
    Debug_printf("fnFTP::MKD(%s)\r\n", path.c_str());
    control->write("MKD " + path + "\r\n");
}

void fnFTP::RMD(string path)
{
    Debug_printf("fnFTP::RMD(%s)\r\n", path.c_str());
    control->write("RMD " + path + "\r\n");
}
