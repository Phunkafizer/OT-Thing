#include <Arduino.h>
#include <AsyncMqttClient.h>
#include <unity.h>
#include <unistd.h>
#include "memorypolicy.h"
#include "mqttschedule.h"
#include <AsyncMqttClient/PriorityQueue.hpp>
#include <AsyncMqttClient/SendWindow.hpp>
#include "../../src/nothrow_new.cpp"
#include "../../src/heapdiagnostics.cpp"

using AsyncMqttClientInternals::PublishOutPacket;

void test_empty_payload() {
    PublishOutPacket packet("a", 0, false, 0);
    TEST_ASSERT_TRUE(packet.valid());
    const uint8_t expected[] = {0x30, 0x03, 0x00, 0x01, 'a'};
    TEST_ASSERT_EQUAL(sizeof(expected), packet.size());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, packet.data(), sizeof(expected));
    TEST_ASSERT_EQUAL_UINT8(0, packet.qos());
}

void test_remaining_length_boundary() {
    PublishOutPacket shortPacket("a", 0, false, 124);
    PublishOutPacket longPacket("a", 0, false, 125);
    TEST_ASSERT_TRUE(shortPacket.valid());
    TEST_ASSERT_TRUE(longPacket.valid());
    TEST_ASSERT_EQUAL_UINT8(0x7f, shortPacket.data()[1]);
    TEST_ASSERT_EQUAL_UINT8(0x80, longPacket.data()[1]);
    TEST_ASSERT_EQUAL_UINT8(0x01, longPacket.data()[2]);
    TEST_ASSERT_EQUAL(129, shortPacket.size());
    TEST_ASSERT_EQUAL(131, longPacket.size());
    memset(longPacket.payloadData(), 0xa5, 125);
    TEST_ASSERT_EQUAL_UINT8(0xa5, longPacket.data()[6]);
    TEST_ASSERT_EQUAL_UINT8(0xa5, longPacket.data()[130]);
}

void test_qos1_retained_binary_payload() {
    PublishOutPacket packet("room", 1, true, 3);
    TEST_ASSERT_TRUE(packet.valid());
    TEST_ASSERT_EQUAL_UINT8(1, packet.qos());
    const uint8_t payload[] = {0x00, 0x80, 0xff};
    memcpy(packet.payloadData(), payload, sizeof(payload));
    const uint8_t expectedHeader[] = {0x33, 0x0b, 0x00, 0x04, 'r', 'o', 'o', 'm'};
    TEST_ASSERT_EQUAL(13, packet.size());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expectedHeader, packet.data(), sizeof(expectedHeader));
    TEST_ASSERT_NOT_EQUAL(0, packet.packetId());
    TEST_ASSERT_EQUAL_UINT8(packet.packetId() >> 8, packet.data()[8]);
    TEST_ASSERT_EQUAL_UINT8(packet.packetId() & 0xff, packet.data()[9]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(payload, packet.data() + 10, sizeof(payload));
    packet.setDup();
    TEST_ASSERT_EQUAL_UINT8(0x3b, packet.data()[0]);
}

void test_allocation_failure() {
    PublishOutPacket packet("a", 0, false, 16 * 1024 * 1024);
    TEST_ASSERT_FALSE(packet.valid());
    TEST_ASSERT_EQUAL(0, packet.size());
}

void test_allocation_failure_diagnostics() {
    TEST_ASSERT_TRUE(HeapDiagnostics::begin());
    void *volatile result = heap_caps_malloc(16 * 1024 * 1024, MALLOC_CAP_8BIT);
    TEST_ASSERT_NULL(result);
    TEST_ASSERT_GREATER_THAN_UINT32(0, HeapDiagnostics::failureCount());
    HeapDiagnostics::Failure failure;
    TEST_ASSERT_TRUE(HeapDiagnostics::firstFailure(failure));
    TEST_ASSERT_EQUAL(16 * 1024 * 1024, failure.size);
    TEST_ASSERT_EQUAL_UINT32(MALLOC_CAP_8BIT, failure.capabilities);
    TEST_ASSERT_NOT_EQUAL('\0', failure.task[0]);
}

void test_status_memory_admission() {
    using MemoryPolicy::Snapshot;
    TEST_ASSERT_TRUE(MemoryPolicy::statusMayBuild(Snapshot{32768, 24576, 8192}));
    TEST_ASSERT_FALSE(MemoryPolicy::statusMayBuild(Snapshot{32767, 24576, 8192}));
    TEST_ASSERT_FALSE(MemoryPolicy::statusMayBuild(Snapshot{40000, 24575, 8192}));
    TEST_ASSERT_FALSE(MemoryPolicy::statusMayBuild(Snapshot{40000, 30000, 8191}));
    TEST_ASSERT_TRUE(MemoryPolicy::statusMayPublish(Snapshot{24000, 20000, 4096}, 7000));
    TEST_ASSERT_FALSE(MemoryPolicy::statusMayPublish(Snapshot{16000, 20000, 4096}, 1));
    TEST_ASSERT_FALSE(MemoryPolicy::statusMayPublish(Snapshot{40000, 15000, 4096}, 5000));
    TEST_ASSERT_FALSE(MemoryPolicy::statusMayPublish(Snapshot{40000, 30000, 4095}, 5000));
}

void test_ble_memory_pause_and_recovery() {
    using MemoryPolicy::Snapshot;
    MemoryPolicy::BleScanGuard guard;
    const Snapshot healthy{40000, 30000, 10000};
    const Snapshot low{19000, 11000, 2500};
    TEST_ASSERT_FALSE(guard.update(healthy, 1));
    TEST_ASSERT_TRUE(guard.update(low, 2));
    TEST_ASSERT_TRUE(guard.update(healthy, 3));
    TEST_ASSERT_TRUE(guard.update(healthy, 10002));
    TEST_ASSERT_FALSE(guard.update(healthy, 10003));
    TEST_ASSERT_TRUE(guard.update(low, UINT32_MAX - 5000));
    TEST_ASSERT_TRUE(guard.update(healthy, UINT32_MAX - 4999));
    TEST_ASSERT_TRUE(guard.update(low, 4000));
    TEST_ASSERT_TRUE(guard.update(healthy, 5000));
    TEST_ASSERT_FALSE(guard.update(healthy, 15000));
    MemoryPolicy::BleScanGuard rollover;
    TEST_ASSERT_TRUE(rollover.update(low, UINT32_MAX - 10000));
    TEST_ASSERT_TRUE(rollover.update(healthy, UINT32_MAX - 5000));
    TEST_ASSERT_TRUE(rollover.update(healthy, 4998));
    TEST_ASSERT_FALSE(rollover.update(healthy, 4999));
}

void test_discovery_retry_after_backpressure() {
    TEST_ASSERT_TRUE(MqttSchedule::discoveryCheckDue(5001, 0, 0));
    TEST_ASSERT_FALSE(MqttSchedule::discoveryCheckDue(5250, 0, 5001));
    TEST_ASSERT_TRUE(MqttSchedule::discoveryCheckDue(5251, 0, 5001));
    TEST_ASSERT_FALSE(MqttSchedule::discoveryCheckDue(10251, 5251, 5251));
    TEST_ASSERT_TRUE(MqttSchedule::discoveryCheckDue(10252, 5251, 5251));
    TEST_ASSERT_TRUE(MqttSchedule::discoveryCheckDue(5001, UINT32_MAX - 100, UINT32_MAX - 100));
    TEST_ASSERT_FALSE(MqttSchedule::discoveryMayStart(30000, 0, false));
    TEST_ASSERT_TRUE(MqttSchedule::discoveryMayStart(30001, 0, false));
    TEST_ASSERT_TRUE(MqttSchedule::discoveryMayStart(5001, 0, true));
    TEST_ASSERT_TRUE(MqttSchedule::discoveryHasPriority(5001, 0, true, true, true));
    TEST_ASSERT_FALSE(MqttSchedule::discoveryHasPriority(5001, 0, true, false, true));
    TEST_ASSERT_FALSE(MqttSchedule::discoveryHasPriority(5001, 0, true, true, false));
    TEST_ASSERT_FALSE(MqttSchedule::discoveryHasPriority(5001, 0, false, true, true));
}

void test_priority_queue_preserves_inflight_and_controls() {
    using namespace AsyncMqttClientInternals;
    PublishOutPacket head("first", 0, false, 1);
    PublishOutPacket discovery("discovery", 0, false, 1);
    PingReqOutPacket ping;
    PublishOutPacket command("command", 0, false, 1);
    PublishOutPacket later("later", 0, false, 1);
    PublishOutPacket status("status", 0, false, 1);
    discovery.setReorderable(true);
    later.setReorderable(true);
    OutPacket *first = &head;
    OutPacket *last = &later;
    head.next = &discovery;
    discovery.next = &ping;
    ping.next = &command;
    command.next = &later;
    later.next = nullptr;
    insertPriority(first, last, &status);
    TEST_ASSERT_EQUAL_PTR(&head, first);
    TEST_ASSERT_EQUAL_PTR(&discovery, head.next);
    TEST_ASSERT_EQUAL_PTR(&ping, discovery.next);
    TEST_ASSERT_EQUAL_PTR(&command, ping.next);
    TEST_ASSERT_EQUAL_PTR(&status, command.next);
    TEST_ASSERT_EQUAL_PTR(&later, status.next);
    TEST_ASSERT_EQUAL_PTR(&later, last);

    OutPacket *empty = nullptr;
    OutPacket *emptyTail = nullptr;
    PublishOutPacket only("only", 0, false, 1);
    insertPriority(empty, emptyTail, &only);
    TEST_ASSERT_EQUAL_PTR(&only, empty);
    TEST_ASSERT_EQUAL_PTR(&only, emptyTail);
    TEST_ASSERT_NULL(only.next);
}

void test_send_window_ack_and_reset() {
    AsyncMqttClientInternals::SendWindow window;
    window.sent(1500);
    TEST_ASSERT_EQUAL(548, window.available());
    window.sent(548);
    TEST_ASSERT_EQUAL(0, window.available());
    window.acknowledge(512);
    TEST_ASSERT_EQUAL(512, window.available());
    window.acknowledge(4096);
    TEST_ASSERT_EQUAL(2048, window.available());
    window.sent(2048);
    window.reset();
    TEST_ASSERT_EQUAL(2048, window.available());
}

void test_console_lock_under_exhausted_heap() {
    TEST_ASSERT_EQUAL(0, write(STDOUT_FILENO, "", 0));
    struct Block { Block* next; };
    Block* blocks = nullptr;
    for (size_t size = 64 * 1024; size >= sizeof(Block); size /= 2) {
        while (Block* block = static_cast<Block*>(malloc(size))) {
            block->next = blocks;
            blocks = block;
        }
    }
    const ssize_t written = write(STDOUT_FILENO, "x", 1);
    while (blocks) {
        Block* next = blocks->next;
        free(blocks);
        blocks = next;
    }
    TEST_ASSERT_EQUAL(1, written);
}

void test_nothrow_new_with_exhausted_heap() {
    struct Block { Block* next; };
    Block* blocks = nullptr;
    for (size_t size = 64 * 1024; size >= sizeof(Block); size /= 2) {
        while (Block* block = static_cast<Block*>(malloc(size))) {
            block->next = blocks;
            blocks = block;
        }
    }
    uint8_t* volatile single = new (std::nothrow) uint8_t;
    uint8_t* volatile array = new (std::nothrow) uint8_t[40];
    while (blocks) {
        Block* next = blocks->next;
        free(blocks);
        blocks = next;
    }
    TEST_ASSERT_NULL(single);
    TEST_ASSERT_NULL(array);
}

void setup() {
    Serial.begin(115200);
    delay(2000);
    UNITY_BEGIN();
    RUN_TEST(test_empty_payload);
    RUN_TEST(test_remaining_length_boundary);
    RUN_TEST(test_qos1_retained_binary_payload);
    RUN_TEST(test_allocation_failure);
    RUN_TEST(test_allocation_failure_diagnostics);
    RUN_TEST(test_status_memory_admission);
    RUN_TEST(test_ble_memory_pause_and_recovery);
    RUN_TEST(test_discovery_retry_after_backpressure);
    RUN_TEST(test_priority_queue_preserves_inflight_and_controls);
    RUN_TEST(test_send_window_ack_and_reset);
    RUN_TEST(test_console_lock_under_exhausted_heap);
    RUN_TEST(test_nothrow_new_with_exhausted_heap);
    UNITY_END();
}

void loop() {}
