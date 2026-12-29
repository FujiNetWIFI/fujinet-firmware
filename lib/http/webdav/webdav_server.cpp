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

#include "webdav_server.h"

#include <stdio.h>
#include <sstream>
#include <string.h>
#include <errno.h>
#include <strings.h>
#include <cctype>
#include <iomanip>
#include <vector>
#include <memory>

#include <esp_heap_caps.h>
#include <esp_http_server.h>

#include "dav_util.h"
#include "dav_xml.h"
#include "meatloaf.h"
#include "device/flash.h"
#include "fnFsSD.h"
#include "string_utils.h"
#include "utils.h"

using namespace WebDav;

static constexpr size_t IO_BUFFER_SIZE = 8192;
// Left for the SD driver's and lwIP's own allocations
static constexpr size_t DMA_RAM_RESERVE = 8192;

using IoBuffer = std::unique_ptr<uint8_t, decltype(&heap_caps_free)>;

// The SD driver copies to and from PSRAM one 512 byte sector at a time, which is about three
// times as slow as DMA capable RAM.
static IoBuffer allocIoBuffer()
{
    void *memory = nullptr;
    if (heap_caps_get_largest_free_block(MALLOC_CAP_DMA) >= IO_BUFFER_SIZE + DMA_RAM_RESERVE)
        memory = heap_caps_malloc(IO_BUFFER_SIZE, MALLOC_CAP_DMA);
    if (!memory)
        memory = heap_caps_malloc_prefer(IO_BUFFER_SIZE, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT);
    return IoBuffer(static_cast<uint8_t *>(memory), heap_caps_free);
}

static std::string toLowerCopy(std::string value)
{
    for (char &ch : value)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

static std::string getLeafName(const std::string &path)
{
    if (path.empty())
        return "";

    size_t end = path.size();
    while (end > 1 && path[end - 1] == '/')
        end--;

    size_t slashPos = path.rfind('/', end - 1);
    if (slashPos == std::string::npos)
        return path.substr(0, end);

    return path.substr(slashPos + 1, end - slashPos - 1);
}

static bool isJunkLeafName(const std::string &leafName)
{
    if (leafName.empty())
        return false;

    std::string lowerLeaf = toLowerCopy(leafName);

    if (lowerLeaf.rfind("._", 0) == 0)
        return true;

    if (lowerLeaf == ".ds_store" ||
        lowerLeaf == "desktop.ini" ||
        lowerLeaf == "thumbs.db" ||
        lowerLeaf == "thumbs.ini" ||
        lowerLeaf == ".fseventsd" ||
        lowerLeaf == ".temporaryitems" ||
        lowerLeaf == ".trashes" ||
        lowerLeaf == ".volumeicon.icns")
        return true;

    if (lowerLeaf.rfind(".spotlight-v", 0) == 0)
        return true;

    return false;
}

static bool isFilteredJunkPath(const std::string &path)
{
    return isJunkLeafName(getLeafName(path));
}

// Read to the end before anything else: a network filesystem has one listing per session, which
// opening a child would replace.
static std::vector<std::string> childNames(MFile &dir)
{
    std::vector<std::string> names;
    dir.rewindDirectory();
    while (MFile *next = dir.getNextFileInDir())
    {
        std::unique_ptr<MFile> entry(next);
        if (entry->name != "." && entry->name != "..")
            names.push_back(entry->name);
    }
    return names;
}

static int mfile_rm_rf(const std::string &path)
{
    // Use FlashMFile for local paths so .gz files aren't routed to ArchiveMFileSystem,
    // which can't delete the underlying file.
    std::unique_ptr<MFile> mf;
    if (path.find("://") != std::string::npos)
        mf.reset(MFSOwner::File(path));
    else
        mf.reset(new FlashMFile(path));
    if (!mf || !mf->exists())
        return -1;

    if (mf->isDirectory()) {
        for (const std::string &name : childNames(*mf))
            mfile_rm_rf(path + "/" + name);
        return mf->rmDir() ? 0 : -1;
    }
    return mf->remove() ? 0 : -1;
}

// Smart MFile factory for WebDAV operations.
// - Paths with "://" go directly to MFSOwner (already a resolved network URL).
// - For bare local paths, try MFSOwner first so .config base_url redirects are
//   applied (e.g. /mount/foo resolved to http://foo.com via .config).
//   If MFSOwner resolves to a network scheme, return that.
//   If it resolves to a local/media filesystem (empty scheme, e.g. D64MFile),
//   fall back to FlashMFile so .d64/.gz/etc. check real file existence via stat().
static std::unique_ptr<MFile> webdav_mfile(const std::string &path)
{
    if (path.find("://") != std::string::npos)
        return std::unique_ptr<MFile>(MFSOwner::File(path));

    auto mf = std::unique_ptr<MFile>(MFSOwner::File(path));
    if (mf && !mf->scheme.empty())
        return mf;

    return std::make_unique<FlashMFile>(path);
}

static bool parentIsCollection(const std::string &path)
{
    size_t slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0)
        return true;
    auto parent = webdav_mfile(path.substr(0, slash));
    return parent && parent->exists() && parent->isDirectory();
}

static int copyContents(MFile &source, MFile &destination)
{
    IoBuffer buffer = allocIoBuffer();
    if (!buffer)
        return -ENOMEM;

    std::unique_ptr<MStream> in(source.getSourceStream(std::ios_base::in));
    if (!in || !in->isOpen())
        return -EIO;
    std::unique_ptr<MStream> out(destination.getSourceStream(std::ios_base::out));
    if (!out || !out->isOpen())
        return -EIO;

    size_t copied = 0;
    while (uint32_t count = in->read(buffer.get(), IO_BUFFER_SIZE))
    {
        if (out->write(buffer.get(), count) != count)
            return -ENOSPC;
        copied += count;
    }
    out->close();
    if (out->error())
        return -ENOSPC;
    return copied < in->size() ? -EIO : 0;
}

static int mfile_copy_recursive(const std::string &source, const std::string &destination,
                                int recurse, bool overwrite)
{
    auto srcFile = webdav_mfile(source);
    if (!srcFile || !srcFile->exists())
        return -ENOENT;

    auto dstFile = webdav_mfile(destination);
    bool dstExists = dstFile && dstFile->exists();

    if (dstExists && !overwrite)
        return -EEXIST;

    if (!srcFile->isDirectory()) {
        int ret = copyContents(*srcFile, *dstFile);
        if (ret != 0)
            dstFile->remove();
        return ret;
    }

    if (!dstExists && !dstFile->mkDir())
        return -EIO;

    if (recurse <= 0)
        return 0;

    for (const std::string &name : childNames(*srcFile)) {
        int ret = mfile_copy_recursive(source + "/" + name, destination + "/" + name,
                                       recurse - 1, overwrite);
        if (ret != 0)
            return ret;
    }
    return 0;
}

static void discardRequestBody(Request &req)
{
    char buffer[512];

    req.handleExpect();
    if (req.isChunked())
    {
        while (req.readBodyChunked(buffer, sizeof(buffer)) > 0)
            ;
        return;
    }

    int remaining = req.getContentLength();
    while (remaining > 0)
    {
        int r = req.readBody(buffer, std::min(remaining, static_cast<int>(sizeof(buffer))));
        if (r <= 0)
            break;

        remaining -= r;
    }
}

static bool normalizeAbsolutePath(const std::string &input, std::string &normalized)
{
    if (input.empty() || input[0] != '/')
        return false;

    std::vector<std::string> segments;
    std::string token;

    auto flushToken = [&]() -> bool {
        if (token.empty() || token == ".")
        {
            token.clear();
            return true;
        }

        if (token == "..")
        {
            if (segments.empty())
                return false;

            segments.pop_back();
            token.clear();
            return true;
        }

        segments.push_back(token);
        token.clear();
        return true;
    };

    for (char ch : input)
    {
        if (ch == '\\')
            ch = '/';

        if (ch == '/')
        {
            if (!flushToken())
                return false;
            continue;
        }

        token.push_back(ch);
    }

    if (!flushToken())
        return false;

    normalized = "/";
    for (size_t i = 0; i < segments.size(); i++)
    {
        if (i > 0)
            normalized += '/';
        normalized += segments[i];
    }

    return true;
}

static void splitPathSegments(const std::string &path, std::vector<std::string> &segments)
{
    std::string token;

    for (char ch : path)
    {
        if (ch == '/')
        {
            if (!token.empty())
            {
                segments.push_back(token);
                token.clear();
            }
            continue;
        }

        token.push_back(ch);
    }

    if (!token.empty())
        segments.push_back(token);
}

static bool resolveUnderRoot(const std::string &normalizedRoot, const std::string &relativePath, std::string &resolved)
{
    if (normalizedRoot.empty() || normalizedRoot[0] != '/')
        return false;

    if (relativePath.empty() || relativePath[0] != '/')
        return false;

    std::vector<std::string> segments;
    splitPathSegments(normalizedRoot, segments);
    const size_t rootDepth = segments.size();

    std::string token;
    for (char ch : relativePath)
    {
        if (ch == '\\')
            ch = '/';

        if (ch == '/')
        {
            if (token.empty() || token == ".")
            {
                token.clear();
                continue;
            }

            if (token == "..")
            {
                if (segments.size() <= rootDepth)
                    return false;
                segments.pop_back();
                token.clear();
                continue;
            }

            segments.push_back(token);
            token.clear();
            continue;
        }

        token.push_back(ch);
    }

    if (!token.empty() && token != ".")
    {
        if (token == "..")
        {
            if (segments.size() <= rootDepth)
                return false;
            segments.pop_back();
        }
        else
        {
            segments.push_back(token);
        }
    }

    resolved = "/";
    for (size_t i = 0; i < segments.size(); i++)
    {
        if (i > 0)
            resolved += '/';
        resolved += segments[i];
    }

    return true;
}

static bool isInsideRoot(const std::string &path, const std::string &root)
{
    if (root == "/")
        return !path.empty() && path[0] == '/';

    if (path.size() < root.size())
        return false;

    if (path.compare(0, root.size(), root) != 0)
        return false;

    return path.size() == root.size() || path[root.size()] == '/';
}

Server::Server(std::string rootURI, std::string rootPath) : rootURI(rootURI), rootPath(rootPath)  {}

std::string Server::uriToPath(std::string uri)
{
    std::string normalizedRootPath;
    if (!normalizeAbsolutePath(rootPath, normalizedRootPath))
        return "";

    std::string normalizedRootUri;
    if (!normalizeAbsolutePath(rootURI, normalizedRootUri))
        return "";

    uri.erase(std::min(uri.find('?'), uri.size()));

    // A plus is only a space in a query or a form
    std::string decodedUri = mstr::urlDecode(uri, false);
    // MFile would cut the name off here and use another file
    if (decodedUri.find('?') != std::string::npos)
        return "";

    std::string normalizedUri;
    if (!normalizeAbsolutePath(decodedUri, normalizedUri))
        return "";

    bool uriMatchesRoot = false;
    if (normalizedRootUri == "/")
        uriMatchesRoot = true;
    else if (normalizedUri.compare(0, normalizedRootUri.size(), normalizedRootUri) == 0)
        uriMatchesRoot = (normalizedUri.size() == normalizedRootUri.size()) ||
                         (normalizedUri[normalizedRootUri.size()] == '/');

    if (!uriMatchesRoot)
        return "";

    std::string relativePath = normalizedUri.substr(normalizedRootUri.size());
    if (relativePath.empty())
        relativePath = "/";
    else if (relativePath[0] != '/')
        relativePath = "/" + relativePath;

    std::string resolvedPath;
    if (!resolveUnderRoot(normalizedRootPath, relativePath, resolvedPath))
        return "";

    return resolvedPath;
}

std::string Server::pathToURI(std::string path)
{
    std::string normalizedRootPath;
    std::string normalizedRootUri;
    std::string normalizedPath;

    if (!normalizeAbsolutePath(rootPath, normalizedRootPath) ||
        !normalizeAbsolutePath(rootURI, normalizedRootUri) ||
        !normalizeAbsolutePath(path, normalizedPath))
        return "";

    if (!isInsideRoot(normalizedPath, normalizedRootPath))
        return "";

    if (normalizedRootUri == normalizedRootPath)
        return mstr::urlEncode(normalizedPath);

    std::string suffix = normalizedPath.substr(normalizedRootPath.size());
    if (suffix.empty())
        return mstr::urlEncode(normalizedRootUri);

    if (normalizedRootUri == "/")
        return mstr::urlEncode(suffix);

    return mstr::urlEncode(normalizedRootUri + suffix);
}

static std::string etagOf(const std::string &path, time_t written)
{
    return mstr::sha1(path + std::to_string(written));
}

std::string Server::formatTime(time_t t)
{
    char buf[32];
    struct tm *lt = gmtime(&t);
    // <D:getlastmodified>Tue, 22 Aug 2023 02:37:31 GMT</D:getlastmodified>
    // strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", lt);
    strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", lt);

    return std::string(buf);
}

static void xmlElement(std::string &xml, const char *name, const std::string &value)
{
    xml.append("<").append(name).append(">").append(value).append("</").append(name).append(">\r\n");
}

// A chunk per directory entry would be a packet per directory entry
static constexpr size_t XML_CHUNK_SIZE = 4096;

success_is_true Server::sendMultiStatusResponse(Response &resp, MultiStatusResponse &msr,
                                                std::string &xml)
{
    xml += "<D:response>\r\n";
    xmlElement(xml, "D:href", util_html_escape(msr.href));
    xml += "<D:propstat>\r\n<D:prop>\r\n";
    for (const auto &prop : msr.props)
        xmlElement(xml, prop.first.c_str(), prop.second);
    xmlElement(xml, "D:resourcetype", msr.isCollection ? "<D:collection/>" : "");
    xml += "</D:prop>\r\n";
    xmlElement(xml, "D:status", msr.status);
    xml += "</D:propstat>\r\n</D:response>\r\n";

    if (xml.size() >= XML_CHUNK_SIZE)
    {
        if (resp.sendChunk(xml.data(), xml.size()).is_error())
            RETURN_ERROR_AS_FALSE();
        xml.clear();
    }
    RETURN_SUCCESS_AS_TRUE();
}

// The root is the SD card, and macOS and Windows show this as the size of the drive
static void addQuota(MultiStatusResponse &msr)
{
    if (!fnSDFAT.running())
        return;
    uint64_t total = fnSDFAT.total_bytes();
    uint64_t used = fnSDFAT.used_bytes();
    if (used > total)
        return;
    msr.props["D:quota-available-bytes"] = std::to_string(total - used);
    msr.props["D:quota-used-bytes"] = std::to_string(used);
}

success_is_true Server::sendPropResponse(Response &resp, std::string path, int recurse,
                                         std::string &xml, MFile* hint)
{
    mstr::replaceAll(path, "//", "/");
    std::string uri = pathToURI(path);

    // Use hint MFile when provided (e.g. from a directory listing that already has
    // is_dir and size set), avoiding an extra network round-trip per entry.
    std::unique_ptr<MFile> owned;
    MFile* mfile;
    if (hint) {
        mfile = hint;
    } else {
        owned.reset(MFSOwner::File(path));
        mfile = owned.get();
    }
    bool exists = hint || (mfile && mfile->exists());

    MultiStatusResponse r;
    r.href = uri;

    if (exists)
    {
        r.status = "HTTP/1.1 200 OK";

        time_t written = mfile->getLastWrite();
        r.props["D:creationdate"] = formatISO8601(mfile->getCreationTime());
        r.props["D:getlastmodified"] = formatTime(written);
        r.props["D:getetag"] = etagOf(path, written);
        r.props["D:displayname"] = util_html_escape(getLeafName(path));

        r.isCollection = mfile->isDirectory();
        if (!r.isCollection)
        {
            r.props["D:getcontentlength"] = std::to_string(mfile->size);
            r.props["D:getcontenttype"] = HTTPD_TYPE_OCTET;
        }
        else
        {
            if (r.href.empty() || r.href.back() != '/')
                r.href += '/';
            addQuota(r);
        }
    }
    else
    {
        r.status = "HTTP/1.1 404 Not Found";
    }

    if (sendMultiStatusResponse(resp, r, xml).is_error())
        RETURN_ERROR_AS_FALSE();

    if (r.isCollection && recurse > 0)
    {
        if (path == "/")
        {
            auto sdFile = std::unique_ptr<MFile>(MFSOwner::File("/sd"));
            if (sdFile && sdFile->exists()
                && sendPropResponse(resp, "/sd", recurse - 1, xml).is_error())
                RETURN_ERROR_AS_FALSE();
        }

        mfile->rewindDirectory();
        MFile *de;
        while ((de = mfile->getNextFileInDir()) != nullptr)
        {
            std::unique_ptr<MFile> entry(de);
            if (entry->name == "." || entry->name == "..")
                continue;
            if (isJunkLeafName(entry->name))
                continue;
            // Use path + name so local WebDAV paths are preserved even when
            // this directory's MFile was redirected to a remote base_url.
            // Pass the entry as a hint: it already has is_dir and size set from
            // the directory listing, so sendPropResponse skips the MFSOwner::File()
            // lookup and the extra network round-trips for exists()/isDirectory().
            if (sendPropResponse(resp, path + "/" + entry->name, recurse - 1, xml,
                                 entry.get()).is_error())
                RETURN_ERROR_AS_FALSE();
        }
    }

    RETURN_SUCCESS_AS_TRUE();
}

// True when one path is the other, or holds it. FAT ignores case.
static bool pathsOverlap(const std::string &left, const std::string &right)
{
    size_t length = std::min(left.size(), right.size());
    const std::string &longer = left.size() > right.size() ? left : right;
    return strncasecmp(left.c_str(), right.c_str(), length) == 0
        && (longer.size() == length || longer[length] == '/' || longer[length - 1] == '/');
}

static int copyStatus(int ret, bool replaced)
{
    switch (ret)
    {
    case 0:
        return replaced ? 204 : 201;
    case -ENOSPC:
        return 507;
    default:
        return 500;
    }
}

// http entry points
int Server::doCopy(Request &req, Response &resp)
{
    if (req.getDestination().empty())
        return 400;

    std::string source = uriToPath(req.getPath());
    std::string destination = uriToPath(req.getDestination());

    if (source.empty() || destination.empty())
        return 403;

    auto dstFile = webdav_mfile(destination);
    bool destinationExists = dstFile && dstFile->exists();

    if (isFilteredJunkPath(source) || isFilteredJunkPath(destination))
        return destinationExists ? 204 : 201;

    Debug_printv("req[%s] source[%s]", req.getPath().c_str(), source.c_str());

    if (pathsOverlap(source, destination))
        return 403;

    auto srcFile = webdav_mfile(source);
    if (!srcFile || !srcFile->exists())
        return 404;
    if (!parentIsCollection(destination))
        return 409;

    if (destinationExists)
    {
        if (!req.getOverwrite())
            return 412;
        // What is there is replaced, not merged with
        mfile_rm_rf(destination);
    }

    int recurse = (req.getDepth() == Request::DEPTH_0) ? 0 : 32;
    return copyStatus(mfile_copy_recursive(source, destination, recurse, true), destinationExists);
}

int Server::doDelete(Request &req, Response &resp)
{
    if (req.getDepth() != Request::DEPTH_INFINITY)
        return 400;

    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    if (isFilteredJunkPath(path))
        return 204;

    Debug_printv("req[%s] path[%s]", req.getPath().c_str(), path.c_str());

    auto mfile = webdav_mfile(path);
    if (!mfile || !mfile->exists())
        return 404;

    return mfile_rm_rf(path) == 0 ? 204 : 500;
}

void Server::setFileHeaders(Response &resp, const std::string &path, MFile &mfile)
{
    time_t written = mfile.getLastWrite();
    resp.setHeader("ETag", etagOf(path, written));
    resp.setHeader("Last-Modified", formatTime(written));
    resp.setHeader("Accept-Ranges", "bytes");
    resp.setContentType(HTTPD_TYPE_OCTET);
}

// Returns the status, negative when the response broke off part way.
int Server::doGet(Request &req, Response &resp)
{
    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    if (isFilteredJunkPath(path))
        return 404;

    Debug_printv("req[%s] path[%s]", req.getPath().c_str(), path.c_str());

    auto mfile = webdav_mfile(path);
    if (!mfile || !mfile->exists())
        return 404;

    if (mfile->isDirectory())
        return 405;

    std::unique_ptr<MStream> stream(mfile->getSourceStream(std::ios_base::in));
    if (!stream || !stream->isOpen())
        return 404;

    IoBuffer buffer = allocIoBuffer();
    if (!buffer)
        return 500;

    setFileHeaders(resp, path, *mfile);

    size_t size = stream->size();
    uint32_t count = 0;
    if (size == 0)
    {
        // A network stream may not know its size until it is read
        count = stream->read(buffer.get(), IO_BUFFER_SIZE);
        if (count > 0)
        {
            for (; count > 0; count = stream->read(buffer.get(), IO_BUFFER_SIZE))
            {
                if (resp.sendChunk(reinterpret_cast<char *>(buffer.get()), count).is_error())
                    return -1;
            }
            return resp.closeChunk().is_success() ? 200 : -1;
        }
    }

    int status = 200;
    size_t remaining = size;
    ByteRange range;
    switch (parseRange(req.getHeader("Range"), size, range))
    {
    case RangeResult::Unsatisfiable:
        resp.setHeader("Content-Range", "bytes */" + std::to_string(size));
        return 416;
    case RangeResult::Partial:
        if (!stream->seek(range.first))
            return 500;
        status = 206;
        remaining = range.last - range.first + 1;
        resp.setHeader("Content-Range", "bytes " + std::to_string(range.first) + "-"
                       + std::to_string(range.last) + "/" + std::to_string(size));
        break;
    case RangeResult::WholeFile:
        break;
    }

    resp.setStatus(status);
    if (resp.sendHeaders(remaining).is_error())
        return -1;
    while (remaining > 0)
    {
        count = stream->read(buffer.get(), std::min(remaining, IO_BUFFER_SIZE));
        if (count == 0 || resp.sendRaw(reinterpret_cast<char *>(buffer.get()), count).is_error())
            return -1;
        remaining -= count;
    }
    return status;
}

int Server::doHead(Request &req, Response &resp)
{
    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    if (isFilteredJunkPath(path))
        return 404;

    Debug_printv("req[%s] path[%s]", req.getPath().c_str(), path.c_str());

    auto mfile = webdav_mfile(path);
    if (!mfile || !mfile->exists())
        return 404;

    if (mfile->isDirectory())
        return 200;

    setFileHeaders(resp, path, *mfile);
    return resp.sendHeaders(mfile->size).is_success() ? 200 : -1;
}

int Server::doLock(Request &req, Response &resp)
{
    Debug_printv("req[%s]", req.getPath().c_str());

    static const char *lockToken = "opaquelocktoken:26e57cb3-834d-191a-00de-000042bdecf9";

    resp.setStatus(200);
    resp.setContentType("application/xml;charset=utf-8");
    resp.setHeader("Lock-Token", std::string("<") + lockToken + ">");

    resp.sendChunk("<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n");

    std::ostringstream s;

    s << "<D:prop xmlns:D=\"DAV:\">\r\n";
    s << "<D:lockdiscovery>\r\n";
    s << "<D:activelock>\r\n";
    s << "<D:locktype><D:write/></D:locktype>\r\n";
    s << "<D:lockscope><D:exclusive/></D:lockscope>\r\n";
    s << "<D:depth>0</D:depth>\r\n";
    s << "<D:owner><a:href xmlns:a=\"DAV:\">http://meatloaf.cc</a:href></D:owner>\r\n";
    s << "<D:timeout>Second-600</D:timeout>\r\n";
    s << "<D:locktoken>\r\n";
    s << "<D:href>" << lockToken << "</D:href>\r\n";
    s << "</D:locktoken>\r\n";
    s << "</D:activelock>\r\n";
    s << "</D:lockdiscovery>\r\n";
    s << "</D:prop>";

    //Debug_printv("[%s]", s.str().c_str());

    resp.sendChunk(s.str().c_str());
    resp.closeChunk();

    return 200;
}

int Server::doMkcol(Request &req, Response &resp)
{
    if (req.getContentLength() != 0)
        return 415;

    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    if (isFilteredJunkPath(path))
        return 201;

    Debug_printv("req[%s] path[%s]", req.getPath().c_str(), path.c_str());

    auto mfile = webdav_mfile(path);
    if (mfile && mfile->exists())
        return 405;

    if (!parentIsCollection(path))
        return 409;

    if (!mfile || !mfile->mkDir())
        return 500;

    return 201;
}

int Server::doMove(Request &req, Response &resp)
{
    if (req.getDestination().empty())
        return 400;

    std::string source = uriToPath(req.getPath());
    if (source.empty())
        return 403;

    Debug_printv("req[%s] source[%s]", req.getPath().c_str(), source.c_str());

    auto srcFile = webdav_mfile(source);
    if (!srcFile || !srcFile->exists())
        return 404;

    std::string destination = uriToPath(req.getDestination());
    if (destination.empty())
        return 403;

    auto dstFile = webdav_mfile(destination);
    bool destinationExists = dstFile && dstFile->exists();

    if (isFilteredJunkPath(source) || isFilteredJunkPath(destination))
        return destinationExists ? 204 : 201;

    // On FAT, a new name that only differs in case finds the file itself
    bool changesCase = source != destination
        && strcasecmp(source.c_str(), destination.c_str()) == 0;
    if (changesCase)
        destinationExists = false;
    else if (pathsOverlap(source, destination))
        return 403;

    if (!parentIsCollection(destination))
        return 409;

    if (destinationExists)
    {
        if (!req.getOverwrite())
            return 412;

        mfile_rm_rf(destination);
    }

    if (::rename(source.c_str(), destination.c_str()) == 0)
        return copyStatus(0, destinationExists);

    // Another filesystem, or a network path
    bool isLocal = srcFile->scheme.empty() && dstFile->scheme.empty();
    if (changesCase || (isLocal && errno != EXDEV))
        return copyStatus(-errno, destinationExists);

    int ret = mfile_copy_recursive(source, destination, 32, true);
    if (ret == 0)
        mfile_rm_rf(source);
    return copyStatus(ret, destinationExists);
}

int Server::doOptions(Request &req, Response &resp)
{
    Debug_printv("req[%s]", req.getPath().c_str());
    return 200;
}

static constexpr char XML_TYPE[] = "application/xml;charset=utf-8";
static constexpr size_t MAX_XML_BODY = 4096;

// The request's XML body, nothing if it is too large or did not arrive in full.
static std::optional<std::string> readXMLBody(Request &req)
{
    req.handleExpect();

    std::string body;
    char block[256];
    size_t remaining = req.getContentLength();
    while (req.isChunked() || remaining > 0)
    {
        int received = req.isChunked()
            ? req.readBodyChunked(block, sizeof(block))
            : req.readBody(block, std::min(remaining, sizeof(block)));
        if (received == 0 && req.isChunked())
            break;
        if (received <= 0 || body.size() + received > MAX_XML_BODY)
            return std::nullopt;
        body.append(block, received);
        if (!req.isChunked())
            remaining -= received;
    }
    return body;
}

int Server::doPropfind(Request &req, Response &resp)
{
    // Every property is sent whichever ones it asks for
    auto body = readXMLBody(req);
    if (!body || !parseRequestXML(*body))
        return 400;

    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    if (isFilteredJunkPath(path))
        return 404;

    Debug_printv("req[%s] path[%s]", req.getPath().c_str(), path.c_str());

    auto mfile = webdav_mfile(path);
    if (!mfile || !mfile->exists())
        return 404;

    if (req.getHeader("Depth") == "infinity")
    {
        static constexpr char FINITE_DEPTH[] =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
            "<D:error xmlns:D=\"DAV:\"><D:propfind-finite-depth/></D:error>\r\n";
        resp.setStatus(403);
        resp.setContentType(XML_TYPE);
        return resp.sendBody(FINITE_DEPTH).is_success() ? 403 : -1;
    }

    // Without a Depth header the client means the whole tree, but can do with one level of it
    int recurse = (req.getDepth() == Request::DEPTH_0) ? 0 : 1;

    resp.setStatus(207);
    resp.setContentType(XML_TYPE);

    std::string xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
                      "<D:multistatus xmlns:D=\"DAV:\">\r\n";
    // Pass mfile as hint so sendPropResponse doesn't create a second MFile
    // for the same path, avoiding a duplicate exists()/isDirectory() round-trip.
    if (sendPropResponse(resp, path, recurse, xml, mfile.get()).is_error())
        return -1;
    xml += "</D:multistatus>\r\n";
    if (resp.sendChunk(xml.data(), xml.size()).is_error() || resp.closeChunk().is_error())
        return -1;

    return 207;
}

int Server::doProppatch(Request &req, Response &resp)
{
    auto body = readXMLBody(req);
    auto request = body ? parseRequestXML(*body) : std::nullopt;
    if (!request)
        return 400;

    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    if (isFilteredJunkPath(path))
        return 404;

    {
        auto mfile = webdav_mfile(path);
        if (!mfile || !mfile->exists())
            return 404;
    }

    std::string href = pathToURI(path);
    if (href.empty())
        return 403;

    // Nothing is stored, but Windows gives up on a copy unless its properties are said to be set
    std::string xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
                      "<D:multistatus xmlns:D=\"DAV:\">\r\n<D:response>\r\n";
    xmlElement(xml, "D:href", util_html_escape(href));
    xml += "<D:propstat>\r\n<D:prop>";
    for (const std::string &property : request->properties)
        xml += property;
    xml += "</D:prop>\r\n";
    xmlElement(xml, "D:status", "HTTP/1.1 200 OK");
    xml += "</D:propstat>\r\n</D:response>\r\n</D:multistatus>\r\n";

    resp.setStatus(207);
    resp.setContentType(XML_TYPE);
    return resp.sendBody(xml.data(), xml.size()).is_success() ? 207 : -1;
}

// Writes the request body to the stream. Returns 0, or the status to answer with.
static int receiveFile(Request &req, MStream &stream)
{
    IoBuffer buffer = allocIoBuffer();
    if (!buffer)
        return 500;

    req.handleExpect();

    // The body arrives a packet at a time, but the SD card is only fast with larger writes
    size_t remaining = req.getContentLength();
    size_t filled = 0;
    while (req.isChunked() || remaining > 0)
    {
        char *target = reinterpret_cast<char *>(buffer.get()) + filled;
        size_t space = IO_BUFFER_SIZE - filled;
        int received = req.isChunked() ? req.readBodyChunked(target, space)
                                       : req.readBody(target, std::min(remaining, space));
        if (received == 0 && req.isChunked())
            break;
        if (received <= 0)
            return 400;
        if (!req.isChunked())
            remaining -= received;

        filled += received;
        if (filled == IO_BUFFER_SIZE)
        {
            if (stream.write(buffer.get(), filled) != filled)
                return 507;
            filled = 0;
        }
    }
    if (filled > 0 && stream.write(buffer.get(), filled) != filled)
        return 507;
    return 0;
}

int Server::doPut(Request &req, Response &resp)
{
    std::string path = uriToPath(req.getPath());

    if (path.empty())
        return 403;

    // Use FlashMFile for local paths so .gz files aren't routed to ArchiveMFileSystem
    // (ArchiveMFile::exists() always returns true, and it can't open a write stream).
    std::unique_ptr<MFile> mfile;
    if (path.find("://") != std::string::npos)
        mfile.reset(MFSOwner::File(path));
    else
        mfile.reset(new FlashMFile(path));

    if (isFilteredJunkPath(path))
    {
        bool exists = mfile && mfile->exists();
        discardRequestBody(req);
        return exists ? 200 : 201;
    }

    Debug_printv("req[%s] path[%s]", req.getPath().c_str(), path.c_str());

    // Opening the file would create the missing folders
    if (!parentIsCollection(path))
    {
        discardRequestBody(req);
        return 409;
    }

    bool exists = mfile && mfile->exists();
    if (exists && mfile->isDirectory())
    {
        discardRequestBody(req);
        return 405;
    }

    std::unique_ptr<MStream> stream(mfile ? mfile->getSourceStream(std::ios_base::out) : nullptr);
    if (!stream || !stream->isOpen())
    {
        discardRequestBody(req);
        return 500;
    }

    int status = receiveFile(req, *stream);
    stream->close();
    if (status == 0 && stream->error())
        status = 507;

    if (status != 0)
    {
        // Better no file than one that looks complete
        mfile->remove();
        return status;
    }
    return exists ? 200 : 201;
}

int Server::doUnlock(Request &req, Response &resp)
{
    Debug_printv("req[%s]", req.getPath().c_str());
    resp.setHeader("Lock-Token", "<opaquelocktoken:26e57cb3-834d-191a-00de-000042bdecf9>");
    return 204;
}
