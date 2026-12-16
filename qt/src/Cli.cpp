#include "cli/CliRunner.h"
#include <QCoreApplication>

#ifndef WOODY_VERSION
#define WOODY_VERSION "0.0.0"
#endif

int main(int argc, char **argv) {
  // Keep the same application identity as the GUI so the default profile
  // (settings, hdc path) and report library are shared with Woody.
  QCoreApplication::setApplicationName("Woody");
  QCoreApplication::setApplicationVersion(WOODY_VERSION);
  QCoreApplication::setOrganizationName("");
  QCoreApplication app(argc, argv);
  CliRunner runner;
  return runner.exec(app);
}
