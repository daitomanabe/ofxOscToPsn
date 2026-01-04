/**
 * PsnEncoder.hpp
 *
 * Standalone PSN (PosiStageNet) v2.x encoder - header-only, no external dependencies.
 * Based on psn-cpp reference implementation: https://github.com/daitomanabe/psn-cpp
 *
 * Usage:
 *   #include "PsnEncoder.hpp"
 *   psn::Encoder encoder;
 *   encoder.setSystemName("MySystem");
 *   encoder.addTracker(0, "Tracker 0", {1.0f, 2.0f, 3.0f});
 *   auto dataPacket = encoder.encodeData();
 *   auto infoPacket = encoder.encodeInfo();
 *   // Send dataPacket and infoPacket over UDP to 236.10.10.10:56565
 */

#pragma once

#include <cstdint>
#include <cstring>
#include <chrono>
#include <string>
#include <vector>
#include <unordered_map>

namespace psn {

// PSN Protocol constants (v2.x)
namespace constants {
	// Network
	constexpr uint16_t DEFAULT_UDP_PORT = 56565;
	constexpr const char* DEFAULT_MULTICAST_ADDR = "236.10.10.10";
	constexpr size_t MAX_UDP_PACKET_SIZE = 1500;

	// Version
	constexpr uint8_t VERSION_HIGH = 2;
	constexpr uint8_t VERSION_LOW = 0;

	// DATA packet chunk IDs (root = 0x6755)
	constexpr uint16_t DATA_PACKET = 0x6755;
	constexpr uint16_t DATA_PACKET_HEADER = 0x0000;
	constexpr uint16_t DATA_TRACKER_LIST = 0x0001;
	constexpr uint16_t DATA_TRACKER_POS = 0x0000;
	constexpr uint16_t DATA_TRACKER_SPEED = 0x0001;
	constexpr uint16_t DATA_TRACKER_ORI = 0x0002;
	constexpr uint16_t DATA_TRACKER_STATUS = 0x0003;
	constexpr uint16_t DATA_TRACKER_ACCEL = 0x0004;
	constexpr uint16_t DATA_TRACKER_TRGTPOS = 0x0005;
	constexpr uint16_t DATA_TRACKER_TIMESTAMP = 0x0006;

	// INFO packet chunk IDs (root = 0x6756)
	constexpr uint16_t INFO_PACKET = 0x6756;
	constexpr uint16_t INFO_PACKET_HEADER = 0x0000;
	constexpr uint16_t INFO_SYSTEM_NAME = 0x0001;
	constexpr uint16_t INFO_TRACKER_LIST = 0x0002;
	constexpr uint16_t INFO_TRACKER_NAME = 0x0000;
}

// 3D vector (no glm dependency)
struct Float3 {
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;

	Float3() = default;
	Float3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
};

// Tracker data
struct Tracker {
	std::string name;
	Float3 pos;
	Float3 speed;
	Float3 ori;
	Float3 accel;
	Float3 targetPos;
	float validity = 1.0f;  // 0.0 - 1.0
	uint64_t timestamp = 0; // microseconds

	bool hasSpeed = false;
	bool hasOri = false;
	bool hasAccel = false;
	bool hasTargetPos = false;
	bool hasTimestamp = false;
};

/**
 * PSN Encoder class
 *
 * Thread-safe for encoding; tracker modifications should be synchronized externally.
 */
class Encoder {
public:
	Encoder() = default;
	~Encoder() = default;

	// Configuration
	void setSystemName(const std::string& name) { systemName_ = name; }
	const std::string& getSystemName() const { return systemName_; }

	void setVersion(uint8_t high, uint8_t low) { versionHigh_ = high; versionLow_ = low; }

	// Tracker management
	void addTracker(uint16_t id, const std::string& name, const Float3& pos) {
		auto& t = trackers_[id];
		t.name = name;
		t.pos = pos;
	}

	void updateTrackerPos(uint16_t id, const Float3& pos) {
		trackers_[id].pos = pos;
	}

	void updateTrackerOri(uint16_t id, const Float3& ori) {
		auto& t = trackers_[id];
		t.ori = ori;
		t.hasOri = true;
	}

	void updateTrackerSpeed(uint16_t id, const Float3& speed) {
		auto& t = trackers_[id];
		t.speed = speed;
		t.hasSpeed = true;
	}

	void updateTrackerAccel(uint16_t id, const Float3& accel) {
		auto& t = trackers_[id];
		t.accel = accel;
		t.hasAccel = true;
	}

	void updateTrackerTargetPos(uint16_t id, const Float3& targetPos) {
		auto& t = trackers_[id];
		t.targetPos = targetPos;
		t.hasTargetPos = true;
	}

	void updateTrackerTimestamp(uint16_t id, uint64_t timestamp) {
		auto& t = trackers_[id];
		t.timestamp = timestamp;
		t.hasTimestamp = true;
	}

	void setTrackerName(uint16_t id, const std::string& name) {
		trackers_[id].name = name;
	}

	void removeTracker(uint16_t id) {
		trackers_.erase(id);
	}

	void clearTrackers() {
		trackers_.clear();
	}

	const std::unordered_map<uint16_t, Tracker>& getTrackers() const {
		return trackers_;
	}

	bool hasTracker(uint16_t id) const {
		return trackers_.find(id) != trackers_.end();
	}

	// Encoding
	std::vector<uint8_t> encodeData() {
		return encodeData(trackers_);
	}

	std::vector<uint8_t> encodeData(const std::unordered_map<uint16_t, Tracker>& trackers) {
		if (trackers.empty()) return {};

		buffer_.clear();
		buffer_.reserve(128 + trackers.size() * 80);

		// ROOT: PSN_DATA_PACKET
		size_t rootHdr = writeChunkHeaderPlaceholder(constants::DATA_PACKET, true);
		size_t rootData = buffer_.size();

		// 1. DATA HEADER
		{
			size_t hdr = writeChunkHeaderPlaceholder(constants::DATA_PACKET_HEADER, false);
			size_t data = buffer_.size();

			writeU64LE(getMonotonicMicros());
			buffer_.push_back(versionHigh_);
			buffer_.push_back(versionLow_);
			buffer_.push_back(frameId_++);
			buffer_.push_back(1); // packet count

			updateChunkHeader(hdr, constants::DATA_PACKET_HEADER, data, false);
		}

		// 2. TRACKER LIST
		{
			size_t listHdr = writeChunkHeaderPlaceholder(constants::DATA_TRACKER_LIST, true);
			size_t listData = buffer_.size();

			for (const auto& [id, t] : trackers) {
				// TRACKER (id as chunk ID)
				size_t trkHdr = writeChunkHeaderPlaceholder(id, true);
				size_t trkData = buffer_.size();

				// POS (required)
				writeFloat3Chunk(constants::DATA_TRACKER_POS, t.pos);

				// Optional fields
				if (t.hasSpeed) writeFloat3Chunk(constants::DATA_TRACKER_SPEED, t.speed);
				if (t.hasOri) writeFloat3Chunk(constants::DATA_TRACKER_ORI, t.ori);
				if (t.hasAccel) writeFloat3Chunk(constants::DATA_TRACKER_ACCEL, t.accel);
				if (t.hasTargetPos) writeFloat3Chunk(constants::DATA_TRACKER_TRGTPOS, t.targetPos);
				if (t.hasTimestamp) {
					size_t tsHdr = writeChunkHeaderPlaceholder(constants::DATA_TRACKER_TIMESTAMP, false);
					size_t tsData = buffer_.size();
					writeU64LE(t.timestamp);
					updateChunkHeader(tsHdr, constants::DATA_TRACKER_TIMESTAMP, tsData, false);
				}

				updateChunkHeader(trkHdr, id, trkData, true);
			}

			updateChunkHeader(listHdr, constants::DATA_TRACKER_LIST, listData, true);
		}

		updateChunkHeader(rootHdr, constants::DATA_PACKET, rootData, true);
		return buffer_;
	}

	std::vector<uint8_t> encodeInfo() {
		return encodeInfo(trackers_);
	}

	std::vector<uint8_t> encodeInfo(const std::unordered_map<uint16_t, Tracker>& trackers) {
		buffer_.clear();
		buffer_.reserve(256 + trackers.size() * 64);

		// ROOT: PSN_INFO_PACKET
		size_t rootHdr = writeChunkHeaderPlaceholder(constants::INFO_PACKET, true);
		size_t rootData = buffer_.size();

		// 1. INFO HEADER
		{
			size_t hdr = writeChunkHeaderPlaceholder(constants::INFO_PACKET_HEADER, false);
			size_t data = buffer_.size();

			writeU64LE(getMonotonicMicros());
			buffer_.push_back(versionHigh_);
			buffer_.push_back(versionLow_);
			buffer_.push_back(frameId_);
			buffer_.push_back(1); // packet count

			updateChunkHeader(hdr, constants::INFO_PACKET_HEADER, data, false);
		}

		// 2. SYSTEM NAME
		if (!systemName_.empty()) {
			writeStringChunk(constants::INFO_SYSTEM_NAME, systemName_);
		}

		// 3. TRACKER LIST
		if (!trackers.empty()) {
			size_t listHdr = writeChunkHeaderPlaceholder(constants::INFO_TRACKER_LIST, true);
			size_t listData = buffer_.size();

			for (const auto& [id, t] : trackers) {
				// TRACKER (id as chunk ID)
				size_t trkHdr = writeChunkHeaderPlaceholder(id, true);
				size_t trkData = buffer_.size();

				// TRACKER NAME
				if (!t.name.empty()) {
					writeStringChunk(constants::INFO_TRACKER_NAME, t.name);
				}

				updateChunkHeader(trkHdr, id, trkData, true);
			}

			updateChunkHeader(listHdr, constants::INFO_TRACKER_LIST, listData, true);
		}

		updateChunkHeader(rootHdr, constants::INFO_PACKET, rootData, true);
		return buffer_;
	}

private:
	std::string systemName_ = "PsnEncoder";
	std::unordered_map<uint16_t, Tracker> trackers_;
	std::vector<uint8_t> buffer_;
	uint8_t frameId_ = 0;
	uint8_t versionHigh_ = constants::VERSION_HIGH;
	uint8_t versionLow_ = constants::VERSION_LOW;

	// Monotonic timestamp in microseconds
	static uint64_t getMonotonicMicros() {
		using namespace std::chrono;
		static const auto t0 = steady_clock::now();
		return static_cast<uint64_t>(duration_cast<microseconds>(steady_clock::now() - t0).count());
	}

	// Write placeholder for chunk header (returns index)
	size_t writeChunkHeaderPlaceholder(uint16_t /*id*/, bool /*hasSubchunks*/) {
		size_t idx = buffer_.size();
		buffer_.insert(buffer_.end(), 4, 0);
		return idx;
	}

	// Update chunk header at given index
	void updateChunkHeader(size_t headerIdx, uint16_t id, size_t dataStartIdx, bool hasSubchunks) {
		size_t len = buffer_.size() - dataStartIdx;
		if (len > 0x7FFF) len = 0x7FFF; // 15-bit max

		uint32_t hdr = static_cast<uint32_t>(id);
		hdr |= static_cast<uint32_t>((len & 0x7FFF)) << 16;
		hdr |= static_cast<uint32_t>(hasSubchunks ? 1 : 0) << 31;

		buffer_[headerIdx + 0] = static_cast<uint8_t>(hdr & 0xFF);
		buffer_[headerIdx + 1] = static_cast<uint8_t>((hdr >> 8) & 0xFF);
		buffer_[headerIdx + 2] = static_cast<uint8_t>((hdr >> 16) & 0xFF);
		buffer_[headerIdx + 3] = static_cast<uint8_t>((hdr >> 24) & 0xFF);
	}

	// Write little-endian values
	void writeU32LE(uint32_t v) {
		buffer_.push_back(static_cast<uint8_t>(v & 0xFF));
		buffer_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
		buffer_.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
		buffer_.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
	}

	void writeU64LE(uint64_t v) {
		for (int i = 0; i < 8; ++i) {
			buffer_.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
		}
	}

	void writeF32LE(float v) {
		static_assert(sizeof(float) == 4, "float must be 32-bit");
		uint32_t u;
		std::memcpy(&u, &v, sizeof(float));
		writeU32LE(u);
	}

	void writeFloat3Chunk(uint16_t chunkId, const Float3& v) {
		size_t hdr = writeChunkHeaderPlaceholder(chunkId, false);
		size_t data = buffer_.size();
		writeF32LE(v.x);
		writeF32LE(v.y);
		writeF32LE(v.z);
		updateChunkHeader(hdr, chunkId, data, false);
	}

	void writeStringChunk(uint16_t chunkId, const std::string& s) {
		size_t hdr = writeChunkHeaderPlaceholder(chunkId, false);
		size_t data = buffer_.size();
		buffer_.insert(buffer_.end(), s.begin(), s.end());
		updateChunkHeader(hdr, chunkId, data, false);
	}
};

} // namespace psn
