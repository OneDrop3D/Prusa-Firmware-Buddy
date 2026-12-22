#pragma once
enum class WarningType { USBDriveUnsupportedFileSystem };
namespace marlin_client {
inline void set_warning(WarningType) {}
} // namespace marlin_client
