// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "share.h"
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
static QString updateName(const QString &version) {
    return "Tuxync-" + version + "-x86_64.AppImage";
}

static bool appImage(QFile &file) {
    const auto header = file.peek(11);
    return header.startsWith("\x7f"
                             "ELF") &&
           header.mid(8) == QByteArray("AI\002", 3);
}

Sharing::Sharing(Service &s) : service(s), desktop(this), clipboard(s) {
    // Pin the file identity before an update can replace the launcher at the same path.
    const auto launcher = qEnvironmentVariable("TUXYNC_APPIMAGE");
    if (!launcher.isEmpty())
        runningImage = TransferPlan::prepare({launcher}, {}, false, false, false).jobs.value(0);
    desktop.report = [this](QString message) { status = message; };
    selectionExpiry.setSingleShot(true);
    selectionExpiry.setTimerType(Qt::PreciseTimer);
    connect(&selectionExpiry, &QTimer::timeout, this, &Sharing::forgetSelection);
    updates.setInterval(250);
    connect(&updates, &QTimer::timeout, this, [this] {
        if (!dest && !sending())
            updates.stop();
        service.refresh();
    });
    connect(qGuiApp->clipboard(), &QClipboard::dataChanged, this, [this] { copy(); });
}
bool Sharing::canPaste(QString id) const {
    return service.permits(id, "clipboard") && service.permits(id, "files");
}
void Sharing::cancelAutomatic(QString id) {
    eligible.remove(id);
    if (dropPeer == id && !service.input.canDrag(id))
        desktop.cancel();
    queue.removeIf([&](const Job &j) {
        return j.peer == id && j.autoCopy && (j.drop.x() < 0 || !service.input.canDrag(id));
    });
    if ((sending() && current.peer == id && current.autoCopy) ||
        (receivingAuto && batch.belongsTo(id)))
        cancelPaste(id);
}

void Sharing::cancelPaste(QString id) {
    queue.removeIf([&](const Job &j) {
        return j.peer == id && j.pasteCount && (j.drop.x() < 0 || !service.input.canDrag(id));
    });
    if (sending() && current.peer == id && current.pasteCount &&
        (current.drop.x() < 0 || !service.input.canDrag(id))) {
        source.close();
        waiting = false;
        if (auto l = service.link(id, true))
            l->post({{"t", "cancel"}});
        QTimer::singleShot(0, this, [this] { pump(); });
    }
    if (batch.belongsTo(id) && !batch.manualFolder() &&
        (dropPoint.x() < 0 || !service.input.canDrag(id))) {
        if (dest && receivingPaste) {
            delete dest;
            dest = nullptr;
            if (auto l = service.link(id, true))
                l->post({{"t", "failed"}});
        }
        batch.reset();
    }
}
bool Sharing::automatic(const QString &id) const {
    return canPaste(id) && directFiles(id);
}
bool Sharing::directFiles(const QString &id) const {
    return service.input.supportsFileSwitch() && service.permits(id, "files") &&
           service.permits(id, "input") &&
           service.peers.value(id).toObject().value("autoCopy").toBool();
}

void Sharing::forgetSelection() {
    pendingFiles.clear();
    eligible.clear();
    selectionExpiry.stop();
    selectionAge.invalidate();
}

void Sharing::rememberSelection(const QMimeData *data) {
    if (!data || !FileClipboard::containsFiles(data) || service.input.active >= 0 ||
        (service.client() && !service.input.recentRemoteCopy()))
        return;
    for (auto link : service.links)
        if (!link->bulk && link->live && link->remoteAutoCopy && automatic(link->id))
            eligible.insert(link->id);
    if (eligible.isEmpty())
        return;
    auto owner = service.input.fileManagerOwner();
    if (!owner)
        return;
    auto paths = FileClipboard::selection(data);
    if (paths.empty() || service.input.fileManagerOwner() != owner)
        return;
    pendingFiles = paths;
    selectionAge.start();
    selectionExpiry.start(30000);
}

void Sharing::cross(const QString &id) {
    if (selectionAge.isValid() && selectionAge.elapsed() < 30000 && eligible.contains(id) &&
        automatic(id))
        enqueue(id, pendingFiles, true, true);
    forgetSelection();
}

void Sharing::copy() {
    forgetSelection();
    batch.clipboardChanged();
    if (qGuiApp->clipboard()->ownsClipboard()) {
        clipboard.cancelIncoming();
        return;
    }
    if (std::none_of(service.links.cbegin(), service.links.cend(), [&](Link *link) {
            return link->bulk && link->live && service.permits(link->id, "clipboard");
        }))
        return;
    auto data = qGuiApp->clipboard()->mimeData();
    if (!data || FileClipboard::containsFiles(data)) {
        clipboard.reset();
        rememberSelection(data);
        return;
    }
    if (!clipboard.send(data))
        status = "Clipboard exceeds transfer limit for a connected computer";
}
Json Sharing::progress() const {
    const bool outgoingActive = sending();
    if (!outgoingActive && !dest)
        return {};
    const auto size = outgoingActive ? current.total : incomingTotal;
    const auto done =
        outgoingActive ? current.offset + current.done : incomingOffset + incomingSize - remaining;
    const auto duration = outgoingActive ? elapsed.elapsed() : receiving.elapsed();
    const auto rate = 1000.0 * done / qMax<qint64>(1, duration);
    return {{"direction", outgoingActive ? "Sending" : "Receiving"},
            {"size", size},
            {"done", done},
            {"name", outgoingActive ? current.name : QFileInfo(target).fileName()},
            {"rate", rate >= double(std::numeric_limits<qint64>::max())
                         ? std::numeric_limits<qint64>::max()
                         : qint64(rate)},
            {"queued", outgoingActive ? qint64(queue.size()) : incomingQueued}};
}
void Sharing::enqueue(QString id, QStringList paths, bool paste, bool autoCopy, QPoint drop,
                      bool includeHidden) {
    auto control = service.link(id);
    if (drop.x() >= 0 && !service.input.canDrag(id))
        return;
    if (paste && drop.x() < 0 && (!canPaste(id) || !control || !control->remotePaste)) {
        status = "Enable clipboard and file sharing on both computers";
        return;
    }
    if (!service.permits(id, "files") || !service.link(id, true)) {
        status = "No authorized data connection";
        return;
    }
    const bool update = control && control->updateOnly;
    if (update &&
        (service.client() || paste || autoCopy || includeHidden || !control->remoteFiles.toBool() ||
         paths.size() != 1 || paths.first() != qEnvironmentVariable("TUXYNC_APPIMAGE"))) {
        status = "Versions differ. Only the running main system AppImage can be sent.";
        return;
    }
    if (update && service.updateBusy()) {
        status = "Finish the current operation before sending an update.";
        return;
    }
    status = "Preparing transfer…";
    auto watcher = new QFutureWatcher<TransferPlan>(this);
    int ticket = generation, peerTicket = peerGeneration.value(id);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, ticket, peerTicket, autoCopy, id, drop, update] {
                watcher->deleteLater();
                if (ticket != generation || peerTicket != peerGeneration.value(id))
                    return;
                if (drop.x() >= 0 ? !service.input.canDrag(id)
                                  : autoCopy && (!automatic(id) || !service.link(id) ||
                                                 !service.link(id)->remoteAutoCopy))
                    return;
                auto plan = watcher->result();
                auto &list = plan.jobs;
                if (list.empty()) {
                    status = plan.error.isEmpty() ? "No readable files" : plan.error;
                    return;
                }
                if (update) {
                    if (list.size() != 1 || list.first().directory)
                        return;
                    list.first().name = updateName(TUXYNC_VERSION);
                }
                for (auto &job : list) {
                    job.autoCopy = autoCopy;
                    job.drop = drop;
                    queue.enqueue(job);
                }
                pump();
            });
    watcher->setFuture(QtConcurrent::run(&TransferPlan::prepare, paths, id, paste,
                                         includeHidden && !autoCopy,
                                         control && control->remoteFolders));
}
void Sharing::cancel(QString id) {
    if (id.isEmpty() || id == dropPeer)
        desktop.cancel();
    forgetSelection();
    if (id.isEmpty() || batch.belongsTo(id))
        batch.reset();
    if (id.isEmpty())
        ++generation;
    else
        ++peerGeneration[id];
    queue.removeIf([&](auto &j) { return id.isEmpty() || id == j.peer; });
    if (sending() && (id.isEmpty() || current.peer == id)) {
        source.close();
        waiting = false;
        status = "Send cancelled";
        if (auto l = service.link(current.peer, true))
            l->post({{"t", "cancel"}});
    }
    if (dest && (id.isEmpty() || sender == id)) {
        delete dest;
        dest = nullptr;
        status = "Receive cancelled";
        if (auto l = service.link(sender, true))
            l->post({{"t", "failed"}});
    }
    QTimer::singleShot(0, this, [this] { pump(); });
}
void Sharing::pump() {
    if (waiting)
        return;
    if (!sending()) {
        if (queue.empty())
            return;
        current = queue.dequeue();
        if (!current.openSource(source)) {
            if (current.pasteCount || current.treeCount)
                if (auto l = service.link(current.peer, true))
                    l->post({{"t", "cancel"}});
            status = "Source changed or unreadable";
            cancel(current.peer);
            return;
        }
        const auto control = service.link(current.peer);
        if (control && control->updateOnly && !runningImage.unchanged(source)) {
            cancel(current.peer);
            status = "The AppImage changed. Restart Tuxync before sending an update.";
            return;
        }
        if (!control ||
            (!control->sameVersion &&
             (!control->updateOnly || service.client() ||
              current.name != updateName(TUXYNC_VERSION) ||
              current.path != qEnvironmentVariable("TUXYNC_APPIMAGE") || !appImage(source)))) {
            cancel(current.peer);
            status = "Cannot send this file across different versions.";
            return;
        }
        if (current.first || (!current.treeCount && !current.pasteCount))
            elapsed.start();
        if (!updates.isActive())
            updates.start();
        finishing = false;
        outgoing.reset();
        offered = false;
    }
    auto l = service.link(current.peer, true);
    if (current.drop.x() >= 0
            ? !service.input.canDrag(current.peer)
            : current.autoCopy && (!automatic(current.peer) || !service.link(current.peer) ||
                                   !service.link(current.peer)->remoteAutoCopy)) {
        cancelAutomatic(current.peer);
        return;
    }
    if (current.pasteCount && current.drop.x() < 0 && !canPaste(current.peer)) {
        cancelPaste(current.peer);
        return;
    }
    if (!l || !service.permits(current.peer, "files")) {
        cancel(current.peer);
        return;
    }
    waiting = true;
    if (!offered) {
        offered = true;
        Json offer{{"t", "offer"}, {"name", current.name}, {"size", current.size}};
        if (auto control = service.link(current.peer);
            control && control->updateOnly && control->remoteUpdates)
            offer["installUpdate"] = true;
        if (current.pasteCount || current.treeCount) {
            offer["total"] = current.total;
            offer["offset"] = current.offset;
        }
        if (current.directory) {
            offer["directory"] = true;
            finishing = true;
        }
        if (current.treeCount) {
            offer["treeCount"] = current.treeCount;
            offer["first"] = current.first;
        }
        if (current.pasteCount) {
            offer["pasteCount"] = current.pasteCount;
            offer["first"] = current.first;
            offer["autoCopy"] = current.autoCopy;
            if (current.drop.x() >= 0)
                offer["drop"] = Array{current.drop.x(), current.drop.y()};
        }
        l->post(offer);
        return;
    }
    if (current.done == current.size) {
        if (!current.unchanged(source)) {
            cancel(current.peer);
            status = "Source changed during transfer";
            return;
        }
        finishing = true;
        l->post({{"t", "finish"}, {"hash", QString::fromLatin1(outgoing.result().toHex())}});
        return;
    }
    auto block = source.read(qMin<qint64>(49152, current.size - current.done));
    if (block.isEmpty()) {
        cancel(current.peer);
        status = "Source changed or unreadable";
        return;
    }
    current.done += block.size();
    outgoing.addData(block);
    l->post({{"t", "data"}, {"bytes", QString::fromLatin1(block.toBase64())}});
}
static bool writeAt(int fd, const QByteArray &bytes, qint64 offset) {
    qsizetype done = 0;
    while (done < bytes.size()) {
        const auto count = pwrite(fd, bytes.constData() + done, bytes.size() - done, offset + done);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            break;
        done += count;
    }
    return close(fd) == 0 && done == bytes.size();
}

void Sharing::writeBlock(Link *link, QByteArray bytes) {
    // Cancellation can unlink the staging file while a disk write is still blocked.
    const int fd = fcntl(dest->handle(), F_DUPFD_CLOEXEC, 0);
    if (fd < 0) {
        cancel(sender);
        status = "Cannot open the receiving file for writing";
        return;
    }
    writing = true;
    auto task = new QFutureWatcher<bool>(this);
    connect(task, &QFutureWatcherBase::finished, this,
            [this, task, file = QPointer(dest), connection = QPointer(link), bytes] {
                writing = false;
                task->deleteLater();
                if (!file || file != dest || !connection ||
                    service.link(sender, true) != connection)
                    return;
                if (!task->result()) {
                    cancel(sender);
                    status = "Write failed. Check free space and destination permissions.";
                    return;
                }
                remaining -= bytes.size();
                incoming.addData(bytes);
                connection->post({{"t", "ack"}});
            });
    task->setFuture(QtConcurrent::run(writeAt, fd, std::move(bytes), incomingSize - remaining));
}

bool Sharing::receive(Link *l, Json m) {
    auto t = m["t"].toString();
    if (t == "clip" || t == "clipPart" || t == "clipNext")
        return clipboard.receive(l, m);
    if (!service.permits(l->id, "files")) {
        if (t == "offer")
            l->post({{"t", "failed"}, {"reason", "permission"}});
        return true;
    }
    if (t == "ack" || t == "failed" || t == "ok") {
        if (!waiting || current.peer != l->id)
            return true;
        waiting = false;
        if ((t == "ok" && !finishing) || (t == "ack" && finishing))
            return false;
        if (t != "ack") {
            source.close();
            if (t == "ok" && finishing) {
                if (current.pasteCount == 1 && current.drop.x() >= 0)
                    status = "Drop transferred · Check the destination";
                else if (current.pasteCount == 1)
                    status =
                        m["published"].toBool()
                            ? "Ready to paste on the other computer"
                            : "Saved on the other computer. Its clipboard changed during transfer.";
                else if (current.treeCount > 1 || current.pasteCount > 1)
                    status = "Sending selection…";
                else
                    status = "Sent and verified · " + current.name.section('/', 0, 0);
            } else if (m["reason"] == "exists")
                status = "Receiver declined · A file with this name already exists";
            else if (m["reason"] == "permission")
                status = "Receiver declined · Enable file sharing on the other computer";
            else
                status = "Receiver declined or verification failed";
            if ((current.treeCount || current.pasteCount) && t != "ok") {
                while (!queue.isEmpty() && (queue.head().pasteCount || queue.head().treeCount) &&
                       !queue.head().first)
                    queue.dequeue();
                l->post({{"t", "cancel"}});
            }
        }
        pump();
        return true;
    }
    if (t == "offer") {
        auto name = m["name"].toString();
        auto n = m["size"].toInteger(-1);
        auto control = service.link(l->id);
        if (!control ||
            (!control->sameVersion &&
             (!control->updateOnly || !service.client() || name != updateName(control->version) ||
              m.contains("treeCount") || m.contains("pasteCount") || m["directory"].toBool()))) {
            l->post({{"t", "failed"}, {"reason", "permission"}});
            return true;
        }
        if (dest || writing || n < 0 || name.size() > 2048 || name.contains(QChar::Null)) {
            l->post({{"t", "failed"}});
            return true;
        }
        installRequested = control->updateOnly && m["installUpdate"].toBool() &&
                           service.peers.value(l->id).toObject()["autoUpdate"].toBool();
        QDir dir(installRequested ? config()
                                  : service.prefs.value("destination")
                                        .toString(QDir::homePath() + "/Downloads/Tuxync"));
        const bool folder = m["directory"].toBool();
        receivingTree = m.contains("treeCount");
        receivingPaste = m.contains("pasteCount");
        if ((receivingTree && receivingPaste) ||
            (folder && (n != 0 || (!receivingTree && !receivingPaste))))
            return false;
        auto parts = name.split('/');
        const auto root = parts.first();
        for (auto part : parts)
            if (part.isEmpty() || part == "." || part == ".." || root.startsWith('.') ||
                (part.startsWith('.') && !receivingTree && !receivingPaste) || part.contains('\\'))
                return false;
        auto base = parts.takeLast();
        if (!dir.mkpath(".")) {
            l->post({{"t", "failed"}});
            return true;
        }
        if (receivingTree) {
            const bool first = m["first"].toBool();
            if (!m["first"].isBool() || (first && (!folder || !parts.isEmpty())) ||
                (!first && parts.isEmpty()))
                return false;
            if (first == batch.belongsTo(l->id)) {
                l->post({{"t", "failed"}});
                return true;
            }
            if (first && (QFileInfo(dir.filePath(root)).isSymLink() ||
                          QFileInfo::exists(dir.filePath(root)))) {
                l->post({{"t", "failed"}, {"reason", "exists"}});
                return true;
            }
            if (!batch.begin(l->id, dir, m["treeCount"].toInteger(), root)) {
                l->post({{"t", "failed"}});
                return true;
            }
            receivingAuto = false;
            dir.setPath(batch.directory());
        }
        if (receivingPaste) {
            auto autoCopy = m["autoCopy"].toBool();
            QPoint point{-1, -1};
            if (m.contains("drop")) {
                auto pos = m["drop"].toArray();
                if (!autoCopy || pos.size() != 2)
                    return false;
                point = {pos[0].toInt(-1), pos[1].toInt(-1)};
                if (point.x() < 0 || point.y() < 0 || point.x() > 32767 || point.y() > 32767)
                    return false;
            }
            if (batch.belongsTo(l->id) && (batch.manualFolder() || point != dropPoint))
                return false;
            if ((point.x() >= 0 ? !service.input.canDrag(l->id)
                                : (!canPaste(l->id) || (autoCopy && !automatic(l->id)))) ||
                (batch.belongsTo(l->id) && autoCopy != receivingAuto) || !m["first"].isBool() ||
                m["first"].toBool() == batch.belongsTo(l->id) ||
                !batch.begin(l->id, dir, m["pasteCount"].toInteger())) {
                l->post({{"t", "failed"}, {"reason", "permission"}});
                return true;
            }
            dropPoint = point;
            receivingAuto = autoCopy;
            dir.setPath(batch.directory());
        }
        for (auto part : parts) {
            if (QFileInfo(dir.filePath(part)).isSymLink() || !dir.mkpath(part) || !dir.cd(part)) {
                l->post({{"t", "failed"}});
                return true;
            }
        }
        target = dir.filePath(base);
        if (!installRequested && (QFileInfo(target).isSymLink() || QFileInfo::exists(target))) {
            status = "File already exists · " + base;
            l->post({{"t", "failed"}, {"reason", "exists"}});
            return true;
        }
        incomingQueued =
            qMax<qint64>(1, qMax(m["treeCount"].toInteger(), m["pasteCount"].toInteger())) - 1;
        incomingSize = remaining = n;
        incomingOffset = m["offset"].toInteger(0);
        incomingTotal = m["total"].toInteger(n);
        if (incomingOffset < 0 || incomingTotal < n || incomingOffset > incomingTotal - n)
            return false;
        if (!m.contains("total") || m["first"].toBool() || !receiving.isValid())
            receiving.start();
        if (folder) {
            if (!updates.isActive())
                updates.start();
            finishEntry(l, dir.mkdir(base));
            return true;
        }
        dest = new QTemporaryFile(
            dir.filePath(installRequested ? ".incoming-update-XXXXXX" : ".tuxync-XXXXXX"));
        sender = l->id;
        if (!dest->open()) {
            cancel(sender);
            status = "Cannot create file or name already exists";
            return true;
        }
        if (!updates.isActive())
            updates.start();
        incoming.reset();
        status = "Receiving " + base;
    } else {
        if (t == "cancel" && batch.belongsTo(l->id)) {
            batch.reset();
            status = "Cancelled by sender";
        }
        if (!dest || sender != l->id)
            return true;
        if (t == "cancel") {
            delete dest;
            dest = nullptr;
            status = "Cancelled by sender";
            return true;
        }
        if (writing)
            return false;
        if (t == "finish") {
            bool ok = !remaining && incoming.result().toHex() == m["hash"].toString().toLatin1() &&
                      dest->flush();
            auto control = service.link(l->id);
            if (ok && control && control->updateOnly)
                ok = dest->seek(0) && appImage(*dest);
            if (installRequested) {
                target = dest->fileName();
                ok = ok && control && control->updateOnly && service.client() &&
                     service.permits(l->id, "files") &&
                     service.peers.value(l->id).toObject()["autoUpdate"].toBool();
            } else {
                ok = ok && control && dest->rename(target);
            }
            dest->setAutoRemove(!ok);
            delete dest;
            dest = nullptr;
            finishEntry(l, ok);
            if (ok && installRequested) {
                const auto launcher = qEnvironmentVariable("TUXYNC_APPIMAGE");
                if (QProcess::startDetached(launcher,
                                            {"--apply-update", target, l->id, control->version}))
                    status = "Checking update against GitHub…";
                else {
                    QFile::remove(target);
                    status = "Update installer could not start.";
                }
            }
            return true;
        }
        if (t != "data")
            return false;
        auto bytes = QByteArray::fromBase64(m["bytes"].toString().toLatin1(),
                                            QByteArray::AbortOnBase64DecodingErrors);
        if (bytes.isEmpty() || bytes.size() > remaining) {
            cancel(sender);
            return true;
        }
        writeBlock(l, std::move(bytes));
        return true;
    }
    l->post({{"t", "ack"}});
    return true;
}

void Sharing::finishEntry(Link *l, bool ok) {
    bool published = false;
    QList<QUrl> drop;
    if (receivingTree) {
        ok = ok && batch.belongsTo(l->id) && batch.commit(target, published);
        if (!ok)
            batch.reset();
    } else if (receivingPaste) {
        ok = ok && (dropPoint.x() >= 0 ? service.input.canDrag(l->id) : canPaste(l->id)) &&
             batch.belongsTo(l->id) &&
             batch.commit(target, published, dropPoint.x() >= 0 ? &drop : nullptr);
        if (!ok)
            batch.reset();
    }
    if (published) {
        ++pasteSerial;
        QTimer::singleShot(0, this, [this] { service.refresh(); });
    }
    status = !ok                      ? "File verification or save failed"
             : batch.belongsTo(l->id) ? "Receiving selection…"
             : published              ? "Ready to paste · Press Ctrl+V in your file manager"
                                      : "Received and verified · " + QFileInfo(target).fileName();
    if (!drop.isEmpty()) {
        dropPeer = l->id;
        desktop.offer(drop, dropPoint);
    }
    l->post({{"t", ok ? "ok" : "failed"}, {"published", published}});
}
