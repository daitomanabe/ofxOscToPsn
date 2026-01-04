#include "ofxOscToPsn.h"

#include <algorithm>
#include <chrono>
#include <cstring>

// PSN chunk IDs (v2.x) - Based on psn-cpp reference implementation
// See: https://github.com/daitomanabe/psn-cpp

// DATA packet (0x6755)
static constexpr uint16_t PSN_DATA_PACKET = 0x6755;
static constexpr uint16_t PSN_DATA_PACKET_HEADER = 0x0000;
static constexpr uint16_t PSN_DATA_TRACKER_LIST = 0x0001;
static constexpr uint16_t PSN_DATA_TRACKER_POS = 0x0000;
static constexpr uint16_t PSN_DATA_TRACKER_SPEED = 0x0001;
static constexpr uint16_t PSN_DATA_TRACKER_ORI = 0x0002;
static constexpr uint16_t PSN_DATA_TRACKER_STATUS = 0x0003;
static constexpr uint16_t PSN_DATA_TRACKER_ACCEL = 0x0004;
static constexpr uint16_t PSN_DATA_TRACKER_TRGTPOS = 0x0005;
static constexpr uint16_t PSN_DATA_TRACKER_TIMESTAMP = 0x0006;

// INFO packet (0x6756)
static constexpr uint16_t PSN_INFO_PACKET = 0x6756;
static constexpr uint16_t PSN_INFO_PACKET_HEADER = 0x0000;
static constexpr uint16_t PSN_INFO_SYSTEM_NAME = 0x0001;
static constexpr uint16_t PSN_INFO_TRACKER_LIST = 0x0002;
static constexpr uint16_t PSN_INFO_TRACKER_NAME = 0x0000;

// Helper to reserve space for a chunk header and return the index where it starts.
// We write a placeholder 0 value for now.
static size_t writeChunkHeaderPlaceholder(std::vector<uint8_t> & b, uint16_t id, bool hasSubchunks) {
	size_t idx = b.size();
	// 4 bytes for the header
	uint8_t placeholder[4] = { 0, 0, 0, 0 };
	b.insert(b.end(), placeholder, placeholder + 4);
	return idx;
}

// Helper to update the chunk header at the given index with the correct length.
// dataStartIdx is the index where the data for this chunk starts (usually headerIdx + 4).
static void updateChunkHeader(std::vector<uint8_t> & b, size_t headerIdx, uint16_t id, size_t dataStartIdx, bool hasSubchunks) {
	size_t len = b.size() - dataStartIdx;
	// Cap length at 15 bits (32767) as per PSN spec
	if (len > 0x7FFF) len = 0x7FFF;

	uint32_t hdr = (uint32_t)id;
	hdr |= ((uint32_t)((uint16_t)len & 0x7FFF) << 16);
	hdr |= ((uint32_t)(hasSubchunks ? 1 : 0) << 31);

	// Write the 4 bytes back into the buffer at headerIdx
	b[headerIdx] = (uint8_t)(hdr & 0xFF);
	b[headerIdx + 1] = (uint8_t)((hdr >> 8) & 0xFF);
	b[headerIdx + 2] = (uint8_t)((hdr >> 16) & 0xFF);
	b[headerIdx + 3] = (uint8_t)((hdr >> 24) & 0xFF);
}

bool ofxOscToPsn::setup(const Settings & s) {
	settings = s;

	receiver.setup(settings.oscListenPort);

	udpReady = udp.Create();
	if (!udpReady) {
		ofLogError("ofxOscToPsn") << "UDP Create() failed";
		return false;
	}

	// Connect sets destination for Send/Send in ofxUDPManager
	udpReady = udp.Connect(settings.psnHost.c_str(), settings.psnPort);
	if (!udpReady) {
		ofLogError("ofxOscToPsn") << "UDP Connect() failed to "
								  << settings.psnHost << ":" << settings.psnPort;
		return false;
	}

	udp.SetNonBlocking(true);

	ofLogNotice("ofxOscToPsn") << "Listening OSC on port " << settings.oscListenPort
							   << ", sending PSN_DATA to " << settings.psnHost << ":" << settings.psnPort;
	return true;
}

void ofxOscToPsn::update() {
	while (receiver.hasWaitingMessages()) {
		ofxOscMessage m;
		receiver.getNextMessage(m);
		handleOscMessage(m);
	}

	if (settings.autoSendPerFrame) {
		sendNow(settings.sendAllKnownTrackers);
	}

	// Send PSN_INFO at 1Hz
	uint64_t now = ofGetElapsedTimeMillis();
	if (now - lastInfoSendMillis > 1000) {
		sendInfoNow();
		lastInfoSendMillis = now;
	}

	pruneStaleTrackers();
}

bool ofxOscToPsn::sendNow(bool allTrackers) {
	if (!udpReady) return false;

	std::unordered_map<int, Tracker> toSend;
	if (allTrackers) {
		toSend = trackers;
	} else {
		// If caller wants last-only, it likely already updated a tracker; just send all if empty.
		if (trackers.empty()) return false;
		// Choose the most recently updated tracker
		auto it = std::max_element(trackers.begin(), trackers.end(),
			[](const auto & a, const auto & b) { return a.second.lastUpdateMillis < b.second.lastUpdateMillis; });
		toSend.emplace(it->first, it->second);
	}

	// buildPsnDataPacket returns reference to internal buffer, but here we return by value (implicit copy)
	// Actually, let's optimize to use the buffer directly if possible.
	// However, buildPsnDataPacket returns vector by value in header definition.
	// For now we keep the signature as is.
	auto pkt = buildPsnDataPacket(toSend);
	if (pkt.empty()) return false;

	const int sent = udp.Send(reinterpret_cast<const char *>(pkt.data()), (int)pkt.size());
	return sent == (int)pkt.size();
}

bool ofxOscToPsn::sendInfoNow() {
	if (!udpReady) return false;

	auto pkt = buildPsnInfoPacket();
	if (pkt.empty()) return false;

	const int sent = udp.Send(reinterpret_cast<const char *>(pkt.data()), (int)pkt.size());
	return sent == (int)pkt.size();
}

void ofxOscToPsn::drawDebug(float x, float y, float w, float h) const {
	ofPushStyle();
	ofSetColor(0, 0, 0, 160);
	ofDrawRectangle(x, y, w, h);

	ofSetColor(255);
	std::string s;
	s += "ofxOscToPsn\n";
	s += "OSC port: " + ofToString(settings.oscListenPort) + "\n";
	s += "PSN dest: " + settings.psnHost + ":" + ofToString(settings.psnPort) + "\n";
	s += "Trackers: " + ofToString((int)trackers.size()) + "\n";
	s += "sendAllKnownTrackers: " + std::string(settings.sendAllKnownTrackers ? "true" : "false") + "\n";

	// Limit number of trackers shown in debug info
	static constexpr int MAX_DEBUG_TRACKERS = 8;
	int shown = 0;
	for (const auto & kv : trackers) {
		if (shown >= MAX_DEBUG_TRACKERS) break;
		const auto & t = kv.second;
		s += "  [" + ofToString(kv.first) + "] pos=(" + ofToString(t.pos.x, 3) + "," + ofToString(t.pos.y, 3) + "," + ofToString(t.pos.z, 3) + ")";
		if (t.hasOri) {
			s += " ori=(" + ofToString(t.ori.x, 3) + "," + ofToString(t.ori.y, 3) + "," + ofToString(t.ori.z, 3) + ")";
		}
		s += "\n";
		shown++;
	}

	ofDrawBitmapStringHighlight(s, x + 10, y + 18);
	ofPopStyle();
}

bool ofxOscToPsn::parseTrackerId(const std::string & address, int & outTrackerId) {
	// Accept: /psn/<id> or /tracker/<id>
	std::string a = address;
	if (!a.empty() && a[0] == '/') a.erase(0, 1);
	std::vector<std::string> parts = ofSplitString(a, "/", true, true);
	if (parts.size() < 2) return false;

	if (parts[0] != "psn" && parts[0] != "tracker") return false;

	try {
		int id = ofToInt(parts[1]);
		if (id < 0 || id > 65535) return false;
		outTrackerId = id;
		return true;
	} catch (...) {
		return false;
	}
}

bool ofxOscToPsn::extractFloats(const ofxOscMessage & m, std::vector<float> & out) {
	out.clear();
	out.reserve((size_t)m.getNumArgs());
	for (int i = 0; i < m.getNumArgs(); ++i) {
		auto t = m.getArgType(i);
		if (t == OFXOSC_TYPE_FLOAT) {
			out.push_back(m.getArgAsFloat(i));
		} else if (t == OFXOSC_TYPE_INT32) {
			out.push_back((float)m.getArgAsInt32(i));
		} else if (t == OFXOSC_TYPE_INT64) {
			out.push_back((float)m.getArgAsInt64(i));
		} else {
			// ignore non-numeric
		}
	}
	return !out.empty();
}

void ofxOscToPsn::handleOscMessage(const ofxOscMessage & m) {
	int id = -1;
	if (!parseTrackerId(m.getAddress(), id)) {
		return;
	}

	std::vector<float> v;
	if (!extractFloats(m, v) || v.size() < 3) {
		return;
	}

	Tracker & t = trackers[id];
	t.pos = glm::vec3(v[0], v[1], v[2]);
	t.lastUpdateMillis = ofGetElapsedTimeMillis();
	// Default name if empty
	if (t.name.empty()) {
		t.name = "Tracker " + ofToString(id);
	}

	if (v.size() >= 6) {
		t.hasOri = true;
		t.ori = glm::vec3(v[3], v[4], v[5]);
	}

	if (settings.logOsc) {
		ofLogNotice("ofxOscToPsn") << "OSC " << m.getAddress()
								   << " -> tracker " << id
								   << " pos=(" << t.pos.x << "," << t.pos.y << "," << t.pos.z << ")"
								   << (t.hasOri ? " + ori" : "");
	}

	// Send immediately on update (low-latency). If you want fixed-rate sending, disable this
	// and call sendNow() from your app at a chosen frequency.
	const bool sendAll = settings.sendAllKnownTrackers;
	std::unordered_map<int, Tracker> toSend;
	if (sendAll) {
		toSend = trackers;
	} else {
		toSend.emplace(id, t);
	}

	// If autoSendPerFrame is on, we don't send individual packets here.
	// We wait for update() to send the aggregated state.
	if (settings.autoSendPerFrame) return;

	if (!udpReady) return;
	auto pkt = buildPsnDataPacket(toSend);
	if (pkt.empty()) return;

	udp.Send(reinterpret_cast<const char *>(pkt.data()), (int)pkt.size());
}

void ofxOscToPsn::pruneStaleTrackers() {
	if (settings.pruneAfterMillis <= 0) return;
	const uint64_t now = ofGetElapsedTimeMillis();
	for (auto it = trackers.begin(); it != trackers.end();) {
		if (now - it->second.lastUpdateMillis > (uint64_t)settings.pruneAfterMillis) {
			it = trackers.erase(it);
		} else {
			++it;
		}
	}
}

void ofxOscToPsn::appendChunkLeafRaw(std::vector<uint8_t> & out, uint16_t id, const void * data, size_t len) {
	size_t hdrIdx = writeChunkHeaderPlaceholder(out, id, false);
	size_t dataStart = out.size();
	appendBytes(out, data, len);
	updateChunkHeader(out, hdrIdx, id, dataStart, false);
}

void ofxOscToPsn::appendChunkString(std::vector<uint8_t> & out, uint16_t id, const std::string & s) {
	size_t hdrIdx = writeChunkHeaderPlaceholder(out, id, false);
	size_t dataStart = out.size();
	// PSN strings: typically null-terminated or just bytes.
	// Spec usually says "Pascal style" or C-string.
	// Based on common implementations, we just write bytes.
	appendBytes(out, s.data(), s.size());
	updateChunkHeader(out, hdrIdx, id, dataStart, false);
}

void ofxOscToPsn::writeU32LE(std::vector<uint8_t> & b, uint32_t v) {
	uint8_t bytes[4];
	bytes[0] = (uint8_t)(v & 0xFF);
	bytes[1] = (uint8_t)((v >> 8) & 0xFF);
	bytes[2] = (uint8_t)((v >> 16) & 0xFF);
	bytes[3] = (uint8_t)((v >> 24) & 0xFF);
	appendBytes(b, bytes, 4);
}

void ofxOscToPsn::writeU64LE(std::vector<uint8_t> & b, uint64_t v) {
	uint8_t bytes[8];
	for (int i = 0; i < 8; ++i)
		bytes[i] = (uint8_t)((v >> (8 * i)) & 0xFF);
	appendBytes(b, bytes, 8);
}

void ofxOscToPsn::writeF32LE(std::vector<uint8_t> & b, float v) {
	static_assert(sizeof(float) == 4, "float must be 32-bit");
	uint32_t u;
	std::memcpy(&u, &v, sizeof(float));
	writeU32LE(b, u);
}

uint64_t ofxOscToPsn::monotonicMicros() {
	using namespace std::chrono;
	static const steady_clock::time_point t0 = steady_clock::now();
	return (uint64_t)duration_cast<microseconds>(steady_clock::now() - t0).count();
}

std::vector<uint8_t> ofxOscToPsn::buildPsnDataPacket(const std::unordered_map<int, Tracker> & toSend) {
	if (toSend.empty()) return {};

	// Clear and reuse packetBuffer
	packetBuffer.clear();
	// Heuristic reservation: header(12) + per_tracker(~60 bytes)
	// Adjust this based on expected tracker count to further minimize reallocs
	packetBuffer.reserve(128 + toSend.size() * 64);

	// ROOT CHUNK (PSN_DATA_PACKET)
	size_t rootHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_DATA_PACKET, true);
	size_t rootDataStart = packetBuffer.size();

	// 1. DATA HEADER CHUNK
	{
		size_t hdrHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_DATA_PACKET_HEADER, false);
		size_t hdrDataStart = packetBuffer.size();

		// Payload
		const uint64_t ts = monotonicMicros();
		frameId = (uint8_t)(frameId + 1);

		writeU64LE(packetBuffer, ts);
		packetBuffer.push_back(settings.versionHigh);
		packetBuffer.push_back(settings.versionLow);
		packetBuffer.push_back(frameId);
		packetBuffer.push_back(1); // frame_packet_count

		updateChunkHeader(packetBuffer, hdrHdrIdx, PSN_DATA_PACKET_HEADER, hdrDataStart, false);
	}

	// 2. TRACKER LIST CHUNK
	{
		size_t listHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_DATA_TRACKER_LIST, true);
		size_t listDataStart = packetBuffer.size();

		for (const auto & kv : toSend) {
			const int trackerId = kv.first;
			const Tracker & t = kv.second;

			// TRACKER CHUNK
			size_t trkHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, (uint16_t)(trackerId & 0xFFFF), true);
			size_t trkDataStart = packetBuffer.size();

			// POS CHUNK
			{
				size_t posHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_DATA_TRACKER_POS, false);
				size_t posDataStart = packetBuffer.size();
				writeF32LE(packetBuffer, t.pos.x);
				writeF32LE(packetBuffer, t.pos.y);
				writeF32LE(packetBuffer, t.pos.z);
				updateChunkHeader(packetBuffer, posHdrIdx, PSN_DATA_TRACKER_POS, posDataStart, false);
			}

			// ORI CHUNK (Optional)
			if (t.hasOri) {
				size_t oriHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_DATA_TRACKER_ORI, false);
				size_t oriDataStart = packetBuffer.size();
				writeF32LE(packetBuffer, t.ori.x);
				writeF32LE(packetBuffer, t.ori.y);
				writeF32LE(packetBuffer, t.ori.z);
				updateChunkHeader(packetBuffer, oriHdrIdx, PSN_DATA_TRACKER_ORI, oriDataStart, false);
			}

			// Close TRACKER CHUNK
			updateChunkHeader(packetBuffer, trkHdrIdx, (uint16_t)(trackerId & 0xFFFF), trkDataStart, true);
		}

		// Close TRACKER LIST CHUNK
		updateChunkHeader(packetBuffer, listHdrIdx, PSN_DATA_TRACKER_LIST, listDataStart, true);
	}

	// Close ROOT CHUNK
	updateChunkHeader(packetBuffer, rootHdrIdx, PSN_DATA_PACKET, rootDataStart, true);

	return packetBuffer;
}

std::vector<uint8_t> ofxOscToPsn::buildPsnInfoPacket() {
	packetBuffer.clear();
	packetBuffer.reserve(512);

	// ROOT INFO CHUNK (PSN_INFO_PACKET)
	size_t rootHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_INFO_PACKET, true);
	size_t rootDataStart = packetBuffer.size();

	// 1. INFO HEADER CHUNK
	{
		size_t hdrHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_INFO_PACKET_HEADER, false);
		size_t hdrDataStart = packetBuffer.size();

		const uint64_t ts = monotonicMicros();
		writeU64LE(packetBuffer, ts);
		packetBuffer.push_back(settings.versionHigh);
		packetBuffer.push_back(settings.versionLow);
		packetBuffer.push_back(frameId);
		packetBuffer.push_back(1); // packet count (info usually 1)

		updateChunkHeader(packetBuffer, hdrHdrIdx, PSN_INFO_PACKET_HEADER, hdrDataStart, false);
	}

	// 2. SYSTEM NAME CHUNK (0x0001)
	if (!settings.systemName.empty()) {
		appendChunkString(packetBuffer, PSN_INFO_SYSTEM_NAME, settings.systemName);
	}

	// 3. TRACKER LIST CHUNK (0x0002 for INFO packet)
	if (!trackers.empty()) {
		size_t listHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, PSN_INFO_TRACKER_LIST, true);
		size_t listDataStart = packetBuffer.size();

		for (const auto & kv : trackers) {
			const int trackerId = kv.first;
			const Tracker & t = kv.second;

			// TRACKER CHUNK (tracker ID as chunk ID)
			size_t trkHdrIdx = writeChunkHeaderPlaceholder(packetBuffer, (uint16_t)(trackerId & 0xFFFF), true);
			size_t trkDataStart = packetBuffer.size();

			// TRACKER NAME CHUNK (0x0000)
			if (!t.name.empty()) {
				appendChunkString(packetBuffer, PSN_INFO_TRACKER_NAME, t.name);
			}

			// Close TRACKER CHUNK
			updateChunkHeader(packetBuffer, trkHdrIdx, (uint16_t)(trackerId & 0xFFFF), trkDataStart, true);
		}

		// Close TRACKER LIST CHUNK
		updateChunkHeader(packetBuffer, listHdrIdx, PSN_INFO_TRACKER_LIST, listDataStart, true);
	}

	// Close ROOT INFO CHUNK
	updateChunkHeader(packetBuffer, rootHdrIdx, PSN_INFO_PACKET, rootDataStart, true);

	return packetBuffer;
}

void ofxOscToPsn::appendBytes(std::vector<uint8_t> & b, const void * data, size_t len) {
	const uint8_t * p = reinterpret_cast<const uint8_t *>(data);
	b.insert(b.end(), p, p + len);
}
