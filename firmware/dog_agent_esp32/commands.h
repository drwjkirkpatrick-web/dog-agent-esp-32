// comms/commands.h — the cross-task command mailbox.
// HTTP/NDJSON handlers run in the comms task (Arduino loop()); the Kennel
// Core is fed exclusively from the sensor task. Commands NEVER touch the
// core from the comms task — they raise a flag, the sensor task applies it
// on its next tick. One writer, one applier, no locks.
#ifndef DGA_COMMANDS_H
#define DGA_COMMANDS_H

#include <stdint.h>

enum DgaCmd : uint8_t {
  DGA_CMD_ACK = 0x01,        // owner acknowledged the alert
  DGA_CMD_SELFTEST = 0x02,   // run kennel drills at next boot
};

extern volatile uint8_t g_cmd_flags;

#endif  // DGA_COMMANDS_H
