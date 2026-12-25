// imagewriter.h - Virtual Apple ImageWriter II serial printer
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef IMAGEWRITER_H
#define IMAGEWRITER_H

#include <stddef.h>

class SERDPort;

// Returns true if the serial pref value selects the virtual ImageWriter II
// printer ("imagewriter", case-insensitive).
extern bool IsImageWriterSerialSpec(const char *spec);

// Creates a SERDPort implementing a virtual Apple ImageWriter II that
// rasterizes incoming print jobs and opens the host Print dialog.
extern SERDPort *CreateImageWriterSERDPort();

#ifndef _WIN32
// Presents a rendered PDF document using the host's native Print dialog
// (macOS NSPrintOperation) or default PDF viewer (Linux xdg-open).
extern bool PresentImageWriterPDF(const unsigned char *pdf_data, size_t pdf_len, const char *job_title);
#endif

#endif
