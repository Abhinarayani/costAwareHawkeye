/*
 *    Copyright 2023 The ChampSim Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef TRACE_INSTRUCTION_H
#define TRACE_INSTRUCTION_H

#include <limits>

// special registers that help us identify branches
namespace champsim
{
constexpr char REG_STACK_POINTER = 6;
constexpr char REG_FLAGS = 25;
constexpr char REG_INSTRUCTION_POINTER = 26;
} // namespace champsim

// instruction format
constexpr std::size_t NUM_INSTR_DESTINATIONS_SPARC = 4;
constexpr std::size_t NUM_INSTR_DESTINATIONS = 2;
constexpr std::size_t NUM_INSTR_SOURCES = 4;

// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays): These classes are deliberately trivial
struct input_instr {
  // instruction pointer or PC (Program Counter)
  unsigned long long ip;

  // branch info
  unsigned char is_branch;
  unsigned char branch_taken;

  unsigned char destination_registers[NUM_INSTR_DESTINATIONS]; // output registers
  unsigned char source_registers[NUM_INSTR_SOURCES];           // input registers

  unsigned long long destination_memory[NUM_INSTR_DESTINATIONS]; // output memory
  unsigned long long source_memory[NUM_INSTR_SOURCES];           // input memory
};

struct cloudsuite_instr {
  // instruction pointer or PC (Program Counter)
  unsigned long long ip;

  // branch info
  unsigned char is_branch;
  unsigned char branch_taken;

  unsigned char destination_registers[NUM_INSTR_DESTINATIONS_SPARC]; // output registers
  unsigned char source_registers[NUM_INSTR_SOURCES];                 // input registers

  unsigned long long destination_memory[NUM_INSTR_DESTINATIONS_SPARC]; // output memory
  unsigned long long source_memory[NUM_INSTR_SOURCES];                 // input memory

  unsigned char asid[2];
};

// ChampSim-WP format (Godala et al., "Correct Wrong Path", github.com/PrincetonUniversity/ChampSim, branch wrong-path).
// gem5 recorded the wrong-path instructions too; they carry the SQUASHED flag, and FTQ prefetch records carry pref != 0.
// is_branch is a bit field (bit 0 branch, 1 conditional, 2 direct, 3 call, 4 return), not a 0/1 flag.
constexpr std::size_t NUM_INSTR_DESTINATIONS_WP = 4;
constexpr std::size_t NUM_INSTR_SOURCES_WP = 6;
constexpr unsigned char WP_FLAG_SQUASHED = 1 << 7;

struct wp_instr {
  unsigned long long ip;

  unsigned char is_branch;
  unsigned char branch_taken;

  unsigned char destination_registers[NUM_INSTR_DESTINATIONS_WP]; // output registers
  unsigned char source_registers[NUM_INSTR_SOURCES_WP];           // input registers

  unsigned long long destination_memory[NUM_INSTR_DESTINATIONS_WP]; // output memory
  unsigned long long source_memory[NUM_INSTR_SOURCES_WP];           // input memory

  unsigned char flags;
  unsigned char pref;
};
static_assert(sizeof(wp_instr) == 112, "ChampSim-WP trace records are 112 bytes");

// Correct-path instruction: neither squashed nor an FTQ prefetch record
inline bool wp_is_correct_path(const wp_instr& instr) { return (instr.flags & WP_FLAG_SQUASHED) == 0 && instr.pref == 0; }
// NOLINTEND(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)

#endif
