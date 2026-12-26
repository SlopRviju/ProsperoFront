// license:BSD-3-Clause
//============================================================
//
//  protocol.h - what the frontend and its service say to each
//  other
//
//  A title can neither start another one and still be there when
//  it ends, nor leave its sandbox by itself.  The service, a small
//  program sent to the console's ELF loader, does both for it.
//
//  One question for each connection to 127.0.0.1, lines of text
//  ending with an empty one:
//
//      PROSPEROFRONT <version>     the service must be this one
//      HELLO                       is anybody there?
//      FREE <pid>                  let the frontend see the disks
//      LAUNCH <title> <back> <gap> start a title when the frontend
//      ARG <text>                  has closed, with these arguments;
//                                  <back> is 1 to start the frontend
//                                  again when it ends, which is
//                                  when it is gone for <gap> ms
//      LAST                        how the last start went, once
//      QUIT                        make room for a newer version
//
//  The answer starts with "OK" or "NO", then a space and words.
//  LAST answers "OK none", "OK back" or "OK failed <code>".
//
//============================================================
#ifndef PROSPEROFRONT_PROTOCOL_H
#define PROSPEROFRONT_PROTOCOL_H

#pragma once

#define SERVICE_VERSION "2"
#define FRONTEND_TITLE "PPSA99290"

constexpr unsigned short SERVICE_PORT = 9147;

#endif // PROSPEROFRONT_PROTOCOL_H
