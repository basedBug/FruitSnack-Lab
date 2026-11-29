// Drives the host UART simulator and sanity-checks the artifacts.
//
// `pio test -e native_sim` regenerates tools/sim/out/sim_ascii.txt and
// sim_binary.bin (git-ignored) through the real frame formatters. The
// MATLAB replay checks consume them:
//   fruitsnack_log("tools/sim/out/sim_ascii.txt")
//   fruitsnack_check_frames
#include <unity.h>

#include <cstdio>
#include <cstring>

// The generator is the code under test; compile it straight in.
#include "../../tools/sim/sim.cpp"

void setUp() {}
void tearDown() {}

static void test_sim_generates_stream_artifacts() {
  const sim::Result r = sim::generate("tools/sim/out");
  TEST_ASSERT_TRUE(r.ok);
  // 1801 telemetry ticks + ~91 log lines + 1 torn fragment.
  TEST_ASSERT_GREATER_THAN(1880, r.asciiLines);
  // 1801 frames minus the one torn.
  TEST_ASSERT_EQUAL_UINT32(1800, r.wholeFrames);

  // ASCII artifact: first line is a complete telemetry row.
  FILE *f = fopen("tools/sim/out/sim_ascii.txt", "r");
  if (f == nullptr) {
    TEST_FAIL_MESSAGE("sim_ascii.txt missing");
    return;
  }
  char line[96];
  TEST_ASSERT_NOT_NULL(fgets(line, sizeof(line), f));
  fclose(f);
  unsigned long ms = 0;
  float temp = 0, sp = 0, duty = 0;
  TEST_ASSERT_EQUAL(4, sscanf(line, "%lu,%f,%f,%f", &ms, &temp, &sp, &duty));
  TEST_ASSERT_EQUAL_UINT32(0, ms);

  // Binary artifact: STX, then a valid frame header, exact total size.
  FILE *b = fopen("tools/sim/out/sim_binary.bin", "rb");
  if (b == nullptr) {
    TEST_FAIL_MESSAGE("sim_binary.bin missing");
    return;
  }
  unsigned char head[3];
  TEST_ASSERT_EQUAL(3, fread(head, 1, 3, b));
  fclose(b);
  TEST_ASSERT_EQUAL_UINT8(0x02, head[0]);
  TEST_ASSERT_EQUAL_UINT8(0xAA, head[1]);
  TEST_ASSERT_EQUAL_UINT8(0x55, head[2]);

  // 1 STX byte + 1801 frames*18 - 11 bytes dropped from the torn frame.
  std::error_code ec;
  const auto size = std::filesystem::file_size("tools/sim/out/sim_binary.bin", ec);
  TEST_ASSERT_FALSE(ec.operator bool());
  TEST_ASSERT_EQUAL_UINT64(1 + 1801 * 18 - 11, size);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_sim_generates_stream_artifacts);
  return UNITY_END();
}
