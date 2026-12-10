# 0007: 16 sockets and LRU purge

- **Status:** accepted
- **Date:** 2026-12-10

## Context
With the page open in a browser, new connections failed:
`httpd_accept_conn: error in accept (23)` (ENFILE). lwIP defaults to 10
sockets; two HTTP servers use 4 (listen + control each) and mDNS more,
leaving about 4 for clients. A browser keeps several keep-alive connections
open (page, `/status` polling, stream).

## Decision
`CONFIG_LWIP_MAX_SOCKETS=16`; port 80 allows 6 clients, port 81 allows 3;
`lru_purge_enable` on both, so a full server closes its oldest idle
connection instead of refusing new ones.

## Alternatives considered
- One HTTP server: see {doc}`0005-web-servers-and-zero-copy`.
- Shorter keep-alive only: does not help with polling browsers.

## Consequences
A few hundred bytes of RAM per extra socket. A purged connection fails once;
browsers retry.

## Evidence
Before: accept errors with one browser plus a test client, at VGA as well as
SVGA. After: 12 parallel `/status` requests plus snapshots during a stream,
38 of 39 OK, no accept errors.
