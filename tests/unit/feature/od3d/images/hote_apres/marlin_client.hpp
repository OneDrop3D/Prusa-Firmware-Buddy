#pragma once
enum class WarningType { USBDriveUnsupportedFileSystem };
namespace marlin_client {
inline void set_warning(WarningType) {}
inline bool is_printing() { return false; }
} // namespace marlin_client
