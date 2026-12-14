// =============================================================================
// serial_cli.h
//   CLI command system - {cmd, func, help} struct-array pattern
//   - the same command set is used from Serial (USB-CDC) and the Web Console
//   - output is abstracted as a Print& argument → Serial / WebResponseStream or anything else
//
//   [Execution flow]
//     1) Cli::handleSerial() accumulates serial input on every loop()
//     2) on a newline it calls parseAndDispatch()
//     3) tokenise the command → search CLI_TABLE → call the matching function
//
//   [Extension]
//     the Web Console passes the POST /api/cli body straight to parseAndDispatch()
//
//   Book mapping:
//     - Ch 13: CLI Commands (shared by Serial + Web)
// =============================================================================
#pragma once

#include <Arduino.h>

// Forward declaration
class DevDoorLock;

// CLI command function signature
//   argc: number of arguments (argv[0] is the command itself)
//   argv: argument array (not NULL terminated; use argc)
//   out:  output stream (Serial or the Web response)
//   return value: 0=success, negative=error (a code meaningful to the caller)
typedef int (*CliFunc)(int argc, const char** argv, Print& out);

struct CliCommand {
  const char* cmd;
  CliFunc     func;
  const char* help;
};

class Cli {
public:
  // Dependency injection - connects the DevDoorLock instance
  static void begin(DevDoorLock* lock);

  // Serial input polling - called on every pass of the main loop()
  static void handleSerial();

  // Parse and run a command line (also called from the Web Console)
  // line: command string without a newline
  static int parseAndDispatch(const char* line, Print& out);

  // Run a command directly (for tests/internal use)
  static int dispatch(int argc, const char** argv, Print& out);

  // Public - used by the help command to walk the table
  static const CliCommand* table();
  static size_t tableSize();
};
