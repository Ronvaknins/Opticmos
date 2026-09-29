#pragma once

#include "core/Config.h"

#include <QJsonObject>
#include <QString>

#include <vector>

// Persists channel configurations as JSON in the per-user config folder.
// Writes are atomic (QSaveFile), so a crash can never leave a torn file.
namespace configstore {

// Overrides the folder holding channels.json (and logs), e.g. for portable installs.
void setConfigDirectory(const QString& dir);
QString configDirectory();
QString configPath();
QString defaultOutputDirectory();

std::vector<opticmos::ChannelConfig> loadChannels(QString* error = nullptr);
bool saveChannels(const std::vector<opticmos::ChannelConfig>& channels, QString* error = nullptr);

QJsonObject toJson(const opticmos::ChannelConfig& c);
opticmos::ChannelConfig fromJson(const QJsonObject& o);

// A new channel with sensible defaults (GPU encoder when available).
opticmos::ChannelConfig makeDefaultChannel(int number);
QString newId();

} // namespace configstore
