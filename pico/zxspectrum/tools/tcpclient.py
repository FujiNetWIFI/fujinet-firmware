#!/usr/bin/env python3
"""tcpclient.py PORT TEXT LOG [SECS] -- the rig's client for a Spectrum that listens: connects
to 127.0.0.1:PORT once something listens there (for SECS, default 180), sends TEXT and CR LF
(SpectraNet's streams end a line at the LF) and logs the reply, read to an LF or 20 s of quiet.
"""

import socket
import sys
import time


def main():
    port, text, log = int(sys.argv[1]), sys.argv[2], sys.argv[3]
    deadline = time.monotonic() + (float(sys.argv[4]) if len(sys.argv) > 4 else 180)
    while True:
        try:
            conn = socket.create_connection(("127.0.0.1", port), timeout=2)
            break
        except OSError:
            if time.monotonic() > deadline:
                sys.exit("tcpclient.py: nothing listened on %d" % port)
            time.sleep(0.5)
    with conn, open(log, "wb") as out:
        time.sleep(2)                        # let the Spectrum's INPUT # start
        conn.sendall(text.encode() + b"\r\n")
        conn.settimeout(20)
        reply = b""
        try:
            while b"\n" not in reply:
                part = conn.recv(256)
                if not part:
                    break
                reply += part
        except socket.timeout:
            pass
        out.write(reply)


if __name__ == "__main__":
    main()
