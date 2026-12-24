#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright 2024-2026 Jim Kennedy
"""Serve a directory on a free port, for the browser tests: static-server.py <directory>

`python3 -m http.server` queues 5 connections. A page asks for more files than that at
once, and one that does not fit is dropped, which left a page waiting until its test
timed out: one to three tests of each full run, never the same ones.
"""

import functools
import http.server
import sys


class Server(http.server.ThreadingHTTPServer):
    request_queue_size = 128


handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=sys.argv[1])
with Server(("127.0.0.1", 0), handler) as server:
    print(f"port {server.server_address[1]}", flush=True)
    server.serve_forever()
