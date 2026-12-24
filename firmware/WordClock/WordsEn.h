#pragma once
#include <stdint.h>

// DE: Englische Wortuhr, auf die Minute genau. Beispiele: "IT IS EXACTLY SEVEN O'CLOCK IN THE
//     MORNING", "IT IS TWENTY THREE MINUTES PAST TWO IN THE AFTERNOON". Jedes Wort ist ein Bit;
//     englishWords() liefert die Woerter einer Uhrzeit, EN_BLOCK_WORDS die Woerter je Block.
//     Woerter duerfen sich Buchstaben teilen, wenn sie nie gleichzeitig leuchten.
// EN: English word clock, accurate to the minute. Every word is one bit; englishWords() returns
//     the words of a time, EN_BLOCK_WORDS the words using each block of letters. Words may share
//     letters if they are never lit at the same time.
//
// DE: Buchstabenfeld (14 x 14) / EN: letter field (14 x 14):
//   I  T  J  I  S  B  E  X  A  C  T  L  Y  P
//   T  W  E  N  T  Y  S  E  V  E  N  I  N  E
//   H  A  L  F  I  V  E  I  G  H  T  H  I  R
//   F  O  U  R  T  H  R  E  E  T  W  O  N  E
//   S  I  X  T  E  E  N  Q  U  A  R  T  E  R
//   T  W  E  L  V  E  L  E  V  E  N  T  E  N
//   M  I  N  U  T  E  S  L  T  O  P  A  S  T
//   T  W  O  T  H  R  E  E  I  G  H  T  E  N
//   F  I  V  E  L  E  V  E  N  S  E  V  E  N
//   O  N  E  S  I  X  N  I  N  E  F  O  U  R
//   T  W  E  L  V  E  K  O' C  L  O  C  K  Z
//   I  N  G  T  H  E  Z  E  V  E  N  I  N  G
//   A  F  T  E  R  N  O  O  N  A  T  M  I  D
//   N  I  G  H  T  M  O  R  N  I  N  G  J  S

static constexpr uint64_t EN_IT = 1ULL << 0;
static constexpr uint64_t EN_IS = 1ULL << 1;
static constexpr uint64_t EN_EXACTLY = 1ULL << 2;
static constexpr uint64_t EN_TWENTY = 1ULL << 3;
static constexpr uint64_t EN_M_ONE = 1ULL << 4;
static constexpr uint64_t EN_M_TWO = 1ULL << 5;
static constexpr uint64_t EN_M_THREE = 1ULL << 6;
static constexpr uint64_t EN_M_FOUR = 1ULL << 7;
static constexpr uint64_t EN_M_FIVE = 1ULL << 8;
static constexpr uint64_t EN_M_SIX = 1ULL << 9;
static constexpr uint64_t EN_M_SEVEN = 1ULL << 10;
static constexpr uint64_t EN_M_EIGHT = 1ULL << 11;
static constexpr uint64_t EN_M_NINE = 1ULL << 12;
static constexpr uint64_t EN_M_TEN = 1ULL << 13;
static constexpr uint64_t EN_M_ELEVEN = 1ULL << 14;
static constexpr uint64_t EN_M_TWELVE = 1ULL << 15;
static constexpr uint64_t EN_THIR = 1ULL << 16;
static constexpr uint64_t EN_EIGH = 1ULL << 17;
static constexpr uint64_t EN_TEEN = 1ULL << 18;
static constexpr uint64_t EN_QUARTER = 1ULL << 19;
static constexpr uint64_t EN_HALF = 1ULL << 20;
static constexpr uint64_t EN_MINUTE = 1ULL << 21;
static constexpr uint64_t EN_PLURAL_S = 1ULL << 22;
static constexpr uint64_t EN_PAST = 1ULL << 23;
static constexpr uint64_t EN_TO = 1ULL << 24;
static constexpr uint64_t EN_H_ONE = 1ULL << 25;
static constexpr uint64_t EN_H_TWO = 1ULL << 26;
static constexpr uint64_t EN_H_THREE = 1ULL << 27;
static constexpr uint64_t EN_H_FOUR = 1ULL << 28;
static constexpr uint64_t EN_H_FIVE = 1ULL << 29;
static constexpr uint64_t EN_H_SIX = 1ULL << 30;
static constexpr uint64_t EN_H_SEVEN = 1ULL << 31;
static constexpr uint64_t EN_H_EIGHT = 1ULL << 32;
static constexpr uint64_t EN_H_NINE = 1ULL << 33;
static constexpr uint64_t EN_H_TEN = 1ULL << 34;
static constexpr uint64_t EN_H_ELEVEN = 1ULL << 35;
static constexpr uint64_t EN_H_TWELVE = 1ULL << 36;
static constexpr uint64_t EN_OCLOCK = 1ULL << 37;
static constexpr uint64_t EN_IN = 1ULL << 38;
static constexpr uint64_t EN_THE = 1ULL << 39;
static constexpr uint64_t EN_MORNING = 1ULL << 40;
static constexpr uint64_t EN_AFTERNOON = 1ULL << 41;
static constexpr uint64_t EN_NOON = 1ULL << 42;
static constexpr uint64_t EN_EVENING = 1ULL << 43;
static constexpr uint64_t EN_AT = 1ULL << 44;
static constexpr uint64_t EN_MID = 1ULL << 45;
static constexpr uint64_t EN_NIGHT = 1ULL << 46;

static constexpr uint64_t EN_MINUTE_NUMBERS[12] = {
  EN_M_ONE, EN_M_TWO, EN_M_THREE, EN_M_FOUR, EN_M_FIVE, EN_M_SIX, EN_M_SEVEN, EN_M_EIGHT, EN_M_NINE, EN_M_TEN, EN_M_ELEVEN, EN_M_TWELVE};
static constexpr uint64_t EN_HOUR_NUMBERS[12] = {
  EN_H_ONE, EN_H_TWO, EN_H_THREE, EN_H_FOUR, EN_H_FIVE, EN_H_SIX, EN_H_SEVEN, EN_H_EIGHT, EN_H_NINE, EN_H_TEN, EN_H_ELEVEN, EN_H_TWELVE};

// DE: Minutenzahl 1 bis 29 (ohne 15, das ist "QUARTER").
// EN: Minute number 1 to 29 (without 15, which is "QUARTER").
constexpr uint64_t englishNumber(int n) {
  if (n <= 12) return EN_MINUTE_NUMBERS[n - 1];
  if (n == 13) return EN_THIR | EN_TEEN;
  if (n == 18) return EN_EIGH | EN_TEEN;
  if (n < 20) return EN_MINUTE_NUMBERS[n - 11] | EN_TEEN;  // 14 = FOUR + TEEN
  if (n == 20) return EN_TWENTY;
  return EN_TWENTY | EN_MINUTE_NUMBERS[n - 21];
}

constexpr uint64_t englishWords(int h, int m) {
  uint64_t words = EN_IT | EN_IS;
  if (m == 0 || m == 15 || m == 20 || m == 30 || m == 40 || m == 45) words |= EN_EXACTLY;

  // DE: bis zur halben Stunde "PAST", danach "TO" die naechste Stunde
  // EN: "PAST" up to half past, then "TO" the next hour
  if (m != 0) {
    int minutes = m <= 30 ? m : 60 - m;
    if (minutes == 15) {
      words |= EN_QUARTER;
    } else if (minutes == 30) {
      words |= EN_HALF;
    } else {
      words |= englishNumber(minutes) | EN_MINUTE;
      if (minutes != 1) words |= EN_PLURAL_S;
    }
    words |= m <= 30 ? EN_PAST : EN_TO;
  }
  int hour = m <= 30 ? h : h + 1;
  words |= EN_HOUR_NUMBERS[(hour + 11) % 12];  // 0, 12, 24 = TWELVE
  if (m == 0) words |= EN_OCLOCK;

  // DE: Tageszeit nach der wirklichen Stunde; NOON und MIDNIGHT nur punktgenau
  // EN: time of day by the actual hour; NOON and MIDNIGHT only on the dot
  if (m == 0 && h == 12) words |= EN_NOON;
  else if (m == 0 && h == 0) words |= EN_MID | EN_NIGHT;
  else if (h >= 6 && h < 12) words |= EN_IN | EN_THE | EN_MORNING;
  else if (h >= 12 && h < 18) words |= EN_IN | EN_THE | EN_AFTERNOON;
  else if (h >= 18 && h < 22) words |= EN_IN | EN_THE | EN_EVENING;
  else words |= EN_AT | EN_NIGHT;
  return words;
}

static constexpr int MATRIX_BLOCK_COUNT_EN = 55;
static constexpr uint64_t EN_BLOCK_WORDS[MATRIX_BLOCK_COUNT_EN] = {
  0x000000000001ULL,  // 0 IT
  0x000000000002ULL,  // 1 IS
  0x000000000004ULL,  // 2 EXACTLY
  0x000000000008ULL,  // 3 TWENTY
  0x000000000400ULL,  // 4 SEVE
  0x000000001400ULL,  // 5 N
  0x000000001000ULL,  // 6 INE
  0x000000100000ULL,  // 7 HAL
  0x000000100100ULL,  // 8 F
  0x000000000100ULL,  // 9 IV
  0x000000020900ULL,  // 10 E
  0x000000020800ULL,  // 11 IGH
  0x000000010800ULL,  // 12 T
  0x000000010000ULL,  // 13 HIR
  0x000000000080ULL,  // 14 FOUR
  0x000000000040ULL,  // 15 THREE
  0x000000000020ULL,  // 16 TW
  0x000000000030ULL,  // 17 O
  0x000000000010ULL,  // 18 NE
  0x000000000200ULL,  // 19 SIX
  0x000000040000ULL,  // 20 TEEN
  0x000000080000ULL,  // 21 QUARTER
  0x000000008000ULL,  // 22 TWELV
  0x00000000c000ULL,  // 23 E
  0x000000004000ULL,  // 24 LEVEN
  0x000000002000ULL,  // 25 TEN
  0x000000200000ULL,  // 26 MINUTE
  0x000000400000ULL,  // 27 S
  0x000001000000ULL,  // 28 TO
  0x000000800000ULL,  // 29 PAST
  0x000004000000ULL,  // 30 TWO
  0x000008000000ULL,  // 31 THRE
  0x000108000000ULL,  // 32 E
  0x000100000000ULL,  // 33 IGH
  0x000500000000ULL,  // 34 T
  0x000400000000ULL,  // 35 EN
  0x000020000000ULL,  // 36 FIV
  0x000820000000ULL,  // 37 E
  0x000800000000ULL,  // 38 LEVEN
  0x000080000000ULL,  // 39 SEVEN
  0x000002000000ULL,  // 40 ONE
  0x000040000000ULL,  // 41 SIX
  0x000200000000ULL,  // 42 NINE
  0x000010000000ULL,  // 43 FOUR
  0x001000000000ULL,  // 44 TWELVE
  0x002000000000ULL,  // 45 O'CLOCK
  0x004000000000ULL,  // 46 IN
  0x008000000000ULL,  // 47 THE
  0x080000000000ULL,  // 48 EVENING
  0x020000000000ULL,  // 49 AFTER
  0x060000000000ULL,  // 50 NOON
  0x100000000000ULL,  // 51 AT
  0x200000000000ULL,  // 52 MID
  0x400000000000ULL,  // 53 NIGHT
  0x010000000000ULL,  // 54 MORNING
};
