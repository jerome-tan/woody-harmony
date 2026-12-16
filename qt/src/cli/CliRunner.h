#pragma once
#include <QString>

class QCoreApplication;

// Command-line interface for Woody. Drives the same woody_core backends as the
// GUI so reports and collection behavior stay identical.
class CliRunner {
public:
  // Runs one CLI invocation. The application name and version must already be
  // set. Returns the process exit code.
  int exec(QCoreApplication &app);
};
