#pragma once
#include <stddef.h>
#include <stdint.h>

// The last "start animation" command is kept in NVS and started again after a restart.
// A command : cmd=1 (B) | animation id (H) | params size (H) | params
namespace AnimationStore
{
constexpr size_t MAX_COMMAND_SIZE = 256;

// true when data is one complete "start animation" command
bool is_start_command(const uint8_t* data, size_t size);
// stores the command (nothing is written when it is already stored)
void save(const uint8_t* data, size_t size);
// returns the size of the stored command, 0 when there is none
size_t load(uint8_t* data, size_t capacity);

// "set max current" command : cmd=4 (B) | max current in mA (H)
bool is_max_current_command(const uint8_t* data, size_t size);
// stores the limit when data is such a command
void save_max_current(const uint8_t* data, size_t size);
// false when no limit was stored
bool load_max_current(uint16_t* max_mA);
}
