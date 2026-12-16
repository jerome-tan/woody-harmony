#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace ReportStore {
QJsonObject readObject(const QString &file);
void writeObject(const QString &file, const QJsonObject &value);
void updateMetadata(const QString &directory, const QJsonObject &changes);
void writeText(const QString &file, const QByteArray &text,
               bool append = false);
QJsonObject load(const QString &directory);
QJsonArray list(const QString &root);
// Aggregate reports from several library roots (deduplicated by canonical
// directory, sorted by startedAt descending). When `counts` is provided it is
// filled with the per-root report count keyed by absolute directory.
QJsonArray listAll(const QStringList &roots, QJsonObject *counts = nullptr);
QString rawFileName(const QString &bundle, qint64 timestamp);
void rename(const QString &directory, const QString &name);
void remove(const QString &directory, const QString &lockedDirectory);
} // namespace ReportStore
