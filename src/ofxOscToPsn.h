#pragma once

#include "ofMain.h"
#include "ofxNetwork.h"
#include "ofxOsc.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

/**
 * ofxOscToPsn
 *
 * Receive OSC and send PosiStageNet (PSN v2.x) PSN_DATA packets over UDP.
 *
 * Default OSC address patterns:
 *   /psn/<trackerId>      x y z [ori_x ori_y ori_z]
 *   /tracker/<trackerId>  x y z [ori_x ori_y ori_z]
 *
 * Notes:
 * - This addon emits PSN_DATA only (no PSN_INFO).
 * - Orientation is sent as 3 floats in the ORI chunk; semantic interpretation
 *   (Euler order, degrees/radians) is receiver-dependent.
 */
class ofxOscToPsn {
public:
	struct Tracker {
		glm::vec3 pos { 0, 0, 0 };
		bool hasOri = false;
		glm::vec3 ori { 0, 0, 0 };
		std::string name;
		uint64_t lastUpdateMillis = 0;
	};

	struct Settings {
		int oscListenPort = 9000;

		std::string psnHost = "236.10.10.10"; // multicast default
		int psnPort = 56565;
		std::string systemName = "ofxOscToPsn";

		// If true, send all known trackers whenever any OSC update arrives.
		// If false, send only the tracker that was updated.
		bool sendAllKnownTrackers = true;

		// Drop trackers that haven't updated in this many ms.
		// Set <=0 to disable pruning.
		int pruneAfterMillis = 2000;

		// PSN protocol version bytes in PSN_DATA header.
		// Based on psn-cpp: HIGH_VERSION = 2, LOW_VERSION = 0
		uint8_t versionHigh = 2;
		uint8_t versionLow = 0;

		bool logOsc = false;

		// If true, packets are sent once per frame in update()
		// If false, packets are sent immediately on every OSC message (can flood network)
		bool autoSendPerFrame = true;
	};

	ofxOscToPsn() = default;
	~ofxOscToPsn() = default;

	bool setup(const Settings & s);
	void update();

	const Settings & getSettings() const { return settings; }
	const std::unordered_map<int, Tracker> & getTrackers() const { return trackers; }

	// Manually send a packet for current tracker state (useful for timed sending).
	bool sendNow(bool allTrackers);
	bool sendInfoNow();

	void drawDebug(float x, float y, float w = 520, float h = 240) const;

private:
	ofxOscReceiver receiver;
	ofxUDPManager udp;
	bool udpReady = false;

	Settings settings {};
	std::unordered_map<int, Tracker> trackers;

	uint8_t frameId = 0;
	uint64_t lastInfoSendMillis = 0;

	static bool parseTrackerId(const std::string & address, int & outTrackerId);
	static bool extractFloats(const ofxOscMessage & m, std::vector<float> & out);

	void handleOscMessage(const ofxOscMessage & m);
	void pruneStaleTrackers();

	// PSN packet construction
	static uint32_t makeChunkHeader(uint16_t id, uint16_t dataLen15, bool hasSubchunks);
	static void writeU32LE(std::vector<uint8_t> & b, uint32_t v);
	static void writeU64LE(std::vector<uint8_t> & b, uint64_t v);
	static void writeF32LE(std::vector<uint8_t> & b, float v);
	static void appendBytes(std::vector<uint8_t> & b, const void * data, size_t len);

	static void appendChunkLeaf(std::vector<uint8_t> & out, uint16_t id, const std::vector<uint8_t> & data);
	static void appendChunkLeafRaw(std::vector<uint8_t> & out, uint16_t id, const void * data, size_t len);
	static void appendChunkString(std::vector<uint8_t> & out, uint16_t id, const std::string & s);
	static void appendChunkParent(std::vector<uint8_t> & out, uint16_t id, const std::vector<uint8_t> & children);

	std::vector<uint8_t> buildPsnInfoPacket();
	std::vector<uint8_t> buildPsnDataPacket(const std::unordered_map<int, Tracker> & toSend);

	static uint64_t monotonicMicros();

	std::vector<uint8_t> packetBuffer;
};
