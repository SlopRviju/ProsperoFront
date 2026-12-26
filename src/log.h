// license:BSD-3-Clause
//============================================================
//
//  log.h - what the frontend writes about itself
//
//============================================================
#ifndef PROSPEROFRONT_LOG_H
#define PROSPEROFRONT_LOG_H

#pragma once

// a line, without its end: main.cpp sends it to the kernel log and to a file
void log_line(char const *format, ...) __attribute__((format(printf, 1, 2)));

#endif // PROSPEROFRONT_LOG_H
