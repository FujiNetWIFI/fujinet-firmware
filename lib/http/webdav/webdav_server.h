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

#pragma once

#include "dav_locks.h"
#include "dav_xml.h"
#include "request.h"
#include "response.h"
#include "transfer_worker.h"
#include "meatloaf.h"

namespace WebDav {

class Server {
public:
        Server(std::string rootURI, std::string rootPath);
        ~Server() {};

        std::string pathToURI(std::string path);
        std::string uriToPath(std::string uri);

        int doCopy(Request &req, Response &resp);
        int doDelete(Request &req, Response &resp);
        int doGet(Request &req, Response &resp);
        int doHead(Request &req, Response &resp);
        int doLock(Request &req, Response &resp);
        int doMkcol(Request &req, Response &resp);
        int doMove(Request &req, Response &resp);
        int doOptions(Request &req, Response &resp);
        int doPropfind(Request &req, Response &resp);
        int doProppatch(Request &req, Response &resp);
        int doPut(Request &req, Response &resp);
        int doUnlock(Request &req, Response &resp);

        // True when this request must not run while another one uses the file at inUse
        bool interferes(Request &req, int method, const std::string &inUse, bool beingWritten);

        TransferWorker transfers;

private:
        std::string rootURI, rootPath;
        LockTable _locks;

        std::string formatTime(time_t t);
        // 0 when the request may change these paths, else the status to refuse it with
        int checkLocks(Request &req, std::initializer_list<std::string> paths);
        // These return the status to answer with
        int refreshLock(Request &req, const std::string &path);
        int takeLock(Request &req, Response &resp, const std::string &path,
                     const RequestXML &wanted);
        bool isTrue(const IfCondition &condition, const std::string &path);
        std::string lockDiscovery(const std::string &path);
        void setFileHeaders(Response &resp, const std::string &path, MFile &mfile);
        success_is_true sendPropResponse(Response &resp, std::string path, int recurse,
                                         std::string &xml, MFile* hint = nullptr);
        // Adds to xml, and sends it on once there is enough for a packet or more
        success_is_true sendMultiStatusResponse(Response &resp, MultiStatusResponse &msr,
                                                std::string &xml);
};

} // namespace