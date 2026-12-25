// launcher_print_spool.cpp - Print spool broker for sandboxed Chameleon VMs
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sysdeps.h"
#include "launcher_print_spool.h"
#include "imagewriter.h"

#if !defined(_WIN32) && defined(ENABLE_SANDBOX)

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string CreatePrintSpoolDir()
{
	const char *tmp = std::getenv("TMPDIR");
	if (!tmp || !*tmp) {
		tmp = "/tmp";
	}
	std::string tmpl(tmp);
	if (!tmpl.empty() && tmpl.back() != '/') {
		tmpl += '/';
	}
	tmpl += "chameleon_print_XXXXXX";
	std::vector<char> buf(tmpl.begin(), tmpl.end());
	buf.push_back('\0');
	if (!mkdtemp(buf.data())) {
		return std::string();
	}
	return std::string(buf.data());
}

std::vector<std::string> ListSpooledPdfNames(const std::string &dir)
{
	std::vector<std::string> pdf_files;
	DIR *d = opendir(dir.c_str());
	if (!d) {
		return pdf_files;
	}
	while (struct dirent *ent = readdir(d)) {
		std::string name(ent->d_name);
		if (name.size() > 4 && name.compare(name.size() - 4, 4, ".pdf") == 0) {
			pdf_files.push_back(std::move(name));
		}
	}
	closedir(d);
	std::sort(pdf_files.begin(), pdf_files.end());
	return pdf_files;
}

bool ReadAndConsumeSpooledPdf(const std::string &full_path,
                              uid_t expected_uid,
                              std::vector<uint8> &out_pdf)
{
	constexpr size_t kMaxSpooledPdfBytes = 128u * 1024u * 1024u;
	out_pdf.clear();

	// O_NONBLOCK prevents blocking the launcher UI thread if the sandboxed VM created a FIFO.
	int open_flags = O_RDONLY | O_NOFOLLOW | O_NONBLOCK;
#ifdef O_CLOEXEC
	open_flags |= O_CLOEXEC;
#endif
	int fd = ::open(full_path.c_str(), open_flags);
	if (fd < 0) {
		if (unlink(full_path.c_str()) != 0 && (errno == EISDIR || errno == EPERM)) {
			rmdir(full_path.c_str());
		}
		return false;
	}

	struct stat st;
	bool valid = false;
	bool is_dir = false;
	if (fstat(fd, &st) == 0) {
		is_dir = S_ISDIR(st.st_mode);
		if (S_ISREG(st.st_mode) && st.st_nlink == 1 && st.st_uid == expected_uid &&
		    st.st_size >= 8 && static_cast<size_t>(st.st_size) <= kMaxSpooledPdfBytes) {
			const size_t total = static_cast<size_t>(st.st_size);
			out_pdf.resize(total);
			size_t got = 0;
			while (got < total) {
				ssize_t n = ::read(fd, out_pdf.data() + got, total - got);
				if (n < 0) {
					if (errno == EINTR) {
						continue;
					}
					break;
				}
				if (n == 0) {
					break;
				}
				got += static_cast<size_t>(n);
			}
			if (got == total && std::memcmp(out_pdf.data(), "%PDF-", 5) == 0) {
				valid = true;
			}
		}
	}
	::close(fd);

	if (is_dir) {
		std::error_code ec;
		fs::remove_all(fs::path(full_path), ec);
	} else {
		unlink(full_path.c_str());
	}
	return valid;
}

} // namespace

void LauncherPrintSpool::StartForSandbox(VmSandboxConfig &sandbox_cfg)
{
	Cleanup();
	if (sandbox_cfg.enabled && PlatformIsSandboxSupported()) {
		spool_dir_ = CreatePrintSpoolDir();
		if (!spool_dir_.empty()) {
			sandbox_cfg.rw_paths.push_back(spool_dir_ + "/");
			sandbox_cfg.print_spool_dir = spool_dir_;
		}
	}
}

void LauncherPrintSpool::Poll(const std::string &vm_name, bool force)
{
	if (spool_dir_.empty()) {
		return;
	}
	const auto now = std::chrono::steady_clock::now();
	if (!force && now < next_poll_) {
		return;
	}
	next_poll_ = now + std::chrono::milliseconds(150);

	constexpr size_t kMaxJobsPerTick = 1u;
	constexpr size_t kMaxJobsOnExit = 8u;
	const size_t max_jobs = force ? kMaxJobsOnExit : kMaxJobsPerTick;
	const uid_t my_uid = geteuid();
	size_t presented = 0;

	for (const auto &name : ListSpooledPdfNames(spool_dir_)) {
		if (presented >= max_jobs) {
			break;
		}
		std::vector<uint8> pdf;
		if (ReadAndConsumeSpooledPdf(spool_dir_ + "/" + name, my_uid, pdf)) {
			std::string title = vm_name.empty()
				? std::string("ImageWriter II Document")
				: (vm_name + " - ImageWriter II");
			PresentImageWriterPDF(pdf.data(), pdf.size(), title.c_str());
			++presented;
		}
	}
}

void LauncherPrintSpool::Cleanup()
{
	if (spool_dir_.empty()) {
		return;
	}
	std::error_code ec;
	fs::remove_all(fs::path(spool_dir_), ec);
	spool_dir_.clear();
}

#else

void LauncherPrintSpool::StartForSandbox(VmSandboxConfig &sandbox_cfg)
{
	(void)sandbox_cfg;
}

void LauncherPrintSpool::Poll(const std::string &vm_name, bool force)
{
	(void)vm_name;
	(void)force;
}

void LauncherPrintSpool::Cleanup()
{
}

#endif // !defined(_WIN32) && defined(ENABLE_SANDBOX)
