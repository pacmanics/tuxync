// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboardstream.h"
#include "app.h"

namespace {
constexpr int limit = 8 * 1024 * 1024, chunk = 49152, inlineLimit = 80000;
const QStringList types{"text/plain", "text/html", "image/png"};

QByteArray digest(const QList<QByteArray> &values) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto &value : values) {
        hash.addData(QByteArray::number(value.size()) + ":");
        hash.addData(value);
    }
    return hash.result();
}
} // namespace

QJsonArray ClipboardStream::formats(const QString &peer) const {
    return service.permits(peer, "clipboard") ? QJsonArray::fromStringList(types) : QJsonArray{};
}

void ClipboardStream::reset(const QString &peer) {
    if (peer.isEmpty())
        outgoing.clear();
    else
        outgoing.remove(peer);
    if (peer.isEmpty() || sender == peer) {
        cancelIncoming();
    }
    last.clear();
}

void ClipboardStream::expire() {
    if (!sender.isEmpty() && incoming.activity.elapsed() > 15000) {
        cancelIncoming();
    }
    outgoing.removeIf([](const auto &item) { return item.value().activity.elapsed() > 15000; });
}

bool ClipboardStream::send(const QMimeData *data) {
    QList<QByteArray> values;
    int total = 0;
    for (const auto &type : types) {
        const auto bytes = data->data(type);
        if (bytes.size() > limit - total) {
            reset();
            return false;
        }
        total += int(bytes.size());
        values.append(bytes);
    }
    if (!total) {
        reset();
        return true;
    }
    const auto fingerprint = digest(values);
    if (last == fingerprint) {
        cancelIncoming();
        return true;
    }
    reset();
    last = fingerprint;
    bool ok = true;
    // Serialize each format combination once, even with multiple paired machines.
    QHash<int, Transfer> selections;
    for (auto link : QList(service.links)) {
        if (!link->live || !link->bulk || !service.permits(link->id, "clipboard"))
            continue;
        auto control = service.link(link->id);
        if (!control || !control->receivedCapabilities)
            continue;
        if (!control->clipFormats.isArray()) {
            if (total > inlineLimit) {
                ok = false;
                continue;
            }
            Json payload;
            for (int i = 0; i < types.size(); ++i)
                if (!values[i].isEmpty())
                    payload[types[i]] = QString::fromLatin1(values[i].toBase64());
            if (encode(payload).size() > inlineLimit) {
                ok = false;
                continue;
            }
            link->post({{"t", "clip"}, {"data", payload}});
            continue;
        }
        int mask = 0;
        for (int i = 0; i < types.size(); ++i)
            if (!values[i].isEmpty() && control->clipFormats.toArray().contains(types[i]))
                mask |= 1 << i;
        if (!mask)
            continue;
        auto &selection = selections[mask];
        if (selection.bytes.isEmpty()) {
            selection.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            for (int i = 0; i < types.size(); ++i) {
                bool include = mask & (1 << i);
                selection.lengths.append(include ? int(values[i].size()) : 0);
                if (include)
                    selection.bytes.append(values[i]);
            }
        }
        auto &transfer = outgoing[link->id];
        transfer = selection;
        sendPart(link, transfer);
    }
    return ok;
}

void ClipboardStream::sendPart(Link *link, Transfer &transfer) {
    auto part = transfer.bytes.mid(transfer.offset, chunk);
    Json packet{{"t", "clipPart"},
                {"id", transfer.id},
                {"offset", transfer.offset},
                {"bytes", QString::fromLatin1(part.toBase64())}};
    if (!transfer.offset)
        packet["lengths"] = transfer.lengths;
    transfer.offset += int(part.size());
    transfer.activity.start();
    if (transfer.offset == transfer.bytes.size())
        outgoing.remove(link->id);
    link->post(packet);
}

bool ClipboardStream::part(Link *link, const Json &message) {
    auto id = message["id"].toString();
    const int offset = message["offset"].toInt(-1);
    if (id.size() != 36 || offset < 0)
        return false;
    if (!offset) {
        Transfer next;
        next.lengths = message["lengths"].toArray();
        if (next.lengths.size() != types.size())
            return false;
        auto allowed = formats(link->id);
        for (int i = 0; i < types.size(); ++i) {
            int n = next.lengths[i].toInt(-1);
            if (n < 0 || n > limit - next.total)
                return false;
            if (n && !allowed.contains(types[i]))
                return true;
            next.total += n;
        }
        next.id = id;
        incoming = next;
        sender = link->id;
    }
    if (sender != link->id || incoming.id != id)
        return true;
    auto bytes = QByteArray::fromBase64(message["bytes"].toString().toLatin1(),
                                        QByteArray::AbortOnBase64DecodingErrors);
    if (offset != incoming.bytes.size() || bytes.size() != qMin(chunk, incoming.total - offset) ||
        bytes.isEmpty())
        return false;
    incoming.activity.start();
    incoming.bytes += bytes;
    if (incoming.bytes.size() < incoming.total) {
        link->post({{"t", "clipNext"}, {"id", id}, {"offset", int(incoming.bytes.size())}});
        return true;
    }
    QList<QByteArray> values;
    int pos = 0;
    for (auto n : incoming.lengths) {
        values.append(incoming.bytes.mid(pos, n.toInt()));
        pos += n.toInt();
    }
    cancelIncoming();
    publish(values);
    return true;
}

void ClipboardStream::publish(const QList<QByteArray> &values) {
    auto data = std::make_unique<QMimeData>();
    for (int i = 0; i < types.size(); ++i)
        if (!values[i].isEmpty())
            data->setData(types[i], values[i]);
    if (data->formats().empty())
        return;
    last = digest(values);
    qGuiApp->clipboard()->setMimeData(data.release());
}

bool ClipboardStream::receive(Link *link, const Json &message) {
    if (!service.permits(link->id, "clipboard"))
        return true;
    auto type = message["t"].toString();
    if (type == "clipPart")
        return part(link, message);
    if (type == "clipNext") {
        auto it = outgoing.find(link->id);
        if (it == outgoing.end() || message["id"].toString() != it->id)
            return true;
        if (message["offset"].toInt(-1) != it->offset)
            return false;
        sendPart(link, it.value());
        return true;
    }
    auto payload = message["data"].toObject();
    if (encode(payload).size() > inlineLimit)
        return false;
    auto allowed = formats(link->id);
    QList<QByteArray> values;
    for (const auto &mime : types)
        values.append(allowed.contains(mime)
                          ? QByteArray::fromBase64(payload[mime].toString().toLatin1(),
                                                   QByteArray::AbortOnBase64DecodingErrors)
                          : QByteArray());
    publish(values);
    return true;
}
