#pragma once
namespace RiscPackageVolume {
// The owner serializes session and operation tokens. While the mailbox owns a
// copy it can update file and bridge status. Read that state only after idle
// publishes the completed collection. A live session may hold a directory.
template<class Workspace>
bool canContinue(const Workspace& w, bool mountRetained) {
  if (mountRetained) return false;
  if (!w.mailbox.idle()) return w.bridge.session && w.mailbox.owns(w.bridge.operation);
  if (w.bridge.retained || w.files.retained() || w.bridge.operation) return false;
  if (!w.bridge.session) return w.files.exitSafe() && !w.bridge.file && !w.bridge.directory;
  return w.files.exitSafe() || w.bridge.file || w.bridge.directory;
}
}
