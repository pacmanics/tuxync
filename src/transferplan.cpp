// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "transferplan.h"
#include <fcntl.h>
#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>

bool TransferJob::unchanged(const QFile &file) const {
    struct stat value = {};
    return fstat(file.handle(), &value) == 0 && S_ISREG(value.st_mode) && value.st_dev == device &&
           value.st_ino == inode && value.st_size == size && value.st_mtim.tv_sec == modified &&
           value.st_mtim.tv_nsec == nanos;
}

bool TransferJob::openSource(QFile &file) const {
    if (directory) {
        struct stat info = {};
        return lstat(QFile::encodeName(path).constData(), &info) == 0 && S_ISDIR(info.st_mode) &&
               info.st_dev == device && info.st_ino == inode;
    }
    const int fd =
        ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return false;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return false;
    }
    if (unchanged(file))
        return true;
    file.close();
    return false;
}

TransferPlan TransferPlan::prepare(const QStringList &paths, const QString &peer, bool paste,
                                   bool includeHidden, bool supportsFolders) {
    namespace fs = std::filesystem;
    TransferPlan result;
    QSet<QString> names;
    for (const auto &path : paths) {
        QFileInfo root(QDir::cleanPath(path));
        if (!root.isAbsolute() || root.fileName().isEmpty() || root.isHidden() ||
            root.isSymLink() || names.contains(root.fileName()))
            return {{}, "Select visible local items with distinct names. Links are unsupported."};
        names.insert(root.fileName());
        const auto start = result.jobs.size();
        bool folder = root.isDir();
        if (folder && !supportsFolders)
            return {{}, "Update both computers to send folders."};
        auto append = [&](const QFileInfo &info) {
            TransferJob job;
            job.peer = peer;
            job.path = info.absoluteFilePath();
            job.name = root.dir().relativeFilePath(job.path);
            job.directory = info.isDir();
            if ((!job.directory && !info.isFile()) || !info.isReadable() || info.isSymLink() ||
                job.name.size() > 2048 || job.name.contains('\\'))
                return false;
            struct stat value = {};
            if (lstat(QFile::encodeName(job.path).constData(), &value) != 0 ||
                (job.directory ? !S_ISDIR(value.st_mode) : !S_ISREG(value.st_mode)))
                return false;
            job.size = job.directory ? 0 : value.st_size;
            job.device = value.st_dev;
            job.inode = value.st_ino;
            job.modified = value.st_mtim.tv_sec;
            job.nanos = value.st_mtim.tv_nsec;
            result.jobs.append(job);
            return true;
        };
        if (!append(root))
            return {{}, "Check file names and read access."};
        if (!folder)
            continue;
        std::error_code error;
        fs::recursive_directory_iterator it(root.filesystemFilePath(), error), end;
        for (; !error && it != end; it.increment(error)) {
            QFileInfo entry(it->path());
            if (!includeHidden && entry.fileName().startsWith('.')) {
                it.disable_recursion_pending();
                continue;
            }
            if (entry.isSymLink())
                continue;
            if (entry.filesystemFilePath() != it->path() || !append(entry))
                return {{}, "Cannot read the complete folder. Check names and permissions."};
        }
        if (error)
            return {{}, "Folder contents changed or could not be read."};
        if (!paste) {
            result.jobs[start].first = true;
            for (auto i = start; i < result.jobs.size(); ++i)
                result.jobs[i].treeCount = result.jobs.size() - i;
        }
    }
    if (paste && !result.jobs.empty()) {
        result.jobs.first().first = true;
        qint64 left = result.jobs.size();
        for (auto &job : result.jobs)
            job.pasteCount = left--;
    }
    qint64 total = 0;
    qsizetype start = 0;
    for (qsizetype i = 0; i < result.jobs.size(); ++i) {
        auto &job = result.jobs[i];
        if (job.size < 0 || job.size > std::numeric_limits<qint64>::max() - total)
            return {{}, "Selection exceeds the transfer size limit."};
        job.offset = total;
        total += job.size;
        if (job.treeCount <= 1 && job.pasteCount <= 1) {
            for (; start <= i; ++start)
                result.jobs[start].total = total;
            total = 0;
        }
    }
    return result;
}
