meta:
	ADDON_NAME = ofxOscToPsn
	ADDON_DESCRIPTION = OSC to PosiStageNet (PSN v2.x) bridge (UDP multicast/unicast)
	ADDON_AUTHOR = ChatGPT
	ADDON_TAGS = "network" "osc" "tracking" "psn" 
	ADDON_URL = https://posistage.net

common:
	ADDON_DEPENDENCIES = ofxOsc ofxNetwork
	ADDON_CPPFLAGS = -std=c++17
