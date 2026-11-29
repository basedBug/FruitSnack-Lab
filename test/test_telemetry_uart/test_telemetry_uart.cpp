#include <unity.h>

#include <cstring>

#include "core/telemetry.h"
#include "core/uart_frames.h"

void setUp() {}
void tearDown() {}

static void test_telemetry_ring_wrap_and_copy() {
  core::TelemetryRing ring;
  for (uint32_t i = 0; i < 3; ++i) {
    core::Sample sample;
    sample.tMs = i;
    ring.push(sample);
  }
  TEST_ASSERT_EQUAL_UINT32(3, ring.size());

  core::Sample out[4];
  TEST_ASSERT_EQUAL_UINT32(3, ring.copySince(0, out, 4));
  TEST_ASSERT_EQUAL_UINT32(0, out[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(2, out[2].tMs);

  TEST_ASSERT_EQUAL_UINT32(2, ring.copyRecent(out, 2));
  TEST_ASSERT_EQUAL_UINT32(1, out[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(2, out[1].tMs);

  for (uint32_t i = 3; i < core::kTelemetryCapacity + 5; ++i) {
    core::Sample sample;
    sample.tMs = i;
    ring.push(sample);
  }
  TEST_ASSERT_EQUAL_UINT32(core::kTelemetryCapacity, ring.size());
  TEST_ASSERT_EQUAL_UINT32(1, ring.copyRecent(out, 1));
  TEST_ASSERT_EQUAL_UINT32(core::kTelemetryCapacity + 4, out[0].tMs);
}

static void test_telemetry_copy_since_window() {
  core::TelemetryRing ring;
  for (uint32_t i = 0; i < 4; ++i) {
    core::Sample sample;
    sample.tMs = i;
    ring.push(sample);
  }

  // The dashboard resync polls with since=<last seen t>; only strictly
  // newer samples come back.
  core::Sample out[4];
  TEST_ASSERT_EQUAL_UINT32(2, ring.copySince(1, out, 4));
  TEST_ASSERT_EQUAL_UINT32(2, out[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(3, out[1].tMs);

  // since=0 means "everything".
  TEST_ASSERT_EQUAL_UINT32(4, ring.copySince(0, out, 4));
  TEST_ASSERT_EQUAL_UINT32(0, out[0].tMs);

  // A since newer than every sample yields an empty window.
  TEST_ASSERT_EQUAL_UINT32(0, ring.copySince(3, out, 4));
}

static void test_uart_ascii_frame_is_byte_exact() {
  char out[80];
  const size_t length = core::formatAsciiTelemetry(out, sizeof(out), 1234, 100.0f,
                                                   150.0f, 73.17f);
  TEST_ASSERT_EQUAL_STRING("1234,100.00,150.00,73.17\n", out);
  TEST_ASSERT_EQUAL_UINT32(25, length);
}

static void test_uart_binary_frame_is_byte_exact() {
  uint8_t out[32];
  const size_t length = core::formatBinaryTelemetry(out, sizeof(out), 123000,
                                                    100.0f, 150.0f, 73.17f);
  TEST_ASSERT_EQUAL_UINT32(core::kBinaryTelemetrySize, length);
  TEST_ASSERT_EQUAL_UINT8(0xAA, out[0]);
  TEST_ASSERT_EQUAL_UINT8(0x55, out[1]);

  float values[4];
  std::memcpy(values, out + 2, sizeof(values));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 123.0f, values[0]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, values[1]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, values[2]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 73.17f, values[3]);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_telemetry_ring_wrap_and_copy);
  RUN_TEST(test_telemetry_copy_since_window);
  RUN_TEST(test_uart_ascii_frame_is_byte_exact);
  RUN_TEST(test_uart_binary_frame_is_byte_exact);
  return UNITY_END();
}
